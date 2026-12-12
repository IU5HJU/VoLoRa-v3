// Il contenitore del firmware per l'aggiornamento OTA del nodo (docs/ota-nodo-v3.md): intestazione di 96 byte + il programma (l'immagine .bin dell'ESP32, cosi' com'e').
// La stessa busta viaggia per Wi-Fi, Bluetooth, radio o SD e si verifica sempre allo stesso modo prima di toccare la memoria del nodo. Riferimento Python: tools/ota_image.py
// (vettori in tests/vettori/ota.txt). Solo logica: nessuna dipendenza da Arduino, ESP-IDF o SD. STUDIO: mai usato su una scheda.
//
// Intestazione (96 byte, numeri big-endian):
//    0-3   'V' 'L' '3' 'F'
//    4     formato della busta (1)
//    5     scheda: 1 = T3 V1.6.1 (SX1278), 2 = T-Beam SX1278, 3 = T-Beam SX1262, 4 = Heltec V3
//    6     ruolo: 1 = nodo, 2 = mobile (un nodo rifiuta il firmware di una mobile e viceversa)
//    7     flag: bit 0 = firmata
//    8-9   versione di questo firmware (numero progressivo di compilazione, crescente)
//    10-11 versione minima in funzione da cui si puo' passare a questa (0 = qualunque): compatibilita' fra versioni
//    12-15 lunghezza del programma (byte)
//    16-19 CRC-32 del programma
//    20-27 etichetta di compilazione (8 caratteri ASCII, per esempio l'inizio del commit; il resto a zero)
//    28-31 riservati (zero)
//    32-63 SHA-256 del programma
//    64-95 HMAC-SHA256 dei byte 0-63 con la chiave del sysop del nodo (zero se non firmata)
// Perche' la firma copre lo SHA-256 e non il CRC: un CRC si falsifica (basta aggiungere 4 byte al programma), uno SHA-256 no. Il programma si verifica a blocchi: non sta in RAM.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../lib/voicecore/sha256.h"
#include "sha256_stream.h"

