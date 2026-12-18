// La PAGINA DI CONFIGURAZIONE DEL NODO sulla rete di casa (09/12/2026, come la pagina «di gestione sulla rete di casa» del VoLoRa v2, src/wifi_config.cpp): quando il nodo e' collegato al Wi-Fi serve
// http://<indirizzo>/ con utente «volora» e la password della scheda (8 cifre casuali, generate la prima volta e salvate). Qui c'e' la parte senza Arduino e senza rete: la validazione di quello che arriva
// dal modulo della pagina e il JSON delle impostazioni, provate sul PC (tests/test_nodo_web.cpp). Il server (ESPAsyncWebServer, come la v2) e' in main_nodo.cpp.
// Regole: campo vuoto = impostazione invariata; password del Wi-Fi e chiave del reflector non escono mai dal nodo (la pagina vede solo «impostata»); un solo riavvio per tutto.
#pragma once
#include "position_text.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "freq.h"
#include "node_shell.h"

namespace v3 {
namespace nodoweb {

struct Form {                      // i campi del modulo cosi' come arrivano (testo)
  bool ntextSet = false; char ntext[48] = "", idint[8] = "", freq[16] = "", pow[8] = "", call[24] = "", loc[48] = "", wssid[48] = "", wpass[80] = "", rhost[56] = "", rport[12] = "", rid[16] = "", rkey[48] = "", rep[8] = "", nssid[8] = "", ora10[8] = "", ora10n[8] = "", skey[48] = "", riposo[8] = "", tenuta[8] = "";
};
struct Current {                   // quello che il nodo ha adesso
  const char* call = "";           // «IU5HJU/N» o vuoto
  const char* loc = "";
  const char* wssid = "";
  const char* rhost = "";
  unsigned rport = 0, rid = 0;
  bool skeySet = false;                                                              // la chiave del sysop del nodo c'e' (firma comandi e aggiornamenti)
  bool rkeySet = false, rep = false, hasLoc = false, ora10 = true;                 // ora10: il BEACON con l'ora a R10 (voice_repeater.h), di base si'
  bool riposo = true; unsigned tenuta = 40;                                         // nodo a due stati (node_rest.h): a riposo a R10, sveglia per la voce; tenuta in secondi (10-120)
  unsigned ora10n = 3;                                                              // regola automatica: si salta con almeno questi turni di voce nel periodo (0 = mai)
  unsigned nssid = 11;
  const char* ntext = ""; unsigned idint = 10;
  double freqMhz = 433.475; int power = 17, pmin = 2, pmax = 17; bool sx1262 = false;
};
struct Plan {                      // quello che va applicato (solo i campi cambiati)
  bool ntext = false, idint = false, freq = false, pow = false, call = false, loc = false, wifi = false, refl = false, rep = false, nssid = false, ora10 = false, ora10n = false, skey = false, riposo = false, tenuta = false;
  unsigned khz = 0, idintOut = 10, ora10nOut = 3, tenutaOut = 40; bool riposoOn = true; int powOut = 17; char ntextOut[48] = "";
  char skeyOut[40] = "";
  char callOut[16] = "", locOut[32] = "", wssid[48] = "", wpass[80] = "", rhost[56] = "", rkey[40] = "";
  unsigned rport = 0, rid = 0, nssidOut = 11;
  bool repOn = false, ora10On = true;
  bool any() const { return ntext || idint || freq || pow || call || loc || wifi || refl || rep || nssid || ora10 || ora10n || skey || riposo || tenuta; }
};

inline bool validLocator(const char* l) {
  if (std::strlen(l) != 6) return false;
  auto up = [](char c) { return static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c); };
  return up(l[0]) >= 'A' && up(l[0]) <= 'R' && up(l[1]) >= 'A' && up(l[1]) <= 'R' && l[2] >= '0' && l[2] <= '9' && l[3] >= '0' && l[3] <= '9' && up(l[4]) >= 'A' && up(l[4]) <= 'X' && up(l[5]) >= 'A' && up(l[5]) <= 'X';
}
inline bool hasSpace(const char* s) { for (; *s; s++) if (*s == ' ' || *s == '\t') return true; return false; }
inline bool validKey(const char* k) { if (std::strlen(k) != 32) return false; for (; *k; k++) if (!((*k >= '0' && *k <= '9') || (*k >= 'a' && *k <= 'f') || (*k >= 'A' && *k <= 'F'))) return false; return true; }
inline void trim(char* s) {
  size_t n = std::strlen(s); while (n && (s[n - 1] == ' ' || s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == '\t')) s[--n] = 0;
  size_t i = 0; while (s[i] == ' ' || s[i] == '\t') i++;
  if (i) std::memmove(s, s + i, std::strlen(s + i) + 1);
}

// Valida il modulo contro lo stato attuale. true = piano pronto (anche vuoto: niente da salvare); false = errore in `err` (in italiano, per la pagina).
inline bool plan(Form f, const Current& cur, Plan* p, char* err, size_t cap) {
  *p = Plan();
  trim(f.ntext); trim(f.idint); trim(f.freq); trim(f.pow); trim(f.call); trim(f.loc); trim(f.wssid); trim(f.rhost); trim(f.rport); trim(f.rid); trim(f.rkey); trim(f.rep); trim(f.nssid); trim(f.ora10); trim(f.ora10n); trim(f.skey); trim(f.riposo); trim(f.tenuta);
  auto fail = [&](const char* m) { std::snprintf(err, cap, "%s", m); return false; };
  {                                                                         // testo del nodo su APRS (vuoto = quello di base): fino a 40 caratteri ASCII stampabili
    size_t n = std::strlen(f.ntext);
    if (n > 40) return fail("Il testo del nodo ha al massimo 40 caratteri.");
    for (size_t i = 0; i < n; i++) if (static_cast<unsigned char>(f.ntext[i]) < 0x20 || static_cast<unsigned char>(f.ntext[i]) > 0x7E) return fail("Il testo del nodo: solo caratteri ASCII stampabili (niente accenti).");
    if (f.ntextSet && std::strcmp(f.ntext, cur.ntext) != 0) { p->ntext = true; std::snprintf(p->ntextOut, sizeof(p->ntextOut), "%s", f.ntext); }
  }
  if (f.idint[0]) {
    const unsigned long v = std::strtoul(f.idint, nullptr, 10);
    if (v < 1 || v > 10) return fail("L'identificazione va ogni 1-10 minuti.");
    if (v != cur.idint) { p->idint = true; p->idintOut = static_cast<unsigned>(v); }
  }
  if (f.freq[0]) {                                                       // frequenza di lavoro (campo del chip); si applica al riavvio
    char line[40]; std::snprintf(line, sizeof line, "FREQ %s", f.freq);
    const FreqParse fp = parseFreq(line, cur.sx1262);
    if (fp.cmd != FreqCmd::Set) { std::snprintf(err, cap, "Frequenza: %s", fp.why[0] ? fp.why : "scrivila in MHz, per esempio 433.475."); return false; }
    const unsigned khz = static_cast<unsigned>(fp.khz + 0.5);
    if (khz != static_cast<unsigned>(cur.freqMhz * 1000.0 + 0.5)) { p->freq = true; p->khz = khz; }
  }
  if (f.pow[0]) {
    const long v = std::strtol(f.pow, nullptr, 10);
    if (v < cur.pmin || v > cur.pmax) { std::snprintf(err, cap, "La potenza va da %d a %d dBm.", cur.pmin, cur.pmax); return false; }
    if (static_cast<int>(v) != cur.power) { p->pow = true; p->powOut = static_cast<int>(v); }
  }
  if (f.call[0]) {
    char nc[16];
    if (!node::makeNodeCall(f.call, nc, sizeof(nc))) return fail("Il nominativo del nodo ha da 3 a 6 lettere o cifre (il /N si aggiunge da solo).");
    if (std::strcmp(nc, cur.call) != 0) { p->call = true; std::snprintf(p->callOut, sizeof(p->callOut), "%s", nc); }
  }
  if (f.loc[0]) {                                                  // posizione del nodo: locatore di 6 caratteri OPPURE latitudine e longitudine in gradi decimali (position_text.h)
    postext::Result pr; const char* pe = nullptr;
    if (!postext::parse(f.loc, &pr, &pe)) return fail(pe);
    if (std::strcmp(pr.canon, cur.loc) != 0) { p->loc = true; std::snprintf(p->locOut, sizeof(p->locOut), "%s", pr.canon); }
  }

  if (f.wssid[0] || f.wpass[0]) {
    const char* ss = f.wssid[0] ? f.wssid : cur.wssid;
    if (!ss[0]) return fail("Wi-Fi: scrivi il nome della rete.");
    if (hasSpace(ss) || hasSpace(f.wpass)) return fail("Il nome e la password del Wi-Fi non possono avere spazi.");
    if (std::strcmp(ss, cur.wssid) != 0 || f.wpass[0]) { p->wifi = true; std::snprintf(p->wssid, sizeof(p->wssid), "%s", ss); std::snprintf(p->wpass, sizeof(p->wpass), "%s", f.wpass); }
  }
  const bool soloIndirizzoDiPartenza = !cur.rhost[0] && !f.rid[0] && !f.rkey[0];     // la pagina propone un indirizzo di partenza: senza id e chiave il reflector non si tocca
  if (!soloIndirizzoDiPartenza && (f.rhost[0] || f.rport[0] || f.rid[0] || f.rkey[0])) {
    const char* h = f.rhost[0] ? f.rhost : cur.rhost;
    const unsigned long port = f.rport[0] ? std::strtoul(f.rport, nullptr, 10) : cur.rport, id = f.rid[0] ? std::strtoul(f.rid, nullptr, 10) : cur.rid;
    if (!h[0] || hasSpace(h)) return fail("Reflector: scrivi l'indirizzo (senza spazi).");
    if (port < 1 || port > 65535) return fail("Reflector: la porta va da 1 a 65535.");
    if (id < 1 || id > 4294967295UL) return fail("Reflector: serve l'id del nodo (numero scelto nel file dei client del reflector).");
    if (f.rkey[0] && !validKey(f.rkey)) return fail("La chiave del reflector ha 32 cifre esadecimali.");
    if (!f.rkey[0] && !cur.rkeySet) return fail("Reflector: serve la chiave (32 cifre esadecimali, la stessa del file dei client del reflector).");
    if (std::strcmp(h, cur.rhost) != 0 || port != cur.rport || id != cur.rid || f.rkey[0]) {
      p->refl = true; std::snprintf(p->rhost, sizeof(p->rhost), "%s", h); p->rport = static_cast<unsigned>(port); p->rid = static_cast<unsigned>(id);
      if (f.rkey[0]) { std::snprintf(p->rkey, sizeof(p->rkey), "%s", f.rkey); for (char* c = p->rkey; *c; c++) if (*c >= 'A' && *c <= 'F') *c = static_cast<char>(*c + 32); }   // senza chiave nuova resta quella salvata
    }
  }
  if (f.rep[0]) {
    const bool on = f.rep[0] == '1';
    if (on != cur.rep) { p->rep = true; p->repOn = on; }
  }
  if (f.ora10[0]) {                                // BEACON con l'ora a R10: 1 = si', 0 = no
    const bool on = f.ora10[0] == '1';
    if (on != cur.ora10) { p->ora10 = true; p->ora10On = on; }
  }
  if (f.riposo[0]) {                               // nodo a due stati: 1 = a riposo a R10 (di base), 0 = sempre in voce a R5; vale dal riavvio
    const bool on = f.riposo[0] == '1';
    if (on != cur.riposo) { p->riposo = true; p->riposoOn = on; }
  }
  if (f.tenuta[0]) {                               // tenuta: secondi di veglia dopo l'ultimo pacchetto di voce
    const unsigned long v = std::strtoul(f.tenuta, nullptr, 10);
    if (v < 10 || v > 120) return fail("La tenuta va da 10 a 120 secondi.");
    if (v != cur.tenuta) { p->tenuta = true; p->tenutaOut = static_cast<unsigned>(v); }
  }
  if (f.skey[0]) {                                  // chiave del sysop del nodo: 32 cifre esadecimali (vuota = si lascia quella salvata)
    if (!validKey(f.skey)) return fail("La chiave del sysop ha 32 cifre esadecimali.");
    p->skey = true; std::snprintf(p->skeyOut, sizeof(p->skeyOut), "%s", f.skey); for (char* c = p->skeyOut; *c; c++) if (*c >= 'A' && *c <= 'F') *c = static_cast<char>(*c + 32);
  }
  if (f.ora10n[0]) {                               // regola automatica del BEACON a R10: 0-50 turni di voce nel periodo
    const unsigned long v = std::strtoul(f.ora10n, nullptr, 10);
    if (v > 50) return fail("La regola automatica del beacon a R10 va da 0 a 50 turni (0 = non saltare mai).");
    if (v != cur.ora10n) { p->ora10n = true; p->ora10nOut = static_cast<unsigned>(v); }
  }
  if (f.nssid[0]) {
    const unsigned long v = std::strtoul(f.nssid, nullptr, 10);
    if (v < 1 || v > 15) return fail("L'SSID APRS va da 1 a 15.");
    if (v != cur.nssid) { p->nssid = true; p->nssidOut = static_cast<unsigned>(v); }
  }
  if (p->rep && p->repOn) {                      // il ripetitore trasmette nominativo e posizione, sempre: devono esserci (o arrivare con questo stesso salvataggio)
    const bool haveCall = p->call || cur.call[0], haveLoc = p->loc || cur.hasLoc;
    if (!haveCall || !haveLoc) return fail("Il ripetitore trasmette nominativo e posizione (sempre): imposta prima il nominativo e il locatore.");
  }
  err[0] = 0;
  return true;
}

inline size_t jsonEsc(char* out, size_t cap, const char* s) {
  size_t n = 0;
  for (; *s && n + 7 < cap; s++) { const unsigned char c = static_cast<unsigned char>(*s); if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = static_cast<char>(c); } else if (c < 0x20) { n += static_cast<size_t>(std::snprintf(out + n, cap - n, "\\u%04x", c)); } else out[n++] = static_cast<char>(c); }
  out[n] = 0; return n;
}
struct Status { const char* chip = ""; const char* fw = ""; const char* ip = ""; bool wifi = false, link = false, v3 = false; };
// Le impostazioni e lo stato in JSON: niente segreti (la pagina vede solo se la chiave e la password ci sono).
inline size_t cfgJson(char* out, size_t cap, const Current& c, const Status& s, bool wpassSet) {
  char nt[100], call[40], loc[64], ws[100], rh[120], chip[40], fw[48], ip[40];
  jsonEsc(nt, sizeof nt, c.ntext); jsonEsc(call, sizeof call, c.call); jsonEsc(loc, sizeof loc, c.loc); jsonEsc(ws, sizeof ws, c.wssid); jsonEsc(rh, sizeof rh, c.rhost); jsonEsc(chip, sizeof chip, s.chip); jsonEsc(fw, sizeof fw, s.fw); jsonEsc(ip, sizeof ip, s.ip);
  return static_cast<size_t>(std::snprintf(out, cap, "{\"ntext\":\"%s\",\"idint\":%u,\"freq\":%.3f,\"power\":%d,\"pmin\":%d,\"pmax\":%d,\"call\":\"%s\",\"loc\":\"%s\",\"wssid\":\"%s\",\"wpass\":%s,\"rhost\":\"%s\",\"rport\":%u,\"rid\":%u,\"rkey\":%s,\"rep\":%s,\"ora10\":%s,\"ora10n\":%u,\"riposo\":%s,\"tenuta\":%u,\"skey\":%s,\"nssid\":%u,\"wifi\":%s,\"link\":%s,\"v3\":%s,\"chip\":\"%s\",\"fw\":\"%s\",\"ip\":\"%s\"}",
                                           nt, c.idint, c.freqMhz, c.power, c.pmin, c.pmax, call, loc, ws, wpassSet ? "true" : "false", rh, c.rport, c.rid, c.rkeySet ? "true" : "false", c.rep ? "true" : "false", c.ora10 ? "true" : "false", c.ora10n, c.riposo ? "true" : "false", c.tenuta, c.skeySet ? "true" : "false", c.nssid, s.wifi ? "true" : "false", s.link ? "true" : "false", s.v3 ? "true" : "false", chip, fw, ip));
}

}  // namespace nodoweb
}  // namespace v3
