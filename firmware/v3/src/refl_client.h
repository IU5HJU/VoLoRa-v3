// CLIENT DEL REFLECTOR V3 per il nodo (07/12/2026). Il collegamento e' quello della v2, NON modificato: `lcr::NodeLink` (lib/voicecore/node_link.*: HELLO, sfida, risposta, keepalive, datagrammi firmati con
// HMAC-SHA256 e contatore), lo stesso che usano i nodi Internet della v2. Qui si aggiunge solo l'estensione V3 (docs/reflector-v3.md): nei HELLO e KEEPALIVE, dopo i 9 byte di stato, 'V' '3', revisione e capacita'
// (bit 0 vuole i frame V3, bit 1 manda l'annuncio della rubrica); e i tre frame: REFL_ANNUNCIO (80, il nodo dice quali stazioni sente), REFL_INOLTRO (81, busta con un frame dentro) e REFL_ESITO (82).
// Senza socket ne' orologio: il firmware passa i datagrammi (UDP del Wi-Fi) e l'ora. Provato sul PC (tests/test_refl_client.cpp) e contro il VERO reflector C++ della v2 con la patch V3 su socket UDP
// (tests/interop/test_refl_client.py). STUDIO: mai su una scheda.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../lib/voicecore/node_link.h"
#include "../lib/voicecore/sha256.h"
#include "mesh_group.h"

