// Prove del GRUPPO di ripetitori (src/mesh_group.h) contro il riferimento Python: tests/vettori/mesh.txt (tools/gen_vettori_firmware.py).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/mesh_group.h"

using namespace v3;
using namespace v3::mesh;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; if (g_fails < 12) { std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

static std::string hexs(const uint8_t* b, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
  return s;
}
static std::vector<uint8_t> unhex(const std::string& h) {
  std::vector<uint8_t> v;
  for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16)));
  return v;
}
static std::string orU(const char* s) { return *s ? s : "_"; }

// riassunto di un frame decodificato, con lo stesso formato di _mesh_summary del generatore
static std::string summary(const std::vector<uint8_t>& b) {
  if (b.size() < 3) return "-";
  char call[9];
  std::ostringstream o;
  if ((b[0] >> 4) == kVersion && (b[0] & 15) == kTBeacon) {
    if (!decodeBeacon(b.data(), b.size(), call)) return "-";
    return std::string("BEACON ") + orU(call);
  }
  Have h; Grafo g; Group gr;
  if (decodeHave(b.data(), b.size(), &h)) { o << "HAVE " << h.obj << " " << int(h.rev) << " " << h.base << " " << h.bitmap << " " << h.rssi << " " << h.snr << " " << int(h.lossPct); return o.str(); }
  if (decodeGrafo(b.data(), b.size(), &g)) { o << "GRAFO " << g.obj << " " << int(g.rev) << " " << int(g.n); for (int i = 0; i < g.n; i++) o << " " << int(g.e[i].pos) << ":" << g.e[i].rssi << ":" << g.e[i].snr; return o.str(); }
  if (decodeGroup(b.data(), b.size(), &gr)) {
    o << "GROUP " << gr.obj << " " << int(gr.code) << " " << int(gr.rung) << " " << gr.k << " " << int(gr.symbolSize) << " " << gr.seed << " " << gr.start << " " << int(gr.mode) << " " << int(gr.guard10) << " " << int(gr.rev) << " " << int(gr.n);
    for (int i = 0; i < gr.n; i++) o << " " << orU(gr.m[i].call) << ":" << int(gr.m[i].state) << ":" << int(gr.m[i].turn);
    return o.str();
  }
  return "-";
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "tests/vettori";
  std::ifstream f(dir + "/mesh.txt");
  CHECK(static_cast<bool>(f), "manca mesh.txt");
  std::string line;
  int counts[16] = {0};
  const char* names[] = {"CALL", "UNPACK", "FMIX", "SLOT", "OWNER", "MODE", "BEACON", "GROUP", "HAVE", "GRAFO", "DEC", "HPACK", "DECIDI", "LISTEN"};
  auto idx = [&](const std::string& k) { for (int i = 0; i < 14; i++) if (k == names[i]) return i; return 15; };
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind;
    is >> kind;
    counts[idx(kind)]++;
    if (kind == "CALL") {
      std::string c, want;
      is >> c >> want;
      uint8_t out[6];
      const bool ok = packCall(c == "_" ? "" : c.c_str(), out);
      CHECK(ok == (want != "-") && (!ok || hexs(out, 6) == want), "CALL %s", c.c_str());
    } else if (kind == "UNPACK") {
      std::string h, want;
      is >> h >> want;
      const std::vector<uint8_t> b = unhex(h);
      char out[9];
      const bool ok = unpackCall(b.data(), out);
      CHECK(ok == (want != "-") && (!ok || orU(out) == want), "UNPACK %s: %s contro %s", h.c_str(), ok ? out : "-", want.c_str());
    } else if (kind == "FMIX") {
      unsigned long long x, want;
      is >> x >> want;
      CHECK(fmix32(static_cast<uint32_t>(x)) == want, "FMIX %llu", x);
    } else if (kind == "SLOT") {
      std::string c;
      int rnd, n, want;
      is >> c >> rnd >> n >> want;
      CHECK(slotOf(c.c_str(), static_cast<uint8_t>(rnd), n) == want, "SLOT %s %d %d", c.c_str(), rnd, n);
    } else if (kind == "OWNER") {
      int na, p, want;
      is >> na >> p >> want;
      CHECK(pieceOwner(p, na) == want, "OWNER %d %d: %d contro %d", na, p, pieceOwner(p, na), want);
    } else if (kind == "MODE") {
      int na, cov, want;
      is >> na >> cov >> want;
      CHECK(chooseMode(na, cov != 0) == want, "MODE %d %d", na, cov);
    } else if (kind == "BEACON") {
      std::string c, hx;
      is >> c >> hx;
      uint8_t out[8];
      const size_t n = encBeacon(out, sizeof(out), c.c_str());
      CHECK(n == 7 && hexs(out, n) == hx, "BEACON %s", c.c_str());
    } else if (kind == "GROUP") {
      unsigned long long obj, start;
      int code, rung, k, sym, seed, mode, guard, rev, n;
      is >> obj >> code >> rung >> k >> sym >> seed >> start >> mode >> guard >> rev >> n;
      Member m[kMaxMembers];
      for (int i = 0; i < n; i++) {
        std::string tok;
        is >> tok;
        const size_t a = tok.find(':'), b = tok.rfind(':');
        const std::string c = tok.substr(0, a);
        strncpy(m[i].call, c.c_str(), 8); m[i].call[8] = 0;
        m[i].state = static_cast<uint8_t>(std::atoi(tok.substr(a + 1, b - a - 1).c_str())); m[i].turn = static_cast<uint8_t>(std::atoi(tok.substr(b + 1).c_str()));
      }
      std::string eq, hx;
      is >> eq >> hx;
      uint8_t out[256];
      const size_t len = encGroup(out, sizeof(out), static_cast<uint16_t>(obj), static_cast<uint8_t>(code), static_cast<uint8_t>(rung), static_cast<uint16_t>(k), static_cast<uint8_t>(sym), static_cast<uint16_t>(seed),
                                  static_cast<uint32_t>(start), m, n, static_cast<uint8_t>(mode), static_cast<uint32_t>(guard), static_cast<uint8_t>(rev));
      CHECK(len == 19 + 7 * static_cast<size_t>(n) && hexs(out, len) == hx, "GROUP: %s contro %s", hexs(out, len).c_str(), hx.c_str());
    } else if (kind == "HAVE") {
      Have h; unsigned long long bm; int obj, rev, base, rssi, snr, loss;
      is >> obj >> rev >> base >> bm >> rssi >> snr >> loss;
      std::string eq, hx;
      is >> eq >> hx;
      h.obj = static_cast<uint16_t>(obj); h.rev = static_cast<uint8_t>(rev); h.base = static_cast<uint16_t>(base); h.bitmap = bm; h.rssi = rssi; h.snr = snr; h.lossPct = static_cast<uint8_t>(loss);
      uint8_t out[32];
      const size_t len = encHave(out, sizeof(out), h);
      CHECK(len == 18 && hexs(out, len) == hx, "HAVE: %s contro %s", hexs(out, len).c_str(), hx.c_str());
    } else if (kind == "GRAFO") {
      int obj, rev, n;
      is >> obj >> rev >> n;
      GrafoEntry e[kMaxGrafo];
      for (int i = 0; i < n; i++) {
        std::string tok;
        is >> tok;
        const size_t a = tok.find(':'), b = tok.rfind(':');
        e[i].pos = static_cast<uint8_t>(std::atoi(tok.substr(0, a).c_str())); e[i].rssi = std::atoi(tok.substr(a + 1, b - a - 1).c_str()); e[i].snr = std::atoi(tok.substr(b + 1).c_str());
      }
      std::string eq, hx;
      is >> eq >> hx;
      uint8_t out[256];
      const size_t len = encGrafo(out, sizeof(out), static_cast<uint16_t>(obj), static_cast<uint8_t>(rev), e, n);
      CHECK(len == 4 + 3 * static_cast<size_t>(n) + 2 && hexs(out, len) == hx, "GRAFO n=%d", n);
    } else if (kind == "DEC") {
      std::string hx;
      is >> hx;
      std::string want;
      std::getline(is, want);
      if (!want.empty() && want[0] == ' ') want.erase(0, 1);
      const std::string got = summary(unhex(hx));
      CHECK(got == want, "DEC %s: C++ '%s', Python '%s'", hx.c_str(), got.c_str(), want.c_str());
    } else if (kind == "HPACK") {
      int nb; std::string held, mine, u1, u2;
      unsigned long long bm; int base;
      is >> nb >> held >> mine >> base >> bm >> u1 >> u2;
      bool h[128], mi[128], out[128];
      for (int b = 0; b < nb; b++) { h[b] = held[b] == '1'; mi[b] = mine[b] == '1'; }
      uint16_t pb; uint64_t pm;
      havePack(h, mi, nb, &pb, &pm);
      CHECK(pb == base && pm == bm, "HPACK: base %d mappa %llx contro %d %llx", pb, static_cast<unsigned long long>(pm), base, bm);
      haveUnpack(pb, pm, nb, mi, out);
      std::string s1; for (int b = 0; b < nb; b++) s1 += out[b] ? '1' : '0';
      haveUnpack(pb, pm, nb, nullptr, out);
      std::string s2; for (int b = 0; b < nb; b++) s2 += out[b] ? '1' : '0';
      CHECK(s1 == u1 && s2 == u2, "HPACK: ricostruzione");
    } else if (kind == "DECIDI") {
      int m, cq;
      std::string rs, edges;
      is >> m >> rs >> cq >> edges;
      ListenGraph g;
      g.m = m;
      if (edges != "_") {
        std::stringstream es(edges);
        std::string tok;
        while (std::getline(es, tok, ';')) {
          const size_t a = tok.find(':'), b = tok.find(':', a + 1);
          g.set(std::atoi(tok.substr(0, a).c_str()), std::atoi(tok.substr(a + 1, b - a - 1).c_str()), std::strtod(tok.substr(b + 1).c_str(), nullptr));
        }
      }
      int rungs[16], nr = 0;
      { std::stringstream rr(rs); std::string t; while (std::getline(rr, t, ',')) rungs[nr++] = std::atoi(t.c_str()); }
      std::string eq;
      is >> eq;
      int wrung, wmode, wreason, wcov;
      std::string wadm, wres, wgrp;
      is >> wrung >> wmode >> wreason >> wadm >> wres >> wgrp >> wcov;
      const Decision d = decide(g, rungs, nr, kChainMarginDb, cq != 0);
      auto join = [](const int* a, int n) { std::string s; for (int i = 0; i < n; i++) s += (i ? "," : "") + std::to_string(a[i]); return s.empty() ? std::string("_") : s; };
      std::string grp;
      for (int j = 0; j < 8; j++) grp += (j ? "," : "") + std::to_string(d.group[j]);
      const bool ok = d.rung == wrung && d.mode == wmode && static_cast<int>(d.reason) == wreason && join(d.admit, d.nAdmit) == wadm && join(d.reserve, d.nReserve) == wres && grp == wgrp && d.nCovered == wcov;
      CHECK(ok, "DECIDI m=%d: C++ R%d modo %d motivo %d ammessi %s gruppi %s coperti %d; Python R%d modo %d motivo %d ammessi %s gruppi %s coperti %d", m, d.rung, d.mode, int(d.reason),
            join(d.admit, d.nAdmit).c_str(), grp.c_str(), d.nCovered, wrung, wmode, wreason, wadm.c_str(), wgrp.c_str(), wcov);
    } else if (kind == "LISTEN") {
      int m; std::string s;
      is >> m >> s;
      CHECK(std::fabs(listenCostS(m) - std::strtod(s.c_str(), nullptr)) < 1e-9, "LISTEN %d", m);
    }
  }
  std::printf("  vettori: ");
  for (int i = 0; i < 14; i++) std::printf("%s %d  ", names[i], counts[i]);
  std::printf("\n");
  CHECK(counts[10] > 300 && counts[12] == 120 && counts[7] == 30, "numero di vettori letti (DEC %d, DECIDI %d, GROUP %d)", counts[10], counts[12], counts[7]);
  std::printf("firmware/v3 gruppo di ripetitori (mesh_group.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
