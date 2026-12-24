// Guscio del nodo (src/node_shell.h) con porte finte: due nodi, il reflector e due mobili. Percorso completo, con e senza Internet, destinataria che dice NO, CQ una sola volta, nodo occupato, scadenza.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/node_shell.h"
#include "testing.h"

using namespace v3;
using namespace v3::node;

struct World;
struct FakePorts : Ports {
  std::vector<std::string> texts;                 // testi V2 trasmessi
  std::vector<std::string> listens;
  bool voice = false, net = true, listening = false;
  uint64_t free_ = 100ull << 20, total = 50ull << 20;
  std::vector<uint16_t> removed;
  Res sendRes = Res::Pending, fwdRes = Res::Pending;
  struct Sent { uint16_t id; std::string to; };
  std::vector<Sent> sent;
  struct Fwd { std::string from, fin; uint16_t id; uint32_t size; bool viaNet; };
  std::vector<Fwd> fwds;
  std::vector<std::pair<std::string, std::string>> delivered;
  bool voiceBusy() override { return voice; }
  bool sendText(const char* t) override { if (voice) return false; texts.push_back(t); return true; }
  bool online() override { return net; }
  uint64_t sdFree() override { return free_; }
  uint64_t archiveTotal() override { return total; }
  void removeObject(uint16_t id) override { removed.push_back(id); }
  struct Info { uint16_t id; std::string from, fin; uint32_t size; uint8_t kind; bool inbound, radioOnly; };
  std::vector<Info> infos;
  void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) override { infos.push_back({id, from, fin, size, kind, inbound, radioOnly}); }
  std::vector<std::string> cqTargets;               // le stazioni rimaste senza oggetto dopo un CQ (migliore, peggiore)
  int cqRetryTargets(char (*out)[13]) override { int n = 0; for (const auto& t : cqTargets) if (n < 2) { snprintf(out[n], 13, "%s", t.c_str()); n++; } return n; }
  bool peerKnown = false; int aborts = 0;
  bool r10On = false; std::vector<std::string> r10Texts; std::vector<std::string> r10In;       // il trasporto a R10 (dati)
  void noticeR10(bool on) override { r10On = on; }
  bool noticeR10Ready() override { return r10On; }
  bool sendTextR10(const char* t) override { if (!r10On) return false; r10Texts.push_back(t); return true; }
  bool takeTextR10(char* out, size_t cap) override { if (r10In.empty()) return false; snprintf(out, cap, "%s", r10In.front().c_str()); r10In.erase(r10In.begin()); return true; }
  void abortSend() override { aborts++; sendRes = Res::Fail; }
  bool sendPeerKnown() override { return peerKnown; }
  void dataListen(const char* peer) override { listening = true; listens.push_back(peer); }
  void dataStop() override { listening = false; }
  void sendObject(uint16_t id, const char* to) override { sent.push_back({id, to}); sendRes = Res::Pending; }
  Res sendResult() override { return sendRes; }
  void forward(const char* f, const char* fin, uint16_t id, uint32_t size, bool viaNet) override { fwds.push_back({f, fin, id, size, viaNet}); fwdRes = Res::Pending; }
  Res forwardResult() override { return fwdRes; }
  void notifyDelivered(const char* f, const char* fin) override { delivered.push_back({f, fin}); }
  bool said(const std::string& s) const { for (auto& t : texts) if (t == s) return true; return false; }
  bool saidPart(const std::string& s) const { for (auto& t : texts) if (t.find(s) != std::string::npos) return true; return false; }
};

static void run(Shell& s, double from, double to, double dt = 1.0) { for (double t = from; t <= to; t += dt) s.step(t); }

