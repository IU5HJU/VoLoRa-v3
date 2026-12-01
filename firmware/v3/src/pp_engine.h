// Motore a OROLOGIO del ping-pong (02/12/2026): S, ripetitore e D come oggetti indipendenti. Ognuno decide solo da
//   - l'ora locale che gli si passa (il proprio orologio, con il suo scarto) e dagli istanti scritti nel GRUPPO (T0 = start_utc, slot, guardia),
//   - l'elenco del GRUPPO (gruppo pari/dispari dei ripetitori, proprietari dei blocchi),
//   - i frame che sente (onRx).
// Finestra = 16 slot DATA + una HAVE per ripetitore + lo STATUS di D. Turno dei ripetitori verso D: rotazione fissa (slot/2 fra i vivi dell'altro gruppo). Riferimento: tools/sim_pingpong_clock.py.
// Solo PC: l'aggancio alla Station (medium.h, radio vera, UtcClock) e' il passo successivo. Senza cadute di ripetitori.
#pragma once
#include <math.h>
#include <string.h>

#include "estimate.h"
#include "frames.h"
#include "img_proto.h"
#include "mesh_group.h"
#include "pingpong.h"

namespace v3 {
namespace ppe {

constexpr int kWin = 16;                       // slot DATA per finestra
constexpr int kNoOwner = -1;

struct Cfg {
  int K = 0, k = 0, m = 0, np = 0, rung = 9;   // blocchi, pezzi per blocco, ripetitori, pezzi, gradino
  double T0 = 0, L = 0, H = 0, Wl = 0, guard = 0;
  uint8_t group[pp::kMaxRelays];
  int8_t owner[pp::kMaxBlocks];
  uint16_t sessS = 0x5100;
  // size = byte dell'oggetto; guardia = 5 sigma del peggiore degli orologi (GRUPPO)
  void make(int size, int relays, int rungId, double guardS, double start = 0.0) {
    m = relays; rung = rungId; guard = guardS; T0 = start;
    k = piecesPerFrame(rung, false);
    np = (size + kPiece - 1) / kPiece;
    K = (np + k - 1) / k;
    L = frameAirtimeS(rung, kDataHeader + k * kPiece) + guardS;
    H = frameAirtimeS(rung, 24) + guardS;
    Wl = kWin * L + (m + 1) * H + guardS;
    pp::State st;
    st.K = K; st.m = m;
    for (int j = 0; j < m; j++) { group[j] = static_cast<uint8_t>(j % 2); st.group[j] = group[j]; st.alive[j] = true; }
    pp::ownersDyn(st);
    for (int p = 0; p < K; p++) owner[p] = st.owner[p];
  }
};

struct Tx { uint8_t buf[260]; size_t len = 0; };

// ---------------------------------------------------------------------------------------------------------------- S
class PpS {
 public:
  PpS(const Cfg& c, const uint8_t* obj, size_t size) : c_(c), obj_(obj), size_(size) { memset(sKnow_, 0, sizeof(sKnow_)); memset(sent_, 0, sizeof(sent_)); memset(haveHeard_, 0, sizeof(haveHeard_)); }
  double next() const { return evTime(ev_); }
  bool poll(double now, Tx* out) {
    for (;;) {
      const double t = evTime(ev_);
      if (t > now) return false;
      const int w = ev_ / (kWin + 1), idx = ev_ % (kWin + 1);
      ev_++;
      if (now - t > c_.L) continue;                      // in ritardo di uno slot intero: si salta
      if (idx == kWin) { wend(); continue; }
      if (data(idx, out)) return true;
      (void)w;
    }
  }
  // un frame sentito; `rxEnd` = ora locale a fine ricezione
  void onRx(const uint8_t* f, size_t n, double rxEnd) {
    mesh::Have h;
    if (!mesh::decodeHave(f, n, &h)) return;
    const double start = rxEnd - frameAirtimeS(c_.rung, static_cast<int>(n));
    const int w = static_cast<int>(floor(start / c_.Wl));
    const int j = static_cast<int>(lround((start - (c_.T0 + w * c_.Wl + kWin * c_.L)) / c_.H));
    if (j < 0 || j >= c_.m) return;
    bool mine[pp::kMaxBlocks]; for (int b = 0; b < c_.K; b++) mine[b] = c_.owner[b] == j;
    mesh::haveUnpack(h.base, h.bitmap, c_.K, mine, sKnow_[j]);
    haveHeard_[j] = true;
  }
  bool knows(int relay, int block) const { return sKnow_[relay][block]; }

