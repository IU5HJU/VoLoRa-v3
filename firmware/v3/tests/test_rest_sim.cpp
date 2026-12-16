// Simulatore a due stati (docs/hello-r10-nodo-v3.md §15.5): un nodo (RestMachine) e due mobili (WakeTracker) su un canale simulato con due gradini (R10 e R5). MODELLO, nessuna misura su schede:
//   - HELLO «voce» a R10: 1,32 s; commutazione 0,15 s; pacchetto voce a R5: 0,48 s con 0,5 s di pausa fra un pacchetto e l'altro (nella pausa il nodo ripete con il flag RELAYED, 0,46 s);
//   - BEACON «torno a R10» a R5: 0,05 s; due frame sullo stesso gradino che si sovrappongono si perdono; chi trasmette non ascolta; si ascolta solo il gradino su cui si e' per tutta la durata del frame.
// Scenari: sveglia riuscita e voce ripetuta; tenuta e BEACON di ritorno; sveglia persa e ripetizione; due mobili che svegliano insieme; chiamata a vuoto; sveglia durante i dati; nessun nodo in zona.
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "../src/mobile_wake.h"
#include "../src/node_rest.h"

using namespace v3::node;
using namespace v3::mobile;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

enum Kind { WAKE, VOICE, RELAYED, LEAVING, ABORTV };
struct Frame { int from; int rung; double t0, t1; Kind kind; int sender; };            // sender: 0 nodo, 1 mobile A, 2 mobile B
struct World;
struct Station { int id; int rung = 5; double txUntil = -1, rungSince = 0; };

struct World {
  double t = 0; std::vector<Frame> air; Station st[3]; bool nodeHere = true;
  std::function<bool(const Frame&, int rx)> drop;                                        // perdite mirate (prova)
  int heardWake = 0;
  void setRung(int id, int r) { if (st[id].rung != r) { st[id].rung = r; st[id].rungSince = t; } }
  void tx(int id, int rung, double dur, Kind k) { air.push_back({id, rung, t, t + dur, k, id}); st[id].txUntil = t + dur; }
  bool collided(const Frame& f) const { for (auto& g : air) if (&g != &f && g.rung == f.rung && g.sender != f.sender && g.t0 < f.t1 && g.t1 > f.t0) return true; return false; }
  bool hears(int rx, const Frame& f) const {
    if (rx == f.sender || st[rx].rung != f.rung || st[rx].rungSince > f.t0 + 1e-9 || st[rx].txUntil > f.t0 + 1e-9) return false;
    if (rx == 0 && !nodeHere) return false;
    return !collided(f);
  }
};

struct NodeSink : RestSink {
  World* w; std::vector<std::string> logs; int abortRetry = -1, leaving = 0, rest = 0;
  void setRung(int r) override { w->setRung(0, r); }
  void sendAbortVoice(uint8_t r) override { abortRetry = r; }
  void sendBeaconLeaving() override { leaving++; w->tx(0, 5, 0.05, LEAVING); }
  void sendBeaconRest() override { rest++; }
  void sendBeaconTime(uint8_t) override {}
  void log(const char* l) override { logs.push_back(l); }
};

struct Mobile {
  int id; WakeTracker wake; double pttAt = -1, pttEnd = -1, nextPkt = 0, voiceStart = -1, wakeTxEnd = -1; bool talking = false, wakeSent = false, repeated = false, speak = true;
  int pktsSent = 0, relayedHeard = 0; double firstRelayed = -1;
};

