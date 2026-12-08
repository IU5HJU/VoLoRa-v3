// Stazione della voce standard V3 (08/12/2026, docs/voce-standard-v3.md): il guscio logico attorno a voice_std.h, per il MOBILE (PTT, pacchetti da 12 frame, ricezione dei turni) e per il NODO (ripetitore:
// elezione per ritardo di qualita', un ripetitore per turno, controllo dei conflitti di frequenza, identificazione). Senza Arduino e senza memoria dinamica: la radio e' una porta (RadioPort), il codec e
// il microfono stanno fuori (il mobile consegna frame Codec2 gia' codificati da 16 byte e riceve pacchetti da 12 frame da decodificare). **Il nodo-ripetitore non ha bisogno ne' di Codec2 ne' dell'audio**:
// ritrasmette i pacchetti cosi' come sono, quindi la RAM della voce V2 (circa 168 kB) per il nodo non serve.
// Si prova sul PC (tests/test_voice_std_station.cpp, con un mezzo radio simulato). STUDIO: mai provata su una scheda.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "mesh_group.h"
#include "voice_std.h"

namespace v3 {
namespace vs {

constexpr int kFrameBytes = 16;                       // un frame Codec2 3200 da 40 ms (due blocchi da 8 byte)
constexpr int kFramesPerPacket = 12;
constexpr double kRelayOwnerDelayS = 0.020;           // il ripetitore del turno ritrasmette subito dopo aver sentito il pacchetto
constexpr double kRelayCadRetryS = 0.100;             // oltre, se il canale e' ancora occupato il pacchetto non si ripete
constexpr double kHearAgainS = 0.050;                 // chi sente un RELAYED mentre aspetta rinuncia a ripetere il turno
constexpr double kLastGuardS = 0.36;                  // un pacchetto uscito da meno di cosi' ha ancora la copia del ripetitore in aria (0,156 + 0,02 + 0,156 s): l'ultimo pacchetto aspetta la cadenza
constexpr int kRxQueue = 4;
constexpr int kMaxSeen = 16;

class RadioPort {
 public:
  virtual ~RadioPort() = default;
  virtual bool send(const uint8_t* f, size_t n) = 0;                                  // trasmette (di solito bloccante)
  virtual size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) = 0;       // un frame ricevuto, 0 se non ce ne sono
  virtual bool busy() = 0;                                                            // CAD: canale occupato
};

// I frame V3 che non sono pacchetti della voce standard (per esempio i TESTO 14/12) vanno a chi li vuole.
class FrameSink {
 public:
  virtual ~FrameSink() = default;
  virtual void onOtherFrame(const uint8_t* f, size_t n, double rssi, double snr, double now) = 0;
};

struct RxPacket { uint8_t data[kAudioBytes]; int n = 0; bool first = false; int lostBefore = 0; };

class Station {
 public:
  enum class Role : uint8_t { Mobile, Node };

