// Programma di prova del client del reflector (src/refl_client.h) su VERI socket UDP: serve a tests/interop/test_refl_client.py. Non e' firmware.
//   refl_client_cli --port P --id N --key HEX32 [--reflector-id 1000] [--announce CALL:ETA,CALL:ETA] [--send DEST,SRC,TTL,HEXINNER]... [--wait SECONDI] [--info LAT,LON,KHZ,SSID,TESTO] [--voice 1] [--send-voice HEX] (ripetibile: un frame VOCE ogni 120 ms dopo 3 s dal collegamento)
// Con --voice il nodo dichiara la capacita' VOCE (09/12/2026) e stampa "VOCE hex" per ogni frame di voce che il reflector gli da.
// Stampa una riga per evento: "LINK UP", "V3 1", "INOLTRO dest src ttl hex", "ESITO dest codice".
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../lib/voicecore/node_link.cpp"
#include "../lib/voicecore/sha256.cpp"
#include "../src/refl_client.h"

using namespace v3::refl;

static uint32_t rng() { return static_cast<uint32_t>(random()); }
static uint32_t nowMs() { static const auto t0 = std::chrono::steady_clock::now(); return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()); }
static std::vector<uint8_t> fromHex(const std::string& h) { std::vector<uint8_t> v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16))); return v; }
static std::string toHex(const uint8_t* d, size_t n) { std::string s; char b[3]; for (size_t i = 0; i < n; i++) { std::snprintf(b, sizeof(b), "%02x", d[i]); s += b; } return s; }

