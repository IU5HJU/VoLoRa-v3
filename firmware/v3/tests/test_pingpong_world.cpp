// Ping-pong con ripetitori a frame veri in C++ (Receiver con la regola del ripetitore e la fusione delle sessioni in D, HAVE, STATUS, DATA): la stessa scena di
// tools/sim_ripetitori_frame.py. Gli slot e le perdite li governa questo programma (come il Python): il motore a orologio dentro le stazioni non c'e' ancora. Solo PC.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "sim_world.h"
#include "../src/pingpong.h"

using namespace v3;
using namespace v3::img;

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int kRung = 9;
constexpr double kGuard = 0.15, kFade = 1.5, kWin = 16;

struct Chan {
  std::mt19937_64 rng; double msr, mrd;
  explicit Chan(uint64_t seed, double a, double b) : rng(seed), msr(a), mrd(b) {}
  bool hear(double margin, size_t nb) {
    const double m = margin + std::normal_distribution<double>(0.0, kFade)(rng);
    const double p = std::pow(1.0 / (1.0 + std::exp(-m / 0.8)), std::max<double>(static_cast<double>(nb), 1.0) / 64.0);
    return std::uniform_real_distribution<double>(0.0, 1.0)(rng) < p;
  }
};

static size_t optDest(uint8_t* o, const char* c) { const size_t n = strlen(c); o[0] = kOptDest; o[1] = static_cast<uint8_t>(n); memcpy(o + 2, c, n); return n + 2; }

struct Out { bool done = false, ok = false; double t = 0; int sessions = 0; };

