// Frame e regole del GRUPPO di ripetitori (docs/mesh-v3.md, docs/allineamento-mesh.md): GRUPPO 14/5, HAVE 14/10, GRAFO 14/11, BEACON, nominativo compatto, assegnazione dei blocchi
// ai ripetitori, scelta della modalita' (due fasi / ping-pong) e decisione dal grafo di ascolto. Porta di tools/frame_mesh.py e tools/grafo_ascolto.py; provata contro il riferimento
// Python (tests/test_mesh.cpp con tests/vettori/mesh.txt). Senza memoria dinamica. STUDIO: mai eseguito su una scheda.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <strings.h>

#include "estimate.h"

namespace v3 {
namespace mesh {

constexpr uint8_t kVersion = 3, kTBeacon = 13, kTMesh = 14;
constexpr uint8_t kSubGroup = 5, kSubHave = 10, kSubGrafo = 11, kSubTesto = 12;
constexpr uint8_t kAdmit = 0, kExclude = 1, kReserve = 2;                // stato di un membro nel GRUPPO
constexpr uint8_t kModeTwoPhase = 0, kModePingPong = 1;
constexpr uint8_t kGrafoSender = 254, kGrafoDest = 255;
constexpr int kMaxMembers = 16, kMaxRelays = 8, kMaxGrafo = 66;

// ------------------------------------------------------------------------------------------------ nominativo compatto (6 bit per carattere, 8 caratteri in 6 byte)
inline int charCode(char c) {
  if (c >= '0' && c <= '9') return 1 + (c - '0');
  if (c >= 'A' && c <= 'Z') return 11 + (c - 'A');
  if (c >= 'a' && c <= 'z') return 11 + (c - 'a');   // maiuscolo
  if (c == '/') return 37;
  if (c == '-') return 38;
  return -1;
}
inline char codeChar(int k) {
  if (k >= 1 && k <= 10) return static_cast<char>('0' + k - 1);
  if (k >= 11 && k <= 36) return static_cast<char>('A' + k - 11);
  return k == 37 ? '/' : '-';
}
// false se il nominativo non e' codificabile (1-8 caratteri fra cifre, lettere, '/' e '-')
inline bool packCall(const char* call, uint8_t out[6]) {
  const size_t n = strlen(call);
  if (n < 1 || n > 8) return false;
  uint64_t v = 0;
  for (size_t i = 0; i < 8; i++) {
    int k = 0;
    if (i < n) { k = charCode(call[i]); if (k < 0) return false; }
    v = (v << 6) | static_cast<uint64_t>(k);
  }
  for (int i = 0; i < 6; i++) out[i] = static_cast<uint8_t>(v >> (8 * (5 - i)));
  return true;
}
// legge 6 byte; out e' un testo da 9 caratteri; false se un codice non e' valido (>= 39). Si ferma al primo zero, come il riferimento Python.
inline bool unpackCall(const uint8_t* b, char out[9]) {
  uint64_t v = 0;
  for (int i = 0; i < 6; i++) v = (v << 8) | b[i];
  size_t n = 0;
  for (int i = 0; i < 8; i++) {
    const int k = static_cast<int>((v >> (6 * (7 - i))) & 63);
    if (k == 0) break;
    if (k >= 39) { out[0] = 0; return false; }
    out[n++] = codeChar(k);
  }
  out[n] = 0;
  return true;
}

// ------------------------------------------------------------------------------------------------ funzioni di supporto
inline uint32_t crc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}
// rimescolamento a 32 bit di MurmurHash3 (non lineare)
inline uint32_t fmix32(uint32_t x) {
  x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13; x *= 0xC2B2AE35u; x ^= x >> 16;
  return x;
}
// slot di risposta di un ricevitore nel giro `rnd` del CQ di gruppo (prima di entrare nel gruppo): fmix32(CRC32(nominativo maiuscolo) ^ giro * 0x9E3779B1) % n
inline int slotOf(const char* call, uint8_t rnd, int n) {
  uint8_t u[16];
  size_t len = strlen(call);
  if (len > sizeof(u)) len = sizeof(u);
  for (size_t i = 0; i < len; i++) u[i] = static_cast<uint8_t>(call[i] >= 'a' && call[i] <= 'z' ? call[i] - 32 : call[i]);
  return static_cast<int>(fmix32(crc32(u, len) ^ (static_cast<uint32_t>(rnd) * 0x9E3779B1u)) % static_cast<uint32_t>(n));
}

// ------------------------------------------------------------------------------------------------ writer e lettura a big endian
namespace detail {
struct W {
  uint8_t* p; size_t cap, n; bool ok;
  W(uint8_t* b, size_t c) : p(b), cap(c), n(0), ok(true) {}
  void u8(uint32_t v) { if (n < cap) p[n++] = static_cast<uint8_t>(v); else ok = false; }
  void u16(uint32_t v) { u8(v >> 8); u8(v); }
  void u32(uint32_t v) { u16(v >> 16); u16(v); }
  void u64(uint64_t v) { u32(static_cast<uint32_t>(v >> 32)); u32(static_cast<uint32_t>(v)); }
  void s8(int v) { u8(static_cast<uint8_t>(v < -128 ? -128 : v > 127 ? 127 : v)); }
  void call(const uint8_t c6[6]) { for (int i = 0; i < 6; i++) u8(c6[i]); }
};
inline uint32_t rd(const uint8_t* b, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v = (v << 8) | b[i]; return v; }
inline uint64_t rd64(const uint8_t* b) { return (static_cast<uint64_t>(rd(b, 4)) << 32) | rd(b + 4, 4); }
inline int s8round(double v) { const long r = std::lround(v); return r < -128 ? -128 : r > 127 ? 127 : static_cast<int>(r); }
}  // namespace detail

// ------------------------------------------------------------------------------------------------ BEACON (7 byte)
inline size_t encBeacon(uint8_t* out, size_t cap, const char* call) {
  uint8_t c[6];
  if (cap < 7 || !packCall(call, c)) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTBeacon);
  memcpy(out + 1, c, 6);
  return 7;
}
inline bool decodeBeacon(const uint8_t* b, size_t n, char call[9]) {
  if (n != 7 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTBeacon) return false;
  return unpackCall(b + 1, call);
}

