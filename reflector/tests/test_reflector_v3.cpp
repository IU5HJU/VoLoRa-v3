// Il reflector V3 (reflector/v3.patch sulla v2): client finti (veri NodeLink) collegati a un ReflectorCore con una rete finta. Prove del comportamento V3; il comportamento
// v2 lo prova gia' tests/test_reflector_core.cpp della v2 (non modificato).
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "aprs_gate.h"
#include "node_link.h"
#include "packet.h"
#include "quality_report.h"
#include "voice_bridge.h"
#include "protocol.h"
#include "reflector_core.h"
#include "testing.h"

using namespace lcr;

static uint32_t g_rng = 7;
static uint32_t rngFn() { return g_rng += 7919; }
typedef std::vector<uint8_t> Bytes;
static const uint32_t kRefId = 900;

struct Net : public IReflectorNet {
  std::map<Endpoint, std::deque<Bytes>> toEp;
  void send(Endpoint to, const uint8_t* d, size_t n) override { toEp[to].push_back(Bytes(d, d + n)); }
};

struct Client {
  uint32_t id;
  Endpoint ep;
  bool v3;
  uint8_t caps;
  std::unique_ptr<NodeLink> link;
  std::vector<Bytes> raw;  // pacchetti (contenuto) arrivati dal reflector
  Client(uint32_t id_, Endpoint ep_, bool v3_, uint8_t caps_ = kV3CapFrames | kV3CapDirectory) : id(id_), ep(ep_), v3(v3_), caps(caps_) {
    NodeLink::Config c;
    c.nodeId = id;
    c.peerId = kRefId;
    memset(c.key, static_cast<int>(id), sizeof(c.key));
    link.reset(new NodeLink(c, 0xC000 + id, rngFn));
    if (v3) {
      const uint8_t e[4] = {'V', '3', 1, caps};
      link->setStatusExtension(e, sizeof(e));
    }
  }
};

struct Rig {
  Net net;
  ReflectorCore core;
  std::vector<std::unique_ptr<Client>> cl;
  uint32_t t = 1000;
  explicit Rig(uint8_t voiceMode = kModeCodec2_3200) : core(net, kRefId, voiceMode, 0x5000, rngFn) {}
  Client& add(uint32_t id, bool v3, uint8_t caps = kV3CapFrames | kV3CapDirectory, const char* name = nullptr) {
    cl.emplace_back(new Client(id, 5000 + id, v3, caps));
    uint8_t k[kNodeKeyBytes];
    memset(k, static_cast<int>(id), sizeof(k));
    core.addClient(id, k, name ? name : ("c" + std::to_string(id)).c_str());
    return *cl.back();
  }
  void pump() {
    for (int round = 0; round < 8; round++) {
      bool any = false;
      for (auto& c : cl) {
        auto& q = net.toEp[c->ep];
        while (!q.empty()) {
          any = true;
          const Bytes d = q.front();
          q.pop_front();
          NodeLink::Rx& rx = c->link->onDatagram(d.data(), d.size(), t);
          for (size_t i = 0; i < rx.nReplies; i++) core.onDatagram(c->ep, rx.replies[i].data, rx.replies[i].len, t);
          if (rx.kind == NodeLink::Kind::Packet) c->raw.push_back(Bytes(rx.packet, rx.packet + rx.packetLen));
        }
      }
      if (!any) break;
    }
  }
  void step() {
    uint8_t out[kNodeMaxDatagram];
    for (auto& c : cl) {
      const size_t m = c->link->maintenance(t, out, sizeof(out));
      if (m) core.onDatagram(c->ep, out, m, t);
    }
    core.tick(t);
    pump();
  }
  void run(uint32_t ms, uint32_t stepMs = 100) {
    const uint32_t end = t + ms;
    while (t < end) {
      step();
      t += stepMs;
    }
  }
  void send(Client& c, const Bytes& wire) {
    uint8_t out[kNodeMaxDatagram];
    const size_t k = c.link->makePacket(wire.data(), wire.size(), out, sizeof(out));
    core.onDatagram(c.ep, out, k, t);
    pump();
  }
  bool allUp() {
    for (auto& c : cl)
      if (!c->link->linkUp(t)) return false;
    return true;
  }
};

static const uint8_t kA[6] = {1, 2, 3, 4, 5, 6}, kB[6] = {9, 8, 7, 6, 5, 4}, kSrc[6] = {11, 12, 13, 14, 15, 16};

static Bytes annuncio(std::initializer_list<std::pair<const uint8_t*, int>> v) {
  Bytes f = {kV3FrameByte0, kV3SubAnnuncio, static_cast<uint8_t>(v.size())};
  for (auto& e : v) {
    f.insert(f.end(), e.first, e.first + 6);
    f.push_back(static_cast<uint8_t>(e.second >> 8));
    f.push_back(static_cast<uint8_t>(e.second));
  }
  return f;
}
static Bytes inoltro(const uint8_t* dest, uint8_t ttl, const Bytes& inner) {
  Bytes f = {kV3FrameByte0, kV3SubInoltro};
  f.insert(f.end(), dest, dest + 6);
  f.insert(f.end(), kSrc, kSrc + 6);
  f.push_back(ttl);
  f.insert(f.end(), inner.begin(), inner.end());
  return f;
}
static bool isEsito(const Bytes& b, const uint8_t* dest, uint8_t code) {
  return (b.size() == 9 || (b.size() == 11 && code == kV3EsitoConsegnatoVecchio)) && b[0] == kV3FrameByte0 && b[1] == kV3SubEsito && memcmp(&b[2], dest, 6) == 0 && b[8] == code;
}

static void testDeclaration() {
  Rig r;
  Client& a = r.add(2, false);
  Client& b = r.add(3, true);
  r.run(8000);
  CHECK(r.allUp());
  bool v3a = true, v3b = false;
  for (const auto& i : r.core.clients(r.t)) {
    if (i.id == a.id) v3a = i.v3;
    if (i.id == b.id) v3b = i.v3;
  }
  CHECK(!v3a);  // un client v2 non dichiara nulla
  CHECK(v3b);   // il client V3 si' (dalla dichiarazione nei HELLO e KEEPALIVE)
  CHECK(b.link->peerExtensionLen() >= 4 && b.link->peerExtension()[0] == 'V' && b.link->peerExtension()[1] == '3');  // e il reflector risponde con la sua
  CHECK(a.link->peerExtensionLen() == 0);  // al client v2 non manda niente di piu' di prima
}