namespace v3 {
namespace ota {

constexpr size_t kHeaderBytes = 96;
constexpr uint8_t kFormat = 1;
constexpr uint32_t kMaxPayload = 1966080;                 // lo slot ota_0/ota_1 di min_spiffs.csv (0x1E0000): un programma piu' grande non ci sta
constexpr uint8_t kFlagSigned = 1;
constexpr uint8_t kEspImageMagic = 0xE9;                  // il primo byte di un'immagine ESP32 valida
enum Board : uint8_t { kBoardNone = 0, kBoardT3V161 = 1, kBoardTBeam1278 = 2, kBoardTBeam1262 = 3, kBoardHeltecV3 = 4 };
enum Role : uint8_t { kRoleNode = 1, kRoleMobile = 2 };

struct Header {
  uint8_t format = kFormat, board = 0, role = 0, flags = 0;
  uint16_t version = 0, minFrom = 0;
  uint32_t length = 0, crc = 0;
  char tag[9] = "";
  uint8_t sha[32] = {0}, sig[32] = {0};
  bool isSigned() const { return (flags & kFlagSigned) != 0; }
};

enum class Verdict : uint8_t {
  Ok = 0, TooShort, BadMagic, BadFormat, BadReserved, BadLength, WrongBoard, WrongRole, NotAnApp, BadCrc, BadHash, Unsigned, BadSignature, TooOld, NotNewer, TooBig
};
inline const char* verdictText(Verdict v) {
  switch (v) {
    case Verdict::Ok: return "valida";
    case Verdict::TooShort: return "troppo corta";
    case Verdict::BadMagic: return "non e' un firmware VoLoRa";
    case Verdict::BadFormat: return "formato sconosciuto";
    case Verdict::BadReserved: return "campi riservati non a zero";
    case Verdict::BadLength: return "lunghezza non valida";
    case Verdict::WrongBoard: return "per un'altra scheda";
    case Verdict::WrongRole: return "per un altro ruolo (nodo o mobile)";
    case Verdict::NotAnApp: return "non e' un'immagine ESP32";
    case Verdict::BadCrc: return "CRC sbagliato";
    case Verdict::BadHash: return "SHA-256 sbagliato";
    case Verdict::Unsigned: return "non firmata (il nodo la richiede firmata)";
    case Verdict::BadSignature: return "firma sbagliata";
    case Verdict::TooOld: return "serve prima una versione piu' recente";
    case Verdict::NotNewer: return "non e' piu' nuova di quella in funzione";
    case Verdict::TooBig: return "non sta nella partizione";
  }
  return "?";
}

inline uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
inline uint32_t get32(const uint8_t* p) { return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3]; }
inline void put16(uint8_t* p, uint16_t v) { p[0] = static_cast<uint8_t>(v >> 8); p[1] = static_cast<uint8_t>(v); }
inline void put32(uint8_t* p, uint32_t v) { p[0] = static_cast<uint8_t>(v >> 24); p[1] = static_cast<uint8_t>(v >> 16); p[2] = static_cast<uint8_t>(v >> 8); p[3] = static_cast<uint8_t>(v); }

// Legge e controlla la forma dell'intestazione (non il contenuto del programma).
inline Verdict parseHeader(const uint8_t* b, size_t n, Header* h) {
  if (n < kHeaderBytes) return Verdict::TooShort;
  if (std::memcmp(b, "VL3F", 4) != 0) return Verdict::BadMagic;
  if (b[4] != kFormat) return Verdict::BadFormat;
  if (b[28] | b[29] | b[30] | b[31] || (b[7] & ~kFlagSigned)) return Verdict::BadReserved;
  Header t;
  t.format = b[4]; t.board = b[5]; t.role = b[6]; t.flags = b[7]; t.version = get16(b + 8); t.minFrom = get16(b + 10); t.length = get32(b + 12); t.crc = get32(b + 16);
  std::memcpy(t.tag, b + 20, 8); t.tag[8] = 0;
  for (int i = 0; i < 8; i++) if (t.tag[i] && (static_cast<unsigned char>(t.tag[i]) < 0x20 || static_cast<unsigned char>(t.tag[i]) > 0x7E)) return Verdict::BadReserved;
  std::memcpy(t.sha, b + 32, 32); std::memcpy(t.sig, b + 64, 32);
  if (t.length == 0) return Verdict::BadLength;
  if (t.length > kMaxPayload) return Verdict::TooBig;
  *h = t;
  return Verdict::Ok;
}

// Scrive l'intestazione (per le prove e per chi prepara l'immagine: lo strumento vero e' tools/ota_image.py).
// key = chiave del sysop del nodo (nullptr = non firmata).
inline void buildHeader(uint8_t out[kHeaderBytes], const Header& h, const uint8_t* key, size_t keyLen) {
  std::memset(out, 0, kHeaderBytes);
  std::memcpy(out, "VL3F", 4); out[4] = kFormat; out[5] = h.board; out[6] = h.role; out[7] = key ? kFlagSigned : 0;
  put16(out + 8, h.version); put16(out + 10, h.minFrom); put32(out + 12, h.length); put32(out + 16, h.crc);
  std::memcpy(out + 20, h.tag, std::strlen(h.tag) < 8 ? std::strlen(h.tag) : 8);
  std::memcpy(out + 32, h.sha, 32);
  if (key) lcr::hmacSha256(key, keyLen, out, 64, out + 64);
}

// Lettura a blocchi dell'immagine (la SD, la partizione di appoggio, un file...): `off` e' dall'inizio della busta (intestazione compresa).
class Source {
 public:
  virtual ~Source() = default;
  virtual size_t read(uint64_t off, uint8_t* buf, size_t n) = 0;       // byte letti (meno di n solo alla fine)
};

// Che cosa si accetta: la scheda, il ruolo, la versione in funzione, la chiave del sysop.
struct Policy {
  uint8_t board = kBoardT3V161, role = kRoleNode;
  uint16_t running = 0;                                  // la versione in funzione
  const uint8_t* key = nullptr; size_t keyLen = 0;       // chiave del sysop del nodo
  bool requireSigned = true;                             // un nodo vero accetta solo firmware firmato: la firma e' la difesa dal codice di chiunque (soprattutto via radio)
  bool allowDowngrade = false;                           // di base solo versioni piu' nuove
  uint16_t badVersion = 0;                               // una versione gia' tornata indietro per un fallimento: non si reinstalla da sola (0 = nessuna)
  uint32_t maxPayload = kMaxPayload;
};

// I controlli che si fanno appena si e' letta l'intestazione (anche a meta' ricezione: si rifiuta subito, senza ricevere il resto).
inline Verdict checkHeader(const Header& h, const Policy& p) {
  if (h.board != p.board) return Verdict::WrongBoard;
  if (h.role != p.role) return Verdict::WrongRole;
  if (h.length > p.maxPayload) return Verdict::TooBig;
  if (p.requireSigned && !h.isSigned()) return Verdict::Unsigned;
  if (h.isSigned() && p.key == nullptr) return Verdict::BadSignature;                // firmata ma non c'e' la chiave per controllarla
  if (!p.allowDowngrade && h.version <= p.running) return Verdict::NotNewer;
  if (p.badVersion && h.version == p.badVersion) return Verdict::NotNewer;
  if (h.minFrom && p.running < h.minFrom) return Verdict::TooOld;
  return Verdict::Ok;
}

// Verifica completa: intestazione, poi il programma a blocchi (CRC-32 e SHA-256), poi la firma. `src` e' tutta la busta (intestazione + programma).
inline Verdict verify(Source& src, const Policy& p, Header* out = nullptr) {
  uint8_t hb[kHeaderBytes];
  if (src.read(0, hb, kHeaderBytes) != kHeaderBytes) return Verdict::TooShort;
  Header h;
  Verdict v = parseHeader(hb, kHeaderBytes, &h);
  if (v != Verdict::Ok) return v;
  v = checkHeader(h, p);
  if (v != Verdict::Ok) return v;
  uint32_t crc = 0; Sha256Stream sha; uint8_t buf[512];
  uint64_t done = 0;
  while (done < h.length) {
    const size_t want = h.length - done < sizeof buf ? static_cast<size_t>(h.length - done) : sizeof buf;
    if (src.read(kHeaderBytes + done, buf, want) != want) return Verdict::TooShort;
    if (done == 0 && buf[0] != kEspImageMagic) return Verdict::NotAnApp;
    crc = crc32Update(crc, buf, want); sha.update(buf, want); done += want;
  }
  if (crc != h.crc) return Verdict::BadCrc;
  uint8_t d[32]; sha.final(d);
  if (std::memcmp(d, h.sha, 32) != 0) return Verdict::BadHash;
  if (h.isSigned()) {
    uint8_t mac[32]; lcr::hmacSha256(p.key, p.keyLen, hb, 64, mac);
    uint8_t diff = 0; for (int i = 0; i < 32; i++) diff = static_cast<uint8_t>(diff | (mac[i] ^ h.sig[i]));        // confronto a tempo costante
    if (diff) return Verdict::BadSignature;
  }
  if (out) *out = h;
  return Verdict::Ok;
}

// Una busta in memoria (per le prove e per i firmware piccoli)
class MemSource : public Source {
 public:
  MemSource(const uint8_t* d, size_t n) : d_(d), n_(n) {}
  size_t read(uint64_t off, uint8_t* buf, size_t n) override { if (off >= n_) return 0; const size_t k = n_ - off < n ? static_cast<size_t>(n_ - off) : n; std::memcpy(buf, d_ + off, k); return k; }
 private:
  const uint8_t* d_; size_t n_;
};

}  // namespace ota
}  // namespace v3