// BEACON con l'ora (02/12/2026): 16 byte = i 7 del BEACON + secondi Unix (32 bit) + millisecondi (16 bit, 0-999) + incertezza (16 bit, ms) + salti (8 bit)
// Con 18 byte (05/12/2026, Road9 della roadmap del nodo) il BEACON porta anche la FINESTRA DATI del nodo: secondi alla prossima finestra (0-254; 255 = dati sempre aperti) e durata in secondi.
constexpr uint8_t kWinAlwaysOpen = 255;
struct BeaconTime { char call[9]; bool hasTime = false; uint64_t utcMs = 0; uint16_t sigmaMs = 0; uint8_t hops = 0; bool hasWindow = false; uint8_t winIn = 0, winLen = 0; };
inline size_t encBeaconTime(uint8_t* out, size_t cap, const char* call, uint64_t utcMs, uint16_t sigmaMs, uint8_t hops) {
  if (cap < 16 || sigmaMs == 0 || utcMs >= (1ull << 32) * 1000ull || !encBeacon(out, cap, call)) return 0;
  const uint32_t sec = static_cast<uint32_t>(utcMs / 1000);
  const uint16_t ms = static_cast<uint16_t>(utcMs % 1000);
  out[7] = static_cast<uint8_t>(sec >> 24); out[8] = static_cast<uint8_t>(sec >> 16); out[9] = static_cast<uint8_t>(sec >> 8); out[10] = static_cast<uint8_t>(sec);
  out[11] = static_cast<uint8_t>(ms >> 8); out[12] = static_cast<uint8_t>(ms);
  out[13] = static_cast<uint8_t>(sigmaMs >> 8); out[14] = static_cast<uint8_t>(sigmaMs); out[15] = hops;
  return 16;
}
inline size_t encBeaconWindow(uint8_t* out, size_t cap, const char* call, uint64_t utcMs, uint16_t sigmaMs, uint8_t hops, uint8_t winIn, uint8_t winLen) {
  if (cap < 18 || encBeaconTime(out, cap, call, utcMs, sigmaMs, hops) != 16) return 0;
  out[16] = winIn; out[17] = winLen;
  return 18;
}
inline bool decodeBeaconTime(const uint8_t* b, size_t n, BeaconTime* t) {
  if ((n != 7 && n != 16 && n != 18) || (b[0] >> 4) != kVersion || (b[0] & 15) != kTBeacon || !unpackCall(b + 1, t->call)) return false;
  t->hasTime = false; t->hasWindow = false;
  if (n == 16 || n == 18) {
    const uint32_t sec = (static_cast<uint32_t>(b[7]) << 24) | (static_cast<uint32_t>(b[8]) << 16) | (static_cast<uint32_t>(b[9]) << 8) | b[10];
    const uint16_t ms = static_cast<uint16_t>((b[11] << 8) | b[12]), sg = static_cast<uint16_t>((b[13] << 8) | b[14]);
    if (ms > 999 || sg == 0) return false;
    t->hasTime = true; t->utcMs = static_cast<uint64_t>(sec) * 1000 + ms; t->sigmaMs = sg; t->hops = b[15];
    if (n == 18) { t->hasWindow = true; t->winIn = b[16]; t->winLen = b[17]; }
  }
  return true;
}

// BEACON «torno a R10» (16/12/2026, docs/hello-r10-nodo-v3.md §17): il nodo lo manda A R5 quando scade la tenuta, prima di tornare a riposo su R10. Le mobili in voce ascoltano solo R5: sentito questo BEACON
// sanno che il nodo dorme e che al prossimo PTT serve la sveglia (HELLO R10 «voce»). 9 byte = i 7 del BEACON + tipo (1 = torno a R10) + tenuta in secondi. I decoder vecchi (7, 16, 18 byte) lo scartano.
constexpr uint8_t kBeaconLeaving = 1;
inline size_t encBeaconLeaving(uint8_t* out, size_t cap, const char* call, uint8_t holdS) {
  if (cap < 9 || encBeacon(out, cap, call) != 7) return 0;
  out[7] = kBeaconLeaving; out[8] = holdS;
  return 9;
}
inline bool decodeBeaconLeaving(const uint8_t* b, size_t n, char call[9], uint8_t* holdS) {
  if (n != 9 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTBeacon || b[7] != kBeaconLeaving || !unpackCall(b + 1, call)) return false;
  *holdS = b[8];
  return true;
}

