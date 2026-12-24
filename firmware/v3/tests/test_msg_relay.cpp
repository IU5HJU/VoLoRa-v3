// Ruolo NODO del motore dei messaggi (25/12/2026): il nodo ripete i messaggi «via nodo» con l'ordine R5, R10, R11, conferma «preso in carico» al mittente e gira gli ACK del destinatario.
// Tre motori (mittente M, nodo N, destinatario D) su una radio simulata: la portata si sceglie per gradino. Prova sul PC; mai su schede.
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/msg_engine.h"
#include "testing.h"

using namespace v3;
struct Radio;
struct Node : msg::Air {
  Radio* w; int id; msg::Engine* e = nullptr; int listenRung = 1; double busyUntil = 0; double now = 0;
  Node(Radio* ww, int i) : w(ww), id(i) {}
  bool send(const uint8_t* f, size_t n, uint8_t rung) override;
  void listen(uint8_t rung) override { listenRung = msg::kRungId[rung] == 5 ? 0 : msg::kRungId[rung] == 10 ? 1 : 2; }
  void rest() override { listenRung = 1; }
};
struct Radio {
  std::vector<Node*> n; double t = 0; bool reach[3][3][3];      // reach[rung][da][a]
  std::vector<std::pair<int,int>> log;                           // (da, gradino) di ogni frame in aria
  std::vector<std::vector<uint8_t>> frames;
  Radio() { memset(reach, 0, sizeof reach); }
};
bool Node::send(const uint8_t* f, size_t len, uint8_t rung) {
  w->log.push_back({id, rung}); w->frames.push_back(std::vector<uint8_t>(f, f + len));
  for (Node* o : w->n) if (o != this && w->reach[rung == 0 ? 0 : rung == 1 ? 1 : 2][id][o->id] && o->listenRung == (rung == 0 ? 0 : rung == 1 ? 1 : 2)) o->e->onFrame(f, len, static_cast<uint8_t>(rung), -60, 8, w->t);
  return true;
}
static void run(Radio& r, double secs) { const double end = r.t + secs; while (r.t < end) { for (Node* x : r.n) x->e->tick(r.t); r.t += 0.05; } }
int main() {
  Radio r; Node M(&r, 0), N(&r, 1), D(&r, 2); r.n = {&M, &N, &D};
  msg::Engine eM("IU5HJU", &M), eN("IU5HJU/N", &N), eD("IZ5FSN", &D); M.e = &eM; N.e = &eN; D.e = &eD; eN.setRelay(true);
  for (int g = 0; g < 3; g++) { r.reach[g][0][1] = r.reach[g][1][0] = true; r.reach[g][1][2] = r.reach[g][2][1] = true; }       // M sente N, N sente D, M e D non si sentono
  D.listenRung = 0;                                          // D e' in Voce: ascolta a R5
  CHECK(eM.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("ciao via nodo"), 13, false, 0, "IU5HJU/N") >= 0);
  run(r, 40.0);
  msg::Incoming in;
  CHECK(eD.takeIncoming(&in) && !strcmp(in.frm, "IU5HJU") && !strcmp((char*)in.text, "ciao via nodo") && !in.hasVia);        // D riceve da M (frm originale), senza campo nodo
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
  TEST_MAIN_END();
}
