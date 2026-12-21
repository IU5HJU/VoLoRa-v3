// Ricerca della velocita' della seriale del GPS (20/12/2026): se dal GPS arrivano caratteri ma nessuna frase NMEA valida (checksum giusto) per un po', probabilmente la velocita' non e' 9600:
// si prova la successiva dell'elenco; appena arriva una frase valida ci si ferma. Solo logica (nessun Arduino): si prova sul PC (tests/test_gps_autobaud.cpp).
// Con zero caratteri non si cambia niente: il problema e' l'alimentazione o il cavo, non la velocita'.
#pragma once
#include <cstdint>

namespace v3 {

class GpsAutoBaud {
 public:
  static constexpr uint32_t kWaitMs = 12000;                 // quanto si aspetta una frase valida a ogni velocita'
  static constexpr int kCount = 5;
  static uint32_t rate(int i) { static const uint32_t r[kCount] = {9600, 38400, 115200, 57600, 4800}; return r[i % kCount]; }
  void start(uint32_t nowMs) { idx_ = 0; sinceMs_ = nowMs; charsAtStart_ = 0; found_ = false; tried_ = 1; }
  uint32_t current() const { return rate(idx_); }
  bool found() const { return found_; }
  int tried() const { return tried_; }
  // Da chiamare ogni secondo circa. chars = caratteri letti dall'accensione, sentences = frasi valide dall'accensione. Ritorna la nuova velocita' da applicare, 0 se non si cambia.
  uint32_t poll(uint32_t nowMs, uint32_t chars, uint32_t sentences) {
    if (found_) return 0;
    if (sentences > 0) { found_ = true; return 0; }
    if (static_cast<uint32_t>(nowMs - sinceMs_) < kWaitMs) return 0;
    if (chars == charsAtStart_) { sinceMs_ = nowMs; return 0; }      // nessun carattere nuovo: non e' un problema di velocita'
    idx_ = (idx_ + 1) % kCount; tried_++;
    sinceMs_ = nowMs; charsAtStart_ = chars;
    return rate(idx_);
  }
 private:
  int idx_ = 0, tried_ = 0; uint32_t sinceMs_ = 0, charsAtStart_ = 0; bool found_ = false;
};

}  // namespace v3
