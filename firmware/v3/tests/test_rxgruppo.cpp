// Il ricevitore con l'invio indirizzato e il CQ di gruppo (opzioni 5, 6 e 7) contro il riferimento Python: tests/vettori/rxgruppo.txt (tools/gen_vettori_firmware.py).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/img_proto.h"

using namespace v3;
using namespace v3::img;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; if (g_fails < 12) { std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

struct NullStore : Store {
  void reset(uint16_t) override {}
  void put(uint16_t, const uint8_t*, size_t) override {}
  size_t get(uint16_t, uint8_t*) override { return 0; }
};

static std::vector<uint8_t> unhex(const std::string& h) {
  std::vector<uint8_t> v;
  for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16)));
  return v;
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "tests/vettori";
  std::ifstream f(dir + "/rxgruppo.txt");
  CHECK(static_cast<bool>(f), "manca rxgruppo.txt");
  std::string line;
  NullStore store;
  std::unique_ptr<Receiver> rx;
  int steps = 0;
  double t = 0;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind;
    is >> kind;
    if (kind == "RXNEW") {
      int id, accept;
      std::string call, maxb;
      is >> id >> call >> accept >> maxb;
      rx.reset(new Receiver(reinterpret_cast<const uint8_t*>(call.c_str()), call.size(), false, false, 16, true, &store));
      rx->setAccepting(accept != 0, maxb == "-" ? 0xFFFFFFFFu : static_cast<uint32_t>(std::atoi(maxb.c_str())));
      t = 0;
    } else if (kind == "RXSTEP") {
      int id, rung;
      std::string hx, eq, rt, sl;
      is >> id >> rung >> hx >> eq >> rt >> sl;
      const std::vector<uint8_t> b = unhex(hx);
      Msg m;
      CHECK(decode(b.data(), b.size(), &m), "frame non decodificabile (scenario %d)", id);
      const Reply r = rx->onFrame(m, -100.0, 5.0, t, rung, false);
      t += 1.0;
      const std::string gotType = r.frame ? std::to_string(r.frame[0] & 15) : "-";
      const int slot = rx->replySlot();
      const std::string gotSlot = slot >= 0 ? std::to_string(slot) : "-";
      steps++;
      CHECK(gotType == rt && gotSlot == sl, "scenario %d: frame di tipo %d: C++ risposta %s slot %s, Python %s slot %s", id, m.type, gotType.c_str(), gotSlot.c_str(), rt.c_str(), sl.c_str());
    }
  }
  CHECK(steps > 800, "passi letti (%d)", steps);
  std::printf("  passi verificati: %d\n", steps);
  std::printf("firmware/v3 ricevitore CQ di gruppo e invio indirizzato: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
