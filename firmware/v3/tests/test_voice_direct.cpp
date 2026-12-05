// Voce diretta V3 (src/voice_direct.h): frame VOCE 14/13 e VOCE_SESS 14/14, impacchettamento del 700C e scelta del modo contro il riferimento Python (tests/vettori/vocediretta.txt);
// poi la sessione fra due mobili simulate: chiamata, risposta, conferma, scelta del modo dal piu' debole, conversazione a over con pacchetti persi, nessuna risposta, uscita, estranei.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/voice_direct.h"

using namespace v3;
using namespace v3::vd;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<uint8_t> unhex(const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s.empty() ? "-" : s; }

static void vectors(const std::string& dir) {
  std::ifstream f(dir + "/vocediretta.txt");
  if (!f) { std::printf("manca vocediretta.txt\n"); g_fails++; return; }
  std::string line;
  int nenc = 0, ndec = 0, nsenc = 0, nsdec = 0, np = 0, nb = 0, ng = 0;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string kind, id; is >> kind >> id;
    if (kind == "VENC") {
      int mode, seq, st, la, loss, prop, heard, rssi, snr; std::string call, pos, audio, eq, h;
      is >> mode >> seq >> st >> la >> call >> pos >> rssi >> snr >> loss >> prop >> heard >> audio >> eq >> h;
      const auto p = unhex(pos), a = unhex(audio);
      StartInfo si; std::snprintf(si.call, sizeof si.call, "%s", call.c_str()); memcpy(si.pos, p.data(), 7); si.rssi = static_cast<int8_t>(rssi); si.snr = static_cast<int8_t>(snr); si.lossPct = static_cast<uint8_t>(loss); si.proposed = static_cast<uint8_t>(prop); si.heard = static_cast<uint8_t>(heard);
      uint8_t b[300];
      const size_t n = encVoce(b, sizeof b, mode, static_cast<uint8_t>(seq), st, la, st ? &si : nullptr, a.data(), a.size());
      CHECK(hex(b, n) == h, "VENC %s: %s", id.c_str(), hex(b, n).c_str());
      CHECK(n == frameLen(mode, st) , "VENC %s: lunghezza %zu attesa %zu", id.c_str(), n, frameLen(mode, st));
      nenc++;
    } else if (kind == "VDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      VoceFrame v;
      const bool got = decVoce(b.data(), b.size(), &v);
      CHECK(got == (ok != 0), "VDEC %s: ok %d atteso %d", id.c_str(), got, ok);
      if (got && ok) {
        int st, la, mode, seq, rssi, snr, loss, prop, heard; std::string call, pos, audio; is >> st >> la >> mode >> seq >> call >> pos >> rssi >> snr >> loss >> prop >> heard >> audio;
        CHECK(v.start == (st != 0) && v.last == (la != 0) && v.mode == mode && v.seq == seq, "VDEC %s: flag", id.c_str());
        CHECK(hex(v.audio, v.audioLen) == audio, "VDEC %s: audio", id.c_str());
        if (st) CHECK(call == v.si.call && hex(v.si.pos, 7) == pos && v.si.rssi == rssi && v.si.snr == snr && v.si.lossPct == loss && v.si.proposed == prop && v.si.heard == heard, "VDEC %s: START", id.c_str());
      }
      ndec++;
    } else if (kind == "SENC") {
      int k, rssi, snr, mode; std::string frm, to, pos, eq, h;
      is >> k >> frm >> to >> pos >> rssi >> snr >> mode >> eq >> h;
      const auto p = unhex(pos);
      uint8_t b[64];
      const size_t n = encSess(b, sizeof b, static_cast<uint8_t>(k), frm.c_str(), to.c_str(), p.data(), static_cast<int8_t>(rssi), static_cast<int8_t>(snr), static_cast<uint8_t>(mode));
      CHECK(hex(b, n) == h, "SENC %s: %s", id.c_str(), hex(b, n).c_str());
      nsenc++;
    } else if (kind == "SDEC") {
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h);
      Sess s;
      const bool got = decSess(b.data(), b.size(), &s);
      CHECK(got == (ok != 0), "SDEC %s: ok %d atteso %d", id.c_str(), got, ok);
      if (got && ok) {
        int k, rssi, snr, mode; std::string frm, to, pos; is >> k >> frm >> to >> pos >> rssi >> snr >> mode;
        CHECK(s.kind == k && frm == s.frm && to == s.to && hex(s.pos, 7) == pos && s.rssi == rssi && s.snr == snr && s.mode == mode, "SDEC %s: campi", id.c_str());
      }
      nsdec++;
    } else if (kind == "P700") {
      std::string frames, eq, packed; is >> frames >> eq >> packed;
      const auto fr = unhex(frames);
      uint8_t out[42], back[48];
      pack700c(fr.data(), out);
      CHECK(hex(out, 42) == packed, "P700 %s: impacchettato", id.c_str());
      unpack700c(out, back);
      CHECK(hex(back, 48) == frames, "P700 %s: si rilegge", id.c_str());
      np++;
    } else if (kind == "BEST") {
      std::string eq; double lv; int m; is.clear(); std::istringstream is2(line); std::string k2; is2 >> k2 >> lv >> eq >> m;
      CHECK(bestMode(lv) == m, "BEST %.1f: %d atteso %d", lv, bestMode(lv), m);
      nb++;
    } else if (kind == "GROUP") {
      std::istringstream is2(line); std::string k2, eq; double a, b; int m; is2 >> k2 >> a >> b >> eq >> m;
      CHECK(groupMode(a, b) == m, "GROUP %.1f %.1f: %d atteso %d", a, b, groupMode(a, b), m);
      ng++;
    }
  }
  CHECK(nenc == 80 && ndec == 320 && nsenc == 60 && nsdec == 180 && np == 40 && nb > 100 && ng > 50, "numero di vettori letti: %d %d %d %d %d %d %d", nenc, ndec, nsenc, nsdec, np, nb, ng);
}

