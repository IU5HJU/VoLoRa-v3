// La lista dei nodi come MESSAGGIO (25/12/2026): testo «NODI ...», richiesta alla destinazione riservata «NODI», risposta del nodo con i piu' vicini. Prova sul PC; mai su schede.
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/msg_engine.h"
#include "../src/node_list.h"
#include "testing.h"

using namespace v3;
struct Radio; struct Nd : msg::Air {
  Radio* w; int id; msg::Engine* e = nullptr; int lr = 1;
  Nd(Radio* ww, int i) : w(ww), id(i) {}
  bool send(const uint8_t* f, size_t n, uint8_t rung) override;
  void listen(uint8_t r) override { lr = r == 0 ? 0 : r == 1 ? 1 : 2; }
  void rest() override { lr = 1; }
};
struct Radio { std::vector<Nd*> n; double t = 0; std::vector<int> rungs; };
bool Nd::send(const uint8_t* f, size_t len, uint8_t rung) { w->rungs.push_back(id * 10 + rung); for (Nd* o : w->n) if (o != this && o->lr == rung) o->e->onFrame(f, len, rung, -50, 9, w->t); return true; }
static void run(Radio& r, double s) { const double end = r.t + s; while (r.t < end) { for (Nd* x : r.n) x->e->tick(r.t); r.t += 0.05; } }
static refl::NodoRef nodo(const char* c, uint32_t f, double la, double lo) { refl::NodoRef r; memset(&r, 0, sizeof r); snprintf(r.call, sizeof r.call, "%s", c); r.freqKhz = f; r.latE7 = static_cast<int32_t>(la * 1e7); r.lonE7 = static_cast<int32_t>(lo * 1e7); r.v3 = true; return r; }
int main() {
  // 1) testo: locatore a 8 caratteri e andata e ritorno
  char loc[9]; nodes::toLocator8(437696000, 108807000, loc);
  Position p; CHECK(locatorToPosition(loc, p) && std::abs(p.latE7 - 437696000) < 2500000 / 10 && std::abs(p.lonE7 - 108807000) < 2500000 / 5);
  nodes::Entry e[6]; e[0] = {nodo("IU5HJU/N", 440000, 43.7696, 10.8807), 0}; e[1] = {nodo("IK5PWR/N", 433475, 43.85, 11.1), 20}; refl::NodoRef nopos = nodo("IZ5FSN/N", 440100, 0, 0); nopos.latE7 = nopos.lonE7 = refl::kPosIgnota; e[2] = {nopos, -1};
  char t[200]; const size_t n = nodes::encodeText(e, 3, t, sizeof t);
  CHECK(n > 0 && n <= 150 && !strncmp(t, "NODI IU5HJU/N 440000 ", 21) && strstr(t, ";IZ5FSN/N 440100 -") != nullptr);
  refl::NodoRef back[6]; CHECK(nodes::parseText(t, back, 6) == 3 && !strcmp(back[1].call, "IK5PWR/N") && back[1].freqKhz == 433475 && !back[2].hasPos() && std::abs(back[0].latE7 - 437696000) < 3000000);
  CHECK(nodes::parseText("ciao a tutti", back, 6) == -1 && nodes::parseText("NODI", back, 6) == 0);
  nodes::Entry big[6]; for (int i = 0; i < 6; i++) big[i] = {nodo("IU5HJU/N", 440000, 43.7, 10.8), 0};
  CHECK(nodes::encodeText(big, 6, t, sizeof t) <= 150);                                       // al massimo 150 caratteri: i nodi che non ci stanno si lasciano fuori
  // 2) la richiesta «NODI» e la risposta: mobile M, nodo N (con la lista), un'altra mobile X che non deve vedere la richiesta
  Radio r; Nd M(&r, 0), N(&r, 1), X(&r, 2); r.n = {&M, &N, &X};
  msg::Engine eM("IU5HJU", &M), eN("IK5PWR/N", &N), eX("IZ5FSN", &X); M.e = &eM; N.e = &eN; X.e = &eX; eN.setRelay(true);
  CHECK(eM.submit("NODI", reinterpret_cast<const uint8_t*>("NODI?"), 5, false, 0) >= 0);
  uint8_t bad[200]; uint8_t pos[7] = {0};
  CHECK(mesh::encMsg(bad, sizeof bad, "IU5HJU", "NODI", pos, 1, reinterpret_cast<const uint8_t*>("x"), 1, true, 1, nullptr) == 0);        // la richiesta non ha ACK
  CHECK(mesh::encMsg(bad, sizeof bad, "IU5HJU", "NODI", pos, 1, reinterpret_cast<const uint8_t*>("x"), 1, false, 1, "IK5PWR/N") == 0);   // ne' nodo
  run(r, 12.0);
  msg::Engine::NodiReq rq; CHECK(eN.takeNodiRequest(&rq) && !strcmp(rq.frm, "IU5HJU") && !eN.takeNodiRequest(&rq));                      // il nodo la riceve UNA volta (due copie dedupe)
  msg::Incoming in; CHECK(!eX.takeIncoming(&in) && !eM.takeIncoming(&in));                                                              // nessun'altra mobile la vede in chat
  // il nodo risponde con un messaggio con ACK al richiedente, ordine R5 poi R10
  { msg::Status st; while (eM.takeStatus(&st)) {} }
  const char* txt = "NODI IK5PWR/N 440000 JN53kt46;IU5HJU/N 433475 -";
  CHECK(eN.submit("IU5HJU", reinterpret_cast<const uint8_t*>(txt), strlen(txt), true, 20.0) >= 0);
  M.lr = 0; r.rungs.clear(); run(r, 15.0);                                                    // la mobile e' in Voce: ascolta a R5
  CHECK(eM.takeIncoming(&in) && !strcmp(in.frm, "IK5PWR/N") && !strcmp((char*)in.text, txt) && in.meshcom);
  CHECK(!r.rungs.empty() && r.rungs[0] == 10 * 1 + 0);                                          // il nodo comincia da R5
  TEST_MAIN_END();
}
