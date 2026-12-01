// Il frame TESTO, i testi predeterminati e lo scarto della seconda copia (src/texts.h, mesh_group.h) contro il riferimento Python: tests/vettori/testoframe.txt.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/texts.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/testoframe.txt");
  if (!f) { std::printf("manca testoframe.txt\n"); return 1; }
  std::string line;
  PresetTexts pr;
  TextDedupe dd;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "TXVAL") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto t = unhex(h);
      CHECK(mesh::isValidText(reinterpret_cast<const char*>(t.data()), t.size()) == (ok != 0), "TXVAL %s", id.c_str());
    } else if (kind == "TXENC") {
      std::string call, pos, ident, text, eq, h; is >> call >> pos >> ident >> text >> eq >> h;
      const auto p = unhex(pos), t = unhex(text);
      uint8_t b[200];
      const size_t n = mesh::encTesto(b, sizeof b, call.c_str(), p.data(), static_cast<uint8_t>(std::atoi(ident.c_str())), reinterpret_cast<const char*>(t.data()), t.size());
      CHECK(hex(b, n) == h, "TXENC %s: %s", id.c_str(), hex(b, n).c_str());
    } else if (kind == "TXDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      mesh::Testo t;
      const bool got = mesh::decodeTesto(b.data(), b.size(), &t);
      CHECK(got == (ok != 0), "TXDEC %s: decodifica %d, attesa %d", id.c_str(), got, ok);
      if (ok && got) { int ident; std::string text; is >> ident >> text; const auto tx = unhex(text); CHECK(t.ident == ident && std::string(t.text) == std::string(tx.begin(), tx.end()), "TXDEC %s: campi", id.c_str()); }
    } else if (kind == "PRNEW") {
      pr = PresetTexts();
    } else if (kind == "PRSET") {
      int n, ok, cnt; std::string txt, eq, got; is >> n >> txt >> eq >> ok >> cnt >> got;
      const auto t = unhex(txt);
      CHECK(pr.set(n, reinterpret_cast<const char*>(t.data()), t.size()) == (ok != 0), "PRSET %s: accettato", id.c_str());
      CHECK(pr.count() == cnt, "PRSET %s: conteggio %d, atteso %d", id.c_str(), pr.count(), cnt);
      const auto g = unhex(got);
      CHECK(std::string(pr.get(n)) == std::string(g.begin(), g.end()), "PRSET %s: testo", id.c_str());
    } else if (kind == "DDNEW") {
      dd = TextDedupe();
    } else if (kind == "DDSEEN") {
      std::string call; int ident, cp; double now; std::string eq; is >> call >> ident >> now >> eq >> cp;
      CHECK(dd.isCopy(call.c_str(), static_cast<uint8_t>(ident), now) == (cp != 0), "DDSEEN %s: copia", id.c_str());
    }
  }
  std::printf("firmware/v3 testi predeterminati (texts.h, TESTO 14/12): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
