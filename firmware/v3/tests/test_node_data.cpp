// Le sessioni dati del nodo (src/node_data.h) con il mezzo vero e due stazioni sul canale simulato: il nodo riceve un oggetto «via nodo» da una mobile e lo scrive nei file; poi lo trasmette dai file alla destinataria.
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../src/node_data.h"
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

static std::vector<uint8_t> blob(size_t n, uint32_t seed) { std::mt19937 r(seed); std::vector<uint8_t> v(n); for (auto& x : v) x = static_cast<uint8_t>(r() & 255); return v; }
static const ChannelParams kGood{-100.0, 0, 0, 1, "costante"};
static bool g_stopNodeRx = false, g_stopSendDone = false;
static bool stopFn(World&) { return g_stopNodeRx; }
static bool stopSend(World&) { return g_stopSendDone; }

// 1) la mobile manda «via nodo» e il nodo scrive l'oggetto sulla SD, con destinatario finale e NET
static void receive(bool radioOnly) {
  World w(11, kGood); MemStore storeA; MemFs fs; FsStore fsStore(&fs);
  const uint8_t callA[] = {'I', 'U', '5', 'H', 'J', 'U'}, callN[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  Station a(callA, 6, false, false, &w.radio[0], &storeA), n(callN, 8, false, false, &w.radio[1], &fsStore);
  w.st[0] = &a; w.st[1] = &n;
  NodeData nd(&n, &fs, &fsStore);
  const std::vector<uint8_t> obj = blob(3000, 5);
  const uint16_t ends[1] = {static_cast<uint16_t>((obj.size() + 15) / 16)};
  MemSource src(obj.data(), obj.size());
  const uint8_t dest[] = {'I', 'K', '5', 'P', 'W', 'R'}, via[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  // il nodo non accetta nulla se non e' in ascolto
  a.startSend(&src, obj.size(), ends, 1, 300.0, 0x1111, img::kProbeCount, 2, nullptr, dest, 6, via, 8, radioOnly);
  g_stopSendDone = false;
  w.tickHook = [&](double) { if (a.sendFinished()) g_stopSendDone = true; };
  w.run(200.0, stopSend);
  CHECK(!nd.listeningNow() && a.sendFinished() && !a.sendOk() && fs.f.empty() && "senza ascolto il nodo non risponde: l'invio fallisce e nessun file");
  // ora il nodo e' in ascolto (dopo il SI del dialogo in voce)
  World w2(12, kGood); MemStore storeA2; MemFs fs2; FsStore fsStore2(&fs2);
  Station a2(callA, 6, false, false, &w2.radio[0], &storeA2), n2(callN, 8, false, false, &w2.radio[1], &fsStore2);
  w2.st[0] = &a2; w2.st[1] = &n2;
  NodeData nd2(&n2, &fs2, &fsStore2);
  nd2.listen("IU5HJU");
  MemSource src2(obj.data(), obj.size());
  a2.startSend(&src2, obj.size(), ends, 1, 600.0, 0x1112, img::kProbeCount, 2, nullptr, dest, 6, via, 8, radioOnly);
  NodeData::Rx rx; bool got = false;
  g_stopNodeRx = false;
  w2.tickHook = [&](double) { if (!got && nd2.poll(&rx)) { got = true; g_stopNodeRx = true; } };
  w2.run(900.0, stopFn);
  CHECK(got && std::string(rx.from) == "IU5HJU" && std::string(rx.fin) == "IK5PWR" && rx.size == obj.size() && rx.kind == 2 && rx.radioOnly == radioOnly && "il nodo riceve: mittente, destinatario finale, dimensione, tipo, NET");
  std::vector<uint8_t> back(rx.size); fs2.read(rx.id, 0, rx.size, back.data());
  CHECK(got && back == obj && "l'oggetto sulla SD e' identico");
  nd2.taken();
  CHECK(!nd2.listeningNow() && fs2.exists(rx.id) && "preso in carico: ascolto chiuso, il file resta");
}

// 2) il nodo trasmette l'oggetto dalla SD alla destinataria
static void sendToRecipient() {
  World w(21, kGood); MemStore storeR; MemFs fs; FsStore fsStore(&fs);
  const uint8_t callR[] = {'I', 'K', '5', 'P', 'W', 'R'}, callN[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  Station r(callR, 6, false, false, &w.radio[0], &storeR), n(callN, 8, false, false, &w.radio[1], &fsStore);
  w.st[0] = &r; w.st[1] = &n;
  NodeData nd(&n, &fs, &fsStore);
  const uint8_t loc[7] = {0, 'J', 'N', '5', '3', 'a', 'b'};
  nd.setPosition(loc);
  const std::vector<uint8_t> obj = blob(2500, 9);
  fs.f[7] = obj;
  CHECK(nd.send(7, obj.size(), 2, "IK5PWR", 0x2222) && nd.result() == Res::Pending && "l'invio parte");
  g_stopSendDone = false;
  w.tickHook = [&](double) { if (n.sendFinished()) g_stopSendDone = true; };
  w.run(900.0, stopSend);
  CHECK(nd.result() == Res::Ok && "la destinataria ha confermato");
  CHECK(storeR.joined(obj.size()) == obj && "e ha l'oggetto identico");
  CHECK(nd.result() == Res::Fail && "un esito si legge una volta sola");
}

// 3) il CQ: a tutti, una volta
static void cq() {
  World w(31, kGood); MemStore storeR; MemFs fs; FsStore fsStore(&fs);
  const uint8_t callR[] = {'I', 'K', '5', 'P', 'W', 'R'}, callN[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  Station r(callR, 6, false, false, &w.radio[0], &storeR), n(callN, 8, false, false, &w.radio[1], &fsStore);
  w.st[0] = &r; w.st[1] = &n;
  NodeData nd(&n, &fs, &fsStore);
  const std::vector<uint8_t> obj = blob(1200, 3);
  fs.f[3] = obj;
  CHECK(nd.send(3, obj.size(), 2, "", 0x3333) && "CQ: parte");
  g_stopSendDone = false;
  w.tickHook = [&](double) { if (n.sendFinished()) g_stopSendDone = true; };
  w.run(900.0, stopSend);
  CHECK(nd.result() == Res::Ok && storeR.joined(obj.size()) == obj && "CQ: l'unica mobile in ascolto lo riceve");
}

// 4) un invio che non riesce: nessun ascoltatore
static void noOne() {
  World w(41, ChannelParams{-150.0, 0, 0, 1, "costante"}); MemStore storeR; MemFs fs; FsStore fsStore(&fs);
  const uint8_t callR[] = {'I', 'K', '5', 'P', 'W', 'R'}, callN[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  Station r(callR, 6, false, false, &w.radio[0], &storeR), n(callN, 8, false, false, &w.radio[1], &fsStore);
  w.st[0] = &r; w.st[1] = &n;
  NodeData nd(&n, &fs, &fsStore);
  fs.f[4] = blob(800, 1);
  nd.send(4, 800, 2, "IK5PWR", 0x4444);
  g_stopSendDone = false;
  w.tickHook = [&](double) { if (n.sendFinished()) g_stopSendDone = true; };
  w.run(1500.0, stopSend);
  CHECK(nd.result() == Res::Fail && fs.exists(4) && "senza collegamento l'invio fallisce e il file resta per il prossimo tentativo");
  CHECK(!nd.send(99, 100, 2, "IK5PWR", 1) && "un file che non c'e' non si trasmette");
}

// 4) i messaggi del nodo (25/12/2026): la mobile manda un testo «via nodo»; il nodo lo prende in carico (ACK «preso in carico»: stato Node nel motore della mobile) e comincia a ripeterlo
static void relayMessage() {
  World w(21, kGood); MemStore storeA; MemFs fs; FsStore fsStore(&fs);
  const uint8_t callA[] = {'I', 'U', '5', 'H', 'J', 'U'}, callN[] = {'I', 'U', '5', 'H', 'J', 'U', '/', 'N'};
  Station a(callA, 6, false, false, &w.radio[0], &storeA), n(callN, 8, false, false, &w.radio[1], &fsStore);
  w.st[0] = &a; w.st[1] = &n;
  NodeData nd(&n, &fs, &fsStore);
  v3::msg::Engine* en = nd.enableMessages("IU5HJU/N");
  v3::msg::Engine ea("IU5HJU", a.msgAir()); a.attachMsg(&ea);
  CHECK(en != nullptr && nd.enableMessages("IU5HJU/N") == en);                  // il motore del nodo e' uno solo
  CHECK(ea.submit("IZ5FSN", reinterpret_cast<const uint8_t*>("prova via nodo"), 14, false, 0, "IU5HJU/N") >= 0);
  bool node = false; static bool stop; stop = false;
  w.tickHook = [&](double) { v3::msg::Status s; while (ea.takeStatus(&s)) if (s.kind == v3::msg::StatusKind::Node) { node = true; stop = true; } };
  w.run(60.0, [](World&) { return stop; });
  CHECK(node && en->relayedCount() == 1 && "il nodo, sulla radio vera del mezzo, prende in carico il messaggio e lo comunica alla mobile");
}

int main() {
  relayMessage();
  receive(false); receive(true); sendToRecipient(); cq(); noOne();
  TEST_MAIN_END();
}