  void begin(Role role, const char* call, const uint8_t* pos7, RadioPort* radio, long freqHz) {
    role_ = role; radio_ = radio; freqHz_ = freqHz;
    snprintf(call_, sizeof call_, "%s", call); memcpy(pos_, pos7, 7);
  }
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); }
  void setSink(FrameSink* s) { sink_ = s; }
  Role role() const { return role_; }

  // ------------------------------------------------------------------ mobile: trasmissione
  // PTT premuto: si parte solo se non si sta gia' parlando, se non si sente un altro turno e se il canale e' libero (CAD).
  bool pttStart(double now) {
    if (role_ != Role::Mobile || talking_ || lastPending_ || rxOpen(now) || radio_->busy()) return false;
    talking_ = true; limitHit_ = false; seq_ = 0; nFrames_ = 0; packets_ = 0;
    return true;
  }
  // Un frame Codec2 da 16 byte dal microfono. Ogni 12 frame esce un pacchetto. A 62 pacchetti (30 s) il turno si chiude da solo.
  void micFrame(const uint8_t* enc16, double now) {
    if (!talking_) return;
    memcpy(frames_ + nFrames_ * kFrameBytes, enc16, kFrameBytes);
    if (++nFrames_ == kFramesPerPacket) {
      const bool lastOne = packets_ + 1 >= kTurnMaxPackets;
      sendPacket(kFramesPerPacket * kFrameBytes, lastOne, now);
      nFrames_ = 0;
      if (lastOne) { talking_ = false; limitHit_ = true; }
    }
  }
  // PTT rilasciato: il resto va in un ultimo pacchetto piu' corto (flag di fine), senza riempire con silenzio.
  // Se l'ultimo pacchetto e' uscito da poco, la copia del ripetitore e' ancora in aria e quello corto la coprirebbe (il ripetitore non sente mentre trasmette): si aspetta la cadenza di 0,48 s.
  void pttEnd(double now) {
    if (!talking_) return;
    talking_ = false;
    lastLen_ = static_cast<size_t>(nFrames_) * kFrameBytes;
    nFrames_ = 0;
    if (packets_ > 0 && now - lastTxT_ < kLastGuardS) { lastPending_ = true; lastDue_ = lastTxT_ + kPacketS; return; }
    sendPacket(lastLen_, true, now);
  }
  bool finishing() const { return lastPending_; }
  bool talking() const { return talking_; }
  bool turnLimitHit() const { return limitHit_; }
  uint32_t txPackets() const { return txPackets_; }

  // ------------------------------------------------------------------ ricezione (mobile e nodo) e ripetitore (nodo)
  // Un giro del ciclo principale.
  void loop(double now) {
    uint8_t buf[kMaxFrame]; double rssi = 0, snr = 0;
    for (int guard = 0; guard < 4; guard++) {
      const size_t n = radio_->poll(buf, sizeof buf, &rssi, &snr);
      if (!n) break;
      onFrame(buf, n, rssi, snr, now);
    }
    if (lastPending_ && now >= lastDue_) { lastPending_ = false; sendPacket(lastLen_, true, now); }
    if (role_ == Role::Node) {
      firePending(now);
      identify(now);
    }
  }
  // c'e' un turno in corso (si e' sentito un pacchetto negli ultimi 1,5 s): la voce ha la precedenza su tutto il resto
  bool rxOpen(double now) const { return rx_.open() && now - lastRxT_ <= kGapS; }
  bool voiceActive(double now) const { return talking_ || lastPending_ || rxOpen(now) || pendingValid_; }
  bool popAudio(RxPacket* p) { if (qn_ == 0) return false; *p = q_[qh_]; qh_ = (qh_ + 1) % kRxQueue; qn_--; return true; }
  const char* rxCall() const { return rx_.call(); }
  double lastRssi() const { return lastRssi_; }
  double lastSnr() const { return lastSnr_; }
  uint32_t rxPackets() const { return rxPackets_; }
  uint32_t dupPackets() const { return dupPackets_; }
  uint32_t lostPackets() const { return lostPackets_; }

  // ------------------------------------------------------------------ nodo: conflitti, identificazione
  // Un frame NODO sentito sul canale di incontro: nominativo e frequenza di lavoro dell'altro nodo.
  void nodeSeen(const char* call, long freqHz, double now) {
    for (int i = 0; i < nSeen_; i++) if (strcmp(seen_[i].call, call) == 0) { seen_[i].freqHz = freqHz; seen_[i].t = now; return; }
    if (nSeen_ >= kMaxSeen) { for (int i = 1; i < nSeen_; i++) seen_[i - 1] = seen_[i]; nSeen_--; }
    snprintf(seen_[nSeen_].call, 10, "%s", call); seen_[nSeen_].freqHz = freqHz; seen_[nSeen_].t = now; nSeen_++;
  }
  // quanti nodi sentiti di recente stanno su un canale che si sovrappone al mio (se > 0 il nodo non ripete: lo si segnala al sysop)
  int conflicts(double now, char (*names)[10] = nullptr, int cap = 0) const {
    char tmp[kMaxSeen][10];
    return vs::conflicts(freqHz_, seen_, nSeen_, now, names ? names : tmp, names ? cap : kMaxSeen);
  }
  uint32_t relayedPackets() const { return relayed_; }
  uint32_t identifications() const { return idCount_; }
  bool relaySilent() const { return silent_; }
  bool relayOwner() const { return owner_; }

 private:
  struct Pending { uint8_t b[kMaxFrame]; size_t n = 0; double due = 0, firstTry = 0; bool election = false; };

  void sendPacket(size_t audioLen, bool last, double now) {
    lastTxT_ = now;
    const bool start = seq_ % kStartEvery == 0;
    vd::StartInfo si; snprintf(si.call, sizeof si.call, "%.8s", call_); memcpy(si.pos, pos_, 7);
    si.rssi = static_cast<int8_t>(lastRssi_ < -128 ? -128 : lastRssi_ > 127 ? 127 : lastRssi_); si.snr = static_cast<int8_t>(lastSnr_ < -128 ? -128 : lastSnr_ > 127 ? 127 : lastSnr_);
    si.lossPct = lastLossPct_; si.heard = lastHeard_;
    uint8_t f[kMaxFrame];
    const size_t len = enc(f, sizeof f, seq_, frames_, audioLen, start ? &si : nullptr, last, false);
    if (!len) return;
    radio_->send(f, len);
    seq_++; packets_++; txPackets_++;
  }

  void onFrame(const uint8_t* b, size_t n, double rssi, double snr, double now) {
    Frame fr;
    if (!dec(b, n, &fr)) { if (sink_) sink_->onOtherFrame(b, n, rssi, snr, now); return; }      // non e' voce standard (per esempio un TESTO): a chi lo vuole
    lastRssi_ = rssi; lastSnr_ = snr;
    Event ev[4];
    const int k = rx_.feed(b, n, now, ev, 4);
    bool dup = false;
    for (int i = 0; i < k; i++) {
      switch (ev[i].type) {
        case EvType::Turn:
          lastSeq_ = -1; turnAudio_ = 0; silent_ = false; owner_ = false; pendingValid_ = false; break;
        case EvType::Audio: pushAudio(fr, now); break;
        case EvType::Dup: dup = true; dupPackets_++; break;
        case EvType::End:
          lastHeard_ = static_cast<uint8_t>(turnAudio_ > 255 ? 255 : turnAudio_);
          lastLossPct_ = static_cast<uint8_t>(ev[i].lost + turnAudio_ ? (100 * ev[i].lost) / (ev[i].lost + turnAudio_) : 0);
          lostPackets_ += static_cast<uint32_t>(ev[i].lost);
          if (role_ == Role::Node && (owner_ || relayed_ > relayedAtTurnStart_)) idn_.turnEnded(now);
          owner_ = false; silent_ = false; pendingValid_ = false;
          break;
      }
    }
    if (k > 0 && ev[0].type == EvType::Turn) relayedAtTurnStart_ = relayed_;
    if (role_ == Role::Node && !dup) nodeRelay(fr, b, n, rssi, now);
    lastRxT_ = now;
  }
  void pushAudio(const Frame& fr, double now) {
    (void)now;
    rxPackets_++; turnAudio_++;
    const int seq = fr.v.seq;
    if (seq <= lastSeq_) return;                                   // arrivata in ritardo (la copia ripetuta dopo il pacchetto seguente): troppo tardi per ascoltarla
    if (qn_ == kRxQueue) return;
    RxPacket& p = q_[(qh_ + qn_) % kRxQueue]; qn_++;
    p.n = static_cast<int>(fr.v.audioLen > kAudioBytes ? kAudioBytes : fr.v.audioLen);
    memcpy(p.data, fr.v.audio, static_cast<size_t>(p.n));
    p.first = lastSeq_ < 0; p.lostBefore = lastSeq_ < 0 ? 0 : seq - lastSeq_ - 1;
    lastSeq_ = seq;
  }

  // Ripetitore: elezione per ritardo di qualita' al primo pacchetto sentito, poi tutto il turno; un RELAYED sentito durante l'attesa (o prima) fa tacere per il resto del turno.
  void nodeRelay(const Frame& fr, const uint8_t* b, size_t n, double rssi, double now) {
    if (fr.relayed) {                                              // un altro nodo ripete questo turno
      if (!owner_) { silent_ = true; pendingValid_ = false; }
      return;
    }
    if (silent_ || conflicts(now) > 0) return;
    if (pendingValid_) return;                                     // un pacchetto alla volta
    const double margin = rssi - sensitivityDbm(5);
    pending_.n = relayCopy(b, n, pending_.b, sizeof pending_.b);
    if (!pending_.n) return;
    pending_.election = !owner_;
    pending_.due = now + (owner_ ? kRelayOwnerDelayS : electionDelayS(margin));
    pending_.firstTry = pending_.due;
    pendingValid_ = true;
  }
  void firePending(double now) {
    if (!pendingValid_ || now < pending_.due) return;
    if (radio_->busy()) {                                          // qualcuno sta trasmettendo: chi aspettava l'elezione rinuncia, chi e' il ripetitore riprova per poco
      if (pending_.election) { silent_ = true; pendingValid_ = false; }
      else if (now - pending_.firstTry > kRelayCadRetryS) pendingValid_ = false;
      else pending_.due = now + 0.01;
      return;
    }
    radio_->send(pending_.b, pending_.n);
    relayed_++; owner_ = true; pendingValid_ = false;
  }
  // identificazione col nominativo /N: dopo un turno ripetuto, a fine conversazione (30 s) e ogni 10 minuti di attivita', solo a canale libero
  void identify(double now) {
    if (!idn_.due(now) || voiceActive(now) || radio_->busy()) return;
    uint8_t f[200];
    const size_t len = mesh::encTesto(f, sizeof f, call_, pos_, static_cast<uint8_t>(idCount_ & 0xFF), "NODO", 4);
    if (!len) return;
    radio_->send(f, len);
    idn_.done(now); idCount_++;
  }

  Role role_ = Role::Mobile;
  RadioPort* radio_ = nullptr;
  FrameSink* sink_ = nullptr;
  long freqHz_ = 0;
  char call_[10] = "";
  uint8_t pos_[7] = {0};
  // trasmissione
  bool talking_ = false, limitHit_ = false;
  uint8_t seq_ = 0;
  int nFrames_ = 0, packets_ = 0;
  uint8_t frames_[kFramesPerPacket * kFrameBytes];
  uint32_t txPackets_ = 0;
  bool lastPending_ = false;
  double lastTxT_ = -1e9, lastDue_ = 0;
  size_t lastLen_ = 0;
  // ricezione
  TurnRx rx_;
  double lastRxT_ = -1e9, lastRssi_ = 0, lastSnr_ = 0;
  int lastSeq_ = -1, turnAudio_ = 0;
  uint8_t lastLossPct_ = 0, lastHeard_ = 0;
  RxPacket q_[kRxQueue];
  int qh_ = 0, qn_ = 0;
  uint32_t rxPackets_ = 0, dupPackets_ = 0, lostPackets_ = 0;
  // nodo
  Pending pending_;
  bool pendingValid_ = false, silent_ = false, owner_ = false;
  uint32_t relayed_ = 0, relayedAtTurnStart_ = 0, idCount_ = 0;
  NodoSeen seen_[kMaxSeen];
  int nSeen_ = 0;
  Identification idn_;
};

}  // namespace vs
}  // namespace v3
