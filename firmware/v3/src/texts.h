// Testi del dispositivo mobile: doppia copia e scarto della seconda. Riferimento Python tools/testi.py (vettori in tests/vettori/testoframe.txt). I testi predeterminati stanno nell'app (03/12/2026).
// I messaggi del SYSOP (modo 5 della V2) NON passano di qui: restano com'erano, con la loro firma.
#pragma once
#include <ctype.h>
#include <stdio.h>
#include <strings.h>
#include <string.h>

#include "mesh_group.h"

namespace v3 {

constexpr double kTextRepeatGapS = 1.0;      // la seconda copia parte un secondo dopo la prima (come kTextRepeatGapMs della V2)

// I testi predeterminati NON sono piu' nel firmware (03/12/2026): stanno nell'app Android (APK), che li manda come testo libero (C_TEXT_SEND [lunghezza, testo]); la scheda costruisce il frame
// TESTO con la sua posizione e manda due copie. Qui resta lo scarto della seconda copia in ricezione.

class TextDedupe {
 public:
  // true se e' la seconda copia di un testo gia' ricevuto; altrimenti lo ricorda
  bool isCopy(const char* call, uint8_t ident, double now) {
    char c[9]; size_t n = 0;
    for (; call[n] && n < 8; n++) c[n] = static_cast<char>(toupper(static_cast<unsigned char>(call[n])));
    c[n] = 0;
    int keep = 0;
    Entry nw[kN];
    // si tengono gli ultimi kN - 1 ancora validi, poi si controlla
    int idx[kN], m = 0;
    for (int i = 0; i < n_; i++) if (now - e_[i].t <= kWindowS) idx[m++] = i;
    const int from = m > kN - 1 ? m - (kN - 1) : 0;
    for (int k = from; k < m; k++) nw[keep++] = e_[idx[k]];
    for (int i = 0; i < keep; i++) e_[i] = nw[i];
    n_ = keep;
    for (int i = 0; i < n_; i++) if (e_[i].id == ident && strcmp(e_[i].call, c) == 0) return true;
    strcpy(e_[n_].call, c); e_[n_].id = ident; e_[n_].t = now; n_++;
    return false;
  }

 private:
  static constexpr int kN = 8;                 // ultimi invii ricordati
  static constexpr double kWindowS = 60.0;     // per tanti secondi la stessa coppia (nominativo, identificativo) e' una copia
  struct Entry { char call[9]; uint8_t id; double t; };
  Entry e_[kN];
  int n_ = 0;
};

}  // namespace v3