static void testV2ClientCannotInject() {
  Rig r;
  Client& a = r.add(2, false);
  Client& b = r.add(3, true);
  r.run(8000);
  r.send(a, annuncio({{kA, 5}}));
  r.send(a, inoltro(kA, 3, Bytes{0x3E, 1, 0, 0, 0, 0}));
  CHECK(r.core.stats().v3Refused == 2);
  CHECK(b.raw.empty() && a.raw.empty());
  CHECK(r.core.stats().badPacket == 0);  // non e' un pacchetto v2 rovinato: e' un frame V3 non ammesso
}

static void testDirectoryAndRouting() {
  Rig r;
  Client& v2 = r.add(2, false);
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 10}, {kB, 20}}));
  CHECK(r.core.stats().v3Announces == 1);
  const Bytes inner = {0x3E, 1, 2, 3};
  r.send(g2, inoltro(kA, 3, inner));
  CHECK(r.core.stats().v3Forwarded == 1);
  bool got = false, esito = false;
  for (const Bytes& p : g1.raw) {
    if (p.size() == 2 + 13 + inner.size() && p[0] == kV3FrameByte0 && p[1] == kV3SubInoltro && memcmp(&p[2], kA, 6) == 0 && memcmp(&p[8], kSrc, 6) == 0 && p[14] == 2 &&
        memcmp(&p[15], inner.data(), inner.size()) == 0)
      got = true;
  }
  for (const Bytes& p : g2.raw) esito = esito || isEsito(p, kA, kV3EsitoConsegnato);
  CHECK(got);     // la busta arriva al gateway che sente la destinazione, con il ttl ridotto di uno
  CHECK(esito);   // il mittente sa che e' stata consegnata
  CHECK(v2.raw.empty());  // il client v2 non vede mai niente del V3
  { const auto& rt = r.core.recentV3Routes();             // il collettore dei percorsi per la mappa (07/12/2026)
    CHECK(rt.size() == 1 && rt[0].srcId == 5 && rt[0].dstId == 4 && rt[0].esito == kV3EsitoConsegnato && std::strlen(rt[0].orig) <= 8 && std::strlen(rt[0].dest) <= 8); }
  g2.raw.clear();
  const uint8_t nobody[6] = {0, 0, 0, 0, 0, 1};
  r.send(g2, inoltro(nobody, 3, inner));
  bool nf = false;
  for (const Bytes& p : g2.raw) nf = nf || isEsito(p, nobody, kV3EsitoNonTrovato);
  CHECK(nf);
  g2.raw.clear();
  CHECK(r.core.recentV3Routes().size() == 2 && r.core.recentV3Routes()[0].dstId == 0 && r.core.recentV3Routes()[0].esito == kV3EsitoNonTrovato && r.core.recentV3Routes()[1].dstId == 4);   // il piu' recente per primo
  r.send(g2, inoltro(kA, 0, inner));
  bool rif = false;
  for (const Bytes& p : g2.raw) rif = rif || isEsito(p, kA, kV3EsitoRifiutato);
  CHECK(rif);
  const uint32_t fw = r.core.stats().v3Forwarded;
  r.send(g1, inoltro(kA, 3, inner));  // mai a se stesso
  CHECK(r.core.stats().v3Forwarded == fw);
}

static void testDirectoryExpires() {
  Rig r;
  r.add(2, false);
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 10}}));
  r.run(kV3DirectoryLifeMs + 20000, 1000);
  g2.raw.clear();
  r.send(g2, inoltro(kA, 3, Bytes{0x3E, 1}));
  bool nf = false;
  for (const Bytes& p : g2.raw) nf = nf || isEsito(p, kA, kV3EsitoConsegnatoVecchio);
  CHECK(r.allUp());
  CHECK(nf);  // la rubrica fresca scade dopo 10 minuti, ma la MEMORIA a 24 ore manda comunque all'ultimo nodo: ESITO 3 (consegnato vecchio), 25/12/2026
}

static void testAnnouncementWithOldAge() {
  Rig r;
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 65535}}));  // eta' di 18 ore (piu' del tempo trascorso): il calcolo con segno non deve rompersi
  r.send(g2, inoltro(kA, 3, Bytes{0x3E, 1}));
  CHECK(r.core.stats().v3Forwarded == 1);   // fuori dalla rubrica fresca (10 min) ma dentro la memoria a 24 ore: va all'ultimo nodo (ESITO 3). Con 25 ore no (testMemoria24Ore)
  CHECK(r.core.stats().v3Announces == 1);
}

static void testKeyChangeResetsV3() {
  Rig r;
  Client& g1 = r.add(4, true);
  r.add(5, true);
  r.run(8000);
  bool v3 = false;
  for (const auto& i : r.core.clients(r.t)) v3 = v3 || (i.id == g1.id && i.v3);
  CHECK(v3);
  uint8_t k[kNodeKeyBytes];
  memset(k, 99, sizeof(k));
  CHECK(r.core.setClientKey(g1.id, k));
  for (const auto& i : r.core.clients(r.t)) CHECK(!(i.id == g1.id && i.v3));
}

static void testMalformedFrames() {
  Rig r;
  Client& g1 = r.add(4, true);
  r.add(5, true);
  r.run(8000);
  r.send(g1, Bytes{kV3FrameByte0});                                  // troppo corto
  r.send(g1, Bytes{kV3FrameByte0, kV3SubAnnuncio, 3, 1, 2, 3});      // dichiara 3 voci e non le ha
  r.send(g1, Bytes{kV3FrameByte0, kV3SubInoltro, 1, 2, 3});          // busta troncata
  r.send(g1, Bytes{kV3FrameByte0, 200, 0, 0});                       // sottotipo sconosciuto
  r.send(g1, Bytes{0x3D, 0, 0, 0, 0, 0, 0});                         // un beacon: locale, non va in rete
  CHECK(r.core.stats().v3Refused == 5);
  CHECK(r.core.stats().v3Announces == 0 && r.core.stats().v3Forwarded == 0);
}


// Limiti per client V3 (26/11/2026): velocita' di buste e annunci, byte inoltrati, tetto di un oggetto
static Bytes offerFrame(uint32_t size) {      // OFFER del protocollo immagini: 0x35, sessione (2), flag (1), nominativo (1 + N), tipo (1), dimensione (3)
  return Bytes{0x35, 0, 1, 0, 6, 'I', 'U', '5', 'H', 'J', 'U', 0, static_cast<uint8_t>(size >> 16), static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size)};
}

static bool hasEsito(const std::vector<Bytes>& v, const uint8_t* dest, uint8_t code) {
  for (const Bytes& p : v)
    if (isEsito(p, dest, code)) return true;
  return false;
}

