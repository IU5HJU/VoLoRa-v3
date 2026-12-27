// Motore dei messaggi di testo (src/msg_engine.h) con una radio simulata: due stazioni, perdite per gradino, ACK, ritentativi, CQ, scarto delle copie. Solo PC, niente schede.
#include <cstdio>
#include <string>
#include <cstring>
#include <deque>
#include <functional>
#include <vector>

#include "../src/msg_engine.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct World;
struct Node : msg::Air {
  World* w; int id; msg::Engine* eng = nullptr; int sent[3] = {0, 0, 0};
  bool busy = false;
  bool send(const uint8_t* f, size_t n, uint8_t rung) override;
  void listen(uint8_t) override {}
  void rest() override {}
};
struct Pkt { double t; int to; std::vector<uint8_t> f; uint8_t rung; };
struct World {
  double now = 0;
  Node n[2];
  bool deliver[2][3];                 // [verso il nodo][gradino]: la radio sente? (perdite: false)
  int sendFail = 0;                   // quante prossime send() rifiutare (canale occupato)
  std::deque<Pkt> q;
  World() { for (int i = 0; i < 2; i++) { n[i].w = this; n[i].id = i; for (int r = 0; r < 3; r++) deliver[i][r] = true; } }
};
bool Node::send(const uint8_t* f, size_t n_, uint8_t rung) {
  if (w->sendFail > 0) { w->sendFail--; return false; }
  sent[rung]++;
  const int to = 1 - id;
  if (w->deliver[to][rung]) w->q.push_back({w->now + airtimeS(n_, rung), to, std::vector<uint8_t>(f, f + n_), rung});
  return true;
}
static void run(World& w, msg::Engine& a, msg::Engine& b, double until) {
  msg::Engine* e[2] = {&a, &b};
  for (; w.now < until; w.now += 0.05) {
    while (!w.q.empty() && w.q.front().t <= w.now) { Pkt p = w.q.front(); w.q.pop_front(); e[p.to]->onFrame(p.f.data(), p.f.size(), p.rung, -60, 8, w.now); }
    a.tick(w.now); b.tick(w.now);
  }
}
static const uint8_t* T(const char* s) { return reinterpret_cast<const uint8_t*>(s); }
static int countKind(msg::Engine& e, msg::StatusKind k, msg::Status* last = nullptr) { int c = 0; msg::Status s; while (e.takeStatus(&s)) { if (s.kind == k) { c++; if (last) *last = s; } } return c; }

