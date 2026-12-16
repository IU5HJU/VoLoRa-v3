// OTA da indirizzo (src/ota_fetch.h): build.json, scaricamento a pezzi sull'appoggio, controllo dello SHA-256 dichiarato, rifiuti. Server finto, nessuna rete.
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

#include "../lib/voicecore/sha256.cpp"
#include "../src/ota_fetch.h"

using namespace v3::ota;
using namespace v3::otafetch;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
typedef std::vector<uint8_t> Bytes;

struct RamStorage : Storage {
  Bytes m; uint64_t cap = 4ull * 1024 * 1024; bool failWrite = false;
  bool write(uint64_t off, const uint8_t* d, size_t n) override { if (failWrite || off + n > cap) return false; if (m.size() < off + n) m.resize(off + n); std::memcpy(m.data() + off, d, n); return true; }
  size_t read(uint64_t off, uint8_t* buf, size_t n) override { if (off >= m.size()) return 0; const size_t k = std::min<size_t>(n, m.size() - off); std::memcpy(buf, m.data() + off, k); return k; }
  uint64_t capacity() const override { return cap; }
};

static Bytes makeImage(size_t len, uint16_t version, uint8_t role = kRoleNode, uint8_t* shaOut = nullptr) {
  Bytes p(len); uint32_t x = 12345u + version; for (auto& b : p) { x = x * 1664525u + 1013904223u; b = static_cast<uint8_t>(x >> 24); }
  p[0] = kEspImageMagic;
  Header h; h.board = kBoardT3V161; h.role = role; h.version = version; h.length = static_cast<uint32_t>(len); h.crc = crc32Update(0, p.data(), len);
  std::snprintf(h.tag, sizeof h.tag, "abc1234");
  Sha256Stream s; s.update(p.data(), len); s.final(h.sha); if (shaOut) std::memcpy(shaOut, h.sha, 32);
  uint8_t hb[kHeaderBytes]; buildHeader(hb, h, nullptr, 0);
  Bytes out(hb, hb + kHeaderBytes); out.insert(out.end(), p.begin(), p.end()); return out;
}
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }

struct FakeHttp : HttpGet {
  std::string buildJson; Bytes image; int code = 200; bool refuse = false; int chunk = 700; int stall = 0; size_t cut = 0;  // cut: smette di mandare dopo tanti byte
  std::string last; std::string why = ""; const char* errorText() const override { return why.c_str(); } const Bytes* cur = nullptr; Bytes jsonBytes; size_t pos = 0; int tick = 0;
  bool open(const char* url) override {
    last = url; if (refuse) return false; pos = 0;
    if (last.size() >= 10 && last.compare(last.size() - 10, 10, "build.json") == 0) { jsonBytes.assign(buildJson.begin(), buildJson.end()); cur = &jsonBytes; }
    else cur = &image;
    return true;
  }
  int status() const override { return code; }
  int read(uint8_t* buf, size_t n) override {
    const size_t lim = cut && cur == &image ? std::min(cut, cur->size()) : cur->size();
    if (pos >= lim) return -1;
    if (stall && (++tick % stall) == 0) return 0;
    const size_t k = std::min<size_t>({n, (size_t)chunk, lim - pos}); std::memcpy(buf, cur->data() + pos, k); pos += k; return (int)k;
  }
  void close() override {}
};

static std::string jsonFor(uint32_t build, const uint8_t* sha, size_t size) {
  char b[300]; std::snprintf(b, sizeof b, "{\"build\":%u,\"tag\":\"abc1234\",\"env\":\"nodo_t3\",\"size\":%zu,\"sha256\":\"%s\"}", build, size, hex(sha, 32).c_str()); return b;
}
static Policy pol(uint16_t running) { Policy p; p.board = kBoardT3V161; p.role = kRoleNode; p.running = running; p.requireSigned = false; return p; }
static const char* BASE = "https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/";

