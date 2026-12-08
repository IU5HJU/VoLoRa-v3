// Guscio della voce diretta V3 (05/12/2026): microfono, Codec2 (3200, 1200 e 700C), altoparlante e radio sui gradini della scala, attorno alla sessione di voice_direct.h.
// Dal 08/12/2026 l'audio e il Codec2 sono condivisi con la voce standard (voice_hub.h): il guscio non li crea, li riceve; si attiva e si disattiva a caldo, senza riavvio.
// Solo per ESP32 (Arduino), solo nei firmware con la voce (VL3_VOICE_V2): compilato dalla CI, NON provato su una scheda. La voce V2 non c'e' piu'.
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <codec2.h>
#include <new>

#include "audio_io.h"
#include "radio_board.h"
#include "voice_direct.h"

namespace v3 {
namespace vdb {

// Codec2 nei tre modi della scala: ogni frame del microfono e' di 40 ms (320 campioni a 8 kHz); 3200 sono due blocchi da 20 ms da 8 byte (16 byte), 1200 un blocco da 6 byte, 700C un blocco da 4 byte (28 bit utili).
class DirectCodec {
 public:
  ~DirectCodec() { end(); }
  bool begin(int mode) {
    end();
    c2_ = codec2_create(mode == 0 ? CODEC2_MODE_3200 : mode == 1 ? CODEC2_MODE_1200 : CODEC2_MODE_700C);
    if (!c2_) return false;
    mode_ = mode;
    blockSamples_ = static_cast<size_t>(codec2_samples_per_frame(c2_));
    blockBytes_ = static_cast<size_t>(codec2_bytes_per_frame(c2_));
    if (blockSamples_ == 0 || 320 % blockSamples_ != 0) { end(); return false; }
    blocks_ = 320 / blockSamples_;
    return blocks_ * blockBytes_ <= sizeof(tmp_);
  }
  void end() { if (c2_) { codec2_destroy(c2_); c2_ = nullptr; } }
  int mode() const { return mode_; }
  size_t frameBytes() const { return blocks_ * blockBytes_; }
  void encode(const int16_t* pcm, uint8_t* out) {
    for (size_t b = 0; b < blocks_; b++) codec2_encode(c2_, out + b * blockBytes_, const_cast<int16_t*>(pcm) + b * blockSamples_);
  }
  void decode(const uint8_t* in, int16_t* pcm) {
    for (size_t b = 0; b < blocks_; b++) codec2_decode(c2_, pcm + b * blockSamples_, in + b * blockBytes_);
  }
 private:
  struct CODEC2* c2_ = nullptr;
  int mode_ = -1;
  size_t blockSamples_ = 160, blockBytes_ = 8, blocks_ = 2;
  uint8_t tmp_[32];
};

class Board {
 public:
  bool ok() const { return ok_; }
  const char* failReason() const { return why_; }
  vd::Session& session() { return sess_; }
  AudioIo* audio() { return audio_; }
  bool talking() const { return talking_; }
  bool playing() const { return playing_; }
  uint32_t txPackets() const { return txPackets_; }
  uint32_t rxPackets() const { return rxPackets_; }
  uint32_t decodeMaxUs() const { return decMaxUs_; }
  uint32_t encodeMaxUs() const { return encMaxUs_; }

  // Con il nominativo noto. L'audio e il Codec2 sono del chiamante (voice_hub.h). pos7: posizione (locatore o GPS) da trasmettere sempre.
  bool beginShared(const char* call, const uint8_t* pos7, v3::img::BoardRadio* radio, AudioIo* audio, DirectCodec* codec) {
    radio_ = radio; audio_ = audio; codec_ = codec;
    snprintf(call_, sizeof(call_), "%.9s", call); memcpy(pos_, pos7, 7);
    ok_ = radio_ && audio_ && codec_;
    if (!ok_) why_ = "memoria";
    return ok_;
  }
  // La voce diretta diventa quella in uso (a caldo): sessione da capo, radio a R10 (gradino della chiamata) al giro dopo.
  void activate() {
    sess_.begin(call_, pos_);
    rung_ = -1;
    talking_ = pttHeld_ = playing_ = haveRx_ = false; nFrames_ = 0; idx_ = 0; lostFrames_ = 0;
  }
  // Un'altra voce prende il posto: se si stava parlando il microfono si ferma.
  void deactivate() {
    if (talking_) audio_->mic().stop();
    talking_ = playing_ = false;
  }
  bool busy() const { return talking_ || playing_ || sess_.rxOver() || sess_.state() == vd::State::Calling; }
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); sess_.setPos(pos7); }

  // Un giro del ciclo principale. pttDown: il tasto PTT e' premuto.
  void loop(uint32_t ms, double now, bool pttDown) {
    if (!ok_) return;
    audio_->loop(ms);
    // 1) quello che la sessione ha da trasmettere (chiamata, risposta, conferma, uscita); il gradino cambia DOPO la trasmissione
    vd::Out o;
    if (sess_.poll(now, &o) && o.tx) { radio_->benchSend(o.frame, o.n); Serial.printf("[voce V3] sessione: frame %u byte a R%d\n", static_cast<unsigned>(o.n), rung_); }
    applyRung();
    // 2) la radio
    uint8_t buf[vd::kMaxFrame + 8]; double rssi = 0, snr = 0;
    const size_t n = radio_->benchPollRx(buf, sizeof(buf), &rssi, &snr);
    if (n) { rxPackets_++; sess_.onFrame(buf, n, rssi, snr, rung_, now); }
    sess_.tick(now);
    applyRung();
    // 3) il PTT
    handlePtt(pttDown, now);
    // 4) la voce ricevuta
    playback();
  }