static void testRateLimits() {
  Rig r;
  r.add(4, true);
  Client& g1 = *r.cl[0];
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 10}}));
  const Bytes inner = {0x3E, 1};
  for (uint32_t i = 0; i < kV3MaxInoltroPerWindow; i++) r.send(g2, inoltro(kA, 3, inner));
  CHECK(r.core.stats().v3Forwarded == kV3MaxInoltroPerWindow && r.core.stats().v3RateLimited == 0);
  g2.raw.clear();
  r.send(g2, inoltro(kA, 3, inner));
  CHECK(r.core.stats().v3Forwarded == kV3MaxInoltroPerWindow && r.core.stats().v3RateLimited == 1 && hasEsito(g2.raw, kA, kV3EsitoRifiutato));   // la 1201 e' rifiutata e il mittente lo sa
  r.send(g1, inoltro(kB, 3, inner));                    // un altro client ha il suo conteggio
  CHECK(r.core.stats().v3RateLimited == 1);
  r.run(kV3RateWindowMs + 1000, 1000);
  g2.raw.clear();
  r.send(g2, inoltro(kA, 3, inner));
  CHECK(r.core.stats().v3Forwarded == kV3MaxInoltroPerWindow + 1 && hasEsito(g2.raw, kA, kV3EsitoConsegnato));   // finita la finestra si riparte
}

static void testByteBudget() {
  Rig r;
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 10}}));
  const Bytes big(220, 0x3E);                                  // frame da 235 byte: il tetto di byte arriva prima del tetto di buste
  const uint32_t expected = kV3MaxBytesPerWindow / 235;
  for (uint32_t i = 0; i < expected + 5; i++) r.send(g2, inoltro(kA, 3, big));
  CHECK(r.core.stats().v3Forwarded == expected && r.core.stats().v3RateLimited == 5);
  CHECK(expected < kV3MaxInoltroPerWindow);
  r.run(kV3ByteWindowMs + 1000, 1000);                         // finita la finestra dei byte si riparte
  r.send(g1, annuncio({{kA, 10}}));                            // la rubrica dura 10 minuti, come la finestra: si rinnova
  const uint32_t before = r.core.stats().v3Forwarded;
  r.send(g2, inoltro(kA, 3, big));
  CHECK(r.core.stats().v3Forwarded == before + 1);
}

// Tolleranza del 5% sulle perdite in radio nel giudizio di qualita' (qualita.patch, 17/12/2026): qualche pacchetto perso con il ripetitore isofrequenza non e' piu' «radio».
static void testQualityTolerance() {
  lcr::QualityReport q; q.sf = 7; q.mode = 4; q.ended = true; q.snrValid = true; q.snrAvgDb = 10.0f; q.snrMinDb = 8.0f;
  q.rxPackets = 95; q.missing = 5;                                      // 5 su 100: esattamente il 5%, ancora buona
  CHECK(lcr::judgeTransmission(&q, 95, 0).verdict == lcr::Verdict::Good);
  q.rxPackets = 94; q.missing = 6;                                      // 6 su 100: oltre il 5%
  CHECK(lcr::judgeTransmission(&q, 94, 0).verdict == lcr::Verdict::Radio);
  q.rxPackets = 100; q.missing = 0; q.crcErrors = 5;                    // 5 errori CRC su 100: tollerati
  CHECK(lcr::judgeTransmission(&q, 100, 0).verdict == lcr::Verdict::Good);
  q.crcErrors = 6;
  CHECK(lcr::judgeTransmission(&q, 100, 0).verdict == lcr::Verdict::Radio);
  q.crcErrors = 0; q.rxPackets = 20; q.missing = 1;                     // 1 su 21 = 4,8%: tollerato
  CHECK(lcr::judgeTransmission(&q, 20, 0).verdict == lcr::Verdict::Good);
  q.rxPackets = 10; q.missing = 1;                                      // 1 su 11 = 9%: «radio»
  CHECK(lcr::judgeTransmission(&q, 10, 0).verdict == lcr::Verdict::Radio);
  q.rxPackets = 100; q.missing = 0; q.snrAvgDb = -5.0f; q.snrMinDb = -7.0f;   // segnale debole: la soglia non cambia
  CHECK(lcr::judgeTransmission(&q, 100, 0).verdict == lcr::Verdict::Radio);
}
static void testAnnounceRate() {
  Rig r;
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  for (uint32_t i = 0; i < kV3MaxAnnuncioPerWindow; i++) r.send(g1, annuncio({{kA, 10}}));
  CHECK(r.core.stats().v3Announces == kV3MaxAnnuncioPerWindow);
  r.send(g1, annuncio({{kB, 10}}));                            // il tredicesimo e' scartato: la rubrica resta quella di prima
  CHECK(r.core.stats().v3Announces == kV3MaxAnnuncioPerWindow && r.core.stats().v3RateLimited == 1);
  g2.raw.clear();
  r.send(g2, inoltro(kB, 3, Bytes{0x3E, 1}));
  CHECK(hasEsito(g2.raw, kB, kV3EsitoNonTrovato));
}

static void testObjectCap() {
  Rig r;
  Client& g1 = r.add(4, true);
  Client& g2 = r.add(5, true);
  r.run(8000);
  r.send(g1, annuncio({{kA, 10}}));
  g2.raw.clear();
  r.send(g2, inoltro(kA, 3, offerFrame(kV3MaxObjectBytes)));    // 64 kB: passa
  CHECK(r.core.stats().v3Forwarded == 1 && r.core.stats().v3TooBig == 0 && hasEsito(g2.raw, kA, kV3EsitoConsegnato));
  g2.raw.clear();
  r.send(g2, inoltro(kA, 3, offerFrame(kV3MaxObjectBytes + 1)));  // 64 kB + 1: rifiutato come in radio
  CHECK(r.core.stats().v3Forwarded == 1 && r.core.stats().v3TooBig == 1 && hasEsito(g2.raw, kA, kV3EsitoRifiutato));
  r.send(g2, inoltro(kA, 3, offerFrame(16000000)));
  CHECK(r.core.stats().v3TooBig == 2);
  const Bytes data = {0x34, 0, 1, 0, 0xFF, 0xFF, 0xFF, 0xFF};  // un DATA (non e' un OFFER): non si interpreta
  r.send(g2, inoltro(kA, 3, data));
  CHECK(r.core.stats().v3TooBig == 2 && r.core.stats().v3Forwarded == 2);
  const Bytes shortOffer = {0x35, 0, 1, 0, 9};                // OFFER troncato: non si legge fuori dal frame
  r.send(g2, inoltro(kA, 3, shortOffer));
  CHECK(r.core.stats().v3TooBig == 2 && r.core.stats().v3Forwarded == 3);
}