namespace v3 {
namespace refl {

constexpr uint8_t kSubVoceFrame = 13;                    // VOCE 14/13
constexpr uint8_t kSubAnnuncio = 80, kSubInoltro = 81, kSubEsito = 82, kSubPosizione = 83, kSubCollegamento = 84;      // 83 (18/12/2026): il nodo dice al reflector dove ha sentito una mobile e con che qualita'
constexpr uint8_t kSubNodiRichiesta = 85, kSubNodi = 86;      // 25/12/2026: il nodo chiede la lista dei nodi collegati al reflector (nominativo, frequenza, posizione) e la riceve in frame da 12 voci
constexpr size_t kNodiVoceBytes = 18, kNodiPerFrame = 12;
constexpr int32_t kPosIgnota = static_cast<int32_t>(0x80000000u);
constexpr uint8_t kEsitoConsegnato = 0, kEsitoNonTrovato = 1, kEsitoRifiutato = 2;
constexpr uint8_t kRevision = 1, kCapFrames = 1, kCapDirectory = 2, kCapVoice = 4;     // kCapVoice (09/12/2026): il nodo scambia la VOCE col ponte del reflector (reflector-v3.md punto 12)
constexpr size_t kMaxInner = 235;                     // un frame V3 dentro la busta (un datagramma)
constexpr int kMaxAnnounce = 20;                      // voci di un annuncio

struct AnnEntry { char call[9]; uint16_t ageS; };     // una stazione sentita e da quanti secondi

// REFL_POSIZIONE (83, nodo -> reflector, 18/12/2026, docs/copertura-nodi-v3.md §7): una mobile sentita dal nodo. 21 byte:
//   [0] 0x3E  [1] 83  [2-7] nominativo compatto della mobile  [8-14] blocco di posizione (7 byte, come nel BEACON: GPS binario o locatore)  [15] gradino (10 = R10, 5 = R5)
//   [16-17] RSSI in dBm (int16, big endian)  [18] SNR in mezzi dB (int8: -7,5 dB = -15)  [19-20] secondi trascorsi da quando il nodo l'ha sentita (uint16, 0 = ora)
// Il reflector riconosce il nodo dal collegamento (non c'e' il nominativo del nodo nel frame).
// REFL_COLLEGAMENTO (19/12/2026): il nodo ha sentito a R10 la negoziazione della voce diretta fra due mobili (CONFIRM o ACK): «A e B sono collegate». 18 byte:
//   [0] 0x3E  [1] 84  [2-7] nominativo compatto di chi manda il frame (A)  [8-13] nominativo dell'altra (B)  [14-15] RSSI in dBm (int16)  [16-17] secondi trascorsi (uint16, 0 = ora)
// Le posizioni di A e B il reflector le ha gia' (REFL_POSIZIONE, mandata per ogni frame di sessione): la linea in mappa va fra le ultime due posizioni note.
constexpr size_t kCollegamentoBytes = 18;
struct Collegamento { char a[9]; char b[9]; int16_t rssi; uint16_t ageS; };
inline size_t encCollegamento(uint8_t* out, size_t cap, const Collegamento& c) {
  if (cap < kCollegamentoBytes) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubCollegamento;
  if (!mesh::packCall(c.a, out + 2) || !mesh::packCall(c.b, out + 8)) return 0;
  out[14] = static_cast<uint8_t>(static_cast<uint16_t>(c.rssi) >> 8); out[15] = static_cast<uint8_t>(c.rssi); out[16] = static_cast<uint8_t>(c.ageS >> 8); out[17] = static_cast<uint8_t>(c.ageS);
  return kCollegamentoBytes;
}
inline bool decCollegamento(const uint8_t* f, size_t n, Collegamento* c) {
  if (n != kCollegamentoBytes || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubCollegamento || !mesh::unpackCall(f + 2, c->a) || !mesh::unpackCall(f + 8, c->b)) return false;
  c->rssi = static_cast<int16_t>((f[14] << 8) | f[15]); c->ageS = static_cast<uint16_t>((f[16] << 8) | f[17]);
  return true;
}
constexpr size_t kPosizioneBytes = 21;
struct Posizione { char mobile[9]; uint8_t pos[7]; uint8_t rung; int16_t rssi; int8_t snr2; uint16_t ageS; };
inline size_t encPosizione(uint8_t* out, size_t cap, const Posizione& p) {
  if (cap < kPosizioneBytes) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubPosizione;
  if (!mesh::packCall(p.mobile, out + 2)) return 0;
  std::memcpy(out + 8, p.pos, 7); out[15] = p.rung;
  out[16] = static_cast<uint8_t>(static_cast<uint16_t>(p.rssi) >> 8); out[17] = static_cast<uint8_t>(p.rssi);
  out[18] = static_cast<uint8_t>(p.snr2); out[19] = static_cast<uint8_t>(p.ageS >> 8); out[20] = static_cast<uint8_t>(p.ageS);
  return kPosizioneBytes;
}
inline bool decPosizione(const uint8_t* f, size_t n, Posizione* p) {
  if (n != kPosizioneBytes || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubPosizione || !mesh::unpackCall(f + 2, p->mobile)) return false;
  std::memcpy(p->pos, f + 8, 7); p->rung = f[15];
  p->rssi = static_cast<int16_t>((f[16] << 8) | f[17]); p->snr2 = static_cast<int8_t>(f[18]); p->ageS = static_cast<uint16_t>((f[19] << 8) | f[20]);
  return true;
}

// REFL_NODI (86): [0x3E, 86, totale frame, indice, quanti, voci...]; una voce: nominativo compatto (6), frequenza kHz (3), latitudine E7 (4), longitudine E7 (4), flag (1: bit 0 = nodo V3)
struct NodoRef { char call[9]; uint32_t freqKhz; int32_t latE7, lonE7; bool v3; bool hasPos() const { return latE7 != kPosIgnota && lonE7 != kPosIgnota; } };
struct NodiFrame { uint8_t tot, idx, n; NodoRef nodo[kNodiPerFrame]; };
inline size_t encNodiRichiesta(uint8_t* out, size_t cap) { if (cap < 2) return 0; out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubNodiRichiesta; return 2; }
inline bool decNodi(const uint8_t* f, size_t n, NodiFrame* o) {
  if (n < 5 || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubNodi) return false;
  o->tot = f[2]; o->idx = f[3]; o->n = f[4];
  if (o->tot == 0 || o->idx >= o->tot || o->n > kNodiPerFrame || n != 5 + static_cast<size_t>(o->n) * kNodiVoceBytes) return false;
  for (int i = 0; i < o->n; i++) {
    const uint8_t* e = f + 5 + i * kNodiVoceBytes; NodoRef& r = o->nodo[i];
    if (!mesh::unpackCall(e, r.call)) return false;
    r.freqKhz = (static_cast<uint32_t>(e[6]) << 16) | (static_cast<uint32_t>(e[7]) << 8) | e[8];
    r.latE7 = static_cast<int32_t>((static_cast<uint32_t>(e[9]) << 24) | (static_cast<uint32_t>(e[10]) << 16) | (static_cast<uint32_t>(e[11]) << 8) | e[12]);
    r.lonE7 = static_cast<int32_t>((static_cast<uint32_t>(e[13]) << 24) | (static_cast<uint32_t>(e[14]) << 16) | (static_cast<uint32_t>(e[15]) << 8) | e[16]);
    r.v3 = (e[17] & 1) != 0;
  }
  return true;
}

// ---- frame (stesso formato di tools/frame_mesh.py: byte 0 = versione 3 e tipo 14, byte 1 = sottotipo) ----
inline size_t encAnnuncio(uint8_t* out, size_t cap, const AnnEntry* e, int n) {
  if (n > kMaxAnnounce) n = kMaxAnnounce;
  if (n < 0 || cap < 3 + 8 * static_cast<size_t>(n)) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubAnnuncio; out[2] = static_cast<uint8_t>(n);
  size_t p = 3;
  for (int i = 0; i < n; i++) {
    if (!mesh::packCall(e[i].call, out + p)) return 0;
    out[p + 6] = static_cast<uint8_t>(e[i].ageS >> 8); out[p + 7] = static_cast<uint8_t>(e[i].ageS);
    p += 8;
  }
  return p;
}
inline size_t encInoltro(uint8_t* out, size_t cap, const char* dest, const char* src, uint8_t ttl, const uint8_t* inner, size_t innerLen) {
  if (innerLen > kMaxInner || cap < 15 + innerLen) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubInoltro;
  if (!mesh::packCall(dest, out + 2) || !mesh::packCall(src, out + 8)) return 0;
  out[14] = ttl;
  if (innerLen) std::memcpy(out + 15, inner, innerLen);
  return 15 + innerLen;
}
inline size_t encEsito(uint8_t* out, size_t cap, const char* dest, uint8_t code) {
  if (cap < 9) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubEsito;
  if (!mesh::packCall(dest, out + 2)) return 0;
  out[8] = code;
  return 9;
}
struct Inoltro { char dest[9]; char src[9]; uint8_t ttl; const uint8_t* inner; size_t innerLen; };
inline bool decInoltro(const uint8_t* f, size_t n, Inoltro* o) {
  if (n < 15 || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubInoltro) return false;
  if (!mesh::unpackCall(f + 2, o->dest) || !mesh::unpackCall(f + 8, o->src)) return false;
  o->ttl = f[14]; o->inner = f + 15; o->innerLen = n - 15;
  return true;
}
// Il codice 3 (consegnato all'ultimo nodo che l'ha sentita, da piu' di 10 minuti) porta in coda l'eta' in minuti (2 byte, big endian); ageMin = -1 se non c'e' (25/12/2026)
inline bool decEsito(const uint8_t* f, size_t n, char dest[9], uint8_t* code, int* ageMin = nullptr) {
  if (ageMin) *ageMin = -1;
  if ((n != 9 && !(n == 11 && f[8] == 3)) || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubEsito) return false;
  if (!mesh::unpackCall(f + 2, dest)) return false;
  *code = f[8];
  if (n == 11 && ageMin) *ageMin = (f[9] << 8) | f[10];
  return true;
}
inline bool decAnnuncio(const uint8_t* f, size_t n, AnnEntry* e, int cap, int* count) {      // serve ai test (il nodo non riceve annunci dal reflector)
  if (n < 3 || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh || f[1] != kSubAnnuncio) return false;
  const int c = f[2];
  if (n < 3 + 8 * static_cast<size_t>(c) || c > cap) return false;
  for (int i = 0; i < c; i++) { if (!mesh::unpackCall(f + 3 + 8 * i, e[i].call)) return false; e[i].ageS = static_cast<uint16_t>((f[9 + 8 * i] << 8) | f[10 + 8 * i]); }
  *count = c;
  return true;
}

// ---- il client ----
class ReflClient {
 public:
  struct Config { uint32_t nodeId = 0, reflectorId = 0; uint8_t key[lcr::kNodeKeyBytes] = {0}; };
  struct Event {
    enum Type : uint8_t { None, GotInoltro, GotEsito, GotVoice, GotNodi } type = None;
    NodiFrame nodi{};                                 // GotNodi: un frame della lista dei nodi collegati
    const uint8_t* voice = nullptr; size_t voiceLen = 0;            // GotVoice: un frame VOCE 14/13 (gia' RELAYED dal reflector); valido finche' il buffer resta
    Inoltro inoltro{};                                // valido finche' il buffer del datagramma ricevuto resta (copiare prima di tornare)
    char dest[9] = ""; uint8_t code = 0; int ageMin = -1;      // GotEsito (ageMin: solo con il codice 3)
  };

