// Il nodo a due stati (src/node_rest.h): riposo a R10, sveglia per la voce a R5, tenuta, ritorno con il BEACON, voce contro dati, chiamata a vuoto, BEACON dell'ora ogni 10 minuti.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/node_rest.h"

using namespace v3::node;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Rec : RestSink {
  std::vector<int> rungs; int aborts = 0, abortRetry = 0, beaconRest = 0, beaconLeaving = 0, rungAtLeaving = -1, beaconTime = 0, holdAnnounced = 0; std::vector<std::string> logs;
  void setRung(int r) override { rungs.push_back(r); }
  void sendAbortVoice(uint8_t r) override { aborts++; abortRetry = r; }
  void sendBeaconLeaving() override { beaconLeaving++; rungAtLeaving = rung(); }
  void sendBeaconRest() override { beaconRest++; }
  void sendBeaconTime(uint8_t h) override { beaconTime++; holdAnnounced = h; }
  void log(const char* l) override { logs.push_back(l); }
  int rung() const { return rungs.empty() ? -1 : rungs.back(); }
};
static void run(RestMachine& m, double from, double to, double step = 0.5) { for (double t = from; t <= to; t += step) m.tick(t); }

int main() {
  {   // all'avvio: riposo a R10
    Rec r; RestMachine m(&r); m.tick(0);
    CHECK(m.state() == RestMachine::REST && r.rung() == 10 && !m.awake(), "all'avvio il nodo e' a riposo su R10");
  }
  {   // 1. sveglia riuscita e voce ripetuta, poi tenuta e ritorno
    Rec r; RestMachine m(&r); m.tick(0);
    m.onWake(10.0);
    CHECK(m.state() == RestMachine::VOICE && r.rung() == 5 && m.awake() && m.wakes() == 1, "la sveglia porta il nodo a R5, sveglio");
    m.onVoiceFrame(11.0); m.onVoiceFrame(13.0); m.onVoiceFrame(20.0);
    run(m, 20.5, 59.0);
    CHECK(m.state() == RestMachine::VOICE && m.awake(), "39 s dopo l'ultimo pacchetto il nodo e' ancora sveglio (tenuta 40 s)");
    run(m, 59.5, 61.0);
    CHECK(m.state() == RestMachine::REST && r.rung() == 10 && !m.awake(), "40 s dopo l'ultimo pacchetto torna a R10");
    CHECK(r.beaconLeaving == 1 && r.rungAtLeaving == 5, "scaduta la tenuta manda il BEACON «torno a R10» ancora a R5 (le mobili in voce ascoltano solo R5)");
    CHECK(r.beaconRest == 1, "dopo il rientro manda «sono a R10» a R10 (per le mobili in Dati)");
  }
  {   // la voce rinnova la tenuta
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(1.0); m.onVoiceFrame(2.0);
    for (double t = 2.0; t < 100.0; t += 5.0) { m.onVoiceFrame(t); m.tick(t); }
    CHECK(m.awake() && m.awakeUntil() > 100.0, "con la voce che continua il nodo resta sveglio");
  }
  {   // 6. chiamata a vuoto: nessuno START
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(5.0);
    run(m, 5.5, 10.0);
    CHECK(m.state() == RestMachine::VOICE, "entro pochi secondi aspetta lo START");
    run(m, 10.5, 12.0);
    CHECK(m.state() == RestMachine::REST && r.rung() == 10 && m.emptyCalls() == 1, "senza START rientra a R10 (chiamata a vuoto)");
    CHECK(r.beaconRest == 0 && r.beaconLeaving == 0, "una chiamata a vuoto non manda nessun BEACON di ritorno");
  }
  {   // sveglia ripetuta in VOICE: rinnova la tenuta, non conta come uscita
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(1.0); m.onVoiceFrame(2.0); m.onWake(30.0);
    CHECK(m.state() == RestMachine::VOICE && m.awakeUntil() >= 69.9 && r.rung() == 5, "una seconda sveglia in VOICE rinnova la tenuta");
  }
  {   // 4. voce contro dati: sveglia durante una sessione dati
    Rec r; RestMachine m(&r); m.tick(0);
    m.onDataHello(5.0);
    CHECK(m.state() == RestMachine::DATA && r.rung() == 10, "un HELLO dati porta in DATI senza cambiare gradino");
    m.onWake(8.0);
    CHECK(r.aborts == 1 && r.abortRetry == 45 && m.state() == RestMachine::VOICE && r.rung() == 5, "sveglia durante i dati: ABORT per voce (riprova 45 s = tenuta 40 + 5) e passa a R5");
    m.onVoiceFrame(9.0); run(m, 9.5, 50.5);
    CHECK(m.state() == RestMachine::REST && r.rung() == 10, "poi rientra a riposo");
  }
  {   // sveglia a riposo senza sessione dati: nessun ABORT
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(5.0);
    CHECK(r.aborts == 0, "a riposo non c'e' nessuna sessione da interrompere");
    Rec r2; RestMachine m2(&r2); m2.tick(0); m2.onDataHello(5.0); m2.onDataDone(20.0); m2.onWake(30.0);
    CHECK(r2.aborts == 0 && m2.state() == RestMachine::VOICE, "dati finiti prima della sveglia: nessun ABORT");
  }
  {   // dati: a R10 si torna a riposo a fine sessione
    Rec r; RestMachine m(&r); m.tick(0); m.onDataHello(5.0); m.onDataDone(15.0);
    CHECK(m.state() == RestMachine::REST && r.rung() == 10, "fine dei dati: riposo, sempre R10");
  }
  {   // in VOICE un HELLO dati non si sente (radio a R5): lo stato non cambia
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(1.0); m.onDataHello(2.0);
    CHECK(m.state() == RestMachine::VOICE, "in VOICE l'HELLO dati non cambia lo stato");
  }
  {   // BEACON dell'ora: ogni 10 minuti, solo a riposo, con la tenuta annunciata, uscita breve a R5 e ritorno
    Rec r; RestMachine m(&r); m.tick(0); run(m, 1.0, 1250.0, 1.0);
    CHECK(r.beaconTime == 2 && r.holdAnnounced == 40 && r.rung() == 10, "in 20 minuti due BEACON dell'ora (tenuta 40 s annunciata), poi di nuovo a R10 (BEACON %d)", r.beaconTime);
    Rec r2; RestMachine m2(&r2); m2.tick(0); m2.onWake(500.0); m2.onVoiceFrame(501.0); for (double t = 501; t < 700; t += 1) { m2.onVoiceFrame(t); m2.tick(t); }
    CHECK(r2.beaconTime == 0, "in VOICE niente BEACON dell'ora (la voce occupa R5)");
  }
  {   // tenuta regolabile
    Rec r; RestMachine m(&r); m.setHoldS(5.0); CHECK(m.holdS() == 10.0, "tenuta minima 10 s"); m.setHoldS(500.0); CHECK(m.holdS() == 120.0, "tenuta massima 120 s");
    m.setHoldS(20.0); m.tick(0); m.onWake(1.0); m.onVoiceFrame(2.0); run(m, 2.5, 21.0);
    CHECK(m.awake(), "tenuta 20 s: a 19 s ancora sveglio"); run(m, 21.5, 23.0); CHECK(!m.awake() && r.rung() == 10, "tenuta 20 s: a 21 s rientra");
    CHECK(r.rung() == 10, "ritorno a R10");
    Rec r2; RestMachine m2(&r2); m2.setHoldS(120.0); m2.tick(0); m2.onDataHello(1.0); m2.onWake(2.0);
    CHECK(r2.abortRetry == 125, "riprova dell'ABORT = tenuta + 5 s (125 s)");
  }
  {   // le righe di misura M3/M6 ci sono
    Rec r; RestMachine m(&r); m.tick(0); m.onWake(1.0); m.onVoiceFrame(2.0); run(m, 2.5, 45.0);
    bool sv = false, te = false; for (auto& l : r.logs) { if (l.find("SVEGLIA") != std::string::npos) sv = true; if (l.find("tenuta finita") != std::string::npos) te = true; }
    CHECK(sv && te, "righe di log per la sveglia (M3) e per la fine della tenuta (M6)");
  }
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