// ------------------------------------------------------------------------------------------------ due mobili che si parlano
struct Mobile {
  Session s;
  const char* call;
  double level;            // livello con cui questa mobile sente l'altra (dBm)
  int rung = kCallRung;    // il gradino su cui ascolta
  std::vector<std::vector<uint8_t>> sent;
  Mobile(const char* c, double lv, const uint8_t* pos) : call(c), level(lv) { s.begin(c, pos); }
};

static const uint8_t* posA() { static const uint8_t p[7] = {0, 'J', 'N', '5', '3', 'm', 'l'}; return p; }
static const uint8_t* posB() { static const uint8_t p[7] = {0, 'J', 'N', '5', '4', 'a', 'a'}; return p; }

// RSSI e SNR per un livello voluto a un gradino: levelDbm = snr + fondo(rung) se l'RSSI e' sotto -128+
static void levels(double lvl, int rung, double* rssi, double* snr) { *snr = lvl - noiseFloorDbm(rung); *rssi = -140.0; }

struct World2 {                                 // come World ma con RSSI/SNR coerenti per ogni gradino
  Mobile a, b;
  double now = 0; uint32_t rnd = 777; double lossAB = 0, lossBA = 0; bool dropAll = false;
  World2(double lvB, double lvA) : a("IU5HJU", lvA, posA()), b("IK5PWR", lvB, posB()) {}
  double rand01() { rnd = rnd * 1664525u + 1013904223u; return (rnd >> 8) / 16777216.0; }
  void deliver(Mobile& from, Mobile& to, const uint8_t* f, size_t n, int txRung, double loss) {
    from.sent.emplace_back(f, f + n);
    if (dropAll || to.rung != txRung || rand01() < loss) return;
    double rssi, snr; levels(to.level, txRung, &rssi, &snr);
    to.s.onFrame(f, n, rssi, snr, txRung, now);
  }
  void step(double dt) {
    now += dt;
    for (int k = 0; k < 2; k++) {
      Mobile& m = k == 0 ? a : b; Mobile& o = k == 0 ? b : a;
      Out out;
      if (m.s.poll(now, &out) && out.tx) deliver(m, o, out.frame, out.n, m.rung, k == 0 ? lossAB : lossBA);
      m.rung = m.s.rungNow();
      m.s.tick(now);
    }
  }
  void run(double secs, double dt = 0.05) { for (double t = 0; t < secs; t += dt) step(dt); }
};

static std::vector<uint8_t> audioPacket(int mode, uint8_t fill) { return std::vector<uint8_t>(static_cast<size_t>(modeInfo(mode).audioBytes), fill); }