// BEACON di POSIZIONE (17/12/2026, docs/posizione-r10-v3.md §5 punto 5; PREDISPOSTO: nessun comportamento collegato): la mobile manda a R10 nominativo e posizione, senza ACK. 15 byte = i 7 del BEACON + tipo (2 = posizione)
// + i 7 byte del blocco di posizione (`position.h`, kPositionBytes). A R10 dura 1,155 s. I decoder vecchi (7, 9, 16, 18 byte) lo scartano.
constexpr uint8_t kBeaconPosition = 2;
inline size_t encBeaconPosition(uint8_t* out, size_t cap, const char* call, const uint8_t* pos7) {
  if (cap < 15 || encBeacon(out, cap, call) != 7) return 0;
  out[7] = kBeaconPosition; memcpy(out + 8, pos7, 7);
  return 15;
}
inline bool decodeBeaconPosition(const uint8_t* b, size_t n, char call[9], uint8_t pos7[7]) {
  if (n != 15 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTBeacon || b[7] != kBeaconPosition || !unpackCall(b + 1, call)) return false;
  memcpy(pos7, b + 8, 7);
  return true;
}

// ------------------------------------------------------------------------------------------------ TESTO 14/12 (02/12/2026)
// Testo breve del dispositivo mobile, senza telefono, GPS, NTP, orologio ne' sessione. Corpo: nominativo (6), posizione (7), identificativo (1), lunghezza (1), testo ASCII (1-150).
constexpr size_t kTextMax = 150;
inline bool isValidText(const char* t, size_t n) {
  if (n < 1 || n > kTextMax) return false;
  for (size_t i = 0; i < n; i++) { const unsigned char c = static_cast<unsigned char>(t[i]); if (c < 0x20 || c > 0x7E || c == '{' || c == '}') return false; }
  return true;
}
struct Testo { char call[9]; uint8_t pos[7]; uint8_t ident = 0; char text[kTextMax + 1]; size_t len = 0; };
inline size_t encTesto(uint8_t* out, size_t cap, const char* call, const uint8_t* pos7, uint8_t ident, const char* text, size_t n) {
  uint8_t c[6];
  if (!isValidText(text, n) || cap < 17 + n || !packCall(call, c)) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTMesh); out[1] = kSubTesto;
  memcpy(out + 2, c, 6); memcpy(out + 8, pos7, 7); out[15] = ident; out[16] = static_cast<uint8_t>(n); memcpy(out + 17, text, n);
  return 17 + n;
}
inline bool decodeTesto(const uint8_t* b, size_t len, Testo* t) {
  if (len < 17 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubTesto) return false;
  const size_t n = b[16];
  if (len != 17 + n || !isValidText(reinterpret_cast<const char*>(b + 17), n) || !unpackCall(b + 2, t->call)) return false;
  if (b[8] > 1) return false;                                                    // tipo di posizione: 0 locatore, 1 GPS
  if (b[8] == 0) for (int i = 9; i < 15; i++) if (b[i] > 0x7F) return false;     // il locatore e' ASCII
  memcpy(t->pos, b + 8, 7); t->ident = b[15]; memcpy(t->text, b + 17, n); t->text[n] = 0; t->len = n;
  return true;
}

