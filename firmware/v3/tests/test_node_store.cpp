// Archivio logico del nodo (src/node_store.h): ritentativi a scalare, eventi, conferma, scadenza, CQ una sola volta, nodo alleato nel CQ.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/node_responder.h"
#include "../src/node_store.h"
#include "testing.h"

using namespace v3::nodestore;

static int drain(Store& s, double now, std::vector<Action>& out) { Action a; int n = 0; while (s.poll(now, &a)) { out.push_back(a); n++; if (n > 50) break; } return n; }

static void schedule() {
  const double want[] = {600, 600, 600, 600, 600, 1200, 2400, 4800, 9600, 19200, 38400, 76800, 86400, 86400};
  bool ok = true;
  for (int k = 0; k < 14; k++) if (gapAfter(k) != want[k]) { std::printf("gapAfter(%d) = %.0f, atteso %.0f\n", k, gapAfter(k), want[k]); ok = false; }
  CHECK(ok && "gli intervalli: 5 da 10 minuti, poi 20, 40, 80, 160, 320, 640, 1280 minuti e 24 ore (come tools/sim_percorso.py)");
  Store s; s.add("IU5HJU", "IK5PWR", 5000, 1, 0.0);
  int att = 0; double lastT = 0;
  for (double t = 0; t <= kExpiryS - 1; t += 30) { std::vector<Action> v; drain(s, t, v); for (auto& a : v) if (a.type == Action::TryForward) { att++; lastT = t; } }
  CHECK(att == 18 && "in 7 giorni 18 tentativi a calendario, non 1009");
  CHECK(lastT > 5 * 86400 && "l'ultimo tentativo e' dopo il quinto giorno (uno al giorno)");
}

static void events() {
  Store s; s.add("IU5HJU", "IK5PWR", 5000, 7, 0.0);
  std::vector<Action> v; drain(s, 0.0, v);
  CHECK(v.size() == 1 && v[0].type == Action::TryForward && "primo tentativo subito");
  v.clear(); drain(s, 5.0, v); CHECK(v.empty() && "nessun altro tentativo prima di 10 minuti");
  s.event(Ev::HeardRecipient, "IK5PWR", 100.0); v.clear(); drain(s, 100.0, v);
  CHECK(v.empty() && "il destinatario risentito troppo presto non fa ritentare (meno di 10 minuti dall'ultimo)");
  s.event(Ev::HeardRecipient, "IK5PWR", 700.0); v.clear(); drain(s, 700.0, v);
  CHECK(v.size() == 1 && "il destinatario risentito dopo 10 minuti: tentativo subito");
  s.event(Ev::HeardRecipient, "ZZ9ZZ", 5000.0); v.clear(); drain(s, 900.0, v);
  CHECK(v.empty() && "un altro nominativo non c'entra");
  s.event(Ev::NetBack, "", 760.0); v.clear(); drain(s, 760.0, v);
  CHECK(v.size() == 1 && "il ritorno di Internet fa ritentare dopo almeno un minuto");
  s.event(Ev::NetBack, "", 770.0); v.clear(); drain(s, 770.0, v);
  CHECK(v.empty() && "ma non a raffica (10 s dopo il tentativo precedente)");
  s.event(Ev::RecipientAsks, "IK5PWR", 780.0); v.clear(); drain(s, 780.0, v);
  CHECK(v.size() == 1 && "se il destinatario chiede al nodo, il tentativo e' subito e senza limite");
}

static void delivery() {
  Store s; int i = s.add("IU5HJU", "IK5PWR", 5000, 9, 0.0);
  std::vector<Action> v; drain(s, 0.0, v);
  s.attemptDone(i, true);
  v.clear(); drain(s, 1000.0, v);
  CHECK(v.empty() && s.entry(i).st == St::Delivered && "consegnato: nessun altro tentativo; la conferma aspetta il mittente");
  s.event(Ev::HeardSender, "IK5XYZ", 1100.0); v.clear(); drain(s, 1100.0, v);
  CHECK(v.empty() && "un altro mittente non fa partire la conferma");
  s.event(Ev::HeardSender, "iu5hju", 1200.0); v.clear(); drain(s, 1200.0, v);
  CHECK(v.size() == 1 && v[0].type == Action::ConfirmToSender && "il mittente risentito: parte «consegnato a ...»");
  s.notified(i);
  CHECK(s.count() == 0 && s.bytesOf("IU5HJU") == 0 && "dopo l'avviso l'oggetto e la quota si liberano");
}

static void expiry() {
  Store s; int i = s.add("IU5HJU", "IK5PWR", 5000, 11, 0.0);
  std::vector<Action> v; drain(s, kExpiryS + 1, v);
  bool exp = false; for (auto& a : v) if (a.type == Action::ExpiredToSender) exp = true;
  CHECK(exp && "dopo 7 giorni: avviso di scadenza al mittente");
  s.notified(i); CHECK(s.count() == 0 && "e l'oggetto si cancella");
}