 private:
  void applyRung() {
    const int r = sess_.rungNow();
    if (r != rung_) {
      const bool ok = radio_->benchSetRung(r);
      Serial.printf("[voce V3] gradino R%d%s\n", r, ok ? "" : " (ERRORE della radio)");
      rung_ = r;
    }
    const int m = sess_.state() == vd::State::Connected ? sess_.mode() : -1;
    if (m >= 0 && codec_->mode() != m) {
      if (!codec_->begin(m)) Serial.printf("[voce V3] ERRORE: Codec2 non parte nel modo %s\n", vd::modeInfo(m).name);
      else Serial.printf("[voce V3] modo %s (R%d), heap libero %u byte\n", vd::modeInfo(m).name, vd::modeInfo(m).rung, static_cast<unsigned>(ESP.getFreeHeap()));
    }
  }
  void sendPacket(bool last) {
    const int m = sess_.mode();
    uint8_t audio[vd::kMaxAudio];
    if (m == 2) vd::pack700c(frames_, audio); else memcpy(audio, frames_, static_cast<size_t>(vd::modeInfo(m).audioBytes));
    uint8_t f[vd::kMaxFrame];
    const size_t len = sess_.txPacket(audio, static_cast<size_t>(vd::modeInfo(m).audioBytes), last, f, sizeof(f));
    if (len) { radio_->benchSend(f, len); txPackets_++; }
  }
  void handlePtt(bool pttDown, double now) {
    if (!talking_ && pttDown && !pttHeld_) {
      pttHeld_ = true;
      if (sess_.state() == vd::State::Connected && codec_->mode() == sess_.mode() && sess_.startOver(now)) {
        talking_ = true; nFrames_ = 0; playing_ = false; haveRx_ = false;
        audio_->mic().start();
        Serial.println("[voce V3] PTT: parlo");
      } else Serial.println("[voce V3] PTT ignorato (non collegato o l'altra mobile sta parlando)");
    }
    if (!pttDown) pttHeld_ = false;
    if (!talking_) return;
    const size_t fb = codec_->frameBytes();
    int16_t pcm[320];
    while (audio_->mic().readFrame(pcm)) {
      const uint32_t t0 = micros();
      codec_->encode(pcm, frames_ + static_cast<size_t>(nFrames_) * fb);
      const uint32_t dt = micros() - t0; if (dt > encMaxUs_) encMaxUs_ = dt;
      if (++nFrames_ == vd::kFramesPerPacket) { sendPacket(false); nFrames_ = 0; }
      if (!pttDown) break;
    }
    if (!pttDown) {                                                   // rilascio: si svuota quello che il microfono ha ancora, si completa il pacchetto con silenzio e si manda con «ultimo»
      int16_t zero[320] = {0};
      while (audio_->mic().readFrame(pcm)) {
        codec_->encode(pcm, frames_ + static_cast<size_t>(nFrames_) * fb);
        if (++nFrames_ == vd::kFramesPerPacket) { sendPacket(false); nFrames_ = 0; }
      }
      audio_->mic().stop();
      if (nFrames_ > 0) { while (nFrames_ < vd::kFramesPerPacket) { codec_->encode(zero, frames_ + static_cast<size_t>(nFrames_) * fb); nFrames_++; } sendPacket(true); nFrames_ = 0; }
      else { sess_.endOver(); }                                       // niente da mandare (pacchetto gia' uscito): l'over finisce senza il flag; chi ascolta chiude per silenzio
      talking_ = false;
      Serial.printf("[voce V3] PTT rilasciato: %u pacchetti trasmessi\n", static_cast<unsigned>(txPackets_));
    }
  }
  void playback() {
    if (talking_) return;
    if (!playing_) {
      vd::RxAudio ra;
      if (!sess_.popAudio(&ra)) return;
      if (codec_->mode() != sess_.mode()) return;
      const int m = sess_.mode();
      if (m == 2) vd::unpack700c(ra.data, rx_); else memcpy(rx_, ra.data, ra.n);
      lostFrames_ = ra.lostBefore * vd::kFramesPerPacket;
      idx_ = 0; playing_ = true;
      if (ra.first) audio_->resetPlayStats();
    }
    // un frame da 40 ms per giro: fra l'uno e l'altro si torna a sentire la radio
    if (lostFrames_ > 0) { audio_->speaker().playLost(); lostFrames_--; return; }
    int16_t pcm[320];
    const uint32_t t0 = micros();
    codec_->decode(rx_ + static_cast<size_t>(idx_) * codec_->frameBytes(), pcm);
    const uint32_t dt = micros() - t0; if (dt > decMaxUs_) decMaxUs_ = dt;
    audio_->speaker().playFrame(pcm);
    if (++idx_ >= vd::kFramesPerPacket) playing_ = false;
  }

  bool ok_ = false;
  const char* why_ = "";
  v3::img::BoardRadio* radio_ = nullptr;
  AudioIo* audio_ = nullptr;
  DirectCodec* codec_ = nullptr;
  char call_[10] = "";
  uint8_t pos_[7] = {0};
  vd::Session sess_;
  int rung_ = -1;
  bool talking_ = false, pttHeld_ = false, playing_ = false, haveRx_ = false;
  int nFrames_ = 0, idx_ = 0, lostFrames_ = 0;
  uint8_t frames_[vd::kFramesPerPacket * 16];       // 12 frame codificati (al massimo 16 byte l'uno)
  uint8_t rx_[vd::kFramesPerPacket * 16];
  uint32_t txPackets_ = 0, rxPackets_ = 0, decMaxUs_ = 0, encMaxUs_ = 0;
};

}  // namespace vdb
}  // namespace v3
#endif
