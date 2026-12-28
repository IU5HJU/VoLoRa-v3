// Prova del PONTE COLLEGATO AL MEZZO (src/live_bridge.h) sul PC: un telefono finto (buffer, E_PULL servite con ritardo BLE) -> LiveBridge + Station A -> canale radio con perdite
// -> Station B + LiveBridge -> un secondo telefono finto. Si controlla che l'oggetto arrivi identico da telefono a telefono e che i casi limite (errori, caduta del collegamento,
// annullo, telefono sparito, destinatario senza telefono) si comportino come da specifica (docs/ble-telefono.md).
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "../src/live_bridge.h"
#include "../src/msg_engine.h"
#include "../src/position.h"
#include "sim_world.h"

using namespace v3::ble;
namespace bd = v3::ble::detail;

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// il telefono: tiene l'oggetto, risponde alle E_PULL con il ritardo del BLE, registra gli eventi
struct Phone : LiveSink {
  World* w = nullptr;
  LiveBridge* br = nullptr;
  std::vector<uint8_t> obj;
  uint16_t objId = 0;
  bool connected = true;
  int epoch = 0;
  double latency = 0.10, chunkGap = 0.015;
  size_t chunk = 100;
  int pulls = 0, done = -1, beginOk = 0, progress = 0, rxEvents = 0;
  int diagWhy = -1, diagLayers = -1, diagRung = -1, diagPct = -1, diagSecs = -1; uint32_t diagBytes = 0;
  std::vector<std::string> logs;
  void log(const char* l) override { logs.push_back(l); }
  std::vector<int> errs;
  std::vector<std::vector<uint8_t>> retries;     // E_RETRY ricevuti (CQ di gruppo: stazioni da ritentare)
  std::vector<std::vector<uint8_t>> clocks;      // E_CLOCK ricevuti
  std::vector<std::vector<uint8_t>> objPhones;   // E_OBJ_PHONE (il telefono del destinatario ha salvato l'oggetto, 25/12/2026)
  std::vector<std::vector<uint8_t>> heardEv;     // E_HEARD (stazioni sentite, 25/12/2026)
  std::vector<std::vector<uint8_t>> postx;       // E_POSTX (posizioni realmente trasmesse, 25/12/2026)
  std::vector<std::vector<uint8_t>> rxstates;    // E_RXSTATE (stato della ricezione, 24/12/2026)
  std::vector<std::vector<uint8_t>> radios;      // E_RADIO ricevuti (stato voce/dati)
  std::vector<std::vector<uint8_t>> msgIds, msgStates, msgRx;   // E_MSG_ID, E_MSG_STATE ed E_MSG_RX (messaggi di testo della chat, 22/12/2026)
  std::vector<std::vector<uint8_t>> texts, rxTexts;   // E_TEXT (risposte ai comandi dei testi) ed E_TEXT_RX (testi arrivati dalla radio)
  std::vector<uint8_t> rx;
  uint16_t rxObj = 0; uint8_t rxKind = 0; uint32_t rxSize = 0, rxCrc = 0; std::string rxFrom, rxDest; bool rxHasDest = false;

  void evt(const uint8_t* d, size_t n) override {
    if (d[0] == E_RETRY) retries.emplace_back(d, d + n);
    if (d[0] == E_RXSTATE) rxstates.emplace_back(d, d + n);
    if (d[0] == E_POSTX) postx.emplace_back(d, d + n);
    if (d[0] == E_HEARD) heardEv.emplace_back(d, d + n);
    if (d[0] == E_OBJ_PHONE) objPhones.emplace_back(d, d + n);
    if (d[0] == E_PULL) {
      pulls++;
      if (!connected) return;
      const uint32_t off = bd::rd(d + 3, 3), len = bd::rd(d + 6, 2);
      const int ep = epoch;
      size_t sent = 0;
      for (int i = 0; sent < len; i++) {
        const size_t m = std::min<size_t>(chunk, len - sent);
        const uint32_t o = off + static_cast<uint32_t>(sent);
        w->schedule(latency + i * chunkGap, [this, ep, o, m] {
          if (!connected || ep != epoch || o + m > obj.size()) return;
          std::vector<uint8_t> f(5 + m);
          bd::wr(f.data(), objId, 2); bd::wr(f.data() + 2, o, 3);
          memcpy(f.data() + 5, obj.data() + o, m);
          br->onData(f.data(), f.size());
        });
        sent += m;
      }
    } else if (d[0] == E_TEXT) texts.emplace_back(d, d + n);
    else if (d[0] == E_TEXT_RX) rxTexts.emplace_back(d, d + n);
    else if (d[0] == E_MSG_ID) msgIds.emplace_back(d, d + n);
    else if (d[0] == E_MSG_STATE) msgStates.emplace_back(d, d + n);
    else if (d[0] == E_MSG_RX) msgRx.emplace_back(d, d + n);
    else if (d[0] == E_BEGIN_OK) beginOk++;
    else if (d[0] == E_DONE) done = d[3];
    else if (d[0] == E_ERR) errs.push_back(d[3]);
    else if (d[0] == E_PROGRESS) progress++;
    else if (d[0] == E_CLOCK) clocks.emplace_back(d, d + n);
    else if (d[0] == E_RADIO) radios.emplace_back(d, d + n);
    else if (d[0] == E_DIAG && n == 12) { diagWhy = d[3]; diagLayers = d[4]; diagBytes = bd::rd(d + 5, 3); diagRung = d[8]; diagPct = d[9]; diagSecs = static_cast<int>(bd::rd(d + 10, 2)); }
    else if (d[0] == E_RX) {
      rxEvents++;
      rxObj = static_cast<uint16_t>(bd::rd(d + 1, 2)); rxKind = d[3]; rxSize = bd::rd(d + 4, 3); rxCrc = bd::rd(d + 7, 4);
      rxFrom.assign(reinterpret_cast<const char*>(d + 12), d[11]);
      if (n >= static_cast<size_t>(13 + d[11])) { rxHasDest = true; rxDest.assign(reinterpret_cast<const char*>(d + 13 + d[11]), d[12 + d[11]]); }
      rx.assign(rxSize, 0);
    }
    (void)n;
  }
  size_t rxChunkSize = 48;                                                 // dimensione dei pezzi verso il telefono (MTU)
  size_t chunkMax() override { return rxChunkSize; }
  int chunkFail = 0, chunkLose = 0, chunksIn = 0; std::vector<char> got;       // prove della consegna al telefono: notifiche rifiutate (la scheda riprova) e notifiche perse in silenzio (il telefono chiede C_RX_FROM)
  bool rxChunk(uint16_t o, uint32_t off, const uint8_t* d, size_t n) override {
    if (chunkFail > 0) { chunkFail--; return false; }
    if (chunkLose > 0) { chunkLose--; return true; }
    if (o == rxObj && off + n <= rx.size()) {
      memcpy(rx.data() + off, d, n);
      if (got.size() != rx.size()) got.assign(rx.size(), 0);
      for (size_t i = 0; i < n; i++) got[off + i] = 1;
      chunksIn++;
      size_t k = 0; while (k < got.size() && got[k]) k++;
      if (k == got.size() && autoAck) { const uint8_t a[3] = {C_RX_ACK, static_cast<uint8_t>(o >> 8), static_cast<uint8_t>(o & 255)}; br->onCommand(a, 3); }
    }
    return true;
  }
  bool autoAck = true;
  size_t firstMissing() const { size_t k = 0; while (k < got.size() && got[k]) k++; return k; }
  void drop() { connected = false; epoch++; br->onDisconnect(); }
  void back() { connected = true; br->onConnect(); }
};

static std::vector<uint8_t> encBegin(uint16_t obj, uint8_t kind, const std::vector<uint8_t>& data, const std::vector<uint32_t>& ends, const char* dest = "IK5XYZ", const char* name = "", const char* via = nullptr, bool radioOnly = false) {
  std::vector<uint8_t> b;
  b.push_back(C_BEGIN);
  uint8_t t[4];
  bd::wr(t, obj, 2); b.insert(b.end(), t, t + 2);
  b.push_back(kind);
  bd::wr(t, static_cast<uint32_t>(data.size()), 3); b.insert(b.end(), t, t + 3);
  bd::wr(t, v3::img::crc32(data.data(), data.size()), 4); b.insert(b.end(), t, t + 4);
  b.push_back(0); b.push_back(0); b.push_back(0); b.push_back(0);            // larghezza, altezza
  b.push_back(static_cast<uint8_t>(ends.size()));
  for (uint32_t e : ends) { bd::wr(t, e, 3); b.insert(b.end(), t, t + 3); }
  b.push_back(static_cast<uint8_t>(strlen(dest))); b.insert(b.end(), dest, dest + strlen(dest));
  b.push_back(static_cast<uint8_t>(strlen(name))); b.insert(b.end(), name, name + strlen(name));
  if (via) { b.push_back(static_cast<uint8_t>(strlen(via))); b.insert(b.end(), via, via + strlen(via)); if (radioOnly) b.push_back(1); }      // campo VIA facoltativo (06/12/2026)
  return b;
}
static std::vector<uint8_t> cmd3(uint8_t c, uint16_t obj) { return {c, static_cast<uint8_t>(obj >> 8), static_cast<uint8_t>(obj & 255)}; }
static std::vector<uint8_t> randomBytes(size_t n, uint64_t seed) { std::mt19937_64 r(seed); std::vector<uint8_t> v(n); for (auto& x : v) x = static_cast<uint8_t>(r() & 255); return v; }