static Out run(int m, double msr, double mrd, int size, uint64_t seed) {
  Chan ch(seed, msr, mrd);
  const int k = piecesPerFrame(kRung, false);
  const int np = (size + kPiece - 1) / kPiece;
  const int K = (np + k - 1) / k;
  std::vector<uint8_t> obj(size);
  for (int i = 0; i < size; i++) obj[i] = static_cast<uint8_t>((i * 7 + 3) & 255);
  const uint32_t crc = mesh::crc32(obj.data(), obj.size());
  const uint16_t layer = static_cast<uint16_t>(np);
  const uint8_t dCall[] = {'I', 'K', '5', 'D', 'S', 'T'};
  MemStore dStore; std::vector<MemStore> rStore(m);
  Receiver D(dCall, 6, false, false, 16, true, &dStore);
  std::vector<std::unique_ptr<Receiver>> R;
  std::vector<std::string> rcall(m);
  for (int j = 0; j < m; j++) { char b[16]; std::snprintf(b, sizeof b, "IZ5R%02d", j); rcall[j] = b; R.emplace_back(new Receiver(reinterpret_cast<const uint8_t*>(b), 6, false, false, 16, true, &rStore[j])); }
  const uint8_t sCall[] = {'I', 'U', '5', 'H', 'J', 'U'};
  uint8_t f[260], o[128]; Msg msg;
  const double tf = frameAirtimeS(kRung, static_cast<int>(kDataHeader + k * kPiece)), ts = frameAirtimeS(kRung, 24) + kGuard;
  double t = 0;
  auto air = [&](size_t n) { return frameAirtimeS(kRung, static_cast<int>(n)) + kGuard; };
  // ---- avvio: GRUPPO (solo il tempo), OFFER con elenco e ruoli, ACCEPT a slot; modo e k come il MODE-SET
  t += air(19 + 7 * m);
  { size_t on = optDest(o, "IK5DST"); size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
    for (int j = 0; j < m; j++) { o[on++] = 6; memcpy(o + on, rcall[j].c_str(), 6); on += 6; }
    o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
    o[on++] = kOptRole; o[on++] = static_cast<uint8_t>(m); for (int j = 0; j < m; j++) o[on++] = 1;
    const size_t n = encOffer(f, sizeof f, 0x5100, sCall, 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(np), 0, 0, &layer, 1, crc, nullptr, o, on);
    t += air(n);
    CHECK(decode(f, n, &msg), "OFFER");
    for (int j = 0; j < m; j++) { const Reply r = R[j]->onFrame(msg, -100, 5, t, kRung, false); CHECK(r.frame != nullptr, "il ripetitore %d deve rispondere ACCEPT", j); t += air(8); } }
  { const size_t n = encModeSet(f, sizeof f, 0x5100, kRung, static_cast<uint8_t>(k), 0); decode(f, n, &msg); for (auto& r : R) r->onFrame(msg, -100, 5, t, 10, false); }
  { const size_t n = encModeSet(f, sizeof f, 0x5200, kRung, static_cast<uint8_t>(k), 0); decode(f, n, &msg); D.onFrame(msg, -100, 5, t, 10, false); }
  // ---- sessione propria di ogni ripetitore con D
  int sessions = 0;
  for (int j = 0; j < m; j++) {
    const uint16_t sd = static_cast<uint16_t>(0x5200 + j);
    bool ok = false;
    for (int a = 0; a < 4 && !ok; a++) {
      const size_t on = optDest(o, "IK5DST");
      size_t n = encHello(f, sizeof f, sd, reinterpret_cast<const uint8_t*>(rcall[j].c_str()), 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, o, on);
      t += air(n);
      if (!ch.hear(mrd, n)) continue;
      decode(f, n, &msg);
      const Reply r = D.onFrame(msg, -100, 5, t, 10, false);
      t += air(30);
      ok = r.frame && ch.hear(mrd, 30);
    }
    CHECK(ok, "HELLO del ripetitore %d", j);
    ok = false;
    for (int a = 0; a < 4 && !ok; a++) {
      const size_t on = optDest(o, "IK5DST");
      const size_t n = encOffer(f, sizeof f, sd, reinterpret_cast<const uint8_t*>(rcall[j].c_str()), 6, 0, static_cast<uint32_t>(size), kPiece, static_cast<uint16_t>(np), 0, 0, &layer, 1, crc, nullptr, o, on);
      t += air(n);
      if (!ch.hear(mrd, n)) continue;
      decode(f, n, &msg);
      const Reply r = D.onFrame(msg, -100, 5, t, 10, false);
      t += air(8);
      ok = r.frame && ch.hear(mrd, 8);
    }
    CHECK(ok, "OFFER del ripetitore %d", j);
    if (ok) sessions++;
  }
  // ---- ping-pong
  std::unique_ptr<pp::State> st(new pp::State());
  st->K = K; st->m = m;
  for (int j = 0; j < m; j++) { st->group[j] = j % 2; st->alive[j] = true; }
  pp::ownersDyn(*st);
  int rr[2] = {0, 0}, miss[8] = {0};
  int slotInWin = 0, idle = 0;
  auto hasBlock = [&](MemStore& s, int b) { for (int p = b * k; p < std::min(np, (b + 1) * k); p++) if (p >= static_cast<int>(s.p.size()) || s.p[p].empty()) return false; return true; };
  auto dBlocks = [&]() { int n = 0; for (int b = 0; b < K; b++) n += hasBlock(dStore, b); return n; };
  long steps = 0;
  while (dBlocks() < K) {
    if (++steps > 40000) { Out r; r.t = t; r.sessions = sessions; return r; }
    const int a = slotInWin % 2;
    for (int j = 0; j < m; j++) for (int b = 0; b < K; b++) st->held[j][b] = hasBlock(rStore[j], b);
    const pp::Slot s = pp::selectSlot(*st, rr, true, slotInWin);
    if (s.pS >= 0) {
      st->sentS[s.pS][st->owner[s.pS]] = true;
      const int p0 = s.pS * k, p1 = std::min(np, p0 + k);
      const size_t nb = std::min<size_t>(static_cast<size_t>(size), static_cast<size_t>(p1) * kPiece) - static_cast<size_t>(p0) * kPiece;
      const uint8_t fl = p1 >= np ? F_LAST_OBJECT : 0;
      const size_t n = encData(f, sizeof f, 0x5100, static_cast<uint16_t>(p0), obj.data() + static_cast<size_t>(p0) * kPiece, nb, fl, static_cast<uint8_t>(slotInWin % 16));
      decode(f, n, &msg);
      for (int j = 0; j < m; j++) if (st->group[j] == a && ch.hear(msr, n)) R[j]->onFrame(msg, -100, 5, t, kRung, false);
    }
    if (s.txJ >= 0) {
      st->sentR[s.txP][s.txJ] = true;
      const int p0 = s.txP * k, p1 = std::min(np, p0 + k);
      uint8_t pay[256]; size_t pn = 0;
      for (int p = p0; p < p1; p++) pn += rStore[s.txJ].get(static_cast<uint16_t>(p), pay + pn);
      const size_t n = encData(f, sizeof f, static_cast<uint16_t>(0x5200 + s.txJ), static_cast<uint16_t>(p0), pay, pn, 0, static_cast<uint8_t>(slotInWin % 16));
      if (ch.hear(mrd, n)) { decode(f, n, &msg); D.onFrame(msg, -100, 5, t, kRung, false); }
    }
    t += tf; slotInWin++;
    idle = (s.pS < 0 && s.txJ < 0) ? idle + 1 : 0;
    if (slotInWin >= kWin || idle >= 2) {
      bool changed = false;
      for (int j = 0; j < m; j++) {
        if (!st->alive[j]) continue;
        if (ch.hear(msr, 24)) {
          bool mine[pp::kMaxBlocks]; for (int b = 0; b < K; b++) mine[b] = st->owner[b] == j;
          bool held[pp::kMaxBlocks]; for (int b = 0; b < K; b++) held[b] = hasBlock(rStore[j], b);
          mesh::Have h; mesh::havePack(held, mine, K, &h.base, &h.bitmap);
          uint8_t hb[32]; const size_t hn = mesh::encHave(hb, sizeof hb, h);
          mesh::Have d; CHECK(mesh::decodeHave(hb, hn, &d), "HAVE");
          mesh::haveUnpack(d.base, d.bitmap, K, mine, st->sKnow[j]);
          miss[j] = 0;
        } else if (++miss[j] >= 2) { st->alive[j] = false; changed = true; }
      }
      if (dBlocks() > 0 && ch.hear(mrd, 24)) {
        uint8_t sb[40]; const size_t sn = D.status(sb, sizeof sb);
        Msg sm; if (decode(sb, sn, &sm)) {
          for (int b = 0; b < K; b++) st->rKnow[b] = b * k < sm.base;
          for (int i = 0; i < 64; i++) if (sm.bitmap >> (63 - i) & 1) { const int b = sm.base / k + i; if (b < K) st->rKnow[b] = true; }
        }
      }
      t += (m + 1) * ts + kGuard;
      memset(st->sentS, 0, sizeof st->sentS); memset(st->sentR, 0, sizeof st->sentR);
      if (changed) { pp::ownersDyn(*st); t += ts; }
      slotInWin = 0; idle = 0;
    }
  }
  Out r; r.done = true; r.t = t; r.sessions = sessions;
  std::vector<uint8_t> got = dStore.joined(static_cast<size_t>(size));
  r.ok = got == obj;
  return r;
}

