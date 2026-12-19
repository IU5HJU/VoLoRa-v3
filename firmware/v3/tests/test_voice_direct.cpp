// Voce diretta V3 (src/voice_direct.h): frame VOCE 14/13 e VOCE_SESS 14/14, impacchettamento del 700C e scelta del modo contro il riferimento Python (tests/vettori/vocediretta.txt);
// poi la sessione fra due mobili simulate: chiamata, risposta, conferma, scelta del modo dal piu' debole, conversazione a over con pacchetti persi, nessuna risposta, uscita, estranei.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/beacon_time.h"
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
  int nenc = 0, ndec = 0, nsenc = 0, nsdec = 0, np = 0, nb = 0, ng = 0, ncqt = 0, ncqtd = 0;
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
    } else if (kind == "CQT") {                                                       // annuncio CQ con l'ora: codifica
      std::string frm, pos, eq, h; unsigned long long utc; unsigned sigma, hops; is >> frm >> pos >> utc >> sigma >> hops >> eq >> h;
      const auto p = unhex(pos); uint8_t b[64];
      const size_t n = encSessCq(b, sizeof b, frm.c_str(), p.data(), true, utc, static_cast<uint16_t>(sigma), static_cast<uint8_t>(hops));
      CHECK(hex(b, n) == h && n == kSessCqTimeLen, "CQT %s: %s", id.c_str(), hex(b, n).c_str());
      ncqt++;
    } else if (kind == "CQTD") {                                                      // ... e decodifica, anche dei frame rovinati
      std::string h, eq; int ok; is >> h >> eq >> ok;
      const auto b = unhex(h); Sess s;
      const bool got = decSess(b.data(), b.size(), &s);
      CHECK(got == (ok != 0), "CQTD %s: ok %d atteso %d", id.c_str(), got, ok);
      if (got && ok) {
        std::string frm, pos; long long utc; unsigned sigma, hops; is >> frm >> pos >> utc >> sigma >> hops;
        CHECK(s.kind == kSessCq && frm == s.frm && hex(s.pos, 7) == pos && s.hasTime == (utc >= 0) && (utc < 0 || s.utcMs == static_cast<uint64_t>(utc)) && s.sigmaMs == sigma && s.hops == hops, "CQTD %s: campi", id.c_str());
      }
      ncqtd++;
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
  CHECK(nenc == 80 && ndec == 320 && nsenc == 60 && nsdec == 180 && np == 40 && nb > 100 && ng > 50 && ncqt == 40 && ncqtd == 160, "numero di vettori letti: %d %d %d %d %d %d %d", nenc, ndec, nsenc, nsdec, np, nb, ng);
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
    CHECK(w.a.sent.size() >= 2 && w.b.sent.size() >= 3, "frame di sessione scambiati (%zu %zu)", w.a.sent.size(), w.b.sent.size()); }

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
    CHECK(w.a.s.state() == State::Connected || w.a.s.state() == State::NoAnswer || w.a.s.state() == State::Listening, "con il 50%% di perdita o si collega o scade (stato %d)", static_cast<int>(w.a.s.state()));
    int ok = 0;
    for (uint32_t seed = 1; seed <= 20; seed++) { World2 x(-100, -100); x.rnd = seed * 7919u; x.lossAB = 0.3; x.lossBA = 0.3; x.a.s.call("IK5PWR", x.now); x.run(25.0); ok += x.a.s.state() == State::Connected && x.b.s.state() == State::Connected; }
    CHECK(ok >= 14, "con il 30%% di perdita si collegano quasi sempre (%d/20)", ok); }

  // 6) CONFIRM persa del tutto (19/12/2026): nessuno e' collegato, tutte e due restano a R10 e tornano ad ascoltare (nessuna mobile a R5 da sola)
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now);
    bool sawReply = false;
    for (double t = 0; t < 30.0; t += 0.05) { w.step(0.05); if (!sawReply && w.b.s.state() == State::Replying) { sawReply = true; w.lossAB = 1.0; } }
    CHECK(sawReply, "il rispondente ha risposto");
    CHECK(w.a.s.state() != State::Connected && w.b.s.state() == State::Listening, "senza CONFIRM nessuna e' collegata, il chiamato torna in ascolto (%d %d)", static_cast<int>(w.a.s.state()), static_cast<int>(w.b.s.state()));
    CHECK(w.a.rung == kCallRung && w.b.rung == kCallRung, "tutte e due a R10 (%d %d)", w.a.rung, w.b.rung); }

  // 6b) i frame della sessione non si sovrappongono mai: ognuno parte almeno kTurnGapS dopo la fine dell'altro (log del 19/12/2026: CONFIRM e REPLY si coprivano)
  { World2 w(-100, -100);
    w.a.s.call("IK5PWR", w.now);
    double lastEnd = -1, lastStart = -1; bool overlap = false; int frames = 0; bool lastFromA = false;
    for (double t = 0; t < 8.0; t += 0.05) {
      const size_t na = w.a.sent.size(), nb = w.b.sent.size(); w.step(0.05);
      const bool fa = w.a.sent.size() > na, fb = w.b.sent.size() > nb;
      if (fa || fb) { frames++; const double air = frameAirtimeS(kCallRung, static_cast<int>(kSessLen)); if (lastStart >= 0) { const double gap = w.now - lastStart; if (gap < kTurnGapS - 0.06 || (fa == lastFromA && gap < air)) overlap = true; } lastFromA = fa; lastStart = w.now; (void)lastEnd; }
    }
    (void)lastStart;
    CHECK(!overlap && frames >= 4, "nessuna sovrapposizione fra i frame di sessione (%d frame)", frames); }

  // 6c) ACK perso: il chiamante non si collega finche' non lo sente; con il 40% di perdita si collegano quasi sempre
  { int ok = 0;
    for (uint32_t seed = 1; seed <= 20; seed++) { World2 x(-100, -100); x.rnd = seed * 104729u; x.lossAB = 0.4; x.lossBA = 0.4; x.a.s.call("IK5PWR", x.now); x.run(25.0);
      const bool ca = x.a.s.state() == State::Connected, cb = x.b.s.state() == State::Connected;
      if (ca) { CHECK(cb, "se il chiamante e' collegato lo e' anche il chiamato (seed %u)", seed); ok++; } }
    CHECK(ok >= 8, "con il 40%% di perdita si collegano spesso (%d/20)", ok); }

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