int main(int argc, char** argv) {
  int port = 0; uint32_t id = 0, rid = 1000; std::string key, announce; std::vector<std::string> sends, voices; double wait = 8; bool voiceOn = false; std::string info; bool wantNodi = false, nodiSent = false;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string a = argv[i], v = argv[i + 1];
    if (a == "--port") port = std::stoi(v); else if (a == "--id") id = static_cast<uint32_t>(std::stoul(v)); else if (a == "--key") key = v; else if (a == "--reflector-id") rid = static_cast<uint32_t>(std::stoul(v));
    else if (a == "--announce") announce = v; else if (a == "--send") sends.push_back(v); else if (a == "--wait") wait = std::stod(v); else if (a == "--voice") voiceOn = v == "1"; else if (a == "--info") info = v; else if (a == "--send-voice") voices.push_back(v); else if (a == "--nodi") wantNodi = v == "1";
  }
  srandom(static_cast<unsigned>(getpid()) ^ id);
  ReflClient::Config cfg; cfg.nodeId = id; cfg.reflectorId = rid;
  const std::vector<uint8_t> k = fromHex(key);
  if (k.size() != 16) { std::printf("ERR chiave\n"); return 2; }
  std::memcpy(cfg.key, k.data(), 16);
  ReflClient c(cfg, rng(), rng);
  c.setVoice(voiceOn);
  size_t nextVoice = 0; uint32_t lastVoice = 0;
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in dst{}; dst.sin_family = AF_INET; dst.sin_port = htons(static_cast<uint16_t>(port)); inet_pton(AF_INET, "127.0.0.1", &dst.sin_addr);
  bool up = false, v3 = false; uint32_t upAt = 0, lastAnn = 0; bool sentAll = false;
  std::vector<AnnEntry> ann;
  { size_t p = 0; while (p < announce.size()) { size_t q = announce.find(',', p); if (q == std::string::npos) q = announce.size(); const std::string t = announce.substr(p, q - p); const size_t c2 = t.find(':'); AnnEntry e{}; std::snprintf(e.call, sizeof(e.call), "%s", t.substr(0, c2).c_str()); e.ageS = static_cast<uint16_t>(c2 == std::string::npos ? 0 : std::stoi(t.substr(c2 + 1))); ann.push_back(e); p = q + 1; } }
  const uint32_t end = static_cast<uint32_t>(wait * 1000);
  while (nowMs() < end) {
    fd_set fs; FD_ZERO(&fs); FD_SET(s, &fs); timeval tv{0, 20000};
    if (select(s + 1, &fs, nullptr, nullptr, &tv) > 0) {
      uint8_t buf[512];
      const ssize_t n = recv(s, buf, sizeof(buf), 0);
      if (n > 0) {
        const ReflClient::Event ev = c.onDatagram(buf, static_cast<size_t>(n), nowMs());
        if (ev.type == ReflClient::Event::GotInoltro) std::printf("INOLTRO %s %s %u %s\n", ev.inoltro.dest, ev.inoltro.src, ev.inoltro.ttl, toHex(ev.inoltro.inner, ev.inoltro.innerLen).c_str());
        else if (ev.type == ReflClient::Event::GotEsito) std::printf("ESITO %s %u\n", ev.dest, ev.code);
        else if (ev.type == ReflClient::Event::GotNodi) for (int k = 0; k < ev.nodi.n; k++) std::printf("NODO %s %u %d %d %d\n", ev.nodi.nodo[k].call, ev.nodi.nodo[k].freqKhz, static_cast<int>(ev.nodi.nodo[k].hasPos() ? ev.nodi.nodo[k].latE7 : 0), static_cast<int>(ev.nodi.nodo[k].hasPos() ? ev.nodi.nodo[k].lonE7 : 0), ev.nodi.nodo[k].v3 ? 1 : 0);
        else if (ev.type == ReflClient::Event::GotVoice) std::printf("VOCE %s\n", toHex(ev.voice, ev.voiceLen).c_str());
      }
    }
    const uint32_t t = nowMs();
    if (!up && c.linkUp(t)) { up = true; upAt = t; std::printf("LINK UP\n"); }
    if (up && !v3 && c.reflectorIsV3()) { v3 = true; std::printf("V3 1\n"); }
    if (up && !ann.empty() && (lastAnn == 0 || t - lastAnn >= 5000)) { lastAnn = t ? t : 1; c.sendAnnuncio(ann.data(), static_cast<int>(ann.size())); }
    if (up && wantNodi && !nodiSent && t - upAt >= 4000) { nodiSent = true; c.sendNodiRichiesta(); }
    if (up && !sentAll && t - upAt >= 3000) {
      sentAll = true;
      for (const std::string& sd : sends) {
        std::vector<std::string> f; size_t p = 0; while (true) { const size_t q = sd.find(',', p); if (q == std::string::npos) { f.push_back(sd.substr(p)); break; } f.push_back(sd.substr(p, q - p)); p = q + 1; }
        if (f.size() == 4) { const std::vector<uint8_t> in = fromHex(f[3]); c.sendInoltro(f[0].c_str(), f[1].c_str(), static_cast<uint8_t>(std::stoi(f[2])), in.data(), in.size()); }
      }
    }
    if (up && nextVoice < voices.size() && t - upAt >= 3000 && t - lastVoice >= 120) { lastVoice = t; const std::vector<uint8_t> v = fromHex(voices[nextVoice++]); c.sendVoice(v.data(), v.size()); }
    if (up && !info.empty() && t - upAt >= 3000) {         // la presentazione del nodo (mappa e distanza): una volta, 3 s dopo il collegamento
      double la = 0, lo = 0; unsigned khz = 0, ssid = 0; char txt[64] = "";
      if (std::sscanf(info.c_str(), "%lf,%lf,%u,%u,%63[^\n]", &la, &lo, &khz, &ssid, txt) >= 4) c.sendNodeInfo(static_cast<int32_t>(la * 1e7), static_cast<int32_t>(lo * 1e7), khz, 4, static_cast<uint8_t>(ssid), txt);
      info.clear();
    }
    uint8_t out[lcr::kNodeMaxDatagram];
    size_t n;
    while ((n = c.nextDatagram(out, sizeof(out), t)) > 0) sendto(s, out, n, 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
    std::fflush(stdout);
  }
  std::printf("FINE link %s dropped %u\n", c.linkUp(nowMs()) ? "su" : "giu", c.dropped());
  return 0;
}
