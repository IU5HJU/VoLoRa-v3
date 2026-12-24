// Programma di prova del nodo IN RETE (src/node_net.h) su VERI socket UDP contro il reflector vero: DUE nodi nello stesso processo (A del mittente, B della destinataria), ognuno con guscio, archivio in memoria
// e collegamento al reflector. Percorso: un oggetto da 20000 byte arriva ad A con destinatario finale IK5PWR; B sente IK5PWR; l'oggetto passa dal reflector ad B, B avvisa la destinataria (SI scritto qui),
// la «trasmette» (finta radio), avvisa A; A risente il mittente e manda «consegnato a IK5PWR». Serve a tests/interop/test_node_net.py. Non e' firmware.
//   node_net_cli --port P --ka HEX32 --kb HEX32 [--bytes 20000]
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "../lib/voicecore/node_link.cpp"
#include "../lib/voicecore/sha256.cpp"
#include "../src/node_net.h"
#include "../src/node_shell.h"

using namespace v3::node;

static uint32_t rng() { return static_cast<uint32_t>(random()); }
static double nowS() { static const auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
static std::vector<uint8_t> fromHex(const std::string& h) { std::vector<uint8_t> v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16))); return v; }

struct MemFs : Fs {
  std::map<uint16_t, std::vector<uint8_t>> f;
  bool create(uint16_t id) override { f[id].clear(); return true; }
  bool write(uint16_t id, size_t off, const uint8_t* d, size_t n) override { auto& v = f[id]; if (v.size() < off + n) v.resize(off + n, 0); std::memcpy(v.data() + off, d, n); return true; }
  bool read(uint16_t id, size_t off, size_t n, uint8_t* out) override { auto it = f.find(id); if (it == f.end() || off + n > it->second.size()) return false; std::memcpy(out, it->second.data() + off, n); return true; }
  size_t size(uint16_t id) override { auto it = f.find(id); return it == f.end() ? 0 : it->second.size(); }
  void remove(uint16_t id) override { f.erase(id); }
  bool exists(uint16_t id) override { return f.count(id) != 0; }
};
struct Env : NodeEnv { MemFs* fs; uint64_t sdFree() override { return 100ull << 20; } uint64_t archiveTotal() override { return 50ull << 20; } void removeObject(uint16_t id) override { fs->remove(id); } };
struct SockUdp : Udp {
  int s; sockaddr_in dst{};
  SockUdp(int port) { s = socket(AF_INET, SOCK_DGRAM, 0); fcntl(s, F_SETFL, O_NONBLOCK); dst.sin_family = AF_INET; dst.sin_port = htons(static_cast<uint16_t>(port)); inet_pton(AF_INET, "127.0.0.1", &dst.sin_addr); }
  void send(const uint8_t* d, size_t n) override { sendto(s, d, n, 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)); }
  int recv(uint8_t* b, size_t cap) override { const ssize_t n = ::recv(s, b, cap, 0); return n > 0 ? static_cast<int>(n) : 0; }
};
// porte del guscio: l'inoltro e l'avviso vanno alla rete vera; la radio e' finta
static std::vector<uint8_t> g_orig;
struct HostPorts : Ports {
  const char* nm; NodeNet* net = nullptr; MemFs* fs; Env* env;
  std::vector<std::string> texts; Res sendRes = Res::Fail; double sendDoneAt = 0; bool sending = false;
  bool voiceBusy() override { return false; }
  bool sendText(const char* t) override { texts.push_back(t); std::printf("%s TESTO %s\n", nm, t); return true; }
  bool online() override { return net->online(); }
  uint64_t sdFree() override { return env->sdFree(); }
  uint64_t archiveTotal() override { return env->archiveTotal(); }
  void removeObject(uint16_t id) override { fs->remove(id); }
  void dataListen(const char*) override {}
  void dataStop() override {}
  void sendObject(uint16_t id, const char* to) override { std::printf("%s TRASMETTE %u a %s (%zu byte) contenuto %s\n", nm, id, to, fs->size(id), fs->f[id] == g_orig ? "IDENTICO" : "DIVERSO"); sending = true; sendDoneAt = nowS() + 1.0; sendRes = Res::Pending; }
  Res sendResult() override { if (sending && nowS() >= sendDoneAt) { sending = false; sendRes = Res::Ok; } return sendRes; }
  void forward(const char* from, const char* fin, uint16_t id, uint32_t size, bool viaNet) override { std::printf("%s INOLTRO %u per %s (%u byte) %s\n", nm, id, fin, size, viaNet ? "via rete" : "via radio"); net->forward(from, fin, id, size, 2); }
  Res forwardResult() override { return net->forwardResult(); }
  void notifyDelivered(const char* from, const char* fin) override { std::printf("%s AVVISA_CONSEGNA %s %s\n", nm, from, fin); net->notifyDelivered(from, fin); }
};
struct Node {
  const char* nm; MemFs fs; Env env; SockUdp udp; HostPorts ports; NodeNet net; Shell shell;
  Node(const char* name, const char* call, int port, uint32_t id, const std::vector<uint8_t>& key)
      : nm(name), udp(port), ports{}, net(call, mk(id, key), rng(), rng, &udp, &fs, &env), shell(call, &ports) {
    env.fs = &fs; ports.nm = name; ports.fs = &fs; ports.env = &env; ports.net = &net; net.bind(&shell);
  }
  static v3::refl::ReflClient::Config mk(uint32_t id, const std::vector<uint8_t>& key) { v3::refl::ReflClient::Config c; c.nodeId = id; c.reflectorId = 1000; std::memcpy(c.key, key.data(), 16); return c; }
  void step(double now) { net.service(now); shell.step(now); }
};

