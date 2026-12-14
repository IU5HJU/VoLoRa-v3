// CQ di gruppo completo in C++ (mittente + ricevitori a slot) sul mondo a N stazioni: tests/sim_world_n.h. Solo PC: nulla provato su schede.
#include <cstdio>
#include <string>
#include <vector>

#include "sim_world_n.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Out { std::vector<bool> alive; bool ok = false; int have = 0, n = 0, members = 0; double time = 0; FailKind fail = FAIL_NONE; std::vector<bool> got; std::string retry[2]; int nRetry = 0; };

// levels[i]: livello del mittente ascoltato dal ricevitore i (dBm)
static Out run(const std::vector<double>& levels, uint64_t seed, int size = 3000, double captureDb = 6.0, double dropAt = -1, int dropWho = -1, int autoDest = 0) {
  const int nr = static_cast<int>(levels.size());
  WorldN w(seed, nr + 1); w.captureDb = captureDb;
  static const char* calls[] = {"IK5XYZ", "IZ5FSN", "IW5ABC", "IK5DEF", "IU5GHI", "IZ5JKL", "IW5MNO", "IK5PQR"};
  std::vector<MemStore> stores(nr + 1);
  const uint8_t me[] = {'I', 'U', '5', 'H', 'J', 'U'};
  std::vector<Station*> sts;
  sts.push_back(new Station(me, 6, false, false, &w.radio[0], &stores[0], kWindowFrames, true));
  for (int i = 0; i < nr; i++) sts.push_back(new Station(reinterpret_cast<const uint8_t*>(calls[i]), 6, false, false, &w.radio[i + 1], &stores[i + 1], kWindowFrames, true));
  for (int i = 0; i <= nr; i++) w.st[i] = sts[i];
  for (int i = 0; i < nr; i++) w.link(0, i + 1, levels[i]);
  std::mt19937_64 orng(seed + 7);
  std::vector<uint8_t> obj(size);
  for (auto& x : obj) x = static_cast<uint8_t>(orng() & 255);
  const int np = (size + kPiece - 1) / kPiece;
  const uint16_t ends[3] = {static_cast<uint16_t>(np / 3 ? np / 3 : 1), static_cast<uint16_t>(2 * np / 3 > 1 ? 2 * np / 3 : 2), static_cast<uint16_t>(np)};
  if (autoDest) {                                                           // 14/12/2026: come dal firmware, solo il destinatario «CQ» (o vuoto): la Station accende da sola il CQ di gruppo
    MemSource src(obj.data(), obj.size());
    const uint8_t cq[] = {'C', 'Q'};
    sts[0]->startSend(&src, obj.size(), ends, 3, 900.0, static_cast<uint16_t>(100 + seed), img::kProbeCount, 2, nullptr, autoDest == 1 ? cq : nullptr, autoDest == 1 ? 2 : 0, nullptr, 0, false);
    w.run(4 * 3600.0, [&]() { return sts[0]->sendFinished(); });
    Out o; o.time = w.t; o.fail = sts[0]->sendFailure(); o.ok = sts[0]->sendOk(); o.n = nr;
    Sender* sx = sts[0]->sender(); o.members = sx ? sx->groupSize() : 0;
    for (int i = 0; i < nr; i++) { const bool g = sts[i + 1]->receiver().hasDone() && sts[i + 1]->receiver().doneOk() && stores[i + 1].joined(size) == obj; o.got.push_back(g); if (g) o.have++; }
    for (Station* p : sts) delete p;
    return o;
  }
  sts[0]->startSend(obj.data(), obj.size(), ends, 3, 900.0, static_cast<uint16_t>(100 + seed));
  sts[0]->sender()->setGroup(8);
  w.run(4 * 3600.0, [&]() { if (dropAt >= 0 && w.t >= dropAt) w.link(0, dropWho + 1, -200.0); return sts[0]->sendFinished(); });
  Out o;
  o.time = w.t; o.fail = sts[0]->sendFailure(); o.ok = sts[0]->sendOk(); o.n = nr;
  Sender* s = sts[0]->sender();
  o.members = s ? s->groupSize() : 0;
  for (int i = 0; i < nr; i++) {
    const bool g = sts[i + 1]->receiver().hasDone() && sts[i + 1]->receiver().doneOk() && stores[i + 1].joined(size) == obj;
    o.got.push_back(g); if (g) o.have++;
  }
  if (s) for (int i = 0; i < s->groupSize(); i++) o.alive.push_back(s->memberAlive(i));
  if (s) { char r[2][kMaxCall + 1]; o.nRetry = s->retryTargets(r); for (int j = 0; j < o.nRetry; j++) o.retry[j] = r[j]; }
  for (Station* p : sts) delete p;
  return o;
}

