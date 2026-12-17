// Misura del ciclo principale (17/12/2026, richiesta dell'autore): quanto dura al massimo un giro del loop (senza la pausa finale), quanti giri superano 50 ms e la durata media. Serve a vedere se le righe del
// diario sulla seriale (bloccanti a 115200 baud: circa 13 ms per una riga da 150 caratteri) o altro ritardano la radio. Nucleo senza dipendenze dalla scheda (tests/test_loop_stat.cpp).
#pragma once
#include <cstdint>

namespace v3 {

class LoopStat {
 public:
  static constexpr uint32_t kSlowUs = 50000;                       // un giro oltre 50 ms conta come «lento»
  void add(uint32_t busyUs) {
    if (busyUs > maxUs_) maxUs_ = busyUs;
    if (busyUs > kSlowUs) slow_++;
    sumUs_ += busyUs; n_++;
  }
  void reset() { maxUs_ = 0; slow_ = 0; sumUs_ = 0; n_ = 0; }
  uint32_t maxUs() const { return maxUs_; }
  uint32_t slow() const { return slow_; }
  uint32_t count() const { return n_; }
  uint32_t avgUs() const { return n_ ? static_cast<uint32_t>(sumUs_ / n_) : 0u; }
 private:
  uint32_t maxUs_ = 0, slow_ = 0, n_ = 0;
  uint64_t sumUs_ = 0;
};

}  // namespace v3
