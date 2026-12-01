// Motore a orologio del ping-pong (src/pp_engine.h) con stazioni indipendenti e orologi sfasati: la stessa scena di tools/sim_pingpong_clock.py.
// Ogni stazione vede solo la propria ora (vera + scarto) e i frame che sente; una radio che trasmette non sente. Solo PC.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <queue>
#include <random>
#include <vector>

#include "sim_world.h"
#include "../src/pp_engine.h"

using namespace v3;
using namespace v3::img;

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int kRung = 9;

struct Chan {
  std::mt19937_64 rng;
  explicit Chan(uint64_t s) : rng(s) {}
  bool hear(double margin, size_t nb) {
    const double m = margin + std::normal_distribution<double>(0.0, 1.5)(rng);
    const double p = std::pow(1.0 / (1.0 + std::exp(-m / 0.8)), std::max<double>(static_cast<double>(nb), 1.0) / 64.0);
    return std::uniform_real_distribution<double>(0.0, 1.0)(rng) < p;
  }
};

static size_t optDest(uint8_t* o, const char* c) { const size_t n = strlen(c); o[0] = kOptDest; o[1] = static_cast<uint8_t>(n); memcpy(o + 2, c, n); return n + 2; }

struct RxEv { double t; int from; std::vector<uint8_t> f; double t0; bool operator<(const RxEv& o) const { return t > o.t; } };

struct Out { bool ok = false; double t = 0; };