static std::function<bool()> g_cond;
static bool condStop(World&) { return g_cond(); }

struct Rig {
  World w;
  MemStore sA, sB;
  Phone pA, pB;
  Station a, b;
  LiveBridge brA, brB;
  static const uint8_t* callA() { static const uint8_t c[] = {'I', 'U', '5', 'H', 'J', 'U'}; return c; }
  static const uint8_t* callB() { static const uint8_t c[] = {'I', 'K', '5', 'X', 'Y', 'Z'}; return c; }
  Rig(uint64_t seed, double prx, const char* chipA = "SX1278", const char* chipB = "SX1278", uint32_t rxMaxB = 32768)
      : w(seed, ChannelParams{prx, 0, 0, 1, "costante"}),
        a(callA(), 6, std::string(chipA) == "SX1262", false, &w.radio[0], &sA, kWindowFrames, true, 0),
        b(callB(), 6, std::string(chipB) == "SX1262", false, &w.radio[1], &sB, kWindowFrames, true, 0),
        brA(&pA, &a, "IU5HJU", std::string(chipA) == "SX1262", rungMask(std::string(chipA) == "SX1262", false), &sA, 32768),
        brB(&pB, &b, "IK5XYZ", std::string(chipB) == "SX1262", rungMask(std::string(chipB) == "SX1262", false), &sB, rxMaxB) {
    w.st[0] = &a; w.st[1] = &b;
    pA.w = pB.w = &w; pA.br = &brA; pB.br = &brB;
    w.tickHook = [this](double t) { brA.poll(t); brB.poll(t); };
    w.wakeHook = [](double t) { return t + 0.05; };
  }
  void position(LiveBridge& br) { const uint8_t p[] = {C_POSITION, 0, 'J', 'N', '5', '3', 'a', 'b'}; br.onCommand(p, sizeof(p)); }
  void send(uint16_t id, uint8_t kind, const std::vector<uint8_t>& data, const std::vector<uint32_t>& ends, const char* dest = "IK5XYZ", const char* via = nullptr) {
    pA.obj = data; pA.objId = id;
    const std::vector<uint8_t> b = encBegin(id, kind, data, ends, dest, "", via);
    brA.onCommand(b.data(), b.size());
  }
  void runUntilDone(double maxT = 3 * 3600.0) { g_cond = [this] { return pA.done >= 0; }; w.run(maxT, condStop); }
  // aspetta che il telefono B (o A) abbia ricevuto tutto l'oggetto passato dalla scheda
  void settleB(double cap = 300) { const double end = w.t + cap; g_cond = [this, end] { return w.t >= end || (pB.rxEvents > 0 && !brB.rxBusy()); }; w.run(end + 1, condStop); }
  void settleA(double cap = 300) { const double end = w.t + cap; g_cond = [this, end] { return w.t >= end || (pA.rxEvents > 0 && !brA.rxBusy()); }; w.run(end + 1, condStop); }
  void runFor(double sec) { const double end = w.t + sec; g_cond = [this, end] { return w.t >= end || pA.done >= 0; }; w.run(end + 1, condStop); }
};

static void checkDelivered(const char* name, Rig& r, const std::vector<uint8_t>& obj, uint8_t kind, bool expectFull = true) {
  CHECK(r.pA.done == DONE_DELIVERED, "%s: il mittente deve avere E_DONE consegnato (ha %d)", name, r.pA.done);
  CHECK(r.pB.rxEvents == 1, "%s: il destinatario riceve un solo E_RX (%d)", name, r.pB.rxEvents);
  CHECK(r.pB.rxFrom == "IU5HJU", "%s: E_RX porta il nominativo del mittente ('%s')", name, r.pB.rxFrom.c_str());
  CHECK(r.pB.rxHasDest && r.pB.rxDest == "IK5XYZ", "%s: E_RX porta in coda il destinatario dell'OFFER ('%s')", name, r.pB.rxDest.c_str());
  CHECK(r.pB.rxKind == kind, "%s: tipo %d invece di %d", name, r.pB.rxKind, kind);
  if (expectFull) {
    CHECK(r.pB.rxSize == obj.size(), "%s: dimensione %u invece di %zu", name, r.pB.rxSize, obj.size());
    CHECK(r.pB.rx == obj, "%s: l'oggetto al telefono B non e' identico all'originale", name);
  }
  CHECK(v3::img::crc32(r.pB.rx.data(), r.pB.rx.size()) == r.pB.rxCrc, "%s: il CRC di E_RX non torna con i byte passati al telefono", name);
  CHECK(!r.brA.stats().crcMismatch, "%s: il CRC dei blocchi del telefono non torna con quello di BEGIN", name);
  CHECK(r.brA.held() <= kLiveBlocks * kBlock, "%s: la scheda tiene piu' di %d blocchi", name, kLiveBlocks);
  CHECK(r.b.receiver().offerHasPos() && memcmp(r.b.receiver().offerPos(), "\0JN53ab", 7) == 0, "%s: l'OFFER porta la posizione del mittente", name);
}