// Percorso completo con Internet: la mobile IU5HJU manda a IK5PWR via il nodo NA; NB (sotto cui sta IK5PWR) la avvisa, lei accetta e scarica, NA avvisa il mittente.
static void fullPath() {
  FakePorts pa, pb; Shell na("IU5HJU/N", &pa), nb("IK5PWR/N", &pb);
  // 1. la mobile manda a NA: dialogo in voce, SI, sessione, oggetto sulla SD
  char t[80]; dr::encodeRequest(t, sizeof t, "IU5HJU", "IU5HJU/N", 2, 38000);
  na.onText(t, 0.0); na.step(0.5);
  CHECK(pa.said("V3 IU5HJU/N>IU5HJU SI") && "NA risponde SI alla richiesta della mobile");
  na.step(1.0);
  CHECK(pa.listening && "dopo il SI la radio del nodo e' sui dati");
  na.onSessionStarted();
  CHECK(na.onObjectReceived("IU5HJU", "IK5PWR", 38000, 2, 100, 5.0) && "oggetto ricevuto con destinatario finale IK5PWR");
  na.step(5.5);
  CHECK(!pa.listening && "sessione finita: la radio torna alla voce");
  // 2. NA non sente IK5PWR ma e' online: inoltra al reflector
  na.step(6.0);
  CHECK(pa.fwds.size() == 1 && pa.fwds[0].viaNet && pa.fwds[0].fin == "IK5PWR" && "NA inoltra via reflector");
  na.step(7.0); pa.fwdRes = Res::Ok; na.step(8.0);
  CHECK(na.store().entry(0).st == nodestore::St::Forwarded && na.act() == Shell::Act::Idle && "il reflector ha consegnato a NB: NA aspetta l'avviso di consegna");
  run(na, 9.0, 3600.0, 10.0);
  CHECK(pa.fwds.size() == 1 && "nessun altro inoltro dopo la consegna a NB");
  // 3. NB riceve dalla rete; IK5PWR e' sotto NB
  nb.onHeard("IK5PWR", 20.0);
  nb.onObjectReceived("IU5HJU", "IK5PWR", 38000, 2, 7, 21.0, true);
  nb.step(22.0);
  CHECK(nb.act() == Shell::Act::Ask && "NB avvisa la destinataria");
  nb.step(23.0);
  CHECK(pb.said("V3 IK5PWR/N>IK5PWR IMG 38KB IU5HJU") && "la richiesta del nodo dice da chi viene l'oggetto");
  nb.onText("V3 IK5PWR>IK5PWR/N SI", 24.0);
  nb.step(24.5); nb.step(27.5);       // dopo il SI il nodo aspetta kGoDelayS prima dell'HELLO
  CHECK(nb.act() == Shell::Act::SendLocal && pb.sent.size() == 1 && pb.sent[0].to == "IK5PWR" && "PTT = SI: l'oggetto parte dalla SD alla destinataria");
  pb.sendRes = Res::Ok; nb.step(30.0);
  CHECK(pb.delivered.size() == 1 && pb.delivered[0].second == "IK5PWR" && pb.removed.size() == 1 && nb.store().count() == 0 && "scaricato: NB lo dice a NA, cancella l'oggetto");
  // 4. NA riceve l'avviso e, risentito il mittente, gli dice «consegnato»
  na.onDeliveredNotice("IU5HJU", "IK5PWR", 100.0);
  na.step(101.0);
  CHECK(!pa.saidPart("consegnato") && "senza il mittente a portata il nodo non parla");
  na.onHeard("IU5HJU", 200.0); na.step(201.0);
  CHECK(pa.said("IU5HJU: consegnato a IK5PWR") && na.store().count() == 0 && "il mittente risentito: testo «consegnato a IK5PWR» e archivio libero");
  CHECK(na.responder().senderBytes("IU5HJU") == 0 && "la quota del mittente si libera");
}

// La destinataria dice NO (volume): riavvisata dopo 10 minuti; poi accetta.
static void recipientNo() {
  FakePorts pb; Shell nb("IK5PWR/N", &pb);
  nb.onHeard("IK5PWR", 0.0); nb.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 8, 0.0, true);
  nb.step(1.0); nb.step(2.0);
  nb.onText("V3 IK5PWR>IK5PWR/N NO", 3.0); nb.step(4.0);
  CHECK(nb.act() == Shell::Act::Idle && pb.sent.empty() && "NO: non si manda nulla");
  nb.onHeard("IK5PWR", 400.0); nb.step(401.0);
  CHECK(nb.act() == Shell::Act::Idle && "ancora prima dei 10 minuti dal NO: non la riavvisa");
  nb.onHeard("IK5PWR", 650.0); nb.step(651.0);
  CHECK(nb.act() == Shell::Act::Ask && "dopo 10 minuti dal NO la riavvisa");
  nb.step(652.0); nb.onText("V3 IK5PWR>IK5PWR/N SI", 653.0); nb.step(654.0); nb.step(657.0);
  CHECK(nb.act() == Shell::Act::SendLocal && "ora accetta: parte");
}

