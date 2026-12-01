// Il ping-pong a orologio DENTRO la Station (medium.h): S, ripetitori e D sono Station vere con radio e UtcClock, sul mondo a N stazioni (tests/sim_world_n.h).
// Ogni Station ha il suo scarto d'orologio (ora UTC letta = ora vera + errore) e il suo millis() a partire da un valore qualunque. Solo PC.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include "sim_world_n.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int kRung = 9;
constexpr double kBaseUtc = 1796134800.0;

static size_t optDest(uint8_t* o, const char* c) { const size_t n = strlen(c); o[0] = kOptDest; o[1] = static_cast<uint8_t>(n); memcpy(o + 2, c, n); return n + 2; }

struct Out { bool ok = false; double t = 0; unsigned long framesS = 0; };

// spread: errore massimo dell'ora UTC (s); sigma: l'incertezza che ogni orologio dichiara (ms); guard: guardia del GRUPPO (s)
static Out run(int m, double msr, double mrd, int size, uint64_t seed, double spread, uint32_t sigmaMs, double guard) {
  WorldN w(seed, m + 2);
  std::mt19937_64 rg(seed * 17 + 3);
  auto uni = [&](double a) { return std::uniform_real_distribution<double>(-a, a)(rg); };
  std::vector<MemStore> stores(m + 2);
  std::vector<UtcClock> clocks(m + 2);
  std::vector<double> off(m + 2);
  std::vector<std::string> call(m + 2);
  std::vector<std::unique_ptr<Station>> sts;
  for (int i = 0; i < m + 2; i++) {
    char b[16];
    if (i == 0) std::snprintf(b, sizeof b, "IU5HJU"); else if (i == m + 1) std::snprintf(b, sizeof b, "IK5DST"); else std::snprintf(b, sizeof b, "IZ5R%02d", i - 1);
    call[i] = b;
    sts.emplace_back(new Station(reinterpret_cast<const uint8_t*>(b), 6, false, false, &w.radio[i], &stores[i], kWindowFrames, true));
    w.st[i] = sts[i].get();
    off[i] = std::uniform_real_distribution<double>(1000.0, 90000.0)(rg);               // millis() della scheda: un valore qualunque
    const double e = i == m + 1 ? 0.0 : uni(spread);                                     // errore dell'ora UTC letta
    clocks[i].set(static_cast<uint64_t>(llround((kBaseUtc + e) * 1000.0)), ClockSource::BoardGps, sigmaMs, static_cast<uint32_t>(llround(off[i] * 1000.0)));
    sts[i]->setClock(&clocks[i], off[i]);
  }
  for (int j = 0; j < m; j++) { w.link(0, 1 + j, sensitivityDbm(kRung) + msr); w.link(1 + j, m + 1, sensitivityDbm(kRung) + mrd); }      // margine sopra la sensibilita' del gradino
  ppe::Cfg cfg; cfg.make(size, m, kRung, guard, kBaseUtc + 5.0);
  for (int j = 0; j < m; j++) std::snprintf(cfg.rcall[j], sizeof(cfg.rcall[j]), "%s", call[1 + j].c_str());
  std::vector<uint8_t> obj(size);
  for (int i = 0; i < size; i++) obj[i] = static_cast<uint8_t>((i * 7 + 3) & 255);
  const uint32_t crc = mesh::crc32(obj.data(), obj.size());
  const uint16_t layer = static_cast<uint16_t>(cfg.np);
  uint8_t f[260], o[128]; Msg msg;
  { size_t on = optDest(o, "IK5DST"); size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
    for (int j = 0; j < m; j++) { o[on++] = 6; memcpy(o + on, call[1 + j].c_str(), 6); on += 6; }
    o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
    o[on++] = kOptRole; o[on++] = static_cast<uint8_t>(m); for (int j = 0; j < m; j++) o[on++] = 1;
    const size_t n = encOffer(f, sizeof f, cfg.sessS, reinterpret_cast<const uint8_t*>("IU5HJU"), 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(cfg.np), 0, 0, &layer, 1, crc, nullptr, o, on);
    decode(f, n, &msg);
    for (int j = 0; j < m; j++) sts[1 + j]->receiver().onFrame(msg, -100, 5, 0, kRung, false); }
  for (int j = 0; j < m; j++) {
    const size_t on = optDest(o, "IK5DST");
    const size_t n = encOffer(f, sizeof f, static_cast<uint16_t>(0x5200 + j), reinterpret_cast<const uint8_t*>(call[1 + j].c_str()), 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(cfg.np), 0, 0, &layer, 1, crc, nullptr, o, on);
    decode(f, n, &msg); sts[m + 1]->receiver().onFrame(msg, -100, 5, 0, 10, false);
  }
  for (int i = 1; i <= m + 1; i++) { const size_t n = encModeSet(f, sizeof f, i == m + 1 ? 0x5200 : 0x5100, kRung, static_cast<uint8_t>(cfg.k), 0); decode(f, n, &msg); sts[i]->receiver().onFrame(msg, -100, 5, 0, 10, false); }
  sts[0]->startPingPongS(cfg, obj.data(), obj.size());
  for (int j = 0; j < m; j++) sts[1 + j]->startPingPongRelay(cfg, j, static_cast<uint16_t>(0x5200 + j));
  sts[m + 1]->startPingPongD(cfg);
  auto dDone = [&]() { const auto& p = stores[m + 1].p; for (int i = 0; i < cfg.np; i++) if (i >= static_cast<int>(p.size()) || p[i].empty()) return false; return true; };
  w.run(1500.0, [&]() { return dDone(); });
  Out r; r.t = w.t; r.ok = dDone() && stores[m + 1].joined(static_cast<size_t>(size)) == obj; r.framesS = sts[0]->rxFrames();
  return r;
}

