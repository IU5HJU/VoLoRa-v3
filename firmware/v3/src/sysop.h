// Il nodo che esegue i comandi del SYSOP V3 (02/12/2026): SYSOP 14/70, risposta SYSOP_RISP 14/71 e SYSOP_TESTO 14/72, con HMAC-SHA256 a 8 byte e contatore anti-ripetizione.
// Riferimento Python tools/sysop_node.py (vettori in tests/vettori/sysop.txt). Codici 1-7 = quelli della V2 (stessi parametri, esiti e dati); 16-22 = V3. Solo PC: manca l'aggancio al nodo vero.
#pragma once
#include <stdint.h>
#include <string.h>

#include "mesh_group.h"
#include "texts.h"

namespace v3 {
namespace sysop {

// ------------------------------------------------------------------------------------------------ SHA-256 e HMAC
struct Sha256 {
  uint32_t h[8]; uint64_t len = 0; uint8_t buf[64]; size_t n = 0;
  static uint32_t rotr(uint32_t x, int k) { return (x >> k) | (x << (32 - k)); }
  Sha256() { static const uint32_t i[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}; memcpy(h, i, sizeof(h)); }
  void block(const uint8_t* p) {
    static const uint32_t K[64] = {0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
                                   0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
                                   0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
                                   0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = (static_cast<uint32_t>(p[4 * i]) << 24) | (static_cast<uint32_t>(p[4 * i + 1]) << 16) | (static_cast<uint32_t>(p[4 * i + 2]) << 8) | p[4 * i + 3];
    for (int i = 16; i < 64; i++) { const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10); w[i] = w[i - 16] + s0 + w[i - 7] + s1; }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & g), t1 = hh + S1 + ch + K[i] + w[i];
      const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj;
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  void update(const uint8_t* p, size_t k) { len += k; while (k) { const size_t c = 64 - n < k ? 64 - n : k; memcpy(buf + n, p, c); n += c; p += c; k -= c; if (n == 64) { block(buf); n = 0; } } }
  void final(uint8_t out[32]) {
    const uint64_t bits = len * 8;
    uint8_t pad = 0x80; update(&pad, 1);
    pad = 0; while (n != 56) update(&pad, 1);
    uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    update(l, 8);
    for (int i = 0; i < 8; i++) { out[4 * i] = static_cast<uint8_t>(h[i] >> 24); out[4 * i + 1] = static_cast<uint8_t>(h[i] >> 16); out[4 * i + 2] = static_cast<uint8_t>(h[i] >> 8); out[4 * i + 3] = static_cast<uint8_t>(h[i]); }
  }
};
inline void hmacSha256(const uint8_t* key, size_t kn, const uint8_t* msg, size_t n, uint8_t out[32]) {
  uint8_t k[64] = {0};
  if (kn > 64) { Sha256 s; s.update(key, kn); s.final(k); } else memcpy(k, key, kn);
  uint8_t ip[64], op[64];
  for (int i = 0; i < 64; i++) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
  uint8_t inner[32];
  Sha256 a; a.update(ip, 64); a.update(msg, n); a.final(inner);
  Sha256 b; b.update(op, 64); b.update(inner, 32); b.final(out);
}
inline bool macEqual(const uint8_t* a, const uint8_t* b) { uint8_t d = 0; for (int i = 0; i < 8; i++) d |= a[i] ^ b[i]; return d == 0; }

// ------------------------------------------------------------------------------------------------ codici ed esiti
constexpr uint8_t kStato = 1, kSpegni = 2, kRiaccendi = 3, kSpegniATempo = 4, kRiavvia = 5, kIdentifica = 6, kPotenza = 7;
constexpr uint8_t kLockV2 = 16, kUnlock = 17, kSetAttesa = 18, kSetForza = 19, kStatoEsteso = 20, kFreq = 21, kGradino = 22, kTesto = 23;
constexpr uint8_t kEsitoOk = 0, kEsitoParam = 1, kEsitoSconosciuto = 2, kEsitoNonConsentito = 3, kEsitoContatore = 4;
constexpr uint8_t kSubSysop = 70, kSubRisp = 71, kSubTesto = 72;
constexpr uint32_t kFreqBaseKhz = 400000, kFreqPassoKhz = 25;

inline bool paramOk(uint8_t cmd, uint32_t arg) {
  switch (cmd) {
    case kStato: case kSpegni: case kRiaccendi: case kRiavvia: case kIdentifica: case kUnlock: case kLockV2: case kStatoEsteso: return arg == 0;
    case kSpegniATempo: return arg >= 1 && arg <= 1440;
    case kPotenza: return arg >= 2 && arg <= 17;
    case kSetAttesa: return arg >= 1 && arg <= 255;
    case kSetForza: return arg <= 3;
    case kFreq: return arg <= 65535;
    case kGradino: return arg <= 14;
    default: return false;
  }
}

// Cosa il nodo fa davvero (hardware): funzioni che il nodo vero fornisce. Nulla e' obbligatorio.
struct Hooks {
  void (*reboot)(void*) = nullptr;
  void (*identify)(void*) = nullptr;
  bool (*setPower)(int dbm, void*) = nullptr;
  bool (*setFreqKhz)(uint32_t khz, void*) = nullptr;
  bool (*setRung)(int rung, void*) = nullptr;
  void* ctx = nullptr;
};

class Node {
 public:
  Node(const uint8_t key[16], const char* sysopCall, const char* nodeCall) { memcpy(key_, key, 16); copyUp(sysop_, sysopCall); copyUp(node_, nodeCall); strcpy(ident_, "Ripetitore VoLoRa"); }
  void setHooks(const Hooks& h) { hooks_ = h; }
  void setClockSigma(uint32_t ms) { clockSigma_ = ms > 0xFFFF ? 0xFFFF : ms; }
  // stato
  bool txOff() const { return txOff_; }
  int power() const { return power_; }
  bool lockV2() const { return lockV2_; }
  int waitMin() const { return wait_; }
  int force() const { return force_; }
  uint32_t freqKhz() const { return freq_; }
  int rung() const { return rung_; }
  const char* ident() const { return ident_; }
  const char* text(int i) const { return texts_.get(i); }
  uint32_t lastCounter() const { return last_; }
  void setLastCounter(uint32_t c) { last_ = c; }      // dalla memoria alla partenza
  // Un frame sentito all'ora `now` (secondi del nodo). Ritorna la lunghezza della risposta in `out` (0 = nessuna risposta).
  size_t handle(const uint8_t* f, size_t n, double now, uint8_t* out, size_t cap) {
    tick(now);
    if (n < 2 || (f[0] >> 4) != mesh::kVersion || (f[0] & 15) != mesh::kTMesh) return 0;
    if (f[1] == kSubSysop) return handleCmd(f, n, now, out, cap);
    if (f[1] == kSubTesto) return handleText(f, n, now, out, cap);
    return 0;
  }