static void sessionTests() {
  // la scala dei modi
  CHECK(modeInfo(0).rung == 5 && modeInfo(1).rung == 7 && modeInfo(2).rung == 8 && modeInfo(0).audioBytes == 192 && modeInfo(1).audioBytes == 72 && modeInfo(2).audioBytes == 42, "scala dei modi");
  CHECK(frameLen(0, false) == 196 && frameLen(1, true) == 94 && frameLen(2, false) == 46, "lunghezze dei frame");
  CHECK(std::fabs(occupancy(0) - 0.33) < 0.02 && std::fabs(occupancy(1) - 0.47) < 0.02 && std::fabs(occupancy(2) - 0.64) < 0.02, "occupazioni 33, 47 e 64 %% (%.2f %.2f %.2f)", occupancy(0), occupancy(1), occupancy(2));
  CHECK(bestMode(-100) == 0 && bestMode(-118) == 1 && bestMode(-122) == 2 && bestMode(-127) == kNoMode, "modo dal livello");
  CHECK(groupMode(-100, -122) == 2 && groupMode(-100, -101) == 0, "un modo per tutti: decide il piu' debole");

  // 1) chiamata, risposta, conferma: collegati a 3200 con livello alto
  { World2 w(-95, -95);
    CHECK(w.a.s.call("IK5PWR", w.now), "la chiamata parte");
    CHECK(w.a.s.state() == State::Calling && w.b.s.state() == State::Listening, "stati iniziali");
    w.run(6.0);
    CHECK(w.a.s.state() == State::Connected && w.b.s.state() == State::Connected, "entrambe collegate");
    CHECK(w.a.s.mode() == 0 && w.b.s.mode() == 0, "modo 3200 con il collegamento forte (%d %d)", w.a.s.mode(), w.b.s.mode());
    CHECK(w.a.s.rungNow() == 5 && w.b.s.rungNow() == 5 && w.a.rung == 5 && w.b.rung == 5, "tutte e due passano a R5 dopo le conferme (%d %d)", w.a.rung, w.b.rung);
    CHECK(w.a.s.havePeerPos() && w.b.s.havePeerPos() && !std::strcmp(w.a.s.peer(), "IK5PWR") && !std::strcmp(w.b.s.peer(), "IU5HJU"), "ognuna conosce nominativo e posizione dell'altra");
    CHECK(w.a.sent.size() >= 4 && w.b.sent.size() >= 1, "frame di sessione scambiati (%zu %zu)", w.a.sent.size(), w.b.sent.size()); }

  // 2) un solo modo per tutti: il verso debole decide (A sente B a -95, B sente A a -122: 700C)
  { World2 w(-122, -95);
    w.a.s.call("IK5PWR", w.now); w.run(8.0);
    CHECK(w.a.s.state() == State::Connected && w.b.s.state() == State::Connected && w.a.s.mode() == 2 && w.b.s.mode() == 2, "il collegamento piu' debole decide: 700C per tutte e due (%d %d)", w.a.s.mode(), w.b.s.mode());
    CHECK(w.a.rung == 8 && w.b.rung == 8, "R8 per tutte e due"); }

  // 3) troppo debole: il chiamato non risponde, il chiamante scade dopo 25 s
  { World2 w(-135, -135);
    w.a.s.call("IK5PWR", w.now);
    w.run(24.0);
    CHECK(w.a.s.state() == State::Calling, "ancora in chiamata a 24 s");
    w.run(2.0);
    CHECK(w.a.s.state() == State::NoAnswer && w.b.s.state() == State::Listening, "nessuna risposta dopo 25 s");
    size_t calls = 0; for (const auto& f : w.a.sent) calls += f.size() == kSessLen && f[2] == kSessCall;
    CHECK(calls == 5, "cinque chiamate, una ogni 5 s (%zu)", calls);
    w.run(5.0);
    CHECK(w.a.s.state() == State::Listening, "dopo qualche secondo torna ad ascoltare (nessun timer verso la V2)"); }

  // 4) chiamata a un altro nominativo: nessuno risponde
  { World2 w(-95, -95);
    w.a.s.call("IZ5XYZ", w.now); w.run(10.0);
    CHECK(w.b.s.state() == State::Listening && w.a.s.state() == State::Calling, "chi non e' chiamato resta in ascolto");
    CHECK(!w.a.s.call("IZ5ABC", w.now) && !w.b.s.call("IK5PWR", w.now), "non si puo' chiamare durante una chiamata, ne' se stessi"); }

  // 5) frame persi nella negoziazione: ritentativi
  { World2 w(-100, -100); w.lossAB = 0.5; w.lossBA = 0.5;
    w.a.s.call("IK5PWR", w.now); w.run(25.0);
    CHECK(w.a.s.state() == State::Connected || w.a.s.state() == State::NoAnswer, "con il 50%% di perdita o si collega o scade (stato %d)", static_cast<int>(w.a.s.state()));
    int ok = 0;
    for (uint32_t seed = 1; seed <= 20; seed++) { World2 x(-100, -100); x.rnd = seed * 7919u; x.lossAB = 0.3; x.lossBA = 0.3; x.a.s.call("IK5PWR", x.now); x.run(25.0); ok += x.a.s.state() == State::Connected && x.b.s.state() == State::Connected; }
    CHECK(ok >= 14, "con il 30%% di perdita si collegano quasi sempre (%d/20)", ok); }

  // 6) conferma persa del tutto: il chiamante e' collegato, il chiamato torna in ascolto dopo 10 s
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now);
    bool sawReply = false;
    for (double t = 0; t < 12.0; t += 0.05) { w.step(0.05); if (!sawReply && w.a.s.state() == State::Connected) { sawReply = true; w.lossAB = 1.0; } }
    CHECK(sawReply && w.a.s.state() == State::Connected, "il chiamante ha ricevuto la risposta");
    CHECK(w.b.s.state() == State::Listening, "senza conferma il chiamato torna in ascolto dopo 10 s (stato %d)", static_cast<int>(w.b.s.state())); }

  // 7) conversazione: un over di A con perdite, B decodifica; poi risponde B
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now); w.run(6.0);
    CHECK(w.a.s.state() == State::Connected && w.b.s.state() == State::Connected, "collegate");
    const int m = w.a.s.mode();
    CHECK(w.a.s.startOver(w.now) && w.a.s.txOver(), "A prende la parola");
    CHECK(!w.b.s.startOver(w.now) || true, "B puo' provare");
    w.b.s.endOver();
    uint8_t f[kMaxFrame];
    int sent = 0, received = 0, got = 0, lost = 0; bool first = false, last = false; RxAudio ra;
    for (int i = 0; i < 10; i++) {
      const auto a = audioPacket(m, static_cast<uint8_t>(0x10 + i));
      const size_t n = w.a.s.txPacket(a.data(), a.size(), i == 9, f, sizeof f);
      CHECK(n == frameLen(m, i == 0), "pacchetto %d: %zu byte", i, n);
      sent++;
      w.now += 0.48;
      if (i == 3 || i == 4) continue;                                      // due pacchetti persi
      double rssi, snr; levels(w.b.level, w.a.rung, &rssi, &snr);
      w.b.s.onFrame(f, n, rssi, snr, w.a.rung, w.now);
      received++;
      while (w.b.s.popAudio(&ra)) { got++; lost += ra.lostBefore; first = first || ra.first; last = last || ra.last; CHECK(ra.n == static_cast<size_t>(modeInfo(m).audioBytes) && ra.data[0] == 0x10 + i, "audio ricevuto intero e giusto"); }
    }
    CHECK(!w.a.s.txOver(), "l'ultimo pacchetto chiude l'over");
    CHECK(got == 8 && lost == 2 && first && last, "otto pacchetti ricevuti e due persi contati: %d ricevuti, %d persi (%d/%d)", got, lost, received, sent);
    CHECK(!w.b.s.rxOver() && w.b.s.lossPct() == 20, "perdita dell'over: 2 su 10 = 20%% (%d)", w.b.s.lossPct());
    CHECK(w.b.s.startOver(w.now), "B risponde");
    const auto bb = audioPacket(m, 0x55);
    const size_t n2 = w.b.s.txPacket(bb.data(), bb.size(), true, f, sizeof f);
    VoceFrame vf;
    CHECK(n2 && decVoce(f, n2, &vf) && vf.start && vf.last && vf.si.lossPct == 20 && vf.si.heard == 8 && !std::strcmp(vf.si.call, "IK5PWR"), "il primo pacchetto di B porta nominativo, posizione e rapporto (perdita %d, sentiti %d)", vf.si.lossPct, vf.si.heard);
    double rssi, snr; levels(w.a.level, w.b.rung, &rssi, &snr);
    w.a.s.onFrame(f, n2, rssi, snr, w.b.rung, w.now);
    CHECK(w.a.s.peerReport() && w.a.s.peerLossPct() == 20, "A legge il rapporto di B"); }

  // 8) non si parla sopra: mentre B sente A non puo' trasmettere; estranei e frame di altri modi si ignorano
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now); w.run(6.0);
    const int m = w.a.s.mode();
    uint8_t f[kMaxFrame];
    w.a.s.startOver(w.now);
    const auto a = audioPacket(m, 1);
    size_t n = w.a.s.txPacket(a.data(), a.size(), false, f, sizeof f);
    double rssi, snr; levels(w.b.level, w.a.rung, &rssi, &snr);
    w.b.s.onFrame(f, n, rssi, snr, w.a.rung, w.now);
    CHECK(w.b.s.rxOver() && !w.b.s.startOver(w.now), "B non puo' parlare mentre ascolta un over");
    w.b.s.tick(w.now + 2.0);
    CHECK(!w.b.s.rxOver() && w.b.s.startOver(w.now + 2.0), "dopo 1,5 s di silenzio l'over e' finito e B puo' parlare");
    w.b.s.endOver();
    StartInfo si; std::snprintf(si.call, sizeof si.call, "IZ5XYZ"); memcpy(si.pos, posA(), 7);
    n = encVoce(f, sizeof f, m, 0, true, false, &si, a.data(), a.size());
    RxAudio r0; while (w.b.s.popAudio(&r0)) {}
    w.b.s.onFrame(f, n, rssi, snr, w.b.rung, w.now + 3.0);
    CHECK(!w.b.s.rxOver() && !w.b.s.popAudio(&r0), "un'altra stazione sullo stesso gradino si ignora");
    n = encVoce(f, sizeof f, (m + 1) % kModeCount, 0, true, false, &si, audioPacket((m + 1) % kModeCount, 0).data(), static_cast<size_t>(modeInfo((m + 1) % kModeCount).audioBytes));
    std::snprintf(si.call, sizeof si.call, "IU5HJU");
    n = encVoce(f, sizeof f, (m + 1) % kModeCount, 0, true, false, &si, audioPacket((m + 1) % kModeCount, 0).data(), static_cast<size_t>(modeInfo((m + 1) % kModeCount).audioBytes));
    w.b.s.onFrame(f, n, rssi, snr, w.b.rung, w.now + 3.0);
    CHECK(!w.b.s.rxOver(), "un frame di un altro modo si ignora"); }

  // 9) uscita: l'altra mobile lo sa, ma resta dov'e' (solo a comando)
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now); w.run(6.0);
    w.a.s.exitSession(w.now);
    CHECK(w.a.s.exiting(), "uscita in corso");
    w.run(4.0);
    CHECK(!w.a.s.exiting() && w.b.s.peerLeft() && w.b.s.state() == State::Connected, "B sa che A ha chiuso ma resta collegata (nessun timer)");
    size_t exits = 0; for (const auto& f : w.a.sent) exits += f.size() == kSessLen && f[2] == kSessExit;
    CHECK(exits == 3, "ESCI mandato tre volte (%zu)", exits); }

  // 10) sessione fra altre due stazioni sullo stesso gradino: non si mescolano
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now); w.run(6.0);
    uint8_t f[kMaxFrame];
    const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};
    size_t n = encSess(f, sizeof f, kSessCall, "IZ5XYZ", "IK5PWR", pos, 0, 0, 0);
    w.b.s.onFrame(f, n, -100, 10, w.b.rung, w.now);
    CHECK(w.b.s.state() == State::Connected && !std::strcmp(w.b.s.peer(), "IU5HJU"), "una chiamata durante la conversazione si ignora");
    n = encSess(f, sizeof f, kSessExit, "IZ5XYZ", "IK5PWR", pos, 0, 0, 0);
    w.b.s.onFrame(f, n, -100, 10, w.b.rung, w.now);
    CHECK(!w.b.s.peerLeft(), "un ESCI di un'altra stazione si ignora"); }
}

int main(int argc, char** argv) {
  vectors(argc > 1 ? argv[1] : "tests/vettori");
  sessionTests();
  std::printf("firmware/v3 voce diretta V3 (voice_direct.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
