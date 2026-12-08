// Guscio della voce standard V3 per il MOBILE (08/12/2026): microfono, Codec2 3200, altoparlante e radio a R5 attorno alla stazione di voice_std_station.h (turni a PTT, tutti in ascolto, nessuna negoziazione).
// L'audio e il Codec2 sono condivisi con la voce diretta (voice_hub.h): il guscio li riceve e si attiva e disattiva a caldo, senza riavvio.
// Solo per ESP32 (Arduino), solo nei firmware con la voce (VL3_VOICE_V2): compilato dalla CI, NON provato su una scheda. Il NODO non usa questo file:
// il ripetitore ritrasmette i pacchetti cosi' come sono (voice_std_station.h, ruolo Node) e non ha bisogno di Codec2 ne' dell'audio.
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <new>

#include "audio_io.h"
#include "radio_board.h"
#include "voice_direct_board.h"                     // DirectCodec (Codec2 3200/1200/700C): qui solo il 3200
#include "voice_std_station.h"

namespace v3 {
namespace vsb {

constexpr int kRung = 5;                            // 3200 a R5, unico gradino

// La radio della scheda come porta della stazione.
class BoardPort : public vs::RadioPort {
 public:
  explicit BoardPort(v3::img::BoardRadio* r) : r_(r) {}
  bool send(const uint8_t* f, size_t n) override { return r_->benchSend(f, n); }
  size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) override { return r_->benchPollRx(buf, cap, rssi, snr); }
  bool busy() override { return r_->channelBusyV2(); }
 private:
  v3::img::BoardRadio* r_;
};

class Board {
 public:
  bool ok() const { return ok_; }
  const char* failReason() const { return why_; }
  vs::Station& station() { return st_; }
  AudioIo* audio() { return audio_; }
  bool talking() const { return st_.talking() || st_.finishing(); }
  uint32_t decodeMaxUs() const { return decMaxUs_; }
  uint32_t encodeMaxUs() const { return encMaxUs_; }

  // Con il nominativo noto. L'audio e il Codec2 sono del chiamante (voice_hub.h). pos7: posizione (locatore o GPS) da trasmettere sempre.
  bool beginShared(const char* call, const uint8_t* pos7, v3::img::BoardRadio* radio, long freqHz, AudioIo* audio, DirectCodec* codec) {
    radio_ = radio; audio_ = audio; codec_ = codec; freqHz_ = freqHz;
    snprintf(call_, sizeof(call_), "%.9s", call); memcpy(pos_, pos7, 7);
    if (!port_) port_ = new (std::nothrow) BoardPort(radio);
    ok_ = radio_ && audio_ && codec_ && port_;
    if (!ok_) why_ = "memoria";
    return ok_;
  }
  // La voce standard diventa quella in uso (a caldo): stazione da capo, Codec2 3200 e radio a R5.
  bool activate() {
    st_ = vs::Station();
    st_.begin(vs::Station::Role::Mobile, call_, pos_, port_, freqHz_);
    micOn_ = pttHeld_ = playing_ = false; idx_ = 0; lostFrames_ = 0; rxFrames_ = 0;
    if (codec_->mode() != 0 && !codec_->begin(0)) { why_ = "Codec2"; Serial.println("ERRORE: Codec2 3200 non parte (memoria?)"); return false; }
    if (!radio_->benchSetRung(kRung)) { why_ = "radio"; Serial.println("ERRORE: la radio non va al gradino R5"); return false; }
    Serial.printf("[voce std] attiva: 3200 a R5, heap libero %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
    return true;
  }
  // Un'altra voce prende il posto: se si stava parlando il microfono si ferma.
  void deactivate() {
    if (micOn_) audio_->mic().stop();
    micOn_ = playing_ = false;
  }
  bool busy(double now) const { return micOn_ || st_.finishing() || playing_ || st_.rxOpen(now); }
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); st_.setPosition(pos7); }

  // Un giro del ciclo principale. pttDown: il tasto PTT e' premuto.
  void loop(uint32_t ms, double now, bool pttDown) {
    if (!ok_) return;
    audio_->loop(ms);
    st_.loop(now);
    handlePtt(pttDown, now);
    playback();
  }

 private:
  void handlePtt(bool pttDown, double now) {
    if (!micOn_ && pttDown && !pttHeld_) {
      pttHeld_ = true;
      if (st_.pttStart(now)) { micOn_ = true; playing_ = false; audio_->mic().start(); Serial.println("[voce std] PTT: parlo"); }
      else Serial.println("[voce std] PTT ignorato (canale occupato o si sta ascoltando un turno)");
    }
    if (!pttDown) pttHeld_ = false;
    if (!micOn_) return;
    int16_t pcm[320]; uint8_t enc[vs::kFrameBytes];
    while (audio_->mic().readFrame(pcm)) {
      const uint32_t t0 = micros();
      codec_->encode(pcm, enc);
      const uint32_t dt = micros() - t0; if (dt > encMaxUs_) encMaxUs_ = dt;
      st_.micFrame(enc, now);
      if (!st_.talking()) break;                                   // turno massimo raggiunto: chiuso dalla stazione
      if (!pttDown) break;
    }
    if (!pttDown || !st_.talking()) {                              // rilascio (o fine del turno massimo): si svuota quello che il microfono ha ancora e si chiude
      while (st_.talking() && audio_->mic().readFrame(pcm)) { codec_->encode(pcm, enc); st_.micFrame(enc, now); }
      audio_->mic().stop();
      st_.pttEnd(now);                                             // no-op se la stazione ha gia' chiuso da sola
      micOn_ = false;
      Serial.printf("[voce std] PTT rilasciato: %u pacchetti trasmessi\n", static_cast<unsigned>(st_.txPackets()));
    }
  }
  void playback() {
    if (micOn_) return;
    if (!playing_) {
      vs::RxPacket p;
      if (!st_.popAudio(&p)) return;
      memcpy(rx_, p.data, static_cast<size_t>(p.n));
      rxFrames_ = p.n / vs::kFrameBytes;
      lostFrames_ = p.lostBefore * vs::kFramesPerPacket;
      idx_ = 0; playing_ = true;
      if (p.first) audio_->resetPlayStats();
    }
    // un frame da 40 ms per giro: fra l'uno e l'altro si torna a sentire la radio
    if (lostFrames_ > 0) { audio_->speaker().playLost(); lostFrames_--; return; }
    int16_t pcm[320];
    const uint32_t t0 = micros();
    codec_->decode(rx_ + static_cast<size_t>(idx_) * vs::kFrameBytes, pcm);
    const uint32_t dt = micros() - t0; if (dt > decMaxUs_) decMaxUs_ = dt;
    audio_->speaker().playFrame(pcm);
    if (++idx_ >= rxFrames_) playing_ = false;
  }

  bool ok_ = false;
  const char* why_ = "";
  BoardPort* port_ = nullptr;
  AudioIo* audio_ = nullptr;
  vdb::DirectCodec* codec_ = nullptr;
  long freqHz_ = 0;
  char call_[10] = "";
  uint8_t pos_[7] = {0};
  vs::Station st_;
  bool micOn_ = false, pttHeld_ = false, playing_ = false;
  int idx_ = 0, lostFrames_ = 0, rxFrames_ = 0;
  uint8_t rx_[vs::kAudioBytes];
  uint32_t decMaxUs_ = 0, encMaxUs_ = 0;
};

}  // namespace vsb
}  // namespace v3
#endif
