// Il mezzo radio simulato per le prove della voce standard (stazione e nodo): chi sente chi, a che livello, con quale perdita; le sovrapposizioni azzerano la ricezione; CAD = una trasmissione sentita in corso.
#pragma once
#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

#include "../src/voice_direct.h"
#include "../src/voice_repeater.h"
using namespace v3;
namespace vw {

// ------------------------------------------------------------------------------------------------ il mezzo: chi sente chi, a che livello, con quale perdita; sovrapposizioni = perdita
struct World;
struct Port : vs::RadioPort {
  World* w = nullptr; int id = 0; double txUntil = 0; int rung = 5, listen = 5, restRung = 5; bool r10busy = false; uint32_t busyCalls = 0;      // busyCalls: quanti CAD a R5 ha chiesto la stazione (il CAD interrompe la ricezione: a riposo devono essere pochissimi)
  std::vector<std::vector<uint8_t>> inbox; std::vector<double> inRssi;
  std::function<void(const uint8_t*, size_t)> tap;                       // chi vuole vedere tutti i frame consegnati (anche quelli che la sua stazione scarta)
  bool send(const uint8_t* f, size_t n) override;
  size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) override {
    if (inbox.empty()) return 0;
    const auto& v = inbox.front(); const size_t k = std::min(cap, v.size());
    memcpy(buf, v.data(), k); *rssi = inRssi.front(); *snr = 5;
    inbox.erase(inbox.begin()); inRssi.erase(inRssi.begin());
    return k;
  }
  bool busy() override;
  int enterRung(int r) override { restRung = rung; rung = r; if (r10busy) { rung = restRung; return 0; } return 1; }     // il CAD a R10: libero salvo r10busy
  void leaveRung() override { rung = restRung; }
};
struct Tx { int from; double start, end; std::vector<uint8_t> f; int rung = 5; };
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
          if (b == t.from || rssi[t.from][b] == 0 || ports[b].listen != t.rung) continue;      // si sente solo sul gradino su cui si ascolta
          bool clash = false;                                          // un'altra trasmissione sentita da b che si sovrappone
          for (const Tx& o : txs) if (&o != &t && o.from != b && rssi[o.from][b] != 0 && o.start < t.end && o.end > t.start) clash = true;
          if (ports[b].txUntil > t.start) clash = true;                // b stava trasmettendo
          if (clash || rnd() < loss[t.from][b]) continue;
          if (ports[b].tap) ports[b].tap(t.f.data(), t.f.size());
          ports[b].inbox.push_back(t.f); ports[b].inRssi.push_back(rssi[t.from][b]);
        }
        txs.erase(txs.begin() + static_cast<long>(i));
      } else i++;
    }
  }
};
bool Port::send(const uint8_t* f, size_t n) {
  const double air = frameAirtimeS(rung, static_cast<int>(n));
  w->txs.push_back({id, w->now, w->now + air, std::vector<uint8_t>(f, f + n), rung});
  txUntil = w->now + air;
  return true;
}
bool Port::busy() { busyCalls++; for (const Tx& t : w->txs) if (t.from != id && w->rssi[t.from][id] != 0 && t.start <= w->now && t.end > w->now) return true; return false; }

static const uint8_t kPos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};