// m ripetitori, margini S-R e R-D, scarto massimo degli orologi (+- spread), guardia
static Out run(int m, double msr, double mrd, int size, uint64_t seed, double spread, double guard = 0.15, int failIdx = -1, double failAt = 0, int* revOut = nullptr, int* aliveOut = nullptr) {
  Chan ch(seed);
  std::mt19937_64 orng(seed * 31 + 7);
  auto uni = [&](double a) { return std::uniform_real_distribution<double>(-a, a)(orng); };
  const int N = m + 2;                                                  // 0 = S, 1..m = ripetitori, m+1 = D
  std::vector<double> off(N);
  for (int i = 0; i < N - 1; i++) off[i] = uni(spread);
  off[N - 1] = 0.0;
  ppe::Cfg cfg; cfg.make(size, m, kRung, guard);
  for (int j = 0; j < m; j++) std::snprintf(cfg.rcall[j], sizeof(cfg.rcall[j]), "IZ5R%02d", j % 100);
  std::vector<uint8_t> obj(size);
  for (int i = 0; i < size; i++) obj[i] = static_cast<uint8_t>((i * 7 + 3) & 255);
  const uint32_t crc = mesh::crc32(obj.data(), obj.size());
  const uint16_t layer = static_cast<uint16_t>(cfg.np);
  const uint8_t dCall[] = {'I', 'K', '5', 'D', 'S', 'T'}, sCall[] = {'I', 'U', '5', 'H', 'J', 'U'};
  MemStore dStore; std::vector<MemStore> rStore(m);
  Receiver D(dCall, 6, false, false, 16, true, &dStore);
  std::vector<std::unique_ptr<Receiver>> R;
  std::vector<std::string> rcall(m);
  for (int j = 0; j < m; j++) { char b[16]; std::snprintf(b, sizeof b, "IZ5R%02d", j % 100); rcall[j] = b; R.emplace_back(new Receiver(reinterpret_cast<const uint8_t*>(b), 6, false, false, 16, true, &rStore[j])); }
  // sessioni gia' aperte (provate in test_pingpong_world): OFFER di S ai ripetitori con ruoli, OFFER dei ripetitori a D, k come il MODE-SET
  uint8_t f[260], o[128]; Msg msg;
  { size_t on = optDest(o, "IK5DST"); size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
    for (int j = 0; j < m; j++) { o[on++] = 6; memcpy(o + on, rcall[j].c_str(), 6); on += 6; }
    o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
    o[on++] = kOptRole; o[on++] = static_cast<uint8_t>(m); for (int j = 0; j < m; j++) o[on++] = 1;
    const size_t n = encOffer(f, sizeof f, cfg.sessS, sCall, 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(cfg.np), 0, 0, &layer, 1, crc, nullptr, o, on);
    decode(f, n, &msg);
    for (int j = 0; j < m; j++) R[j]->onFrame(msg, -100, 5, 0, kRung, false); }
  for (int j = 0; j < m; j++) {
    const size_t on = optDest(o, "IK5DST");
    const size_t n = encOffer(f, sizeof f, static_cast<uint16_t>(0x5200 + j), reinterpret_cast<const uint8_t*>(rcall[j].c_str()), 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(cfg.np), 0, 0, &layer, 1, crc, nullptr, o, on);
    decode(f, n, &msg); D.onFrame(msg, -100, 5, 0, 10, false);
  }
  { const size_t n = encModeSet(f, sizeof f, 0x5100, kRung, static_cast<uint8_t>(cfg.k), 0); decode(f, n, &msg); for (auto& r : R) r->onFrame(msg, -100, 5, 0, 10, false); }
  { const size_t n = encModeSet(f, sizeof f, 0x5200, kRung, static_cast<uint8_t>(cfg.k), 0); decode(f, n, &msg); D.onFrame(msg, -100, 5, 0, 10, false); }

  ppe::PpS S(cfg, obj.data(), obj.size());
  std::vector<std::unique_ptr<ppe::PpRelay>> PR;
  for (int j = 0; j < m; j++) PR.emplace_back(new ppe::PpRelay(cfg, j, R[j].get(), &rStore[j], static_cast<uint16_t>(0x5200 + j)));
  ppe::PpD PD(cfg, &D);

  std::vector<std::vector<std::pair<double, double>>> txs(N);
  std::priority_queue<RxEv> q;
  auto dead = [&](int station, double tt) { return failIdx >= 0 && station == 1 + failIdx && tt >= failAt; };
  auto busy = [&](int st, double a, double b) { for (auto& x : txs[st]) if (x.first < b && x.second > a) return true; return false; };
  auto dBlocks = [&]() { int n = 0; for (int b = 0; b < cfg.K; b++) { bool all = true; for (int p = b * cfg.k; p < std::min(cfg.np, (b + 1) * cfg.k); p++) if (p >= static_cast<int>(dStore.p.size()) || dStore.p[p].empty()) { all = false; break; } n += all; } return n; };
  auto nextLocal = [&](int i) { return i == 0 ? S.next() : (i == N - 1 ? PD.next() : PR[i - 1]->next()); };
  auto pollOne = [&](int i, double local, ppe::Tx* tx) { return i == 0 ? S.poll(local, tx) : (i == N - 1 ? PD.poll(local, tx) : PR[i - 1]->poll(local, tx)); };
  double t = 0;
  for (long it = 0; it < 4000000 && t < 3000.0; it++) {
    double nt = 1e18;
    for (int i = 0; i < N; i++) if (!dead(i, t)) nt = std::min(nt, nextLocal(i) - off[i]);       // un ripetitore caduto non ha piu' scadenze
    if (!q.empty()) nt = std::min(nt, q.top().t);
    if (nt > 1e17) break;
    t = std::max(t, nt);
    while (!q.empty() && q.top().t <= t) {
      RxEv e = q.top(); q.pop();
      const size_t n = e.f.size();
      auto deliver = [&](int to, double margin) {
        if (dead(to, e.t) || busy(to, e.t0, e.t)) return;              // un ripetitore caduto o una radio che trasmette non sente
        if (!ch.hear(margin, n)) return;
        const double rxEnd = e.t + off[to];
        if (to == 0) S.onRx(e.f.data(), n, rxEnd);
        else if (to == N - 1) PD.onRx(e.f.data(), n, rxEnd);
        else PR[to - 1]->onRx(e.f.data(), n, rxEnd);
      };
      Msg mm;
      const bool ok = decode(e.f.data(), n, &mm);
      if (e.from == 0) { if (ok && mm.type == DATA) { for (int j = 0; j < m; j++) if (cfg.group[j] == mm.widx % 2) deliver(1 + j, msr); } else for (int j = 0; j < m; j++) deliver(1 + j, msr); }       // il GRUPPO va a tutti
      else if (e.from == N - 1) { for (int j = 0; j < m; j++) deliver(1 + j, mrd); }
      else if (ok && mm.type == DATA) deliver(N - 1, mrd);
      else deliver(0, msr);                                           // la HAVE (frame mesh, non decodificato come immagine)
      if (dBlocks() >= cfg.K) { if (revOut) *revOut = S.rev(); if (aliveOut) { *aliveOut = 0; for (int j = 0; j < m; j++) *aliveOut += S.alive(j); } Out r; r.t = e.t; r.ok = true; std::vector<uint8_t> got = dStore.joined(static_cast<size_t>(size)); r.ok = got == obj; return r; }
    }
    for (int i = 0; i < N; i++) {
      ppe::Tx tx;
      if (dead(i, t)) continue;
      double local = t + off[i];
      if (nextLocal(i) - off[i] <= t + 1e-9) local = std::max(local, nextLocal(i));       // niente scarti d'arrotondamento fra ora vera e ora locale
      while (pollOne(i, local, &tx)) {
        const double air = frameAirtimeS(kRung, static_cast<int>(tx.len));
        txs[i].push_back({t, t + air});
        q.push(RxEv{t + air, i, std::vector<uint8_t>(tx.buf, tx.buf + tx.len), t});
        tx = ppe::Tx();
      }
    }
  }
  return Out();
}

