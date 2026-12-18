// La POSIZIONE DEL NODO scritta a mano (18/12/2026, su richiesta dell'autore): un locatore di 6 caratteri (JN53kt) OPPURE latitudine e longitudine in gradi decimali (43.7693, 11.2559).
// Il locatore da' il centro di un quadrato di circa 7 x 4,6 km: la posizione vera del nodo puo' stare a 2-4 km da li', e con lei sbagliano distanze e direzioni delle coperture. Con le coordinate la posizione e' precisa
// al metro (blocco GPS a 24 bit di position.h, tipo 1). Si accetta: «43.7693, 11.2559», «43.7693 11.2559», «43,7693 11,2559» (virgola decimale), «43.7693;11.2559», «43.7693,11.2559», negativi per sud e ovest.
// Provata sul PC (tests/test_position_text.cpp).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "position.h"

namespace v3 {
namespace postext {

enum class Kind : uint8_t { None, Locator, Gps };
struct Result {
  Kind kind = Kind::None;
  uint8_t block[kPositionBytes] = {0};   // il blocco da 7 byte (tipo 0 locatore, tipo 1 GPS)
  char canon[32] = "";                   // come si salva: «JN53kt» oppure «43.76930,11.25590»
};

constexpr const char* kErrFormat = "La posizione e' un locatore di 6 caratteri (per esempio JN53kt) oppure latitudine e longitudine in gradi decimali (per esempio 43.7693, 11.2559).";
constexpr const char* kErrRange = "Latitudine da -90 a 90 e longitudine da -180 a 180 (gradi decimali, il punto o la virgola per i decimali).";

inline bool isLocatorText(const char* l) {
  if (std::strlen(l) != 6) return false;
  auto up = [](char c) { return static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c); };
  return up(l[0]) >= 'A' && up(l[0]) <= 'R' && up(l[1]) >= 'A' && up(l[1]) <= 'R' && l[2] >= '0' && l[2] <= '9' && l[3] >= '0' && l[3] <= '9' && up(l[4]) >= 'A' && up(l[4]) <= 'X' && up(l[5]) >= 'A' && up(l[5]) <= 'X';
}

// Un numero decimale: segno facoltativo, cifre, al massimo un separatore decimale (punto o virgola), niente esponente. Al massimo 12 caratteri.
inline bool parseDecimal(const char* t, double* out) {
  const size_t n = std::strlen(t);
  if (n == 0 || n > 12) return false;
  char b[16]; size_t k = 0; bool digit = false, sep = false;
  for (size_t i = 0; i < n; i++) {
    const char c = t[i];
    if (c >= '0' && c <= '9') { digit = true; b[k++] = c; }
    else if ((c == '.' || c == ',') && !sep) { sep = true; b[k++] = '.'; }
    else if ((c == '-' || c == '+') && i == 0) b[k++] = c;
    else return false;
  }
  if (!digit) return false;
  b[k] = 0; *out = std::strtod(b, nullptr);
  return std::isfinite(*out);
}

// err: se non e' nullo, riceve il messaggio (in italiano) quando la posizione non e' valida.
inline bool parse(const char* in, Result* r, const char** err = nullptr) {
  auto fail = [&](const char* m) { if (err) *err = m; return false; };
  char s[64]; size_t n = 0;
  while (*in == ' ' || *in == '\t') in++;
  for (; *in && n < sizeof(s) - 1; in++) s[n++] = *in;
  if (*in) return fail(kErrFormat);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) n--;
  s[n] = 0;
  if (!n) return fail(kErrFormat);
  *r = Result();
  if (isLocatorText(s)) {                                                      // locatore: le prime due lettere maiuscole, le ultime due minuscole
    char l[7];
    for (int i = 0; i < 6; i++) { const char c = s[i]; l[i] = static_cast<char>(i < 2 ? (c >= 'a' ? c - 32 : c) : i >= 4 ? (c <= 'Z' ? c + 32 : c) : c); }
    l[6] = 0;
    if (!locatorBlock(l, r->block)) return fail(kErrFormat);
    r->kind = Kind::Locator; std::snprintf(r->canon, sizeof(r->canon), "%s", l);
    return true;
  }
  // coordinate: due numeri separati da spazi, da «;» o da una virgola seguita da spazio (o attaccata, se i numeri hanno il punto decimale)
  char tok[3][20]; int nt = 0; size_t i = 0;
  for (char* p = s; *p; p++) if (*p == ';') *p = ' ';
  while (i < n && nt < 3) {
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i >= n) break;
    size_t k = 0;
    while (i < n && s[i] != ' ' && s[i] != '\t') { if (k < sizeof(tok[0]) - 1) tok[nt][k++] = s[i]; else return fail(kErrFormat); i++; }
    tok[nt][k] = 0;
    if (k && tok[nt][k - 1] == ',') tok[nt][--k] = 0;                         // «43.7693, 11.2559»: la virgola che separa resta attaccata al primo numero
    if (k) nt++;                                                              // una virgola da sola («43.7693 , 11.2559») non e' un numero
  }
  if (nt == 1) {                                                              // «43.7693,11.2559» tutto attaccato: si divide alla virgola solo se i numeri hanno il punto decimale
    char* c = std::strchr(tok[0], ',');
    if (!c || !std::strchr(tok[0], '.') || std::strchr(c + 1, ',')) return fail(kErrFormat);
    *c = 0; std::snprintf(tok[1], sizeof(tok[1]), "%s", c + 1); nt = 2;
  }
  if (nt != 2) return fail(kErrFormat);
  double la, lo;
  if (!parseDecimal(tok[0], &la) || !parseDecimal(tok[1], &lo)) return fail(kErrFormat);
  if (la < -90.0 || la > 90.0 || lo < -180.0 || lo > 180.0) return fail(kErrRange);
  Position p; p.valid = true; p.fromGps = true; p.latE7 = static_cast<int32_t>(std::lround(la * 1e7)); p.lonE7 = static_cast<int32_t>(std::lround(lo * 1e7));
  if (!encodePosition(p, r->block)) return fail(kErrRange);
  r->kind = Kind::Gps; std::snprintf(r->canon, sizeof(r->canon), "%.5f,%.5f", la, lo);
  return true;
}

}  // namespace postext
}  // namespace v3