// Senza Internet e senza destinataria a portata: ritentativi a scalare, poi torna Internet.
static void offline() {
  FakePorts pa; pa.net = false; Shell na("IU5HJU/N", &pa);
  na.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 9, 0.0);
  int tries = 0;
  for (double t = 0; t <= 7 * 86400.0 - 1; t += 30) { na.step(t); if (na.act() == Shell::Act::Fwd) { pa.fwdRes = Res::Fail; tries++; } }
  CHECK(tries == 18 && "senza rete e senza risposta: 18 tentativi in 7 giorni, a scalare");
  CHECK(pa.fwds.size() == 18 && !pa.fwds[0].viaNet && "senza Internet l'inoltro prova la radio");
  FakePorts pb; Shell nb("IU5HJU/N", &pb); pb.net = false;
  nb.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 10, 0.0);
  for (double t = 0; t <= 720; t += 10) { nb.step(t); if (nb.act() == Shell::Act::Fwd) pb.fwdRes = Res::Fail; }
  const size_t n0 = pb.fwds.size();
  pb.net = true; nb.onNetBack(800.0); nb.step(801.0);
  CHECK(pb.fwds.size() == n0 + 1 && pb.fwds.back().viaNet && "ritorno di Internet: tentativo subito via reflector");
}

// CQ via nodo: una sola trasmissione.
static void cqOnce() {
  FakePorts p; Shell n("IU5HJU/N", &p);
  n.onObjectReceived("IU5HJU", "CQ", 5000, 2, 11, 0.0);
  n.step(1.0); n.step(2.0);
  CHECK(p.said("V3 IU5HJU/N>CQ IMG 5KB 20S") && "avviso in voce del CQ");
  run(n, 3.0, 20.0);
  CHECK(p.sent.empty() && "prima dei 20 secondi non trasmette l'oggetto");
  run(n, 21.0, 30.0);
  CHECK(p.sent.size() == 1 && p.sent[0].to.empty() && n.act() == Shell::Act::CqSend && "dopo i 20 secondi parte il CQ");
  p.sendRes = Res::Ok; n.step(40.0);
  CHECK(n.store().count() == 0 && p.removed.size() == 1 && n.act() == Shell::Act::Idle && "fatto: l'oggetto e' cancellato");
  run(n, 41.0, 4000.0, 20.0);
  CHECK(p.sent.size() == 1 && "il CQ non si ripete mai");
}

// 14/12/2026: dopo il CQ ridistribuito dal nodo, chi e' rimasto senza oggetto lo riceve punto-punto, prima la meglio sentita e poi la peggio sentita (senza operatore)
static void cqRetryAuto() {
  FakePorts p; Shell n("IU5HJU/N", &p);
  p.cqTargets = {"IZ5FSN", "IK5XYZ"};
  n.onObjectReceived("IU5HJU", "CQ", 5000, 2, 11, 0.0);
  n.step(1.0); n.step(2.0);
  run(n, 3.0, 30.0);
  CHECK(p.sent.size() == 1 && p.sent[0].to.empty() && "il CQ parte");
  p.sendRes = Res::Ok; n.step(40.0);
  CHECK(n.store().count() == 1 && std::string(n.store().entry(0).fin) == "IZ5FSN" && !n.store().entry(0).cq && p.removed.empty() && "chi e' rimasto senza oggetto: l'oggetto resta e diventa un invio alla meglio sentita");
  p.cqTargets.clear(); p.sendRes = Res::Pending;
  n.onHeard("IZ5FSN", 41.0); n.step(42.0); n.step(43.0);
  CHECK(n.act() == Shell::Act::Ask && "il nodo la chiama come ogni destinataria");
  n.onText("V3 IZ5FSN>IU5HJU/N SI", 44.0); n.step(45.0); n.step(48.0);
  CHECK(p.sent.size() == 2 && p.sent[1].to == "IZ5FSN" && "dopo il SI l'oggetto parte alla meglio sentita");
  p.sendRes = Res::Ok; n.step(50.0);
  n.onHeard("IK5XYZ", 50.5); n.onHeard("IU5HJU", 51.0); n.step(52.0); n.step(53.0);
  CHECK(n.store().count() == 1 && std::string(n.store().entry(0).fin) == "IK5XYZ" && p.removed.empty() && "consegnato alla prima: lo stesso oggetto passa alla peggio sentita");
  p.sendRes = Res::Pending;
  n.onHeard("IK5XYZ", 54.0); n.step(55.0); n.step(56.0);
  CHECK(n.act() == Shell::Act::Ask && "la peggio sentita viene chiamata");
  n.onText("V3 IK5XYZ>IU5HJU/N SI", 57.0); n.step(58.0); n.step(61.0);
  CHECK(p.sent.size() == 3 && p.sent[2].to == "IK5XYZ" && "poi alla peggio sentita");
  p.sendRes = Res::Ok; n.step(63.0);
  n.onHeard("IU5HJU", 64.0); n.step(65.0); n.step(66.0);
  CHECK(n.store().count() == 0 && p.removed.size() == 1 && p.removed[0] == 11 && "finito: l'oggetto si cancella una volta sola");
}

