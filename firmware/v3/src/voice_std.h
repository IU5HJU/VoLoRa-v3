// Voce standard V3 (08/12/2026, docs/voce-standard-v3.md): Codec2 3200 a R5 bloccato, nessuna negoziazione, turni a PTT, tutti in ascolto. Porta in C++ di tools/voce_standard.py: pacchetto (frame VOCE 14/13
// con modo 0 e bit 5 del flag = RELAYED), copia del ripetitore, ricevitore di turni con deduplica, ritardo di elezione per qualita', conflitti di frequenza fra nodi che si ascoltano, identificazione
// del nodo e memoria del vincitore. Logica pura, senza Arduino e senza memoria dinamica: si prova sul PC contro i vettori (tests/vettori/vocestandard.txt, tests/test_voice_std.cpp).
// STUDIO: mai provata su una scheda; non tocca ne' sostituisce ancora nulla nel firmware.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "voice_direct.h"

namespace v3 {
namespace vs {

constexpr int kMode = 0;                       // 3200 a R5, unico modo
constexpr int kAudioBytes = 192;
constexpr int kStartEvery = vd::kStdStartEvery;                // START (nominativo, posizione, rapporto) nei pacchetti 0, 10, 20...
constexpr double kPacketS = 0.48;
constexpr int kTurnMaxPackets = vd::kStdMaxPackets;            // 30 s
constexpr double kGapS = 1.5;                  // silenzio che chiude un turno senza flag di fine
constexpr uint8_t kRelayedBit = vd::kFlagRelayed;
constexpr double kRelaySlotS = 0.020;
constexpr int kRelaySlots = 6;
constexpr long kChannelBwHz = 250000;          // frequenze piu' vicine di cosi' si sovrappongono
constexpr double kNodoTtlS = 1800;             // un nodo sentito negli ultimi 30 minuti e' vicino
constexpr double kIdEveryS = 600, kIdEndQsoS = 30;
constexpr double kWinTtlS = 300, kWinHystDb = 3.0;
constexpr double kElezW = 0.200, kElezDb = 20.0;
constexpr size_t kMaxFrame = vd::kMaxFrame;

// ------------------------------------------------------------------------------------------------ pacchetto
// START ogni kStartEvery pacchetti (e nel primo): allora `si` serve; l'audio e' di 192 byte salvo l'ultimo pacchetto.
inline size_t enc(uint8_t* out, size_t cap, uint8_t seq, const uint8_t* audio, size_t n, const vd::StartInfo* si, bool last, bool relayed) {
  if (n != static_cast<size_t>(kAudioBytes) && !last) return 0;
  const bool start = seq % kStartEvery == 0;
  const size_t len = vd::encVoce(out, cap, kMode, seq, start, last, si, audio, n);
  if (len && relayed) out[2] = static_cast<uint8_t>(out[2] | kRelayedBit);
  return len;
}
struct Frame { bool relayed = false, radioOnly = false; vd::VoceFrame v; uint8_t buf[kMaxFrame]; };
// decodifica: false se non e' un pacchetto della voce standard (altro modo, troncato, bit riservati). `audio` punta dentro f->buf.
inline bool dec(const uint8_t* b, size_t n, Frame* f) {
  if (n < 4 || n > kMaxFrame) return false;
  f->relayed = (b[2] & kRelayedBit) != 0;
  memcpy(f->buf, b, n);
  f->radioOnly = (b[2] & vd::kFlagRadioOnly) != 0;
  f->buf[2] = static_cast<uint8_t>(f->buf[2] & ~(kRelayedBit | vd::kFlagRadioOnly));
  if (!vd::decVoce(f->buf, n, &f->v) && !vd::decVoceLoose(f->buf, n, &f->v)) return false;      // un START con l'intestazione illeggibile si ripete lo stesso (nominativo ignoto)
  return f->v.mode == kMode;
}
// la copia che un ripetitore ritrasmette: stessa lunghezza, RELAYED acceso; 0 se non va ripetuta (non e' voce standard o e' gia' RELAYED)
inline size_t relayCopy(const uint8_t* b, size_t n, uint8_t* out, size_t cap) {
  static thread_local Frame f;
  if (!dec(b, n, &f) || f.relayed || cap < n) return 0;
  memcpy(out, b, n);
  out[2] = static_cast<uint8_t>(out[2] | kRelayedBit);
  return n;
}

// ------------------------------------------------------------------------------------------------ chi ascolta
enum class EvType : uint8_t { Turn, Audio, Dup, End };
struct Event { EvType type = EvType::Turn; uint8_t seq = 0; int len = 0, lost = 0; char call[9] = ""; };   // call vuoto = ignoto
class TurnRx {
 public:
  // Ritorna il numero di eventi scritti in `ev` (al piu' `cap`; ne servono al massimo 4 per pacchetto).
  int feed(const uint8_t* b, size_t n, double t, Event* ev, int cap) {
    Frame f;
    int k = 0;
    if (!dec(b, n, &f)) return 0;
    const vd::VoceFrame& d = f.v;
    if (!closed_ && t - lastT_ > kGapS) { add(ev, cap, &k, EvType::End, 0, 0, lost(), call_); closed_ = true; }
    const bool isNew = closed_ || (d.seq == 0 && seen_[0] && t - lastT_ >= 0.3);
    if (isNew) {
      if (!closed_) add(ev, cap, &k, EvType::End, 0, 0, lost(), call_);
      memset(seen_, 0, sizeof seen_); maxSeq_ = -1; closed_ = false;
      call_[0] = 0;
      if (d.start) snprintf(call_, sizeof call_, "%s", d.si.call);
      add(ev, cap, &k, EvType::Turn, 0, 0, 0, call_);
    }
    if (seen_[d.seq]) { add(ev, cap, &k, EvType::Dup, d.seq, 0, 0, ""); return k; }
    seen_[d.seq] = true; if (d.seq > maxSeq_) maxSeq_ = d.seq; lastT_ = t;
    if (d.start && !call_[0]) { snprintf(call_, sizeof call_, "%s", d.si.call); add(ev, cap, &k, EvType::Turn, 0, 0, 0, call_); }
    add(ev, cap, &k, EvType::Audio, d.seq, static_cast<int>(d.audioLen), 0, "");
    if (d.last) { add(ev, cap, &k, EvType::End, 0, 0, lost(), call_); closed_ = true; }
    return k;
  }
  // Il turno e' finito per silenzio (nessun pacchetto da kGapS) senza il flag di fine: lo si chiude qui, senza aspettare il pacchetto dopo. Ritorna il numero di eventi (0 o 1).
  int idle(double t, Event* ev, int cap) {
    if (closed_ || t - lastT_ <= kGapS || cap < 1) return 0;
    int k = 0;
    add(ev, cap, &k, EvType::End, 0, 0, lost(), call_);
    closed_ = true;
    return k;
  }
  bool open() const { return !closed_; }
  const char* call() const { return call_; }
 private:
  int lost() const { int c = 0; for (int i = 0; i < 256; i++) c += seen_[i]; return (maxSeq_ + 1) - c; }
  static void add(Event* ev, int cap, int* k, EvType ty, uint8_t seq, int len, int lostN, const char* call) {
    if (*k >= cap) return;
    Event& e = ev[(*k)++]; e.type = ty; e.seq = seq; e.len = len; e.lost = lostN; snprintf(e.call, sizeof e.call, "%s", call);
  }
  bool seen_[256] = {};
  bool closed_ = true;
  char call_[9] = "";
  double lastT_ = -1e9;
  int maxSeq_ = -1;
};

// ------------------------------------------------------------------------------------------------ ripetitore ISO
// ritardo prima di ripetere un turno a riposo: 0 con 20 dB o piu' di margine, 200 ms con 0 dB o meno
inline double electionDelayS(double marginDb) {
  const double q = marginDb < 0 ? 0 : marginDb > kElezDb ? kElezDb : marginDb;
  return kElezW * (1.0 - q / kElezDb);
}
struct NodoSeen { char call[10]; long freqHz; double t; };
// nodi sentiti di recente su un canale che si sovrappone al mio, in ordine alfabetico e senza doppioni; ritorna quanti (al piu' `cap`)
inline int conflicts(long myFreqHz, const NodoSeen* seen, int n, double now, char (*out)[10], int cap) {
  int k = 0;
  for (int i = 0; i < n; i++) {
    if (!(now - seen[i].t <= kNodoTtlS) || labs(seen[i].freqHz - myFreqHz) >= kChannelBwHz) continue;
    int j = 0;
    while (j < k && strcmp(out[j], seen[i].call) < 0) j++;
    if (j < k && strcmp(out[j], seen[i].call) == 0) continue;
    if (k >= cap) continue;
    for (int m = k; m > j; m--) memcpy(out[m], out[m - 1], 10);
    snprintf(out[j], 10, "%s", seen[i].call); k++;
  }
  return k;
}
// quando il nodo si identifica col proprio /N: ogni 10 minuti dall'inizio dell'attivita' (o dall'ultima identificazione) e a fine conversazione (30 s senza turni)
// La voce che il nodo scambia con il ponte del reflector (09/12/2026): il nodo manda su la voce che sente in aria (mai le copie RELAYED) e trasmette in aria quella che arriva (gia' RELAYED).
class VoiceUplink {
 public:
  virtual ~VoiceUplink() = default;
  virtual void voiceUp(const uint8_t* f, size_t n) = 0;
  virtual void qualityUp(const uint8_t* r, size_t n) { (void)r; (void)n; }       // il rapporto di ricezione del turno (19 byte, rx_quality.h)
};

class Identification {
 public:
  void setEveryMinutes(int m) { if (m >= 1 && m <= 10) everyS_ = m * 60.0; }                      // identificazione ogni 1-10 minuti di attivita' (di base 10, come la v2: IDINT)
  void turnEnded(double t) { if (!active_) start_ = t; lastTurnEnd_ = t; haveTurn_ = true; active_ = true; }
  bool due(double now) const {
    if (!active_) return false;
    if (now - (lastId_ > start_ ? lastId_ : start_) >= everyS_) return true;
    return haveTurn_ && now - lastTurnEnd_ >= kIdEndQsoS && lastId_ < lastTurnEnd_;
  }
  void done(double now) { lastId_ = now; if (haveTurn_ && now - lastTurnEnd_ >= kIdEndQsoS) active_ = false; }
 private:
  double lastId_ = -1e9, lastTurnEnd_ = 0, start_ = 0, everyS_ = kIdEveryS;
  bool haveTurn_ = false, active_ = false;
};
// chi ha vinto l'ultima volta per ogni nominativo: resta il vincitore per 5 minuti e finche' un altro non lo supera di 3 dB; a meta' turno non si cambia
struct Candidate { char node[10]; double margin; };
class Memory {
 public:
  static constexpr int kMaxCalls = 8, kMaxCand = 8;
  explicit Memory(const char* me) { snprintf(me_, sizeof me_, "%s", me); }
  bool shouldRelay(const char* call, double myMargin, const Candidate* others, int nOthers, double now, bool turnInProgress = false) {
    Win* w = find(call);
    if (w && now - w->t > kWinTtlS) w = nullptr;
    if (turnInProgress && w) return strcmp(w->node, me_) == 0;
    Candidate cand[kMaxCand];
    int n = 0;
    for (int i = 0; i < nOthers && n < kMaxCand - 1; i++) cand[n++] = others[i];
    snprintf(cand[n].node, 10, "%s", me_); cand[n].margin = myMargin; n++;
    int winIdx = -1;
    if (w) for (int i = 0; i < n; i++) if (strcmp(cand[i].node, w->node) == 0) { winIdx = i; break; }
    int win;
    if (winIdx >= 0) {
      int best = -1;
      for (int i = 0; i < n; i++) if (i != winIdx && (best < 0 || cand[i].margin > cand[best].margin)) best = i;
      win = (best < 0 || cand[best].margin <= cand[winIdx].margin + kWinHystDb) ? winIdx : best;
    } else {
      win = 0;
      for (int i = 1; i < n; i++) {
        const int la = static_cast<unsigned char>(cand[i].node[strlen(cand[i].node) - 1]), lb = static_cast<unsigned char>(cand[win].node[strlen(cand[win].node) - 1]);
        if (cand[i].margin > cand[win].margin || (cand[i].margin == cand[win].margin && -la > -lb)) win = i;
      }
    }
    store(call, cand[win].node, now);
    return strcmp(cand[win].node, me_) == 0;
  }
 private:
  struct Win { char call[10]; char node[10]; double t; bool used; };
  Win* find(const char* call) { for (auto& w : w_) if (w.used && strcmp(w.call, call) == 0) return &w; return nullptr; }
  void store(const char* call, const char* node, double now) {
    Win* w = find(call);
    if (!w) { for (auto& x : w_) if (!x.used) { w = &x; break; } if (!w) w = &w_[0]; w->used = true; snprintf(w->call, 10, "%s", call); }
    snprintf(w->node, 10, "%s", node); w->t = now;
  }
  char me_[10];
  Win w_[kMaxCalls] = {};
};

}  // namespace vs
}  // namespace v3
