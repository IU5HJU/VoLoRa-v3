// Strumenti di configurazione e verifica dell'audio del mobile (08/12/2026), ripresi da quelli della v2 (docs/taratura-microfono.md, docs/verifica-hardware-audio.md) e snelliti:
//   MICMIS      misura il fondo del microfono per 3 s (stare in silenzio): "CFG MIC fondo=-61 min=-63 max=-58 frames=75"; il fondo si imposta con VMIC <dB> (l'AGC lavora sopra fondo + 6 dB).
//   TONI [RF]   tre toni (500, 1000, 2000 Hz) a volume basso e fisso; il microfono misura quanto sente ogni tono (Goertzel): "CFG AUDIO f=500 base=-80.1 tone=-35.2". Con RF la scheda ripete la prova
//               mentre trasmette in continuo: se la radiofrequenza rientra nei fili del microfono i livelli salgono ("CFG AUDIO rf ..." e "CFG AUDIO m1/m2 ...").
//   PROVACODEC  3 s di voce dal microfono, poi due ascolti dall'altoparlante: 1) il microfono cosi' com'e', 2) lo stesso dopo codifica e decodifica Codec2 3200; livelli e tempi: "CFG CODEC raw=... dec=...".
// RAM (docs/voce-standard-v3.md): MICMIS e TONI NON costano memoria nuova (LevelStats 496 byte e ToneMeter 12 byte sono gia' dentro AudioIo; sul codice in flash niente RAM); TONI RF usa un task da 4 kB e un
// pacchetto da meno di 130 byte solo mentre dura la prova; PROVACODEC alloca 75 frame da 640 byte (48 kB) in blocchi separati solo mentre dura (rifiuta se la memoria non basta) e non lascia nulla.
// Solo ESP32 (Arduino), solo nei firmware con la voce: compilato dalla CI, NON provato su una scheda. I comandi girano nel ciclo principale e bloccano per la durata della prova (qualche secondo).
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "audio_io.h"
#include "level_stats.h"
#include "radio_board.h"
#include "voice_direct_board.h"

