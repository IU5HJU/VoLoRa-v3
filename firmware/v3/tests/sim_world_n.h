// Mondo di prova a N stazioni (CQ di gruppo): la 0 e' il mittente, le altre ricevono. Un livello (dBm) per ogni coppia; un frame arriva con la probabilita' del modello
// del mondo a due (tests/sim_world.h) e due frame sovrapposti alla stessa stazione si perdono entrambi se il piu' forte non supera l'altro di `captureDb` (cattura).
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <vector>

#include "../src/medium.h"
#include "sim_world.h"

struct WorldN;
struct NRadio : Radio {
  WorldN* w = nullptr;
  int id = 0, rung = kRendezvous;
  double switchAt = -1, minSwitchToTx = 1e9;                            // istante dell'ultimo cambio di gradino e minimo fra un cambio e la trasmissione che lo segue
  bool ok = true, failNextSetRung = false;                            // come RadioBoard::ok_: se la riconfigurazione fallisce la radio non trasmette finche' un setRung non riesce (28/12/2026)
  double deafUntil = -1;                                              // cambio di gradino non istantaneo (solo se WorldN::switchS > 0): fino ad allora non si sente nulla
  void setRung(int r) override;
  bool transmit(const uint8_t* f, size_t n) override;
  double random() override;
};

struct WorldN {
  double t = 0, captureDb = 6.0, switchS = 0.0;     // switchS: tempo di riconfigurazione del modem (0 = istantaneo come prima)
  std::mt19937_64 rng;
  int n;
  std::vector<NRadio> radio;
  std::vector<Station*> st;
  std::vector<std::vector<double>> prx;                 // prx[a][b]: livello di a ascoltato da b (dBm)
  struct Tx { int from; double t0, t1; int rung; };
  std::vector<Tx> txs;
  struct Ev { int kind; int from; std::vector<uint8_t> f; int rung; double t0; };   // 0 fine trasmissione (e consegna)
  std::multimap<double, Ev> q;
  int framesLost = 0, framesHeard = 0, collisions = 0;
  WorldN(uint64_t seed, int nst) : rng(seed), n(nst), radio(nst), st(nst, nullptr), prx(nst, std::vector<double>(nst, -200.0)) { for (int i = 0; i < nst; i++) { radio[i].w = this; radio[i].id = i; } }
  void link(int a, int b, double dbm) { prx[a][b] = prx[b][a] = dbm; }
  double u01() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); }
  void deliver(const Ev& e) {
    for (int i = 0; i < n; i++) {
      if (i == e.from || prx[e.from][i] < -190) continue;
      if (radio[i].rung != e.rung || e.t0 < radio[i].deafUntil) { framesLost++; continue; }
      bool busy = false; double worst = -1e9;
      for (const Tx& o : txs) {
        if (o.from == e.from && o.t0 == e.t0) continue;
        if (!(o.t1 > e.t0 && o.t0 < t)) continue;                       // sovrapposto nel tempo
        if (o.from == i) { busy = true; break; }                        // la stazione trasmetteva: non puo' sentire
        if (o.rung == e.rung) worst = std::max(worst, prx[o.from][i]);
      }
      if (busy) { framesLost++; continue; }
      const double p = prx[e.from][i] + std::normal_distribution<double>(0.0, 1.5)(rng);
      if (worst > -1e8) { collisions++; if (p - worst < captureDb) { framesLost++; continue; } }
      const double x = p - sensitivityDbm(e.rung);
      double pOk = 1.0 / (1.0 + std::exp(-x / 0.8));
      pOk = std::pow(pOk, std::max<double>(static_cast<double>(e.f.size()), 1.0) / 64.0);
      if (u01() < pOk) { framesHeard++; st[i]->onRx(e.f.data(), e.f.size(), p, p - noiseFloorDbm(e.rung), t); }
      else framesLost++;
    }
  }
  void run(double maxT, const std::function<bool()>& stop) {
    long it = 0;
    while (t < maxT && !stop()) {
      if (++it > 30000000L) { std::printf("ABORT: troppe iterazioni a t=%.3f\n", t); break; }
      double nt = t + 0.1;
      for (int i = 0; i < n; i++) nt = std::min(nt, st[i]->nextWake(t));
      if (!q.empty()) nt = std::min(nt, q.begin()->first);
      if (nt < t) nt = t;
      t = nt;
      while (!q.empty() && q.begin()->first <= t) {
        Ev e = q.begin()->second;
        q.erase(q.begin());
        deliver(e);
        st[e.from]->onTxDone(t);
        txs.erase(std::remove_if(txs.begin(), txs.end(), [&](const Tx& o) { return o.t1 < t - 30.0; }), txs.end());
      }
      for (int i = 0; i < n; i++) st[i]->poll(t);
    }
  }
};
void NRadio::setRung(int r) { if (r != rung) { deafUntil = w->t + w->switchS; switchAt = w->t; } rung = r; ok = !failNextSetRung; failNextSetRung = false; }
bool NRadio::transmit(const uint8_t* f, size_t n) {
  if (!ok) return false;
  if (switchAt >= 0) { minSwitchToTx = std::min(minSwitchToTx, w->t - switchAt); switchAt = -1; }
  const double air = n ? frameAirtimeS(rung, static_cast<int>(n)) : 0.0;
  w->txs.push_back({id, w->t, w->t + air, rung});
  w->q.insert({w->t + air, WorldN::Ev{0, id, std::vector<uint8_t>(f, f + n), rung, w->t}});
  return true;
}
double NRadio::random() { return w->u01(); }
