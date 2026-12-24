// LISTA DEI NODI collegati al reflector (25/12/2026, docs/lista-nodi-v3.md): il nodo la chiede al reflector (REFL_NODI_RICHIESTA 85 -> REFL_NODI 86), la tiene in RAM e, se c'e' la SD,
// in un file della cartella /nodi/ (riletta all'avvio). Alla mobile che la chiede manda i K piu' vicini alla sua posizione. Senza socket, senza SD, senza orologio: il firmware passa i
// frame, l'ora e il «contenitore» (SdStore). Provata sul PC (tests/test_node_list.cpp); mai su schede.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "position.h"
#include "refl_client.h"

namespace v3 {
namespace nodes {

constexpr int kMax = 48;                                  // come il reflector (kV3NodiMax)

// Dove si salva la lista (la SD del nodo, cartella /nodi/): un solo file di testo, una riga per nodo. Il firmware ne da' una versione con la SD vera; i test una finta.
struct Store {
  virtual ~Store() {}
  virtual bool save(const char* text, size_t n) = 0;                 // sostituisce il contenuto
  virtual int load(char* out, size_t cap) = 0;                       // byte letti, -1 = niente (nessuna SD o file assente)
};

struct Entry { refl::NodoRef n; double distKm; };

inline double distKm(int32_t la1, int32_t lo1, int32_t la2, int32_t lo2) {
  const double r = 3.14159265358979 / 180.0 / 1e7, p1 = la1 * r, p2 = la2 * r, dl = (la2 - la1) * r, dn = (lo2 - lo1) * r;
  const double a = std::sin(dl / 2) * std::sin(dl / 2) + std::cos(p1) * std::cos(p2) * std::sin(dn / 2) * std::sin(dn / 2);
  return 6371.0 * 2 * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

// ---- la lista come MESSAGGIO di testo alla mobile (25/12/2026, docs/lista-nodi-v3.md): «NODI CALL FREQ_KHZ LOCATORE8;CALL FREQ LOC;...», al massimo 6 nodi e 150 caratteri (testo compatibile ASCII).
// Il locatore a 8 caratteri (circa 500 m) basta per distanza e copertura; «-» = posizione non dichiarata. Per 5 nodi con nominativi lunghi e frequenza a 6 cifre si arriva a circa 130 caratteri.
constexpr int kTextMaxNodes = 6;
constexpr size_t kTextMax = 150;
inline void toLocator8(int32_t latE7, int32_t lonE7, char out[9]) {
  double x = lonE7 / 1e7 + 180.0, y = latE7 / 1e7 + 90.0;
  if (x < 0) x = 0;
  if (x >= 360) x = 359.999999;
  if (y < 0) y = 0;
  if (y >= 180) y = 179.999999;
  const int A = static_cast<int>(x / 20), B = static_cast<int>(y / 10); x -= 20.0 * A; y -= 10.0 * B;
  const int c = static_cast<int>(x / 2), d = static_cast<int>(y); x -= 2.0 * c; y -= d;
  const double w = 2.0 / 24.0, h = 1.0 / 24.0;
  const int e = static_cast<int>(x / w), f = static_cast<int>(y / h); x -= e * w; y -= f * h;
  const int g = static_cast<int>(x / (w / 10)), k = static_cast<int>(y / (h / 10));
  out[0] = static_cast<char>('A' + A); out[1] = static_cast<char>('A' + B); out[2] = static_cast<char>('0' + c); out[3] = static_cast<char>('0' + d);
  out[4] = static_cast<char>('a' + (e > 23 ? 23 : e)); out[5] = static_cast<char>('a' + (f > 23 ? 23 : f)); out[6] = static_cast<char>('0' + (g > 9 ? 9 : g)); out[7] = static_cast<char>('0' + (k > 9 ? 9 : k)); out[8] = 0;
}
// Scrive «NODI ...» con i primi `n` nodi che ci stanno. Ritorna la lunghezza (sempre almeno 4: «NODI» da solo = nessun nodo noto).
inline size_t encodeText(const Entry* e, int n, char* out, size_t cap) {
  size_t p = 0; if (cap < 6) return 0;
  p += static_cast<size_t>(snprintf(out, cap, "NODI"));
  for (int i = 0; i < n && i < kTextMaxNodes; i++) {
    char loc[9]; if (e[i].n.hasPos()) toLocator8(e[i].n.latE7, e[i].n.lonE7, loc); else { loc[0] = '-'; loc[1] = 0; }
    char one[40]; const int k = snprintf(one, sizeof one, "%s%s %u %s", i ? ";" : " ", e[i].n.call, e[i].n.freqKhz, loc);
    if (k <= 0 || p + static_cast<size_t>(k) > kTextMax || p + static_cast<size_t>(k) >= cap) break;
    memcpy(out + p, one, static_cast<size_t>(k)); p += static_cast<size_t>(k);
  }
  out[p] = 0; return p;
}
// Legge un testo «NODI ...» (della mobile). Ritorna quanti nodi ha letto (0 se non e' un testo della lista: -1).
inline int parseText(const char* t, refl::NodoRef* out, int cap) {
  if (strncmp(t, "NODI", 4) != 0 || (t[4] != 0 && t[4] != ' ')) return -1;
  int n = 0; const char* p = t[4] ? t + 5 : t + 4;
  while (*p && n < cap) {
    char call[16], loc[16]; unsigned f = 0; int used = 0;
    if (sscanf(p, "%15s %u %15[^;]%n", call, &f, loc, &used) != 3 || strlen(call) > 8) break;
    refl::NodoRef r; memset(&r, 0, sizeof r); snprintf(r.call, sizeof r.call, "%.8s", call); r.freqKhz = f; r.v3 = true; r.latE7 = r.lonE7 = refl::kPosIgnota;
    Position ps; if (strcmp(loc, "-") != 0 && locatorToPosition(loc, ps)) { r.latE7 = ps.latE7; r.lonE7 = ps.lonE7; }
    out[n++] = r; p += used; if (*p == ';') p++;
  }
  return n;
}

class List {
 public:
  explicit List(Store* st = nullptr) : st_(st) {}
  // Un frame REFL_NODI. La lista nuova sostituisce la vecchia quando sono arrivati TUTTI i suoi frame (cosi' un frame perso non cancella quella che c'e').
  // true quando la lista e' completa e sostituita.
  bool onFrame(const refl::NodiFrame& f, double nowS) {
    if (f.tot != tot_ || f.idx >= 32) { tot_ = f.tot; got_ = 0; nPend_ = 0; if (f.idx >= 32) return false; }
    if (got_ & (1u << f.idx)) return false;                                         // frame gia' visto
    got_ |= 1u << f.idx;
    for (int i = 0; i < f.n && nPend_ < kMax; i++) pend_[nPend_++] = f.nodo[i];
    const uint32_t all = tot_ >= 32 ? 0xFFFFFFFFu : ((1u << tot_) - 1);
    if (got_ != all) return false;
    memcpy(cur_, pend_, sizeof(refl::NodoRef) * nPend_); n_ = nPend_; at_ = nowS; have_ = true; got_ = 0; nPend_ = 0;
    persist();
    return true;
  }
  // Rilegge la lista salvata (all'avvio). L'ora a cui e' stata fatta si perde: la lista riletta e' «vecchia» finche' il reflector non ne manda una nuova.
  bool restore() {
    if (!st_) return false;
    char buf[kMax * 64 + 64]; const int k = st_->load(buf, sizeof buf - 1); if (k <= 0) return false;
    buf[k] = 0; int n = 0; char* save = nullptr;
    for (char* line = strtok_r(buf, "\n", &save); line && n < kMax; line = strtok_r(nullptr, "\n", &save)) {
      char call[16]; unsigned f = 0; long la = 0, lo = 0; int v = 0;
      if (sscanf(line, "%15s %u %ld %ld %d", call, &f, &la, &lo, &v) != 5 || strlen(call) > 8) continue;
      refl::NodoRef r; memset(&r, 0, sizeof r); snprintf(r.call, sizeof r.call, "%.8s", call); r.freqKhz = f; r.latE7 = static_cast<int32_t>(la); r.lonE7 = static_cast<int32_t>(lo); r.v3 = v != 0;
      cur_[n++] = r;
    }
    n_ = n; at_ = -1; have_ = n > 0; return have_;
  }
  // Il nodo stesso (il reflector non lo manda a chi lo chiede): compare nei «piu' vicini» alla mobile.
  void setSelf(const refl::NodoRef& r) { self_ = r; haveSelf_ = true; }
  bool usable() const { return have_ || haveSelf_; }
  int size() const { return n_; }
  bool have() const { return have_; }
  // Eta' della lista in secondi (-1 = riletta dalla SD, ora non nota)
  double ageS(double nowS) const { return at_ < 0 ? -1 : nowS - at_; }
  const refl::NodoRef* all() const { return cur_; }
  // I K nodi piu' vicini alla posizione (la mobile): prima quelli con posizione, per distanza; poi quelli senza, in fondo. Ritorna quanti ne ha messi.
  int nearest(int32_t latE7, int32_t lonE7, bool haveMobilePos, Entry* out, int k) const {
    Entry all[kMax + 1]; int m = 0;
    if (haveSelf_) { all[m].n = self_; all[m].distKm = self_.hasPos() && haveMobilePos ? distKm(latE7, lonE7, self_.latE7, self_.lonE7) : -1; m++; }
    for (int i = 0; i < n_; i++) { if (haveSelf_ && !strcmp(cur_[i].call, self_.call)) continue; all[m].n = cur_[i]; all[m].distKm = cur_[i].hasPos() && haveMobilePos ? distKm(latE7, lonE7, cur_[i].latE7, cur_[i].lonE7) : -1; m++; }
    for (int i = 1; i < m; i++) { Entry t = all[i]; int j = i - 1; while (j >= 0 && less(t, all[j])) { all[j + 1] = all[j]; j--; } all[j + 1] = t; }
    const int c = m < k ? m : k; for (int i = 0; i < c; i++) out[i] = all[i];
    return c;
  }

 private:
  static bool less(const Entry& a, const Entry& b) { if ((a.distKm >= 0) != (b.distKm >= 0)) return a.distKm >= 0; return a.distKm >= 0 ? a.distKm < b.distKm : strcmp(a.n.call, b.n.call) < 0; }
  void persist() {
    if (!st_) return;
    char buf[kMax * 64 + 64]; size_t p = 0;
    for (int i = 0; i < n_; i++) p += static_cast<size_t>(snprintf(buf + p, sizeof buf - p, "%s %u %ld %ld %d\n", cur_[i].call, cur_[i].freqKhz, static_cast<long>(cur_[i].latE7), static_cast<long>(cur_[i].lonE7), cur_[i].v3 ? 1 : 0));
    st_->save(buf, p);
  }
  Store* st_;
  refl::NodoRef cur_[kMax], pend_[kMax];
  refl::NodoRef self_{}; bool haveSelf_ = false;
  int n_ = 0, nPend_ = 0; uint8_t tot_ = 0; uint32_t got_ = 0; double at_ = -1; bool have_ = false;
};

}  // namespace nodes
}  // namespace v3