 private:
  double evTime(int e) const {
    const int w = e / (kWin + 1), idx = e % (kWin + 1);
    return c_.T0 + w * c_.Wl + (idx < kWin ? idx * c_.L : c_.Wl);
  }
  void wend() {
    for (int j = 0; j < c_.m; j++) if (haveHeard_[j]) { for (int p = 0; p < c_.K; p++) sent_[p][j] = false; haveHeard_[j] = false; }
  }
  bool data(int i, Tx* out) {
    const int g = i % 2;
    int pS = -1;
    for (int attempt = 0; attempt < 2 && pS < 0; attempt++) {         // se tutto cio' che manca e' gia' stato mandato e nessuna HAVE ha risposto, si ricomincia il giro
      for (int p = 0; p < c_.K; p++) {
        const int j = c_.owner[p];
        if (j >= 0 && c_.group[j] == g && !sKnow_[j][p] && !sent_[p][j]) { pS = p; break; }
      }
      if (pS < 0) for (int p = 0; p < c_.K; p++) { const int j = c_.owner[p]; if (j >= 0 && c_.group[j] == g && !sKnow_[j][p]) sent_[p][j] = false; }
    }
    if (pS < 0) return false;
    sent_[pS][c_.owner[pS]] = true;
    const int p0 = pS * c_.k, p1 = p0 + c_.k < c_.np ? p0 + c_.k : c_.np;
    const size_t from = static_cast<size_t>(p0) * kPiece, to = static_cast<size_t>(p1) * kPiece < size_ ? static_cast<size_t>(p1) * kPiece : size_;
    out->len = encData(out->buf, sizeof(out->buf), c_.sessS, static_cast<uint16_t>(p0), obj_ + from, to - from, p1 >= c_.np ? F_LAST_OBJECT : 0, static_cast<uint8_t>(i));
    return out->len != 0;
  }
  Cfg c_;
  const uint8_t* obj_;
  size_t size_;
  int ev_ = 0;
  bool sKnow_[pp::kMaxRelays][pp::kMaxBlocks];
  bool sent_[pp::kMaxBlocks][pp::kMaxRelays];
  bool haveHeard_[pp::kMaxRelays];
};

// ---------------------------------------------------------------------------------------------------------------- ripetitore
class PpRelay {
 public:
  // `rx`: il Receiver che riceve da S (sessione gia' aperta), `store`: dove tiene i pezzi; sessD = la sua sessione con D
  PpRelay(const Cfg& c, int idx, Receiver* rx, Store* store, uint16_t sessD) : c_(c), j_(idx), rx_(rx), store_(store), sessD_(sessD) { memset(rKnow_, 0, sizeof(rKnow_)); memset(sent_, 0, sizeof(sent_)); }
  double next() const { return evTime(ev_); }
  bool poll(double now, Tx* out) {
    for (;;) {
      const double t = evTime(ev_);
      if (t > now) return false;
      const int idx = ev_ % (kWin + 2);
      ev_++;
      if (now - t > c_.L) continue;
      if (idx == kWin + 1) { if (statusHeard_) { memset(sent_, 0, sizeof(sent_)); statusHeard_ = false; } continue; }
      if (idx == kWin) { if (have(out)) return true; continue; }
      if (data(idx, out)) return true;
    }
  }
  void onRx(const uint8_t* f, size_t n, double rxEnd) {
    Msg m;
    if (!decode(f, n, &m)) return;
    if (m.type == DATA) { rx_->onFrame(m, -100.0, 5.0, rxEnd, c_.rung, false); return; }
    if (m.type == STATUS) {
      for (int b = 0; b < c_.K; b++) rKnow_[b] = b * c_.k < m.base;
      for (int i = 0; i < 64; i++) if (m.bitmap >> (63 - i) & 1) { const int b = m.base / c_.k + i; if (b < c_.K) rKnow_[b] = true; }
      statusHeard_ = true;
    }
  }
  bool held(int b) const {
    for (int p = b * c_.k; p < b * c_.k + c_.k && p < c_.np; p++) { uint8_t t[kMaxFramePayload]; if (store_->get(static_cast<uint16_t>(p), t) == 0) return false; }
    return true;
  }

