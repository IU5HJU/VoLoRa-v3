// I frame MSG (14/15) e MSG_ACK (14/16) e la validita' del testo UTF-8 (src/mesh_group.h) contro il riferimento Python: tests/vettori/msgframe.txt (tools/frame_mesh.py enc_msg / enc_msg_ack).
// STUDIO del 22/12/2026 (docs/messaggi-testo-v3.md): solo il formato, niente radio.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/mesh_group.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }
static uint8_t rungOf(const std::string& r) { return r == "R5" ? mesh::kMsgRungR5 : r == "R10" ? mesh::kMsgRungR10 : mesh::kMsgRungR11; }
static std::string rungName(uint8_t r) { return r == 0 ? "R5" : r == 1 ? "R10" : "R11"; }

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/msgframe.txt");
  if (!f) { std::printf("manca msgframe.txt\n"); return 1; }
  std::string line;
  int nenc = 0, ndec = 0, nack = 0, nval = 0;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "MSGVAL") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto t = unhex(h);
      CHECK(mesh::isValidMsgText(t.data(), t.size()) == (ok != 0), "MSGVAL %s (%s)", id.c_str(), h.c_str());
      nval++;
    } else if (kind == "MSGENC") {
      std::string frm, to, pos, ident, ack, rung, via, mc, text, eq, h; is >> frm >> to >> pos >> ident >> ack >> rung >> via >> mc >> text >> eq >> h;
      const auto p = unhex(pos), t = unhex(text);
      uint8_t b[256];
      const size_t n = mesh::encMsg(b, sizeof b, frm.c_str(), to.c_str(), p.data(), static_cast<uint8_t>(std::atoi(ident.c_str())), t.data(), t.size(), std::atoi(ack.c_str()) != 0, rungOf(rung), via == "-" ? nullptr : via.c_str(), std::atoi(mc.c_str()) != 0);
      if (h == "-") CHECK(n == 0, "MSGENC %s: doveva essere rifiutato", id.c_str());
      else CHECK(hex(b, n) == h, "MSGENC %s: %s", id.c_str(), hex(b, n).c_str());
      nenc++;
    } else if (kind == "MSGDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      mesh::Msg m;
      const bool got = mesh::decodeMsg(b.data(), b.size(), &m);
      CHECK(got == (ok != 0), "MSGDEC %s: decodifica %d, attesa %d", id.c_str(), got, ok);
      if (ok && got) {
        std::string frm, to, ident, ack, rung, via, mc, text; is >> frm >> to >> ident >> ack >> rung >> via >> mc >> text;
        const auto tx = unhex(text);
        CHECK(frm == m.frm && to == m.to && std::atoi(ident.c_str()) == m.ident && (std::atoi(ack.c_str()) != 0) == m.ack && rung == rungName(m.rung) && (via == "-" ? !m.hasVia : (m.hasVia && via == m.via)) && (std::atoi(mc.c_str()) != 0) == m.meshcom && std::string(reinterpret_cast<const char*>(m.text), m.len) == std::string(tx.begin(), tx.end()), "MSGDEC %s: campi", id.c_str());
      }
      ndec++;
    } else if (kind == "ACKENC") {
      std::string frm, to, ident, heard, rssi, snr, eq, h; is >> frm >> to >> ident >> heard >> rssi >> snr >> eq >> h;
      uint8_t b[32];
      const size_t n = mesh::encMsgAck(b, sizeof b, frm.c_str(), to.c_str(), static_cast<uint8_t>(std::atoi(ident.c_str())), static_cast<uint8_t>(std::atoi(heard.c_str())), static_cast<int8_t>(std::atoi(rssi.c_str())), static_cast<int8_t>(std::atoi(snr.c_str())));
      CHECK(hex(b, n) == h, "ACKENC %s: %s", id.c_str(), hex(b, n).c_str());
      nack++;
    } else if (kind == "ACKDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      mesh::MsgAck a;
      const bool got = mesh::decodeMsgAck(b.data(), b.size(), &a);
      CHECK(got == (ok != 0), "ACKDEC %s: decodifica %d, attesa %d", id.c_str(), got, ok);
      if (ok && got) {
        std::string frm, to; int ident, heard, rssi, snr; is >> frm >> to >> ident >> heard >> rssi >> snr;
        CHECK(frm == a.frm && to == a.to && ident == a.ident && heard == a.heard && rssi == a.rssi && snr == a.snr, "ACKDEC %s: campi", id.c_str());
      }
      nack++;
    }
  }
  CHECK(nval >= 100 && nenc >= 100 && ndec >= 300 && nack >= 150, "pochi vettori letti (%d %d %d %d)", nval, nenc, ndec, nack);
  std::printf("firmware/v3 messaggi (mesh_group.h: MSG 14/15 e MSG_ACK 14/16, testo UTF-8): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