  ReflClient(const Config& cfg, uint32_t bootId, uint32_t (*rng)()) : cfg_(cfg), link_(toLink(cfg), bootId, rng) {}

  // ----- cosa spedire: da chiamare finche' ritorna > 0 e mandare i byte al reflector (UDP) -----
  size_t nextDatagram(uint8_t* out, size_t cap, uint32_t nowMs) {
    if (qn_ > 0) { const size_t n = q_[qh_].len; if (n > cap) return 0; std::memcpy(out, q_[qh_].d, n); qh_ = (qh_ + 1) % kQ; qn_--; return n; }
    uint8_t tmp[lcr::kNodeMaxDatagram];
    size_t n = link_.maintenance(nowMs, tmp, sizeof(tmp));       // HELLO ogni 2 s a collegamento giu', KEEPALIVE ogni 20 s a collegamento su
    if (!n) return 0;
    n = finalize(tmp, n);
    if (n > cap) return 0;
    std::memcpy(out, tmp, n);
    return n;
  }
  // ----- i frame da mandare -----
  bool sendVoice(const uint8_t* f, size_t n) { return voice_ && link_.linkUp(lastMs_) && n >= 4 && queuePacket(f, n); }       // un frame VOCE 14/13 della radio, verso il ponte (solo se il collegamento e' su)
  // La presentazione del nodo al reflector (stesso formato di lib/voicecore/node_info.h, NodeMsg kNodeInfo): posizione, frequenza, modo voce, SSID APRS e un testo (al massimo 40 caratteri).
  // Senza, il reflector non ha ne' la mappa ne' la distanza del nodo (e puo' usare una presentazione vecchia della cache). Scritta qui per non portare node_info.cpp nel firmware.
  bool sendNodeInfo(int32_t latE7, int32_t lonE7, uint32_t freqKhz, uint8_t mode, uint8_t ssid, const char* text) {
    uint8_t b[16 + 40]; size_t n = std::strlen(text ? text : ""); if (n > 40) n = 40;
    b[0] = 1;
    for (int i = 0; i < 4; i++) { b[1 + i] = static_cast<uint8_t>(static_cast<uint32_t>(latE7) >> (24 - 8 * i)); b[5 + i] = static_cast<uint8_t>(static_cast<uint32_t>(lonE7) >> (24 - 8 * i)); b[9 + i] = static_cast<uint8_t>(freqKhz >> (24 - 8 * i)); }
    b[13] = mode; b[14] = ssid; b[15] = static_cast<uint8_t>(n);
    if (n) std::memcpy(b + 16, text, n);
    uint8_t d[lcr::kNodeMaxDatagram];
    const size_t k = link_.makeInfo(b, 16 + n, d, sizeof(d));
    return k && queue(d, k);
  }
  // Il rapporto di ricezione di un turno (rx_quality.h, 19 byte): datagramma firmato kNodeQuality, come il nodo v2.
  bool sendQuality(const uint8_t* r, size_t n) { uint8_t d[lcr::kNodeMaxDatagram]; const size_t k = voice_ && link_.linkUp(lastMs_) ? link_.makeQuality(r, n, d, sizeof(d)) : 0; return k && queue(d, k); }
  void setVoice(bool on) { voice_ = on; }                                                      // dichiara la capacita' VOCE (solo i nodi con la stazione ripetitore)
  // Una mobile sentita (REFL_POSIZIONE). Solo a collegamento su, e lascia sempre posto nella coda agli inoltri degli oggetti (gli ultimi 3 posti non sono per le posizioni).
  bool sendPosizione(const Posizione& p) {
    if (!link_.linkUp(lastMs_) || qn_ > kQ - 4) return false;
    uint8_t f[kPosizioneBytes]; const size_t k = encPosizione(f, sizeof f, p);
    return k && queuePacket(f, k);
  }
  bool sendCollegamento(const Collegamento& c) {
    if (!link_.linkUp(lastMs_) || qn_ > kQ - 4) return false;
    uint8_t f[kCollegamentoBytes]; const size_t k = encCollegamento(f, sizeof f, c);
    return k && queuePacket(f, k);
  }
  bool sendNodiRichiesta() { if (!link_.linkUp(lastMs_) || qn_ > kQ - 4) return false; uint8_t f[2]; const size_t k = encNodiRichiesta(f, sizeof f); return k && queuePacket(f, k); }
  bool sendAnnuncio(const AnnEntry* e, int n) { uint8_t f[3 + 8 * kMaxAnnounce]; const size_t k = encAnnuncio(f, sizeof(f), e, n); return k && queuePacket(f, k); }
  bool sendInoltro(const char* dest, const char* src, uint8_t ttl, const uint8_t* inner, size_t len) { uint8_t f[15 + kMaxInner]; const size_t k = encInoltro(f, sizeof(f), dest, src, ttl, inner, len); return k && queuePacket(f, k); }