 private:
  double evTime(int e) const {
    const int w = e / (kWin + 2), idx = e % (kWin + 2);
    const double base = c_.T0 + w * c_.Wl;
    if (idx < kWin) return base + idx * c_.L;
    if (idx == kWin) return base + kWin * c_.L + j_ * c_.H;
    return base + c_.Wl;
  }
  bool have(Tx* out) {
    bool mine[pp::kMaxBlocks], hd[pp::kMaxBlocks];
    for (int b = 0; b < c_.K; b++) { mine[b] = c_.owner[b] == j_; hd[b] = held(b); }
    mesh::Have h; mesh::havePack(hd, mine, c_.K, &h.base, &h.bitmap);
    out->len = mesh::encHave(out->buf, sizeof(out->buf), h);
    return out->len != 0;
  }
  bool data(int i, Tx* out) {
    const int g = i % 2;
    int mem[pp::kMaxRelays], n = 0;
    for (int x = 0; x < c_.m; x++) if (c_.group[x] != g) mem[n++] = x;
    if (n == 0 || mem[(i / 2) % n] != j_) return false;               // non tocca a me
    int cand[pp::kMaxBlocks], nc = 0, pick = -1;
    for (int p = 0; p < c_.K; p++) if (c_.owner[p] == j_ && !rKnow_[p] && held(p)) cand[nc++] = p;
    for (int q = 0; q < nc && pick < 0; q++) if (!sent_[cand[q]]) pick = cand[q];
    if (pick < 0 && nc > 0) { memset(sent_, 0, sizeof(sent_)); pick = cand[0]; }          // tutto mandato e nessuno STATUS ha confermato: nuovo giro
    const bool last = i == kWin - 1;
    if (pick >= 0) {
      sent_[pick] = true;
      uint8_t pay[kMaxFramePayload]; size_t pn = 0;
      for (int p = pick * c_.k; p < pick * c_.k + c_.k && p < c_.np; p++) pn += store_->get(static_cast<uint16_t>(p), pay + pn);
      out->len = encData(out->buf, sizeof(out->buf), sessD_, static_cast<uint16_t>(pick * c_.k), pay, pn, last ? F_LAST_WINDOW : 0, static_cast<uint8_t>(i));
      return out->len != 0;
    }
    if (last) { out->len = encData(out->buf, sizeof(out->buf), sessD_, 0, nullptr, 0, F_LAST_WINDOW, static_cast<uint8_t>(i)); return out->len != 0; }       // frame vuoto: serve solo a far partire lo STATUS di D
    return false;
  }
  Cfg c_;
  int j_;
  Receiver* rx_;
  Store* store_;
  uint16_t sessD_;
  int ev_ = 0;
  bool rKnow_[pp::kMaxBlocks], sent_[pp::kMaxBlocks];
  bool statusHeard_ = false;
};

// ---------------------------------------------------------------------------------------------------------------- D
class PpD {
 public:
  PpD(const Cfg& c, Receiver* rx) : c_(c), rx_(rx) {}
  double next() const { return at_; }
  void onRx(const uint8_t* f, size_t n, double rxEnd) {
    Msg m;
    if (!decode(f, n, &m)) return;
    rx_->onFrame(m, -100.0, 5.0, rxEnd, c_.rung, false);
    if (m.type == DATA && (m.flags & F_LAST_WINDOW)) at_ = rxEnd + c_.guard + c_.m * c_.H;     // dopo il frame di fine finestra: aspetta gli slot delle HAVE
  }
  bool poll(double now, Tx* out) {
    if (at_ > now) return false;
    at_ = 1e18;
    out->len = rx_->status(out->buf, sizeof(out->buf));
    return out->len != 0;
  }

 private:
  Cfg c_;
  Receiver* rx_;
  double at_ = 1e18;
};

}  // namespace ppe
}  // namespace v3