// ------------------------------------------------------------------------------------------------ MSG 14/15 e MSG_ACK 14/16 (STUDIO del 22/12/2026, docs/messaggi-testo-v3.md; stesso formato di tools/frame_mesh.py enc_msg / enc_msg_ack)
// Messaggio di testo della chat come pacchetto AUTONOMO: destinatario («CQ» = a tutti), testo UTF-8 fino a 140 byte, ACK richiesto, gradino di questa copia, «via nodo». Niente provato su schede.
constexpr uint8_t kSubMsg = 15, kSubMsgAck = 16;
constexpr size_t kMsgTextMax = 140;
constexpr uint8_t kMsgFRelayed = 32;      // bit 5 (25/12/2026): il frame e' stato RIPETUTO da un nodo (via nodo): nessun altro nodo lo ripete e non porta il campo nodo
constexpr uint8_t kMsgFAck = 1, kMsgFVia = 2, kMsgFMeshcom = 16;   // flag: bit 0 ACK richiesto, bit 1 via nodo; bit 2-3 gradino della copia; bit 4 MODO COMPATIBILE MESHCOM (testo ASCII, 150 caratteri, senza graffe); bit 5-7 a zero
constexpr int kMsgRungShift = 2;
constexpr uint8_t kMsgRungR5 = 0, kMsgRungR10 = 1, kMsgRungR11 = 2;
constexpr uint8_t kHeardR5 = 1, kHeardR10 = 2, kHeardR11 = 4;   // maschera «gradini sentiti» dell'ACK
// Testo valido: UTF-8 ben formato (niente sovrapposizioni, surrogati o oltre U+10FFFF), 1-140 byte, senza caratteri di controllo (ammesso solo l'a capo), senza DEL e senza i controlli C1.
inline bool isValidMsgText(const uint8_t* s, size_t n) {
  if (n < 1 || n > kMsgTextMax) return false;
  size_t i = 0;
  while (i < n) {
    const uint8_t c = s[i];
    if (c < 0x80) { if ((c < 0x20 && c != 0x0A) || c == 0x7F) return false; i++; continue; }
    size_t need; uint8_t lo = 0x80, hi = 0xBF;
    if (c >= 0xC2 && c <= 0xDF) need = 1;
    else if (c >= 0xE0 && c <= 0xEF) { need = 2; if (c == 0xE0) lo = 0xA0; if (c == 0xED) hi = 0x9F; }
    else if (c >= 0xF0 && c <= 0xF4) { need = 3; if (c == 0xF0) lo = 0x90; if (c == 0xF4) hi = 0x8F; }
    else return false;
    if (i + need >= n) return false;                                           // sequenza troncata
    if (s[i + 1] < lo || s[i + 1] > hi) return false;
    for (size_t k = 2; k <= need; k++) if ((s[i + k] & 0xC0) != 0x80) return false;
    if (c == 0xC2 && s[i + 1] <= 0x9F) return false;                           // controlli C1 (U+0080-U+009F)
    i += need + 1;
  }
  return true;
}
inline bool isNodiCall(const char* c) { return strncasecmp(c, "NODI", 5) == 0; }        // destinatario riservato «NODI» (25/12/2026): la richiesta della lista dei nodi, senza ACK; la raccolgono solo i nodi
inline bool isCqCall(const char* c) { return (c[0] == 'C' || c[0] == 'c') && (c[1] == 'Q' || c[1] == 'q') && c[2] == 0; }
struct Msg { char frm[9], to[9], via[9]; uint8_t pos[7]; uint8_t ident = 0; bool ack = false, hasVia = false, meshcom = false, relayed = false; uint8_t rung = 1; uint8_t text[kTextMax + 1]; size_t len = 0; };
// via = nullptr se non c'e'. rung: kMsgRungR5/R10/R11. Restituisce la lunghezza del frame (0 = non valido).
inline size_t encMsg(uint8_t* out, size_t cap, const char* frm, const char* to, const uint8_t* pos7, uint8_t ident, const uint8_t* text, size_t n, bool ack, uint8_t rung, const char* via, bool meshcom = false, bool relayed = false) {
  uint8_t f[6], t[6], v[6];
  if (relayed && via) return 0;                              // un frame ripetuto dal nodo non porta il campo nodo
  if (!(meshcom ? isValidText(reinterpret_cast<const char*>(text), n) : isValidMsgText(text, n)) || rung > kMsgRungR11 || !packCall(frm, f) || !packCall(to, t)) return 0;
  if ((isCqCall(to) || isNodiCall(to)) && ack) return 0;
  if (isNodiCall(to) && (via || relayed)) return 0;                       // un CQ non ha ACK; PUO' andare via nodo (i nodi lo ridistribuiscono: decisione dell'autore 25/12/2026)
  if (via && !packCall(via, v)) return 0;
  const size_t base = 21 + (via ? 6 : 0);
  if (cap < base + 1 + n) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTMesh); out[1] = kSubMsg;
  memcpy(out + 2, f, 6); memcpy(out + 8, t, 6); memcpy(out + 14, pos7, 7); out[21] = ident;
  out[22] = static_cast<uint8_t>((ack ? kMsgFAck : 0) | (via ? kMsgFVia : 0) | (meshcom ? kMsgFMeshcom : 0) | (relayed ? kMsgFRelayed : 0) | (rung << kMsgRungShift));
  size_t o = 23;
  if (via) { memcpy(out + o, v, 6); o += 6; }
  out[o++] = static_cast<uint8_t>(n); memcpy(out + o, text, n);
  return o + n;
}
inline bool decodeMsg(const uint8_t* b, size_t len, Msg* m) {
  if (len < 24 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubMsg) return false;
  const uint8_t fl = b[22];
  const bool via = (fl & kMsgFVia) != 0;
  const size_t base = 23 + (via ? 6 : 0);
  if ((fl & 0xC0) || ((fl >> kMsgRungShift) & 3) == 3 || len < base + 1 || len != base + 1 + b[base]) return false;
  const size_t n = b[base];
  const bool mc = (fl & kMsgFMeshcom) != 0;
  if (!(mc ? isValidText(reinterpret_cast<const char*>(b + base + 1), n) : isValidMsgText(b + base + 1, n))) return false;
  if (!unpackCall(b + 2, m->frm) || !unpackCall(b + 8, m->to) || !m->frm[0] || !m->to[0]) return false;
  if ((isCqCall(m->to) || isNodiCall(m->to)) && (fl & kMsgFAck)) return false;
  if (isNodiCall(m->to) && ((fl & kMsgFVia) || (fl & kMsgFRelayed))) return false;
  if (b[14] > 1) return false;                                                   // tipo di posizione: 0 locatore, 1 GPS
  if (b[14] == 0) for (int i = 15; i < 21; i++) if (b[i] > 0x7F) return false;   // il locatore e' ASCII
  if (via && (fl & kMsgFRelayed)) return false;
  m->hasVia = via; m->meshcom = mc; m->relayed = (fl & kMsgFRelayed) != 0; m->via[0] = 0;
  if (via && !unpackCall(b + 23, m->via)) return false;
  memcpy(m->pos, b + 14, 7); m->ident = b[21]; m->ack = (fl & kMsgFAck) != 0; m->rung = static_cast<uint8_t>((fl >> kMsgRungShift) & 3);
  memcpy(m->text, b + base + 1, n); m->text[n] = 0; m->len = n;
  return true;
}
// OBJ_PHONE 14/17 (25/12/2026, 18 byte): «il TELEFONO di frm ha salvato l'oggetto (immagine, file) con questo CRC32 che mi ha mandato to»: tre spunte per le immagini. frm(6) to(6) crc(4, big endian).
constexpr uint8_t kSubObjPhone = 17;
struct ObjPhone { char frm[9], to[9]; uint32_t crc = 0; };
inline size_t encObjPhone(uint8_t* out, size_t cap, const char* frm, const char* to, uint32_t crc) {
  uint8_t f[6], t[6];
  if (cap < 18 || !packCall(frm, f) || !packCall(to, t)) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTMesh); out[1] = kSubObjPhone;
  memcpy(out + 2, f, 6); memcpy(out + 8, t, 6);
  for (int i = 0; i < 4; i++) out[14 + i] = static_cast<uint8_t>(crc >> (24 - 8 * i));
  return 18;
}
inline bool decodeObjPhone(const uint8_t* b, size_t len, ObjPhone* o) {
  if (len != 18 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubObjPhone) return false;
  if (!unpackCall(b + 2, o->frm) || !unpackCall(b + 8, o->to) || !o->frm[0] || !o->to[0]) return false;
  o->crc = (static_cast<uint32_t>(b[14]) << 24) | (static_cast<uint32_t>(b[15]) << 16) | (static_cast<uint32_t>(b[16]) << 8) | b[17];
  return true;
}
// net (25/12/2026): nibble alto del byte «gradini», SOLO negli ACK del NODO al mittente di un messaggio via nodo: che cosa ha saputo il nodo dal reflector sul destinatario.
// 0 nessuna informazione; 1 destinatario sentito da un nodo da meno di 10 minuti (rubrica fresca); 2..7 l'ultimo nodo che l'ha sentita l'ha sentita da piu' di 10 minuti: <=30 min, <=1 h, <=3 h, <=6 h, <=12 h, <=24 h; 14 non trovata in rete.
constexpr uint8_t kNetNone = 0, kNetFresh = 1, kNetNotFound = 14;
inline uint8_t netClassFromAgeMin(int ageMin) { return ageMin <= 30 ? 2 : ageMin <= 60 ? 3 : ageMin <= 180 ? 4 : ageMin <= 360 ? 5 : ageMin <= 720 ? 6 : 7; }
inline int netClassMaxMin(uint8_t c) { return c == 2 ? 30 : c == 3 ? 60 : c == 4 ? 180 : c == 5 ? 360 : c == 6 ? 720 : c == 7 ? 1440 : -1; }       // il limite superiore della fascia in minuti (-1 = non e' una fascia)
struct MsgAck { char frm[9], to[9]; uint8_t ident = 0, heard = 0; int8_t rssi = 0, snr = 0; bool phone = false; uint8_t net = 0; };       // phone: secondo ACK, «il telefono del destinatario ha salvato il messaggio» (25/12/2026)
inline size_t encMsgAck(uint8_t* out, size_t cap, const char* frm, const char* to, uint8_t ident, uint8_t heard, int8_t rssi, int8_t snr, bool phone = false, uint8_t net = 0) {
  uint8_t f[6], t[6];
  if (cap < 18 || heard < 1 || heard > 7 || net > 15 || !packCall(frm, f) || !packCall(to, t)) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTMesh); out[1] = kSubMsgAck;
  memcpy(out + 2, f, 6); memcpy(out + 8, t, 6); out[14] = ident; out[15] = static_cast<uint8_t>(heard | (phone ? 8 : 0) | (net << 4)); out[16] = static_cast<uint8_t>(rssi); out[17] = static_cast<uint8_t>(snr);
  return 18;
}
inline bool decodeMsgAck(const uint8_t* b, size_t len, MsgAck* a) {
  if (len != 18 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubMsgAck || (b[15] & 7) < 1) return false;
  if (!unpackCall(b + 2, a->frm) || !unpackCall(b + 8, a->to) || !a->frm[0] || !a->to[0]) return false;
  a->ident = b[14]; a->heard = static_cast<uint8_t>(b[15] & 7); a->phone = (b[15] & 8) != 0; a->net = static_cast<uint8_t>(b[15] >> 4); a->rssi = static_cast<int8_t>(b[16]); a->snr = static_cast<int8_t>(b[17]);
  return true;
}

