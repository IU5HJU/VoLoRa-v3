// Il mezzo radio simulato per le prove della voce standard (stazione e nodo): chi sente chi, a che livello, con quale perdita; le sovrapposizioni azzerano la ricezione; CAD = una trasmissione sentita in corso.
#pragma once
#include <algorithm>
#include <cstring>
#include <vector>

#include "../src/voice_std_station.h"
using namespace v3;
namespace vw {

// ------------------------------------------------------------------------------------------------ il mezzo: chi sente chi, a che livello, con quale perdita; sovrapposizioni = perdita
struct World;
struct Port : vs::RadioPort {
  World* w = nullptr; int id = 0; double txUntil = 0;
  std::vector<std::vector<uint8_t>> inbox; std::vector<double> inRssi;
  bool send(const uint8_t* f, size_t n) override;
  size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) override {
    if (inbox.empty()) return 0;
    const auto& v = inbox.front(); const size_t k = std::min(cap, v.size());
    memcpy(buf, v.data(), k); *rssi = inRssi.front(); *snr = 5;
    inbox.erase(inbox.begin()); inRssi.erase(inRssi.begin());
    return k;
  }
  bool busy() override;
};
struct Tx { int from; double start, end; std::vector<uint8_t> f; };
struct World {
  static constexpr int N = 8;
  double now = 0; Port ports[N]; double rssi[N][N]; double loss[N][N];     // rssi[a][b]: livello con cui b sente a (0 = non si sentono)
  std::vector<Tx> txs; uint32_t seed = 1;
  double rnd() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; }
  World() { for (int i = 0; i < N; i++) { ports[i].w = this; ports[i].id = i; for (int j = 0; j < N; j++) { rssi[i][j] = 0; loss[i][j] = 0; } } }
  void link(int a, int b, double level, double l = 0) { rssi[a][b] = rssi[b][a] = level; loss[a][b] = loss[b][a] = l; }
  void step(double dt) {
    now += dt;
    for (size_t i = 0; i < txs.size();) {
      Tx& t = txs[i];
      if (t.end <= now) {
        for (int b = 0; b < N; b++) {
          if (b == t.from || rssi[t.from][b] == 0) continue;
          bool clash = false;                                          // un'altra trasmissione sentita da b che si sovrappone
          for (const Tx& o : txs) if (&o != &t && o.from != b && rssi[o.from][b] != 0 && o.start < t.end && o.end > t.start) clash = true;
          if (ports[b].txUntil > t.start) clash = true;                // b stava trasmettendo
          if (clash || rnd() < loss[t.from][b]) continue;
          ports[b].inbox.push_back(t.f); ports[b].inRssi.push_back(rssi[t.from][b]);
        }
        txs.erase(txs.begin() + static_cast<long>(i));
      } else i++;
    }
  }
};
bool Port::send(const uint8_t* f, size_t n) {
  const double air = frameAirtimeS(5, static_cast<int>(n));
  w->txs.push_back({id, w->now, w->now + air, std::vector<uint8_t>(f, f + n)});
  txUntil = w->now + air;
  return true;
}
bool Port::busy() { for (const Tx& t : w->txs) if (t.from != id && w->rssi[t.from][id] != 0 && t.start <= w->now && t.end > w->now) return true; return false; }

static const uint8_t kPos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};
inline void run(World& w, std::vector<vs::Station*>& all, double secs) {
  const double end = w.now + secs;
  while (w.now < end) { w.step(0.005); for (auto* s : all) s->loop(w.now); }
}
inline void drainAll(vs::Station& s, std::vector<vs::RxPacket>& v) { vs::RxPacket p; while (s.popAudio(&p)) v.push_back(p); }
}  // namespace vw