// ---- ponte della voce v2 <-> V3 (09/12/2026, voice_bridge.h): le stesse prove di tests/sim/test_voce_ponte.py del progetto ----------------------------------------------------
static const uint8_t kFull = kV3CapFrames | kV3CapDirectory | kV3CapVoice;
static Bytes audioOf(int i, size_t n = 192) {
  Bytes a(n);
  for (size_t k = 0; k < n; k++) a[k] = static_cast<uint8_t>(i * 7 + k);
  return a;
}
static Bytes v2wire(uint16_t session, uint8_t seq, uint8_t flags, const char* call, const Position* pos, const Bytes& audio) {
  Packet p;
  p.mode = kModeCodec2_3200;
  p.session = session;
  p.seq = seq;
  p.flags = flags;
  if (call) strncpy(p.callsign, call, kMaxCallsign);
  if (pos) p.position = *pos;
  p.payloadLen = static_cast<uint8_t>(audio.size());
  if (!audio.empty()) memcpy(p.payload, audio.data(), audio.size());
  uint8_t w[kMaxWireBytes];
  const size_t n = encodePacket(p, w, sizeof(w));
  return Bytes(w, w + n);
}
static std::vector<Bytes> v3VoiceFrames(const std::vector<Bytes>& raw) {
  std::vector<Bytes> o;
  for (const Bytes& b : raw)
    if (b.size() >= 4 && b[0] == bridge::kFrame0 && b[1] == bridge::kSubVoce) o.push_back(b);
  return o;
}
static std::vector<Packet> v2VoicePackets(const std::vector<Bytes>& raw) {
  std::vector<Packet> o;
  for (const Bytes& b : raw) {
    Packet p;
    if (!b.empty() && (b[0] >> 4) == 2 && decodePacket(b.data(), b.size(), p) && p.mode == kModeCodec2_3200) o.push_back(p);
  }
  return o;
}
static Bytes v3frame(uint8_t seq, bool start, bool last, const char* call, const Bytes& audio) {
  Bytes f = {bridge::kFrame0, bridge::kSubVoce, static_cast<uint8_t>((start ? bridge::kVStart : 0) | (last ? bridge::kVLast : 0)), seq};
  if (start) {
    uint8_t c6[6];
    bridge::packCall(call, c6);
    f.insert(f.end(), c6, c6 + 6);
    const uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'a', 'b'};          // locatore JN53ab
    f.insert(f.end(), pos, pos + 7);
    f.insert(f.end(), 5, 0);
  }
  f.insert(f.end(), audio.begin(), audio.end());
  return f;
}

// Turno v2 senza il START (perso): il nominativo arriva dal primo pacchetto v2 che lo porta (ogni 10, o il END) e va nel frame V3 corrispondente
static void testBridgeV2StartPersoNominativoDopo() {
  bridge::V2ToV3 br;
  uint8_t out[bridge::kMaxV3Frame];
  size_t starts = 0;
  for (int i = 1; i <= 4; i++) {
    Packet p; p.mode = kModeCodec2_3200; p.session = 0x0B0B; p.seq = static_cast<uint8_t>(i); p.payloadLen = 192; memset(p.payload, i, 192);
    if (i == 3) strcpy(p.callsign, "IK5PWR");                       // il pacchetto con il nominativo ripetuto
    if (i == 4) p.flags = kFlagEnd;
    const size_t n = br.feed(p, out, sizeof(out));
    CHECK(n >= 4 + 192);
    if (out[2] & bridge::kVStart) { starts++; char cs[9]; CHECK(bridge::unpackCall(out + 4, cs) && std::string(cs) == "IK5PWR"); }
  }
  CHECK(starts == 2);                                                // il frame con il nominativo appena arrivato e l'ultimo
}

// Il START iniziale non arriva al ponte: il primo START che si sente (qui l'ultimo pacchetto) porta il nominativo alla v2 (09/12/2026, come il END della v2)
static void testBridgeStartPersoNominativoDopo() {
  bridge::V3ToV2 br(7);
  Packet out[2];
  Bytes audio(192, 5);
  size_t calls = 0;
  std::string call;
  for (int i = 0; i < 4; i++) {
    const bool last = i == 3;
    const Bytes f = v3frame(static_cast<uint8_t>(i + 1), last, last, "IU5HJU", audio);      // seq 1..4: il pacchetto 0 (START) si e' perso; l'ultimo porta il START
    const size_t k = br.feed(f.data(), f.size(), out);
    for (size_t j = 0; j < k; j++) if (out[j].hasCallsign()) { calls++; call = out[j].callsign; }
  }
  CHECK(calls == 1 && call == "IU5HJU");
  bridge::V3ToV2 br2(7);                                                                   // senza nessun START: nessun nominativo, ma l'audio passa
  size_t any = 0, withCall = 0;
  for (int i = 0; i < 3; i++) { const Bytes f = v3frame(static_cast<uint8_t>(i + 1), false, i == 2, "", audio); const size_t k = br2.feed(f.data(), f.size(), out); any += k; for (size_t j = 0; j < k; j++) withCall += out[j].hasCallsign(); }
  CHECK(any == 3 && withCall == 0);
}