// ------------------------------------------------------------------------------------------------ NODO 14/8 (identificazione di un nodo fisso, 14 byte: stesso formato di tools/frame_mesh.py enc_node_info)
constexpr uint8_t kSubNodeInfo = 8;
struct NodeInfoFrame { char call[9]; uint8_t nodeId = 0; uint32_t serviceKhz = 0; uint8_t caps = 0; };
inline size_t encNodeInfo(uint8_t* out, size_t cap, const char* call, uint8_t nodeId, uint32_t serviceKhz, uint8_t caps) {
  uint8_t c[6];
  if (cap < 14 || !packCall(call, c)) return 0;
  out[0] = static_cast<uint8_t>((kVersion << 4) | kTMesh); out[1] = kSubNodeInfo;
  memcpy(out + 2, c, 6); out[8] = nodeId;
  out[9] = static_cast<uint8_t>(serviceKhz >> 24); out[10] = static_cast<uint8_t>(serviceKhz >> 16); out[11] = static_cast<uint8_t>(serviceKhz >> 8); out[12] = static_cast<uint8_t>(serviceKhz);
  out[13] = caps;
  return 14;
}
inline bool decodeNodeInfo(const uint8_t* b, size_t len, NodeInfoFrame* o) {
  if (len != 14 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubNodeInfo || !unpackCall(b + 2, o->call)) return false;
  o->nodeId = b[8]; o->serviceKhz = (static_cast<uint32_t>(b[9]) << 24) | (static_cast<uint32_t>(b[10]) << 16) | (static_cast<uint32_t>(b[11]) << 8) | b[12]; o->caps = b[13];
  return true;
}

