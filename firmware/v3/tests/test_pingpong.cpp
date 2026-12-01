// Decisioni di uno slot del ping-pong (src/pingpong.h) contro il riferimento Python (tools/pingpong.py): tests/vettori/pingpong.txt.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/pingpong.h"

using namespace v3::pp;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static uint64_t hex(const std::string& s) { return std::strtoull(s.c_str(), nullptr, 16); }
static std::vector<std::string> split(const std::string& s, char c) { std::vector<std::string> v; std::stringstream ss(s); std::string t; while (std::getline(ss, t, c)) v.push_back(t); return v; }

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/pingpong.txt");
  if (!f) { std::printf("manca pingpong.txt\n"); return 1; }
  std::unique_ptr<State> st(new State());
  std::string line;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind; int id; is >> kind >> id;
    if (kind == "PPNEW") {
      *st = State();
      std::string grp, alive, own, rk; is >> st->K >> st->m >> grp >> alive >> own >> rk;
      for (int j = 0; j < st->m; j++) { st->group[j] = grp[j] - '0'; st->alive[j] = alive[j] == '1'; }
      const auto o = split(own, ',');
      for (int p = 0; p < st->K; p++) st->owner[p] = static_cast<int8_t>(std::atoi(o[p].c_str()));
      const uint64_t r = hex(rk); for (int p = 0; p < st->K; p++) st->rKnow[p] = r >> p & 1;
    } else if (kind == "PPSET") {
      std::string rest; std::getline(is, rest);
      const auto parts = split(rest, '|');
      auto words = [](const std::string& s) { std::vector<std::string> v; std::istringstream i(s); std::string t; while (i >> t) v.push_back(t); return v; };
      const auto sk = words(parts[0]), hd = words(parts[1]), ss = words(parts[2]), sr = words(parts[3]);
      for (int j = 0; j < st->m; j++) { const uint64_t a = hex(sk[j]), b = hex(hd[j]); for (int p = 0; p < st->K; p++) { st->sKnow[j][p] = a >> p & 1; st->held[j][p] = b >> p & 1; } }
      auto pairs = [&](const std::string& s, bool (*dst)[kMaxRelays]) { if (s == "-") return; for (const auto& x : split(s, ',')) { int p, j; std::sscanf(x.c_str(), "%d:%d", &p, &j); if (j >= 0 && j < kMaxRelays && p >= 0 && p < st->K) dst[p][j] = true; } };
      pairs(ss.empty() ? "-" : ss[0], st->sentS); pairs(sr.empty() ? "-" : sr[0], st->sentR);
    } else if (kind == "PPSEL") {
      int rr0, rr1, ov, slot; std::string eq; int ps, tj, tp, e0, e1;
      is >> rr0 >> rr1 >> ov >> slot >> eq >> ps >> tj >> tp >> e0 >> e1;
      int rr[2] = {rr0, rr1};
      const Slot s = selectSlot(*st, rr, ov != 0, slot);
      CHECK(s.pS == ps && s.txJ == tj && s.txP == tp && rr[0] == e0 && rr[1] == e1, "PPSEL %d: S %d tx %d/%d rr %d,%d; atteso %d %d/%d %d,%d", id, s.pS, s.txJ, s.txP, rr[0], rr[1], ps, tj, tp, e0, e1);
    } else if (kind == "PPOWN") {
      std::string eq, own; is >> eq >> own;
      State t = *st;
      ownersDyn(t);
      const auto o = split(own, ',');
      for (int p = 0; p < st->K; p++) CHECK(t.owner[p] == std::atoi(o[p].c_str()), "PPOWN %d: blocco %d proprietario %d, atteso %s", id, p, t.owner[p], o[p].c_str());
    }
  }
  std::printf("firmware/v3 ping-pong, decisioni dello slot (pingpong.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