// Un CQ senza nessuno rimasto senza oggetto resta «una sola volta, poi si cancella»
// Il nodo occupato risponde NO OCCUPATO; un CQ di un'altra stazione non lo apre.
static void busy() {
  FakePorts pb; Shell nb("IK5PWR/N", &pb);
  nb.onHeard("IK5PWR", 0.0); nb.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 12, 0.0, true);
  nb.step(1.0);
  CHECK(nb.act() == Shell::Act::Ask && "consegna in corso");
  char t[80]; dr::encodeRequest(t, sizeof t, "IZ5ABC", "IK5PWR/N", 2, 3000);
  nb.onText(t, 2.0); nb.step(3.0);
  CHECK(pb.said("V3 IK5PWR/N>IZ5ABC NO OCCUPATO") && "durante la consegna una nuova richiesta riceve NO OCCUPATO");
}

// Scadenza a 7 giorni: avviso al mittente (se non e' un oggetto arrivato dalla rete) e cancellazione.
static void expiry() {
  FakePorts pa; pa.net = false; Shell na("IU5HJU/N", &pa);
  na.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 13, 0.0);
  for (double t = 0; t <= 7 * 86400.0 + 100; t += 60) { na.step(t); if (na.act() == Shell::Act::Fwd) pa.fwdRes = Res::Fail; }
  CHECK(pa.saidPart("scaduto per IK5PWR") && na.store().count() == 0 && "dopo 7 giorni: «scaduto» e archivio libero");
}

// Archivio pieno: si fa posto cancellando; indice pieno: l'oggetto si butta e la quota si libera.
static void space() {
  FakePorts p; p.free_ = 1000; Shell n("IU5HJU/N", &p);
  CHECK(n.onObjectReceived("IU5HJU", "IK5PWR", 800, 2, 14, 0.0) && "c'e' posto");
  p.free_ = 100;
  CHECK(n.onObjectReceived("IU5HJU", "IK5ABC", 800, 2, 15, 1.0) && p.removed.size() == 1 && p.removed[0] == 14 && "SD piena: si cancella il piu' vecchio per fare posto");
  FakePorts q; Shell m("IU5HJU/N", &q);
  CHECK(!m.onObjectReceived("IU5HJU", "", 100, 2, 16, 0.0) && q.removed.size() == 1 && "senza destinatario finale l'oggetto e' per il nodo: non si inoltra");
}

// Un'operazione che non risponde non blocca il nodo: inoltro oltre 2 minuti, trasmissione oltre mezz'ora.
static void timeouts() {
  FakePorts p; Shell n("IU5HJU/N", &p);
  n.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 17, 0.0);
  n.step(1.0);
  CHECK(n.act() == Shell::Act::Fwd && "inoltro avviato");
  n.step(100.0); CHECK(n.act() == Shell::Act::Fwd && "dopo 100 s ancora in attesa");
  n.step(125.0); CHECK(n.act() == Shell::Act::Idle && "oltre 2 minuti senza risposta: fallito, il nodo e' libero");
  FakePorts q; q.peerKnown = true; Shell m("IK5PWR/N", &q);       // la destinataria ha risposto all'HELLO: una trasmissione lunga non si abbandona
  m.onHeard("IK5PWR", 0.0); m.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 18, 0.0, true);
  m.step(1.0); m.step(2.0); m.onText("V3 IK5PWR>IK5PWR/N SI", 3.0); m.step(4.0); m.step(7.0);
  CHECK(m.act() == Shell::Act::SendLocal && "trasmissione avviata");
  m.step(1000.0); CHECK(m.act() == Shell::Act::SendLocal && "dopo 1000 s ancora in corso");
  m.step(2000.0); CHECK(m.act() == Shell::Act::Idle && "oltre mezz'ora senza esito: fallita, il nodo e' libero");
}

