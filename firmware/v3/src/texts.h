// Testi predeterminati del dispositivo mobile (02/12/2026): cinque testi a campo libero impostabili dalle pagine di configurazione (come TEXT1...TEXT5 della V2),
// la doppia copia e lo scarto della seconda. Riferimento Python tools/testi.py (vettori in tests/vettori/testo.txt). Solo PC.
// I messaggi del SYSOP (modo 5 della V2) NON passano di qui: restano com'erano, con la loro firma.
#pragma once
#include <ctype.h>
#include <stdio.h>
#include <strings.h>
#include <string.h>

#include "mesh_group.h"

namespace v3 {

constexpr int kPresetSlots = 5;
constexpr double kTextRepeatGapS = 1.0;      // la seconda copia parte un secondo dopo la prima (come kTextRepeatGapMs della V2)

class PresetTexts {
 public:
  // n = 1..5; "NONE" svuota il posto; false se il testo non e' valido (1-150 caratteri ASCII stampabili, senza graffe)
  bool set(int n, const char* text, size_t len) {
    if (n < 1 || n > kPresetSlots) return false;
    if (len == 4 && memcmp(text, "NONE", 4) == 0) { t_[n - 1][0] = 0; return true; }
    if (!mesh::isValidText(text, len)) return false;
    memcpy(t_[n - 1], text, len); t_[n - 1][len] = 0;
    return true;
  }
  const char* get(int n) const { return n >= 1 && n <= kPresetSlots ? t_[n - 1] : ""; }
  int count() const { int c = 0; for (int i = 0; i < kPresetSlots; i++) if (t_[i][0]) c++; return c; }

 private:
  char t_[kPresetSlots][mesh::kTextMax + 1] = {};
};

// Comando di configurazione dei testi (seriale e pagine), sullo stile di CFG SET TEXTn della V2:
//   TEXT            elenco dei cinque testi        TEXT n          legge il testo n
//   TEXT n <testo>  imposta (il testo e' il resto della riga, puo' avere spazi); TEXT n NONE svuota
//   SENDTEXT n      manda il testo n (due copie a un secondo)
enum class TextCmd { NotMine, Reply, Send };
struct TextResult { TextCmd cmd = TextCmd::NotMine; int slot = 0; char reply[1024]; };
inline TextResult textCommand(const char* line, PresetTexts& p) {
  TextResult r; r.reply[0] = 0;
  while (*line == ' ') line++;
  const bool send = strncasecmp(line, "SENDTEXT", 8) == 0;
  if (!send && !(strncasecmp(line, "TEXT", 4) == 0 && (line[4] == 0 || line[4] == ' '))) return r;
  const char* q = line + (send ? 8 : 4);
  while (*q == ' ') q++;
  r.cmd = TextCmd::Reply;
  if (*q == 0) {
    if (send) { snprintf(r.reply, sizeof(r.reply), "ERR SENDTEXT n (1-%d)", kPresetSlots); return r; }
    size_t o = 0;
    for (int i = 1; i <= kPresetSlots && o < sizeof(r.reply) - 170; i++) o += static_cast<size_t>(snprintf(r.reply + o, sizeof(r.reply) - o, "TEXT%d=%s\n", i, p.get(i)));
    if (o) r.reply[o - 1] = 0;
    return r;
  }
  if (*q < '1' || *q > '0' + kPresetSlots || (q[1] != 0 && q[1] != ' ')) { snprintf(r.reply, sizeof(r.reply), "ERR posto da 1 a %d", kPresetSlots); return r; }
  const int n = *q - '0';
  q++;
  while (*q == ' ') q++;
  if (send) {
    if (!p.get(n)[0]) { snprintf(r.reply, sizeof(r.reply), "ERR TEXT%d vuoto", n); return r; }
    r.cmd = TextCmd::Send; r.slot = n; snprintf(r.reply, sizeof(r.reply), "OK invio TEXT%d", n); return r;
  }
  if (*q == 0) { snprintf(r.reply, sizeof(r.reply), "TEXT%d=%s", n, p.get(n)); return r; }
  if (!p.set(n, q, strlen(q))) { snprintf(r.reply, sizeof(r.reply), "ERR testo non valido (1-150 caratteri ASCII stampabili, senza { e })"); return r; }
  snprintf(r.reply, sizeof(r.reply), "OK text%d=%s", n, p.get(n));
  r.slot = n;
  return r;
}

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