  // ----- un datagramma arrivato dal reflector -----
  Event onDatagram(const uint8_t* d, size_t n, uint32_t nowMs) {
    Event ev;
    lastMs_ = nowMs;
    lcr::NodeLink::Rx& rx = link_.onDatagram(d, n, nowMs);
    for (size_t i = 0; i < rx.nReplies; i++) queue(rx.replies[i].data, rx.replies[i].len);
    if (rx.kind == lcr::NodeLink::Kind::Control && n >= lcr::kNodeHeaderBytes + 4 + lcr::kNodeSigBytes && (d[3] == lcr::kNodeHello || d[3] == lcr::kNodeKeepalive)) {
      const size_t len = d[17];
      if (len >= 13 && d[18 + 9] == 'V' && d[18 + 10] == '3') { peerV3_ = true; peerRev_ = d[18 + 11]; peerCaps_ = d[18 + 12]; }       // il reflector V3 si dichiara nei suoi keepalive
    }
    if (rx.kind != lcr::NodeLink::Kind::Packet || !rx.packet || rx.packetLen < 2) return ev;
    if (voice_ && rx.packetLen >= 4 && rx.packet[0] == static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh) && rx.packet[1] == kSubVoceFrame) { ev.type = Event::GotVoice; ev.voice = rx.packet; ev.voiceLen = rx.packetLen; return ev; }
    if (decInoltro(rx.packet, rx.packetLen, &ev.inoltro)) { ev.type = Event::GotInoltro; return ev; }
    if (decEsito(rx.packet, rx.packetLen, ev.dest, &ev.code, &ev.ageMin)) { ev.type = Event::GotEsito; return ev; }
    if (decNodi(rx.packet, rx.packetLen, &ev.nodi)) { ev.type = Event::GotNodi; return ev; }
    return ev;
  }