int main() {
  struct Case { int m; double mg; double base; };
  const Case cases[] = {{3, 6, 60}, {4, 6, 64}, {3, 3, 100}, {4, 3, 106}};     // tempi mediani del motore a orologio nel mondo di prova (dopo l'inizio degli slot, 5 s)
  for (const Case& c : cases) for (double spread : {0.005, 0.025}) {
    std::vector<double> ts; int ok = 0; const int n = 6;
    for (int seed = 1; seed <= n; seed++) { const Out r = run(c.m, c.mg, c.mg, 5000, seed, spread, static_cast<uint32_t>(spread * 1000), 0.15); if (r.ok) { ok++; ts.push_back(r.t - 5.0); } }
    std::sort(ts.begin(), ts.end());
    const double med = ts.empty() ? 0.0 : ts[ts.size() / 2];
    std::printf("  %d ripetitori a %.0f dB, scarto +-%.0f ms: %d/%d complete, mediana %.0f s (motore isolato circa %.0f s)\n", c.m, c.mg, spread * 1000, ok, n, med, c.base);
    CHECK(ok == n, "%d ripetitori a %.0f dB +-%.0f ms: %d/%d", c.m, c.mg, spread * 1000, ok, n);
    CHECK(med > 0.6 * c.base && med < 1.8 * c.base + 10, "%d ripetitori a %.0f dB +-%.0f ms: mediana %.0f s lontana da %.0f s", c.m, c.mg, spread * 1000, med, c.base);
  }
  // orologio non abbastanza buono (incertezza 100 ms: 5 sigma = 500 ms oltre la guardia di 150 ms): le Station che servono l'orologio stanno zitte, nessun invio
  { const Out r = run(3, 6, 6, 5000, 1, 0.05, 100, 0.15); CHECK(!r.ok, "con l'orologio oltre la guardia nessuno deve trasmettere"); }
  // la guardia del GRUPPO adatta all'incertezza: riparte
  { int ok = 0; for (int seed = 1; seed <= 4; seed++) ok += run(3, 6, 6, 5000, seed, 0.05, 100, 0.55).ok; CHECK(ok >= 3, "guardia 550 ms con incertezza 100 ms: %d/4", ok); }
  std::printf("firmware/v3 ping-pong dentro la Station (medium.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
