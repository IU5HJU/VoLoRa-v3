// BEACON con l'ora e regola di adozione/propagazione (src/beacon_time.h, mesh_group.h) contro il riferimento Python: tests/vettori/beacon.txt.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/beacon_time.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }

int main(int argc, char** argv) {
  std::ifstream f(std::string(argc > 1 ? argv[1] : "tests/vettori") + "/beacon.txt");
  if (!f) { std::printf("manca beacon.txt\n"); return 1; }
  std::string line;
  UtcClock clk;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind; int id; is >> kind >> id;
    if (kind == "BCNENC") {
      std::string call, u, sg, hp, eq, h; is >> call >> u >> sg >> hp >> eq >> h;
      uint8_t b[32]; size_t n;
      if (u == "-") n = mesh::encBeacon(b, sizeof b, call.c_str());
      else n = mesh::encBeaconTime(b, sizeof b, call.c_str(), std::strtoull(u.c_str(), nullptr, 10), static_cast<uint16_t>(std::atoi(sg.c_str())), static_cast<uint8_t>(std::atoi(hp.c_str())));
      CHECK(hex(b, n) == h, "BCNENC %d: %s, atteso %s", id, hex(b, n).c_str(), h.c_str());
      mesh::BeaconTime t;
      CHECK(mesh::decodeBeaconTime(b, n, &t) && t.hasTime == (u != "-") && (u == "-" || (t.utcMs == std::strtoull(u.c_str(), nullptr, 10) && t.sigmaMs == std::atoi(sg.c_str()) && t.hops == std::atoi(hp.c_str()))), "BCNENC %d: decodifica", id);
    } else if (kind == "BCNWIN") {
      std::string call, u, sg, hp, wi, wl, eq, h; is >> call >> u >> sg >> hp >> wi >> wl >> eq >> h;
      uint8_t b[32];
      const size_t n = mesh::encBeaconWindow(b, sizeof b, call.c_str(), std::strtoull(u.c_str(), nullptr, 10), static_cast<uint16_t>(std::atoi(sg.c_str())), static_cast<uint8_t>(std::atoi(hp.c_str())), static_cast<uint8_t>(std::atoi(wi.c_str())), static_cast<uint8_t>(std::atoi(wl.c_str())));
      CHECK(n == 18 && hex(b, n) == h, "BCNWIN %d: %s, atteso %s", id, hex(b, n).c_str(), h.c_str());
      mesh::BeaconTime t;
      CHECK(mesh::decodeBeaconTime(b, n, &t) && t.hasTime && t.hasWindow && t.winIn == std::atoi(wi.c_str()) && t.winLen == std::atoi(wl.c_str()) && t.utcMs == std::strtoull(u.c_str(), nullptr, 10) && t.hops == std::atoi(hp.c_str()), "BCNWIN %d: decodifica", id);
      CHECK(!mesh::decodeBeaconTime(b, 17, &t) && !mesh::decodeBeaconTime(b, 19, &t), "BCNWIN %d: 17 e 19 byte si scartano", id);
    } else if (kind == "CLKNEW") {
      clk = UtcClock();
    } else if (kind == "CLKSET") {
      int src, hp, ad; uint64_t utc; uint32_t sg, now; std::string eq;
      is >> src >> utc >> sg >> now >> hp >> eq >> ad;
      CHECK(clk.set(utc, static_cast<ClockSource>(src), sg, now, static_cast<uint8_t>(hp)) == (ad != 0), "CLKSET %d: adozione", id);
    } else if (kind == "CLKBCN") {
      std::string h, eq; double air; uint32_t now; int ad;
      is >> h >> air >> now >> eq >> ad;
      const auto b = unhex(h);
      mesh::BeaconTime t;
      CHECK(mesh::decodeBeaconTime(b.data(), b.size(), &t), "CLKBCN %d: decodifica", id);
      CHECK(onBeaconTime(clk, t, air, now) == (ad != 0), "CLKBCN %d: adozione", id);
    } else if (kind == "CLKTX") {
      uint32_t now; std::string eq; is >> now >> eq;
      uint64_t u; uint16_t sg; uint8_t hp;
      const bool ok = beaconTimeToSend(clk, now, &u, &sg, &hp);
      if (eq == "=") {
        std::string a; is >> a;
        if (a == "-") CHECK(!ok, "CLKTX %d: non deve mandare l'ora", id);
        else { uint64_t eu = std::strtoull(a.c_str(), nullptr, 10); int es, eh; is >> es >> eh; CHECK(ok && u == eu && sg == es && hp == eh, "CLKTX %d: %llu %u %u, atteso %llu %d %d", id, (unsigned long long)u, sg, hp, (unsigned long long)eu, es, eh); }
      }
    } else if (kind == "CLKPROBE") {
      uint32_t now; std::string eq; int valid; uint64_t u; uint32_t sg; int hp;
      is >> now >> eq >> valid >> u >> sg >> hp;
      CHECK(clk.valid() == (valid != 0), "CLKPROBE %d: valido", id);
      if (valid) CHECK(clk.utcMs(now) == u && clk.sigmaMs(now) == sg && clk.hops() == hp, "CLKPROBE %d: utc %llu sigma %u salti %u; atteso %llu %u %d", id, (unsigned long long)clk.utcMs(now), clk.sigmaMs(now), clk.hops(), (unsigned long long)u, sg, hp);
    }
  }
  std::printf("firmware/v3 ora dai BEACON (beacon_time.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