static void testUrlJson() {
  char u[kUrlMax];
  CHECK(joinUrl(BASE, "build.json", u, sizeof u) && std::string(u) == std::string(BASE) + "build.json", "unione con barra");
  CHECK(joinUrl("https://x.it/a", "n", u, sizeof u) && std::string(u) == "https://x.it/a/n", "aggiunge la barra");
  CHECK(!joinUrl("ftp://x.it/", "n", u, sizeof u), "solo http/https");
  CHECK(!joinUrl("https://x.it/a b/", "n", u, sizeof u), "spazi rifiutati");
  CHECK(!joinUrl("https://x.it/\"", "n", u, sizeof u), "virgolette rifiutate");
  CHECK(!joinUrl("https://", "n", u, sizeof u) && !joinUrl(nullptr, "n", u, sizeof u), "base vuota");
  uint8_t sha[32]; for (int i = 0; i < 32; i++) sha[i] = (uint8_t)(i * 7);
  const BuildInfo b = parseBuildJson(jsonFor(530, sha, 1000).c_str());
  CHECK(b.ok && b.build == 530 && b.size == 1000 && std::string(b.tag) == "abc1234" && std::string(b.sha) == hex(sha, 32), "build.json letto");
  CHECK(!parseBuildJson("{\"build\":5}").ok, "senza sha256");
  CHECK(!parseBuildJson("{\"build\":5,\"sha256\":\"12\"}").ok, "sha256 corto");
  CHECK(!parseBuildJson(("{\"build\":0,\"sha256\":\"" + std::string(64, 'a') + "\"}").c_str()).ok, "build 0");
  CHECK(!parseBuildJson(("{\"build\":70000,\"sha256\":\"" + std::string(64, 'a') + "\"}").c_str()).ok, "build oltre 16 bit");
  CHECK(!parseBuildJson("non json").ok, "testo qualunque");
}

static void testSearch() {
  FakeHttp h; uint8_t sha[32] = {1}; char msg[128];
  h.buildJson = jsonFor(530, sha, 100);
  BuildInfo b = search(h, BASE, 518, msg, sizeof msg);
  CHECK(b.ok && b.build == 530 && std::string(msg).find("530") != std::string::npos && std::string(msg).find("518") != std::string::npos, "disponibile: %s", msg);
  b = search(h, BASE, 530, msg, sizeof msg);
  CHECK(b.ok && std::string(msg).find("aggiornato") != std::string::npos, "gia' aggiornato: %s", msg);
  h.code = 404; b = search(h, BASE, 518, msg, sizeof msg);
  CHECK(!b.ok && std::string(msg).find("404") != std::string::npos, "404: %s", msg);
  h.code = 200; h.refuse = true; b = search(h, BASE, 518, msg, sizeof msg);
  CHECK(!b.ok && std::string(msg).find("collegarmi") != std::string::npos, "non risponde: %s", msg);
  h.why = "connection refused (-1), heap libero 98000, blocco 61000"; b = search(h, BASE, 518, msg, sizeof msg);
  CHECK(!b.ok && std::string(msg).find("collegarmi") != std::string::npos && std::string(msg).find("heap libero 98000") != std::string::npos, "il motivo del collegamento fallito arriva nel messaggio: %s", msg);
  h.why = ""; h.refuse = false; b = search(h, "ftp://x/", 518, msg, sizeof msg);
  CHECK(!b.ok && std::string(msg).find("non valido") != std::string::npos, "indirizzo storto: %s", msg);
  h.buildJson = "pagina html"; b = search(h, BASE, 518, msg, sizeof msg);
  CHECK(!b.ok && std::string(msg).find("build.json") != std::string::npos, "json storto: %s", msg);
}

static Download::State run(Download& d, int maxTicks = 100000) { Download::State s = d.state(); for (int i = 0; i < maxTicks && s == Download::State::Running; i++) s = d.tick(); return s; }

