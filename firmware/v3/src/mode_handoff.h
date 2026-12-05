// Ritorno automatico alla voce (05/12/2026): se il modo Dati e' stato aperto da una richiesta in voce (data_request.h), la scheda torna in modo Voce da sola dopo 5 minuti senza trasmettere ne' ricevere.
// Il ritorno a comando resta sempre possibile dal menu («Passa alla VOCE») o con MODO VOCE, e annulla quello automatico. Logica pura, provata in tests/test_handoff.cpp.
#pragma once
#include <cstdint>

namespace v3 {
namespace handoff {

constexpr uint32_t kReturnIdleMs = 300000;     // 5 minuti
// La voce diretta V3 a scalini (menu «Alte prestazioni»): terzo modo del firmware (voice_direct.h); se false la richiesta non parte e, se arriva, si risponde NO.
constexpr bool kVoiceV3Available = true;

class AutoReturn {
 public:
  void arm(bool on, uint32_t nowMs) { armed_ = on; last_ = nowMs; }
  bool armed() const { return armed_; }
  // busy: la scheda sta trasmettendo o ricevendo (il tempo riparte). Vero quando e' ora di tornare in voce.
  bool due(uint32_t nowMs, bool busy) {
    if (!armed_) return false;
    if (busy) { last_ = nowMs; return false; }
    return static_cast<int32_t>(nowMs - last_) >= static_cast<int32_t>(kReturnIdleMs);
  }
  int secsLeft(uint32_t nowMs) const {
    if (!armed_) return 0;
    const int32_t e = static_cast<int32_t>(nowMs - last_);
    return e >= static_cast<int32_t>(kReturnIdleMs) ? 0 : static_cast<int>((kReturnIdleMs - static_cast<uint32_t>(e) + 999) / 1000);
  }
 private:
  bool armed_ = false;
  uint32_t last_ = 0;
};

}  // namespace handoff
}  // namespace v3