static void cq() {
  Store s; int i = s.add("IU5HJU", "cq", 5000, 12, 0.0);
  CHECK(s.entry(i).cq && std::strcmp(s.entry(i).fin, "CQ") == 0 && "il destinatario CQ si riconosce anche in minuscolo");
  s.setBusy(true); std::vector<Action> v; drain(s, 10.0, v);
  CHECK(v.empty() && "nodo occupato: il CQ aspetta");
  s.setBusy(false); v.clear(); drain(s, 20.0, v);
  CHECK(v.size() == 1 && v[0].type == Action::SendCq && "libero: il CQ parte");
  s.cqDone(i); v.clear(); drain(s, 40.0, v);
  CHECK(v.empty() && s.count() == 0 && "una sola volta: dopo il CQ l'oggetto si cancella, niente ripetizioni");
  Store t; t.add("IU5HJU", "CQ", 5000, 13, 0.0); t.setBusy(true); v.clear(); drain(t, 400.0, v);
  CHECK(v.empty() && t.count() == 0 && "occupato oltre 5 minuti: il CQ si lascia perdere e si cancella");
}

// Dialogo, sessione, archivio e consegna insieme: la quota del mittente si libera solo quando l'oggetto lascia l'archivio.
static void together() {
  using namespace v3::nodedlg;
  Responder r("IU5HJU/N"); Store s; Caps c; c.sdFreeBytes = 100ull * 1024 * 1024; c.archiveTotalBytes = 50ull * 1024 * 1024;
  char t[80]; v3::dr::encodeRequest(t, sizeof t, "IU5HJU", "IU5HJU/N", 2, 38000);
  CHECK(r.onText(t, 0.0, c) && std::string(r.replyText()) == "V3 IU5HJU/N>IU5HJU SI" && "richiesta per il nodo: SI");
  r.replySent(0.5);
  CHECK(r.senderBytes("IU5HJU") == 38000 && "quota riservata alla risposta SI");
  r.sessionEnded(true);                                              // la sessione e' riuscita: l'oggetto e' sulla SD, con destinatario finale IK5PWR (opzione 10)
  int i = s.add("IU5HJU", "IK5PWR", 38000, 21, 1.0);
  std::vector<Action> v; drain(s, 1.0, v);
  CHECK(v.size() == 1 && v[0].type == Action::TryForward && "il nodo prova a consegnare");
  s.attemptDone(i, true); s.event(Ev::HeardSender, "IU5HJU", 50.0); v.clear(); drain(s, 50.0, v);
  CHECK(v.size() == 1 && v[0].type == Action::ConfirmToSender && "consegnato e mittente risentito: avviso");
  s.notified(i); r.objectGone("IU5HJU", 38000);
  CHECK(r.senderBytes("IU5HJU") == 0 && s.count() == 0 && "oggetto cancellato: quota libera, indice vuoto");
}

static void full() {
  Store s; int n = 0; for (int i = 0; i < 20; i++) if (s.add("IU5HJU", "IK5PWR", 100, static_cast<uint16_t>(i), 0.0) >= 0) n++;
  CHECK(n == Store::kN && s.bytesOf("IU5HJU") == 100ull * Store::kN && "indice pieno: oltre 16 oggetti il nodo non ne accetta");
}

static v3::nodestore::CqAlly::Bits bits(std::initializer_list<int> v) { CqAlly::Bits b; for (int x : v) b.set(x); return b; }

static void ally() {
  CqAlly a; a.begin(40, 3);                                   // 3 partecipanti: 0 = forte, 1 = debole, 2 = nascosta
  a.setHidden(2, true);
  for (int i = 0; i < 40; i++) a.nodeGot(static_cast<uint16_t>(i));
  uint16_t p[64];
  a.report(0, bits({})); a.report(1, bits({3, 4})); a.report(2, bits({0, 1, 2, 3, 4}));
  int n = a.plan(p, 64);
  CHECK(n == 5 && p[0] == 0 && p[4] == 4 && "primo turno: il nodo ripete i pezzi della nascosta (che non sente il mittente), non quelli della debole alla prima finestra");
  a.report(1, bits({3, 4}));
  n = a.plan(p, 64);
  CHECK(n == 5 && "dopo la seconda finestra: i pezzi 3 e 4 mancano ancora alla debole, il nodo li ripete");
  a.report(2, bits({})); a.report(1, bits({3}));
  n = a.plan(p, 64);
  CHECK(n == 1 && p[0] == 3 && "restano solo i pezzi che mancano ancora");
  CqAlly b; b.begin(10, 2); b.nodeGot(5); b.report(0, bits({5, 6})); b.report(0, bits({5, 6})); b.report(1, bits({}));
  n = b.plan(p, 64);
  CHECK(n == 1 && p[0] == 5 && "il nodo ripete solo i pezzi che ha (il 6 non lo ha)");
  b.report(0, bits({}));
  CHECK(b.finished() && b.plan(p, 64) == 0 && "tutti hanno tutto: il nodo tace");
  CqAlly c; c.begin(10, 2); c.report(0, bits({1})); c.report(1, bits({}));
  c.silent(0); c.silent(0);
  CHECK(!c.out(0) && !c.finished() && "due finestre senza risposta: ancora dentro");
  c.silent(0);
  CHECK(c.out(0) && c.finished() && "tre finestre senza risposta: esce, e se gli altri hanno tutto il nodo smette");
  CqAlly d; d.begin(10, 1); d.nodeGot(1); d.report(0, bits({1})); d.report(0, bits({}));
  CHECK(d.finished() && d.plan(p, 8) == 0 && "il partecipante completa nel frattempo: niente da ripetere");
}

int main() {
  schedule(); events(); delivery(); together(); expiry(); cq(); full(); ally();
  TEST_MAIN_END();
}