static void testVoiceBridge() {
  Rig r;
  Client& v2a = r.add(2, false);
  Client& v2b = r.add(3, false);
  Client& v3a = r.add(4, true, kFull);
  Client& v3b = r.add(5, true, kFull);
  Client& v3old = r.add(6, true);            // V3 senza la capacita' VOCE
  r.run(8000);
  CHECK(r.allUp());
  CHECK(v3a.link->peerExtensionLen() >= 4 && (v3a.link->peerExtension()[3] & kV3CapVoice));          // il reflector offre il ponte a chi lo chiede
  CHECK(v3old.link->peerExtensionLen() >= 4 && !(v3old.link->peerExtension()[3] & kV3CapVoice));
  for (auto* c : {&v2a, &v2b, &v3a, &v3b, &v3old}) c->raw.clear();
  Position pos;
  pos.valid = true; pos.fromGps = true; pos.latE7 = 437000000; pos.lonE7 = 112500000;
  // un turno v2: START senza audio, 8 pacchetti, una parita' dopo il quarto, END sull'ultimo
  r.send(v2a, v2wire(0x0A0A, 0, kFlagStart | kFlagCallsign | kFlagPosition, "IK5PWR", &pos, Bytes()));
  ParityAccumulator acc;
  for (int i = 0; i < 8; i++) {
    r.send(v2a, v2wire(0x0A0A, static_cast<uint8_t>(i + 1), i == 7 ? kFlagEnd : 0, nullptr, nullptr, audioOf(i)));
    if (i < 4) {
      Packet d;
      d.mode = kModeCodec2_3200;
      d.payloadLen = 192;
      memcpy(d.payload, audioOf(i).data(), 192);
      acc.add(d);
    }
    if (i == 3) {                                           // la parita' vera della v2: passa ai nodi v2, il ponte la scarta
      Packet par;
      acc.build(par, 0x0A0A, kModeCodec2_3200, 5);
      par.flags = static_cast<uint8_t>(par.flags | kFlagParity);
      uint8_t w[kMaxWireBytes];
      const size_t n = encodePacket(par, w, sizeof(w));
      r.send(v2a, Bytes(w, w + n));
    }
  }
  const auto fa = v3VoiceFrames(v3a.raw), fb = v3VoiceFrames(v3b.raw);
  CHECK(fa.size() == 9 && fb.size() == 9);                                                            // lo START della v2 diventa uno START V3 senza audio (pacchetto 0), poi 8 di audio; niente parita'
  CHECK(v2VoicePackets(v3a.raw).empty() && v2VoicePackets(v3b.raw).empty());                         // i client col ponte non ricevono pacchetti v2 di voce
  CHECK(v2VoicePackets(v2b.raw).size() == 1 + 8 + 1 && v2VoicePackets(v3old.raw).size() == 1 + 8 + 1);   // gli altri come prima, parita' compresa
  bool ok = fa.size() == 9;
  for (size_t i = 0; ok && i < fa.size(); i++) {
    const Bytes& f = fa[i];
    const bool last = i == 8, startFlag = i == 0 || i == 1 || last;                              // START senza audio, il nominativo di nuovo nel primo di audio (1) e nell'ultimo
    ok = ok && f[3] == i && (f[2] & bridge::kVRelayed) && !(f[2] & bridge::kVModeMask) && ((f[2] & bridge::kVStart) != 0) == startFlag && ((f[2] & bridge::kVLast) != 0) == last;
    if (i == 0) { ok = ok && f.size() == 4 + bridge::kV3StartBytes; continue; }
    const size_t off = startFlag ? 4 + bridge::kV3StartBytes : 4;
    ok = ok && f.size() == off + 192 && Bytes(f.begin() + off, f.end()) == audioOf(static_cast<int>(i) - 1);
  }
  CHECK(ok);                                                                                          // seq, RELAYED, START/ultimo, audio identico byte per byte
  char cs[9];
  CHECK(fa.size() == 9 && bridge::unpackCall(&fa[0][4], cs) && std::string(cs) == "IK5PWR" && fa[0][10] == 1);   // nominativo e posizione (tipo 1: lat/lon)
  Position back = bridge::posFromV3(&fa[0][10]);
  CHECK(back.valid && std::abs(back.latE7 - pos.latE7) < 2000 && std::abs(back.lonE7 - pos.lonE7) < 3000);
  CHECK(fa.size() == 9 && bridge::unpackCall(&fa[8][4], cs) && std::string(cs) == "IK5PWR");        // il nominativo anche nell'ultimo
  CHECK(!r.core.stats().talks || r.core.stats().bridgeV2ToV3 == 18);
  // un turno V3 da un client col ponte
  for (auto* c : {&v2a, &v2b, &v3a, &v3b, &v3old}) c->raw.clear();
  r.t += 5000;
  for (int i = 0; i < 6; i++) {
    r.send(v3a, v3frame(static_cast<uint8_t>(i), i % 10 == 0, i == 5, "IU5HJU", i == 5 ? audioOf(i, 100) : audioOf(i)));
    r.t += 100;
  }
  const auto g = v3VoiceFrames(v3b.raw);
  CHECK(g.size() == 6 && (g[0][2] & bridge::kVRelayed) && (g[5][2] & bridge::kVRelayed));            // V3 -> V3: RELAYED, nessun altro ripetitore li rimanda in aria
  CHECK(v3VoiceFrames(v3a.raw).empty() && v3VoiceFrames(v2a.raw).empty());                            // mai al mittente; ai v2 niente frame V3
  const auto p2 = v2VoicePackets(v2a.raw), p3 = v2VoicePackets(v3old.raw);
  CHECK(p2.size() == 7 && p3.size() == 7);                                                            // START + 6 pacchetti
  bool ok2 = p2.size() == 7 && (p2[0].flags & kFlagStart) && std::string(p2[0].callsign) == "IU5HJU" && p2[0].payloadLen == 0 && p2[0].position.valid;
  for (size_t i = 1; ok2 && i < p2.size(); i++) {
    ok2 = ok2 && (p2[i].flags & kFlagRelayed) && (p2[i].flags & kFlagNoFec) && p2[i].seq == i && p2[i].session == p2[0].session && ((p2[i].flags & kFlagEnd) != 0) == (i == 6);
    const Bytes want = audioOf(static_cast<int>(i - 1), i == 6 ? 96 : 192);
    ok2 = ok2 && p2[i].payloadLen == want.size() && memcmp(p2[i].payload, want.data(), want.size()) == 0;
  }
  CHECK(ok2);                                                                                         // sessione unica, seq 0..6, audio uguale, ultimo accorciato a 96 byte (multiplo di 16)
  CHECK(!r.core.stats().voiceBlocked);
  // un solo canale: mentre parla il nodo v2, la voce V3 si scarta
  for (auto* c : {&v2a, &v2b, &v3a, &v3b, &v3old}) c->raw.clear();
  r.t += 5000;
  r.send(v2a, v2wire(0x0B0B, 0, kFlagStart | kFlagCallsign, "IK5PWR", nullptr, Bytes()));
  r.send(v2a, v2wire(0x0B0B, 1, 0, nullptr, nullptr, audioOf(1)));
  r.send(v3a, v3frame(0, true, false, "IU5HJU", audioOf(2)));
  CHECK(r.core.stats().voiceBlocked == 1 && v2VoicePackets(v2b.raw).size() == 2);
  r.send(v2a, v2wire(0x0B0B, 2, kFlagEnd, nullptr, nullptr, audioOf(3)));
  for (auto* c : {&v2a, &v2b, &v3a, &v3b, &v3old}) c->raw.clear();
  r.send(v3a, v3frame(0, true, true, "IU5HJU", audioOf(4)));                                          // canale libero: ora si puo'
  CHECK(r.core.stats().voiceBlocked == 1 && v3VoiceFrames(v3b.raw).size() == 1 && v2VoicePackets(v2b.raw).size() == 2);
  // un client V3 senza la capacita' non puo' inserire frame di voce; un frame RELAYED non si inoltra
  const uint32_t refused = r.core.stats().v3Refused;
  r.t += 5000;
  r.send(v3old, v3frame(0, true, false, "IU5HJU", audioOf(1)));
  Bytes rel = v3frame(0, true, false, "IU5HJU", audioOf(1));
  rel[2] |= bridge::kVRelayed;
  r.send(v3a, rel);
  CHECK(r.core.stats().v3Refused == refused + 2);
  Bytes ro = v3frame(0, true, false, "IU5HJU", audioOf(1));
  ro[2] |= 0x40;                                                                                      // «solo radio» (bit 6): un frame cosi' non deve arrivare al reflector, e se arriva non si inoltra
  r.send(v3a, ro);
  CHECK(r.core.stats().v3Refused == refused + 3);
}

