// Avvio del ping-pong dentro le Station (medium.h): S manda OFFER con ruoli e GRUPPO, i ripetitori aprono da soli la sessione con D, D passa al gradino del ping-pong da solo.
// Nessuna OFFER consegnata a mano: tutto passa dalla radio. Solo PC.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include "sim_world_n.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr double kBaseUtc = 1796134800.0;

struct Out { bool ok = false; double t = 0; int members = 0; bool setupFailed = false; };

static Out run(int m, double margin, int size, uint64_t seed, double spread, int failIdx = -1) {
  WorldN w(seed, m + 2);
  std::mt19937_64 rg(seed * 29 + 5);
  auto uni = [&](double a) { return std::uniform_real_distribution<double>(-a, a)(rg); };
  std::vector<MemStore> stores(m + 2);
  std::vector<UtcClock> clocks(m + 2);
  std::vector<double> off(m + 2);
  std::vector<std::string> call(m + 2);
  std::vector<std::unique_ptr<Station>> sts;
  for (int i = 0; i < m + 2; i++) {
    char b[16];
    if (i == 0) std::snprintf(b, sizeof b, "IU5HJU"); else if (i == m + 1) std::snprintf(b, sizeof b, "IK5DST"); else std::snprintf(b, sizeof b, "IZ5R%02d", (i - 1) % 100);
    call[i] = b;
    sts.emplace_back(new Station(reinterpret_cast<const uint8_t*>(b), 6, false, false, &w.radio[i], &stores[i], kWindowFrames, true));
    w.st[i] = sts[i].get();
    off[i] = std::uniform_real_distribution<double>(1000.0, 90000.0)(rg);
    const double e = i == m + 1 ? 0.0 : uni(spread);
    clocks[i].set(static_cast<uint64_t>(llround((kBaseUtc + e) * 1000.0)), ClockSource::BoardGps, static_cast<uint32_t>(spread * 1000 > 1 ? spread * 1000 : 1), static_cast<uint32_t>(llround(off[i] * 1000.0)));
    sts[i]->setClock(&clocks[i], off[i]);
  }
  for (int j = 0; j < m; j++) { w.link(0, 1 + j, sensitivityDbm(9) + margin); w.link(1 + j, m + 1, sensitivityDbm(9) + margin); }
  std::vector<uint8_t> obj(size);
  for (int i = 0; i < size; i++) obj[i] = static_cast<uint8_t>((i * 7 + 3) & 255);
  const uint16_t layer = static_cast<uint16_t>((size + kPiece - 1) / kPiece);
  Station::PpGroupParams p;
  p.dest = "IK5DST"; p.nRelays = m; p.rung = 9; p.guardS = 0.15; p.obj = obj.data(); p.size = obj.size(); p.layerEnds = &layer; p.nl = 1; p.crc = mesh::crc32(obj.data(), obj.size());
  for (int j = 0; j < m; j++) p.relays[j] = call[1 + j].c_str();
  for (int j = 0; j < m; j++) sts[1 + j]->armRelay();
  sts[m + 1]->armD();
  CHECK(!sts[0]->wantsRadio(0.5), "a riposo la Station non vuole la radio");
  CHECK(sts[0]->startPingPongGroup(p, 1.0), "S deve partire");
  CHECK(sts[0]->wantsRadio(1.0), "con il gruppo in avvio la Station vuole la radio");
  const int np = layer;
  auto dDone = [&]() { const auto& q = stores[m + 1].p; for (int i = 0; i < np; i++) if (i >= static_cast<int>(q.size()) || q[i].empty()) return false; return true; };
  w.run(1500.0, [&]() { if (failIdx >= 0 && w.t > 0) { /* un relay spento prima dell'avvio: non risponde */ } return dDone() || sts[0]->setupFailed(); });
  Out r; r.t = w.t; r.members = sts[0]->setupMembers(); r.setupFailed = sts[0]->setupFailed();
  sts[0]->stopPingPong();
  CHECK(!sts[0]->pingPongActive() && sts[0]->setupDone(), "PPSTOP: motore e avvio fermati");
  r.ok = dDone() && stores[m + 1].joined(static_cast<size_t>(size)) == obj;
  return r;
}

int main() {
  for (int m : {2, 3, 4}) for (double spread : {0.005, 0.025}) {
    std::vector<double> ts; int ok = 0; const int n = 6;
    for (int seed = 1; seed <= n; seed++) { const Out r = run(m, 6.0, 5000, seed, spread); if (r.ok && r.members == m) { ok++; ts.push_back(r.t); } else std::printf("  (m=%d spread %.0f ms seme %d: ok=%d membri %d fallita=%d t=%.0f)\n", m, spread * 1000, seed, r.ok, r.members, r.setupFailed, r.t); }
    std::sort(ts.begin(), ts.end());
    std::printf("  %d ripetitori, scarto +-%.0f ms: %d/%d complete dall'OFFER all'oggetto in D, mediana %.0f s\n", m, spread * 1000, ok, n, ts.empty() ? 0.0 : ts[ts.size() / 2]);
    CHECK(ok >= n - 1, "%d ripetitori +-%.0f ms: %d/%d", m, spread * 1000, ok, n);
  }
  std::printf("firmware/v3 avvio del ping-pong dentro la Station (OFFER, GRUPPO, sessioni): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
