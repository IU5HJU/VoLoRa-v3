// Messaggio vocale come oggetto V3 (02/12/2026): Codec2 a 3200 bit/s = 8 byte ogni 20 ms, pezzi da 16 byte (pezzo 0 = intestazione, poi 2 frame per pezzo, 40 ms).
// Riferimento Python tools/voce_msg.py (vettori in tests/vettori/voce.txt). Solo PC. Il codec e la riproduzione audio non ci sono ancora.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace v3 {
namespace voice {

constexpr int kPiece = 16, kFrameBytes = 8, kFrameMs = 20, kFramesPerPiece = 2;
constexpr uint8_t kCodec2_3200 = 1;
constexpr int kMaxPieces = 4096;
constexpr int kMaxFrames = (kMaxPieces - 1) * kFramesPerPiece;     // 8190: 163,8 s

inline int nPieces(int nframes) { return 1 + (nframes + kFramesPerPiece - 1) / kFramesPerPiece; }
// Intestazione (pezzo 0, 16 byte): codec (1), numero di frame (2, big-endian), 13 byte a zero. false se non valida.
inline bool parseHeader(const uint8_t* p, size_t n, int* nframes) {
  if (n != kPiece || p[0] != kCodec2_3200) return false;
  for (int i = 3; i < kPiece; i++) if (p[i]) return false;
  const int f = (p[1] << 8) | p[2];
  if (f < 1 || f > kMaxFrames) return false;
  *nframes = f;
  return true;
}
inline void writeHeader(uint8_t* out, int nframes) { for (int i = 0; i < kPiece; i++) out[i] = 0; out[0] = kCodec2_3200; out[1] = static_cast<uint8_t>(nframes >> 8); out[2] = static_cast<uint8_t>(nframes); }
// Frame ascoltabili da un messaggio ricevuto in parte: have[p] = il pezzo p c'e' (haveN pezzi noti). Si arriva fino al primo pezzo mancante; serve l'intestazione.
inline int playableFrames(const uint8_t* header, const bool* have, int haveN) {
  int n;
  if (!haveN || !have[0] || !parseHeader(header, kPiece, &n)) return 0;
  int k = 0;
  while (1 + k < haveN && have[1 + k] && 1 + k < nPieces(n)) k++;
  const int fr = k * kFramesPerPiece;
  return fr < n ? fr : n;
}
inline int durationMs(int nframes) { return nframes * kFrameMs; }

}  // namespace voice
}  // namespace v3
