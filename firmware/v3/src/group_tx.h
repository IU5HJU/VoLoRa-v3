// Mittente del CQ di gruppo: le DECISIONI (media ponderata, unione degli STATUS, stazioni da ritentare), portate dal riferimento Python (tools/img_proto.py: Sender).
// La macchina a stati del mittente (HELLO di gruppo, OFFER, PROBE e MODE-SET a slot) non e' ancora in C++. Solo PC.
#pragma once
#include <stdint.h>
#include <string.h>

#include "estimate.h"
#include "frames.h"

namespace v3 {

constexpr int kGroupMax = 8;                 // partecipanti al massimo (gli slot di risposta sono al massimo 8)
constexpr double kGroupInsideDb = 3.0;       // margine minimo al gradino del gruppo per restare dentro
constexpr double kGroupMarginUpDb = 6.0;     // margine medio richiesto per salire

// Media ponderata (decisione del 30/11/2026, pesi "debole": chi ha meno margine pesa di piu'). `level[i]` e' il livello stimato (dBm) di chi ha risposto all'HELLO;
// `allowed` i gradini ammessi dal piu' veloce. Scrive in `inside` chi resta dentro e ritorna il gradino del gruppo; -1 se manca la misura (tutti dentro).
inline int weightedSplit(const double* level, int n, bool allMeasured, const int* allowed, int nAllowed, bool* inside) {
  if (!allMeasured || nAllowed <= 0) { for (int i = 0; i < n; i++) inside[i] = true; return -1; }
  int chosen = allowed[nAllowed - 1];
  for (int a = 0; a < nAllowed; a++) {
    const int rid = allowed[a];
    double sw = 0, swm = 0;
    for (int i = 0; i < n; i++) {
      const double m = level[i] - sensitivityDbm(rid), w = 1.0 / ((m > 0.0 ? m : 0.0) + 1.0);
      sw += w; swm += w * m;
    }
    if (swm / sw >= kGroupMarginUpDb) { chosen = rid; break; }
  }
  int cnt = 0, best = 0;
  for (int i = 0; i < n; i++) { inside[i] = level[i] - sensitivityDbm(chosen) >= kGroupInsideDb; if (inside[i]) cnt++; if (level[i] > level[best]) best = i; }
  if (!cnt) inside[best] = true;
  return chosen;
}

// Pezzi confermati da ogni partecipante; un pezzo e' confermato per il gruppo se lo hanno TUTTI i partecipanti vivi.
class GroupAcks {
 public:
  static constexpr int kMaxPieces = 4096;
  void reset(int nPieces, int nMembers) {
    nPieces_ = nPieces > kMaxPieces ? kMaxPieces : nPieces; n_ = nMembers > kGroupMax ? kGroupMax : nMembers;
    memset(acked_, 0, sizeof(acked_));
    for (int i = 0; i < kGroupMax; i++) alive_[i] = i < n_;
  }
  void setAlive(int i, bool a) { if (i >= 0 && i < n_) alive_[i] = a; }
  bool alive(int i) const { return i >= 0 && i < n_ && alive_[i]; }
  // STATUS del partecipante `slot` (base, mappa di 64 bit a gruppi di k pezzi)
  void onStatus(int slot, uint16_t base, uint64_t bitmap, int k) {
    if (slot < 0 || slot >= n_ || k <= 0) return;
    for (int p = 0; p < (base < nPieces_ ? base : nPieces_); p++) set(slot, p);
    for (int i = 0; i < 64; i++)
      if (bitmap >> (63 - i) & 1) {
        const int lo = base + i * k, hi = lo + k < nPieces_ ? lo + k : nPieces_;
        for (int p = lo; p < hi; p++) set(slot, p);
      }
  }
  // STATUS unito: base e mappa come per uno STATUS normale
  void merged(int k, uint16_t* base, uint64_t* bitmap) const {
    int b = 0;
    while (b < nPieces_ && all(b)) b++;
    uint64_t bm = 0;
    for (int i = 0; i < 64; i++) {
      const int lo = b + i * k;
      if (lo >= nPieces_) break;
      bool ok = true;
      for (int p = lo; p < (lo + k < nPieces_ ? lo + k : nPieces_); p++) if (!all(p)) { ok = false; break; }
      if (ok) bm |= 1ULL << (63 - i);
    }
    *base = static_cast<uint16_t>(b); *bitmap = bm;
  }
  bool acked(int slot, int p) const { return acked_[slot][p >> 3] >> (p & 7) & 1; }

 private:
  void set(int slot, int p) { acked_[slot][p >> 3] |= static_cast<uint8_t>(1 << (p & 7)); }
  bool all(int p) const { for (int i = 0; i < n_; i++) if (alive_[i] && !acked(i, p)) return false; return true; }
  int nPieces_ = 0, n_ = 0;
  bool alive_[kGroupMax] = {};
  uint8_t acked_[kGroupMax][kMaxPieces / 8] = {};
};

// Stazioni da ritentare dopo l'invio: fra quelle rimaste senza oggetto (fuori dalla media, uscite o senza DONE), la copertura migliore e la peggiore.
// `lvl[i]` = copertura all'incontro; `has[i]` false se non nota (vale -999); l'ordine di ingresso e' prima i fuori-media, poi i partecipanti: a parita' resta quello.
// Ritorna quante ne scrive in `out` (indici in ingresso): 0, 1 o 2.
inline int retryTargets(const double* lvl, const bool* has, int n, int* out) {
  int ord[2 * kGroupMax] = {};
  if (n > 2 * kGroupMax) n = 2 * kGroupMax;
  for (int i = 0; i < n; i++) {
    int j = i;
    const double v = has[i] ? lvl[i] : -999.0;
    while (j > 0) {
      const int q = ord[j - 1];
      const double u = has[q] ? lvl[q] : -999.0;
      if (u >= v) break;                       // ordine decrescente, stabile
      ord[j] = q; j--;
    }
    ord[j] = i;
  }
  if (n == 0) return 0;
  out[0] = ord[0];
  if (n == 1) return 1;
  out[1] = ord[n - 1];
  return 2;
}

}  // namespace v3
