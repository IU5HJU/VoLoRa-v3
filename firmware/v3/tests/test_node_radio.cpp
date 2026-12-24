// Le porte radio del nodo (src/node_radio.h) con il guscio vero, il mezzo vero e il canale simulato: dal testo V2 della mobile alla consegna.
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../lib/voicecore/packet.cpp"
#include "../lib/voicecore/position.cpp"
#include "../lib/voicecore/profile.cpp"
#include "../src/node_radio.h"
#include "sim_voice_world.h"
#include "sim_world.h"
#include "testing.h"

using namespace v3::node;

struct MemFs : Fs {
  std::map<uint16_t, std::vector<uint8_t>> f;
  bool create(uint16_t id) override { f[id].clear(); return true; }
  bool write(uint16_t id, size_t off, const uint8_t* d, size_t n) override { auto& v = f[id]; if (v.size() < off + n) v.resize(off + n, 0); std::memcpy(v.data() + off, d, n); return true; }
  bool read(uint16_t id, size_t off, size_t n, uint8_t* out) override { auto it = f.find(id); if (it == f.end() || off + n > it->second.size()) return false; std::memcpy(out, it->second.data() + off, n); return true; }
  size_t size(uint16_t id) override { auto it = f.find(id); return it == f.end() ? 0 : it->second.size(); }
  void remove(uint16_t id) override { f.erase(id); }
  bool exists(uint16_t id) override { return f.count(id) != 0; }
};
struct FakeMode : RadioMode { int voice = 0, data = 0; bool busy = false; void toVoice() override { voice++; } void toData() override { data++; } bool voiceBusy() override { return busy; } };
struct FakeEnv : NodeEnv { MemFs* fs; uint64_t sdFree() override { return 100ull << 20; } uint64_t archiveTotal() override { return 50ull << 20; } void removeObject(uint16_t id) override { fs->remove(id); } };
struct FakeNet : NetLink {
  bool up = true; Res res = Res::Ok; int fwds = 0; std::string lastFin; std::vector<std::string> delivered;
  bool online() override { return up; }
  void forward(const char*, const char* fin, uint16_t, uint32_t, uint8_t) override { fwds++; lastFin = fin; }
  Res forwardResult() override { return res; }
  void notifyDelivered(const char* f, const char* fin) override { delivered.push_back(std::string(f) + ">" + fin); }
};

struct Rig {
  World w; MemStore storeM; MemFs fs; FsStore fsStore; FakeMode mode; FakeEnv env; FakeNet net;
  uint8_t cM[6], cN[8];
  Station mob, node; NodeData nd; std::unique_ptr<NodeRadio> nr; std::unique_ptr<Shell> shell;
  std::vector<std::string> sent;                      // testi V2 trasmessi dal nodo (una volta per testo)
  std::vector<std::vector<uint8_t>> raw;              // tutti i frame trasmessi dal nodo con il suo V2Tx, com'erano
  struct Tx : V2Tx { Rig* r; bool transmit(const uint8_t* f, size_t n) override {
      r->raw.emplace_back(f, f + n);
      v3::v2text::Rx rx; if (v3::v2text::decode(f, n, &rx)) { if (r->sent.empty() || r->sent.back() != rx.text || r->lastSession != rx.session) r->sent.push_back(rx.text); r->lastSession = rx.session; }
      r->w.schedule(0.15, [r = r] { r->nr->txDone(r->w.t); }); return true; } } tx;
  uint16_t lastSession = 0;
  Rig(uint64_t seed, const char* mobCall, const char* nodeCall)
      : w(seed, ChannelParams{-100.0, 0, 0, 1, "costante"}), fsStore(&fs),
        mob(mk(cM, mobCall), strlen(mobCall), false, false, &w.radio[0], &storeM),
        node(mk(cN, nodeCall), strlen(nodeCall), false, false, &w.radio[1], &fsStore), nd(&node, &fs, &fsStore) {
    env.fs = &fs; tx.r = this;
    w.st[0] = &mob; w.st[1] = &node;
    nr.reset(new NodeRadio(nodeCall, &mode, &tx, &nd, &fs, &env, &net));
    shell.reset(new Shell(nodeCall, nr.get()));
    nr->bind(shell.get());
    w.tickHook = [this](double t) { nr->service(t); shell->step(t); };
  }
  static const uint8_t* mk(uint8_t* b, const char* c) { memcpy(b, c, strlen(c)); return b; }
  void text(const char* from, const char* t, double delay = 0.0) {            // un testo V2 sentito dalla radio del nodo
    w.schedule(delay, [this, from = std::string(from), t = std::string(t)] { uint8_t f[128]; const size_t n = v3::v2text::encode(from.c_str(), t.c_str(), static_cast<uint16_t>(w.t * 1000 + 7), f, sizeof f); nr->onV2Frame(f, n, w.t); });
  }
  bool saw(const char* t) const { for (auto& s : sent) if (s == t) return true; return false; }
};
static bool never(World&) { return false; }
static bool g_stop = false;
static bool stopFlag(World&) { return g_stop; }

