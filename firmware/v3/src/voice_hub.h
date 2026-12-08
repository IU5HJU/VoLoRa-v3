// Le due voci V3 del mobile con UN SOLO audio e UN SOLO Codec2 (08/12/2026): voce standard (Codec2 3200 bloccato, turni a PTT, tutti in ascolto) e voce diretta (sessione a due, Codec2 3200, 1200 e 700C).
// Si passa dall'una all'altra a caldo (setSub), senza riavvio: i due gusci condividono AudioIo e Codec2 e si attivano uno per volta. La voce V2 non c'e' piu'. Il modo Dati e' un altro modo del firmware
// (le immagini vogliono la RAM) e si raggiunge con il riavvio.
// Solo per ESP32 (Arduino), solo nei firmware con la voce (VL3_VOICE_V2): compilato dalla CI, NON provato su una scheda.
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <new>

#include "audio_io.h"
#include "radio_board.h"
#include "settings.h"
#include "voice_direct_board.h"
#include "voice_std_board.h"

namespace v3 {
namespace vhub {

constexpr int kSubStd = 1, kSubDirect = 2;       // come i modi del menu: 1 voce standard, 2 voce diretta

class Hub {
 public:
  bool ok() const { return ok_; }
  const char* failReason() const { return why_; }
  int sub() const { return sub_; }
  AudioIo* audio() { return audio_; }
  vsb::Board& standard() { return std_; }
  vdb::Board& direct() { return dir_; }
  bool talking() const { return sub_ == kSubStd ? std_.talking() : dir_.talking(); }
  // il menu non si apre mentre si parla, si ascolta o si chiama
  bool busy(double now) const { return sub_ == kSubStd ? std_.busy(now) : dir_.busy(); }

  // Dopo il Bluetooth e con il nominativo noto. sub: la voce con cui partire. pos7: posizione (locatore o GPS) da trasmettere sempre.
  bool begin(const char* call, const uint8_t* pos7, v3::img::BoardRadio* radio, long freqHz, int volumeStep, int micFloorDb, int sub) {
    Serial.printf("[voce] heap libero %u byte (blocco massimo %u)\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    audio_ = new (std::nothrow) AudioIo();                        // prima l'audio (buffer DMA e stack del task del microfono in blocchi grandi), poi il codec
    codec_ = new (std::nothrow) vdb::DirectCodec();
    if (!audio_ || !codec_) { why_ = "memoria"; return false; }
    if (!audio_->begin()) { why_ = "audio I2S"; Serial.println("ERRORE: l'audio I2S non parte (microfono e amplificatore collegati? memoria?)"); return false; }
    audio_->setVolumeStep(volumeStep);
    audio_->setMicFloor(micFloorDb);
    Serial.printf("[voce] heap libero dopo l'audio: %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
    if (!std_.beginShared(call, pos7, radio, freqHz, audio_, codec_) || !dir_.beginShared(call, pos7, radio, audio_, codec_)) { why_ = "gusci"; return false; }
    ok_ = true;
    sub_ = 0;
    return setSub(sub);
  }
  // Passa a caldo da una voce all'altra: la vecchia si ferma (microfono compreso), la nuova riparte da capo. false se la nuova non parte (resta la vecchia).
  bool setSub(int sub) {
    if (!ok_ || (sub != kSubStd && sub != kSubDirect)) return false;
    if (sub == sub_) return true;
    if (sub_ == kSubStd) std_.deactivate(); else if (sub_ == kSubDirect) dir_.deactivate();
    bool good = true;
    if (sub == kSubStd) good = std_.activate(); else dir_.activate();
    if (!good) { why_ = std_.failReason(); return false; }
    sub_ = sub;
    return true;
  }
  void setPosition(const uint8_t* pos7) { std_.setPosition(pos7); dir_.setPosition(pos7); }
  void setVolume(int step) { if (audio_) audio_->setVolumeStep(step); }
  void setMicFloor(int db) { if (audio_) audio_->setMicFloor(db); }
  // Un giro del ciclo principale. pttDown: il tasto PTT e' premuto.
  void loop(uint32_t ms, double now, bool pttDown) {
    if (!ok_) return;
    if (sub_ == kSubStd) std_.loop(ms, now, pttDown); else if (sub_ == kSubDirect) dir_.loop(ms, now, pttDown);
  }

 private:
  bool ok_ = false;
  const char* why_ = "";
  int sub_ = 0;
  AudioIo* audio_ = nullptr;
  vdb::DirectCodec* codec_ = nullptr;
  vsb::Board std_;
  vdb::Board dir_;
};

}  // namespace vhub
}  // namespace v3
#endif