struct Sim {
  World w; NodeSink sink; RestMachine node; Mobile m[3]; 
  Sim() : node((sink.w = &w, &sink)) { m[1].id = 1; m[2].id = 2; w.st[1].id = 1; w.st[2].id = 2; }
  void ptt(int id, double at, double dur, bool speak = true) { m[id].pttAt = at; m[id].pttEnd = at + dur; m[id].speak = speak; }
  void step(double dt) {
    w.t += dt; const double t = w.t;
    for (int i = 1; i <= 2; i++) {
      Mobile& M = m[i];
      if (M.pttAt >= 0 && t >= M.pttAt && !M.talking && !M.wakeSent && M.voiceStart < 0) {      // PTT premuto: serve la sveglia?
        const WakeDecision d = M.wake.onPtt(t);
        if (d.wake) { M.wakeSent = true; w.setRung(i, 10); w.t -= 0; w.tx(i, 10, 1.32 + 0.15, WAKE); M.voiceStart = t + d.delayS; M.wakeTxEnd = t + 1.47; }
        else { M.voiceStart = t; }
      }
      if (M.wakeSent && M.wakeTxEnd > 0 && t >= M.wakeTxEnd) { w.setRung(i, 5); M.wakeTxEnd = -1; }
      if (M.voiceStart >= 0 && t >= M.voiceStart && !M.talking && M.speak && t < M.pttEnd) { M.talking = true; M.nextPkt = t; }
      if (M.talking) {
        if (t >= M.pttEnd) M.talking = false;
        else if (t >= M.nextPkt && w.st[i].txUntil <= t) { w.tx(i, 5, 0.48, VOICE); M.nextPkt = t + 0.98; M.pktsSent++; }
      }
      if (M.pttAt >= 0 && !M.talking && M.voiceStart >= 0 && (t >= M.pttEnd) ) { M.pttAt = -1; M.voiceStart = -1; M.wakeSent = false; M.repeated = false; }
    }
    // consegna dei frame finiti in questo passo (copie: deliver() puo' aggiungere frame all'aria)
    const size_t n = w.air.size();
    for (size_t k = 0; k < n; k++) {
      const Frame f = w.air[k];
      if (f.t1 > t || f.t1 <= done_t_) continue;
      for (int rx = 0; rx <= 2; rx++) {
        if (!w.hears(rx, f) || (w.drop && w.drop(f, rx))) continue;
        deliver(f, rx);
      }
    }
    done_t_ = t;
    node.tick(t);
  }
  void deliver(const Frame& f, int rx) {
    if (rx == 0) {
      if (f.kind == WAKE) { w.heardWake++; node.onWake(w.t); }
      else if (f.kind == VOICE && node.state() == RestMachine::VOICE) { node.onVoiceFrame(w.t); w.t += 0; w.air.push_back({0, 5, w.t + 0.02, w.t + 0.48, RELAYED, 0}); w.st[0].txUntil = w.t + 0.48; }
    } else {
      if (f.kind == RELAYED) { m[rx].wake.onRelayed(w.t); m[rx].relayedHeard++; if (m[rx].firstRelayed < 0) m[rx].firstRelayed = w.t; }
      else if (f.kind == LEAVING) m[rx].wake.onLeaving(w.t, 40);
    }
  }
  void run(double until) { while (w.t < until) step(0.01); }
  double done_t_ = 0;
};

