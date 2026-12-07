// Testi V2 del NODO senza la voce (07/12/2026, porte radio): il nodo deve sentire e mandare i testi V2 («V3 IU5HJU>IK5PWR IMG 38KB» ...) ma NON ha bisogno di audio ne' di Codec2 (la voce completa costa circa 167 kB
// di heap, il nodo ne ha circa 108): basta il FORMATO DEI PACCHETTI della v2 (lib/voicecore/packet.h, codice della v2 NON modificato) e gli stessi parametri radio del profilo Standard. Un testo V2 e' un solo
// pacchetto (modo 7, START|END, nominativo, testo) trasmesso due volte a un secondo di distanza, con una sessione casuale: la seconda copia si scarta.
//   encode()  il pacchetto da trasmettere      decode()  un frame sentito -> nominativo e testo (solo i testi)      Dedupe  scarta la seconda copia
//   standardParams()  SF7, BW 250, CR 4/5, preambolo 12 simboli, sync word 0x4C, intestazione esplicita, CRC: quelli della voce Standard della v2 (profile.cpp), alla frequenza della voce.
// STUDIO: provato sul PC con il codice vero della v2 (tests/test_node_v2text.cpp); MAI provato in aria con una radio V2.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../lib/voicecore/packet.h"
#include "../lib/voicecore/profile.h"
#include "../lib/voicecore/protocol.h"

namespace v3 {
namespace v2text {

constexpr uint8_t kDefaultSync = 0x4C;           // LCR_SYNC_WORD di lib/v2src/user_config.h (la sync word dei dati V3 e' un'altra, 0x5D)
constexpr uint32_t kCopyGapMs = lcr::kTextRepeatGapMs;
constexpr size_t kMaxText = lcr::kMaxTextChars;

struct Params { float bwKhz; uint8_t sf; uint8_t cr; uint16_t preamble; uint8_t sync; };
inline Params standardParams() {
  const lcr::Profile& p = lcr::profileFor(lcr::kProfileStandard);
  return Params{p.bwKhz, p.sf, p.cr, p.preambleSymbols, p.syncWord ? p.syncWord : kDefaultSync};
}

// Il frame di un testo V2. Ritorna i byte (0 se il testo o il nominativo non sono ammessi o non entrano).
inline size_t encode(const char* callsign, const char* text, uint16_t session, uint8_t* out, size_t cap) {
  const size_t len = text ? std::strlen(text) : 0;
  if (!lcr::isValidText(text, len) || !lcr::isValidCallsign(callsign) || lcr::isPlaceholderCallsign(callsign)) return 0;
  lcr::Packet p;
  p.mode = lcr::kModeText;
  p.session = session ? session : 1;
  p.seq = 0;
  p.flags = lcr::kFlagStart | lcr::kFlagEnd;
  std::strncpy(p.callsign, callsign, lcr::kMaxCallsign);
  p.payloadLen = static_cast<uint8_t>(len);
  std::memcpy(p.payload, text, len);
  return lcr::encodePacket(p, out, cap);
}

struct Rx { char from[16]; char text[lcr::kMaxTextChars + 1]; uint16_t session; bool beacon; };
// true se il frame e' un testo V2 valido (anche l'identificativo di un ripetitore: beacon = true)
inline bool decode(const uint8_t* f, size_t n, Rx* out) {
  lcr::Packet p;
  if (!lcr::decodePacket(f, n, p) || p.mode != lcr::kModeText || !p.hasCallsign() || p.payloadLen == 0 || p.payloadLen > lcr::kMaxTextChars) return false;
  if (!lcr::isValidText(reinterpret_cast<const char*>(p.payload), p.payloadLen)) return false;
  std::strncpy(out->from, p.callsign, sizeof(out->from) - 1); out->from[sizeof(out->from) - 1] = 0;
  std::memcpy(out->text, p.payload, p.payloadLen); out->text[p.payloadLen] = 0;
  out->session = p.session; out->beacon = p.seq == lcr::kTextSeqBeacon;
  return true;
}

// La seconda copia dello stesso testo (stessa sessione e stesso nominativo) non si conta due volte.
class Dedupe {
 public:
  bool isNew(const char* from, uint16_t session) {
    for (int i = 0; i < kN; i++) if (e_[i].used && e_[i].session == session && !std::strcmp(e_[i].from, from)) return false;
    Entry& e = e_[next_]; next_ = (next_ + 1) % kN;
    e.used = true; e.session = session; std::strncpy(e.from, from, sizeof(e.from) - 1); e.from[sizeof(e.from) - 1] = 0;
    return true;
  }
 private:
  static constexpr int kN = 8;
  struct Entry { bool used = false; uint16_t session = 0; char from[16] = ""; };
  Entry e_[kN];
  int next_ = 0;
};

}  // namespace v2text
}  // namespace v3
