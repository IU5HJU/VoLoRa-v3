// Ruolo NODO del motore dei messaggi (25/12/2026): il nodo ripete i messaggi «via nodo» con l'ordine R5, R10, R11, conferma «preso in carico» al mittente e gira gli ACK del destinatario.
// Tre motori (mittente M, nodo N, destinatario D) su una radio simulata: la portata si sceglie per gradino. Prova sul PC; mai su schede.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/msg_engine.h"
#include "testing.h"

using namespace v3;
struct Radio;
struct Node : msg::Air {
  Radio* w; int id; msg::Engine* e = nullptr; int listenRung = 1, restRung = 1; bool halfDuplex = false; double busyUntil = 0; double now = 0;
  Node(Radio* ww, int i) : w(ww), id(i) {}
  bool send(const uint8_t* f, size_t n, uint8_t rung) override;
  void listen(uint8_t rung) override { listenRung = msg::kRungId[rung] == 5 ? 0 : msg::kRungId[rung] == 10 ? 1 : 2; }
  void rest() override { listenRung = restRung; }
};
struct Radio {
  std::vector<Node*> n; double t = 0; bool reach[3][4][4];      // reach[rung][da][a]
  struct Pend { double at; int from, rung; std::vector<uint8_t> f; }; std::vector<Pend> pend;
  void deliver() { for (size_t i = 0; i < pend.size();) { if (pend[i].at > t) { i++; continue; } Pend p = pend[i]; pend.erase(pend.begin() + static_cast<long>(i)); const int g = p.rung; for (Node* o : n) if (o->id != p.from && reach[g][p.from][o->id] && o->listenRung == g) o->e->onFrame(p.f.data(), p.f.size(), static_cast<uint8_t>(p.rung), -60, 8, t); } }
  std::vector<std::pair<int,int>> log;                           // (da, gradino) di ogni frame in aria
  std::vector<std::vector<uint8_t>> frames;
  Radio() { memset(reach, 0, sizeof reach); }
};
bool Node::send(const uint8_t* f, size_t len, uint8_t rung) {
  if (halfDuplex && w->t < busyUntil) return false;                       // una radio trasmette un frame alla volta (provato solo dove serve)
  if (halfDuplex) busyUntil = w->t + frameAirtimeS(msg::kRungId[rung], static_cast<int>(len));
  w->log.push_back({id, rung}); w->frames.push_back(std::vector<uint8_t>(f, f + len));
  w->pend.push_back({w->t + frameAirtimeS(msg::kRungId[rung], static_cast<int>(len)), id, rung, std::vector<uint8_t>(f, f + len)});       // il frame arriva a FINE trasmissione (come in aria)
  return true;
}
static void run(Radio& r, double secs) { const double end = r.t + secs; while (r.t < end) { for (Node* x : r.n) x->e->tick(r.t); r.deliver(); r.t += 0.05; } }
int main() {
  Radio r; Node M(&r, 0), N(&r, 1), D(&r, 2); r.n = {&M, &N, &D};
  msg::Engine eM("IU5HJU", &M), eN("IU5HJU/N", &N), eD("IZ5FSN", &D); M.e = &eM; N.e = &eN; D.e = &eD; eN.setRelay(true);
  for (int g = 0; g < 3; g++) { r.reach[g][0][1] = r.reach[g][1][0] = true; r.reach[g][1][2] = r.reach[g][2][1] = true; }       // M sente N, N sente D, M e D non si sentono
  D.listenRung = 0;                                          // D e' in Voce: ascolta a R5
  CHECK(eM.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("ciao via nodo"), 13, false, 0, "IU5HJU/N") >= 0);
  run(r, 40.0);
  msg::Incoming in;
  CHECK(eD.takeIncoming(&in) && !strcmp(in.frm, "IU5HJU") && !strcmp((char*)in.text, "ciao via nodo") && !in.hasVia);
  CHECK(in.relayed);                                                                          // la bolla dira' «via nodo»: la copia arrivata e' quella ripetuta dal nodo (M e D non si sentono)        // D riceve da M (frm originale), senza campo nodo
  // ordine del nodo: i frame MSG del nodo (frm = IU5HJU, relayed) cominciano da R5
  int firstNodeRung = -1; for (size_t i = 0; i < r.log.size(); i++) if (r.log[i].first == 1) { mesh::Msg m; if (mesh::decodeMsg(r.frames[i].data(), r.frames[i].size(), &m) && m.relayed) { firstNodeRung = r.log[i].second; break; } }
  CHECK(firstNodeRung == mesh::kMsgRungR5);                                                   // il nodo ripete prima a R5
  msg::Status s; bool node = false, deliv = false;
  while (eM.takeStatus(&s)) { if (s.kind == msg::StatusKind::Node) node = true; if (s.kind == msg::StatusKind::Delivered) deliv = true; }
  CHECK(node);                                                                                // «preso in carico» dal nodo
  CHECK(deliv);                                                                               // e poi l'ACK del destinatario girato dal nodo
  CHECK(eN.relayedCount() == 1);
  // il mittente non ritenta dopo il «preso in carico»
  const size_t nM = [&] { size_t k = 0; for (auto& l : r.log) if (l.first == 0) k++; return k; }(); run(r, 200.0);
  size_t nM2 = 0; for (auto& l : r.log) if (l.first == 0) nM2++;
  CHECK(nM2 == nM);
  // CQ via nodo: ridistribuito, senza ACK
  { eD.takeIncoming(&in);
    CHECK(eM.submit("CQ", reinterpret_cast<const uint8_t*>("CQ a tutti"), 10, false, 0, "IU5HJU/N") >= 0);
    run(r, 60.0);
    CHECK(eD.takeIncoming(&in) && in.cq && !strcmp(in.frm, "IU5HJU") && !strcmp((char*)in.text, "CQ a tutti")); }
  // un messaggio gia' ripetuto da un nodo non si ripete: un secondo nodo non lo rilancia
  { Radio r2; Node M2(&r2, 0), N2(&r2, 1), D2(&r2, 2); r2.n = {&M2, &N2, &D2};
    msg::Engine a("IU5HJU", &M2), b("IU5HJU/N", &N2), c("IZ5FSN", &D2); M2.e = &a; N2.e = &b; D2.e = &c; b.setRelay(true);
    uint8_t buf[200]; uint8_t pos[7] = {0}; pos[0] = 0; memcpy(pos + 1, "JN53kt", 6);
    const size_t k = mesh::encMsg(buf, sizeof buf, "IU5HJU", "IZ5FSN", pos, 5, reinterpret_cast<const uint8_t*>("x"), 1, true, mesh::kMsgRungR5, nullptr, false, true);
    b.onFrame(buf, k, 0, -60, 8, 1.0); run(r2, 5.0);
    CHECK(b.relayedCount() == 0); }                                                           // frame con il bit «ripetuto»: il nodo non lo ripete
  // INSTRADAMENTO VERSO IL REFLECTOR (25/12/2026): S vicino al nodo N1, D vicino al nodo N2, S e D lontani e N1 non sente D; N1 e N2 si parlano solo attraverso il reflector (rete finta)
  { Radio r3; Node S(&r3, 0), N1(&r3, 1), D(&r3, 2), N2(&r3, 3); r3.n = {&S, &N1, &D, &N2};
    msg::Engine eS("IU5HJU", &S), e1("IU5HJU/N", &N1), eD("IZ5FSN", &D), e2("IK5PWR/N", &N2); S.e = &eS; N1.e = &e1; D.e = &eD; N2.e = &e2; e1.setRelay(true); e2.setRelay(true);
    for (int g = 0; g < 3; g++) { r3.reach[g][0][1] = r3.reach[g][1][0] = true; r3.reach[g][3][2] = r3.reach[g][2][3] = true; }
    struct Net : msg::RelayNet {
      msg::Engine *a, *b; const char* ca; const char* cb; bool bHearsD = true; std::vector<std::string> log; double* t; int esito = 0, esitoEta = -1;
      struct Side : msg::RelayNet { Net* n; bool second; bool online() override { return true; } bool heardRecently(const char* c, double) override { return second && !strcasecmp(c, "IZ5FSN"); }
        bool forward(const char* dest, const uint8_t* f, size_t len) override { return n->fwd(second, dest, f, len); } };
      Side sa, sb;
      bool online() override { return true; } bool heardRecently(const char*, double) override { return false; } bool forward(const char*, const uint8_t*, size_t) override { return false; }
      bool fwd(bool fromB, const char* dest, const uint8_t* f, size_t len) {
        msg::Engine* from = fromB ? b : a; msg::Engine* to = fromB ? a : b; const char* origin = fromB ? cb : ca;
        const bool known = fromB ? !strcasecmp(dest, ca) : (bHearsD ? true : false);
        log.push_back(std::string(fromB ? "N2>" : "N1>") + dest + (f[1] == 15 ? " MSG" : " ACK"));
        if (!known) { from->onNetResult(dest, 1, -1, *t); return true; }
        if (f[1] == mesh::kSubMsg) to->onNetMsg(f, len, origin, *t); else to->onFrame(f, len, 0, -100, 0, *t);
        from->onNetResult(dest, esito, esitoEta, *t); return true; }
    } net; net.a = &e1; net.b = &e2; net.ca = "IU5HJU/N"; net.cb = "IK5PWR/N"; net.t = &r3.t; net.sa.n = &net; net.sa.second = false; net.sb.n = &net; net.sb.second = true;
    e1.setRelayNet(&net.sa); e2.setRelayNet(&net.sb);
    net.esito = 3; net.esitoEta = 125;                                                     // il reflector: consegnato all'ultimo nodo che l'ha sentita 125 minuti fa
    CHECK(eS.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("dal monte"), 9, false, 0, "IU5HJU/N") >= 0);
    run(r3, 25.0);
    msg::Incoming in2; CHECK(eD.takeIncoming(&in2) && !strcmp(in2.frm, "IU5HJU") && !strcmp((char*)in2.text, "dal monte"));             // D riceve, da N2, il messaggio di S
    msg::Status st; bool node2 = false, deliv2 = false; int cls = -1; while (eS.takeStatus(&st)) { if (st.kind == msg::StatusKind::Node) node2 = true; if (st.kind == msg::StatusKind::Delivered) deliv2 = true; if (st.kind == msg::StatusKind::NetInfo) cls = st.heard; }
    CHECK(cls == mesh::netClassFromAgeMin(125) && cls == 4);                                     // S sa che il destinatario e' stato sentito da 1-3 ore (fascia 4)
    CHECK(node2 && deliv2);                                                                    // S: «preso in carico» da N1 e poi «consegnato» (ACK di D via N2, reflector, N1)
    CHECK(net.log.size() >= 2 && net.log[0] == "N1>IZ5FSN MSG");                                  // il messaggio e' andato al reflector subito, prima della radio di N1
    bool ackVia = false; for (auto& l : net.log) if (l == "N2>IU5HJU/N ACK") ackVia = true; CHECK(ackVia);
    int n1Copies = 0; for (auto& l : r3.log) if (l.first == 1) { mesh::Msg x; (void)x; n1Copies++; }
    CHECK(n1Copies >= 1);                                                                      // N1 ha trasmesso almeno il «preso in carico»; le sue copie in radio sono rimaste in attesa (hold) fino all'ACK
  }
  // destinatario non trovato dal reflector: il nodo ripete in radio subito (esito 1)
  { Radio r4; Node S(&r4, 0), N1(&r4, 1), D(&r4, 2); r4.n = {&S, &N1, &D};
    msg::Engine eS("IU5HJU", &S), e1("IU5HJU/N", &N1), eD("IZ5FSN", &D); S.e = &eS; N1.e = &e1; D.e = &eD; e1.setRelay(true);
    for (int g = 0; g < 3; g++) { r4.reach[g][0][1] = r4.reach[g][1][0] = true; r4.reach[g][1][2] = r4.reach[g][2][1] = true; }
    struct Net2 : msg::RelayNet { msg::Engine* e = nullptr; double* t = nullptr; bool online() override { return true; } bool heardRecently(const char*, double) override { return false; }
      bool forward(const char* dest, const uint8_t*, size_t) override { e->onNetResult(dest, 1, -1, *t); return true; } } n2; n2.e = &e1; n2.t = &r4.t; e1.setRelayNet(&n2);
    D.listenRung = 0;
    CHECK(eS.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("prova"), 5, false, 0, "IU5HJU/N") >= 0);
    run(r4, 30.0);
    msg::Incoming in3; CHECK(eD.takeIncoming(&in3) && !strcmp((char*)in3.text, "prova"));      // NON TROVATO dal reflector: arriva comunque via radio, senza attendere i 90 s
  }
  // a ogni ritentativo il nodo riprova anche via Internet (il destinatario non risponde mai): in 40 s almeno 3 invii al reflector (tentativi a 0, 10 e 30 s)
  { Radio r5; Node S(&r5, 0), N1(&r5, 1); r5.n = {&S, &N1};
    msg::Engine eS("IU5HJU", &S), e1("IU5HJU/N", &N1); S.e = &eS; N1.e = &e1; e1.setRelay(true);
    for (int g = 0; g < 3; g++) { r5.reach[g][0][1] = r5.reach[g][1][0] = true; }
    struct Net3 : msg::RelayNet { int fwd = 0; bool online() override { return true; } bool heardRecently(const char*, double) override { return false; } bool forward(const char*, const uint8_t*, size_t) override { fwd++; return true; } } n3; e1.setRelayNet(&n3);
    CHECK(eS.submit("OK8GG", reinterpret_cast<const uint8_t*>("ciao Praga"), 10, false, 0, "IU5HJU/N") >= 0);
    run(r5, 5.0); CHECK(n3.fwd == 1);                                  // SUBITO, senza aspettare esiti ne' la radio
    run(r5, 40.0); CHECK(n3.fwd >= 3);                                 // e a ogni ritentativo
  }
  // le altre fasce: rubrica fresca (esito 0) -> 1; non trovata (esito 1) -> 14
  for (int caso = 0; caso < 2; caso++) {
    Radio r6; Node S(&r6, 0), N1(&r6, 1); r6.n = {&S, &N1};
    msg::Engine eS("IU5HJU", &S), e1("IU5HJU/N", &N1); S.e = &eS; N1.e = &e1; e1.setRelay(true);
    for (int g = 0; g < 3; g++) { r6.reach[g][0][1] = r6.reach[g][1][0] = true; }
    struct Net4 : msg::RelayNet { msg::Engine* e = nullptr; double* t = nullptr; uint8_t code = 0; bool online() override { return true; } bool heardRecently(const char*, double) override { return false; }
      bool forward(const char* dest, const uint8_t*, size_t) override { e->onNetResult(dest, code, -1, *t); return true; } } n4; n4.e = &e1; n4.t = &r6.t; n4.code = caso == 0 ? 0 : 1; e1.setRelayNet(&n4);
    CHECK(eS.submit("OK8GG", reinterpret_cast<const uint8_t*>("x"), 1, false, 0, "IU5HJU/N") >= 0);
    run(r6, 6.0);
    msg::Status st2; int cls2 = -1; while (eS.takeStatus(&st2)) if (st2.kind == msg::StatusKind::NetInfo) cls2 = st2.heard;
    CHECK(cls2 == (caso == 0 ? mesh::kNetFresh : mesh::kNetNotFound));
  }
  { // ACK finale girato dal nodo a un mittente in VOCE (27/12/2026): il nodo ha sentito il mittente a R10 (a riposo ascolta solo R10), il mittente ascolta solo R5: l'ACK deve uscire anche a R5
    Radio r7; Node M7(&r7, 0), N7(&r7, 1), D7(&r7, 2); r7.n = {&M7, &N7, &D7};
    msg::Engine eM7("IU5HJU", &M7), eN7("IU5HJU/N", &N7), eD7("IZ5FSN", &D7); M7.e = &eM7; N7.e = &eN7; D7.e = &eD7; eN7.setRelay(true);
    for (int g = 0; g < 3; g++) { r7.reach[g][0][1] = r7.reach[g][1][0] = true; r7.reach[g][1][2] = r7.reach[g][2][1] = true; }
    r7.reach[0][0][1] = false;                                // il nodo a riposo NON sente il mittente a R5: solo a R10
    M7.halfDuplex = N7.halfDuplex = D7.halfDuplex = true;
    M7.restRung = 0; M7.listenRung = 0; D7.listenRung = 0;      // il mittente e il destinatario sono in Voce: ascoltano R5
    CHECK(eM7.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("ack in voce"), 11, false, 0, "IU5HJU/N") >= 0);
    run(r7, 40.0);
    msg::Status s7; bool node7 = false, deliv7 = false; while (eM7.takeStatus(&s7)) { if (s7.kind == msg::StatusKind::Node) node7 = true; if (s7.kind == msg::StatusKind::Delivered) deliv7 = true; }
    CHECK(node7);
    CHECK(deliv7);                                             // senza la correzione il nodo girava l'ACK solo a R10 e il mittente in Voce non lo sentiva mai
  }
  { // percorso del messaggio (27/12/2026): D sente il mittente DIRETTO e anche la ripetizione del nodo: prima il messaggio con route 1 (diretto), poi un aggiornamento con route 3 (diretto + dal nodo)
    Radio r8; Node M8(&r8, 0), N8(&r8, 1), D8(&r8, 2); r8.n = {&M8, &N8, &D8};
    msg::Engine eM8("IU5HJU", &M8), eN8("IU5HJU/N", &N8), eD8("IZ5FSN", &D8); M8.e = &eM8; N8.e = &eN8; D8.e = &eD8; eN8.setRelay(true);
    for (int g = 0; g < 3; g++) for (int a2 = 0; a2 < 3; a2++) for (int b2 = 0; b2 < 3; b2++) if (a2 != b2) r8.reach[g][a2][b2] = true;       // si sentono tutti, ma il nodo NON sente D (D2->N): il nodo non vede l'ACK e continua a ripetere (a R5, poi a R10)
    for (int g = 0; g < 3; g++) r8.reach[g][2][1] = false;
    CHECK(eM8.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("doppio percorso"), 15, false, 0, "IU5HJU/N") >= 0);
    run(r8, 3.0);
    msg::Incoming i8; bool primo = false, agg = false; int n8 = 0;
    if (eD8.takeIncoming(&i8)) { n8++; primo = !i8.update && i8.route == 1; }           // il messaggio arriva per primo DIRETTO dalla scheda del mittente
    run(r8, 37.0);
    while (eD8.takeIncoming(&i8)) { n8++; if (i8.update) agg = i8.route == 3 && !strcmp((char*)i8.text, "doppio percorso"); }       // poi la ripetizione del nodo: aggiornamento «diretto + dal nodo»
    CHECK(primo);
    CHECK(agg);
    CHECK(n8 == 2);
  }
  { // prova a banco: la ricevente scarta la copia DIRETTA di un messaggio via nodo e accetta solo quella ripetuta (27/12/2026)
    Radio r9; Node M9(&r9, 0), N9(&r9, 1), D9(&r9, 2); r9.n = {&M9, &N9, &D9};
    msg::Engine eM9("IU5HJU", &M9), eN9("IU5HJU/N", &N9), eD9("IZ5FSN", &D9); M9.e = &eM9; N9.e = &eN9; D9.e = &eD9; eN9.setRelay(true); eD9.setOnlyViaNode(true);
    for (int g = 0; g < 3; g++) for (int a2 = 0; a2 < 3; a2++) for (int b2 = 0; b2 < 3; b2++) if (a2 != b2) r9.reach[g][a2][b2] = true;       // si sentono tutti
    CHECK(eM9.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("solo dal nodo"), 13, false, 0, "IU5HJU/N") >= 0);
    run(r9, 40.0);
    msg::Incoming i9; int n9 = 0; bool soloNodo9 = true; while (eD9.takeIncoming(&i9)) { n9++; if (i9.route != 2 || !i9.relayed) soloNodo9 = false; }
    CHECK(n9 == 1 && soloNodo9);                                 // arriva UNA volta, ed e' quella ripetuta dal nodo
    // senza l'opzione la prima copia sentita e' quella diretta
    Radio r10; Node M10(&r10, 0), N10(&r10, 1), D10(&r10, 2); r10.n = {&M10, &N10, &D10};
    msg::Engine eM10("IU5HJU", &M10), eN10("IU5HJU/N", &N10), eD10("IZ5FSN", &D10); M10.e = &eM10; N10.e = &eN10; D10.e = &eD10; eN10.setRelay(true);
    for (int g = 0; g < 3; g++) for (int a2 = 0; a2 < 3; a2++) for (int b2 = 0; b2 < 3; b2++) if (a2 != b2) r10.reach[g][a2][b2] = true;
    CHECK(eM10.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("anche diretto"), 13, false, 0, "IU5HJU/N") >= 0);
    run(r10, 3.0);
    msg::Incoming i10; CHECK(eD10.takeIncoming(&i10) && i10.route == 1 && !i10.relayed);       // spenta: arriva subito la copia diretta
  }
  { // ACK FUSO (consegna + telefono insieme) per un messaggio via nodo (28/12/2026, log dell'autore: il mittente sentiva l'ACK «telefono» a -13 dBm e lo scartava)
    Radio r11; Node M11(&r11, 0), N11(&r11, 1), D11(&r11, 2); r11.n = {&M11, &N11, &D11};
    msg::Engine eM11("IU5HJU", &M11), eN11("IU5HJU/N", &N11), eD11("IZ5FSN", &D11); M11.e = &eM11; N11.e = &eN11; D11.e = &eD11; eN11.setRelay(true);
    for (int g = 0; g < 3; g++) { r11.reach[g][0][1] = r11.reach[g][1][0] = true; r11.reach[g][1][2] = r11.reach[g][2][1] = true; r11.reach[g][2][0] = true; }       // D sente il nodo; M sente il nodo e anche D (l'ACK diretto)
    r11.reach[0][0][2] = r11.reach[1][0][2] = r11.reach[2][0][2] = false;     // ma D non sente M
    D11.listenRung = 0; D11.restRung = 0;
    CHECK(eM11.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("ack fuso"), 8, false, 0, "IU5HJU/N") >= 0);
    msg::Incoming in11; bool got11 = false; for (int k = 0; k < 800 && !got11; k++) { run(r11, 0.05); got11 = eD11.takeIncoming(&in11); }
    CHECK(got11);
    if (got11) eD11.phoneHas("IU5HJU", in11.ident);                 // il telefono di D conferma subito: il primo ACK parte gia' con il flag «telefono»
    run(r11, 40.0);
    msg::Status s11; bool deliv11 = false, phone11 = false; while (eM11.takeStatus(&s11)) { if (s11.kind == msg::StatusKind::Delivered) deliv11 = true; if (s11.kind == msg::StatusKind::Phone) phone11 = true; }
    CHECK(deliv11 && phone11);                                       // consegnato e telefono: prima l'ACK fuso si perdeva
  }
  TEST_MAIN_END();
}
