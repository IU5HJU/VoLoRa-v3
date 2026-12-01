// Ora dai BEACON (02/12/2026): regola di adozione e di propagazione, riferimento Python tools/beacon_time.py (vettori in tests/vettori/beacon.txt). Solo PC.
// Un BEACON porta l'UTC dell'inizio della trasmissione, l'incertezza e i salti dalla sorgente; chi lo sente aggiunge la durata del frame in aria e un termine per salto.
#pragma once
#include <math.h>
#include <stdint.h>

#include "clock.h"
#include "mesh_group.h"

namespace v3 {

constexpr uint32_t kBeaconHopMs = 10;          // incertezza aggiunta a ogni salto (partenza e rilevamento del frame): da misurare su schede
constexpr uint8_t kBeaconMaxHops = 4;          // oltre, l'ora non si propaga
constexpr uint32_t kBeaconMaxSigmaTxMs = 1000; // con incertezza maggiore l'ora non va nel BEACON

// Cosa mettere in un BEACON che parte ora; false se non c'e' un'ora abbastanza buona.
inline bool beaconTimeToSend(const UtcClock& c, uint32_t nowMs, uint64_t* utcMs, uint16_t* sigmaMs, uint8_t* hops) {
  if (!c.valid()) return false;
  const uint32_t s = c.sigmaMs(nowMs);
  if (s > kBeaconMaxSigmaTxMs || c.hops() > kBeaconMaxHops) return false;
  *utcMs = c.utcMs(nowMs); *sigmaMs = static_cast<uint16_t>(s < 1 ? 1 : s); *hops = c.hops();
  return true;
}

// Un BEACON sentito: `airtimeMs` = durata del frame in aria, `nowMs` = fine ricezione sull'orologio locale. true se l'ora e' stata adottata.
inline bool onBeaconTime(UtcClock& c, const mesh::BeaconTime& b, double airtimeMs, uint32_t nowMs) {
  if (!b.hasTime || static_cast<uint32_t>(b.hops) + 1 > kBeaconMaxHops) return false;
  const uint64_t utcAtEnd = b.utcMs + static_cast<uint64_t>(ceil(airtimeMs));
  return c.set(utcAtEnd, ClockSource::Beacon, static_cast<uint32_t>(b.sigmaMs) + kBeaconHopMs, nowMs, static_cast<uint8_t>(b.hops + 1));
}

}  // namespace v3