int main() {
  struct Case { int m; double msr, mrd; double pyMedian; };
  // tempi mediani del riferimento Python a frame (tools/sim_ripetitori_frame.py): 60 e 64 s a 6 dB, circa 2 minuti a 3 dB
  const Case cases[] = {{3, 6, 6, 60}, {4, 6, 6, 64}, {3, 3, 3, 120}, {4, 3, 3, 120}};
  for (const Case& c : cases) {
    std::vector<double> ts; int ok = 0, n = 10;
    for (int seed = 1; seed <= n; seed++) { const Out r = run(c.m, c.msr, c.mrd, 5000, 1000 + seed); if (r.done && r.ok) { ok++; ts.push_back(r.t); } }
    std::sort(ts.begin(), ts.end());
    const double med = ts.empty() ? 0.0 : ts[ts.size() / 2];
    std::printf("  S-R %.0f dB, R-D %.0f dB, %d ripetitori: %d/%d con oggetto intero e CRC giusto, tempo mediano %.0f s (Python %.0f s)\n", c.msr, c.mrd, c.m, ok, n, med, c.pyMedian);
    CHECK(ok == n, "%d ripetitori a %.0f dB: %d/%d complete", c.m, c.msr, ok, n);
    CHECK(med > c.pyMedian * 0.7 && med < c.pyMedian * 1.5, "%d ripetitori a %.0f dB: tempo mediano %.0f s lontano dal Python (%.0f s)", c.m, c.msr, med, c.pyMedian);
  }
  { const Out r = run(4, 6, 6, 5000, 77); CHECK(r.sessions == 4, "D unisce 4 sessioni (%d)", r.sessions); }
  std::printf("firmware/v3 ping-pong con ripetitori, scena completa (Receiver, HAVE, STATUS, DATA): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