namespace v3 {
namespace atest {

constexpr int kToneVolumeStep = 1;                 // -12 dB: udibile ma non forte, indipendente dal volume impostato
constexpr size_t kCodecFrames = 75;                // 3 secondi
constexpr size_t kFrameSamples = 320;              // 40 ms a 8 kHz

// ---------------------------------------------------------------- MICMIS: il fondo del microfono
inline void micMeasure(AudioIo& audio) {
  Serial.println("[mic] misuro il fondo per 3 s: stai in silenzio");
  audio.startMeasure(3000);
  lcr::LevelStats ls;
  const uint32_t t0 = millis();
  bool got = false;
  while (millis() - t0 < 6000) { if (audio.takeMeasureResult(ls)) { got = true; break; } delay(10); }
  if (!got || ls.count() == 0) { Serial.println("CFG MIC ERR nessun dato dal microfono"); return; }
  Serial.printf("CFG MIC fondo=%d min=%d max=%d frames=%u\n", ls.percentile(90), ls.minDb(), ls.maxDb(), static_cast<unsigned>(ls.count()));
}

// ---------------------------------------------------------------- TONI: altoparlante e microfono insieme, con o senza la radio in trasmissione
struct RfBurst { img::BoardRadio* radio; size_t len; volatile bool run; volatile bool done; volatile uint32_t sent; };
inline void rfBurstTask(void* arg) {
  RfBurst* b = static_cast<RfBurst*>(arg);
  uint8_t f[130];
  f[0] = static_cast<uint8_t>((3 << 4) | 15);      // frame V3 di tipo 15 (prova): i ricevitori lo ignorano
  for (size_t k = 1; k < sizeof(f); k++) f[k] = static_cast<uint8_t>(0x55 ^ (k * 37));
  while (b->run) { b->radio->benchSend(f, b->len); b->sent = b->sent + 1; vTaskDelay(pdMS_TO_TICKS(20)); }     // bloccante: la radio resta in trasmissione quasi di continuo
  b->done = true;
  vTaskDelete(nullptr);
}
inline void tonePhase(AudioIo& audio, bool rf) {
  static const float kFreqs[] = {500.0f, 1000.0f, 2000.0f};
  audio.rfWatchBegin();
  for (float f : kFreqs) {
    float pauseDb = 0, toneDb = 0;
    audio.toneTest(f, pauseDb, toneDb);
    Serial.printf("CFG AUDIO %sf=%d base=%.1f tone=%.1f\n", rf ? "rf " : "", static_cast<int>(f), static_cast<double>(pauseDb), static_cast<double>(toneDb));
    delay(150);
  }
  const AudioIo::RfWatch w = audio.rfWatchEnd();
  Serial.printf("CFG AUDIO m%d rms=%.1f agc=%.1f dc=%.1f\n", rf ? 2 : 1, static_cast<double>(w.rmsDb), static_cast<double>(w.agcInDb), static_cast<double>(w.dcPct));
}
// withRf: la seconda fase (serve il nominativo e l'antenna, come ogni trasmissione)
inline void toneTest(AudioIo& audio, img::BoardRadio& radio, bool withRf, bool haveCall) {
  const int saved = audio.volumeStep();
  audio.setVolumeStep(kToneVolumeStep);
  tonePhase(audio, false);
  if (withRf) {
    if (!haveCall) Serial.println("CFG AUDIO rf skip=nominativo");
    else {
      // il pacchetto di prova deve stare in aria al massimo 1,2 s: oltre, la trasmissione bloccante fa scattare il watchdog del core 0
      size_t len = 120;
      while (len > 20 && frameAirtimeS(radio.rung(), static_cast<int>(len)) > 1.2) len -= 10;
      static RfBurst burst;
      burst.radio = &radio; burst.len = len; burst.run = true; burst.done = false; burst.sent = 0;
      xTaskCreatePinnedToCore(rfBurstTask, "rfburst", 4096, &burst, 2, nullptr, 0);       // sul core 0: i toni girano sul core 1 e la trasmissione non toglie loro tempo
      delay(400);                                                                        // la trasmissione e' gia' in corso quando partono i toni
      tonePhase(audio, true);
      burst.run = false;
      for (int i = 0; i < 150 && !burst.done; i++) delay(20);
      Serial.printf("CFG AUDIO rf pkts=%u len=%u\n", static_cast<unsigned>(burst.sent), static_cast<unsigned>(len));
    }
  }
  audio.setVolumeStep(saved);
  Serial.println("CFG AUDIO fine");
}

// ---------------------------------------------------------------- PROVACODEC: 3 s di voce, ascolto senza e con Codec2
inline void codecTest(AudioIo& audio, vdb::DirectCodec& codec) {
  static int16_t* raw[kCodecFrames];                 // un blocco da 640 byte per frame: la memoria libera e' frammentata e un buffer unico da 48 kB non si trova
  const uint32_t freeBefore = ESP.getFreeHeap(), blockBefore = ESP.getMaxAllocHeap();
  if (codec.mode() != 0 && !codec.begin(0)) { Serial.println("CFG CODEC ERR Codec2 non parte"); return; }
  size_t allocated = 0;
  for (; allocated < kCodecFrames; allocated++) { raw[allocated] = static_cast<int16_t*>(malloc(kFrameSamples * sizeof(int16_t))); if (!raw[allocated]) break; }
  auto freeAll = [&]() { for (size_t i = 0; i < allocated; i++) free(raw[i]); allocated = 0; };
  if (allocated < kCodecFrames) {
    Serial.printf("CFG CODEC ERR memoria: %u frame su %u, libera %u, blocco massimo %u\n", static_cast<unsigned>(allocated), static_cast<unsigned>(kCodecFrames), static_cast<unsigned>(freeBefore), static_cast<unsigned>(blockBefore));
    freeAll();
    return;
  }
  uint8_t enc[kCodecFrames * 16];
  const size_t fb = codec.frameBytes();
  Serial.printf("[codec] memoria libera prima %u byte (blocco massimo %u), dopo l'allocazione %u\n", static_cast<unsigned>(freeBefore), static_cast<unsigned>(blockBefore), static_cast<unsigned>(ESP.getFreeHeap()));
  Serial.println("[codec] parla per 3 s dopo il bip");
  audio.beep(1000, 120);
  delay(350);                                        // il microfono tiene gli ultimi 200 ms prima dello start: cosi' non registra il bip
  audio.mic().start();
  size_t got = 0;
  const uint32_t t0 = millis();
  while (got < kCodecFrames && millis() - t0 < 6000) { if (!audio.mic().readFrame(raw[got])) { delay(3); continue; } got++; }
  audio.mic().stop();
  if (got < kCodecFrames) { freeAll(); Serial.printf("CFG CODEC ERR microfono: registrati solo %u frame\n", static_cast<unsigned>(got)); return; }
  const uint32_t e0 = millis();
  for (size_t i = 0; i < kCodecFrames; i++) codec.encode(raw[i], enc + i * fb);
  const uint32_t encMs = millis() - e0;
  auto accumulate = [](const int16_t* p, double& sq, int& pk) { for (size_t i = 0; i < kFrameSamples; i++) { sq += static_cast<double>(p[i]) * p[i]; const int a = p[i] < 0 ? -p[i] : p[i]; if (a > pk) pk = a; } };
  double sqRaw = 0, sqDec = 0; int pkRaw = 0, pkDec = 0;
  const int saved = audio.volumeStep();
  audio.setVolumeStep(5);                            // 0 dB
  Serial.println("[codec] ascolto 1: il microfono senza Codec2");
  delay(500);
  audio.resetBackEnd();
  for (size_t i = 0; i < kCodecFrames; i++) { accumulate(raw[i], sqRaw, pkRaw); audio.speaker().playFrame(raw[i]); }
  delay(900);
  Serial.println("[codec] ascolto 2: lo stesso audio con Codec2 3200");
  delay(500);
  audio.resetBackEnd();
  int16_t dec[kFrameSamples];                        // un frame alla volta: la decodifica avviene durante l'ascolto
  uint32_t decUs = 0;
  for (size_t i = 0; i < kCodecFrames; i++) { const uint32_t d0 = micros(); codec.decode(enc + i * fb, dec); decUs += micros() - d0; accumulate(dec, sqDec, pkDec); audio.speaker().playFrame(dec); }
  delay(900);
  audio.setVolumeStep(saved);
  const double n = static_cast<double>(kCodecFrames * kFrameSamples) * 32768.0 * 32768.0;
  Serial.printf("CFG CODEC raw=%.1f rawpeak=%d dec=%.1f decpeak=%d encms=%u decms=%u frames=%u\n", 10.0 * log10(sqRaw / n + 1e-12), pkRaw, 10.0 * log10(sqDec / n + 1e-12), pkDec,
                static_cast<unsigned>(encMs), static_cast<unsigned>(decUs / 1000), static_cast<unsigned>(kCodecFrames));
  freeAll();
  Serial.printf("[codec] memoria libera alla fine %u byte (prima %u)\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(freeBefore));
}

}  // namespace atest
}  // namespace v3
#endif