int main() {
  // CQ diretto dal firmware (destinatario «CQ», senza setGroup a mano): con 2 e 3 ricevitori in zona entrano tutti nella stessa sessione
  for (int mode = 1; mode <= 1; mode++) {
    for (int nr = 2; nr <= 3; nr++) {
      int allOk = 0, total = 0;
      for (int seed = 1; seed <= 4; seed++) { const Out o = run(std::vector<double>(nr, -100.0), seed, 3000, 6.0, -1, -1, mode); total++; if (o.ok && o.have == nr && o.members == nr) allOk++; }
      CHECK(allOk >= 3, "CQ diretto (destinatario %s), %d ricevitori: %d prove su %d con tutti nel gruppo e l'oggetto intero", mode == 1 ? "CQ" : "vuoto", nr, allOk, total);
    }
  }
  // alla pari, tutti forti: devono avere l'oggetto intero
  for (int nr = 1; nr <= 4; nr++) {
    int allOk = 0, total = 0;
    for (int seed = 1; seed <= 4; seed++) {
      const Out o = run(std::vector<double>(nr, -100.0), seed);
      total++;
      if (o.ok && o.have == nr) allOk++;
      else std::printf("  (%d ricevitori, seme %d: ok=%d serviti %d/%d fallimento %d membri %d)\n", nr, seed, o.ok, o.have, nr, o.fail, o.members);
    }
    CHECK(allOk >= 3, "%d ricevitori alla pari a -100 dBm: %d prove su %d complete", nr, allOk, total);
  }
  // uno molto piu' debole: il gruppo non lo aspetta (o scende di gradino); chi e' dentro ha l'oggetto, e il ritentativo indica il debole
  // uno debole: o resta dentro (gradino piu' lento, tutti serviti) o resta fuori e il ritentativo lo indica; mai nessun fallimento del gruppo
  for (double wk : {-128.0, -133.0}) for (int seed = 1; seed <= 4; seed++) {
    const Out o = run({-100.0, -100.0, -100.0, wk}, seed);
    CHECK(o.ok, "debole %.0f dBm seme %d: il gruppo non finisce (fallimento %d)", wk, seed, o.fail);
    CHECK(o.got[0] && o.got[1] && o.got[2], "debole %.0f dBm seme %d: i tre forti hanno l'oggetto", wk, seed);
    if (o.members == 4) CHECK(o.got[3], "debole %.0f dBm seme %d: dentro il gruppo ma senza oggetto", wk, seed);
    else { CHECK(o.members == 3, "debole %.0f dBm seme %d: membri %d", wk, seed, o.members); CHECK(o.nRetry >= 1 && o.retry[0] == "IK5DEF", "debole %.0f dBm seme %d: il ritentativo deve indicare il debole", wk, seed); }
  }
  // un partecipante sparisce a meta' trasferimento: dopo 3 finestre senza STATUS esce, gli altri finiscono
  for (int seed = 1; seed <= 3; seed++) {
    const Out o = run({-100.0, -100.0, -100.0}, seed, 6000, 6.0, 70.0, 2);
    CHECK(o.ok, "sparizione seme %d: il gruppo non finisce (fallimento %d)", seed, o.fail);
    CHECK(o.got[0] && o.got[1], "sparizione seme %d: gli altri due hanno l'oggetto", seed);
    CHECK(o.alive.size() == 3 && !o.alive[2], "sparizione seme %d: il partecipante sparito deve risultare uscito", seed);
    CHECK(o.nRetry >= 1 && o.retry[0] == "IW5ABC", "sparizione seme %d: ritentativo sul sparito (%s)", seed, o.retry[0].c_str());
  }
  std::printf("firmware/v3 CQ di gruppo completo: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
