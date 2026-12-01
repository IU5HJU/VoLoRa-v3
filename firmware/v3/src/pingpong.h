// Ping-pong: le decisioni di uno slot (chi trasmette cosa), come funzioni pure. Riferimento Python: tools/pingpong.py (vettori in tests/vettori/pingpong.txt). Solo PC.
// Un blocco = un frame DATA (k pezzi); owner[p] = ripetitore che rilancia il blocco p; group[j] = 0/1 gruppo del ripetitore j (posizione pari/dispari nell'elenco del GRUPPO).
#pragma once
#include <stdint.h>
#include <string.h>

namespace v3 {
namespace pp {

constexpr int kMaxBlocks = 512;   // oggetti fino a 64 kB con blocchi da 128 byte (limite del progetto: 4096 pezzi da 16 byte)
constexpr int kMaxRelays = 8;

struct State {
  int K = 0, m = 0;
  int8_t owner[kMaxBlocks];
  uint8_t group[kMaxRelays];
  bool alive[kMaxRelays];
  bool sKnow[kMaxRelays][kMaxBlocks];     // cio' che S sa che il ripetitore ha (dalle HAVE)
  bool rKnow[kMaxBlocks];                 // cio' che i ripetitori sanno che D ha (dallo STATUS)
  bool held[kMaxRelays][kMaxBlocks];      // cio' che ogni ripetitore ha davvero
  bool sentS[kMaxBlocks][kMaxRelays];     // (blocco, ripetitore) gia' tentati da S nella finestra
  bool sentR[kMaxBlocks][kMaxRelays];     // idem dai ripetitori verso D
  State() { memset(this, 0, sizeof(*this)); }
};

// Proprietario di ogni blocco fra i ripetitori vivi: di preferenza uno del gruppo del blocco che lo ha gia', poi uno del gruppo, poi uno che lo ha, poi qualunque. -1 se nessuno.
inline void ownersDyn(State& s) {
  for (int p = 0; p < s.K; p++) {
    const int g = p % 2;
    int c1[kMaxRelays], c2[kMaxRelays], c3[kMaxRelays], c4[kMaxRelays], n1 = 0, n2 = 0, n3 = 0, n4 = 0;
    for (int j = 0; j < s.m; j++) {
      if (!s.alive[j]) continue;
      c4[n4++] = j;
      if (s.group[j] == g) { c2[n2++] = j; if (s.sKnow[j][p]) c1[n1++] = j; }
      if (s.sKnow[j][p]) c3[n3++] = j;
    }
    const int* c = n1 ? c1 : (n2 ? c2 : (n3 ? c3 : c4));
    const int n = n1 ? n1 : (n2 ? n2 : (n3 ? n3 : n4));
    s.owner[p] = n ? static_cast<int8_t>(c[(p / 2) % n]) : static_cast<int8_t>(-1);
  }
}

struct Slot { int pS = -1; int txJ = -1, txP = -1; };

// Lo slot `slotInWin`: il blocco di S, il ripetitore che manda a D e il suo blocco; aggiorna il turno rr[2] dei due gruppi.
inline Slot selectSlot(const State& s, int rr[2], bool overlap, int slotInWin) {
  Slot out;
  const int a = slotInWin % 2;
  for (int p = 0; p < s.K; p++) {
    const int j = s.owner[p];
    if (j >= 0 && s.group[j] == a && !s.sKnow[j][p] && !s.sentS[p][j]) { out.pS = p; break; }
  }
  int cand[kMaxRelays], nc = 0;
  for (int j = 0; j < s.m; j++) if (s.alive[j] && s.group[j] != a) cand[nc++] = j;
  for (int k = 0; k < nc; k++) {
    const int j = cand[(rr[1 - a] + k) % nc];
    int pick = -1;
    for (int p = 0; p < s.K; p++) if (s.held[j][p] && s.owner[p] == j && !s.rKnow[p] && !s.sentR[p][j]) { pick = p; break; }
    if (pick >= 0) { out.txJ = j; out.txP = pick; rr[1 - a] = (rr[1 - a] + k + 1) % nc; break; }
  }
  if (!overlap && out.pS >= 0 && out.txJ >= 0) {
    if (slotInWin % 4 < 2) { out.txJ = -1; out.txP = -1; }
    else out.pS = -1;
  }
  return out;
}

}  // namespace pp
}  // namespace v3