int main(int argc, char** argv) {
  int port = 0; std::string ka, kb; int bytes = 20000;
  for (int i = 1; i + 1 < argc; i += 2) { const std::string a = argv[i], v = argv[i + 1]; if (a == "--port") port = std::stoi(v); else if (a == "--ka") ka = v; else if (a == "--kb") kb = v; else if (a == "--bytes") bytes = std::stoi(v); }
  srandom(1234);
  Node A("A", "IU5HJU/N", port, 12, fromHex(ka)), B("B", "IK5PWR/N", port, 11, fromHex(kb));
  std::vector<uint8_t> obj(static_cast<size_t>(bytes)); for (size_t i = 0; i < obj.size(); i++) obj[i] = static_cast<uint8_t>((i * 131 + (i >> 8) * 7 + 3) & 255);
  A.fs.f[100] = obj; g_orig = obj;
  bool injected = false, repliedSI = false, heardSender = false, aLinked = false, bLinked = false, deliveredSeen = false;
  double lastHeardB = -100, doneAt = -1;
  size_t seenA = 0, seenB = 0;
  while (nowS() < 60.0) {
    const double t = nowS();
    A.step(t); B.step(t);
    if (!aLinked && A.net.online()) { aLinked = true; std::printf("A LINK UP\n"); }
    if (!bLinked && B.net.online()) { bLinked = true; std::printf("B LINK UP\n"); }
    if (t - lastHeardB >= 10.0) { lastHeardB = t; B.shell.onHeard("IK5PWR", t); }          // B sente la destinataria (e la annuncia al reflector)
    if (!injected && aLinked && bLinked && t > 9.0) { injected = true; std::printf("INIETTO l'oggetto da %d byte in A\n", bytes); A.shell.onObjectReceived("IU5HJU", "IK5PWR", static_cast<uint32_t>(bytes), 2, 100, t, false, false); }
    for (; seenB < B.ports.texts.size(); seenB++) if (!repliedSI && B.ports.texts[seenB].find("IMG") != std::string::npos) { repliedSI = true; B.shell.onText("V3 IK5PWR>IK5PWR/N SI", t); std::printf("B RISPOSTA_SI\n"); }
    for (; seenA < A.ports.texts.size(); seenA++) if (A.ports.texts[seenA].find("consegnato a IK5PWR") != std::string::npos) { deliveredSeen = true; doneAt = t; }
    if (!deliveredSeen && injected && A.shell.store().count() == 1 && A.shell.store().entry(0).st == v3::nodestore::St::Delivered && !heardSender) { heardSender = true; A.shell.onHeard("IU5HJU", t); std::printf("A MITTENTE_RISENTITO\n"); }
    if (doneAt > 0 && t - doneAt > 1.0) break;
    usleep(2000);
  }
  // risultato
  const uint16_t idB = B.fs.f.empty() ? 0 : B.fs.f.begin()->first;
  std::printf("B_STORE_COUNT %d A_STORE_COUNT %d\n", B.shell.store().count(), A.shell.store().count());
  std::printf("CRC_A %08x\n", v3::img::crc32(obj.data(), obj.size()));
  std::printf("FILE_B %s\n", idB && B.fs.f[idB] == obj ? "identico" : (B.fs.f.empty() ? "assente(cancellato dopo la consegna)" : "DIVERSO"));
  std::printf("CONFERMATO %s\n", deliveredSeen ? "si" : "no");
  for (int i = 0; i < A.net.nodeList().size(); i++) { const auto& n = A.net.nodeList().all()[i]; std::printf("NODI_A %s %u %d\n", n.call, n.freqKhz, n.v3 ? 1 : 0); }      // la lista dei nodi vista da A (25/12/2026)
  return 0;
}