// la voce V3 e' una trasmissione anche per la dashboard e la mappa: chi parla, dal nodo, con la posizione (09/12/2026)
static void testVoiceBridgeTalk() {
  Rig r;
  Client& v3a = r.add(4, true, kFull);
  r.add(5, true, kFull);
  r.run(8000);
  v3a.raw.clear();
  r.send(v3a, v3frame(0, true, false, "IU5HJU", audioOf(1)));
  const ReflectorCore::Talk t = r.core.currentTalk(r.t);
  CHECK(t.active && t.callsign == "IU5HJU" && t.clientId == 4 && t.packets == 1);
  CHECK(r.core.talker(r.t) == 4);
  r.send(v3a, v3frame(1, false, true, "IU5HJU", audioOf(2)));
  CHECK(!r.core.currentTalk(r.t).active);
}

// Il rapporto di qualita' del nodo V3 (rx_quality.h) si attacca al turno V3 (sessione 0) e il verdetto non dice «rete» per colpa dei pacchetti normali.
static void testQualitaV3() {
  Rig r;
  Client& v3a = r.add(4, true, kFull);
  r.add(5, true, kFull);
  r.run(8000);
  r.send(v3a, v3frame(0, true, false, "IZ5FSN", audioOf(1)));
  for (uint8_t i = 1; i <= 9; i++) r.send(v3a, v3frame(i, false, i == 9, "IZ5FSN", audioOf(i)));
  ReflectorCore::Talk t = r.core.recentTalks().empty() ? r.core.currentTalk(r.t) : r.core.recentTalks()[0];       // con il pacchetto di fine il turno e' gia' fra gli ultimi
  CHECK(t.netPackets == 10 && t.netGaps == 0);                        // contati anche i pacchetti V3
  lcr::QualityReport q; q.session = 0; q.sf = 7; q.mode = 4; q.ended = true; q.snrValid = true; q.rxPackets = 10; q.missing = 0; q.rssiAvgDbm = -66; q.rssiMinDbm = -70; q.snrAvgDb = 10.0f; q.snrMinDb = 8.0f;
  uint8_t b[40], out[kNodeMaxDatagram];
  const size_t n = lcr::encodeQualityReport(q, b, sizeof(b));
  const size_t k = v3a.link->makeQuality(b, n, out, sizeof(out));
  r.core.onDatagram(v3a.ep, out, k, r.t);
  r.pump();
  CHECK(r.core.stats().qualityReports == 1 && r.core.stats().qualityOrphans == 0);
  t = r.core.currentTalk(r.t);
  bool found = t.haveReport;
  if (!found) for (const auto& x : r.core.recentTalks()) if (x.clientId == 4 && x.haveReport) { t = x; found = true; break; }
  CHECK(found && t.report.rxPackets == 10 && t.report.rssiAvgDbm == -66);
  CHECK(ReflectorCore::judge(t).verdict == lcr::Verdict::Good);
  // un secondo rapporto per lo stesso turno non si attacca di nuovo
  r.core.onDatagram(v3a.ep, out, v3a.link->makeQuality(b, n, out, sizeof(out)), r.t);
  r.pump();
  CHECK(r.core.stats().qualityOrphans == 1);
}

static void testVoiceBridgeOff() {
  Rig r(kModeCodec2_1200);                                  // modo voce 1: il ponte non si offre
  r.add(2, false);
  Client& v3 = r.add(4, true, kFull);
  r.run(8000);
  CHECK(v3.link->peerExtensionLen() >= 4 && !(v3.link->peerExtension()[3] & kV3CapVoice));
  Rig q;                                                    // ponte spento dall'opzione: come prima
  q.core.setVoiceBridge(false);
  Client& a = q.add(2, false);
  Client& b = q.add(4, true, kFull);
  q.run(8000);
  b.raw.clear();
  q.send(a, v2wire(1, 0, kFlagStart | kFlagCallsign, "IK5PWR", nullptr, Bytes()));
  q.send(a, v2wire(1, 1, kFlagEnd, nullptr, nullptr, audioOf(0)));
  CHECK(v2VoicePackets(b.raw).size() == 2 && v3VoiceFrames(b.raw).empty() && !(b.link->peerExtension()[3] & kV3CapVoice));
}

// Il nodo V3 si chiama CALL/N: sull'APRS la sorgente e' CALL-SSID (09/12/2026; prima: «nominativo non valido per APRS (IU5HJU/N-10)»)
static void testAprsNodoV3() {
  AprsGate g;
  AprsConfig c; c.enabled = true; c.host = "rotate.aprs2.net"; c.port = 14580; c.login = "N0CALL-10"; c.pass = "-1"; c.minIntervalS = 600;
  g.setConfig(c); g.setState(AprsGate::State::Verified);
  NodeInfo i; i.valid = true; i.latE7 = 437696000; i.lonE7 = 108807000; i.freqKhz = 440000; i.mode = 4; i.ssid = 10; strcpy(i.text, "Nodo VoLoRa V3");
  g.onNodeInfo("IU5HJU/N", i, "rete", 1000);
  std::string line;
  CHECK(g.pending() == 1 && g.pop(line) && line.rfind("IU5HJU-10>APZVLR", 0) == 0 && line.find("440.000MHz") != std::string::npos);
  g.onNodeInfo("IK5PWR/n", i, "rete", 1000);
  CHECK(g.pending() == 1 && g.pop(line) && line.rfind("IK5PWR-10>", 0) == 0);
  g.onNodeInfo("/N", i, "rete", 1000);                         // un nome che e' solo «/N» non e' un nominativo
  CHECK(g.pending() == 0 && g.stats().invalid == 1);
}