int main() {
  // 1. testo corto, collegamento buono (le righe di registro della consegna al telefono: 23/12/2026)
  {
    Rig r(1, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(200, 11);
    r.send(7, kKindText, obj, {200});
    CHECK(r.pA.beginOk == 1, "BEGIN_OK atteso (%d)", r.pA.beginOk);
    r.runUntilDone();
    std::printf("testo 200 B       -100 dBm: E_DONE %d dopo %.1f s, E_RX %d, pull %d\n", r.pA.done, r.w.t, r.pB.rxEvents, r.pA.pulls);
    r.settleB();
    checkDelivered("testo", r, obj, kKindText);
    CHECK(r.pA.diagWhy == 0 && r.pA.diagLayers == 1 && r.pA.diagBytes == 200 && r.pA.diagPct == 100, "E_DIAG consegnato: motivo 0, 1 livello, 200 byte, 100%% (%d %d %u %d)", r.pA.diagWhy, r.pA.diagLayers, r.pA.diagBytes, r.pA.diagPct);
    { bool off = false, pass = false; for (const auto& l : r.pB.logs) { if (l.find("offerto al telefono (E_RX)") == 0) off = true; if (l.find("passati al telefono obj") == 0 && l.find("200 byte") != std::string::npos) pass = true; }
      CHECK(off && pass, "il registro della ricevente dice «offerto al telefono» e «passati al telefono 200 byte»"); }
    CHECK(r.pA.logs.size() == 2 && r.pA.logs[0].find("inizio invio") == 0 && r.pA.logs[1].find("fine invio") == 0, "il registro ha l'inizio e la fine dell'invio");
  }
  // 2. immagine a tre livelli (fine dei livelli allineata a 16 byte), canale mediocre
  {
    Rig r(2, -118.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(20000, 22);
    r.send(8, kKindImage, obj, {6672, 13344, 20000});
    r.runUntilDone();
    r.settleB();
    std::printf("immagine 20000 B  -118 dBm: E_DONE %d dopo %.0f s, pull %d (di nuovo %u), blocchi in cache al massimo %d, progressi %d\n", r.pA.done, r.w.t, r.pA.pulls, r.brA.stats().repulls, kLiveBlocks, r.pA.progress);
    checkDelivered("immagine", r, obj, kKindImage);
    CHECK(r.pA.pulls >= 20, "immagine: servono almeno 20 blocchi dal telefono (%d)", r.pA.pulls);
    CHECK(r.pA.progress >= 1, "immagine: almeno un E_PROGRESS");
  }
  // 3. errori di BEGIN
  {
    Rig r(3, -100.0);
    const std::vector<uint8_t> obj = randomBytes(100, 33);
    r.send(1, kKindText, obj, {100});                            // senza posizione
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_NO_POSITION, "senza posizione: ERR_NO_POSITION");
    r.position(r.brA);
    r.send(2, 9, obj, {100});
    CHECK(r.pA.errs.size() == 2 && r.pA.errs[1] == ERR_BAD_KIND, "tipo sconosciuto: ERR_BAD_KIND");
    r.send(3, kKindFile, randomBytes(70000, 5), {70000});
    CHECK(r.pA.errs.size() == 3 && r.pA.errs[2] == ERR_TOO_BIG, "oltre 64 kB: ERR_TOO_BIG");
    r.send(4, kKindText, randomBytes(1025, 6), {1025});
    CHECK(r.pA.errs.size() == 4 && r.pA.errs[3] == ERR_TOO_BIG, "testo oltre 1 kB: ERR_TOO_BIG");
    r.send(5, kKindText, obj, {100});
    CHECK(r.pA.beginOk == 1, "un BEGIN valido dopo gli errori parte");
    const std::vector<uint8_t> b2 = encBegin(6, kKindText, obj, {100});
    r.brA.onCommand(b2.data(), b2.size());
    CHECK(r.pA.errs.size() == 5 && r.pA.errs[4] == ERR_BUSY, "un secondo oggetto mentre uno e' in corso: ERR_BUSY");
    const uint8_t bad[] = {C_HELLO, 1};
    (void)bad;
  }
  // 4. la connessione BLE cade a meta' e torna: RESUME, i blocchi persi si richiedono di nuovo, l'oggetto arriva identico
  {
    Rig r(4, -105.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(15000, 44);
    r.send(9, kKindFile, obj, {15000});
    r.runFor(8);
    CHECK(r.pA.done < 0, "caduta: a 8 s l'invio e' ancora in corso");
    r.pA.drop();
    r.runFor(6);                                                 // la scheda aspetta il blocco che non arriva
    r.pA.back();
    const std::vector<uint8_t> rs = cmd3(C_RESUME, 9);
    r.brA.onCommand(rs.data(), rs.size());
    r.runUntilDone();
    r.settleB();
    std::printf("caduta BLE 6 s    -105 dBm: E_DONE %d dopo %.0f s, pull %d, richiesti di nuovo %u, attesa massima di un blocco %u ms\n", r.pA.done, r.w.t, r.pA.pulls, r.brA.stats().repulls, r.brA.stats().maxStallMs);
    checkDelivered("caduta", r, obj, kKindFile);
  }
  // 5. annullo
  {
    Rig r(5, -105.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(15000, 55);
    r.send(10, kKindFile, obj, {15000});
    r.runFor(10);
    const std::vector<uint8_t> c = cmd3(C_CANCEL, 10);
    r.brA.onCommand(c.data(), c.size());
    CHECK(r.pA.done == DONE_CANCELLED, "annullo: E_DONE annullato (%d)", r.pA.done);
    CHECK(r.pA.diagWhy == kDiagCancelled, "annullo: E_DIAG 101 (%d)", r.pA.diagWhy);
    CHECK(!r.a.sending(), "annullo: la stazione non trasmette piu'");
    const std::vector<uint8_t> o2 = randomBytes(300, 56);
    r.pA.done = -1;
    r.send(11, kKindText, o2, {300});                            // si puo' mandare altro subito
    CHECK(r.pA.beginOk == 2, "dopo l'annullo un nuovo oggetto parte");
    const std::vector<uint8_t> c2 = cmd3(C_CANCEL, 99);
    r.brA.onCommand(c2.data(), c2.size());
    CHECK(!r.pA.errs.empty() && r.pA.errs.back() == ERR_UNKNOWN_OBJ, "annullo di un oggetto sconosciuto: ERR_UNKNOWN_OBJ");
  }
  // 6. il telefono sparisce: dopo 60 s senza byte l'invio si chiude fallito
  {
    Rig r(6, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(8000, 66);
    r.send(12, kKindFile, obj, {8000});
    r.runFor(4);
    r.pA.drop();
    r.runUntilDone(600);
    std::printf("telefono sparito: E_DONE %d dopo %.0f s\n", r.pA.done, r.w.t);
    CHECK(r.pA.done == -1 || r.pA.done == DONE_FAILED, "telefono sparito: l'esito non puo' essere consegnato (%d)", r.pA.done);
    // senza telefono collegato E_DONE non si notifica: al ritorno RESUME lo recupera
    r.pA.back();
    const std::vector<uint8_t> rs = cmd3(C_RESUME, 12);
    r.brA.onCommand(rs.data(), rs.size());
    CHECK(r.pA.done == DONE_FAILED, "dopo il ritorno RESUME dice 'fallito' (%d)", r.pA.done);
    CHECK(r.brA.stats().maxStallMs > 59000, "stallo registrato");
    CHECK(!r.a.sending(), "dopo lo stallo la stazione non trasmette piu'");
  }
  // 7. il destinatario non ha il telefono: non accetta, il mittente chiude fallito
  {
    Rig r(7, -100.0);
    r.position(r.brA);
    r.pB.drop();
    const std::vector<uint8_t> obj = randomBytes(500, 77);
    r.send(13, kKindText, obj, {500});
    r.runUntilDone(2 * 3600.0);
    std::printf("destinatario senza telefono: E_DONE %d dopo %.0f s, E_RX %d\n", r.pA.done, r.w.t, r.pB.rxEvents);
    CHECK(r.pA.done == DONE_FAILED, "senza telefono dall'altra parte l'invio fallisce (%d)", r.pA.done);
    CHECK(r.pA.diagWhy == 3, "senza telefono dall'altra parte il motivo e' 'offerta' (%d)", r.pA.diagWhy);
    CHECK(r.pB.rxEvents == 0, "senza telefono non c'e' nessun E_RX");
  }
  // 8. l'oggetto supera quello che il destinatario puo' tenere
  {
    Rig r(8, -100.0, "SX1278", "SX1278", 4096);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(6000, 88);
    r.send(14, kKindFile, obj, {6000});
    r.runUntilDone(2 * 3600.0);
    CHECK(r.pA.done == DONE_FAILED && r.pB.rxEvents == 0, "oggetto troppo grande per il destinatario: fallito e nessun E_RX (%d, %d)", r.pA.done, r.pB.rxEvents);
  }
  // 9. oggetto massimo (64 kB) con un buon collegamento tra SX1262
  {
    Rig r(9, -100.0, "SX1262", "SX1262", 65536);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(65536, 99);
    r.send(15, kKindFile, obj, {65536});
    r.runUntilDone();
    r.settleB();
    std::printf("oggetto 64 kB     -100 dBm SX1262: E_DONE %d dopo %.0f s, pull %d (di nuovo %u)\n", r.pA.done, r.w.t, r.pA.pulls, r.brA.stats().repulls);
    checkDelivered("64 kB", r, obj, kKindFile);
  }
  // 10. mittente e destinatario a ruoli invertiti nella stessa prova: B manda ad A mentre A ha appena finito
  {
    Rig r(10, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> o1 = randomBytes(1000, 101);
    r.send(16, kKindText, o1.size() > 1024 ? o1 : o1, {1000});
    r.runUntilDone();
    r.settleB();
    CHECK(r.pB.rx == o1, "andata: oggetto identico");
    // ora B manda ad A
    const std::vector<uint8_t> o2 = randomBytes(900, 102);
    r.pB.obj = o2; r.pB.objId = 17; r.pB.done = -1;
    const std::vector<uint8_t> b = encBegin(17, kKindText, o2, {900}, "IU5HJU");
    r.brB.onCommand(b.data(), b.size());
    g_cond = [&r] { return r.pB.done >= 0; };
    r.w.run(r.w.t + 3 * 3600.0, condStop);
    r.settleA();
    std::printf("andata e ritorno: E_DONE ritorno %d, E_RX su A %d\n", r.pB.done, r.pA.rxEvents);
    CHECK(r.pB.done == DONE_DELIVERED && r.pA.rx == o2, "ritorno: oggetto identico al telefono A (%d)", r.pB.done);
  }
  // 10b. invio indirizzato (30/11/2026): CQ e minuscole arrivano, un altro nominativo no (B tace e il mittente non trova nessuno)
  {
    Rig r(12, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(400, 121);
    r.send(30, kKindText, obj, {400}, "cq");
    r.runUntilDone(2 * 3600.0);
    r.settleB();
    CHECK(r.pA.done == DONE_DELIVERED && r.pB.rx == obj, "destinatario CQ (minuscolo): consegnato (%d)", r.pA.done);
  }
  {
    Rig r(13, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(400, 122);
    r.send(31, kKindText, obj, {400}, "ik5xyz");
    r.runUntilDone(2 * 3600.0);
    r.settleB();
    CHECK(r.pA.done == DONE_DELIVERED && r.pB.rx == obj, "destinatario uguale al nominativo di B (minuscolo): consegnato (%d)", r.pA.done);
  }
  {
    Rig r(14, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(400, 123);
    r.send(32, kKindText, obj, {400}, "ZZ9ZZ");
    r.runUntilDone(2 * 3600.0);
    std::printf("destinatario diverso: E_DONE %d dopo %.0f s, E_RX %d\n", r.pA.done, r.w.t, r.pB.rxEvents);
    CHECK(r.pA.done == DONE_FAILED && r.pB.rxEvents == 0, "destinatario ZZ9ZZ: B non e' il destinatario, nessuna consegna e nessun E_RX (%d, %d)", r.pA.done, r.pB.rxEvents);
  }
  // 10c. invio VIA NODO (06/12/2026): il campo VIA e' il nodo a cui si manda (opzione 5 in HELLO e OFFER), il destinatario va nell'OFFER come destinatario finale (opzione 10)
  {
    Rig r(15, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(400, 124);
    r.send(33, kKindText, obj, {400}, "CQ", "IK5XYZ");              // B fa da nodo: e' lui il destinatario in aria
    r.runUntilDone(2 * 3600.0);
    r.settleB();
    CHECK(r.pA.done == DONE_DELIVERED && r.pB.rx == obj, "via nodo (B e' il nodo): consegnato al nodo (%d)", r.pA.done);
  }
  {
    Rig r(16, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(400, 125);
    r.send(34, kKindText, obj, {400}, "IK5XYZ", "ZZ9ZZ/N");           // il nodo indicato non e' B: B tace, anche se il destinatario finale sarebbe lui
    r.runUntilDone(2 * 3600.0);
    CHECK(r.pA.done == DONE_FAILED && r.pB.rxEvents == 0, "via un altro nodo: B non e' il nodo, nessuna consegna (%d, %d)", r.pA.done, r.pB.rxEvents);
  }
  {
    Rig r(36, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(300, 127);
    std::vector<uint8_t> b = encBegin(40, kKindText, obj, {300}, "CQ", "", "IK5XYZ", true);          // via nodo con NET spento: solo radio
    r.pA.obj = obj; r.pA.objId = 40;
    r.brA.onCommand(b.data(), b.size());
    CHECK(r.brA.sendRadioOnly() && std::string(r.brA.sendVia()) == "IK5XYZ", "BEGIN con VIA e byte di solo radio: la scheda lo ricorda (%d)", r.brA.sendRadioOnly());
    r.runUntilDone(2 * 3600.0); r.settleB();
    CHECK(r.pA.done == DONE_DELIVERED, "via nodo solo radio: consegnato al nodo (%d)", r.pA.done);
  }
  {
    Rig r(37, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(300, 128);
    std::vector<uint8_t> b = encBegin(41, kKindText, obj, {300}, "CQ", "", "IK5XYZ", true);
    b.back() = 2;                                                                                    // il byte dopo il VIA puo' essere solo 1
    r.brA.onCommand(b.data(), b.size());
    CHECK(!r.brA.busy(), "byte di instradamento sconosciuto: comando non valido (%d)", r.brA.busy());
  }
  {
    Rig r(17, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(300, 126);
    std::vector<uint8_t> bad = encBegin(35, kKindText, obj, {300}, "CQ", "", "IU5HJU/NODO12345");   // VIA oltre 12 caratteri: comando non valido
    r.pA.errs.clear();
    r.brA.onCommand(bad.data(), bad.size());
    CHECK(!r.brA.busy(), "VIA troppo lungo: nessun invio");
  }
  // 10d. testi dall'app (03/12/2026): C_TEXT_SEND [lunghezza, testo] (i testi predeterminati stanno nell'app), E_TEXT [esito] e il testo arrivato dalla radio (E_TEXT_RX)
  {
    Rig r(17, -100.0);
    struct Ctx { Rig* r; int sent = 0; std::string last; } cx{&r};
    r.brA.setTextSender([](const char* t, size_t l, void* c) {
      Ctx* x = static_cast<Ctx*>(c);
      uint8_t fr[200]; const uint8_t pos7[7] = {0, 'J', 'N', '5', '3', 'a', 'b'};
      const size_t n = mesh::encTesto(fr, sizeof fr, "IU5HJU", pos7, 3, t, l);
      x->sent++; x->last.assign(t, l);
      return n && x->r->a.sendText(fr, n, x->r->w.t);
    }, &cx);
    auto sendCmd = [](const char* t) { std::vector<uint8_t> b; b.push_back(C_TEXT_SEND); b.push_back(static_cast<uint8_t>(strlen(t))); b.insert(b.end(), t, t + strlen(t)); return b; };
    auto bad = sendCmd("a{b");
    r.brA.onCommand(bad.data(), bad.size());
    CHECK(r.pA.texts.size() == 1 && r.pA.texts[0].size() == 2 && r.pA.texts[0][1] == 0 && cx.sent == 0, "C_TEXT_SEND con graffe: rifiutato (esito 0), niente invio");
    const uint8_t empty[] = {C_TEXT_SEND, 0};
    const size_t errs0 = r.pA.errs.size();
    r.brA.onCommand(empty, sizeof(empty));
    CHECK(r.pA.errs.size() == errs0 + 1 && cx.sent == 0, "C_TEXT_SEND vuoto: comando errato");
    const uint8_t shortCmd[] = {C_TEXT_SEND, 5, 'a', 'b'};
    r.brA.onCommand(shortCmd, sizeof(shortCmd));
    CHECK(r.pA.errs.size() == errs0 + 2 && cx.sent == 0, "C_TEXT_SEND con lunghezza sbagliata: comando errato");
    auto ok = sendCmd("Arrivo tra 10 minuti");
    r.brA.onCommand(ok.data(), ok.size());
    CHECK(r.pA.texts.size() == 2 && r.pA.texts[1][1] == 1 && cx.sent == 1 && cx.last == "Arrivo tra 10 minuti", "C_TEXT_SEND: invio partito, E_TEXT esito 1");
    r.runFor(15.0);
    CHECK(r.b.textCount() == 1 && std::string(r.b.lastText().text) == "Arrivo tra 10 minuti", "il testo arriva alla scheda B (una sola volta)");
    r.brB.poll(r.w.t);
    CHECK(r.pB.rxTexts.size() == 1, "E_TEXT_RX al telefono B (%zu)", r.pB.rxTexts.size());
    if (!r.pB.rxTexts.empty()) {
      const auto& e = r.pB.rxTexts[0];
      const size_t cl = e[3];
      CHECK(cl == 6 && std::string(e.begin() + 4, e.begin() + 4 + cl) == "IU5HJU" && e[4 + cl] == 0 && e[5 + cl] == 'J' && std::string(e.begin() + 4 + cl + 9, e.end()) == "Arrivo tra 10 minuti", "E_TEXT_RX: nominativo, posizione (sempre) e testo");
    }
  }
  // 10a. modo Voce (04/12/2026): oggetti spenti (ERR_MODE), poi riaccesi
  {
    Rig r(18, -100.0);
    std::vector<uint8_t> data(2000, 7);
    r.pA.errs.clear();
    r.brA.setObjectsEnabled(false);
    auto bg = encBegin(5, kKindFile, data, {static_cast<uint32_t>(data.size())});
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_MODE && !r.brA.busy(), "modo Voce: C_BEGIN rifiutato con ERR_MODE, nessun invio");
    r.brA.setObjectsEnabled(true);
    bg = encBegin(6, kKindFile, data, {static_cast<uint32_t>(data.size())});
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(r.pA.errs.size() == 2 && r.pA.errs[1] != ERR_MODE, "modo Dati: lo stesso comando non da' ERR_MODE (qui manca la posizione: %d)", r.pA.errs.back());
  }
  // 10a-bis. richiesta in voce prima dei dati (05/12/2026): in modo Voce, con il gancio della richiesta, C_BEGIN non da' ERR_MODE ma ERR_ASKING; l'esito arriva dopo con askResult
  {
    struct Ask { static bool hook(const char* d, uint8_t k, uint32_t sz, void* c) { auto* a = static_cast<Ask*>(c); a->n++; a->dest = d; a->kind = k; a->size = sz; return a->accept; } int n = 0; std::string dest; uint8_t kind = 0; uint32_t size = 0; bool accept = true; };
    Rig r(18, -100.0);
    Ask ask;
    std::vector<uint8_t> data(2000, 7);
    r.brA.setObjectsEnabled(false);
    r.brA.setAskHook(&Ask::hook, &ask);
    r.pA.errs.clear();
    auto bg = encBegin(5, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR");
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_ASKING && !r.brA.busy(), "modo Voce con richiesta: ERR_ASKING, nessun invio");
    CHECK(ask.n == 1 && ask.dest == "IK5PWR" && ask.kind == kKindImage && ask.size == 2000, "la richiesta porta destinatario, tipo e dimensione");
    {                                                                        // con VIA la richiesta in voce va al nodo, non al destinatario finale
      Ask askv; askv.accept = true;
      Rig rv(19, -100.0); askv.accept = false;
      rv.brA.setObjectsEnabled(false); rv.brA.setAskHook(&Ask::hook, &askv);
      auto bv = encBegin(9, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR", "", "IU5HJU/N");
      rv.brA.onCommand(bv.data(), bv.size());
      CHECK(askv.n == 1 && askv.dest == "IU5HJU/N", "con VIA la richiesta in voce e' per il nodo");
    }
    r.brA.askResult(ERR_ASK_NO);
    CHECK(r.pA.errs.size() == 2 && r.pA.errs[1] == ERR_ASK_NO, "rifiuto del destinatario: ERR_ASK_NO");
    r.brA.askResult(ERR_ASK_TIMEOUT);
    CHECK(r.pA.errs.size() == 3 && r.pA.errs[2] == ERR_ASK_TIMEOUT, "nessuna risposta: ERR_ASK_TIMEOUT");
    ask.accept = false;                                                      // una richiesta e' gia' aperta
    bg = encBegin(6, kKindImage, data, {static_cast<uint32_t>(data.size())}, "CQ");
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(ask.n == 2 && ask.dest == "CQ" && r.pA.errs.back() == ERR_BUSY, "richiesta gia' aperta: ERR_BUSY (e il CQ passa dalla richiesta)");
    auto big = std::vector<uint8_t>(70000, 1);
    bg = encBegin(7, kKindImage, big, {static_cast<uint32_t>(big.size())}, "IK5PWR");
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(ask.n == 2 && r.pA.errs.back() == ERR_TOO_BIG, "oggetto troppo grande: rifiutato senza chiedere");
    {                                                                        // modo Dati, via nodo (12/12/2026): il gancio dedicato chiede al nodo; con il SI il BEGIN rimandato parte
      Ask av; av.accept = true; Rig rd(23, -100.0);
      rd.position(rd.brA); rd.brA.setViaAskHook(&Ask::hook, &av);
      rd.pA.errs.clear();
      auto bd = encBegin(11, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR", "", "IU5HJU/N");
      rd.brA.onCommand(bd.data(), bd.size());
      CHECK(rd.pA.errs.size() == 1 && rd.pA.errs[0] == ERR_ASKING && av.n == 1 && av.dest == "IU5HJU/N" && !rd.brA.busy(), "Dati con VIA: ERR_ASKING e la richiesta va al nodo");
      rd.brA.askGo();
      CHECK(rd.pA.errs.size() == 2 && rd.pA.errs[1] == ERR_ASK_GO, "con il SI del nodo: ERR_ASK_GO (il telefono rimanda il BEGIN)");
      rd.brA.onCommand(bd.data(), bd.size());
      CHECK(av.n == 1 && rd.pA.errs.size() == 2 && rd.brA.busy(), "il BEGIN rimandato parte senza chiedere di nuovo");
      Rig rn(24, -100.0); Ask an; an.accept = true; rn.position(rn.brA); rn.brA.setViaAskHook(&Ask::hook, &an); rn.pA.errs.clear();
      auto bn = encBegin(12, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR");
      rn.brA.onCommand(bn.data(), bn.size());
      CHECK(an.n == 0 && rn.brA.busy() && rn.pA.errs.empty(), "senza VIA (diretto a una mobile) nessuna richiesta: parte subito");
      Rig rf(25, -100.0); Ask af; af.accept = true; rf.position(rf.brA); rf.brA.setViaAskHook(&Ask::hook, &af); rf.pA.errs.clear();
      auto bf = encBegin(13, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR", "", "IU5HJU/N");
      rf.brA.onCommand(bf.data(), bf.size()); rf.brA.askResult(ERR_ASK_NO);
      rf.brA.onCommand(bf.data(), bf.size());
      CHECK(af.n == 2 && !rf.brA.busy(), "dopo un NO il BEGIN non passa: si chiede di nuovo");
      {                                                                      // invio diretto in modo Dati (14/12/2026): CQ o nominativo, prima l'avviso a R5; senza VIA
        Rig rc(26, -100.0); Ask ad; ad.accept = true; rc.position(rc.brA); rc.brA.setDirectAskHook(&Ask::hook, &ad); rc.brA.setViaAskHook(&Ask::hook, &av); rc.pA.errs.clear();
        auto bc = encBegin(14, kKindImage, data, {static_cast<uint32_t>(data.size())}, "CQ");
        rc.brA.onCommand(bc.data(), bc.size());
        CHECK(ad.n == 1 && ad.dest == "CQ" && av.n == 1 && rc.pA.errs.size() == 1 && rc.pA.errs[0] == ERR_ASKING && !rc.brA.busy(), "diretto a CQ in Dati: l'avviso a R5 prima (non quello del VIA)");
        rc.brA.askGo(); rc.brA.onCommand(bc.data(), bc.size());
        CHECK(ad.n == 1 && rc.brA.busy() && rc.pA.errs.size() == 2 && rc.pA.errs[1] == ERR_ASK_GO, "con l'avviso finito il BEGIN rimandato parte senza chiedere di nuovo");
        Rig rm(27, -100.0); Ask am; am.accept = true; rm.position(rm.brA); rm.brA.setDirectAskHook(&Ask::hook, &am); rm.pA.errs.clear();
        auto bm = encBegin(15, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR");
        rm.brA.onCommand(bm.data(), bm.size());
        CHECK(am.n == 1 && am.dest == "IK5PWR" && rm.pA.errs.size() == 1 && rm.pA.errs[0] == ERR_ASKING, "diretto a un nominativo in Dati: avviso a R5");
        Rig rv(28, -100.0); Ask avv; avv.accept = true; Ask adv; adv.accept = true; rv.position(rv.brA); rv.brA.setDirectAskHook(&Ask::hook, &adv); rv.brA.setViaAskHook(&Ask::hook, &avv); rv.pA.errs.clear();
        auto bw = encBegin(16, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5PWR", "", "IU5HJU/N");
        rv.brA.onCommand(bw.data(), bw.size());
        CHECK(avv.n == 1 && adv.n == 0, "con VIA conta solo la richiesta al nodo");
      }
    }
    {                                                                        // CQ di gruppo (14/12/2026): chi resta senza oggetto va al telefono come E_RETRY (migliore, peggiore), per il reinvio punto-punto
      Rig rg(31, -100.0); rg.position(rg.brA); rg.pA.errs.clear();
      rg.w.dropHook = [](int to, const std::vector<uint8_t>& f) { Msg m; return to == 0 && decode(f.data(), f.size(), &m) && m.type == STATUS; };      // B non conferma mai: esce dal gruppo
      rg.send(41, kKindImage, data, {static_cast<uint32_t>(data.size())}, "CQ");
      rg.runUntilDone(1800.0);
      CHECK(rg.pA.retries.size() == 1 && rg.pA.retries[0][0] == E_RETRY && bd::rd(rg.pA.retries[0].data() + 1, 2) == 41 && rg.pA.retries[0][3] == 1 && rg.pA.retries[0][4] == 6 && std::string(rg.pA.retries[0].begin() + 5, rg.pA.retries[0].begin() + 11) == "IK5XYZ", "CQ di gruppo senza conferme: il telefono riceve E_RETRY con IK5XYZ");
      Rig rp(32, -100.0); rp.position(rp.brA); rp.pA.errs.clear();
      rp.send(42, kKindImage, data, {static_cast<uint32_t>(data.size())}, "IK5XYZ");
      rp.runUntilDone(1800.0);
      CHECK(rp.pA.retries.empty(), "un invio punto-punto non manda E_RETRY");
    }
    r.brA.setObjectsEnabled(true);                                           // modo Dati: nessuna richiesta
    bg = encBegin(8, kKindFile, data, {static_cast<uint32_t>(data.size())});
    r.brA.onCommand(bg.data(), bg.size());
    CHECK(ask.n == 2, "modo Dati: il gancio della richiesta non si usa");
  }
  // 10b. stato della radio voce/dati (03/12/2026): E_RADIO solo se la scheda ha la voce (setRadio), alla connessione e a ogni cambiamento
  {
    Rig r(15, -100.0);
    r.brA.poll(1.0);
    CHECK(r.pA.radios.empty(), "senza voce (setRadio mai chiamato) E_RADIO non si manda mai");
    r.brA.setRadio(1, 0, 0);
    r.brA.poll(2.0);
    CHECK(r.pA.radios.size() == 1 && r.pA.radios[0].size() == 4 && r.pA.radios[0][1] == 1 && r.pA.radios[0][2] == 0 && r.pA.radios[0][3] == 0, "E_RADIO voce, Modo Standard, libera");
    r.brA.setRadio(1, 0, 0); r.brA.poll(3.0);
    CHECK(r.pA.radios.size() == 1, "lo stesso stato non si rimanda");
    r.brA.setRadio(2, 1, 1); r.brA.poll(4.0);
    CHECK(r.pA.radios.size() == 2 && r.pA.radios[1][1] == 2 && r.pA.radios[1][2] == 1 && r.pA.radios[1][3] == 1, "E_RADIO dati, diretta standard, occupata");
    r.brA.onDisconnect(); r.brA.setRadio(1, 0, 0); r.brA.poll(5.0);
    CHECK(r.pA.radios.size() == 2, "senza telefono collegato non si manda");
    r.brA.onConnect(); r.brA.poll(6.0);
    CHECK(r.pA.radios.size() == 3 && r.pA.radios[2][1] == 1, "alla connessione lo stato corrente arriva da solo");
  }
  // 10c. orologio dal telefono (30/11/2026): C_TIME aggiorna l'orologio UTC della scheda, vince l'incertezza minore
  {
    Rig r(15, -100.0);
    UtcClock clk;
    r.brA.setClock(&clk);
    auto tm = [](uint64_t utc, uint8_t src, uint16_t sigma) {
      std::vector<uint8_t> b(10);
      b[0] = C_TIME;
      for (int i = 0; i < 6; i++) b[1 + i] = static_cast<uint8_t>(utc >> (8 * (5 - i)));
      b[7] = src; b[8] = static_cast<uint8_t>(sigma >> 8); b[9] = static_cast<uint8_t>(sigma);
      return b;
    };
    std::vector<uint8_t> c1 = tm(1795000000000ull, 1, 0);
    r.brA.onCommand(c1.data(), c1.size());
    CHECK(r.pA.clocks.size() == 1 && r.pA.clocks[0][1] == 1 && r.pA.clocks[0][2] == 1 && bd::rd(r.pA.clocks[0].data() + 3, 2) == 100, "C_TIME (ora di sistema, incertezza 0 = 100 ms): adottata, sorgente 1, 100 ms");
    CHECK(clk.valid() && clk.utcMs(0) == 1795000000000ull && clk.source() == ClockSource::Phone, "l'orologio della scheda ha l'ora del telefono");
    std::vector<uint8_t> c2 = tm(1795000000500ull, 2, 0);
    r.brA.onCommand(c2.data(), c2.size());
    CHECK(r.pA.clocks.size() == 2 && r.pA.clocks[1][1] == 1 && r.pA.clocks[1][2] == 2 && bd::rd(r.pA.clocks[1].data() + 3, 2) == 50, "ora del fix GPS del telefono (50 ms): piu' precisa, adottata");
    std::vector<uint8_t> c3 = tm(1795000001000ull, 1, 0);
    r.brA.onCommand(c3.data(), c3.size());
    CHECK(r.pA.clocks.size() == 3 && r.pA.clocks[2][1] == 0 && r.pA.clocks[2][2] == 2, "ora di sistema (100 ms) dopo il GPS (50 ms): non adottata, resta la sorgente GPS");
    std::vector<uint8_t> c4 = tm(1795000002000ull, 1, 20);
    r.brA.onCommand(c4.data(), c4.size());
    CHECK(r.pA.clocks.size() == 4 && r.pA.clocks[3][1] == 1 && bd::rd(r.pA.clocks[3].data() + 3, 2) == 20, "incertezza dichiarata dal telefono (20 ms): adottata");
    std::vector<uint8_t> bad = tm(1, 3, 0);
    const size_t before = r.pA.errs.size();
    r.brA.onCommand(bad.data(), bad.size());
    std::vector<uint8_t> shortc(bad.begin(), bad.begin() + 9);
    shortc[7] = 1;
    r.brA.onCommand(shortc.data(), shortc.size());
    CHECK(r.pA.errs.size() == before + 2 && r.pA.errs.back() == ERR_BAD_FRAME, "sorgente 3 (riservata) e comando troncato: errore di frame");
    Rig r2(16, -100.0);
    r2.brA.onCommand(c1.data(), c1.size());
    CHECK(r2.pA.clocks.size() == 1 && r2.pA.clocks[0][1] == 0 && r2.pA.clocks[0][2] == 0, "senza orologio collegato: risposta 'non adottata', sorgente nessuna");
  }
  // 11. canale cattivo con oggetto lungo: le ritrasmissioni rileggono pezzi gia' passati (dalla cache, o richiesti di nuovo al telefono se buttati)
  {
    Rig r(11, -124.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(30000, 111);
    r.send(18, kKindImage, obj, {10000, 20000, 30000});
    r.runUntilDone(6 * 3600.0);
    r.settleB();
    std::printf("immagine 30000 B  -124 dBm: E_DONE %d dopo %.0f s, pull %d (di nuovo %u)\n", r.pA.done, r.w.t, r.pA.pulls, r.brA.stats().repulls);
    CHECK(r.pA.done == DONE_DELIVERED || r.pA.done == DONE_FAILED, "canale cattivo: esito definito (%d)", r.pA.done);
    if (r.pA.done == DONE_DELIVERED) checkDelivered("canale cattivo", r, obj, kKindImage);
    CHECK(!r.brA.stats().crcMismatch, "canale cattivo: CRC dei blocchi coerente");
  }
  // 12. posizione GPS della scheda: se c'e' un fix va nell'OFFER al posto del locatore del telefono; senza fix torna il locatore; senza telefono e con il GPS si parte lo stesso
  {
    Rig r(12, -100.0);
    r.position(r.brA); r.position(r.brB);                 // locatore JN53ab dal telefono
    v3::Position gp; gp.valid = true; gp.fromGps = true; gp.latE7 = 437696000; gp.lonE7 = 112558000;
    uint8_t blk[7];
    CHECK(v3::encodePosition(gp, blk), "il blocco GPS si codifica");
    r.brA.setGps(blk);
    CHECK(r.brA.positionBlock()[0] == 1, "con il GPS la posizione e' quella del GPS");
    const std::vector<uint8_t> o1 = randomBytes(300, 121);
    r.send(30, kKindText, o1, {300});
    r.runUntilDone(); r.settleB();
    CHECK(r.pA.done == DONE_DELIVERED && r.b.receiver().offerHasPos() && r.b.receiver().offerPos()[0] == 1, "l'OFFER porta la posizione GPS");
    v3::Position got;
    CHECK(v3::positionFromBlock(r.b.receiver().offerPos(), got) && got.fromGps && std::abs(got.latE7 - gp.latE7) < 20000 && std::abs(got.lonE7 - gp.lonE7) < 30000, "la posizione GPS arriva al ricevente entro 2 m");
    // il ricevente puo' calcolare la distanza da se' (locatore JN53ab, centro 43.0625 N 10.0417 E)
    v3::Position mine;
    CHECK(v3::positionFromBlock(r.brB.positionBlock(), mine) && !mine.fromGps, "il ricevente ha il locatore del suo telefono");
    const double km = v3::distanceKm(got, mine);
    std::printf("distanza fra il GPS di A (43.7696 N 11.2558 E) e il locatore di B (JN53ab): %.1f km\n", km);
    CHECK(km > 125.0 && km < 126.5, "distanza attesa 125,8 km (0,707 gradi di latitudine = 78,6 km e 1,214 gradi di longitudine a 43,4 N = 98,2 km): %.1f", km);
    // scadenza della posizione del telefono scollegato (20/12/2026): collegato non scade, scollegato dopo 5 minuti si toglie
    { Rig q(13, -100.0); q.position(q.brA);
      q.brA.tick(1000); CHECK(q.brA.hasPosition() && q.brA.phonePositionHeld(), "con il telefono collegato la posizione c'e'");
      q.brA.tick(1000 + 3600000); CHECK(q.brA.hasPosition(), "collegato: la posizione non scade, anche dopo un'ora");
      q.brA.tick(5000); q.brA.onDisconnect();
      q.brA.tick(5000 + 299000); CHECK(q.brA.hasPosition(), "scollegato da meno di 5 minuti: la posizione resta");
      q.brA.tick(5000 + 301000); CHECK(!q.brA.hasPosition() && !q.brA.phonePositionHeld(), "scollegato da piu' di 5 minuti: la posizione del telefono scade");
      uint8_t blk[7]; v3::Position gp; gp.valid = true; gp.fromGps = true; gp.latE7 = 437696000; gp.lonE7 = 112558000; v3::encodePosition(gp, blk);
      q.brA.setGps(blk); CHECK(q.brA.hasPosition() && q.brA.positionFromBoardGps() && q.brA.positionBlock()[0] == 1, "con il GPS di bordo la posizione c'e' lo stesso, senza telefono");
      q.brA.onConnect(); q.position(q.brA); q.brA.tick(5000 + 400000); CHECK(q.brA.phonePositionHeld(), "riconnesso: la posizione del telefono torna e non scade"); }
    // fix perso: torna il locatore
    r.brA.setGps(nullptr);
    CHECK(r.brA.positionBlock()[0] == 0 && std::memcmp(r.brA.positionBlock() + 1, "JN53ab", 6) == 0, "senza fix torna il locatore del telefono");
  }
  // 13. solo GPS, nessuna posizione dal telefono: l'invio parte (la posizione c'e')
  {
    Rig r(13, -100.0);
    r.position(r.brB);
    v3::Position gp; gp.valid = true; gp.fromGps = true; gp.latE7 = 437696000; gp.lonE7 = 112558000;
    uint8_t blk[7]; v3::encodePosition(gp, blk);
    r.brA.setGps(blk);
    const std::vector<uint8_t> o1 = randomBytes(100, 131);
    r.send(31, kKindText, o1, {100});
    CHECK(r.pA.beginOk == 1 && r.pA.errs.empty(), "con il solo GPS BEGIN non da NO_POSITION");
  }
  // 10e. messaggi di testo della chat (22/12/2026): C_MSG_SEND dal telefono A, E_MSG_ID, trasmesso/consegnato (E_MSG_STATE) e E_MSG_RX al telefono B; errori
  {
    Rig r(19, -100.0);
    msg::Engine eA("IU5HJU", r.a.msgAir()), eB("IK5XYZ", r.b.msgAir());
    r.a.attachMsg(&eA); r.b.attachMsg(&eB); r.brA.setMsgEngine(&eA); r.brB.setMsgEngine(&eB);
    auto mk = [](uint8_t flag, const char* to, const char* text) { std::vector<uint8_t> v = {C_MSG_SEND, flag, static_cast<uint8_t>(strlen(to))}; v.insert(v.end(), to, to + strlen(to)); v.push_back(static_cast<uint8_t>(strlen(text))); v.insert(v.end(), text, text + strlen(text)); return v; };
    auto c1 = mk(0, "IK5XYZ", "Ciao dal telefono");
    r.brA.onCommand(c1.data(), c1.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_NO_POSITION && r.pA.msgIds.empty(), "senza posizione: errore 4");
    r.pA.errs.clear();
    r.position(r.brA); r.position(r.brB);
    r.brA.setMsgEnabled(false); r.brA.onCommand(c1.data(), c1.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_MODE, "in voce diretta: errore 10");
    r.pA.errs.clear(); r.brA.setMsgEnabled(true);
    auto bad = c1; bad.pop_back(); r.brA.onCommand(bad.data(), bad.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_BAD_FRAME, "comando troncato: errore 5");
    r.pA.errs.clear();
    auto mc = mk(1, "CQ", "ciao \xc3\xa8"); r.brA.onCommand(mc.data(), mc.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_BAD_FRAME && r.pA.msgIds.empty(), "MeshCom con accento rifiutato");
    r.pA.errs.clear();
    r.brA.onCommand(c1.data(), c1.size());
    CHECK(r.pA.msgIds.size() == 1 && r.pA.errs.empty(), "messaggio accettato: E_MSG_ID");
    g_cond = [&r] { int d = 0; for (const auto& e : r.pA.msgStates) if (e[2] == 1) d++; return d >= 1 && !r.pB.msgRx.empty(); };
    r.w.run(120.0, condStop);
    CHECK(r.pB.msgRx.size() == 1, "E_MSG_RX al telefono B (%zu)", r.pB.msgRx.size());
    if (!r.pB.msgRx.empty()) {
      const auto& e = r.pB.msgRx[0];
      const size_t fl = e[6];
      CHECK(e.size() == 7 + fl + 1 + 6 + 7 + 1 + 17, "E_MSG_RX: lunghezza esatta del frame (un campo mancante lo sposta: errore del 28/12/2026, un commento // aveva mangiato l'identificativo)");
      CHECK((e[4] & 8) == 0 && ((e[4] >> 4) & 3) == 1, "E_MSG_RX: non e' un aggiornamento e il percorso e' «diretto» (flag %02x)", e[4]);
      CHECK(std::string(e.begin() + 7, e.begin() + 7 + fl) == "IU5HJU" && (e[4] & 1) == 0 && e[5] == r.pA.msgIds[0][1] && std::string(e.end() - 17, e.end()) == "Ciao dal telefono", "contenuto, mittente, flag, identificativo");
    }
    std::vector<std::vector<uint8_t>> noCopy; for (const auto& e : r.pA.msgStates) if (e[2] != 3) noCopy.push_back(e);
    int copies = 0; for (const auto& e : r.pA.msgStates) if (e[2] == 3) copies++;
    CHECK(copies >= 1, "E_MSG_STATE di tipo 3: a quale gradino e' uscita la copia (%d)", copies);
    CHECK(noCopy.size() >= 2 && noCopy[0][2] == 0 && noCopy[1][2] == 1 && noCopy[1][3] != 0, "A: prima trasmesso, poi consegnato con i gradini sentiti");
    CHECK(!r.pA.msgStates.empty() && r.pA.msgStates[0][1] == r.pA.msgIds[0][1], "lo stato porta lo stesso identificativo");
  }
  // 10m. C_MSG_SEND con il nodo (flag bit 1, 25/12/2026): lunghezze controllate
  {
    Rig r(74, -100.0); r.position(r.brA);
    msg::Engine eA("IU5HJU", r.a.msgAir()); r.a.attachMsg(&eA); r.brA.setMsgEngine(&eA);
    std::vector<uint8_t> c = {C_MSG_SEND, 2, 6, 'I', 'K', '5', 'X', 'Y', 'Z', 3, 'c', 'i', 'a', 8, 'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
    r.brA.onCommand(c.data(), c.size());
    CHECK(r.pA.msgIds.size() == 1 && r.pA.errs.empty(), "messaggio via nodo accettato (E_MSG_ID)");
    auto bad = c; bad.pop_back(); r.brA.onCommand(bad.data(), bad.size());
    CHECK(r.pA.msgIds.size() == 1 && r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_BAD_FRAME, "nodo troncato: errore 5");
    auto noVia = c; noVia.resize(noVia.size() - 9); noVia[1] = 2; r.pA.errs.clear(); r.brA.onCommand(noVia.data(), noVia.size());
    CHECK(r.pA.errs.size() == 1 && r.pA.errs[0] == ERR_BAD_FRAME, "bit del nodo senza nodo: errore 5");
  }
  // 10l. messaggio arrivato con il telefono SCOLLEGATO (app in aggiornamento, 25/12/2026): non si perde. Resta nella scheda, parte solo dopo il saluto, si rimanda finche' manca la conferma
  {
    Rig r(73, -100.0);
    msg::Engine eA("IU5HJU", r.a.msgAir()), eB("IK5XYZ", r.b.msgAir());
    r.a.attachMsg(&eA); r.b.attachMsg(&eB); r.brA.setMsgEngine(&eA); r.brB.setMsgEngine(&eB);
    r.position(r.brA); r.position(r.brB);
    r.brB.onDisconnect(); r.pB.connected = false;                                              // il telefono B non c'e'
    std::vector<uint8_t> c1 = {C_MSG_SEND, 0, 6, 'I', 'K', '5', 'X', 'Y', 'Z', 5, 'c', 'i', 'a', 'o', '!'};
    r.brA.onCommand(c1.data(), c1.size());
    g_cond = [&r] { int d = 0; for (const auto& e : r.pA.msgStates) if (e[2] == 1) d++; return d >= 1; };
    r.w.run(120.0, condStop);
    CHECK(r.pB.msgRx.empty(), "telefono scollegato: niente consegnato nel vuoto");
    r.brB.onConnect(); r.pB.connected = true; r.brB.poll(r.w.t + 1.0);
    CHECK(r.pB.msgRx.empty(), "telefono collegato ma senza saluto (non e' ancora abbonato): il messaggio aspetta");
    const uint8_t hello[] = {C_HELLO, 1}; r.brB.onCommand(hello, sizeof hello); r.brB.poll(r.w.t + 2.0);
    CHECK(r.pB.msgRx.size() == 1, "dopo il saluto il messaggio parte (%zu)", r.pB.msgRx.size());
    r.brB.poll(r.w.t + 3.0); CHECK(r.pB.msgRx.size() == 1, "non subito di nuovo");
    r.brB.poll(r.w.t + 7.0); CHECK(r.pB.msgRx.size() == 2, "senza conferma si rimanda dopo 4 s (%zu)", r.pB.msgRx.size());
    const auto& e = r.pB.msgRx[0]; std::vector<uint8_t> ack = {C_MSG_RX_ACK, e[5], e[6]}; ack.insert(ack.end(), e.begin() + 7, e.begin() + 7 + e[6]);
    r.brB.onCommand(ack.data(), ack.size()); r.brB.poll(r.w.t + 20.0); r.brB.poll(r.w.t + 40.0);
    CHECK(r.pB.msgRx.size() == 2, "con la conferma del telefono non si rimanda piu' (%zu)", r.pB.msgRx.size());
    g_cond = [&r] { for (const auto& e : r.pA.msgStates) if (e[2] == 4) return true; return false; };
    r.w.run(r.w.t + 80.0, condStop);
    int ph = 0; for (const auto& e : r.pA.msgStates) if (e[2] == 4) ph++;
    CHECK(ph == 1, "il mittente riceve lo stato 4: il telefono del destinatario ha il messaggio (%d)", ph);
  }
  // 10g. dopo «SI RIAVVIO» la scheda riparte e il Bluetooth torna dopo ~10 s, la sessione radio dura di piu' (23/12/2026): finestra senza telefono, oggetto tenuto, poi consegnato
  {
    Rig r(31, -100.0);
    r.position(r.brA); r.position(r.brB);
    r.pB.drop();
    r.brB.setNoPhoneWindow(0.0, 3600.0);
    const std::vector<uint8_t> obj = randomBytes(900, 311);
    r.send(62, kKindText, obj, {900});
    r.runUntilDone();
    CHECK(r.pA.done == DONE_DELIVERED, "senza telefono ma dentro la finestra l'offerta e' accettata e il mittente ha la sua conferma (%d)", r.pA.done);
    CHECK(r.pB.rxEvents == 0, "il telefono non c'e': nessun E_RX ancora");
    r.pB.back();
    auto avanti = [&](double sec) { const double end = r.w.t + sec; g_cond = [&r, end] { return r.w.t >= end; }; r.w.run(end + 1, condStop); };
    avanti(15.0);
    CHECK(r.pB.rxEvents == 1 && r.pB.firstMissing() == obj.size() && r.pB.rx == obj, "ricollegato il telefono la scheda gli passa l'oggetto, identico");
    bool tenuto = false; for (const auto& l : r.pB.logs) if (l.find("lo tengo fino a") != std::string::npos) tenuto = true;
    CHECK(tenuto, "il registro dice che l'oggetto e' tenuto in attesa del telefono");
  }
  {   // fuori dalla finestra (o senza finestra) senza telefono non si accetta, come prima: gia' provato dal caso 7; qui la finestra scaduta
    Rig r(32, -100.0);
    r.position(r.brA); r.position(r.brB);
    r.pB.drop();
    r.brB.setNoPhoneWindow(0.0, 0.001);
    const std::vector<uint8_t> obj = randomBytes(300, 321);
    r.send(63, kKindText, obj, {300});
    r.runUntilDone(2 * 3600.0);
    CHECK(r.pA.done == DONE_FAILED && r.pB.rxEvents == 0, "finestra gia' scaduta: senza telefono non si accetta (%d)", r.pA.done);
  }
  // 10h. avviso a R5 saltato se il destinatario e' noto in Dati (23/12/2026)
  {
    struct DAsk { int calls = 0; bool skip = true; static bool fn(const char*, uint8_t, uint32_t, void* c) { static_cast<DAsk*>(c)->calls++; return true; } static bool sk(const char*, void* c) { return static_cast<DAsk*>(c)->skip; } };
    DAsk d; Rig r(33, -100.0); r.position(r.brA); r.position(r.brB);
    r.brA.setDirectAskHook(&DAsk::fn, &d); r.brA.setDirectSkipHook(&DAsk::sk, &d);
    const std::vector<uint8_t> obj = randomBytes(200, 331);
    r.send(64, kKindText, obj, {200});
    CHECK(d.calls == 0 && r.pA.beginOk == 1 && r.pA.errs.empty(), "destinatario noto in Dati: nessun avviso a R5, il BEGIN parte subito (avvisi %d)", d.calls);
    bool lg = false; for (const auto& l : r.pA.logs) if (l.find("avviso a R5 saltato") != std::string::npos) lg = true;
    CHECK(lg, "il registro dice che l'avviso e' saltato");
    DAsk d2; d2.skip = false; Rig r2(34, -100.0); r2.position(r2.brA); r2.position(r2.brB);
    r2.brA.setDirectAskHook(&DAsk::fn, &d2); r2.brA.setDirectSkipHook(&DAsk::sk, &d2);
    r2.send(65, kKindText, obj, {200});
    CHECK(d2.calls == 1 && r2.pA.beginOk == 0 && r2.pA.errs.size() == 1 && r2.pA.errs[0] == ERR_ASKING, "destinatario non noto: l'avviso parte come prima");
  }
  // 10i. stato della ricezione verso l'app (E_RXSTATE, 24/12/2026): esce a ogni cambiamento e si rimanda dopo il saluto del telefono (il riavvio fa cadere il Bluetooth)
  {
    Rig r(70, -100.0); r.position(r.brA); r.position(r.brB);
    r.brB.setRxState(1, 4, "IU5HJU", "IMG 15KB"); r.brB.poll(r.w.t);
    CHECK(r.pB.rxstates.size() == 1 && r.pB.rxstates[0].size() == 2 + 1 + 1 + 6 + 1 + 8 && r.pB.rxstates[0][1] == 1 && r.pB.rxstates[0][2] == 4 && r.pB.rxstates[0][3] == 6, "E_RXSTATE: fase 1, 4 s al SI, mittente e descrizione (%zu eventi)", r.pB.rxstates.size());
    const size_t n0 = r.pB.rxstates.size(); r.brB.poll(r.w.t);
    CHECK(r.pB.rxstates.size() == n0, "senza cambiamenti non si rimanda");
    r.brB.setRxState(4, 40, "IU5HJU", ""); r.brB.poll(r.w.t);
    CHECK(r.pB.rxstates.size() == n0 + 1 && r.pB.rxstates.back()[1] == 4 && r.pB.rxstates.back()[2] == 40, "fase 4: ricevo 40%%");
    const uint8_t hello[] = {C_HELLO, 1}; r.brB.onCommand(hello, sizeof hello); r.brB.poll(r.w.t);
    CHECK(r.pB.rxstates.size() == n0 + 2 && r.pB.rxstates.back()[1] == 4, "dopo il saluto del telefono lo stato si rimanda");
  }
  // 10j. posizione realmente trasmessa verso l'app (E_POSTX, 25/12/2026)
  {
    Rig r(71, -100.0); r.position(r.brA); r.position(r.brB);
    r.brB.posTx(0, true, 438753300, 110308700); r.brB.poll(r.w.t);
    CHECK(r.pB.postx.size() == 1 && r.pB.postx[0].size() == 11 && r.pB.postx[0][1] == 0 && r.pB.postx[0][2] == 1, "E_POSTX: beacon a R10, forma GPS, 11 byte");
    const uint8_t* e = r.pB.postx[0].data(); const int32_t la = static_cast<int32_t>((uint32_t(e[3]) << 24) | (uint32_t(e[4]) << 16) | (uint32_t(e[5]) << 8) | e[6]);
    CHECK(la == 438753300, "la latitudine arriva uguale (%d)", la);
    r.brB.poll(r.w.t); CHECK(r.pB.postx.size() == 1, "non si ripete");
    r.brB.posTx(1, false, -337000000, -706000000); r.brB.poll(r.w.t);
    const uint8_t* g = r.pB.postx.back().data(); const int32_t lo = static_cast<int32_t>((uint32_t(g[7]) << 24) | (uint32_t(g[8]) << 16) | (uint32_t(g[9]) << 8) | g[10]);
    CHECK(r.pB.postx.size() == 2 && g[1] == 1 && g[2] == 0 && lo == -706000000, "voce a R5, locatore, longitudine negativa (%d)", lo);
  }
  // 10k. stazioni sentite verso l'app (E_HEARD, 25/12/2026): una per giro, diretta o solo via nodo
  {
    Rig r(72, -100.0); r.position(r.brA); r.position(r.brB);
    r.brB.heard(0, false, true, 438753300, 110308700, -97, 6, 10, "IZ5FSN");
    r.brB.heard(1, true, false, 438000000, 110000000, -110, -3, 5, "IK5PWR");
    r.brB.poll(r.w.t); CHECK(r.pB.heardEv.size() == 1, "una stazione sentita per giro (%zu)", r.pB.heardEv.size());
    r.brB.poll(r.w.t); CHECK(r.pB.heardEv.size() == 2, "la seconda al giro dopo");
    const auto& e = r.pB.heardEv[0], &f = r.pB.heardEv[1];
    CHECK(e[1] == 0 && e[2] == 0 && e[3] == 1 && static_cast<int8_t>(e[12]) == -97 && static_cast<int8_t>(e[13]) == 6 && e[14] == 10 && e[15] == 6 && std::string(e.begin() + 16, e.end()) == "IZ5FSN", "beacon R10 diretto, GPS, RSSI -97, SNR 6, R10, IZ5FSN");
    CHECK(f[1] == 1 && f[2] == 1 && f[3] == 0 && std::string(f.begin() + 16, f.end()) == "IK5PWR", "voce R5 solo via nodo, locatore, IK5PWR");
    for (int i = 0; i < 12; i++) r.brB.heard(0, false, true, 1, 2, -100, 0, 10, "AA1AA");
    int n0 = static_cast<int>(r.pB.heardEv.size()); for (int i = 0; i < 12; i++) r.brB.poll(r.w.t);
    CHECK(static_cast<int>(r.pB.heardEv.size()) - n0 == 8, "la coda tiene 8 stazioni, le piu' vecchie si perdono (%d)", static_cast<int>(r.pB.heardEv.size()) - n0);
  }
  // 10e2. con l'MTU negoziato i pezzi verso il telefono sono grandi: meno notifiche, stesso oggetto (23/12/2026)
  for (size_t cm : {static_cast<size_t>(48), static_cast<size_t>(172)}) {
    Rig r(40 + static_cast<uint64_t>(cm), -100.0);
    r.position(r.brA); r.position(r.brB);
    r.pB.rxChunkSize = cm;
    const std::vector<uint8_t> obj = randomBytes(7228, 411 + cm);
    r.send(66, kKindImage, obj, {2400, 4800, 7228});
    r.runUntilDone(); r.a.returnToRendezvous(r.w.t); r.settleB();          // come main_mobile.cpp: il mittente, finito l'invio, torna subito a R10; il ricevente resta sul gradino dei dati finche' non lo porta qualcuno
    std::printf("pezzi da %zu byte: %d notifiche per 7228 byte\n", cm, r.pB.chunksIn);
    CHECK(r.pB.rx == obj && r.pB.firstMissing() == obj.size(), "pezzi da %zu byte: l'oggetto arriva identico", cm);
    CHECK(r.pB.chunksIn <= static_cast<int>((7228 + cm - 1) / cm) + 2, "pezzi da %zu byte: %d notifiche", cm, r.pB.chunksIn);
    if (cm == 172) {                                                       // tre spunte per le immagini: il telefono di B ha confermato (C_RX_ACK) -> OBJ_PHONE in aria -> E_OBJ_PHONE al telefono di A
      g_cond = [&r] { return !r.pA.objPhones.empty(); };
      r.w.run(r.w.t + 40.0, condStop);
      CHECK(r.pA.objPhones.size() == 1 && r.pA.objPhones[0].size() == 1 + 4 + 1 + 6, "il telefono di A riceve E_OBJ_PHONE (%zu)", r.pA.objPhones.size());
      if (!r.pA.objPhones.empty()) {
        const auto& e = r.pA.objPhones[0]; const uint32_t cr = (uint32_t(e[1]) << 24) | (uint32_t(e[2]) << 16) | (uint32_t(e[3]) << 8) | e[4];
        CHECK(cr == img::crc32(obj.data(), obj.size(), 0) && std::string(e.begin() + 6, e.end()) == "IK5XYZ", "il CRC e' quello dell'immagine e chi conferma e' il destinatario (%08x)", cr);
      }
    }
  }
  // 10f. consegna al telefono con notifiche rifiutate o perse (23/12/2026: foto con doppia spunta del mittente e niente nell'app; log «data_out fuori ordine»)
  {
    Rig r(21, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(7228, 211);
    r.pB.chunkFail = 12; r.pB.chunkLose = 3; r.pB.autoAck = false;
    r.send(60, kKindImage, obj, {2400, 4800, 7228});
    r.runUntilDone();
    auto avanti = [&](double sec) { const double end = r.w.t + sec; g_cond = [&r, end] { return r.w.t >= end; }; r.w.run(end + 1, condStop); };
    avanti(20.0);
    const size_t mancante = r.pB.firstMissing();
    CHECK(r.pB.rxEvents == 1 && mancante < obj.size(), "tre notifiche perse in silenzio: l'oggetto arriva bucato (primo pezzo mancante a %zu di %zu)", mancante, obj.size());
    CHECK(r.brB.rxBusy(), "l'oggetto resta nella scheda finche' il telefono non conferma");
    const uint8_t rq[6] = {C_RX_FROM, static_cast<uint8_t>(r.pB.rxObj >> 8), static_cast<uint8_t>(r.pB.rxObj & 255), static_cast<uint8_t>(mancante >> 16), static_cast<uint8_t>(mancante >> 8), static_cast<uint8_t>(mancante)};
    r.brB.onCommand(rq, sizeof rq);
    avanti(20.0);
    CHECK(r.pB.firstMissing() == obj.size() && r.pB.rx == obj, "dopo C_RX_FROM l'oggetto arriva intero e identico (mancante a %zu)", r.pB.firstMissing());
    const uint8_t ak[3] = {C_RX_ACK, static_cast<uint8_t>(r.pB.rxObj >> 8), static_cast<uint8_t>(r.pB.rxObj & 255)};
    r.brB.onCommand(ak, 3);
    CHECK(!r.brB.rxBusy(), "con C_RX_ACK la scheda libera l'oggetto");
    bool lg = false, rt = false; for (const auto& l : r.pB.logs) { if (l.find("rimandare obj") != std::string::npos) rt = true; if (l.find("passati al telefono") == 0) lg = true; }
    CHECK(lg && rt, "il registro dice che l'app ha chiesto di rimandare e che i byte sono passati");
  }
  {   // senza conferma dal telefono (vecchia app): dopo 60 s la scheda lascia l'oggetto
    Rig r(22, -100.0);
    r.position(r.brA); r.position(r.brB);
    const std::vector<uint8_t> obj = randomBytes(900, 221);
    r.pB.autoAck = false;
    r.send(61, kKindText, obj, {900});
    r.runUntilDone();
    auto avanti = [&](double sec) { const double end = r.w.t + sec; g_cond = [&r, end] { return r.w.t >= end; }; r.w.run(end + 1, condStop); };
    avanti(20.0);
    CHECK(r.brB.rxBusy(), "senza C_RX_ACK l'oggetto e' ancora li dopo 20 s");
    avanti(50.0);
    CHECK(!r.brB.rxBusy(), "dopo 60 s senza conferma la scheda lo lascia (una vecchia app non resta bloccata)");
  }
  std::printf("firmware/v3 ponte collegato al mezzo: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