int main() {
  {   // 1. sveglia riuscita, voce ripetuta, l'altra mobile sente RELAYED
    Sim s; s.node.tick(0); s.ptt(1, 10.0, 12.0); s.run(25.0);
    CHECK(s.node.wakes() == 1 && s.w.heardWake == 1, "una sveglia sentita dal nodo");
    CHECK(s.m[1].pktsSent >= 8, "A parla: %d pacchetti", s.m[1].pktsSent);
    CHECK(s.m[2].relayedHeard >= 5, "B sente le copie ripetute del nodo (%d)", s.m[2].relayedHeard);
    CHECK(s.m[2].firstRelayed > 11.5 && s.m[2].firstRelayed < 14.0, "B sente il primo RELAYED poco dopo la sveglia (%.2f s)", s.m[2].firstRelayed);
    CHECK(s.node.awake(), "nodo sveglio durante la voce");
  }
  {   // 2. tenuta e BEACON di ritorno: B scopre che il nodo dorme e al PTT successivo sveglia
    Sim s; s.node.tick(0); s.ptt(1, 10.0, 6.0); s.run(60.0);
    CHECK(s.sink.leaving == 1 && !s.node.awake() && s.w.st[0].rung == 10, "dopo la tenuta il nodo manda il BEACON a R5 e torna a R10 (beacon %d)", s.sink.leaving);
    CHECK(!s.m[2].wake.awake(s.w.t), "B ha sentito il BEACON «torno a R10»: il nodo dorme");
    s.ptt(2, 61.0, 5.0); s.run(75.0);
    CHECK(s.node.wakes() == 2 && s.m[1].relayedHeard >= 2, "B sveglia il nodo e A sente la sua voce ripetuta (sveglie %u)", s.node.wakes());
  }
  {   // 2b. dentro la tenuta nessuna sveglia in piu'
    Sim s; s.node.tick(0); s.ptt(1, 10.0, 5.0); s.run(17.0); s.ptt(2, 18.0, 4.0); s.run(30.0);
    CHECK(s.node.wakes() == 1, "B parla 3 s dopo la fine di A: il nodo e' ancora sveglio, nessuna nuova sveglia (%u)", s.node.wakes());
    CHECK(s.m[1].relayedHeard >= 2 && s.m[2].pktsSent >= 3, "la voce di B passa subito");
  }
  {   // 3. sveglia persa: la mobile non sente RELAYED e la ripete una volta
    Sim s; s.node.tick(0); int dropped = 0;
    s.w.drop = [&](const Frame& f, int rx) { if (f.kind == WAKE && rx == 0 && dropped < 1) { dropped++; return true; } return false; };
    s.ptt(1, 10.0, 12.0);
    for (double t = 0; t < 30.0; t += 0.01) { s.step(0.01); if (s.m[1].talking && s.m[1].wake.shouldRepeatWake(s.w.t) && !s.m[1].repeated) { s.m[1].repeated = true; s.w.setRung(1, 10); s.w.tx(1, 10, 1.32, WAKE); } }
    CHECK(dropped == 1 && s.node.wakes() >= 1, "la prima sveglia e' persa, la ripetizione arriva (sveglie al nodo %u)", s.node.wakes());
    CHECK(s.m[2].relayedHeard >= 1, "poi la voce viene ripetuta");
  }
  {   // 4. chiamata a vuoto
    Sim s; s.node.tick(0); s.ptt(1, 10.0, 0.5, false); s.run(25.0);
    CHECK(s.node.emptyCalls() == 1 && s.w.st[0].rung == 10 && s.sink.leaving == 0, "sveglia senza voce: il nodo rientra a R10 senza BEACON (chiamate a vuoto %u)", s.node.emptyCalls());
  }
  {   // 5. sveglia durante i dati
    Sim s; s.node.tick(0); s.node.onDataHello(5.0); s.ptt(1, 10.0, 5.0); s.run(20.0);
    CHECK(s.sink.abortRetry == 45 && s.node.state() != RestMachine::DATA, "sveglia durante una sessione dati: ABORT «voce» con riprova 45 s e nodo a R5");
  }
  {   // 6. nessun nodo in zona: la mobile sveglia, nessuno risponde, la voce diretta fra mobili arriva
    Sim s; s.w.nodeHere = false; s.node.tick(0); s.ptt(1, 10.0, 8.0); s.run(25.0);
    CHECK(s.node.wakes() == 0 && s.m[1].wake.wakes() >= 1, "senza nodo la sveglia parte ma nessuno la sente (sveglie fatte %u)", s.m[1].wake.wakes());
    CHECK(s.m[1].pktsSent >= 6, "la voce parte lo stesso dopo 1,6 s (pacchetti %d)", s.m[1].pktsSent);
    s.ptt(1, 40.0, 3.0); s.run(50.0);
    CHECK(s.m[1].wake.wakes() >= 2, "al PTT successivo (oltre la tenuta) sveglia ancora: costo accettato di «Via nodo» senza nodo");
  }
  for (int variante = 0; variante < 2; variante++) {   // 7. due mobili svegliano insieme: le sveglie si scontrano; la ripetizione ha senso solo con uno scarto casuale diverso
    Sim s; s.node.tick(0); s.m[1].wake.setRepeatJitterS(0.0); s.m[2].wake.setRepeatJitterS(variante == 0 ? 0.0 : 1.1);
    s.ptt(1, 10.0, 10.0); s.ptt(2, 10.4, 10.0);
    double firstWake = -1;
    for (double t = 0; t < 20.0; t += 0.01) {
      s.step(0.01);
      if (firstWake < 0 && s.node.wakes() > 0) firstWake = s.w.t;
      for (int i = 1; i <= 2; i++) if (s.m[i].talking && !s.m[i].repeated && s.m[i].wake.shouldRepeatWake(s.w.t)) { s.m[i].repeated = true; s.w.setRung(i, 10); s.w.tx(i, 10, 1.32, WAKE); }
    }
    if (variante == 0) CHECK(s.node.wakes() == 0, "senza scarto casuale le due sveglie si scontrano e anche le due ripetizioni: il nodo non si sveglia (sveglie %u)", s.node.wakes());
    else CHECK(s.node.wakes() >= 1 && firstWake > 12.0, "con scarto casuale diverso la ripetizione passa e il nodo si sveglia (a %.1f s)", firstWake);
  }
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