// ------------------------------------------------------------------------------------------------ GRUPPO 14/5: 19 + 7 per membro
struct Member { char call[9]; uint8_t state; uint8_t turn; };          // turno 0-63
struct Group {
  uint16_t obj = 0;
  uint8_t code = 0, rung = 0, symbolSize = 0, mode = kModeTwoPhase, guard10 = 0, rev = 0;
  uint16_t k = 0, seed = 0;
  uint32_t start = 0;
  uint8_t n = 0;
  Member m[kMaxMembers];
};
// guardMs: guardia in ms, arrotondata per eccesso a multipli di 10 (massimo 2550); false se i parametri non sono validi
inline size_t encGroup(uint8_t* out, size_t cap, uint16_t obj, uint8_t code, uint8_t rung, uint16_t k, uint8_t symbolSize, uint16_t seed, uint32_t startUtc, const Member* m, int n,
                       uint8_t mode, uint32_t guardMs, uint8_t rev) {
  if (n < 0 || n > kMaxMembers || guardMs > 2550) return 0;
  detail::W w(out, cap);
  w.u8((kVersion << 4) | kTMesh); w.u8(kSubGroup);
  w.u16(obj); w.u8(code); w.u8(rung); w.u16(k); w.u8(symbolSize); w.u16(seed); w.u32(startUtc);
  w.u8(static_cast<uint32_t>(n)); w.u8(mode); w.u8((guardMs + 9) / 10); w.u8(rev);
  for (int i = 0; i < n; i++) {
    uint8_t c[6];
    if (!packCall(m[i].call, c)) return 0;
    w.call(c);
    w.u8(static_cast<uint32_t>((m[i].turn & 63) << 2 | (m[i].state & 3)));
  }
  return w.ok ? w.n : 0;
}
// come il riferimento Python: servono almeno 17 + 7n byte dopo l'intestazione (i byte in piu' si ignorano), nominativi validi
inline bool decodeGroup(const uint8_t* b, size_t len, Group* g) {
  if (len < 3 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubGroup) return false;
  const uint8_t* x = b + 2;
  const size_t xl = len - 2;
  if (xl < 17) return false;
  const int cnt = x[13];
  if (cnt > kMaxMembers || xl < 17 + 7 * static_cast<size_t>(cnt)) return false;
  g->obj = static_cast<uint16_t>(detail::rd(x, 2)); g->code = x[2]; g->rung = x[3]; g->k = static_cast<uint16_t>(detail::rd(x + 4, 2)); g->symbolSize = x[6];
  g->seed = static_cast<uint16_t>(detail::rd(x + 7, 2)); g->start = detail::rd(x + 9, 4);
  g->n = static_cast<uint8_t>(cnt); g->mode = x[14]; g->guard10 = x[15]; g->rev = x[16];
  for (int i = 0; i < cnt; i++) {
    if (!unpackCall(x + 17 + 7 * i, g->m[i].call)) return false;
    g->m[i].state = x[23 + 7 * i] & 3; g->m[i].turn = x[23 + 7 * i] >> 2;
  }
  return true;
}

// ------------------------------------------------------------------------------------------------ HAVE 14/10 (18 byte)
struct Have { uint16_t obj = 0; uint8_t rev = 0; uint16_t base = 0; uint64_t bitmap = 0; int rssi = 0, snr = 0; uint8_t lossPct = 0; };
inline size_t encHave(uint8_t* out, size_t cap, const Have& h) {
  detail::W w(out, cap);
  w.u8((kVersion << 4) | kTMesh); w.u8(kSubHave);
  w.u16(h.obj); w.u8(h.rev); w.u16(h.base); w.u64(h.bitmap); w.s8(h.rssi); w.s8(h.snr); w.u8(h.lossPct > 100 ? 100 : h.lossPct);
  return w.ok ? w.n : 0;
}
inline bool decodeHave(const uint8_t* b, size_t len, Have* h) {
  if (len != 18 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubHave) return false;
  const uint8_t* x = b + 2;
  h->obj = static_cast<uint16_t>(detail::rd(x, 2)); h->rev = x[2]; h->base = static_cast<uint16_t>(detail::rd(x + 3, 2)); h->bitmap = detail::rd64(x + 5);
  h->rssi = static_cast<int8_t>(x[13]); h->snr = static_cast<int8_t>(x[14]); h->lossPct = x[15];
  return true;
}
// Da un insieme di blocchi tenuti (held[b]) e dalla competenza (mine[b]) ricava base e mappa: base = primo blocco di sua competenza che manca (nblocks se nessuno), mappa = 64 blocchi da base.
inline void havePack(const bool* held, const bool* mine, int nblocks, uint16_t* base, uint64_t* bitmap) {
  int b0 = nblocks;
  for (int b = 0; b < nblocks; b++) if (mine[b] && !held[b]) { b0 = b; break; }
  uint64_t bm = 0;
  for (int i = 0; i < 64; i++) if (b0 + i < nblocks && held[b0 + i]) bm |= 1ull << (63 - i);
  *base = static_cast<uint16_t>(b0); *bitmap = bm;
}
// L'inverso: held[b] per i blocchi dichiarati tenuti: i bit della mappa da base e, se mine != nullptr, tutti i blocchi di competenza prima di base.
inline void haveUnpack(uint16_t base, uint64_t bitmap, int nblocks, const bool* mine, bool* held) {
  for (int b = 0; b < nblocks; b++) held[b] = false;
  for (int i = 0; i < 64; i++) if (base + i < nblocks && (bitmap >> (63 - i) & 1)) held[base + i] = true;
  if (mine) for (int b = 0; b < nblocks && b < base; b++) if (mine[b]) held[b] = true;
}