static void receiveAndForward() {
  Rig r(5, "IU5HJU", "IU5HJU/N");
  r.text("IU5HJU", "V3 IU5HJU>IU5HJU/N IMG 3KB", 0.5);
  g_stop = false; r.w.run(6.0, stopFlag);
  CHECK(r.saw("V3 IU5HJU/N>IU5HJU SI") && "il nodo risponde SI in voce alla richiesta della mobile");
  CHECK(r.nr->inDataMode() && r.mode.data == 1 && "dopo il SI (e la seconda copia del testo) la radio passa ai dati");
  // la mobile manda l'oggetto via nodo
  std::vector<uint8_t> obj(3000); std::mt19937 rg(7); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
  const uint16_t ends[1] = {static_cast<uint16_t>(3000 / 16 + 1)};
  MemSource src(obj.data(), obj.size());
  const uint8_t dest[] = {'I', 'K', '5', 'P', 'W', 'R'}, via[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  r.mob.startSend(&src, obj.size(), ends, 1, 600.0, 0x4321, img::kProbeCount, 2, nullptr, dest, 6, via, 8, false);
  g_stop = false;
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode(); if (r.shell->store().count() >= 1 && r.net.fwds >= 1) g_stop = true; };      // offAir: in voce la Station del nodo non e' servita (come radioLoop)
  r.w.run(900.0, stopFlag);
  CHECK(r.shell->store().count() == 1 && std::string(r.shell->store().entry(0).fin) == "IK5PWR" && r.shell->store().entry(0).size == 3000 && "l'oggetto e' nell'archivio con il destinatario finale");
  CHECK(r.net.fwds >= 1 && r.net.lastFin == "IK5PWR" && "e il nodo, online, lo inoltra al reflector");
  const uint16_t id = r.shell->store().entry(0).id;
  CHECK(r.fs.exists(id) && r.fs.f[id] == obj && "sulla SD c'e' l'oggetto identico");
  g_stop = false; r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode(); }; r.w.run(r.w.t + 5.0, never);
  CHECK(!r.nr->inDataMode() && r.mode.voice >= 1 && "a sessione finita la radio torna alla voce");
  CHECK(r.mob.sendFinished() && r.mob.sendOk() && "la mobile riceve la conferma finale (12/12/2026: il nodo tornava alla voce prima di trasmetterla: motivo 7 su schede vere)");
}

static void deliver() {
  Rig r(8, "IK5PWR", "IK5PWR/N");                       // qui la «mobile» e' la destinataria
  std::vector<uint8_t> obj(2200); std::mt19937 rg(3); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
  r.fs.f[40] = obj;
  r.text("IK5PWR", "ciao a tutti", 1.0);                 // la destinataria si fa sentire (qualunque pacchetto con il nominativo)
  r.w.schedule(2.0, [&] { r.shell->onObjectReceived("IU5HJU", "IK5PWR", 2200, 2, 40, r.w.t, true); });
  r.w.run(8.0, never);
  CHECK(r.saw("V3 IK5PWR/N>IK5PWR IMG 3KB IU5HJU") && "il nodo avvisa la destinataria in voce, con il mittente originale");
  r.text("IK5PWR", "V3 IK5PWR>IK5PWR/N SI", 0.2);        // PTT = SI
  g_stop = false;
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); if (!r.fs.exists(40) && r.net.delivered.size() >= 1) g_stop = true; };
  r.w.run(900.0, stopFlag);
  CHECK(r.storeM.joined(obj.size()) == obj && "la destinataria riceve l'oggetto identico dalla SD del nodo");
  CHECK(r.net.delivered.size() == 1 && r.net.delivered[0] == "IU5HJU>IK5PWR" && "il nodo avvisa l'altro nodo che e' consegnato");
  CHECK(!r.fs.exists(40) && r.shell->store().count() == 0 && "e cancella l'oggetto dalla SD");
}

// 13/12/2026: la chiamata della destinataria con la radio vera e la sua mobile (Station): avviso a R5 senza risposta, avviso a R10 (dati), la mobile risponde SI e riceve l'immagine intera
static void callRecipientRadio() {
  Rig r(11, "IK5PWR", "IU5HJU/N");
  std::vector<uint8_t> obj(2500); std::mt19937 rg(5); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
  r.fs.f[40] = obj; r.net.up = false;                 // senza Internet: l'inoltro non parte
  CHECK(r.shell->onObjectReceived("IZ5FSN", "IK5PWR", 2500, 2, 40, 0.0) && "oggetto per IK5PWR in archivio");
  r.w.run(2.0, never);
  CHECK(r.shell->deliverNow(40, r.w.t) == Shell::DeliverStart::Started && "chiamata partita");
  g_stop = false; uint32_t seenTxt = 0; int replies = 0; double replyAt = -1; std::string heard;
  r.w.tickHook = [&](double t) {
    r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode();
    if (r.mob.textCount() != seenTxt) {                 // la mobile destinataria sente l'avviso a R10 e risponde SI (come la sua risposta SI dal telefono)
      seenTxt = r.mob.textCount(); heard = r.mob.lastText().text;
      v3::dr::Msg m; if (v3::dr::parse(heard.c_str(), &m) && m.type == v3::dr::Type::Request && v3::dr::sameCall(m.to, "IK5PWR") && replyAt < 0) replyAt = t + 8.0;       // l'utente decide: qualche secondo
    }
    if (replyAt >= 0 && t >= replyAt) {
      replyAt = -1; const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'}; uint8_t f[100];
      const size_t n = v3::mesh::encTesto(f, sizeof(f), "IK5PWR", pos, 9, "V3 IK5PWR>IU5HJU/N SI", 21);
      if (r.mob.sendText(f, n, t)) replies++; else replyAt = t + 1.0;
    }
    if (r.shell->manualState() == Shell::Manual::Delivered) g_stop = true;
  };
  r.w.run(900.0, stopFlag);
  CHECK(r.saw("V3 IU5HJU/N>IK5PWR IMG 3KB IZ5FSN") && "l'avviso e' uscito prima a R5, in voce, con il mittente originale");
  CHECK(heard == "V3 IU5HJU/N>IK5PWR IMG 3KB IZ5FSN" && replies >= 1 && "poi a R10: la mobile destinataria lo sente dai dati e risponde SI");
  CHECK(r.shell->manualState() == Shell::Manual::Delivered && r.storeM.joined(obj.size()) == obj && "il nodo manda l'immagine e la mobile la riceve identica");
  CHECK(r.shell->isHeard("IK5PWR", r.w.t) && "la destinataria che risponde a R10 (in Dati) vale come «sentita»: finisce nell'annuncio al reflector");
}