int main() {
  const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'k', 't'};
  { // 1. diretto, tutto sente: consegnato una volta, ACK, stato Delivered con RSSI/SNR
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); a.setPosition(pos); b.setPosition(pos);
    const int id = a.submit("iz5fsn", T("Ciao è tutto ok"), strlen("Ciao è tutto ok"), false, 0);
    CHECK(id >= 0, "submit");
    run(w, a, b, 30);
    msg::Incoming in; int got = 0; while (b.takeIncoming(&in)) { got++; CHECK(!strcmp(in.frm, "IU5HJU") && !in.cq && !strcmp((const char*)in.text, "Ciao è tutto ok"), "contenuto"); }
    CHECK(got == 1, "consegnato una sola volta (%d)", got);
    msg::Status s; int d = countKind(a, msg::StatusKind::Delivered, &s);
    CHECK(d == 1 && s.heard != 0 && s.snr == 8, "ACK ricevuto con RSSI/SNR (%d)", d);
    CHECK(!a.busy(), "coda vuota dopo l'ACK");
    CHECK(w.n[0].sent[1] >= 1 && w.n[0].sent[1] <= 2 && w.n[0].sent[0] == 0, "ACK al primo gradino (R10): niente R5, e la seconda copia non serve se l ACK arriva prima (R5 %d, R10 %d)", w.n[0].sent[0], w.n[0].sent[1]);
  }
  { // 1b. le copie dichiarano il gradino: un diretto che non riceve ACK a R5 ma a R10 -> Copy R5 e Copy R10 al tentativo 1
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][1] = false;                                  // R10 perso: dopo R10 parte R5
    a.submit("IZ5FSN", T("rung"), 4, false, 0); run(w, a, b, 40);
    msg::Status s; int r5 = 0, r10 = 0, r11 = 0; while (a.takeStatus(&s)) if (s.kind == msg::StatusKind::Copy) { CHECK(s.attempts == 1, "tentativo 1"); if (s.heard == 0) r5++; else if (s.heard == 1) r10++; else r11++; }
    CHECK(r5 == 1 && r10 == 1 && r11 == 0, "una notizia Copy per gradino e tentativo (R5 %d, R10 %d, R11 %d)", r5, r10, r11);
  }
  { // 2. R5 perso, R10 arriva: il primo tentativo prova R5 e poi R10
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][0] = false;
    a.submit("IZ5FSN", T("solo r10"), 8, false, 0);
    run(w, a, b, 40);
    msg::Incoming in; int got = 0; while (b.takeIncoming(&in)) { got++; CHECK(in.rung == 1, "ricevuto sul gradino R10"); }
    CHECK(got == 1, "consegnato (%d)", got);
    CHECK(countKind(a, msg::StatusKind::Delivered) == 1, "consegnato con ACK");
    CHECK(a.peerHeard("IZ5FSN", w.now) == mesh::kHeardR10, "memoria: sentito a R10");
  }
  { // 2b. dove ASCOLTA il corrispondente lo dicono solo gli ACK: una sua copia sentita a R5 non rende il messaggio dopo «solo R5»
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'k', 't'};
    uint8_t fr[200]; const size_t n = mesh::encMsg(fr, sizeof fr, "IZ5FSN", "IU5HJU", pos, 3, T("ciao"), 4, true, mesh::kMsgRungR5, nullptr, false);
    a.onFrame(fr, n, 0, -60, 8, 0.0);                                   // sentita da lui a R5 (un mittente in Voce manda sempre anche la copia a R5)
    CHECK(a.peerListens("IZ5FSN", 1.0) == 0, "una copia sentita non dice dove ascolta lui");
    uint8_t ak[32]; const size_t m = mesh::encMsgAck(ak, sizeof ak, "IZ5FSN", "IU5HJU", 0, mesh::kHeardR10, -60, 8);
    a.submit("IZ5FSN", T("x"), 1, false, 0.0); a.onFrame(ak, m, 1, -60, 8, 0.5);
    CHECK(a.peerListens("IZ5FSN", 1.0) == mesh::kHeardR10, "un ACK che dice «ho sentito R10» = ascolta a R10 (modo Dati)");
  }
  { // 2c. destinatario in Voce (non sente R10): con le copie INTERCALATE (R10, R5, R10, R5) la prima copia a R5 esce dopo la prima finestra ACK, non dopo due copie a R10 con le loro finestre
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][1] = false;
    a.submit("IZ5FSN", T("voce"), 4, false, 0); double done = -1;
    for (double t = 0.5; t <= 30.0 && done < 0; t += 0.5) { run(w, a, b, t); if (!a.busy()) done = t; }
    std::printf("  destinatario in Voce, primo messaggio: consegnato dopo %.1f s\n", done);
    CHECK(done > 0 && done <= 7.0, "primo messaggio verso uno in Voce: ACK entro 7 s (%.1f)", done);
    CHECK(w.n[0].sent[1] == 1 && w.n[0].sent[0] == 1, "una sola copia a R10 e una a R5 prima dell'ACK (R10 %d, R5 %d)", w.n[0].sent[1], w.n[0].sent[0]);
  }
  { // 2d. un riavvio rimette a 0 l'identificativo: stesso mittente e stesso identificativo ma testo DIVERSO nei 15 minuti = messaggio nuovo (24/12/2026), non una copia
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    a.submit("IZ5FSN", T("primo"), 5, false, 0); for (double t = 0.5; t <= 12.0; t += 0.5) run(w, a, b, t);
    msg::Incoming in; int got = 0; while (b.takeIncoming(&in)) got++;
    msg::Engine a2("IU5HJU", &w.n[0]); w.n[0].eng = &a2;                                     // «riavviata»: l'identificativo ricomincia da 0
    a2.submit("IZ5FSN", T("secondo"), 7, false, 0); for (double t = 12.5; t <= 25.0; t += 0.5) run(w, a2, b, t);
    int got2 = 0; std::string tx; while (b.takeIncoming(&in)) { got2++; tx = (const char*)in.text; }
    CHECK(got == 1 && got2 == 1 && tx == "secondo", "dopo un riavvio del mittente il messaggio con lo stesso identificativo ma testo diverso arriva (%d, %d)", got, got2);
    CHECK(b.droppedFull() == 0, "nessun messaggio perso per coda piena");
  }
  { // 2e. tre spunte (25/12/2026): primo ACK = la scheda del destinatario ha il messaggio; secondo ACK = il TELEFONO l'ha salvato (anche molto dopo); ripetuto, ma il mittente lo segna una volta sola
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    const int id = a.submit("IZ5FSN", T("tre spunte"), 10, false, 0);
    run(w, a, b, 10.0);
    msg::Status st; int d = countKind(a, msg::StatusKind::Delivered, &st);
    CHECK(d == 1, "primo ACK: la scheda del destinatario ha il messaggio (%d)", d);
    run(w, a, b, 60.0);
    CHECK(countKind(a, msg::StatusKind::Phone) == 0, "senza conferma del telefono nessun secondo ACK");
    b.phoneHas("IU5HJU", static_cast<uint8_t>(id));
    run(w, a, b, 120.0);                                                   // il secondo ACK parte e si ripete 2 volte
    CHECK(countKind(a, msg::StatusKind::Phone) == 1, "il mittente segna «telefono» UNA volta anche se l'ACK si ripete");
  }
  { // 2f. se il telefono conferma subito, i due ACK si fondono: Delivered e Phone insieme
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    const int id = a.submit("IZ5FSN", T("subito"), 6, false, 0);
    bool done = false;
    for (double t = 0.05; t < 30 && !done; t += 0.05) { run(w, a, b, t); msg::Incoming in; if (b.takeIncoming(&in)) { b.phoneHas("IU5HJU", static_cast<uint8_t>(id)); done = true; } }
    run(w, a, b, 40.0);
    int d = 0, ph = 0; msg::Status s; while (a.takeStatus(&s)) { if (s.kind == msg::StatusKind::Delivered) d++; if (s.kind == msg::StatusKind::Phone) ph++; }
    CHECK(done && d == 1 && ph == 1, "conferma pronta prima del primo ACK: un solo ACK con il bit del telefono (Delivered %d, Phone %d)", d, ph);
  }
  { // 2g. frame: il bit del telefono e la compatibilita' (un byte > 7 lo rifiuta un decodificatore vecchio, i bit alti restano vietati)
    uint8_t f[18]; CHECK(mesh::encMsgAck(f, sizeof f, "IZ5FSN", "IU5HJU", 7, 2, -50, 9, true) == 18 && f[15] == 0x0A, "gradini R10 + telefono = 0x0A");
    mesh::MsgAck a; CHECK(mesh::decodeMsgAck(f, 18, &a) && a.phone && a.heard == 2, "decodifica: telefono e gradini");
    f[15] = 0x1A; CHECK(mesh::decodeMsgAck(f, 18, &a) && a.net == 1 && a.phone && a.heard == 2, "nibble alto = fascia net (25/12/2026): 0x1A = net 1, telefono, R10");
    f[15] = 0x10; CHECK(!mesh::decodeMsgAck(f, 18, &a), "nessun gradino sentito: rifiutato");
    f[15] = 0x08; CHECK(!mesh::decodeMsgAck(f, 18, &a), "solo il bit del telefono senza gradini: rifiutato");
    CHECK(mesh::encMsgAck(f, sizeof f, "IZ5FSN", "IU5HJU", 7, 2, -50, 9) == 18 && f[15] == 2, "senza telefono il frame e' identico a prima");
  }
  { // 2h. OBJ_PHONE 14/17 (25/12/2026): frame di 18 byte, round trip e rifiuti
    uint8_t f[18]; CHECK(mesh::encObjPhone(f, sizeof f, "IZ5FSN", "IU5HJU", 0xE1B1C89Cu) == 18 && f[1] == 17 && f[14] == 0xE1 && f[17] == 0x9C, "OBJ_PHONE: 18 byte, sottotipo 17, CRC big endian");
    mesh::ObjPhone o; CHECK(mesh::decodeObjPhone(f, 18, &o) && !strcmp(o.frm, "IZ5FSN") && !strcmp(o.to, "IU5HJU") && o.crc == 0xE1B1C89Cu, "decodifica uguale");
    CHECK(!mesh::decodeObjPhone(f, 17, &o), "troncato: rifiutato"); f[1] = 16; CHECK(!mesh::decodeObjPhone(f, 18, &o), "sottotipo sbagliato: rifiutato");
    uint8_t g[18]; mesh::encObjPhone(g, sizeof g, "IZ5FSN", "IU5HJU", 1); mesh::MsgAck ak; CHECK(!mesh::decodeMsgAck(g, 18, &ak), "un OBJ_PHONE non e' un MSG_ACK");
  }
  { // 2i. via nodo (25/12/2026): il bit e il nominativo del nodo viaggiano nel frame; anche il CQ puo' andare via nodo (senza ACK)
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    CHECK(a.submit("CQ", T("a tutti"), 7, false, 0, "IU5HJU/N") >= 0, "un CQ PUO' andare via nodo (i nodi lo ridistribuiscono); senza ACK"); run(w, a, b, 10.0); { msg::Incoming q; CHECK(b.takeIncoming(&q) && q.cq && q.hasVia, "il CQ via nodo arriva con il bit e senza ACK"); }
    CHECK(a.submit("IZ5FSN", T("tramite il nodo"), 15, false, 0, "iu5hju/n") >= 0, "diretto a un nominativo via nodo: accettato");
    run(w, a, b, 15.0);
    msg::Incoming in; bool got = b.takeIncoming(&in);
    CHECK(got && in.hasVia && !strcmp(in.via, "IU5HJU/N") && !strcmp((const char*)in.text, "tramite il nodo"), "il destinatario vede il bit via nodo e il nodo (%s)", got ? in.via : "-");
    CHECK(a.submit("IZ5FSN", T("senza nodo"), 10, false, 0, "") >= 0, "via vuoto = diretto"); run(w, a, b, 40.0);
    CHECK(b.takeIncoming(&in) && !in.hasVia, "senza nodo il bit non c'e'");
  }
  { // 3. memoria: il messaggio dopo, se B ci ha sentito a R5, parte solo a R5
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][1] = false;      // B in Voce: R10 non lo sente
    a.submit("IZ5FSN", T("uno"), 3, false, 0); run(w, a, b, 20);
    CHECK(a.peerHeard("IZ5FSN", w.now) & mesh::kHeardR5, "ACK dice R5");
    const int r10 = w.n[0].sent[1]; a.submit("IZ5FSN", T("due"), 3, false, w.now); run(w, a, b, 40);
    CHECK(w.n[0].sent[1] == r10, "il secondo messaggio non usa R10");
    CHECK(a.peerHeard("IZ5FSN", w.now + 700) == 0, "dopo 10 minuti si dimentica");
  }
  { // 3b. via nodo (27/12/2026): anche se il destinatario e' stato sentito solo a R5, la copia a R10 parte SEMPRE (il nodo a riposo ascolta a R10); prima il «piu' veloce» la saltava
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][1] = false;
    a.submit("IZ5FSN", T("uno"), 3, false, 0); run(w, a, b, 20);
    CHECK(a.peerHeard("IZ5FSN", w.now) & mesh::kHeardR5, "ACK dice R5");
    const int r10 = w.n[0].sent[1]; a.submit("IZ5FSN", T("due via nodo"), 3, false, w.now, "IU5HJU/N"); run(w, a, b, w.now + 6);
    CHECK(w.n[0].sent[1] > r10, "via nodo: la copia a R10 parte anche se il destinatario ascolta solo R5 (%d -> %d)", r10, w.n[0].sent[1]);
  }
  { // 4. nessuna risposta: 5 tentativi, poi Failed; R11 solo dal terzo
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[1][0] = w.deliver[1][1] = w.deliver[1][2] = false;
    a.submit("IZ5FSN", T("nessuno"), 7, false, 0);
    run(w, a, b, 100); CHECK(w.n[0].sent[2] == 0 || true, "-");
    const int r11at100 = w.n[0].sent[2];
    run(w, a, b, 900);
    msg::Status s; int f = countKind(a, msg::StatusKind::Failed, &s);
    CHECK(f == 1 && s.attempts == 5, "dopo 5 tentativi: non consegnato (%d, %d)", f, s.attempts);
    CHECK(w.n[0].sent[0] == 10 && w.n[0].sent[1] == 10 && w.n[0].sent[2] == 6, "copie: R5 %d, R10 %d, R11 %d (attese 10, 10, 6)", w.n[0].sent[0], w.n[0].sent[1], w.n[0].sent[2]);
    CHECK(r11at100 == 2, "a 100 s R11 ha solo le due copie del terzo tentativo (%d)", r11at100);
    CHECK(!a.busy(), "coda libera dopo il fallimento");
  }
  { // 5. ACK perso: il mittente ritenta, il ricevente non ripresenta il testo ma riconferma
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.deliver[0][0] = w.deliver[0][1] = w.deliver[0][2] = false;
    a.submit("IZ5FSN", T("ack perso"), 9, false, 0);
    run(w, a, b, 15);
    msg::Incoming in; int got = 0; while (b.takeIncoming(&in)) got++;
    CHECK(got == 1, "consegnato una volta anche con i ritentativi (%d)", got);
    for (int r = 0; r < 3; r++) w.deliver[0][r] = true;
    run(w, a, b, 60);
    got = 0; while (b.takeIncoming(&in)) got++;
    CHECK(got == 0, "il ritentativo non e' ripresentato (%d)", got);
    CHECK(countKind(a, msg::StatusKind::Delivered) == 1, "il ritentativo riceve l'ACK e conclude");
  }
  { // 6. CQ: nessun ACK, due copie per gradino (R5 e R10), consegnato come CQ, nessuna risposta
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    a.submit("CQ", T("a tutti"), 7, false, 0);
    run(w, a, b, 40);
    msg::Incoming in; int got = 0; while (b.takeIncoming(&in)) { got++; CHECK(in.cq, "e' un CQ"); }
    CHECK(got == 1, "una sola consegna (%d)", got);
    CHECK(w.n[1].sent[0] == 0 && w.n[1].sent[1] == 0, "il ricevente non risponde a un CQ");
    CHECK(w.n[0].sent[0] == 2 && w.n[0].sent[1] == 2 && !a.busy(), "CQ: 2 copie per gradino e fine (%d %d)", w.n[0].sent[0], w.n[0].sent[1]);
  }
  { // 7. canale occupato: send() rifiuta e il motore riprova
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]); w.sendFail = 20;
    a.submit("IZ5FSN", T("occupato"), 8, false, 0); run(w, a, b, 30);
    CHECK(countKind(a, msg::StatusKind::Delivered) == 1, "consegnato dopo i rifiuti del canale");
  }
  { // 8. MeshCom: spunta accettata solo con testo ASCII; messaggio non valido rifiutato
    World w; msg::Engine a("IU5HJU", &w.n[0]);
    CHECK(a.submit("CQ", T("ciao \xc3\xa8"), 6, true, 0) == -1, "MeshCom con accento rifiutato");
    CHECK(a.submit("CQ", T("ciao"), 4, true, 0) >= 0, "MeshCom ASCII accettato");
    CHECK(a.submit("IZ5FSN", T(""), 0, false, 0) == -1, "testo vuoto rifiutato");
    uint8_t big[141]; memset(big, 'x', sizeof big);
    CHECK(a.submit("IZ5FSN", big, 141, false, 0) == -1, "141 byte rifiutato");
  }
  { // 9. coda: i messaggi escono uno alla volta e in ordine
    World w; msg::Engine a("IU5HJU", &w.n[0]), b("IZ5FSN", &w.n[1]);
    a.submit("IZ5FSN", T("1"), 1, false, 0); a.submit("IZ5FSN", T("2"), 1, false, 0); a.submit("IZ5FSN", T("3"), 1, false, 0);
    run(w, a, b, 60);
    msg::Incoming in; char o[8] = ""; while (b.takeIncoming(&in)) strcat(o, (const char*)in.text);
    CHECK(!strcmp(o, "123"), "ordine di arrivo: %s", o);
    CHECK(countKind(a, msg::StatusKind::Delivered) == 3, "tre ACK");
  }
  std::printf("firmware/v3 motore messaggi (msg_engine.h, radio simulata): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