// REFL_POSIZIONE (83, 18/12/2026): il nodo dice dove ha sentito una mobile e con che qualita'. Va al gestore «sentito» (tracce, copertura), NON a quello delle posizioni dello START (gateway APRS).
static Bytes posizione(const char* mobile, const Position& pos, uint8_t rung, int16_t rssi, int8_t snr2, uint16_t age) {
  uint8_t c6[6] = {0}, p7[7] = {0};
  bridge::packCall(mobile, c6);
  encodePosition(pos, p7);
  Bytes f = {kV3FrameByte0, kV3SubPosizione};
  f.insert(f.end(), c6, c6 + 6);
  f.insert(f.end(), p7, p7 + 7);
  f.push_back(rung);
  f.push_back(static_cast<uint8_t>(static_cast<uint16_t>(rssi) >> 8));
  f.push_back(static_cast<uint8_t>(rssi));
  f.push_back(static_cast<uint8_t>(snr2));
  f.push_back(static_cast<uint8_t>(age >> 8));
  f.push_back(static_cast<uint8_t>(age));
  return f;
}
static void testPosizione() {
  Rig r;
  Client& v2 = r.add(2, false);
  Client& n = r.add(3, true);
  struct Got { std::string mobile; int32_t lat, lon; uint8_t rung; int rssi; double snr; uint32_t age, now, id; };
  std::vector<Got> got; int startPos = 0;
  r.core.setHeardHandler([&got](const std::string& m, const Position& p, uint8_t rung, int rssi, double snr, uint32_t age, uint32_t now, uint32_t id) { got.push_back({m, p.latE7, p.lonE7, rung, rssi, snr, age, now, id}); });
  r.core.setPositionHandler([&startPos](const std::string&, const Position&, uint32_t, uint32_t, uint8_t) { startPos++; });
  r.run(8000);
  Position pos; pos.valid = true; pos.fromGps = true; pos.latE7 = 437693000; pos.lonE7 = 112559000;
  r.send(n, posizione("IU5HJU", pos, 10, -137, -15, 90));
  CHECK(r.core.stats().v3Positions == 1 && got.size() == 1);
  if (!got.empty()) {
    CHECK(got[0].mobile == "IU5HJU" && std::abs(got[0].lat - 437693000) < 200 && std::abs(got[0].lon - 112559000) < 200);
    CHECK(got[0].rung == 10 && got[0].rssi == -137 && got[0].snr == -7.5 && got[0].age == 90 && got[0].id == 3);   // RSSI oltre i 128 di un byte, SNR in mezzi dB
  }
  CHECK(startPos == 0);                                                   // non e' uno START: il gateway APRS non lo vede
  r.send(v2, posizione("IU5HJU", pos, 10, -80, 8, 0));                    // un client v2 non puo' inserire frame V3
  CHECK(r.core.stats().v3Positions == 1 && got.size() == 1 && r.core.stats().v3Refused >= 1);
  Bytes corta = posizione("IU5HJU", pos, 10, -80, 8, 0); corta.pop_back();
  const uint32_t refused = r.core.stats().v3Refused;
  r.send(n, corta);
  CHECK(r.core.stats().v3Refused == refused + 1 && got.size() == 1);      // 20 byte: scartato
  Bytes cattivo = posizione("IU5HJU", pos, 10, -80, 8, 0); for (int i = 2; i < 8; i++) cattivo[i] = 0xFF;
  r.send(n, cattivo);
  CHECK(r.core.stats().v3Refused == refused + 2 && got.size() == 1);      // nominativo non valido
  Position nessuna; r.send(n, posizione("IK5ABC", nessuna, 10, -80, 8, 0));   // posizione non valida: accettato ma non va al gestore
  CHECK(got.size() == 1);
  CHECK(r.core.stats().badPacket == 0);
}

static Bytes collegamento(const char* a, const char* b, int16_t rssi, uint16_t age) {
  uint8_t ca[6] = {0}, cb[6] = {0};
  bridge::packCall(a, ca); bridge::packCall(b, cb);
  Bytes f = {kV3FrameByte0, kV3SubCollegamento};
  f.insert(f.end(), ca, ca + 6); f.insert(f.end(), cb, cb + 6);
  f.push_back(static_cast<uint8_t>(static_cast<uint16_t>(rssi) >> 8)); f.push_back(static_cast<uint8_t>(rssi));
  f.push_back(static_cast<uint8_t>(age >> 8)); f.push_back(static_cast<uint8_t>(age));
  return f;
}

static void testCollegamento() {   // REFL_COLLEGAMENTO (19/12/2026): due mobili collegate in voce diretta, sentite da un nodo
  Rig r;
  Client& v2 = r.add(2, false);
  Client& n = r.add(3, true);
  struct Got { std::string a, b; int rssi; uint32_t age, id; };
  std::vector<Got> got;
  r.core.setLinkHandler([&got](const std::string& a, const std::string& b, int rssi, uint32_t age, uint32_t, uint32_t id) { got.push_back({a, b, rssi, age, id}); });
  r.run(8000);
  r.send(n, collegamento("IZ5FSN", "IU5HJU", -38, 5));
  CHECK(got.size() == 1 && got[0].a == "IZ5FSN" && got[0].b == "IU5HJU" && got[0].rssi == -38 && got[0].age == 5 && got[0].id == 3);
  r.send(v2, collegamento("IZ5FSN", "IU5HJU", -38, 5));                  // un client v2 non puo' inserire frame V3
  CHECK(got.size() == 1);
  Bytes corta = collegamento("IZ5FSN", "IU5HJU", -38, 5); corta.pop_back();
  r.send(n, corta);
  CHECK(got.size() == 1);
  Bytes cattivo = collegamento("IZ5FSN", "IU5HJU", -38, 5); for (int i = 8; i < 14; i++) cattivo[i] = 0xFF;
  r.send(n, cattivo);
  CHECK(got.size() == 1);
  CHECK(r.core.stats().badPacket == 0);
}


