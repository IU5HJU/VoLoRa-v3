// Decisioni del mittente del CQ di gruppo (src/group_tx.h) contro il riferimento Python: tests/vettori/gruppotx.txt (tools/gen_vettori_firmware.py).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/group_tx.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/gruppotx.txt");
  if (!f) { std::printf("manca gruppotx.txt\n"); return 1; }
  std::string line;
  GroupAcks acks;
  int curK = 1;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind; int id; is >> kind >> id;
    if (kind == "WSPLIT") {
      int n; is >> n;
      double lv[kGroupMax]; for (int i = 0; i < n; i++) is >> lv[i];
      std::string a; int na; is >> a >> na;
      int al[16]; for (int i = 0; i < na; i++) is >> al[i];
      std::string eq, mask; int chosen; is >> eq >> chosen >> mask;
      bool in[kGroupMax];
      const int c = weightedSplit(lv, n, true, al, na, in);
      CHECK(c == chosen, "WSPLIT %d: gradino %d, atteso %d", id, c, chosen);
      for (int i = 0; i < n; i++) CHECK(in[i] == (mask[i] == '1'), "WSPLIT %d: stazione %d dentro=%d, atteso %c", id, i, in[i], mask[i]);
    } else if (kind == "MNEW") {
      int np, n, k; std::string alive; is >> np >> n >> k >> alive;
      acks.reset(np, n); curK = k;
      for (int i = 0; i < n; i++) acks.setAlive(i, alive[i] == '1');
    } else if (kind == "MSTEP") {
      std::string tok;
      while (is >> tok && tok != "=") {
        int slot, base; unsigned long long bm;
        std::sscanf(tok.c_str(), "%d:%d:%llx", &slot, &base, &bm);
        acks.onStatus(slot, static_cast<uint16_t>(base), bm, curK);
      }
      int eb; std::string ebm; is >> eb >> ebm;
      uint16_t b; uint64_t bm; acks.merged(curK, &b, &bm);
      char hx[20]; std::snprintf(hx, sizeof hx, "%016llx", static_cast<unsigned long long>(bm));
      CHECK(b == eb && ebm == hx, "MSTEP %d: base %u mappa %s, attese %d %s", id, b, hx, eb, ebm.c_str());
    } else if (kind == "RETRY") {
      int n; is >> n;
      double lv[2 * kGroupMax]; bool has[2 * kGroupMax];
      std::string t;
      for (int i = 0; i < n; i++) {
        is >> t; const size_t c = t.find(':');
        const std::string v = t.substr(c + 1);
        has[i] = v != "-"; lv[i] = has[i] ? std::atof(v.c_str()) : 0.0;
      }
      if (n == 0) is >> t;                      // "-" segnaposto
      std::string eq; is >> eq;
      std::vector<int> want; std::string w;
      while (is >> w) if (w != "-") want.push_back(std::atoi(w.c_str()));
      int out[2];
      const int m = retryTargets(lv, has, n, out);
      CHECK(m == static_cast<int>(want.size()), "RETRY %d: %d bersagli, attesi %zu", id, m, want.size());
      for (int i = 0; i < m && i < static_cast<int>(want.size()); i++) CHECK(out[i] == want[i], "RETRY %d: bersaglio %d = %d, atteso %d", id, i, out[i], want[i]);
    }
  }
  std::printf("firmware/v3 decisioni del mittente di gruppo (group_tx.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
