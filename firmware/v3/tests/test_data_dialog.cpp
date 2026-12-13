// Il dialogo prima dei dati dalla mobile (src/data_dialog.h) contro il risponditore VERO del nodo (src/node_responder.h): richiesta, SI, NO con il motivo, nessuna risposta, ripetizione, canale occupato.
#include <cstdio>
#include <deque>
#include <string>

#include "../src/data_dialog.h"
#include "../src/node_responder.h"
#include "testing.h"

using namespace v3;

// Il canale di prova: la mobile e il nodo si parlano con i testi; il nodo risponde dopo un ritardo e puo' perdere i testi.
struct Chan : dd::Carrier {
  nodedlg::Responder node{"IU5HJU/N"};
  nodedlg::Caps caps; double now = 0, replyDelay = 0.5; int lose = 0;          // lose: quanti testi della mobile si perdono in aria prima che il nodo ne senta uno
  bool entered = false; int enters = 0, leaves = 0, sends = 0; bool busy = false;
  std::deque<std::pair<double, std::string>> inbox;                            // risposte in arrivo alla mobile
  bool enter() override { entered = true; enters++; return true; }
  void leave() override { entered = false; leaves++; }
  bool sendText(const char* t) override {
    if (busy) return false;
    sends++;
    if (lose > 0) { lose--; return true; }
    if (node.onText(t, now, caps) && node.hasReply()) { inbox.push_back({now + replyDelay, node.replyText()}); node.replySent(now); }
    return true;
  }
  bool takeText(char* out, size_t cap) override { if (inbox.empty() || inbox.front().first > now) return false; std::snprintf(out, cap, "%s", inbox.front().second.c_str()); inbox.pop_front(); return true; }
};
static dd::Result run(dd::Dialog& d, Chan& c, double secs) {
  for (double t = 0; t < secs; t += 0.1) { c.now += 0.1; const dd::Result r = d.poll(c.now); if (r != dd::Result::Working && r != dd::Result::Idle) return r; }
  return dd::Result::Working;
}

int main() {
  { Chan c; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; dd::Dialog d(&c);
    CHECK(d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0) && d.active() && c.entered && "si comincia: la radio va a R5");
    CHECK(run(d, c, 10) == dd::Result::Go && !d.active() && !c.entered && c.leaves == 1 && c.sends == 1 && "il nodo risponde SI: Go, la radio torna ai dati, un solo testo mandato");
    CHECK(d.poll(c.now) == dd::Result::Idle && "il risultato si da' una volta sola"); }
  { Chan c; c.caps.sdFreeBytes = 0; c.caps.archiveTotalBytes = 50ull << 20; dd::Dialog d(&c);                        // niente spazio sulla SD
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 10) == dd::Result::Denied && std::string(d.reason()) == "PIENO" && c.leaves == 1 && "SD piena: il nodo dice NO PIENO");
  }
  { Chan c; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; c.caps.busy = true; dd::Dialog d(&c);
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 10) == dd::Result::Denied && std::string(d.reason()) == "OCCUPATO" && "nodo occupato: NO OCCUPATO"); }
  { Chan c; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; c.lose = 1; dd::Dialog d(&c);     // il primo testo si perde
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 30) == dd::Result::Go && c.sends == 2 && "primo testo perso: dopo 8 s si ripete una volta e il nodo risponde"); }
  { Chan c; c.lose = 99; dd::Dialog d(&c);                                                                              // il nodo non risponde mai
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 40) == dd::Result::NoAnswer && c.sends == 2 && c.leaves == 1 && !c.entered && "nessuna risposta: dopo 20 s NoAnswer, due testi in tutto, la radio torna ai dati"); }
  { Chan c; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; c.busy = true; dd::Dialog d(&c);   // canale occupato: il testo non parte
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 5) == dd::Result::Working && c.sends == 0 && "canale occupato: si riprova senza mandare");
    c.busy = false; CHECK(run(d, c, 10) == dd::Result::Go && "libero entro 10 s: parte e il nodo risponde SI"); }
  { Chan c; dd::Dialog d(&c); CHECK(!d.begin("IU5HJU", "X", 2, 100, 0) && !c.entered && "un nominativo non valido non apre il dialogo");
    CHECK(d.begin("IU5HJU", "IU5HJU/N", 2, 100, 0) && !d.begin("IU5HJU", "IU5HJU/N", 2, 100, 0) && "un dialogo alla volta");
    d.cancel(); CHECK(!d.active() && !c.entered && c.leaves == 1 && "annullato: la radio torna ai dati"); }
  {   // avviso diretto in modo Dati (14/12/2026)
    Chan c; c.lose = 99; dd::Dialog d(&c);                                                       // nessuno risponde mai: chi e' in Dati non sente R5
    CHECK(d.beginDirect("IU5HJU", "IK5PWR", 2, 9000, 0) && d.direct() && "avviso diretto a un nominativo");
    CHECK(run(d, c, 30) == dd::Result::NoAnswer && c.sends == 1 && c.now < 13.0 && !c.entered && c.leaves == 1 && "nominativo: 10 s, un solo testo, NoAnswer (l'invio parte lo stesso); la radio torna ai dati"); }
  { Chan c; dd::Dialog d(&c);
    CHECK(d.beginDirect("IU5HJU", "CQ", 2, 9000, 0) && d.direct() && "avviso diretto a CQ");
    CHECK(run(d, c, 40) == dd::Result::Go && c.sends == 1 && c.now > 19.0 && c.now < 22.0 && c.leaves == 1 && "CQ: un testo, dopo 20 s Go e la radio torna ai dati"); }
  { Chan c; dd::Dialog d(&c); CHECK(d.beginDirect("IU5HJU", "", 2, 100, 0) && "destinatario vuoto = CQ"); d.cancel();
    CHECK(!d.beginDirect("IU5HJU", "X", 2, 100, 0) && "un nominativo non valido non apre l'avviso"); CHECK(d.begin("IU5HJU", "IU5HJU/N", 2, 100, 0) && !d.direct() && "il dialogo con il nodo non e' diretto"); }
  TEST_MAIN_END();
}