// REFL_NODI (85/86, 25/12/2026): la lista dei nodi collegati, con frequenza e posizione, a richiesta di un nodo V3
static void testNodi() {
  Rig r;
  Client& v2 = r.add(2, false, 0, "IK5PWR");
  Client& a = r.add(3, true, kV3CapFrames | kV3CapDirectory, "IU5HJU/N");
  Client& b = r.add(4, true, kV3CapFrames | kV3CapDirectory, "IZ5FSN/N nodoB");        // etichetta dopo il nominativo, come in clients.conf
  r.add(5, true, kV3CapFrames | kV3CapDirectory, "x y");        // nominativo non valido: non compare
  r.run(8000);
  for (auto* c : {&a, &b}) c->raw.clear();
  r.send(a, Bytes{kV3FrameByte0, kV3SubNodiRichiesta});
  CHECK(r.core.stats().v3NodiRichieste == 1);
  int voci = 0, frames = 0; bool vistoB = false, vistoV2 = false, vistoSe = false;
  for (const auto& raw : a.raw) {
    if (raw.size() < 5 || raw[0] != kV3FrameByte0 || raw[1] != kV3SubNodi) continue;
    frames++;
    CHECK(raw[2] == 1 && raw[3] == 0 && raw.size() == 5u + raw[4] * kV3NodiVoce);
    for (int i = 0; i < raw[4]; i++) {
      const uint8_t* e = raw.data() + 5 + i * kV3NodiVoce; char cs[9];
      CHECK(bridge::unpackCall(e, cs));
      voci++;
      if (!strcmp(cs, "IZ5FSN/N")) { vistoB = true; CHECK(e[17] == 1 && e[9] == 0x80 && e[13] == 0x80); }       // posizione e frequenza non dichiarate
      if (!strcmp(cs, "IK5PWR")) { vistoV2 = true; CHECK(e[17] == 0); }
      if (!strcmp(cs, "IU5HJU/N")) vistoSe = true;
    }
  }
  CHECK(frames == 1 && voci == 2 && vistoB && vistoV2 && !vistoSe);          // il nodo che chiede non compare; il nome non valido neppure
  r.send(v2, Bytes{kV3FrameByte0, kV3SubNodiRichiesta});                     // un client v2 non puo' chiedere
  CHECK(r.core.stats().v3NodiRichieste == 1);
  r.send(a, Bytes{kV3FrameByte0, kV3SubNodiRichiesta, 0});                   // frame con byte in piu': scartato
  CHECK(r.core.stats().v3NodiRichieste == 1);
  CHECK(r.core.stats().badPacket == 0);
}

// MEMORIA a 24 ore (25/12/2026): dopo la scadenza della rubrica (10 minuti) la busta va all'ULTIMO nodo che ha sentito la stazione, con ESITO 3 (consegnato vecchio); oltre le 24 ore e' NON TROVATO
static Bytes inoltroA(const char* dest, const char* src) {
  uint8_t d6[6] = {0}, s6[6] = {0};
  bridge::packCall(dest, d6); bridge::packCall(src, s6);
  Bytes f = {kV3FrameByte0, kV3SubInoltro};
  f.insert(f.end(), d6, d6 + 6); f.insert(f.end(), s6, s6 + 6); f.push_back(3);
  f.push_back(0x3E); f.push_back(15); f.push_back(0x01); f.push_back(0x02);                 // un frame qualunque dentro
  return f;
}
static uint8_t ultimoEsito(Client& c, const char* dest) {
  uint8_t d6[6] = {0}; bridge::packCall(dest, d6); uint8_t code = 255;
  for (const Bytes& raw : c.raw) if ((raw.size() == 9 || raw.size() == 11) && raw[0] == kV3FrameByte0 && raw[1] == kV3SubEsito && memcmp(raw.data() + 2, d6, 6) == 0) code = raw[8];
  return code;
}
static int ultimaEtaMin(Client& c, const char* dest) {          // -1 se l'ultimo esito per questa destinazione non porta l'eta' (solo il codice 3 la porta, 11 byte)
  uint8_t d6[6] = {0}; bridge::packCall(dest, d6); int eta = -1;
  for (const Bytes& raw : c.raw) if (raw.size() == 11 && raw[1] == kV3SubEsito && memcmp(raw.data() + 2, d6, 6) == 0 && raw[8] == kV3EsitoConsegnatoVecchio) eta = (raw[9] << 8) | raw[10];
  return eta;
}
static void testMemoria24Ore() {
  Rig r;
  Client& a = r.add(3, true, kV3CapFrames | kV3CapDirectory, "OK8GG/N");
  Client& b = r.add(4, true, kV3CapFrames | kV3CapDirectory, "IU5HJU/N");
  r.run(8000);
  a.raw.clear(); b.raw.clear();
  uint8_t c6[6] = {0}; bridge::packCall("OK8GG", c6);
  Bytes ann = {kV3FrameByte0, kV3SubAnnuncio, 1}; ann.insert(ann.end(), c6, c6 + 6); ann.push_back(0); ann.push_back(5);       // OK8GG sentita 5 s fa da OK8GG/N
  r.send(a, ann);
  r.send(b, inoltroA("OK8GG", "IU5HJU/N"));
  CHECK(ultimoEsito(b, "OK8GG") == kV3EsitoConsegnato);                      // rubrica fresca: consegnato (0)
  Bytes vuoto = {kV3FrameByte0, kV3SubAnnuncio, 0};
  r.run(120000, 10000); r.send(a, vuoto);                                     // dopo 2 minuti il nodo annuncia senza di lei (non la sente piu')
  r.run(600000, 10000);                                                       // la rubrica fresca scade (10 minuti)
  r.send(b, inoltroA("OK8GG", "IU5HJU/N"));
  CHECK(ultimoEsito(b, "OK8GG") == kV3EsitoConsegnatoVecchio);               // la memoria a 24 ore: all'ultimo nodo che l'ha sentita (ESITO 3)
  CHECK(ultimaEtaMin(b, "OK8GG") >= 10 && ultimaEtaMin(b, "OK8GG") <= 15);   // e porta l'eta' in minuti (circa 12: dopo l'ultimo annuncio sono passati ~12 minuti)
  bool arrivata = false; for (const Bytes& raw : a.raw) if (raw.size() > 14 && raw[0] == kV3FrameByte0 && raw[1] == kV3SubInoltro) arrivata = true;
  CHECK(arrivata);                                                            // e la busta e' arrivata a OK8GG/N
  r.run(25LL * 3600 * 1000, 20000);                                           // passano piu' di 24 ore dall'ultimo ascolto
  r.send(b, inoltroA("OK8GG", "IU5HJU/N"));
  CHECK(ultimoEsito(b, "OK8GG") == kV3EsitoNonTrovato);                       // oltre le 24 ore: non trovata
  r.send(b, inoltroA("ZZ9ZZ", "IU5HJU/N"));
  CHECK(ultimoEsito(b, "ZZ9ZZ") == kV3EsitoNonTrovato);                       // mai sentita da nessuno: non trovata
}

int main() {
  testMemoria24Ore();
  testNodi();
  testCollegamento();
  testPosizione();
  testAprsNodoV3();
  testBridgeStartPersoNominativoDopo();
  testBridgeV2StartPersoNominativoDopo();
  testVoiceBridge();
  testVoiceBridgeTalk();
  testQualitaV3();
  testVoiceBridgeOff();
  testDeclaration();
  testV2ClientCannotInject();
  testDirectoryAndRouting();
  testDirectoryExpires();
  testAnnouncementWithOldAge();
  testKeyChangeResetsV3();
  testMalformedFrames();
  testRateLimits();
  testByteBudget();
  testAnnounceRate();
  testQualityTolerance();
  testObjectCap();
  TEST_MAIN_END();
}