 private:
  static void copyUp(char* d, const char* s) { size_t i = 0; for (; s[i] && i < 8; i++) d[i] = static_cast<char>(toupper(static_cast<unsigned char>(s[i]))); d[i] = 0; }
  bool fromSysop(const uint8_t* callBytes) const { char c[9]; if (!mesh::unpackCall(callBytes, c)) return false; for (size_t i = 0; c[i] || sysop_[i]; i++) if (toupper(static_cast<unsigned char>(c[i])) != sysop_[i]) return false; return true; }
  void tick(double now) { if (txOff_ && hasUntil_ && now >= until_) { txOff_ = false; hasUntil_ = false; } }
  uint32_t remainingMin(double now) const { if (!txOff_) return 0; if (!hasUntil_) return 0xFFFF; return until_ > now ? static_cast<uint32_t>((until_ - now + 59.999999) / 60.0) : 0; }
  static void put32(uint8_t* p, uint32_t v) { p[0] = static_cast<uint8_t>(v >> 24); p[1] = static_cast<uint8_t>(v >> 16); p[2] = static_cast<uint8_t>(v >> 8); p[3] = static_cast<uint8_t>(v); }
  size_t risp(uint8_t cmd, uint8_t esito, uint32_t counter, uint32_t dati, bool offBefore, uint8_t* out, size_t cap) {
    if (txOff_ && cmd != kSpegni && cmd != kSpegniATempo && offBefore) return 0;          // a TX spenta le risposte non si trasmettono
    if (cap < 26 || !mesh::packCall(node_, out + 2)) return 0;
    out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubRisp;
    out[8] = static_cast<uint8_t>(0x80 | (cmd & 0x7F)); out[9] = esito; put32(out + 10, counter); put32(out + 14, dati);
    uint8_t mac[32]; hmacSha256(key_, 16, out + 2, 16, mac);
    memcpy(out + 18, mac, 8);
    return 26;
  }
  size_t handleCmd(const uint8_t* f, size_t n, double now, uint8_t* out, size_t cap) {
    if (n != 23 || !fromSysop(f + 2)) return 0;
    uint8_t mac[32]; hmacSha256(key_, 16, f + 2, 13, mac);
    if (!macEqual(mac, f + 15)) return 0;
    const uint8_t cmd = f[8]; const uint32_t arg = (static_cast<uint32_t>(f[9]) << 8) | f[10];
    const uint32_t counter = (static_cast<uint32_t>(f[11]) << 24) | (static_cast<uint32_t>(f[12]) << 16) | (static_cast<uint32_t>(f[13]) << 8) | f[14];
    const bool offBefore = txOff_;
    if (counter <= last_) return risp(cmd, kEsitoContatore, last_, 0, offBefore, out, cap);
    last_ = counter;
    uint8_t esito = kEsitoOk; uint32_t dati = 0;
    const bool known = (cmd >= 1 && cmd <= 7) || (cmd >= 16 && cmd <= 22);
    if (!known) esito = kEsitoSconosciuto;
    else if (!paramOk(cmd, arg)) esito = kEsitoParam;
    else {
      switch (cmd) {
        case kSpegni: txOff_ = true; hasUntil_ = false; break;
        case kRiaccendi: txOff_ = false; hasUntil_ = false; break;
        case kSpegniATempo: txOff_ = true; hasUntil_ = true; until_ = now + arg * 60.0; break;
        case kRiavvia: if (hooks_.reboot) hooks_.reboot(hooks_.ctx); break;
        case kIdentifica: if (hooks_.identify) hooks_.identify(hooks_.ctx); break;
        case kPotenza: power_ = static_cast<int>(arg); if (hooks_.setPower) hooks_.setPower(power_, hooks_.ctx); break;
        case kLockV2: lockV2_ = true; break;
        case kUnlock: lockV2_ = false; break;
        case kSetAttesa: wait_ = static_cast<int>(arg); break;
        case kSetForza: force_ = static_cast<int>(arg); break;
        case kFreq: freq_ = kFreqBaseKhz + arg * kFreqPassoKhz; if (hooks_.setFreqKhz) hooks_.setFreqKhz(freq_, hooks_.ctx); break;
        case kGradino: rung_ = static_cast<int>(arg); if (hooks_.setRung) hooks_.setRung(rung_, hooks_.ctx); break;
        default: break;
      }
    }
    if (esito == kEsitoOk && cmd == kStato) dati = (static_cast<uint32_t>(txOff_) << 24) | (static_cast<uint32_t>(power_) << 16) | remainingMin(now);
    else if (esito == kEsitoOk && cmd == kStatoEsteso) dati = (static_cast<uint32_t>((lockV2_ ? 1 : 0) | (txOff_ ? 2 : 0)) << 24) | (static_cast<uint32_t>(rung_) << 16) | (clockSigma_ & 0xFFFF);
    return risp(cmd, esito, counter, dati, offBefore, out, cap);
  }
  size_t handleText(const uint8_t* f, size_t n, double now, uint8_t* out, size_t cap) {
    (void)now;
    if (n < 14 + 1 + 8 || !fromSysop(f + 2)) return 0;
    const size_t tl = f[13];
    if (n != 22 + tl || f[8] > 5 || !mesh::isValidText(reinterpret_cast<const char*>(f + 14), tl)) return 0;
    uint8_t mac[32]; hmacSha256(key_, 16, f + 2, 12 + tl, mac);
    if (!macEqual(mac, f + 14 + tl)) return 0;
    const uint32_t counter = (static_cast<uint32_t>(f[9]) << 24) | (static_cast<uint32_t>(f[10]) << 16) | (static_cast<uint32_t>(f[11]) << 8) | f[12];
    if (counter == 0) return 0;
    const bool offBefore = txOff_;
    if (counter <= last_) return risp(kTesto, kEsitoContatore, last_, 0, offBefore, out, cap);
    last_ = counter;
    const int slot = f[8];
    if (slot == 0) { memcpy(ident_, f + 14, tl); ident_[tl] = 0; }
    else texts_.set(slot, reinterpret_cast<const char*>(f + 14), tl);
    return risp(kTesto, kEsitoOk, counter, static_cast<uint32_t>(slot), offBefore, out, cap);
  }
  uint8_t key_[16];
  char sysop_[9], node_[9];
  uint32_t last_ = 0;
  bool txOff_ = false, hasUntil_ = false, lockV2_ = false;
  double until_ = 0;
  int power_ = 17, wait_ = 15, force_ = 0, rung_ = 10;
  uint32_t freq_ = 433700, clockSigma_ = 0xFFFF;
  char ident_[mesh::kTextMax + 1];
  PresetTexts texts_;
  Hooks hooks_;
};

}  // namespace sysop
}  // namespace v3