static void busyVoice() {
  Rig r(9, "IU5HJU", "IU5HJU/N");
  r.mode.busy = true;                                   // una voce V2 in corso
  r.text("IU5HJU", "V3 IU5HJU>IU5HJU/N IMG 3KB", 0.5);
  r.w.run(6.0, never);
  CHECK(r.sent.empty() && "voce in corso: il nodo non trasmette");
  r.mode.busy = false;
  r.w.run(r.w.t + 6.0, never);
  CHECK(r.saw("V3 IU5HJU/N>IU5HJU SI") && "finita la voce, la risposta parte");
}

// ---- il RIPETITORE della voce standard V3 dentro le porte radio del nodo (08/12/2026) ----
struct RepRig {
  World w; MemStore storeM; MemFs fs; FsStore fsStore; FakeMode mode; FakeEnv env; FakeNet net; uint8_t cN[8];
  Station node; NodeData nd; vw::World vworld; v3::vs::Repeater rep; std::unique_ptr<NodeRadio> nr; std::unique_ptr<Shell> shell;
  vw::LockedMobile mobA, mobC;
  std::vector<std::vector<uint8_t>> heardByA;                       // tutti i frame che A sente (anche i TESTO, che la sessione di voce scarta)
  std::function<void()> hook; double hookAt = -1;
  double txDoneAt = -1;
  struct Tx : V2Tx { RepRig* r; bool transmit(const uint8_t* f, size_t n) override { r->vworld.ports[2].send(f, n); r->txDoneAt = r->vworld.now + v3::frameAirtimeS(5, static_cast<int>(n)) + 0.001; return true; } } tx;
  RepRig(const char* nodeCall)
      : w(11, ChannelParams{-100.0, 0, 0, 1, "costante"}), fsStore(&fs), node(Rig::mk(cN, nodeCall), strlen(nodeCall), false, false, &w.radio[1], &fsStore), nd(&node, &fs, &fsStore) {
    env.fs = &fs; tx.r = this;
    rep.begin(nodeCall, vw::kPos, &vworld.ports[2], 433475000);
    mobA.begin("IU5HJU", vw::kPos, &vworld.ports[0]);
    mobC.begin("IZ5ABC", vw::kPos, &vworld.ports[1]);
    vworld.ports[0].tap = [this](const uint8_t* f, size_t n) { heardByA.emplace_back(f, f + n); };
    vworld.link(0, 2, -100); vworld.link(2, 1, -100);                  // A sente il nodo, il nodo sente C; A e C non si sentono
    nr.reset(new NodeRadio(nodeCall, &mode, &tx, &nd, &fs, &env, &net));
    nr->setRepeater(&rep); nr->setRepeaterPosition(vw::kPos);
    shell.reset(new Shell(nodeCall, nr.get()));
    nr->bind(shell.get());
  }
  void step(double dt) {
    vworld.step(dt);
    const double t = vworld.now;
    mobA.loop(t); mobC.loop(t);
    if (hookAt >= 0 && t >= hookAt) { hookAt = -1; hook(); }
    if (txDoneAt >= 0 && t >= txDoneAt) { txDoneAt = -1; nr->txDone(t); }
    nr->service(t); shell->step(t);
  }
  void run(double secs) { const double end = vworld.now + secs; while (vworld.now < end) step(0.005); }
  void talk(int packets) {                                            // A parla: un frame del microfono ogni 40 ms
    uint8_t fr[16];
    mobA.pttStart(vworld.now);
    for (int p = 0; p < packets; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); mobA.micFrame(fr, vworld.now); run(0.040); }
    mobA.pttEnd(vworld.now);
  }
};
// 17/12/2026: il nodo a RIPOSO (a R10, ciclo dei nodi fermo) manda il BEACON dell'ora a R10 da solo, senza uscire dal gradino
static void restBeacon10() {
  struct Clk : v3::vs::TimeSource { RepRig* r = nullptr; bool timeNow(uint64_t* u, uint16_t* sg, uint8_t* hp) override { *u = 1'800'000'000'000ull + static_cast<uint64_t>(r->vworld.now * 1000.0); *sg = 80; *hp = 0; return true; } };
  RepRig r("IU5HJU/N"); Clk clk; clk.r = &r; r.rep.setTimeSource(&clk, 600.0);
  r.nr->enableRest();
  bool queued = false;
  for (double t = 0; t < 650.0 && !queued; t += 0.005) { r.step(0.005); queued = r.nd.textBusy() && r.rep.timeBeacons10() >= 1; }
  CHECK(queued && r.rep.timeBeacons10() == 1 && "a riposo il BEACON dell'ora a R10 esce dal nodo entro 10 minuti");
  CHECK(!r.nr->inVoiceMode() && r.mode.voice == 3 && "la radio e' a R10; le sole uscite a R5 sono quelle gia' previste (due avvisi d'avvio e il BEACON dell'ora a R5), nessuna per il BEACON a R10");
}
// 17/12/2026: dopo un HELLO «dati» il nodo a riposo NON esce a R5 (BEACON dell'ora) mentre la mobile negozia: un'uscita lo riporterebbe a R10 mentre la mobile e' gia' a un altro gradino (log dell'autore: foto ferme dopo «Invio a R4»)
static void restNoExcursionDuringData() {
  struct Clk : v3::vs::TimeSource { RepRig* r = nullptr; bool timeNow(uint64_t* u, uint16_t* sg, uint8_t* hp) override { *u = 1'800'000'000'000ull + static_cast<uint64_t>(r->vworld.now * 1000.0); *sg = 80; *hp = 0; return true; } };
  RepRig r("IU5HJU/N"); Clk clk; clk.r = &r; r.rep.setTimeSource(&clk, 600.0);
  r.nr->enableRest();
  r.run(12.0);                                                       // passati i due avvisi d'avvio e l'eventuale BEACON a R5 del primo giro
  r.shell->onDataHello("IU5HJU", r.vworld.now); r.shell->step(r.vworld.now);
  const int before = r.mode.voice;
  CHECK(r.shell->dataOpen() && "l'HELLO dati ha aperto l'attesa dei dati");
  r.rep.setTimeSource(&clk, 10.0);                                    // il BEACON a R5 e' sempre da mandare (ogni 10 s): senza la correzione uscirebbe
  r.run(60.0);
  CHECK(r.mode.voice == before && r.nr->inDataMode() && "durante l'attesa dei dati la radio non esce a R5 (resta a R10)");
  r.run(140.0);                                                       // l'attesa scade (120 s) senza sessione: si torna a riposo e le uscite riprendono
  CHECK(!r.shell->dataOpen() && r.mode.voice > before && "scaduta l'attesa il nodo e' di nuovo a riposo e le uscite per il BEACON riprendono");
}
// 25/12/2026: il nodo IN VOCE (a R5, con il ripetitore) riceve e gira i messaggi «via nodo» come fa la mobile: A (non sente C) manda a C via il nodo; il nodo conferma ad A, ripete a C a R5 con il bit
// «ripetuto» e gira ad A l'ACK di C. Resta a R5: nessun cambio di gradino.
static void messagesInVoice() {
  RepRig r("IU5HJU/N");
  r.nd.enableMessages("IU5HJU/N");
  std::vector<std::vector<uint8_t>> heardC; r.vworld.ports[1].tap = [&](const uint8_t* f, size_t n) { heardC.emplace_back(f, f + n); };
  uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};
  uint8_t m[200]; const char* tx = "ciao C via nodo";
  const size_t n = v3::mesh::encMsg(m, sizeof m, "IU5HJU", "IZ5ABC", pos, 9, reinterpret_cast<const uint8_t*>(tx), strlen(tx), true, v3::mesh::kMsgRungR5, "IU5HJU/N");
  r.run(15.0);                                                         // passati gli avvisi d'avvio del nodo
  r.vworld.ports[0].send(m, n);
  r.run(8.0);
  bool ackNode = false, relayed = false;
  for (const auto& f : r.heardByA) { v3::mesh::MsgAck a; if (v3::mesh::decodeMsgAck(f.data(), f.size(), &a) && !strcmp(a.frm, "IU5HJU/N") && !strcmp(a.to, "IU5HJU") && a.ident == 9) ackNode = true; }
  for (const auto& f : heardC) { v3::mesh::Msg x; if (v3::mesh::decodeMsg(f.data(), f.size(), &x) && x.relayed && !strcmp(x.frm, "IU5HJU") && !strcmp(x.to, "IZ5ABC") && !x.hasVia && x.ident == 9 && !strcmp(reinterpret_cast<char*>(x.text), tx)) relayed = true; }
  CHECK(ackNode && "il nodo in voce conferma «preso in carico» al mittente, a R5");
  CHECK(relayed && "e ripete il messaggio a C con il bit «ripetuto», senza campo nodo, mittente originale");
  CHECK(r.nr->inVoiceMode() && r.mode.data == 0 && "il nodo e' rimasto in voce a R5 (nessun cambio di gradino)");
  uint8_t ak[32]; const size_t k = v3::mesh::encMsgAck(ak, sizeof ak, "IZ5ABC", "IU5HJU", 9, 1, -50, 8, false);        // C risponde con l'ACK (heard = R5)
  r.vworld.ports[1].send(ak, k);
  r.run(4.0);
  bool fwd = false;
  for (const auto& f : r.heardByA) { v3::mesh::MsgAck a; if (v3::mesh::decodeMsgAck(f.data(), f.size(), &a) && !strcmp(a.frm, "IZ5ABC") && !strcmp(a.to, "IU5HJU") && a.ident == 9) fwd = true; }
  CHECK(fwd && "l'ACK di C arriva ad A girato dal nodo");
}
static void repeater() {
  {
    RepRig r("IU5HJU/N");
    r.talk(8); r.run(1.0);
    CHECK(r.nr->repeaterOn() && r.rep.relayedPackets() >= 8 && "il nodo con il ripetitore ritrasmette i pacchetti di voce");
    CHECK(r.mobC.got.size() >= 8 && "C, che non sente A, li riceve dal nodo");
    CHECK(r.mode.data == 0 && !r.nr->inDataMode() && "la radio e' rimasta sulla voce");
  }
  {                                                                   // i dati aspettano la fine del turno: la voce ha sempre la precedenza
    RepRig r("IU5HJU/N");
    r.hook = [&] { r.nr->dataListen("IK5PWR"); }; r.hookAt = 0.5;     // a meta' turno la radio vorrebbe passare ai dati
    r.talk(3);
    CHECK(r.mode.data == 0 && "durante il turno di voce la radio non passa ai dati");
    r.run(0.3);
    CHECK(r.mode.data == 0 && "e nemmeno subito dopo l'ultimo pacchetto (turno ancora aperto)");
    r.run(3.0);
    CHECK(r.mode.data == 1 && r.nr->inDataMode() && "a turno chiuso passa ai dati");
  }
  {                                                                   // i testi viaggiano come TESTO 14/12 in due copie e il nodo risponde cosi'
    RepRig r("IU5HJU/N");
    uint8_t f[128]; const size_t n = v3::mesh::encTesto(f, sizeof f, "IU5HJU", vw::kPos, 7, "V3 IU5HJU>IU5HJU/N IMG 3KB", 26);
    r.vworld.ports[0].send(f, n); r.run(1.0); r.vworld.ports[0].send(f, n);          // due copie a un secondo
    r.run(6.0);
    std::vector<std::string> texts; std::vector<int> idents;
    for (auto& fr : r.heardByA) { v3::mesh::Testo t; if (v3::mesh::decodeTesto(fr.data(), fr.size(), &t)) { texts.push_back(t.text); idents.push_back(t.ident); } }
    int si = 0, idSi = -1; bool sameId = true, hello = false;
    for (size_t i = 0; i < texts.size(); i++) { if (texts[i] == "V3 IU5HJU/N>IU5HJU SI") { si++; if (idSi >= 0 && idents[i] != idSi) sameId = false; idSi = idents[i]; } if (texts[i] == "V3 IU5HJU/N>NODO RICH") hello = true; }
    CHECK(si == 2 && sameId && "il nodo risponde SI con un TESTO V3 in due copie con lo stesso identificativo");
    CHECK(hello && "e si presenta con il suo testo di ID («NODO RICH») come TESTO V3");
  }
  {                                                                   // i nodi non ripetono un turno se hanno un conflitto di frequenza
    RepRig r("IU5HJU/N");
    r.rep.nodeSeen("IK5ZZZ/N", 433500000, r.vworld.now);
    r.talk(4); r.run(1.0);
    CHECK(r.rep.relayedPackets() == 0 && r.mobC.got.empty() && "con un altro nodo sullo stesso canale il nodo non ripete");
  }
}