// Una mobile in voce standard: e' la sessione BLOCCATA di voice_direct.h (la stessa del firmware), con il PTT e il pacchettizzatore come nel guscio (voice_direct_board.h): 12 frame da 16 byte per pacchetto,
// CAD prima di parlare, l'ultimo pacchetto con il silenzio che completa e, se serve, atteso fino alla cadenza.
struct LockedMobile {
  vd::Session sess; Port* port = nullptr; char call[10] = "";
  bool talking_ = false, pending_ = false; int nFrames_ = 0; uint8_t frames_[12 * 16]; double pendDue_ = 0; uint32_t txN = 0;
  std::vector<vd::RxAudio> got;
  void begin(const char* c, const uint8_t* pos, Port* p) { snprintf(call, sizeof call, "%s", c); port = p; sess.begin(c, pos, true); }
  bool pttStart(double now) {
    if (talking_ || pending_ || port->busy() || !sess.startOver(now, false)) return false;       // niente CAD qui: lo fa port->busy() (sentito in corso) e startOver rifiuta se si ascolta un turno
    talking_ = true; nFrames_ = 0;
    { uint8_t f[vd::kMaxFrame]; const size_t len = sess.txStartOnly(f, sizeof f, now); if (len) { port->send(f, len); txN++; } }       // il START senza audio, come il guscio
    return true;
  }
  void micFrame(const uint8_t* enc16, double now) {
    if (!talking_) return;
    memcpy(frames_ + nFrames_ * 16, enc16, 16);
    if (++nFrames_ == 12) { send(false, now); nFrames_ = 0; if (sess.turnLimit()) talking_ = false; }
  }
  void pttEnd(double now) {
    if (!talking_) return;
    talking_ = false;
    if (nFrames_ == 0) { sess.endOver(); return; }                                    // il pacchetto era gia' uscito: l'over finisce senza il flag (chi ascolta chiude per silenzio)
    while (nFrames_ < 12) { memset(frames_ + nFrames_ * 16, 0, 16); nFrames_++; }     // il silenzio completa l'ultimo pacchetto
    nFrames_ = 0;
    const double at = sess.lastReadyAt(now);
    if (at > now) { pending_ = true; pendDue_ = at; return; }
    send(true, now);
  }
  bool talking() const { return talking_ || pending_; }
  void loop(double now) {
    uint8_t buf[vd::kMaxFrame]; double rssi = 0, snr = 0;
    for (int g = 0; g < 4; g++) { const size_t n = port->poll(buf, sizeof buf, &rssi, &snr); if (!n) break; sess.onFrame(buf, n, rssi, snr, 5, now); }
    sess.tick(now);
    if (parDue_ > 0 && now >= parDue_) { port->send(parBuf_, vd::kParityLen); parDue_ = 0; }
    if (pending_ && now >= pendDue_) { pending_ = false; send(true, now); }
    vd::RxAudio a; while (sess.popAudio(&a)) got.push_back(a);
  }
  const char* rxCall() const { return sess.peer(); }
  bool rxOpen() const { return sess.rxOver(); }
  uint32_t txPackets() const { return txN; }
 private:
  uint8_t parBuf_[vd::kParityLen]; double parDue_ = 0;
  void send(bool last, double now) {
    uint8_t f[vd::kMaxFrame];
    const size_t len = sess.txPacket(frames_, 192, last, f, sizeof f, now);
    if (len) { port->send(f, len); txN++; }
    if (len && sess.parityPending()) { sess.parityFrame(parBuf_, sizeof parBuf_); parDue_ = now + vd::kStdLastGuardS; }       // la parita' esce dopo la copia del ripetitore, come l'ultimo pacchetto
  }
};

// Il banco di prova: il mezzo e chi gira a ogni passo da 5 ms (mobili e ripetitori).
struct Rig {
  World w; std::vector<std::function<void(double)>> ticks;
  void add(LockedMobile& m) { ticks.push_back([&m](double t) { m.loop(t); }); }
  void add(vs::Repeater& r) { ticks.push_back([&r](double t) { r.loop(t); }); }
  void run(double secs) { const double end = w.now + secs; while (w.now < end) { w.step(0.005); for (auto& f : ticks) f(w.now); } }
  // A parla `packets` pacchetti (un frame del microfono ogni 40 ms) e rilascia il PTT
  void talk(LockedMobile& m, int packets) { uint8_t fr[16]; for (int p = 0; p < packets; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); m.micFrame(fr, w.now); run(0.040); } m.pttEnd(w.now); }
};

}  // namespace vw
