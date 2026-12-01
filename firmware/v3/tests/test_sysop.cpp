// Il nodo che esegue i comandi SYSOP V3 (src/sysop.h) contro il riferimento Python: tests/vettori/sysop.txt (frame firmati, mutati, di altri nominativi, testi da remoto), piu' SHA-256 e HMAC.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/sysop.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }

int main(int argc, char** argv) {
  // SHA-256 e HMAC con i vettori noti (FIPS 180 e RFC 4231)
  { sysop::Sha256 s; s.update(reinterpret_cast<const uint8_t*>("abc"), 3); uint8_t d[32]; s.final(d);
    CHECK(hex(d, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 di abc"); }
  { uint8_t key[20]; memset(key, 0x0b, 20); uint8_t d[32]; sysop::hmacSha256(key, 20, reinterpret_cast<const uint8_t*>("Hi There"), 8, d);
    CHECK(hex(d, 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "HMAC-SHA256 RFC 4231 caso 1"); }
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/sysop.txt");
  if (!f) { std::printf("manca sysop.txt\n"); return 1; }
  uint8_t key[16]; for (int i = 0; i < 16; i++) key[i] = static_cast<uint8_t>(i);
  std::unique_ptr<sysop::Node> node;
  std::string line;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "SYSNEW") node.reset(new sysop::Node(key, "IU5HJU", "IZ5NODO"));
    else if (kind == "SYSRX") {
      double now; std::string h, eq, resp; is >> now >> h >> eq >> resp;
      const auto fr = unhex(h);
      uint8_t out[64];
      const size_t n = node->handle(fr.data(), fr.size(), now, out, sizeof out);
      CHECK((n ? hex(out, n) : "-") == resp, "SYSRX %s a %.0f s: risposta %s, attesa %s", id.c_str(), now, n ? hex(out, n).c_str() : "-", resp.c_str());
    } else if (kind == "SYSST") {
      double now; std::string eq, ident, texts; int off, pw, lk, wt, fc, rg; uint32_t fq;
      is >> now >> eq >> off >> pw >> lk >> wt >> fc >> fq >> rg >> ident >> texts;
      CHECK(node->txOff() == (off != 0) && node->power() == pw && node->lockV2() == (lk != 0) && node->waitMin() == wt && node->force() == fc && node->freqKhz() == fq && node->rung() == rg, "SYSST %s: stato", id.c_str());
      const auto idv = unhex(ident);
      CHECK(std::string(node->ident()) == std::string(idv.begin(), idv.end()), "SYSST %s: testo di identificazione", id.c_str());
      std::stringstream ts(texts); std::string t; int i = 1;
      while (std::getline(ts, t, ',') && i <= 5) { const auto v = unhex(t); CHECK(std::string(node->text(i)) == std::string(v.begin(), v.end()), "SYSST %s: testo %d", id.c_str(), i); i++; }
    }
  }
  std::printf("firmware/v3 comandi SYSOP V3 (sysop.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