// 14/12/2026 (log delle 07:20): un CQ mandato direttamente (senza VIA) che il nodo ha aperto non va buttato: il nodo lo conserva come oggetto per CQ e lo ridistribuisce (avviso, 20 s, una sola trasmissione)
static void cqDirectRun(bool originatorExcluded) {
  Rig r(21, "IU5HJU", "IU5HJU/N");
  r.text("IU5HJU", "V3 IU5HJU>CQ IMG 3KB 20S", 0.5);
  g_stop = false;
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode(); if (r.nr->inDataMode()) g_stop = true; };
  r.w.run(60.0, stopFlag);
  CHECK(r.nr->inDataMode() && "dopo l'avviso CQ il nodo apre i dati");
  std::vector<uint8_t> obj(3000); std::mt19937 rg(9); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
  const uint16_t ends[1] = {static_cast<uint16_t>(3000 / 16 + 1)};
  MemSource src(obj.data(), obj.size());
  const uint8_t dest[] = {'C', 'Q'};
  r.mob.startSend(&src, obj.size(), ends, 1, 600.0, 0x4444, img::kProbeCount, 2, nullptr, dest, 2, nullptr, 0, false);
  g_stop = false;
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode(); if (r.shell->store().count() >= 1) g_stop = true; };
  r.w.run(r.w.t + 600.0, stopFlag);
  CHECK(r.shell->store().count() == 1 && std::string(r.shell->store().entry(0).fin) == "CQ" && r.shell->store().entry(0).size == 3000 && "il nodo non butta il CQ: lo conserva come oggetto per CQ");
  const uint16_t id = r.shell->store().count() ? r.shell->store().entry(0).id : 0;
  CHECK(id && r.fs.exists(id) && r.fs.f[id] == obj && "sulla SD c'e' l'immagine identica");
  r.storeM.reset(0);
  if (!originatorExcluded) r.mob.receiver().clearOwnObject();           // come se la mobile in ascolto fosse un'altra stazione, che non ha mandato quell'immagine
  g_stop = false;
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = !r.nr->inDataMode(); if (r.shell->store().count() == 0) g_stop = true; };
  r.w.run(r.w.t + 900.0, stopFlag);
  CHECK(r.shell->store().count() == 0 && "dopo la ridistribuzione (una sola volta) il nodo la cancella");
  if (!originatorExcluded) CHECK(r.storeM.joined(obj.size()) == obj && "e chi e' in zona (qui un'altra mobile in ascolto) riceve dal nodo l'immagine identica");
  else CHECK(r.storeM.joined(obj.size()) != obj && r.mob.receiver().ownObjectSet() && "la mobile che ha mandato l'immagine NON se la riceve indietro dal nodo (log del 14/12/2026)");
}
static void cqDirect() { cqDirectRun(false); }
static void cqOriginator() { cqDirectRun(true); }

