// Voce standard V3 (src/voice_std.h): pacchetti, copia del ripetitore, ricevitore di turni, ritardo di elezione, conflitti di frequenza, identificazione e memoria del vincitore contro il riferimento
// Python (tests/vettori/vocestandard.txt, tools/voce_standard.py).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/voice_std.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s.empty() ? "-" : s; }

static void vectors(const std::string& dir) {
  std::ifstream f(dir + "/vocestandard.txt");
  if (!f) { std::printf("manca vocestandard.txt\n"); g_fails++; return; }
  std::string line;
  int n[8] = {0};
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "SENC") {
      int seq, last, rel, rssi, snr, loss, heard; std::string call, pos, audio, eq, h;
      is >> seq >> call >> pos >> last >> rel >> rssi >> snr >> loss >> heard >> audio >> eq >> h;
      const auto p = unhex(pos), a = unhex(audio);
      vd::StartInfo si; std::snprintf(si.call, sizeof si.call, "%s", call.c_str()); memcpy(si.pos, p.data(), 7);
      si.rssi = static_cast<int8_t>(rssi); si.snr = static_cast<int8_t>(snr); si.lossPct = static_cast<uint8_t>(loss); si.heard = static_cast<uint8_t>(heard);
      uint8_t b[300];
      const size_t len = vs::enc(b, sizeof b, static_cast<uint8_t>(seq), a.data(), a.size(), &si, last, rel);
      CHECK(hex(b, len) == h, "SENC %s: %s", id.c_str(), hex(b, len).c_str());
      n[0]++;
    } else if (kind == "SREL") {
      std::string h, eq, want; is >> h >> eq >> want;
      const auto b = unhex(h);
      uint8_t out[300];
      const size_t len = vs::relayCopy(b.data(), b.size(), out, sizeof out);
      CHECK((len ? hex(out, len) : "-") == want, "SREL %s", id.c_str());
      n[1]++;
    } else if (kind == "SDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      vs::Frame fr;
      const bool got = vs::dec(b.data(), b.size(), &fr);
      CHECK(got == (ok != 0), "SDEC %s: ok %d atteso %d", id.c_str(), got, ok);
      if (got && ok) {
        int rel, st, la, seq, rssi, snr, loss, heard; std::string call, pos, payload; is >> rel >> st >> la >> seq >> call >> pos >> rssi >> snr >> loss >> heard >> payload;
        CHECK(fr.relayed == (rel != 0) && fr.v.start == (st != 0) && fr.v.last == (la != 0) && fr.v.seq == seq, "SDEC %s: flag", id.c_str());
        CHECK(hex(fr.v.audio, fr.v.audioLen) == payload, "SDEC %s: audio", id.c_str());
        if (st) CHECK(call == fr.v.si.call && hex(fr.v.si.pos, 7) == pos && fr.v.si.rssi == rssi && fr.v.si.snr == snr && fr.v.si.lossPct == loss && fr.v.si.heard == heard, "SDEC %s: START", id.c_str());
      }
      n[2]++;
    } else if (kind == "RX") {
      int cnt; is >> cnt;
      vs::TurnRx rx; std::string evs;
      for (int i = 0; i < cnt; i++) {
        double t; std::string h; is >> t >> h;
        const auto b = unhex(h);
        vs::Event ev[8];
        const int k = rx.feed(b.data(), b.size(), t, ev, 8);
        for (int j = 0; j < k; j++) {
          char tmp[64];
          const char* c = ev[j].call[0] ? ev[j].call : "-";
          switch (ev[j].type) {
            case vs::EvType::Turn: std::snprintf(tmp, sizeof tmp, "T:%s", c); break;
            case vs::EvType::Audio: std::snprintf(tmp, sizeof tmp, "A:%d:%d", ev[j].seq, ev[j].len); break;
            case vs::EvType::Dup: std::snprintf(tmp, sizeof tmp, "D:%d", ev[j].seq); break;
            default: std::snprintf(tmp, sizeof tmp, "F:%s:%d", c, ev[j].lost); break;
          }
          if (!evs.empty()) evs += ",";
          evs += tmp;
        }
      }
      std::string eq, want; is >> eq >> want;
      CHECK((evs.empty() ? "-" : evs) == want, "RX %s:\n  C++  %s\n  atteso %s", id.c_str(), evs.c_str(), want.c_str());
      n[3]++;
    } else if (kind == "DELAY") {
      std::string eq; double want; is >> eq >> want;
      CHECK(std::fabs(vs::electionDelayS(std::atof(id.c_str())) - want) < 1e-12, "DELAY %s", id.c_str());
      n[4]++;
    } else if (kind == "CONF") {
      long mine; int cnt; is >> mine >> cnt;
      std::vector<vs::NodoSeen> seen(cnt);
      for (int i = 0; i < cnt; i++) { std::string c; is >> c >> seen[i].freqHz >> seen[i].t; std::snprintf(seen[i].call, 10, "%s", c.c_str()); }
      if (cnt == 0) { std::string dash; is >> dash; }
      std::string eq, want; is >> eq >> want;
      char out[16][10];
      const int k = vs::conflicts(mine, seen.data(), cnt, 10000.0, out, 16);
      std::string got;
      for (int i = 0; i < k; i++) { if (i) got += ","; got += out[i]; }
      CHECK((got.empty() ? "-" : got) == want, "CONF %s: %s atteso %s", id.c_str(), got.c_str(), want.c_str());
      n[5]++;
    } else if (kind == "MEM") {
      std::string me; int steps; is >> me >> steps;
      vs::Memory mem(me.c_str()); std::string got;
      for (int i = 0; i < steps; i++) {
        std::string call, sep; double mio, now; int no, inc;
        is >> call >> mio >> no;
        vs::Candidate c[8];
        for (int j = 0; j < no; j++) { std::string nm; is >> nm >> c[j].margin; std::snprintf(c[j].node, 10, "%s", nm.c_str()); }
        is >> now >> inc;
        got += mem.shouldRelay(call.c_str(), mio, c, no, now, inc != 0) ? '1' : '0';
        if (i + 1 < steps) is >> sep;
      }
      std::string eq, want; is >> eq >> want;
      CHECK(got == want, "MEM %s: %s atteso %s", id.c_str(), got.c_str(), want.c_str());
      n[6]++;
    } else if (kind == "ID") {
      int ops; is >> ops;
      vs::Identification idn; std::string got;
      for (int i = 0; i < ops; i++) {
        std::string op; double t; is >> op >> t;
        if (op == "T") { idn.turnEnded(t); got += '-'; }
        else if (op == "F") { idn.done(t); got += '-'; }
        else got += idn.due(t) ? '1' : '0';
      }
      std::string eq, want; is >> eq >> want;
      CHECK(got == want, "ID %s: %s atteso %s", id.c_str(), got.c_str(), want.c_str());
      n[7]++;
    }
  }
  CHECK(n[0] > 40 && n[1] > 40 && n[2] > 200 && n[3] == 80 && n[4] == 45 && n[5] == 60 && n[6] == 40 && n[7] == 40, "vettori letti: %d %d %d %d %d %d %d %d", n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7]);
}

int main(int argc, char** argv) {
  vectors(argc > 1 ? argv[1] : "tests/vettori");
  // senza memoria dinamica e con limiti noti
  CHECK(sizeof(vs::TurnRx) < 400, "TurnRx occupa %zu byte", sizeof(vs::TurnRx));
  CHECK(vs::kTurnMaxPackets == static_cast<int>(30.0 / vs::kPacketS), "turno massimo 62 pacchetti");
  std::printf("firmware/v3 voce standard V3 (voice_std.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