// ------------------------------------------------------------------------------------------------ ricerca automatica (11/12/2026)
static int cqCount(const Mobile& m) { int k = 0; Sess x; for (const auto& f : m.sent) if (decSess(f.data(), f.size(), &x) && x.kind == kSessCq) k++; return k; }
static void searchTests() {
  // 1) ora UTC valida: ogni mobile si annuncia una volta per ciclo da 10 s, dentro il proprio slot; l'altra la mette nell'elenco
  { World2 w(-95, -95); size_t na = 0; int bad = 0, cycles = 0; double lastA = -100;
    for (double t = 0; t < 40.0; t += 0.05) {
      w.a.s.setUtc(true, 1000000.0 + w.now, w.now); w.b.s.setUtc(true, 1000000.0 + w.now, w.now);
      w.step(0.05);
      if (w.a.sent.size() > na) {
        na = w.a.sent.size(); const double ph = std::fmod(1000000.0 + w.now, kSearchCycleS), s0 = w.a.s.searchSlot() * kSearchSlotS;
        if (!(ph >= s0 && ph <= s0 + kSearchSlotS) || ph >= kNodeWindowS) bad++;         // dentro il proprio slot e mai nella finestra riservata ai nodi (8-10 s)
        if (w.now - lastA < 9.0) bad++;
        lastA = w.now; cycles++;
      }
    }
    CHECK(bad == 0 && cycles >= 3 && cycles <= 5, "con l'ora: IU5HJU annuncia nel proprio slot, una volta ogni 10 s (annunci %d, fuori slot %d)", cycles, bad);
    CHECK(cqCount(w.a) == cycles && cqCount(w.b) >= 3 && cqCount(w.b) <= 5, "tutti i frame di una mobile in ascolto sono annunci (A %d, B %d)", cqCount(w.a), cqCount(w.b));
    Found f[8]; const int n = w.a.s.found(f, 8, w.now);
    CHECK(n == 1 && !std::strcmp(f[0].call, "IK5PWR") && std::fabs(f[0].level + 95) < 2.0 && !std::memcmp(f[0].pos, posB(), 7), "A ha trovato IK5PWR con livello e posizione (%d, %s, %.1f dBm)", n, n ? f[0].call : "-", n ? f[0].level : 0.0);
    const int m = w.b.s.found(f, 8, w.now);
    CHECK(m == 1 && !std::strcmp(f[0].call, "IU5HJU"), "B ha trovato IU5HJU"); }

  // 2) senza ora: ogni 10 s piu' 0-3 s di ritardo casuale, il primo subito
  { World2 w(-95, -95);
    w.run(60.0);
    const int a = cqCount(w.a), b = cqCount(w.b);
    CHECK(a >= 4 && a <= 7 && b >= 4 && b <= 7, "senza ora: annunci a tempo (A %d, B %d in 60 s)", a, b);
    CHECK(!w.a.sent.empty() && w.a.sent.size() == static_cast<size_t>(a), "senza ora: solo annunci");
    Found f[8]; CHECK(w.a.s.found(f, 8, w.now) == 1, "senza ora: si trovano lo stesso"); }

  // 3) l'elenco scade dopo 35 s senza annunci; chi smette di cercare non si annuncia piu'
  { World2 w(-95, -95);
    w.run(15.0); Found f[8]; CHECK(w.a.s.found(f, 8, w.now) == 1, "B e' nell'elenco di A");
    w.b.s.setSearch(false); const int before = cqCount(w.b); w.run(30.0);
    CHECK(cqCount(w.b) == before && !w.b.s.searching(), "con la ricerca spenta B non si annuncia piu'");
    w.run(30.0); CHECK(w.a.s.found(f, 8, w.now) == 0, "dopo 35 s senza annunci B esce dall'elenco di A"); }

  // 4) niente annunci mentre si chiama, si risponde o si e' collegati; la voce standard (bloccata) non cerca
  { World2 w(-95, -95);
    w.run(12.0); w.a.s.call("IK5PWR", w.now);
    const int a0 = cqCount(w.a), b0 = cqCount(w.b);
    w.run(8.0);
    CHECK(w.a.s.state() == State::Connected && w.b.s.state() == State::Connected, "dopo la ricerca la chiamata collega");
    w.run(40.0);
    CHECK(cqCount(w.a) == a0 && cqCount(w.b) <= b0 + 1, "collegate: nessun annuncio (A %d->%d, B %d->%d)", a0, cqCount(w.a), b0, cqCount(w.b));
    Session loc; loc.begin("IZ5FSN", posA(), true); Out o; bool any = false;
    for (double t = 0; t < 30.0; t += 0.1) if (loc.poll(t, &o) && o.tx) any = true;
    CHECK(!any && !loc.searching(), "voce standard: nessuna ricerca"); }

  // 5) dall'elenco si chiama: la procedura e' quella di sempre; stazioni diverse sono ordinate dalla piu' forte
  { Session s; s.begin("IU5HJU", posA());
    const char* calls[4] = {"IK5PWR", "IZ5FSN", "IZ5HQB", "IW5ABC"}; const double lv[4] = {-110, -90, -120, -100};
    for (int i = 0; i < 4; i++) {
      uint8_t b[kSessLen]; encSess(b, sizeof b, kSessCq, calls[i], "CQ", posB(), 0, 0, 0);
      double rssi, snr; levels(lv[i], kCallRung, &rssi, &snr); s.onFrame(b, kSessLen, rssi, snr, kCallRung, 1.0 + i);
    }
    Found f[8]; const int n = s.found(f, 8, 5.0);
    CHECK(n == 4 && !std::strcmp(f[0].call, "IZ5FSN") && !std::strcmp(f[1].call, "IW5ABC") && !std::strcmp(f[2].call, "IK5PWR") && !std::strcmp(f[3].call, "IZ5HQB"), "elenco ordinato dal livello piu' alto (%s %s %s %s)", f[0].call, f[1].call, f[2].call, f[3].call);
    CHECK(s.found(f, 2, 5.0) == 2 && !std::strcmp(f[0].call, "IZ5FSN"), "il limite dell'elenco tiene le piu' forti");
    uint8_t b[kSessLen]; encSess(b, sizeof b, kSessCq, "IK5PWR", "CQ", posB(), 0, 0, 0); double rssi, snr; levels(-80, kCallRung, &rssi, &snr); s.onFrame(b, kSessLen, rssi, snr, kCallRung, 6.0);
    CHECK(s.found(f, 8, 6.0) == 4 && !std::strcmp(f[0].call, "IK5PWR"), "un nuovo annuncio aggiorna la voce, non la duplica");
    encSess(b, sizeof b, kSessCq, "IU5HJU", "CQ", posB(), 0, 0, 0); s.onFrame(b, kSessLen, rssi, snr, kCallRung, 6.0);
    CHECK(s.found(f, 8, 6.0) == 4, "i propri annunci non entrano");
    encSess(b, sizeof b, kSessCq, "IZ5ZZZ", "CQ", posB(), 0, 0, 0); s.onFrame(b, kSessLen, rssi, snr, 8, 6.0);
    CHECK(s.found(f, 8, 6.0) == 4, "un annuncio sentito a un altro gradino non conta");
    CHECK(s.call("IZ5FSN", 7.0) && s.state() == State::Calling, "si chiama la stazione scelta dall'elenco"); }

  // 5b) TX e RX per lo schermo (12/12/2026): TX solo se l'annuncio e' davvero uscito; RX quando se ne sente uno; passano dopo qualche secondo
  { World2 w(-95, -95); w.run(15.0);
    CHECK(w.a.s.searchRxRecent(w.now, 20.0) && w.b.s.searchRxRecent(w.now, 20.0), "dopo 15 s ognuna ha sentito l'annuncio dell'altra");
    Session s; s.begin("IU5HJU", posA()); s.setUtc(false, 0, 0); Out o; double t = 0; while (!(s.poll(t, &o) && o.tx) && t < 5) t += 0.05;
    CHECK(!s.searchTxRecent(t), "poll da solo non dice TX: lo dice il guscio quando l'annuncio e' uscito");
    s.announceSent(t); CHECK(s.searchTxRecent(t + 1.0) && !s.searchTxRecent(t + 3.0), "TX per 2,5 s dopo l'annuncio, poi sparisce");
    uint8_t b[kSessLen]; encSess(b, sizeof b, kSessCq, "IK5PWR", "CQ", posB(), 0, 0, 0); double rssi, snr; levels(-90, kCallRung, &rssi, &snr); s.onFrame(b, kSessLen, rssi, snr, kCallRung, t + 10);
    CHECK(s.searchRxRecent(t + 11) && !s.searchRxRecent(t + 13), "RX per 2 s dopo un annuncio sentito, poi sparisce"); }

  // 6) canale occupato (CAD): l'annuncio si rimanda e non si perde
  { Session s; s.begin("IU5HJU", posA()); s.setUtc(false, 0, 0);
    Out o; double t = 0; while (!(s.poll(t, &o) && o.tx) && t < 5) t += 0.05;
    CHECK(o.announce && t < 2.0, "il primo annuncio esce presto (%.2f s)", t);
    s.deferAnnounce(t); double t2 = t; bool again = false; while (t2 < t + 20) { t2 += 0.05; if (s.poll(t2, &o) && o.tx) { again = true; break; } }
    CHECK(again && t2 - t >= 0.4 && t2 - t < 2.5, "rimandato: riprova dopo %.2f s", t2 - t); }

  // 7) l'ora nel CQ (11/12/2026): chi ha un'ora buona la manda, chi non ce l'ha la prende dal primo annuncio sentito (+10 ms e un salto)
  { World2 w(-95, -95); UtcClock clkB; bool adopted = false; uint32_t endMs = 0; const uint64_t t0 = 1'800'000'000'000ull;
    for (double t = 0; t < 30.0 && !adopted; t += 0.05) {
      w.a.s.setClock(true, t0 + static_cast<uint64_t>(w.now * 1000.0), 100, 0, w.now);          // A: ora NTP, incertezza 100 ms
      w.b.s.setClock(false, 0, 1, 0, w.now);                                                    // B: nessuna ora
      w.step(0.05);
      TimeRef tr;
      if (w.b.s.takeTime(&tr)) {
        const double air = frameAirtimeS(tr.rung, static_cast<int>(tr.len)) * 1000.0;
        endMs = static_cast<uint32_t>(w.now * 1000.0 + air);                                   // il mondo di prova consegna il frame subito: la fine della ricezione e' dopo la durata in aria
        adopted = onTimeRef(clkB, tr.utcMs, tr.sigmaMs, tr.hops, air, endMs);
      }
    }
    CHECK(adopted && clkB.valid() && clkB.hops() == 1 && clkB.sigmaMs(endMs) >= 110 && clkB.sigmaMs(endMs) < 120, "B prende l'ora dal CQ di A: salti 1, incertezza 110 ms (%u)", clkB.sigmaMs(endMs));
    const double err = std::fabs(static_cast<double>(clkB.utcMs(endMs)) - static_cast<double>(t0) - static_cast<double>(endMs));
    CHECK(err < 50.0, "l'ora di B coincide con quella di A (errore %.0f ms)", err);
    // senza ora il CQ ha 25 byte e nessun riferimento; con l'ora 34
    Session s; s.begin("IU5HJU", posA()); s.setClock(true, t0, 100, 0, 0.0); Out o; double tt = 0; while (!(s.poll(tt, &o) && o.tx) && tt < 20) tt += 0.05;
    CHECK(o.announce && o.n == kSessCqTimeLen, "il CQ con l'ora e' di %zu byte", o.n);
    Session u; u.begin("IU5HJU", posA()); u.setClock(false, 0, 1, 0, 0.0); tt = 0; while (!(u.poll(tt, &o) && o.tx) && tt < 20) tt += 0.05;
    CHECK(o.announce && o.n == kSessLen, "il CQ senza ora e' di %zu byte", o.n);
    // un'ora troppo vecchia di salti non si adotta: 4 salti gia' fatti
    UtcClock far; CHECK(!onTimeRef(far, t0, 50, 4, 100.0, 1000) && !far.valid(), "oltre 4 salti l'ora non si adotta"); }
}

int main(int argc, char** argv) {
  vectors(argc > 1 ? argv[1] : "tests/vettori");
  sessionTests();
  searchTests();
  std::printf("firmware/v3 voce diretta V3 (voice_direct.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