  bool linkUp(uint32_t nowMs) const { return link_.linkUp(nowMs); }
  bool reflectorIsV3() const { return peerV3_; }
  uint8_t reflectorCaps() const { return peerCaps_; }
  const lcr::NodeLink::Stats& stats() const { return link_.stats(); }
  uint32_t dropped() const { return dropped_; }

 private:
  static lcr::NodeLink::Config toLink(const Config& c) { lcr::NodeLink::Config l; l.nodeId = c.nodeId; l.peerId = c.reflectorId; std::memcpy(l.key, c.key, sizeof(l.key)); l.channel = 0; return l; }
  // Un HELLO o KEEPALIVE esce con l'estensione V3 dopo i 9 byte di stato (a zero l'indirizzo pubblico se non c'e'): si riscrive la lunghezza e si rifirma (stessa chiave, stesso contatore).
  size_t finalize(uint8_t* d, size_t n) {
    if (n < lcr::kNodeHeaderBytes + lcr::kNodeSigBytes || (d[3] != lcr::kNodeHello && d[3] != lcr::kNodeKeepalive)) return n;
    size_t len = d[17];
    if (len < 5 || len > 9) return n;
    while (len < 9) d[lcr::kNodeHeaderBytes + len++] = 0;
    d[27] = 'V'; d[28] = '3'; d[29] = kRevision; d[30] = static_cast<uint8_t>(kCapFrames | kCapDirectory | (voice_ ? kCapVoice : 0));
    len = 13; d[17] = static_cast<uint8_t>(len);
    uint8_t mac[lcr::kSha256Bytes];
    lcr::hmacSha256(cfg_.key, lcr::kNodeKeyBytes, d, lcr::kNodeHeaderBytes + len, mac);
    std::memcpy(d + lcr::kNodeHeaderBytes + len, mac, lcr::kNodeSigBytes);
    return lcr::kNodeHeaderBytes + len + lcr::kNodeSigBytes;
  }
  bool queuePacket(const uint8_t* wire, size_t len) {
    uint8_t d[lcr::kNodeMaxDatagram];
    const size_t n = link_.makePacket(wire, len, d, sizeof(d));
    return n && queue(d, n);
  }
  bool queue(const uint8_t* d, size_t n) {
    uint8_t tmp[lcr::kNodeMaxDatagram];
    if (n > sizeof(tmp)) return false;
    std::memcpy(tmp, d, n);
    n = finalize(tmp, n);
    if (qn_ >= kQ) { dropped_++; return false; }
    Slot& s = q_[(qh_ + qn_) % kQ]; std::memcpy(s.d, tmp, n); s.len = n; qn_++;
    return true;
  }
  static constexpr int kQ = 10;
  struct Slot { uint8_t d[lcr::kNodeMaxDatagram]; size_t len = 0; };
  Config cfg_;
  lcr::NodeLink link_;
  Slot q_[kQ]; int qh_ = 0, qn_ = 0;
  bool peerV3_ = false; uint8_t peerRev_ = 0, peerCaps_ = 0;
  uint32_t dropped_ = 0, lastMs_ = 0;
  bool voice_ = false;
};

}  // namespace refl
}  // namespace v3