// 14/12/2026: la mobile che aspetta il prossimo HELLO e sente un BEACON con la finestra dati aperta (winIn = 0) anticipa l'HELLO. (La finestra periodica del nodo che lo mandava e' stata tolta lo
// stesso giorno, vedi docs/hello-r10-nodo-v3.md; l'anticipo resta: servira' al BEACON di ritorno a R10 del nodo.)
struct FixedTime : v3::vs::TimeSource { bool timeNow(uint64_t* u, uint16_t* sg, uint8_t* hp) override { *u = 1800000000000ull; *sg = 50; *hp = 1; return true; } };
static void helloHurry() {
  Rig r(31, "IU5HJU", "IU5HJU/N"); FixedTime ft;
  std::vector<uint8_t> obj(600); std::mt19937 rg(11); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
  const uint16_t ends[1] = {static_cast<uint16_t>(600 / 16 + 1)};
  MemSource src(obj.data(), obj.size());
  const uint8_t dest[] = {'I', 'K', '5', 'P', 'W', 'R'}, via[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  r.mob.startSend(&src, obj.size(), ends, 1, 900.0, 0x4321, img::kProbeCount, 2, nullptr, dest, 6, via, 8, false);
  int sentWin = 0, sentClosed = 0; uint32_t hurriedBefore = 99;
  r.w.tickHook = [&](double t) {
    r.w.offAir[1] = true;                                                    // il nodo e' in voce e non sente i dati
    const long ts = static_cast<long>(t * 10);
    if (ts % 10 == 0 && t >= 3.0 && t < 40.0) {                              // ogni secondo un BEACON: prima con la finestra chiusa (winIn 30), poi aperta
      uint64_t u; uint16_t sg; uint8_t hp; ft.timeNow(&u, &sg, &hp); uint8_t f[18];
      const bool open = t >= 20.0;
      if (open && hurriedBefore == 99) hurriedBefore = r.mob.windowHurried();
      const size_t n = v3::mesh::encBeaconWindow(f, sizeof f, "IU5HJU/N", u, sg, hp, open ? 0 : 30, 10);
      if (n) { r.mob.onRx(f, n, -60.0, 5.0, t); if (open) sentWin++; else sentClosed++; }
    }
  };
  r.w.run(45.0, never);
  CHECK(sentClosed > 0 && sentWin > 0 && "i BEACON sono stati mandati");
  CHECK(r.mob.windowHurried() >= 1 && "la mobile in attesa dell'HELLO, sentito il BEACON a finestra aperta, lo anticipa");
  CHECK(hurriedBefore == 0 && "con la finestra chiusa (winIn > 0) non anticipa niente");
}


// Il nodo a due stati collegato a NodeRadio (docs/hello-r10-nodo-v3.md §17): riposo a R10, sveglia per la voce, tenuta, BEACON a R5 di ritorno, ABORT per voce.
static void sendWake(Rig& r, double at) {
  r.w.schedule(at - r.w.t, [&r] {
    const uint8_t call[] = {'I', 'U', '5', 'H', 'J', 'U'}; uint8_t f[40];
    const size_t n = v3::img::encHelloVoice(f, sizeof f, static_cast<uint16_t>(r.w.t * 100), call, 6, false, 0x7FFF, 255, 100);
    r.w.radio[0].transmit(f, n);
  });
}
static void restTwoStates() {
  {   // sveglia, voce, tenuta, BEACON di ritorno a R5 e rientro a R10
    Rig r(41, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
    CHECK(!r.nr->inVoiceMode() && r.mode.data == 1 && r.mode.voice == 0 && "con il nodo a due stati la radio parte a R10 (modo Dati)");
    r.w.run(9.5, never); r.raw.clear(); r.mode.voice = 0; r.mode.data = 1;                                     // passati i due avvisi d'avvio (3 s e 8 s): si riparte dai conteggi di base
    r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); if (r.nr->inVoiceMode() && t < 30.0) r.nr->noteVoice(t); };      // la voce continua fino a t = 30 s
    sendWake(r, 15.0);
    r.w.run(22.0, never);
    CHECK(r.nr->inVoiceMode() && r.mode.voice == 1 && r.nr->rest()->awake() && "la sveglia sentita a R10 porta la radio a R5");
    r.w.run(85.0, never);
    CHECK(!r.nr->inVoiceMode() && r.mode.data == 2 && "scaduta la tenuta (40 s dall'ultima voce) la radio torna a R10");
    int leaving = 0; for (auto& f : r.raw) { char c[9]; uint8_t h = 0; if (v3::mesh::decodeBeaconLeaving(f.data(), f.size(), c, &h) && h == 40 && std::string(c) == "IU5HJU/N") leaving++; }
    CHECK(leaving == 1 && "prima di tornare a R10 il nodo ha trasmesso il BEACON «torno a R10» (tenuta 40 s)");
  }
  {   // all'avvio il nodo avvisa le mobili (BEACON «torno a R10» a R5, due volte) e resta a R10
    Rig r(44, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
    r.w.run(12.0, never);
    int leaving = 0; for (auto& f : r.raw) { char c[9]; uint8_t h = 0; if (v3::mesh::decodeBeaconLeaving(f.data(), f.size(), c, &h)) leaving++; }
    CHECK(leaving == 2 && !r.nr->inVoiceMode() && "due BEACON «torno a R10» dopo l'avvio e la radio resta a R10");
  }
  {   // chiamata a vuoto: nessuna voce
    Rig r(42, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
    r.w.run(9.5, never); r.raw.clear();
    sendWake(r, 12.0); r.w.run(16.0, never);
    CHECK(r.nr->inVoiceMode() && "sveglia: a R5");
    r.w.run(26.0, never);
    CHECK(!r.nr->inVoiceMode() && r.nr->rest()->emptyCalls() == 1 && "nessuna voce entro 6 s: rientra a R10");
    bool any = false; for (auto& f : r.raw) { char c[9]; uint8_t h; if (v3::mesh::decodeBeaconLeaving(f.data(), f.size(), c, &h)) any = true; }
    CHECK(!any && "la chiamata a vuoto non manda BEACON di ritorno");
  }
  {   // sveglia durante una sessione dati: ABORT per voce alla mobile, che si ferma con motivo e riprova
    Rig r(43, "IU5HJU", "IU5HJU/N"); r.nr->enableRest(); r.nd.listen("");
    std::vector<uint8_t> obj(20000); std::mt19937 rg(3); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
    const uint16_t ends[1] = {static_cast<uint16_t>(20000 / 16 + 1)}; MemSource src(obj.data(), obj.size());
    const uint8_t dest[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
    r.mob.startSend(&src, obj.size(), ends, 1, 900.0, 0x4321, img::kProbeCount, 2, nullptr, dest, 8, nullptr, 0, false);
    bool woke = false;
    r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); if (!woke && r.nr->rest()->state() == RestMachine::DATA && r.nd.receiving() && r.mob.piecesAcked() > 5) {
      woke = true; const uint8_t call[] = {'I', 'K', '5', 'X', 'Y', 'Z'}; uint8_t f[40];      // la sveglia di una terza stazione, sentita dal nodo
      const size_t n = v3::img::encHelloVoice(f, sizeof f, 0x0777, call, 6, false, 0x7FFF, 255, 100); r.node.onRx(f, n, -60.0, 5.0, t); } };
    r.w.run(120.0, [](World& w) { return w.st[0]->sendFinished(); });
    CHECK(woke && "la sessione dati e' cominciata a R10 (nodo in stato DATI)");
    CHECK(r.mob.sendFailure() == FAIL_ABORT && r.mob.sendAbortReason() == ABORT_VOICE && r.mob.sendAbortRetryS() == 45 && "la mobile riceve l'ABORT per voce con riprova 45 s e si ferma");
    CHECK(r.nr->inVoiceMode() && "e il nodo e' passato a R5");
  }
}

static void restDataHello() {
  {   // la mobile in Dati ascolta R10: il BEACON di un NODO (/N) vale come «nodo sentito» per la posizione automatica; quello di una mobile no
    Rig r(52, "IU5HJU", "IU5HJU/N"); uint8_t f[24];
    CHECK(r.mob.nodeBeacons() == 0 && r.mob.nodeBeaconAt() < -1e8 && "all'inizio nessun nodo sentito");
    size_t n = v3::mesh::encBeacon(f, sizeof f, "IK5XYZ"); r.mob.onRx(f, n, -80.0, 3.0, 10.0);
    CHECK(r.mob.nodeBeacons() == 0 && "il BEACON di una mobile non conta");
    n = v3::mesh::encBeacon(f, sizeof f, "IK5XYZ/N"); r.mob.onRx(f, n, -80.0, 3.0, 20.0);
    CHECK(r.mob.nodeBeacons() == 1 && r.mob.nodeBeaconAt() == 20.0 && "il BEACON di un nodo (/N) conta, con l'ora");
    n = v3::mesh::encBeaconPosition(f, sizeof f, "IK5ABC/N", reinterpret_cast<const uint8_t*>("\x01\x80\x00\x00\x80\x00\x00")); r.mob.onRx(f, n, -80.0, 3.0, 30.0);
    CHECK(r.mob.nodeBeacons() == 1 && "il BEACON di posizione non e' un BEACON di nodo");
  }
  {   // 17/12/2026: nodo a riposo a R10, la mobile manda via nodo SENZA dialogo a R5: l'HELLO «dati per il nodo» apre l'ascolto, l'oggetto arriva
    Rig r(51, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
    {   // la sonda non dipende da un invio in corso: la Station nuova (nessun Sender) fa il frame (log del 17/12/2026: la sonda non partiva mai)
      uint8_t f[48]; const size_t n = r.mob.dataProbeFrame(f, sizeof f, 77, "iu5hju/n"); v3::img::Msg m;
      CHECK(!r.mob.sending() && n > 0 && v3::img::decode(f, n, &m) && v3::img::helloIsData(m) && m.sess == 77 && m.callLen == 6 && std::memcmp(m.call, "IU5HJU", 6) == 0 && "sonda: la Station senza invio in corso costruisce l'HELLO «dati per il nodo»");
      const uint8_t* dv; size_t dn; CHECK(m.hasOpts && v3::img::detail::findOpt(m.opts, m.optsLen, v3::img::kOptDest, &dv, &dn) && dn == 8 && std::memcmp(dv, "IU5HJU/N", 8) == 0 && "sonda: il destinatario e' il nodo, maiuscolo");
    }
    r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); };
    r.w.run(9.5, never); r.sent.clear(); r.raw.clear();
    std::vector<uint8_t> obj(3000); std::mt19937 rg(9); for (auto& x : obj) x = static_cast<uint8_t>(rg() & 255);
    const uint16_t ends[1] = {static_cast<uint16_t>(3000 / 16 + 1)};
    MemSource src(obj.data(), obj.size());
    const uint8_t dest[] = {'I', 'K', '5', 'P', 'W', 'R'}, via[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
    r.mob.startSend(&src, obj.size(), ends, 1, 600.0, 0x4322, img::kProbeCount, 2, nullptr, dest, 6, via, 8, false);
    g_stop = false;
    r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = r.nr->inVoiceMode(); if (r.shell->store().count() >= 1) g_stop = true; };
    r.w.run(900.0, stopFlag);
    CHECK(r.shell->store().count() == 1 && r.shell->store().entry(0).size == 3000 && std::string(r.shell->store().entry(0).fin) == "IK5PWR" && "a riposo l'oggetto arriva con il solo HELLO a R10 (nessun dialogo)");
    CHECK(!r.saw("V3 IU5HJU/N>IU5HJU SI") && r.sent.empty() && "il nodo non ha mandato nessun testo di dialogo");
    CHECK(r.nd.dataHelloCount() >= 1 && std::string(r.nd.dataHelloCall()) == "IU5HJU" && "il nodo ha contato l'HELLO «dati per il nodo» e ricorda chi e'");
    CHECK(!r.nr->inVoiceMode() && "la radio e' rimasta a R10 (la sessione dati non e' una sveglia per la voce)");
    r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); r.w.offAir[1] = r.nr->inVoiceMode(); }; r.w.run(r.w.t + 5.0, never);
    CHECK(r.mob.sendFinished() && r.mob.sendOk() && "la mobile riceve la conferma finale");
    CHECK(r.shell->responder().senderBytes("IU5HJU") == 3000 && "la quota del mittente e' contata a oggetto arrivato");
    CHECK(r.node.link().rung == v3::kRendezvous && "a sessione finita il nodo a riposo e' di nuovo a R10 subito (non dopo 30 s di «collegamento perso»), cosi' sente il prossimo HELLO");
  }
}

