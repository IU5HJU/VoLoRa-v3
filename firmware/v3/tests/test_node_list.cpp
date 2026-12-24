// Lista dei nodi (src/node_list.h, frame REFL_NODI di src/refl_client.h): frame, lista completa solo con tutti i frame, salvataggio sulla SD finta e rilettura, i piu' vicini.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/node_list.h"
#include "testing.h"

using namespace v3;
struct MemStore : nodes::Store {
  std::string s; bool has = false;
  bool save(const char* t, size_t n) override { s.assign(t, n); has = true; return true; }
  int load(char* o, size_t cap) override { if (!has || s.size() > cap) return -1; memcpy(o, s.data(), s.size()); return static_cast<int>(s.size()); }
};
static std::vector<uint8_t> frame(uint8_t tot, uint8_t idx, const std::vector<std::vector<uint8_t>>& voci) {
  std::vector<uint8_t> f = {0x3E, 86, tot, idx, static_cast<uint8_t>(voci.size())};
  for (auto& v : voci) f.insert(f.end(), v.begin(), v.end());
  return f;
}
static std::vector<uint8_t> voce(const char* call, uint32_t f, int32_t la, int32_t lo, uint8_t fl) {
  std::vector<uint8_t> v(18, 0); mesh::packCall(call, v.data());
  v[6] = f >> 16; v[7] = f >> 8; v[8] = f;
  for (int i = 0; i < 4; i++) { v[9 + i] = static_cast<uint32_t>(la) >> (24 - 8 * i); v[13 + i] = static_cast<uint32_t>(lo) >> (24 - 8 * i); }
  v[17] = fl; return v;
}
int main() {
  refl::NodiFrame nf;
  auto f1 = frame(2, 0, {voce("IU5HJU/N", 440000, 437696000, 108807000, 1), voce("IK5PWR/N", 433475, 438500000, 111000000, 1)});
  auto f2 = frame(2, 1, {voce("IZ5FSN/N", 440100, static_cast<int32_t>(0x80000000u), static_cast<int32_t>(0x80000000u), 0)});
  CHECK(refl::decNodi(f1.data(), f1.size(), &nf) && nf.tot == 2 && nf.idx == 0 && nf.n == 2 && !strcmp(nf.nodo[0].call, "IU5HJU/N") && nf.nodo[0].freqKhz == 440000 && nf.nodo[0].latE7 == 437696000 && nf.nodo[0].v3);  // frame decodificato
  auto cattivo = f1; cattivo.pop_back(); CHECK(!refl::decNodi(cattivo.data(), cattivo.size(), &nf));  // frame troncato: rifiutato
  auto x = f1; x[3] = 5; CHECK(!refl::decNodi(x.data(), x.size(), &nf));  // indice oltre il totale: rifiutato
  uint8_t rq[2]; CHECK(refl::encNodiRichiesta(rq, 2) == 2 && rq[0] == 0x3E && rq[1] == 85);  // richiesta: 3E 55
  MemStore st; nodes::List l(&st);
  refl::NodiFrame a, b; refl::decNodi(f1.data(), f1.size(), &a); refl::decNodi(f2.data(), f2.size(), &b);
  CHECK(!l.onFrame(a, 100) && !l.have() && !st.has);  // con un frame su due la lista non e' completa e non si salva
  CHECK(l.onFrame(b, 101) && l.size() == 3 && st.has);  // arrivato il secondo frame: lista completa e salvata
  nodes::Entry e[6]; const int k = l.nearest(437696000, 108807000, true, e, 6);       // la mobile e' sul nodo IU5HJU
  CHECK(k == 3 && !strcmp(e[0].n.call, "IU5HJU/N") && e[0].distKm < 0.1 && !strcmp(e[1].n.call, "IK5PWR/N") && e[1].distKm > 10 && !strcmp(e[2].n.call, "IZ5FSN/N") && e[2].distKm < 0);  // i piu' vicini: per distanza, quelli senza posizione in fondo
  CHECK(l.nearest(0, 0, false, e, 2) == 2);  // senza posizione della mobile: ordine per nominativo, al massimo K
  nodes::List l2(&st); CHECK(l2.restore() && l2.size() == 3 && l2.ageS(500) < 0 && !strcmp(l2.all()[1].call, "IK5PWR/N") && l2.all()[1].freqKhz == 433475);  // dopo un riavvio la lista si rilegge dalla SD (eta' non nota)
  nodes::List l3(nullptr); CHECK(!l3.restore() && l3.onFrame(refl::NodiFrame{1, 0, 0, {}}, 1) && l3.size() == 0 && l3.have() == true);  // senza SD: solo RAM; una lista vuota ma completa e' valida
  refl::NodiFrame g = a; g.tot = 2;
  nodes::List l4(&st); l4.onFrame(g, 1); g.idx = 1; CHECK(l4.onFrame(g, 2) && l4.size() == 4);  // i frame di una lista si sommano
  g.idx = 0; l4.onFrame(g, 3); l4.onFrame(g, 3); g.idx = 1; CHECK(l4.onFrame(g, 4) && l4.size() == 4);  // un frame ripetuto non si conta due volte
  TEST_MAIN_END();
}