// ------------------------------------------------------------------------------------------------ GRAFO 14/11 (4 + 3n byte)
struct GrafoEntry { uint8_t pos; int rssi, snr; };
struct Grafo { uint16_t obj = 0; uint8_t rev = 0; uint8_t n = 0; GrafoEntry e[kMaxGrafo]; };
inline size_t encGrafo(uint8_t* out, size_t cap, uint16_t obj, uint8_t rev, const GrafoEntry* e, int n) {
  if (n < 0 || n > kMaxGrafo) return 0;
  detail::W w(out, cap);
  w.u8((kVersion << 4) | kTMesh); w.u8(kSubGrafo);
  w.u16(obj); w.u8(rev); w.u8(static_cast<uint32_t>(n));
  for (int i = 0; i < n; i++) { w.u8(e[i].pos); w.s8(e[i].rssi); w.s8(e[i].snr); }
  return w.ok ? w.n : 0;
}
inline bool decodeGrafo(const uint8_t* b, size_t len, Grafo* g) {
  if (len < 6 || (b[0] >> 4) != kVersion || (b[0] & 15) != kTMesh || b[1] != kSubGrafo) return false;
  const uint8_t* x = b + 2;
  const int cnt = x[3];
  if (cnt > kMaxGrafo || len - 2 != 4 + 3 * static_cast<size_t>(cnt)) return false;
  g->obj = static_cast<uint16_t>(detail::rd(x, 2)); g->rev = x[2]; g->n = static_cast<uint8_t>(cnt);
  for (int i = 0; i < cnt; i++) { g->e[i].pos = x[4 + 3 * i]; g->e[i].rssi = static_cast<int8_t>(x[5 + 3 * i]); g->e[i].snr = static_cast<int8_t>(x[6 + 3 * i]); }
  return true;
}

// ------------------------------------------------------------------------------------------------ assegnazione dei blocchi e modalita'
// Posizione (0..nAdmit-1) fra gli AMMESSI del membro che rilancia il blocco p: i blocchi alternano i due gruppi (posizione pari/dispari) e dentro il gruppo ruotano i membri.
inline int pieceOwner(int p, int nAdmit) {
  int cnt = 0;
  for (int j = 0; j < nAdmit; j++) if ((j & 1) == (p & 1)) cnt++;
  if (cnt == 0) return (p / 2) % nAdmit;                                // un solo gruppo (un solo ammesso): tutti i blocchi a chi c'e'
  const int want = (p / 2) % cnt;
  int seen = 0;
  for (int j = 0; j < nAdmit; j++) if ((j & 1) == (p & 1)) { if (seen == want) return j; seen++; }
  return 0;
}
// Regola dell'autore (30/11/2026): ping-pong con almeno 3 ripetitori ammessi che non si coprono fra loro, altrimenti due fasi.
inline uint8_t chooseMode(int nAdmit, bool theyCover) { return (nAdmit >= 3 && !theyCover) ? kModePingPong : kModeTwoPhase; }