static void testDownload() {
  uint8_t sha[32]; char msg[128];
  { // percorso felice, con pause della rete
    FakeHttp h; h.image = makeImage(100000 + 77, 530, kRoleNode, sha); h.buildJson = jsonFor(530, sha, 100077); h.stall = 5;
    RamStorage ram; Stage st(ram, pol(518)); const BuildInfo b = search(h, BASE, 518, msg, sizeof msg);
    Download d; CHECK(d.begin(h, BASE, b, st, msg, sizeof msg), "begin: %s", msg);
    CHECK(h.last == std::string(BASE) + "nodo.vl3f", "indirizzo del file: %s", h.last.c_str());
    CHECK(run(d) == Download::State::Done, "scaricato: %s", msg);
    CHECK(st.stagedValid() && st.stagedVersion() == 530 && ram.m == h.image, "appoggio uguale alla busta");
  }
  { // sha diverso da build.json
    FakeHttp h; h.image = makeImage(5000, 530, kRoleNode, sha); uint8_t other[32] = {9}; h.buildJson = jsonFor(530, other, 5000);
    RamStorage ram; Stage st(ram, pol(518)); const BuildInfo b = search(h, BASE, 518, msg, sizeof msg);
    Download d; d.begin(h, BASE, b, st, msg, sizeof msg);
    CHECK(run(d) == Download::State::Failed && std::string(msg).find("non corrisponde") != std::string::npos && !st.stagedValid(), "sha diverso: %s", msg);
  }
  { // versione non piu' nuova
    FakeHttp h; h.image = makeImage(5000, 500, kRoleNode, sha); h.buildJson = jsonFor(500, sha, 5000);
    RamStorage ram; Stage st(ram, pol(518)); BuildInfo b = parseBuildJson(h.buildJson.c_str());
    Download d; d.begin(h, BASE, b, st, msg, sizeof msg);
    CHECK(run(d) == Download::State::Failed && std::string(msg).find("piu' nuova") != std::string::npos, "non piu' nuova: %s", msg);
    CHECK(ram.m.size() <= 256, "rifiutato al primo pezzo: scritti %zu byte", ram.m.size());
  }
  { // firmware di una mobile
    FakeHttp h; h.image = makeImage(5000, 530, kRoleMobile, sha); h.buildJson = jsonFor(530, sha, 5000);
    RamStorage ram; Stage st(ram, pol(518)); BuildInfo b = parseBuildJson(h.buildJson.c_str());
    Download d; d.begin(h, BASE, b, st, msg, sizeof msg);
    CHECK(run(d) == Download::State::Failed && std::string(msg).find("ruolo") != std::string::npos, "ruolo: %s", msg);
  }
  { // il file si interrompe a meta'
    FakeHttp h; h.image = makeImage(20000, 530, kRoleNode, sha); h.buildJson = jsonFor(530, sha, 20000); h.cut = 9000;
    RamStorage ram; Stage st(ram, pol(518)); BuildInfo b = parseBuildJson(h.buildJson.c_str());
    Download d; d.begin(h, BASE, b, st, msg, sizeof msg);
    CHECK(run(d) == Download::State::Failed && std::string(msg).find("incompleto") != std::string::npos && !st.stagedValid(), "interrotto: %s", msg);
  }
  { // 404 sul file, SD che fallisce, senza cerca prima, annullo
    FakeHttp h; h.image = makeImage(20000, 530, kRoleNode, sha); h.buildJson = jsonFor(530, sha, 20000); BuildInfo b = parseBuildJson(h.buildJson.c_str());
    RamStorage ram; Stage st(ram, pol(518)); Download d;
    h.code = 404; CHECK(!d.begin(h, BASE, b, st, msg, sizeof msg) && std::string(msg).find("404") != std::string::npos, "404 sul file: %s", msg);
    h.code = 200; ram.failWrite = true; d.begin(h, BASE, b, st, msg, sizeof msg);
    CHECK(run(d) == Download::State::Failed && std::string(msg).find("SD") != std::string::npos, "SD guasta: %s", msg);
    BuildInfo none; ram.failWrite = false; CHECK(!d.begin(h, BASE, none, st, msg, sizeof msg) && std::string(msg).find("cerca") != std::string::npos, "senza cerca: %s", msg);
    d.begin(h, BASE, b, st, msg, sizeof msg); d.tick(300); d.abort();
    CHECK(d.state() == Download::State::Failed && std::string(msg).find("annullato") != std::string::npos, "annullato: %s", msg);
  }
  { // un secondo scaricamento riparte da capo e riesce anche dopo un rifiuto
    FakeHttp h; h.image = makeImage(8000, 540, kRoleNode, sha); h.buildJson = jsonFor(540, sha, 8000); h.cut = 3000;
    RamStorage ram; Stage st(ram, pol(518)); BuildInfo b = parseBuildJson(h.buildJson.c_str()); Download d;
    d.begin(h, BASE, b, st, msg, sizeof msg); CHECK(run(d) == Download::State::Failed, "prima volta interrotto");
    h.cut = 0; d.begin(h, BASE, b, st, msg, sizeof msg); CHECK(run(d) == Download::State::Done && st.stagedValid(), "seconda volta: %s", msg);
  }
}

int main() {
  testUrlJson(); testSearch(); testDownload();
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
