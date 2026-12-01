// Impulso al secondo (PPS) del GPS: segna l'inizio esatto del secondo e la frase RMC con l'ora di quel secondo arriva DOPO l'impulso (u-blox: da qualche decina a qualche centinaio di
// millisecondi). Se la scheda annota il millis() del fronte dell'impulso, l'ora UTC di quel momento e' l'ora della frase RMC successiva: incertezza di pochi millisecondi invece dei
// 300 ms dell'ora NMEA letta dalla seriale. Nucleo senza dipendenze dalla scheda: provato sul PC (tests/test_pps.cpp). STUDIO: mai provato su una scheda.
#pragma once
#include <cstdint>

namespace v3 {

constexpr uint32_t kPpsPeriodMs = 1000, kPpsToleranceMs = 25;   // due impulsi consecutivi devono distare 1 s +- 25 ms per contare come PPS vero (altrimenti e' rumore)
constexpr uint32_t kPpsMaxSentenceDelayMs = 950;                // la frase deve arrivare entro questo tempo dopo l'impulso (altrimenti e' del secondo dopo)

class PpsTracker {
 public:
  // Un fronte dell'impulso al millis() `ms` (chiamato dal loop con il valore letto dall'interrupt).
  void edge(uint32_t ms) {
    if (haveLast_) {
      const uint32_t d = ms - last_;
      regular_ = (d + kPpsToleranceMs >= kPpsPeriodMs && d <= kPpsPeriodMs + kPpsToleranceMs) ? (regular_ < 255 ? regular_ + 1 : 255) : 0;
    }
    last_ = ms;
    haveLast_ = true;
    count_++;
  }
  // Arriva una frase RMC (ora UTC del secondo appena iniziato) al millis() `nowMs`. Se c'e' un impulso regolare appena prima, ritorna true e in `*atMs` il millis() dell'impulso
  // (a quell'istante l'ora UTC e' proprio quella della frase).
  bool pair(uint32_t nowMs, uint32_t* atMs) const {
    if (!haveLast_ || regular_ < 2) return false;
    const uint32_t age = nowMs - last_;
    if (age > kPpsMaxSentenceDelayMs) return false;
    *atMs = last_;
    return true;
  }
  uint32_t count() const { return count_; }
  bool regular() const { return regular_ >= 2; }

 private:
  bool haveLast_ = false;
  uint32_t last_ = 0, count_ = 0;
  uint8_t regular_ = 0;      // impulsi consecutivi a distanza giusta
};

}  // namespace v3
