// Orologio UTC della scheda (30/11/2026): serve ai turni dall'orologio (GRUPPO, ping-pong, slot dei beacon e delle risposte). La scheda non ha un RTC preciso: l'ora le arriva
// dal GPS di bordo (T-Beam) oppure, se la scheda e' collegata al cellulare via Bluetooth, dall'ora del cellulare (NTP o GPS del telefono); vale la sorgente con l'INCERTEZZA MINORE
// in quel momento. L'incertezza di una sorgente cresce con il tempo (deriva del quarzo, 20 ppm) e una sorgente piu' precisa e piu' recente prende il posto della vecchia.
// Nucleo senza dipendenze dalla scheda: provato sul PC (tests/test_clock.cpp). STUDIO: mai provato su una scheda.
#pragma once
#include <cstdint>

namespace v3 {

enum class ClockSource : uint8_t { None = 0, Phone = 1, PhoneGps = 2, BoardGps = 3, Beacon = 4, Ntp = 5 };   // 1: ora di sistema del telefono (NTP o GPS del sistema), 2: ora del fix GPS letta dall'app, 3: GPS di bordo, 4: BEACON di un'altra stazione (02/12/2026)

constexpr uint32_t kClockDriftPpm = 20;          // deriva del quarzo dell'ESP32 (valore di lavoro, da misurare)
constexpr uint16_t kClockSigmaPhoneMs = 100;     // incertezza di partenza dichiarata per l'ora di sistema del telefono (NTP)
constexpr uint16_t kClockSigmaPhoneGpsMs = 50;   // ... per l'ora del fix GPS letta dall'app
constexpr uint16_t kClockSigmaBoardGpsMs = 300;  // ... per l'ora NMEA del GPS di bordo senza PPS (ritardo della seriale)
constexpr uint16_t kClockSigmaNtpMs = 100;        // ... per l'ora NTP del nodo (SNTP via Wi-Fi, 11/12/2026: valore prudente, da misurare)
constexpr uint16_t kClockSigmaBoardGpsPpsMs = 5; // ... per il GPS di bordo con il PPS (fronte annotato con il millis(), pochi millisecondi)
constexpr uint32_t kClockGuardSigmas = 5;        // guardia dei turni: 5 sigma (decisione del 26/11/2026)

class UtcClock {
 public:
  // Una nuova ora: `utcMs` millisecondi Unix, `sigmaMs` incertezza dichiarata, `nowMs` millis() della scheda al momento della misura. Ritorna true se e' stata adottata
  // (incertezza minore o uguale a quella che l'orologio ha ora, a parita' vince la piu' recente).
  bool set(uint64_t utcMs, ClockSource src, uint32_t sigmaMs, uint32_t nowMs, uint8_t hops = 0) {
    if (src == ClockSource::None || sigmaMs == 0) return false;
    if (sigmaMs > 600000u) sigmaMs = 600000u;
    if (valid_ && sigmaMs > sigmaMs_now(nowMs)) return false;
    utc_ = utcMs; src_ = src; sigma0_ = sigmaMs; setAt_ = nowMs; valid_ = true; hops_ = hops;
    return true;
  }
  bool valid() const { return valid_; }
  uint8_t hops() const { return valid_ ? hops_ : 0; }      // salti dalla sorgente dell'ora (0 = sorgente propria)
  ClockSource source() const { return valid_ ? src_ : ClockSource::None; }
  // Ora UTC attuale in millisecondi Unix (0 se non c'e' un'ora).
  uint64_t utcMs(uint32_t nowMs) const { return valid_ ? utc_ + static_cast<uint32_t>(nowMs - setAt_) : 0; }
  // Incertezza attuale (arrotondata per eccesso, ms): quella dichiarata piu' la deriva dall'ultima impostazione.
  uint32_t sigmaMs(uint32_t nowMs) const { return valid_ ? sigmaMs_now(nowMs) : 0xFFFFFFFFu; }
  uint32_t ageMs(uint32_t nowMs) const { return valid_ ? static_cast<uint32_t>(nowMs - setAt_) : 0; }
  // Guardia di un turno: 5 sigma (almeno 20 ms). Senza ora vale un valore alto (turni inutilizzabili).
  uint32_t guardMs(uint32_t nowMs) const { const uint32_t s = sigmaMs(nowMs); return s == 0xFFFFFFFFu ? 0xFFFFFFFFu : (s * kClockGuardSigmas < 20 ? 20 : s * kClockGuardSigmas); }
  // Inizio del prossimo turno: il primo multiplo di `periodMs` dopo `utcMs` (per gli slot dall'orologio).
  static uint64_t nextBoundaryMs(uint64_t utcMs, uint32_t periodMs) { return periodMs ? (utcMs / periodMs + 1) * periodMs : utcMs; }

 private:
  uint32_t sigmaMs_now(uint32_t nowMs) const {
    const uint64_t drift = (static_cast<uint64_t>(static_cast<uint32_t>(nowMs - setAt_)) * kClockDriftPpm + 999999u) / 1000000u;   // ms, per eccesso
    return static_cast<uint32_t>(sigma0_ + drift);
  }
  bool valid_ = false;
  uint64_t utc_ = 0;
  ClockSource src_ = ClockSource::None;
  uint32_t sigma0_ = 0, setAt_ = 0;
  uint8_t hops_ = 0;
};

}  // namespace v3
