// Rapporto di ricezione del nodo V3 per il reflector (come nella v2: lib/voicecore/quality_report.h).
// Il nodo sente un turno in radio e lo manda al reflector; RSSI e SNR sono misure locali e nei pacchetti non ci sono. A fine turno il nodo manda un
// datagramma firmato kNodeQuality (19 byte, stesso formato della v2, versione 1) e il reflector distingue problemi di radio da problemi di rete.
// Differenze dal v2: i pacchetti V3 non hanno l'id di sessione (nel rapporto 0), il modo voce e' 4 (standard), l'SF e' quello della radio (7).
// Solo logica, senza rete ne' orologio (tests/test_rx_quality.cpp, confronto con encodeQualityReport della v2).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cmath>

namespace v3 {
namespace rq {

constexpr size_t kBytes = 19;
constexpr double kEndHangS = 1.5;        // dopo il pacchetto di fine
constexpr double kSilenceHangS = 4.0;    // senza il pacchetto di fine

struct Report {
  uint8_t sf = 7, mode = 4;
  bool ended = false, snrValid = false;
  uint16_t rxPackets = 0, missing = 0;
  uint8_t crcErrors = 0;
  int16_t rssiAvg = 0, rssiMin = 0;
  float snrAvg = 0, snrMin = 0;
};

inline void put16(uint8_t* p, uint16_t v) { p[0] = static_cast<uint8_t>(v >> 8); p[1] = static_cast<uint8_t>(v); }
inline uint8_t quarterDb(float db) { long q = std::lround(db * 4.0f); if (q > 127) q = 127; if (q < -128) q = -128; return static_cast<uint8_t>(static_cast<int8_t>(q)); }
inline size_t encode(const Report& r, uint8_t* out, size_t cap) {
  if (cap < kBytes) return 0;
  out[0] = 1; put16(out + 1, 0); out[3] = r.sf; out[4] = r.mode;
  out[5] = static_cast<uint8_t>((r.ended ? 1 : 0) | (r.snrValid ? 2 : 0));
  put16(out + 6, r.rxPackets); put16(out + 8, r.missing); out[10] = r.crcErrors;
  put16(out + 11, static_cast<uint16_t>(r.rssiAvg)); put16(out + 13, static_cast<uint16_t>(r.rssiMin));
  out[15] = quarterDb(r.snrAvg); out[16] = quarterDb(r.snrMin);
  put16(out + 17, 0);
  return kBytes;
}

class Tracker {
 public:
  void setSf(uint8_t sf) { sf_ = sf; }
  // Un pacchetto originale sentito in aria e mandato in rete. 'newTurn': il ricevitore di turni dice che e' l'inizio di un turno nuovo.
  // 'crcTotal': errori CRC totali della radio.
  void onPacket(uint8_t seq, bool last, bool newTurn, double rssi, bool snrValid, double snr, uint32_t crcTotal, double now) {
    if (active_ && newTurn) finish();
    if (!active_) {
      active_ = true; n_ = 0; missing_ = seq; snrN_ = 0; rssiSum_ = snrSum_ = 0; ended_ = false; crcStart_ = crcTotal; rssiMin_ = 0; snrMin_ = 0;   // se l'inizio e' andato perso mancano i primi (seq)
    } else {
      const unsigned d = static_cast<uint8_t>(seq - lastSeq_);
      if (d >= 2 && d < 128) missing_ += d - 1;
    }
    lastSeq_ = seq; lastT_ = now; crcLast_ = crcTotal;
    const int r = static_cast<int>(std::lround(rssi));
    if (n_ == 0 || r < rssiMin_) rssiMin_ = r;
    rssiSum_ += r; n_++;
    if (snrValid) { if (snrN_ == 0 || snr < snrMin_) snrMin_ = static_cast<float>(snr); snrSum_ += snr; snrN_++; }
    if (last) ended_ = true;
  }
  // true se c'e' un rapporto pronto
  bool poll(double now, Report* out) {
    if (active_ && now - lastT_ >= (ended_ ? kEndHangS : kSilenceHangS)) finish();
    if (!ready_) return false;
    ready_ = false; *out = rep_; return true;
  }
  bool active() const { return active_; }

 private:
  void finish() {
    active_ = false; if (n_ == 0) return;
    Report r; r.sf = sf_; r.ended = ended_;
    r.rxPackets = static_cast<uint16_t>(n_ > 65535 ? 65535 : n_);
    r.missing = static_cast<uint16_t>(missing_ > 65535 ? 65535 : missing_);
    const uint32_t c = crcLast_ - crcStart_; r.crcErrors = static_cast<uint8_t>(c > 255 ? 255 : c);
    r.rssiAvg = static_cast<int16_t>(std::lround(rssiSum_ / n_)); r.rssiMin = static_cast<int16_t>(rssiMin_);
    r.snrValid = snrN_ > 0; if (r.snrValid) { r.snrAvg = static_cast<float>(snrSum_ / snrN_); r.snrMin = snrMin_; }
    rep_ = r; ready_ = true;
  }
  uint8_t sf_ = 7; bool active_ = false, ready_ = false, ended_ = false;
  Report rep_; uint8_t lastSeq_ = 0; uint32_t n_ = 0, missing_ = 0, snrN_ = 0, crcStart_ = 0, crcLast_ = 0;
  double rssiSum_ = 0, snrSum_ = 0, lastT_ = 0; int rssiMin_ = 0; float snrMin_ = 0;
};

}  // namespace rq
}  // namespace v3
