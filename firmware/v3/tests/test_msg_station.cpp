// Messaggi di testo (msg_engine.h) attaccati alla Station (medium.h) nel mondo simulato a piu' stazioni: la radio e' quella finta di sim_world_n.h (gradino da accordare per sentire).
// Solo PC, mai su schede.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sim_world_n.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Rig {
  WorldN w;
  std::vector<MemStore> stores;
  std::vector<std::unique_ptr<Station>> st;
  std::vector<std::unique_ptr<msg::Engine>> eng;
  Rig(uint64_t seed, int n, const char* const* calls) : w(seed, n), stores(n) {
    const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'k', 't'};
    for (int i = 0; i < n; i++) {
      st.emplace_back(new Station(reinterpret_cast<const uint8_t*>(calls[i]), strlen(calls[i]), false, false, &w.radio[i], &stores[i], kWindowFrames, true));
      w.st[i] = st[i].get(); w.switchS = 0.060;       // cambio di gradino 60 ms: il doppio della misura (25-30 ms dai log dell autore, 22/12/2026)
      eng.emplace_back(new msg::Engine(calls[i], st[i]->msgAir()));
      eng[i]->setPosition(pos);
      st[i]->attachMsg(eng[i].get());
    }
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) w.link(i, j, sensitivityDbm(10) + 25);
  }
  int count(int i, msg::StatusKind k, msg::Status* last = nullptr) { int c = 0; msg::Status s; while (eng[i]->takeStatus(&s)) if (s.kind == k) { c++; if (last) *last = s; } return c; }
};
static const uint8_t* T(const char* s) { return reinterpret_cast<const uint8_t*>(s); }