static std::string g_restLog;
static void restPositionBeacon() {
  // 18/12/2026 (docs/copertura-nodi-v3.md §7 punto 1): il nodo a riposo a R10 raccoglie il BEACON di posizione di una mobile con RSSI e SNR.
  // La prova parte da una Station NUOVA, senza nessun invio (lezione del 17/12/2026).
  Rig r(61, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
  g_restLog.clear(); r.nr->onRestLog = [](const char* l) { g_restLog += l; g_restLog += '\n'; };
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); };
  r.w.run(9.5, never);
  CHECK(!r.mob.sending() && r.shell->mobilePosCount() == 0 && "all'inizio nessuna posizione raccolta");
  v3::Position p; p.valid = true; p.fromGps = true; p.latE7 = 437693000; p.lonE7 = 112559000;     // 43,7693 N 11,2559 E
  uint8_t pos[7]; CHECK(v3::encodePosition(p, pos) && "blocco di posizione");
  uint8_t f[24]; const size_t n = v3::mesh::encBeaconPosition(f, sizeof f, "IU5HJU", pos);
  CHECK(n == 15 && r.mob.sendFrameOnce(f, n, r.w.t) && "la mobile manda il BEACON di posizione");
  r.w.run(r.w.t + 5.0, never);
  CHECK(r.nr->inDataMode() && "il nodo e' rimasto a R10");
  CHECK(r.shell->mobilePosCount() == 1 && "il nodo ha raccolto il BEACON di posizione");
  v3::node::Shell::MobilePos m;
  CHECK(r.shell->takeMobilePos(&m) && std::strcmp(m.call, "IU5HJU") == 0 && m.valid && m.fromGps && std::abs(m.latE7 - 437693000) < 200 && std::abs(m.lonE7 - 112559000) < 200 && "nominativo e posizione (GPS, entro la risoluzione di 24 bit, circa 1 m) giusti");
  CHECK(m.rung == 10 && m.rssi < -50.0f && m.rssi > -150.0f && m.at > 9.0 && "gradino R10, RSSI del canale simulato e ora");
  CHECK(!r.shell->takeMobilePos(&m) && "la coda e' vuota dopo averla letta");
  CHECK(g_restLog.find("[posizione] IU5HJU 43.769") != std::string::npos && g_restLog.find(",11.2559") != std::string::npos && g_restLog.find(" R10 RSSI") != std::string::npos && "riga di diario con chi, dove e a quale gradino");
  CHECK(r.node.nodeBeacons() == 0 && "non e' un BEACON di nodo");
  // un BEACON di posizione con un sottotipo sbagliato, o troppo corto, non conta
  uint8_t g[24]; memcpy(g, f, n); g[7] = 1;
  r.node.onRx(g, n, -80.0, 3.0, r.w.t); r.node.onRx(f, 14, -80.0, 3.0, r.w.t);
  r.w.run(r.w.t + 1.0, never);
  CHECK(r.shell->mobilePosCount() == 1 && "sottotipo sbagliato o frame corto: scartati");
  // locatore fisso al posto delle coordinate
  uint8_t loc[7]; CHECK(v3::locatorBlock("JN53ml", loc) && "blocco da locatore");
  const size_t n2 = v3::mesh::encBeaconPosition(f, sizeof f, "IK5ABC", loc);
  r.node.onRx(f, n2, -90.0, -4.0, r.w.t); r.w.run(r.w.t + 1.0, never);
  CHECK(r.shell->takeMobilePos(&m) && std::strcmp(m.call, "IK5ABC") == 0 && m.valid && !m.fromGps && std::fabs(m.snr + 4.0f) < 0.01f && "posizione da locatore: valida, non GPS, SNR conservato");
}