// ------------------------------------------------------------------------------------------------ grafo di ascolto: chi sente chi e decisione del mittente
constexpr int kListenRung = 10;                       // il giro di ascolto si fa a R10
constexpr double kCaptureDb = 6.0, kChainMarginDb = 6.0, kCqMarginDb = 3.0;
constexpr int kMinGroup = 2, kMinPingPong = 3;
// indici: ripetitori 0..m-1, kS = il mittente, kD = il destinatario
constexpr int kS = kMaxRelays, kD = kMaxRelays + 1, kNodes = kMaxRelays + 2;
struct ListenGraph {
  int m = 0;
  bool has[kNodes][kNodes] = {};
  double snr[kNodes][kNodes] = {};                    // snr[ascoltatore][trasmettitore]: SNR del BEACON a R10
  void set(int l, int t, double v) { has[l][t] = true; snr[l][t] = v; }
  // dalla posizione di una voce di GRAFO (0-63 ripetitore, 254 mittente, 255 destinatario) all'indice
  static int index(uint8_t pos) { return pos == kGrafoSender ? kS : pos == kGrafoDest ? kD : (pos < kMaxRelays ? pos : -1); }
};
// margine con cui a sente b al gradino rung (SNR + rumore di fondo a R10 - sensibilita'); -99 se non lo sente
inline double listenMargin(const ListenGraph& g, int a, int b, int rung) {
  return g.has[a][b] ? g.snr[a][b] + noiseFloorDbm(kListenRung) - sensitivityDbm(rung) : -99.0;
}
inline bool covers(const ListenGraph& g, int tx, int rx) {          // tx, trasmettendo a D, copre il frame del mittente a rx
  return g.has[rx][tx] && g.has[rx][kS] && g.snr[rx][tx] > g.snr[rx][kS] - kCaptureDb;
}
enum class Reason : uint8_t { NoRung = 0, FewAdmitted = 1, AllCover = 2, Split = 3 };
struct Decision {
  int rung = -1;
  uint8_t mode = kModeTwoPhase;
  Reason reason = Reason::NoRung;
  int nAdmit = 0, admit[kMaxRelays];
  int nReserve = 0, reserve[kMaxRelays];
  int group[kMaxRelays];                              // 0/1 per ogni ammesso (-1 per gli altri)
  int nCovered = 0;                                   // coppie (a,b) ordinate che si coprono fra gli ammessi
};
inline Decision decide(const ListenGraph& g, const int* rungs, int nRungs, double chainMargin = kChainMarginDb, bool cq = false) {
  Decision d;
  for (int i = 0; i < kMaxRelays; i++) d.group[i] = -1;
  const int m = g.m;
  const double th = cq ? kCqMarginDb : chainMargin;
  // gradini dal piu' veloce (velocita' netta, ordine stabile come in Python)
  int order[kRungCount], no = 0;
  for (int i = 0; i < nRungs; i++) order[no++] = rungs[i];
  for (int i = 1; i < no; i++) {
    const int v = order[i];
    int j = i - 1;
    while (j >= 0 && netRateBps(order[j]) < netRateBps(v)) { order[j + 1] = order[j]; j--; }
    order[j + 1] = v;
  }
  int chosen = -1, adm[kMaxRelays], na = 0;
  for (int oi = 0; oi < no && chosen < 0; oi++) {
    const int r = order[oi];
    int cand[kMaxRelays], nc = 0;
    for (int j = 0; j < m; j++) if (listenMargin(g, j, kS, r) >= th && listenMargin(g, kD, j, r) >= th) cand[nc++] = j;
    if (nc >= kMinGroup) { chosen = r; na = nc; for (int i = 0; i < nc; i++) adm[i] = cand[i]; }
  }
  if (chosen < 0) return d;
  d.rung = chosen; d.nAdmit = na;
  for (int i = 0; i < na; i++) d.admit[i] = adm[i];
  for (int j = 0; j < m; j++) {
    bool in = false;
    for (int i = 0; i < na; i++) if (adm[i] == j) in = true;
    if (!in && listenMargin(g, j, kS, chosen) >= kCqMarginDb && listenMargin(g, kD, j, chosen) >= kCqMarginDb) d.reserve[d.nReserve++] = j;
  }
  bool cov[kMaxRelays][kMaxRelays] = {};
  for (int a = 0; a < na; a++)
    for (int b = 0; b < na; b++)
      if (a != b && covers(g, adm[a], adm[b])) { cov[a][b] = true; d.nCovered++; }
  if (na < kMinPingPong) {
    d.mode = kModeTwoPhase; d.reason = Reason::FewAdmitted;
    for (int i = 0; i < na; i++) d.group[adm[i]] = adm[i] % 2;
    return d;
  }
  // componenti del grafo di copertura (non orientato) fra gli ammessi, nell'ordine di scoperta
  int compOf[kMaxRelays], nComp = 0, compSize[kMaxRelays];
  for (int i = 0; i < na; i++) compOf[i] = -1;
  for (int i = 0; i < na; i++) {
    if (compOf[i] >= 0) continue;
    int stack[kMaxRelays], sp = 0;
    stack[sp++] = i; compOf[i] = nComp; compSize[nComp] = 0;
    while (sp > 0) {
      const int x = stack[--sp];
      compSize[nComp]++;
      for (int y = 0; y < na; y++) if (compOf[y] < 0 && (cov[x][y] || cov[y][x])) { compOf[y] = nComp; stack[sp++] = y; }
    }
    nComp++;
  }
  if (nComp < 2) {
    d.mode = kModeTwoPhase; d.reason = Reason::AllCover;
    for (int i = 0; i < na; i++) d.group[adm[i]] = adm[i] % 2;
    return d;
  }
  // componenti dalla piu' grande (ordine stabile): ognuna va al gruppo meno pieno
  int sorder[kMaxRelays];
  for (int c = 0; c < nComp; c++) sorder[c] = c;
  for (int i = 1; i < nComp; i++) {
    const int v = sorder[i];
    int j = i - 1;
    while (j >= 0 && compSize[sorder[j]] < compSize[v]) { sorder[j + 1] = sorder[j]; j--; }
    sorder[j + 1] = v;
  }
  int gsize[2] = {0, 0}, compGroup[kMaxRelays];
  for (int oi = 0; oi < nComp; oi++) {
    const int c = sorder[oi];
    const int k = gsize[0] <= gsize[1] ? 0 : 1;
    compGroup[c] = k; gsize[k] += compSize[c];
  }
  for (int i = 0; i < na; i++) d.group[adm[i]] = compGroup[compOf[i]];
  d.mode = kModePingPong; d.reason = Reason::Split;
  return d;
}

// Secondi del giro di ascolto a R10: m + 1 BEACON (7 byte) e m + 1 GRAFO (4 + 3(m + 1) byte, piu' 2 di intestazione) con 0,15 s di commutazione fra gli slot.
inline double listenCostS(int m) {
  const double g = frameAirtimeS(kListenRung, 7) + 0.15;
  const double gr = frameAirtimeS(kListenRung, 2 + 4 + 3 * (m + 1)) + 0.15;
  return (m + 1) * g + (m + 1) * gr;
}

}  // namespace mesh
}  // namespace v3
