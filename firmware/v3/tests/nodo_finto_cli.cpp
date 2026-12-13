// NODO FINTO per il PC (14/12/2026): un secondo nodo V3 senza radio, collegato a un reflector VERO (o al reflector C++ di prova) con il client e il guscio del firmware (src/node_net.h, node_shell.h).
// Serve a provare l'invio di immagini, file piccoli e testi PER IL REFLECTOR da un nodo vero (la T3) senza una seconda scheda, e viceversa. NON E' firmware.
//
//   nodo_finto --host H --port P --id N --key HEX32 --call IK5TEST/N [--hear IK5TEST,IK5ABC] [--out DIR] [--yes] [--seconds S]
//              [--send FILE --from IK5TEST --to IU5HJU [--kind 2]]
//
//   --hear     le stazioni che il nodo finto «sente» (le annuncia al reflector ogni 30 s): un oggetto per una di queste arriva qui
//   --yes      alla richiesta del nodo per una destinataria sentita risponde SI da solo (come PTT = SI)
//   --out      dove salva gli oggetti ricevuti dalla rete (<mittente>_<destinataria>_<id>.bin); stampa dimensione e CRC32
//   --send     un oggetto che parte da qui: il file va come se una mobile lo avesse affidato al nodo finto, con destinataria --to (deve essere sentita da un altro nodo)
//   --kind     tipo dell'oggetto: 0 testo, 1 file, 2 immagine (come nell'app)
//   --seconds  per quanto tempo resta acceso (di base 600)
// L'id e la chiave sono quelli di una riga del file dei client del reflector (`id chiave nominativo`), come per un nodo vero.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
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
static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* fmt, ...) {
  char b[400]; va_list ap; va_start(ap, fmt); std::vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
  std::printf("[%7.1f] %s\n", nowS(), b); std::fflush(stdout);
}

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
  bool open(const char* host, int port) {
    addrinfo hints{}, *res = nullptr; hints.ai_family = AF_INET; hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return false;
    dst = *reinterpret_cast<sockaddr_in*>(res->ai_addr); dst.sin_port = htons(static_cast<uint16_t>(port)); freeaddrinfo(res);
    s = socket(AF_INET, SOCK_DGRAM, 0); fcntl(s, F_SETFL, O_NONBLOCK);
    return true;
  }
  void send(const uint8_t* d, size_t n) override { sendto(s, d, n, 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)); }
  int recv(uint8_t* b, size_t cap) override { const ssize_t n = ::recv(s, b, cap, 0); return n > 0 ? static_cast<int>(n) : 0; }
};

static std::string g_out;
static bool g_yes = false;
struct HostPorts : Ports {
  NodeNet* net = nullptr; MemFs* fs = nullptr; Env* env = nullptr; Shell* shell = nullptr; const char* own = "";
  Res sendRes = Res::Fail; double sendDoneAt = 0; bool sending = false;
  std::string reply; double replyAt = 0;            // la risposta della destinataria arriva dopo che il guscio ha finito di mandare la richiesta (e' un testo che arriva dall'aria)
  std::map<uint16_t, std::pair<std::string, std::string>> info; std::map<uint16_t, uint8_t> kinds;
  bool voiceBusy() override { return false; }
  bool sendText(const char* t) override {
    say("RADIO (finta) testo: %s", t);
    if (g_yes && std::strstr(t, "IMG") == nullptr && std::strstr(t, "TXT") == nullptr && std::strstr(t, "FILE") == nullptr) return true;
    if (g_yes) {                                                        // «V3 <nodo>><destinataria> <tipo> <n>KB [mittente]»: la destinataria risponde SI
      const char* gt = std::strchr(t, '>');
      if (gt) { char to[16] = ""; size_t i = 0; for (const char* p = gt + 1; *p && *p != ' ' && i < sizeof(to) - 1; p++) to[i++] = *p; to[i] = 0; char r[64]; std::snprintf(r, sizeof(r), "V3 %s>%s SI", to, own); say("la destinataria %s risponde SI fra 1,5 s", to); reply = r; replyAt = nowS() + 1.5; }
    }
    return true;
  }
  bool online() override { return net->online(); }
  uint64_t sdFree() override { return env->sdFree(); }
  uint64_t archiveTotal() override { return env->archiveTotal(); }
  void removeObject(uint16_t id) override { fs->remove(id); }
  void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) override {
    (void)size; (void)inbound; (void)radioOnly; info[id] = {from, fin}; kinds[id] = kind;
  }
  void dataListen(const char*) override {}
  void dataStop() override {}
  void sendObject(uint16_t id, const char* to) override {
    const std::vector<uint8_t>& v = fs->f[id];
    const uint32_t crc = v3::img::crc32(v.data(), v.size());
    std::string from = info.count(id) ? info[id].first : "?";
    say("«TRASMETTE» %u byte a %s (da %s, tipo %u, CRC32 %08x)", static_cast<unsigned>(v.size()), to, from.c_str(), kinds.count(id) ? kinds[id] : 255, crc);
    if (!g_out.empty()) {
      char nm[160]; std::snprintf(nm, sizeof(nm), "%s/%s_%s_%u.bin", g_out.c_str(), from.c_str(), to, id);
      std::ofstream(nm, std::ios::binary).write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size()));
      say("salvato in %s", nm);
    }
    if (kinds.count(id) && kinds[id] == 0) say("TESTO: \"%.*s\"", static_cast<int>(v.size() > 200 ? 200 : v.size()), reinterpret_cast<const char*>(v.data()));
    sending = true; sendDoneAt = nowS() + 1.0; sendRes = Res::Pending;
  }
  Res sendResult() override { if (sending && nowS() >= sendDoneAt) { sending = false; sendRes = Res::Ok; } return sendRes; }
  void forward(const char* from, const char* fin, uint16_t id, uint32_t size, bool viaNet) override {
    say("INOLTRO %u per %s (%u byte) %s", id, fin, size, viaNet ? "via rete" : "via radio (non c'e')");
    net->forward(from, fin, id, size, kinds.count(id) ? kinds[id] : 2);
  }
  Res forwardResult() override { return net->forwardResult(); }
  void notifyDelivered(const char* from, const char* fin) override { say("AVVISO «consegnato» all'altro nodo: %s -> %s", from, fin); net->notifyDelivered(from, fin); }
};