static void restSessionFrames() {
  // 19/12/2026: le chiamate della voce diretta (CQ, CALL, REPLY, CONFIRM, ACK) portano nominativo e posizione a R10: il nodo a riposo, appena creato e senza nessun invio, le raccoglie come posizioni
  Rig r(62, "IU5HJU", "IU5HJU/N"); r.nr->enableRest();
  r.w.tickHook = [&](double t) { r.nr->service(t); r.shell->step(t); };
  r.w.run(9.5, never);
  uint8_t loc[7]; CHECK(v3::locatorBlock("JN53ml", loc) && "blocco da locatore");
  uint8_t f[40];
  const uint8_t kinds[] = {v3::vd::kSessCq, v3::vd::kSessCall, v3::vd::kSessReply, v3::vd::kSessConfirm, v3::vd::kSessAck};
  for (uint8_t k : kinds) {
    const size_t n = v3::vd::encSess(f, sizeof f, k, "IZ5FSN", k == v3::vd::kSessCq ? "CQ" : "IU5HJU", loc, 0, 0, 0);
    CHECK(n == v3::vd::kSessLen && "frame di sessione");
    r.node.onRx(f, n, -60.0, 8.0, r.w.t); r.w.run(r.w.t + 0.5, never);
  }
  CHECK(r.shell->mobilePosCount() == 5 && "cinque frame di sessione, cinque posizioni");
  CHECK(r.shell->mobileLinkCount() == 1 && "CONFIRM e ACK della stessa coppia: un solo collegamento");
  v3::node::Shell::MobileLink ml;
  CHECK(r.shell->peekMobileLink(&ml) && std::strcmp(ml.a, "IZ5FSN") == 0 && std::strcmp(ml.b, "IU5HJU") == 0 && ml.rssi < -50.0f && "la coppia con chi manda e a chi");
  r.shell->dropMobileLink(); CHECK(!r.shell->peekMobileLink(&ml) && "tolto");
  v3::node::Shell::MobilePos m;
  CHECK(r.shell->takeMobilePos(&m) && std::strcmp(m.call, "IZ5FSN") == 0 && m.valid && m.rung == 10 && "nominativo, posizione e gradino R10");
  while (r.shell->takeMobilePos(&m)) {}
  const size_t ne = v3::vd::encSess(f, sizeof f, v3::vd::kSessExit, "IZ5FSN", "IU5HJU", loc, 0, 0, 0);
  r.node.onRx(f, ne, -60.0, 8.0, r.w.t); r.w.run(r.w.t + 0.5, never);
  CHECK(r.shell->mobilePosCount() == 5 && "l'ESCI non aggiunge una posizione");
  CHECK(r.nr->inDataMode() && "il nodo resta a R10");
}

int main() {
  messagesInVoice(); restDataHello(); restPositionBeacon(); restSessionFrames(); restBeacon10(); restNoExcursionDuringData();
  restTwoStates(); receiveAndForward(); cqDirect(); cqOriginator(); helloHurry(); deliver(); callRecipientRadio(); busyVoice(); repeater();
  TEST_MAIN_END();
}
