// I PUNTI DI POSIZIONE VERSO IL REFLECTOR (18/12/2026, docs/copertura-nodi-v3.md §7 punto 2): il nodo manda al reflector ogni BEACON di posizione sentito (chi, dove, RSSI, SNR, gradino, da quanti
// secondi) con REFL_POSIZIONE (refl_client.h). Se il reflector non e' collegato i punti restano nella coda del guscio (gli ultimi 16) e partono al ritorno della rete, con la loro eta'.
// Qui solo la logica, senza rete: `Src` e' il guscio (peekMobilePos / dropMobilePos), `Sink` il collegamento col reflector. Provata sul PC (tests/test_pos_uplink.cpp). STUDIO: mai su schede.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "refl_client.h"

namespace v3 {
namespace node {

struct PosSink {
  virtual ~PosSink() {}
  virtual bool online() = 0;
  virtual bool sendPosition(const refl::Posizione& p) = 0;        // false: non accettato (coda piena o collegamento giu'): il punto resta e si riprova
};

// Il frame dal punto raccolto dal guscio. RSSI arrotondato al dB, SNR al mezzo dB, eta' in secondi (al massimo 65535).
template <class M>
inline refl::Posizione makePosizione(const M& m, double now) {
  refl::Posizione p; std::memset(&p, 0, sizeof p);
  std::snprintf(p.mobile, sizeof(p.mobile), "%.8s", m.call);
  std::memcpy(p.pos, m.pos7, 7); p.rung = static_cast<uint8_t>(m.rung);
  const double r = std::floor(static_cast<double>(m.rssi) + 0.5); p.rssi = static_cast<int16_t>(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
  const double s = std::floor(static_cast<double>(m.snr) * 2.0 + 0.5); p.snr2 = static_cast<int8_t>(s < -128 ? -128 : s > 127 ? 127 : s);
  const double a = now - m.at; p.ageS = static_cast<uint16_t>(a < 0 ? 0 : a > 65535 ? 65535 : a);
  return p;
}

struct LinkSink {
  virtual ~LinkSink() {}
  virtual bool online() = 0;
  virtual bool sendLink(const refl::Collegamento& c) = 0;
};
// Collegamenti della voce diretta (19/12/2026): stessa logica dei punti, senza posizione.
template <class Src>
inline int pumpLinks(Src& src, LinkSink& sink, double now) {
  int sent = 0;
  typename Src::MobileLink m;
  while (sink.online() && src.peekMobileLink(&m)) {
    refl::Collegamento c; std::memset(&c, 0, sizeof c);
    std::snprintf(c.a, sizeof(c.a), "%.8s", m.a); std::snprintf(c.b, sizeof(c.b), "%.8s", m.b);
    const double r = std::floor(static_cast<double>(m.rssi) + 0.5); c.rssi = static_cast<int16_t>(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
    const double a = now - m.at; c.ageS = static_cast<uint16_t>(a < 0 ? 0 : a > 65535 ? 65535 : a);
    if (!sink.sendLink(c)) break;
    src.dropMobileLink(); sent++;
  }
  return sent;
}

// Un giro: manda i punti in coda finche' il reflector li accetta. Un punto senza posizione valida si scarta (al reflector non serve). Ritorna quanti ne sono partiti.
template <class Src>
inline int pumpPositions(Src& src, PosSink& sink, double now) {
  int sent = 0;
  typename Src::MobilePos m;
  while (sink.online() && src.peekMobilePos(&m)) {
    if (!m.valid) { src.dropMobilePos(); continue; }
    if (!sink.sendPosition(makePosizione(m, now))) break;
    src.dropMobilePos(); sent++;
  }
  return sent;
}

}  // namespace node
}  // namespace v3
