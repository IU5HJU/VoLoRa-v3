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

// Il canale con la SONDA a R10 (17/12/2026): un nodo a riposo risponde all'HELLO «dati per il nodo» con l'ACK dopo 3 s; un nodo in voce non lo sente.
struct PChan : Chan {
  bool hears = true; double ackAt = -1; int psends = 0, pends = 0; bool pe = false;
  bool probeBegin() override { pe = true; return true; }
  bool probeSend(const char*) override { psends++; if (hears) ackAt = now + 3.0; return true; }
  bool probeReply(const char*) override { return ackAt >= 0 && now >= ackAt; }
  void probeEnd() override { pe = false; pends++; }
};

// Il destinatario in Voce (23/12/2026): risponde «SI RIAVVIO» e, dopo il riavvio, manda il PRONTO a R10.
struct RChan : dd::Carrier {
  double now = 0, replyAt = 2.0, readyAt = 12.0; bool entered = false; int enters = 0, leaves = 0; bool replied = false, readyOut = false;
  bool enter() override { entered = true; enters++; return true; }
  void leave() override { entered = false; leaves++; }
  bool sendText(const char*) override { return true; }
  bool takeText(char* out, size_t cap) override {
    if (!replied && now >= replyAt) { replied = true; std::snprintf(out, cap, "V3 IK5XYZ>IU5HJU SI RIAVVIO"); return true; }
    if (replied && !readyOut && readyAt > 0 && now >= readyAt) { readyOut = true; std::snprintf(out, cap, "V3 IK5XYZ>IU5HJU PRONTO"); return true; }
    return false;
  }
};
static dd::Result runR(dd::Dialog& d, RChan& c, double secs) {
  for (double t = 0; t < secs; t += 0.1) { c.now += 0.1; const dd::Result r = d.poll(c.now); if (r != dd::Result::Working && r != dd::Result::Idle) return r; }
  return dd::Result::Working;
}

int main() {
  {   // la seconda copia si scarta, ma un testo diverso con lo STESSO identificativo no (il PRONTO dopo il riavvio dell'altra scheda: prova su schede 23/12/2026)
    dd::TextCopy c;
    CHECK(!c.isCopy("IZ5FSN", 1, "V3 IZ5FSN>IU5HJU SI RIAVVIO") && "prima copia");
    CHECK(c.isCopy("IZ5FSN", 1, "V3 IZ5FSN>IU5HJU SI RIAVVIO") && "seconda copia: scartata");
    CHECK(!c.isCopy("IZ5FSN", 1, "V3 IZ5FSN>IU5HJU PRONTO") && "stesso identificativo ma testo diverso: NON e' una copia");
    CHECK(!c.isCopy("IK5XYZ", 1, "V3 IZ5FSN>IU5HJU PRONTO") && "altro mittente: nuovo");
    c.reset(); CHECK(!c.isCopy("IK5XYZ", 1, "V3 IZ5FSN>IU5HJU PRONTO") && "dopo reset e' nuovo"); }
  {   // SI RIAVVIO: la radio torna ai dati subito, l'invio parte solo al PRONTO
    RChan c; dd::Dialog d(&c);
    CHECK(d.beginDirect("IU5HJU", "IK5XYZ", 2, 11000, 0) && "avviso diretto");
    CHECK(runR(d, c, 6.0) == dd::Result::Working && d.active() && c.leaves == 1 && !c.entered && "dopo il SI RIAVVIO la radio e' gia' tornata ai dati e il dialogo aspetta");
    CHECK(runR(d, c, 20.0) == dd::Result::Go && d.readyHeard() && c.leaves == 1 && c.now < 12.5 && "il PRONTO da' il via subito (a 12 s, non dopo 40 s), nessun secondo leave");
    CHECK(d.poll(c.now) == dd::Result::Idle && "una volta sola"); }
  {   // nessun PRONTO: dopo 40 s si prova comunque
    RChan c; c.readyAt = -1; dd::Dialog d(&c); d.beginDirect("IU5HJU", "IK5XYZ", 2, 11000, 0);
    const dd::Result r = runR(d, c, 60.0);
    CHECK(r == dd::Result::Go && !d.readyHeard() && c.now > 40.0 && c.now < 46.0 && "senza PRONTO si parte comunque dopo circa 40 s"); }
  {   // sonda a R10 (17/12/2026): nodo a riposo = ACK = Go senza testo
    PChan c; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; dd::Dialog d(&c);
    CHECK(d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0) && d.active() && !c.entered && c.pe && "con la sonda la radio NON va a R5: resta a R10");
    CHECK(run(d, c, 10) == dd::Result::Go && d.probed() && c.enters == 0 && c.sends == 0 && c.psends == 1 && c.pends == 1 && !c.pe && !d.active() && "ACK dal nodo a riposo: Go, nessun testo, un solo HELLO");
    CHECK(d.poll(c.now) == dd::Result::Idle && "il risultato si da' una volta sola"); }
  {   // nodo in voce: nessun ACK entro 4 s, si passa al testo a R5 come prima
    PChan c; c.hears = false; c.caps.sdFreeBytes = 100ull << 20; c.caps.archiveTotalBytes = 50ull << 20; dd::Dialog d(&c);
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 3.0) == dd::Result::Working && c.enters == 0 && "entro 4 s si aspetta ancora l'ACK");
    CHECK(run(d, c, 20) == dd::Result::Go && !d.probed() && c.enters == 1 && c.sends == 1 && c.psends == 1 && c.pends == 1 && c.leaves == 1 && "senza ACK: testo a R5, il nodo risponde SI, la radio torna ai dati"); }
  {   // nodo in voce che dice NO (SD piena): il NO arriva dal testo
    PChan c; c.hears = false; c.caps.sdFreeBytes = 0; c.caps.archiveTotalBytes = 50ull << 20; dd::Dialog d(&c);
    d.begin("IU5HJU", "IU5HJU/N", 2, 38000, 0);
    CHECK(run(d, c, 20) == dd::Result::Denied && std::string(d.reason()) == "PIENO" && "dopo la sonda a vuoto il NO PIENO arriva dal testo"); }
  {   // annullato durante la sonda
    PChan c; dd::Dialog d(&c); d.begin("IU5HJU", "IU5HJU/N", 2, 100, 0); d.cancel();
    CHECK(!d.active() && c.pends == 1 && !c.entered && c.leaves == 0 && "annullato nella sonda: la radio torna com'era, nessun leave del testo"); }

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
