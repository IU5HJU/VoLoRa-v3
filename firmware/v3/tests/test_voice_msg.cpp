// Messaggio vocale come oggetto V3 (src/voice_msg.h) contro il riferimento Python: tests/vettori/voce.txt.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/mesh_group.h"
#include "../src/voice_msg.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/voce.txt");
  if (!f) { std::printf("manca voce.txt\n"); return 1; }
  std::string line;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "VCENC") {
      int n, size; std::string eq, head, tail, crc; is >> n >> eq >> size >> head >> tail >> crc;
      std::vector<uint8_t> obj(static_cast<size_t>(voice::nPieces(n)) * voice::kPiece, 0);
      voice::writeHeader(obj.data(), n);
      const int i = std::atoi(id.c_str());
      for (int j = 0; j < n; j++) for (int k = 0; k < 8; k++) obj[voice::kPiece + static_cast<size_t>(j) * 8 + k] = static_cast<uint8_t>((j * 13 + k + i) & 255);
      CHECK(static_cast<int>(obj.size()) == size, "VCENC %s: dimensione %zu, attesa %d", id.c_str(), obj.size(), size);
      CHECK(hex(obj.data(), 32 < obj.size() ? 32 : obj.size()) == head && hex(obj.data() + obj.size() - 16, 16) == tail, "VCENC %s: byte", id.c_str());
      char c[12]; std::snprintf(c, sizeof c, "%08x", mesh::crc32(obj.data(), obj.size()));
      CHECK(crc == c, "VCENC %s: CRC", id.c_str());
    } else if (kind == "VCPLAY") {
      std::string head, bits, eq, nf; int play; is >> head >> bits >> eq >> nf >> play;
      const auto h = unhex(head);
      int n = 0;
      const bool ok = voice::parseHeader(h.data(), h.size(), &n);
      CHECK(ok == (nf != "-") && (!ok || n == std::atoi(nf.c_str())), "VCPLAY %s: intestazione", id.c_str());
      std::vector<char> hv(bits.begin(), bits.end());
      bool have[8200]; for (size_t i = 0; i < hv.size() && i < 8200; i++) have[i] = hv[i] == '1';
      CHECK(voice::playableFrames(h.data(), have, static_cast<int>(hv.size())) == play, "VCPLAY %s: frame ascoltabili", id.c_str());
    }
  }
  CHECK(voice::durationMs(8190) == 163800 && voice::nPieces(8190) == 4096, "limite 163,8 s e 4096 pezzi");
  std::printf("firmware/v3 messaggio vocale come oggetto (voice_msg.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
