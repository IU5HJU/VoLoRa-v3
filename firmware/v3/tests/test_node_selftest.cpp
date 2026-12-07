// L'autotest del nodo (src/node_selftest.h) con una SD finta: tutti i controlli devono passare e nessun file deve restare.
#include <cstdio>
#include <set>

#include "../src/node_selftest.h"
#include "testing.h"

static std::set<uint16_t> files;
static void makeObj(uint16_t id, uint32_t) { files.insert(id); }
static bool objExists(uint16_t id) { return files.count(id) != 0; }
static void removeObj(uint16_t id) { files.erase(id); }
static uint64_t sdFree() { return 100ull << 20; }
static uint64_t sdTotal() { return 200ull << 20; }
static int nok = 0, nbad = 0;
static void logf(bool ok, const char* m) { if (ok) nok++; else { nbad++; std::printf("FALLITO: %s\n", m); } }

int main() {
  v3::node::SelfTestEnv env{makeObj, objExists, removeObj, sdFree, sdTotal, logf};
  int total = 0;
  const int bad = v3::node::runSelfTest(env, &total);
  CHECK(bad == 0 && nbad == 0 && "tutti i controlli dell'autotest passano");
  CHECK(total >= 13 && nok == total && "l'autotest ha eseguito tutti i controlli");
  CHECK(files.empty() && "l'autotest non lascia file sulla SD");
  TEST_MAIN_END();
}