int main(int argc, char** argv) {
  std::string host, key, call, hear, sendFile, from, to; int port = 0; uint32_t id = 0; double secs = 600; int kind = 2;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--yes") { g_yes = true; continue; }
    if (i + 1 >= argc) break;
    const std::string v = argv[++i];
    if (a == "--host") host = v; else if (a == "--port") port = std::stoi(v); else if (a == "--id") id = static_cast<uint32_t>(std::stoul(v)); else if (a == "--key") key = v;
    else if (a == "--call") call = v; else if (a == "--hear") hear = v; else if (a == "--out") g_out = v; else if (a == "--seconds") secs = std::stod(v);
    else if (a == "--send") sendFile = v; else if (a == "--from") from = v; else if (a == "--to") to = v; else if (a == "--kind") kind = std::stoi(v);
  }
  if (host.empty() || !port || !id || key.size() != 32 || call.empty()) { std::printf("uso: nodo_finto --host H --port P --id N --key HEX32 --call IK5TEST/N [--hear A,B] [--out DIR] [--yes] [--seconds S] [--send FILE --from X --to Y [--kind 2]]\n"); return 2; }
  if (!sendFile.empty() && (from.empty() || to.empty())) { std::printf("--send vuole anche --from e --to\n"); return 2; }
  srandom(static_cast<unsigned>(time(nullptr)));
  MemFs fs; Env env; env.fs = &fs; SockUdp udp;
  if (!udp.open(host.c_str(), port)) { std::printf("non risolvo %s\n", host.c_str()); return 1; }
  v3::refl::ReflClient::Config rc; rc.nodeId = id; rc.reflectorId = 1000; const std::vector<uint8_t> kb = fromHex(key); std::memcpy(rc.key, kb.data(), 16);
  HostPorts ports; ports.fs = &fs; ports.env = &env; ports.own = call.c_str();
  NodeNet net(call.c_str(), rc, rng(), rng, &udp, &fs, &env);
  Shell shell(call.c_str(), &ports);
  ports.net = &net; ports.shell = &shell; net.bind(&shell);
  net.setLog([](const char* m) { say("[rete] %s", m); });
  std::vector<std::string> heard; { std::stringstream ss(hear); std::string c; while (std::getline(ss, c, ',')) if (!c.empty()) heard.push_back(c); }
  say("nodo finto %s (id %u) verso %s:%d, sente: %s%s", call.c_str(), id, host.c_str(), port, hear.empty() ? "(nessuno)" : hear.c_str(), g_yes ? ", risponde SI da solo" : "");
  bool linked = false, injected = false; double lastHear = -100;
  size_t lastTexts = 0; (void)lastTexts;
  while (nowS() < secs) {
    const double t = nowS();
    net.service(t); shell.step(t);
    if (!ports.reply.empty() && t >= ports.replyAt) { const std::string r = ports.reply; ports.reply.clear(); shell.onText(r.c_str(), t); }
    if (!linked && net.online()) { linked = true; say("COLLEGATO al reflector%s", net.reflectorV3() ? " (V3)" : " (ATTENZIONE: il reflector non dichiara V3)"); }
    if (t - lastHear >= 10.0) { lastHear = t; for (const auto& c : heard) shell.onHeard(c.c_str(), t); }
    if (!sendFile.empty() && !injected && linked && t > 12.0) {
      std::ifstream f(sendFile, std::ios::binary); std::vector<uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      if (v.empty()) { say("il file %s e' vuoto o non si legge", sendFile.c_str()); return 1; }
      injected = true; fs.f[100] = v;
      say("affido al nodo finto %zu byte (tipo %d) di %s per %s", v.size(), kind, from.c_str(), to.c_str());
      shell.onObjectReceived(from.c_str(), to.c_str(), static_cast<uint32_t>(v.size()), static_cast<uint8_t>(kind), 100, t, false, false);
    }
    usleep(2000);
  }
  say("fine: %d oggetti in archivio", shell.store().count());
  return 0;
}