// NET spento nell'app: anche con il nodo online l'inoltro e' solo radio; con NET acceso va al reflector.
static void netFlag() {
  FakePorts p; Shell n("IU5HJU/N", &p);
  n.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 30, 0.0, false, true);
  n.step(1.0);
  CHECK(p.fwds.size() == 1 && !p.fwds[0].viaNet && "NET spento: solo radio anche se il nodo e' online");
  FakePorts q; Shell m("IU5HJU/N", &q);
  m.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 31, 0.0, false, false);
  m.step(1.0);
  CHECK(q.fwds.size() == 1 && q.fwds[0].viaNet && "NET acceso (di partenza): il nodo instrada via Internet");
  FakePorts r; r.net = false; Shell k("IU5HJU/N", &r);
  k.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 32, 0.0, false, false);
  k.step(1.0);
  CHECK(r.fwds.size() == 1 && !r.fwds[0].viaNet && "NET acceso ma il nodo non e' online: radio");
}

// Il nominativo del nodo e' sempre «<nominativo>/N»: aggiunto da solo, mai raddoppiato.
static void nodeCallsign() {
  char o[13];
  CHECK(makeNodeCall("IU5HJU", o, sizeof o) && std::string(o) == "IU5HJU/N" && "senza /N: aggiunto in automatico");
  CHECK(makeNodeCall("iu5hju/n", o, sizeof o) && std::string(o) == "IU5HJU/N" && "con /N (anche minuscolo): non si raddoppia");
  CHECK(makeNodeCall("  IK5PWR ", o, sizeof o) && std::string(o) == "IK5PWR/N" && "spazi ignorati");
  CHECK(makeNodeCall("IZ1AB", o, sizeof o) && std::string(o) == "IZ1AB/N" && "nominativo corto");
  CHECK(!makeNodeCall("VK2ABCD", o, sizeof o) && "7 caratteri: non entra nei frame (8 al massimo con /N)");
  CHECK(!makeNodeCall("IU5HJU/P", o, sizeof o) && "un altro suffisso non e' ammesso: il nodo e' /N");
  CHECK(!makeNodeCall("AB", o, sizeof o) && !makeNodeCall("", o, sizeof o) && "troppo corto o vuoto");
  CHECK(makeNodeCall("IU5HJU", o, sizeof o) && v3::dr::validCall(o) && "il risultato e' un nominativo valido per i testi V2 e i frame");
}