int main() {
  const char* calls[3] = {"IU5HJU", "IK5XYZ", "IZ5FSN"};
  {   // 1. diretto fra due mobili a riposo a R10: la prima copia e' a R10 (decisione del 23/12/2026) e basta; ACK e «consegnato»
    Rig r(5, 3, calls);
    const int id = r.eng[0]->submit("IK5XYZ", T("Ciao, arrivo alle 18"), 20, false, 0.0);
    CHECK(id >= 0, "submit");
    double tDone = -1; r.w.run(80.0, [&]() { if (tDone < 0 && !r.eng[0]->busy()) tDone = r.w.t; return false; });
    std::printf("  diretto fra due mobili in Dati (prima copia a R10): ACK dopo %.1f s\n", tDone);
    msg::Incoming in; int got = 0;
    while (r.eng[1]->takeIncoming(&in)) { got++; CHECK(!strcmp(in.frm, "IU5HJU") && in.rung == 1 && !strcmp((const char*)in.text, "Ciao, arrivo alle 18"), "contenuto e gradino R10"); }
    CHECK(got == 1, "una consegna (%d)", got);
    CHECK(r.eng[2]->takeIncoming(&in) == false, "il terzo non riceve un diretto non suo");
    msg::Status s; CHECK(r.count(0, msg::StatusKind::Delivered, &s) == 1 && (s.heard & mesh::kHeardR10), "ACK ricevuto con il gradino R10 (sentito 0x%x)", s.heard);
    CHECK(r.w.radio[0].minSwitchToTx > 1e8, "nessun cambio di gradino: il destinatario in Dati sta a R10 come il mittente");
    CHECK(r.st[0]->msgRung() == -1 && r.w.radio[0].rung == 10 && r.w.radio[1].rung == 10, "a fine invio la radio torna al gradino del collegamento (%d, %d)", r.w.radio[0].rung, r.w.radio[1].rung);
    CHECK(!r.st[0]->wantsRadio(r.w.t) && !r.st[1]->wantsRadio(r.w.t), "nessuna richiesta di radio a fine lavoro");
  }
  {   // 2. il destinatario sta a R5 (voce): arriva con la prima copia a R5
    Rig r(6, 3, calls);
    r.st[1]->parkAtRung(5);
    r.eng[0]->submit("IK5XYZ", T("voce"), 4, false, 0.0);
    r.w.run(60.0, [&]() { return false; });
    msg::Incoming in; int got = 0; while (r.eng[1]->takeIncoming(&in)) { got++; CHECK(in.rung == 0, "ricevuto a R5"); }
    CHECK(got == 1 && r.count(0, msg::StatusKind::Delivered) == 1, "consegnato (%d)", got);
    CHECK(r.eng[0]->peerHeard("IK5XYZ", r.w.t) & mesh::kHeardR5, "memoria: sentito a R5");
    CHECK(r.w.radio[0].minSwitchToTx >= 0.0999 && r.w.radio[0].minSwitchToTx < 1e8, "fra il cambio di gradino (R10 -> R5) e la trasmissione passa almeno il tempo di sicurezza (%.3f s)", r.w.radio[0].minSwitchToTx);
  }
  {   // 3. CQ: lo sentono tutti e due, nessun ACK, nessuna risposta
    Rig r(7, 3, calls);
    r.eng[0]->submit("CQ", T("CQ a tutti"), 10, false, 0.0);
    r.w.run(60.0, [&]() { return false; });
    msg::Incoming in; int a = 0, b = 0;
    while (r.eng[1]->takeIncoming(&in)) { a++; CHECK(in.cq, "CQ"); }
    while (r.eng[2]->takeIncoming(&in)) b++;
    CHECK(a == 1 && b == 1, "CQ ricevuto una volta da ciascuno (%d, %d)", a, b);
    CHECK(!r.eng[0]->busy(), "CQ concluso");
  }
  {   // 4. nessuno in ascolto: dopo i ritentativi, non consegnato; la Station non resta bloccata
    Rig r(8, 3, calls);
    for (int j = 1; j < 3; j++) r.w.prx[0][j] = r.w.prx[j][0] = -200.0;
    r.eng[0]->submit("IK5XYZ", T("nessuno"), 7, false, 0.0);
    r.w.run(1000.0, [&]() { return false; });
    msg::Status s; CHECK(r.count(0, msg::StatusKind::Failed, &s) == 1 && s.attempts == 5, "non consegnato dopo 5 tentativi");
    CHECK(r.st[0]->msgRung() == -1 && !r.st[0]->wantsRadio(r.w.t), "radio libera");
  }
  {   // 5. risposta: B risponde ad A subito dopo, i due si scambiano messaggi
    Rig r(9, 3, calls);
    r.eng[0]->submit("IK5XYZ", T("ping"), 4, false, 0.0);
    r.w.run(40.0, [&]() { return false; });
    r.eng[1]->submit("IU5HJU", T("pong"), 4, false, r.w.t);
    r.w.run(r.w.t + 40.0, [&]() { return false; });
    msg::Incoming in; int got = 0; while (r.eng[0]->takeIncoming(&in)) { got++; CHECK(!strcmp((const char*)in.text, "pong"), "pong"); }
    CHECK(got == 1 && r.count(1, msg::StatusKind::Delivered) == 1, "risposta consegnata e confermata (%d)", got);
  }
  {   // 6. NODO con Station vera: ripetizione di un messaggio via nodo il cui destinatario NON risponde mai (28/12/2026, log dell'autore: al secondo tentativo il nodo restava a R5 per minuti)
    const char* calls3[3] = {"IU5HJU", "IK5NOD", "IZ5FSN"};
    Rig r(11, 3, calls3);
    r.eng[1]->setRelay(true);                                  // il nodo
    r.w.link(0, 2, -200); r.w.link(1, 2, -200);                 // il destinatario (IZ5FSN) non e' raggiungibile da nessuno: non risponde mai
    r.eng[0]->submit("IZ5FSN", T("nessuno risponde"), 16, false, 0.0, "IK5NOD");
    double fermoMax = 0, dal = -1; int sampled = 0;
    const int copieAttese = 0;
    (void)copieAttese;
    r.w.run(1500.0, [&]() {                                      // 25 minuti: tutti i ritentativi (10 s, 30 s, 2 min, 10 min)
      const bool fuori = r.st[1]->msgRung() >= 0 && r.w.radio[1].rung != 10;       // il nodo sta su un gradino del messaggio (non su quello di riposo)
      if (fuori) { if (dal < 0) dal = r.w.t; if (r.w.t - dal > fermoMax) fermoMax = r.w.t - dal; } else dal = -1;
      sampled++; return false;
    });
    std::printf("  nodo con destinatario muto: il tempo piu' lungo passato fuori dal gradino di riposo e' %.1f s (giri %d)\n", fermoMax, sampled);
    CHECK(fermoMax < 30.0, "il nodo non resta bloccato su un gradino del messaggio (%.1f s)", fermoMax);
    CHECK(r.st[1]->msgRung() == -1 && r.w.radio[1].rung == 10, "a fine lavoro il nodo e' a riposo su R10 (msgRung %d, radio R%d)", r.st[1]->msgRung(), r.w.radio[1].rung);
    CHECK(!r.eng[1]->busy(), "il nodo ha finito (coda libera dopo i ritentativi)");
  }
  {   // 7. la riconfigurazione del modem FALLISCE una volta al secondo tentativo (28/12/2026: ok_ resta falso e la TX non parte piu'): la Station deve riprovare a configurare il gradino
    const char* calls3[3] = {"IU5HJU", "IK5NOD", "IZ5FSN"};
    Rig r(12, 3, calls3);
    r.eng[1]->setRelay(true);
    r.w.link(0, 2, -200); r.w.link(1, 2, -200);
    r.eng[0]->submit("IZ5FSN", T("riconfigura"), 11, false, 0.0, "IK5NOD");
    bool armato = false; double dal = -1, fermoMax = 0;
    r.w.run(300.0, [&]() {
      if (!armato && r.w.t > 15.0) { r.w.radio[1].failNextSetRung = true; armato = true; }              // dopo il primo tentativo: il prossimo cambio di gradino del nodo fallisce
      const bool fuori = r.st[1]->msgRung() >= 0 && r.w.radio[1].rung != 10;
      if (fuori) { if (dal < 0) dal = r.w.t; if (r.w.t - dal > fermoMax) fermoMax = r.w.t - dal; } else dal = -1;
      return false;
    });
    std::printf("  nodo con una riconfigurazione fallita: il tempo piu' lungo fuori dal riposo e' %.1f s\n", fermoMax);
    CHECK(fermoMax < 30.0, "dopo una riconfigurazione fallita il nodo non resta bloccato (%.1f s)", fermoMax);
    CHECK(r.w.radio[1].ok && r.st[1]->msgRung() == -1 && r.w.radio[1].rung == 10, "a fine lavoro il nodo e' a riposo e la radio e' a posto");
  }
  std::printf("firmware/v3 messaggi nella Station (medium.h, mondo simulato): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
