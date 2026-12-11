// Il rapporto di ricezione del nodo V3: formato byte per byte come la v2 (encodeQualityReport) e conteggi del tracker.
#include <cstdio>
#include <cstring>
#include "../lib/voicecore/quality_report.cpp"
#include "../src/rx_quality.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FALLITO riga %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  using namespace v3::rq;
  // formato identico alla v2
  Report r; r.sf = 7; r.mode = 4; r.ended = true; r.snrValid = true; r.rxPackets = 38; r.missing = 1; r.crcErrors = 2; r.rssiAvg = -66; r.rssiMin = -80; r.snrAvg = 10.0f; r.snrMin = -2.25f;
  uint8_t a[kBytes]; CHECK(encode(r, a, sizeof a) == kBytes);
  lcr::QualityReport q; q.session = 0; q.sf = 7; q.mode = 4; q.ended = true; q.snrValid = true; q.rxPackets = 38; q.missing = 1; q.crcErrors = 2; q.rssiAvgDbm = -66; q.rssiMinDbm = -80; q.snrAvgDb = 10.0f; q.snrMinDb = -2.25f;
  uint8_t b[lcr::kQualityBytes]; CHECK(lcr::encodeQualityReport(q, b, sizeof b) == lcr::kQualityBytes);
  CHECK(memcmp(a, b, kBytes) == 0);
  lcr::QualityReport d; CHECK(lcr::decodeQualityReport(a, kBytes, d)); CHECK(d.rxPackets == 38 && d.missing == 1 && d.rssiAvgDbm == -66 && d.ended);
  // tracker: turno da 10 pacchetti, due persi (4 e 7), fine, rapporto dopo 1,5 s
  Tracker t; Report o; double now = 0; uint32_t crc = 5;
  for (int s = 0; s <= 9; s++) { if (s == 4 || s == 7) continue; if (s == 9) crc += 3; t.onPacket(static_cast<uint8_t>(s), s == 9, s == 0, -60 - s, true, 8.0 - s, crc, now); now += 0.3; }
  CHECK(!t.poll(now, &o)); CHECK(t.poll(now + 1.6, &o));
  CHECK(o.rxPackets == 8 && o.missing == 2 && o.ended && o.crcErrors == 3 && o.rssiMin == -69 && o.snrValid);
  CHECK(!t.poll(now + 5, &o));
  // inizio perso: il primo sentito e' il 3 -> mancano 3
  t.onPacket(3, false, true, -50, true, 5, 0, 100.0); t.onPacket(4, false, false, -50, true, 5, 0, 100.3);
  CHECK(!t.poll(102, &o)); CHECK(t.poll(104.5, &o)); CHECK(o.missing == 3 && o.rxPackets == 2 && !o.ended);
  // turno nuovo senza silenzio: chiude il precedente
  t.onPacket(0, false, true, -50, true, 5, 0, 200.0); t.onPacket(0, false, true, -40, true, 5, 0, 200.5);
  CHECK(t.poll(200.5, &o)); CHECK(o.rxPackets == 1);
  printf(fails ? "RX_QUALITY: %d errori\n" : "RX_QUALITY: ok\n", fails);
  return fails != 0;
}