// 13/12/2026: alla ricezione il nodo passa a chi gestisce la SD mittente, destinatario finale, tipo e byte (il file di accompagnamento che sopravvive al riavvio); un oggetto «per il nodo» o rifiutato non lo salva
static void objectInfoSaved() {
  FakePorts p; Shell s("IU5HJU/N", &p);
  CHECK(s.onObjectReceived("IZ5FSN", "IK5FKA", 9807, 2, 7, 5.0) && "oggetto con destinatario finale: in archivio");
  CHECK(p.infos.size() == 1 && p.infos[0].id == 7 && p.infos[0].from == "IZ5FSN" && p.infos[0].fin == "IK5FKA" && p.infos[0].size == 9807 && p.infos[0].kind == 2 && !p.infos[0].inbound && !p.infos[0].radioOnly && "le informazioni vanno alla SD: id, mittente, destinatario, byte, tipo");
  CHECK(s.onObjectReceived("IK5XYZ", "IU5HJU/N", 500, 0, 8, 6.0) == false && p.infos.size() == 1 && "un oggetto per il nodo stesso non entra in archivio e non lascia il file di accompagnamento");
  CHECK(s.onObjectReceived("IK5ABC", "IK5FKA", 300, 0, 9, 7.0, true, true) && p.infos.size() == 2 && p.infos[1].inbound && p.infos[1].radioOnly && "arrivato dall'altro nodo e solo radio: segnato");
}
// 13/12/2026: la chiamata della destinataria (logica dell'autore): avviso a R5 come fa una mobile con il nodo, poi a R10; con il SI parte l'invio; senza il SI si lascia perdere
static const char* kReq = "V3 IU5HJU/N>IK5FKA IMG 9KB IZ5FSN";
static const char* kYes = "V3 IK5FKA>IU5HJU/N SI";
static void callRecipient() {
  FakePorts p; Shell s("IU5HJU/N", &p);
  CHECK(s.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0) && "oggetto per IK5FKA in archivio");
  CHECK(s.deliverNow(99, 2.0) == Shell::DeliverStart::NoObject && "un id che non c'e': nessun oggetto");
  // 1) a mano: l'avviso parte a R5, nel modo di sempre
  CHECK(s.deliverNow(7, 2.0) == Shell::DeliverStart::Started && s.act() == Shell::Act::Ask && s.manualStage() == Shell::Stage::R5 && "la chiamata parte da R5");
  s.step(2.0);
  CHECK(p.said(kReq) && p.sent.empty() && !p.r10On && "a R5 va l'avviso «V3 N>B IMG 9KB A» (con il mittente originale), niente dati");
  CHECK(s.deliverNow(7, 3.0) == Shell::DeliverStart::Busy && "una chiamata per volta");
  // 2) la destinataria risponde SI a R5: i dati partono, senza passare da R10
  s.onText(kYes, 4.0); s.step(4.5);
  CHECK(p.sent.empty() && s.act() == Shell::Act::GoWait && "dopo il SI il nodo aspetta 2,5 s: l'HELLO non cade sulla seconda copia del SI");
  s.step(7.5);
  CHECK(p.sent.size() == 1 && p.sent[0].id == 7 && p.sent[0].to == "IK5FKA" && s.act() == Shell::Act::SendLocal && s.manualStage() == Shell::Stage::Sending && p.r10Texts.empty() && "SI a R5: parte l'invio dati alla destinataria");
  // 3) l'HELLO non ha risposta in 90 s: si lascia perdere, la radio torna alla voce
  s.step(60.0); CHECK(p.aborts == 0 && s.act() == Shell::Act::SendLocal && "dopo 56 s si aspetta ancora");
  s.step(100.0);
  CHECK(p.aborts == 1 && s.act() == Shell::Act::Idle && s.manualState() == Shell::Manual::NoAnswer && "HELLO senza risposta in 90 s: si lascia perdere");
  CHECK(s.store().count() == 1 && "l'oggetto resta in archivio");
  // 4) nessuna risposta a R5: si riprova a R10 con lo stesso avviso
  FakePorts q; Shell t("IU5HJU/N", &q);
  t.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0);
  t.deliverNow(7, 10.0);
  for (double x = 10.0; x < 80.0 && q.r10Texts.empty(); x += 1.0) t.step(x);
  CHECK(q.r10On && !q.r10Texts.empty() && q.r10Texts[0] == kReq && t.manualStage() == Shell::Stage::R10 && t.act() == Shell::Act::Ask && "nessuna risposta a R5 (con la ripetizione): lo stesso avviso a R10, radio sui dati");
  q.r10In.push_back(kYes); t.step(95.0); t.step(95.5); t.step(99.0);
  CHECK(q.sent.size() == 1 && q.sent[0].to == "IK5FKA" && !q.r10On && t.manualStage() == Shell::Stage::Sending && "SI a R10: l'invio parte dai dati, l'avviso a R10 si chiude");
  // 5) nessuna risposta ne' a R5 ne' a R10: finita, senza inoltro a mano
  FakePorts u; Shell v("IU5HJU/N", &u);
  v.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0);
  v.deliverNow(7, 10.0);
  for (double x = 10.0; x < 200.0 && v.manualState() == Shell::Manual::Working; x += 1.0) v.step(x);
  CHECK(v.manualState() == Shell::Manual::NoAnswer && v.act() == Shell::Act::Idle && !u.r10On && u.fwds.empty() && u.sent.empty() && "nessuna risposta a R5 e a R10: la chiamata a mano finisce, niente dati, niente inoltro");
  // 6) NO: l'oggetto resta, si riprova piu' tardi
  FakePorts w; Shell x("IU5HJU/N", &w);
  x.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0);
  x.deliverNow(7, 10.0); x.step(10.0); x.onText("V3 IK5FKA>IU5HJU/N NO", 11.0); x.step(11.5);
  CHECK(x.manualState() == Shell::Manual::Denied && w.sent.empty() && w.r10Texts.empty() && x.store().count() == 1 && "NO: niente dati e niente R10");
  // 7) INTERNET PER PRIMO (25/12/2026): la destinataria non e' sotto il nodo e c'e' Internet: l'oggetto parte subito verso il reflector; se il reflector non la trova (o l'inoltro fallisce) si chiama in radio (R5, poi R10)
  FakePorts y; Shell z("IU5HJU/N", &y); z.setColdCall(true); y.net = true;
  z.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0);
  z.step(1.0); z.step(1.5);
  CHECK(y.fwds.size() == 1 && y.fwds[0].viaNet && !y.said(kReq) && z.act() == Shell::Act::Fwd && "con Internet l'inoltro al reflector parte per primo, senza chiamare in radio");
  y.fwdRes = Res::Fail; z.step(2.0); z.step(2.5);                          // il reflector risponde «non trovata»
  CHECK(y.said(kReq) && z.act() == Shell::Act::Ask && "non trovata via Internet: il nodo la chiama in radio");
  for (double d = 3.0; d < 200.0 && y.r10Texts.empty(); d += 1.0) z.step(d);
  CHECK(!y.r10Texts.empty() && y.fwds.size() == 1 && "dopo R5 e R10 senza risposta NON rimanda a Internet nello stesso tentativo (gia' provato)");
  // 7b) senza Internet: la chiamata in radio come prima
  FakePorts y2; Shell z2("IU5HJU/N", &y2); z2.setColdCall(true); y2.net = false;
  z2.onObjectReceived("IZ5FSN", "IK5FKA", 9000, 2, 7, 1.0);
  z2.step(1.0); z2.step(1.5);
  CHECK(y2.said(kReq) && z2.act() == Shell::Act::Ask && y2.fwds.empty() && "senza Internet: il nodo chiama la destinataria in radio come prima");
  // 8) un oggetto per un CQ non si chiama
  CHECK(s.onObjectReceived("IK5ABC", "CQ", 500, 2, 8, 210.0) && s.deliverNow(8, 211.0) == Shell::DeliverStart::NoObject && "un CQ non si consegna a mano");
}