int main() {
  struct Case { int m; double mg; double base; };
  // tempo mediano del programma che vede tutto (fase dei dati, tools/sim_pingpong_clock.py)
  const Case cases[] = {{3, 6, 51}, {4, 6, 51}, {3, 3, 90}, {4, 3, 106}};
  for (const Case& c : cases) for (double spread : {0.005, 0.05}) {
    std::vector<double> ts; const int n = 8; int ok = 0;
    for (int seed = 1; seed <= n; seed++) { const Out r = run(c.m, c.mg, c.mg, 5000, seed, spread); if (r.ok) { ok++; ts.push_back(r.t); } }
    std::sort(ts.begin(), ts.end());
    const double med = ts.empty() ? 0.0 : ts[ts.size() / 2];
    std::printf("  %d ripetitori a %.0f dB, scarto +-%.0f ms: %d/%d complete, mediana %.0f s (omniscente %.0f s)\n", c.m, c.mg, spread * 1000, ok, n, med, c.base);
    CHECK(ok == n, "%d ripetitori a %.0f dB +-%.0f ms: %d/%d", c.m, c.mg, spread * 1000, ok, n);
    CHECK(med > 0.6 * c.base && med < 1.7 * c.base + 10, "%d ripetitori a %.0f dB +-%.0f ms: mediana %.0f s lontana da %.0f s", c.m, c.mg, spread * 1000, med, c.base);
  }
  int bad = 0, good = 0;
  for (int seed = 1; seed <= 12; seed++) { bad += run(4, 6, 6, 5000, seed, 0.3, 0.15).ok; good += run(4, 6, 6, 5000, seed, 0.3, 0.65).ok; }
  std::printf("  +-300 ms: guardia 150 ms %d/12, guardia 650 ms %d/12\n", bad, good);
  CHECK(bad <= 9, "con la guardia sotto lo scarto devono mancare prove (%d/12)", bad);
  CHECK(good >= 10, "con la guardia a 2 x scarto riescono quasi tutte (%d/12)", good);
  // un ripetitore cade a 20 s: S lo dichiara caduto dopo 2 finestre senza HAVE, rimanda il GRUPPO con revisione + 1 e gli altri finiscono
  for (int mm = 3; mm <= 4; mm++) {
    int okn = 0, revOk = 0, aliveOk = 0; std::vector<double> ts;
    for (int seed = 1; seed <= 8; seed++) {
      int rev = 0, alive = 0;
      const Out r = run(mm, 6, 6, 5000, seed, 0.05, 0.15, seed % mm, 20.0, &rev, &alive);
      if (r.ok) { okn++; ts.push_back(r.t); }
      revOk += rev >= 1; aliveOk += alive == mm - 1;
    }
    std::sort(ts.begin(), ts.end());
    std::printf("  %d ripetitori, uno cade a 20 s: %d/8 complete, mediana %.0f s\n", mm, okn, ts.empty() ? 0.0 : ts[ts.size() / 2]);
    CHECK(okn == 8, "%d ripetitori con caduta: %d/8 complete", mm, okn);
    CHECK(revOk == 8, "%d ripetitori: il GRUPPO deve passare a revisione >= 1 (%d/8)", mm, revOk);
    CHECK(aliveOk == 8, "%d ripetitori: S deve dichiarare caduto il mancante (%d/8)", mm, aliveOk);
  }
  std::printf("firmware/v3 motore a orologio del ping-pong (pp_engine.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