// 17/12/2026: «Elimina» della pagina dell'archivio: l'oggetto sparisce dall'archivio del nodo, dalla SD e dalla quota del mittente; un oggetto in uso non si tocca; un file che l'archivio non ricorda si cancella lo stesso
static void dropByHand() {
  FakePorts p; Shell n("IU5HJU/N", &p);
  n.onObjectReceived("IK5XYZ", "IZ5FSN", 3000, 2, 21, 0.0);
  CHECK(n.store().count() == 1 && "l'oggetto e' nell'archivio");
  CHECK(n.dropObject(21) == Shell::DropResult::Dropped && n.store().count() == 0 && p.removed.size() == 1 && p.removed[0] == 21 && "eliminato: via dall'archivio e dalla SD");
  CHECK(n.dropObject(999) == Shell::DropResult::Orphan && p.removed.size() == 2 && p.removed[1] == 999 && "un file che l'archivio non ricorda (dopo un riavvio) si cancella lo stesso");
  n.onObjectReceived("IK5XYZ", "IZ5FSN", 3000, 2, 22, 1.0);
  n.step(2.0); n.step(3.0);
  if (n.act() != Shell::Act::Idle) CHECK(n.dropObject(22) == Shell::DropResult::Busy && n.store().count() == 1 && "un oggetto che il nodo sta consegnando adesso non si elimina");
}

int main() {
  nodeCallsign();
  netFlag();
  timeouts();
  objectInfoSaved(); callRecipient();
  fullPath(); recipientNo(); offline(); cqOnce(); cqRetryAuto(); busy(); expiry(); space();
  dropByHand();
  TEST_MAIN_END();
}
