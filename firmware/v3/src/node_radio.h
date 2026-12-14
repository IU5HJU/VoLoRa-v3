// Le PORTE RADIO del nodo (07/12/2026): collega il guscio (node_shell.h) alla radio vera attraverso quattro interfacce piccole, cosi' tutta la logica si prova sul PC.
//   RadioMode  la radio e' una sola: o ascolta e parla i testi V2 (voce: parametri della voce Standard della v2), o lavora sui dati V3 (Station, gradino di incontro). Il nodo sta in voce e passa ai dati solo
//              dopo un dialogo in voce (SI) o per trasmettere; torna in voce appena finito. La voce ha sempre la precedenza.
//              RIPETITORE (08/12/2026, docs/voce-standard-v3.md): se c'e' una stazione ripetitore (setRepeater), «voce» e' la voce standard V3 (R5, sync V3) invece dei testi V2: il nodo ripete i turni
//              (voice_repeater.h, ruolo Node), i testi viaggiano come frame TESTO 14/12 (due copie) e la radio passa ai dati solo a voce ferma. Con i dati la radio e' sorda alla voce: finestre brevi.
//   V2Tx       trasmette un frame V2 (il testo).
//   NodeData   le sessioni dati dalla/verso la SD (node_data.h).
//   NetLink    Internet e reflector (facoltativo: senza, il nodo e' offline e gli inoltri falliscono).
// Il testo V2 si manda due volte a un secondo di distanza (come la v2); la radio non passa ai dati prima della seconda copia. La radio non cambia modo se la voce e' occupata (un frame V2 in ricezione).
// STUDIO: provata sul PC (tests/test_node_radio.cpp) con due stazioni e un canale simulato; MAI su una scheda e mai in aria con una radio V2.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "node_data.h"
#include "node_shell.h"
#include "node_window.h"
#include "node_v2text.h"
#include "voice_repeater.h"

namespace v3 {
namespace node {

struct RadioMode {
  virtual ~RadioMode() {}
  virtual void toVoice() = 0;               // configura la radio sui parametri V2 e si mette in ascolto
  virtual void toData() = 0;                // configura la radio sul canale dati V3 (gradino di incontro)
  virtual bool voiceBusy() = 0;             // sta arrivando un frame V2 (o il canale e' occupato): non si cambia modo, non si trasmette
};
struct V2Tx { virtual ~V2Tx() {} virtual bool transmit(const uint8_t* f, size_t n) = 0; };      // inizia a trasmettere un frame V2; il chiamante avvisa a fine trasmissione con txDone()
struct NetLink {
  virtual ~NetLink() {}
  virtual bool online() = 0;
  virtual void forward(const char* from, const char* fin, uint16_t id, uint32_t size, uint8_t kind) = 0;      // all'altro nodo via reflector; l'esito si legge con forwardResult()
  virtual Res forwardResult() = 0;
  virtual void notifyDelivered(const char* from, const char* fin) = 0;
};
struct NodeEnv {                              // la SD
  virtual ~NodeEnv() {}
  virtual uint64_t sdFree() = 0;
  virtual uint64_t archiveTotal() = 0;
  virtual void removeObject(uint16_t id) = 0;
  virtual void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) { (void)id; (void)from; (void)fin; (void)size; (void)kind; (void)inbound; (void)radioOnly; }
};

class NodeRadio : public Ports {
 public:
  NodeRadio(const char* ownCall, RadioMode* mode, V2Tx* tx, NodeData* data, Fs* fs, NodeEnv* env, NetLink* net)
      : mode_(mode), tx_(tx), data_(data), fs_(fs), env_(env), net_(net) { std::snprintf(call_, sizeof(call_), "%.12s", ownCall); sink_.o = this; }
  void bind(Shell* sh) { shell_ = sh; }
  // Ripetitore della voce standard V3: la stazione (ruolo Node) ascolta e ritrasmette sulla radio in voce; i TESTO 14/12 che non sono voce arrivano qui. nullptr = come prima (testi V2).
  void setRepeater(vs::Repeater* st) { rep_ = st; if (rep_) rep_->setSink(&sink_); }
  bool repeaterOn() const { return rep_ != nullptr; }
  // FINESTRA DATI PERIODICA (14/12/2026, Road9): a voce libera il nodo passa ai dati (R10) per `lenS` secondi ogni `everyS`, manda un BEACON con la finestra (ora UTC + winIn/winLen) e ascolta
  // chiunque lo chiami, senza che il nodo abbia prima detto SI in voce: serve a chi e' lontano e non raggiunge il nodo a R5 ma a R10 si'. everyS = 0 la spegne. Se una sessione comincia, resta aperta
  // fino alla fine (al massimo kWinSessMaxS). `ts` e' la fonte dell'ora per il BEACON (senza ora il BEACON non esce, la finestra si apre lo stesso).
  void setDataWindow(double everyS, double lenS, vs::TimeSource* ts) { win_.configure(everyS, lenS); winTime_ = ts; }
  uint32_t windowsOpened() const { return winOpened_; }
  uint32_t windowBeacons() const { return winBeacons_; }
  bool windowOpenNow() const { return winActive_; }

  // ----- dalla radio -----
  // Un frame sentito in modo VOCE (V2): se e' un testo va al guscio; qualunque pacchetto con un nominativo vale come «sentito» (rubrica del nodo).
  void onV2Frame(const uint8_t* f, size_t n, double now) {
    lastFrameAt_ = now;
    lcr::Packet p;
    if (!lcr::decodePacket(f, n, p)) return;
    if (p.hasCallsign() && shell_) shell_->onHeard(p.callsign, now);
    v2text::Rx rx;
    if (p.mode != lcr::kModeText || !v2text::decode(f, n, &rx) || rx.beacon) return;
    if (!dedupe_.isNew(rx.from, rx.session)) return;                       // la seconda copia
    if (shell_) shell_->onText(rx.text, now);
  }
  void txDone(double now) { txBusy_ = false; if (copiesLeft_ > 0) copyAt_ = now + v2text::kCopyGapMs / 1000.0; }

  // ----- il giro: cambio di modo, seconda copia del testo, sessioni dati -----
  void service(double now) {
    lastNow_ = now;
    if (rep_ && curMode_ == Mode::Voice) rep_->loop(now);                                       // la stazione legge la radio (porta) e ripete; con i dati la radio e' sorda
    if (copiesLeft_ > 0 && !txBusy_ && now >= copyAt_ && !mode_->voiceBusy() && curMode_ == Mode::Voice && !repActive(now)) {      // la seconda copia aspetta che il ripetitore sia libero
      if (tx_->transmit(wire_, wireLen_)) { copiesLeft_--; txBusy_ = true; }
    }
    windowService(now);
    if (curMode_ == Mode::Voice && copiesLeft_ == 0 && !txBusy_ && wantData_ && !mode_->voiceBusy() && !repActive(now)) { curMode_ = Mode::Data; mode_->toData(); }
    if (curMode_ == Mode::Data && !wantData_ && !sending_) {
      if (leaveWaitFrom_ < 0) leaveWaitFrom_ = now;
      if (data_->txPending(now) && now - leaveWaitFrom_ < kLeaveGraceS) return;       // la conferma finale all'ultimo oggetto deve uscire prima di lasciare i dati (al massimo kLeaveGraceS)
      leaveWaitFrom_ = -1;
      data_->stop(); curMode_ = Mode::Voice; mode_->toVoice();
    } else leaveWaitFrom_ = -1;
    if (curMode_ == Mode::Data) {
      if (!sessStarted_ && data_->receiving() && shell_) { shell_->onSessionStarted(); sessStarted_ = true; }     // da qui l'attesa dei 2 minuti non taglia piu' la sessione
      { char hc[13]; while (data_->takeHeard(hc, sizeof(hc))) if (shell_) shell_->onHeard(hc, now); }      // chi si sente in Dati vale come «sentito» (annuncio al reflector)
      NodeData::Rx rx;
      if (data_->poll(&rx)) {
        kind_[kindNext_ % kKinds] = {rx.id, rx.kind}; kindNext_++;
        data_->taken();
        wantData_ = false; sessStarted_ = false; winActive_ = false; win_.close();
        if (shell_) shell_->onObjectReceived(rx.from, rx.fin, rx.size, rx.kind, rx.id, now, false, rx.radioOnly);
      }
    }
  }
  bool inDataMode() const { return curMode_ == Mode::Data; }

  // ----- Ports -----
  bool voiceBusy() override { return mode_->voiceBusy() || curMode_ != Mode::Voice || copiesLeft_ > 0 || txBusy_ || repActive(lastNow_); }
  bool sendText(const char* t) override {
    if (curMode_ != Mode::Voice || copiesLeft_ > 0 || txBusy_ || mode_->voiceBusy() || repActive(lastNow_)) return false;
    session_ = static_cast<uint16_t>(session_ * 25173u + 13849u); if (!session_) session_ = 1;
    wireLen_ = rep_ ? mesh::encTesto(wire_, sizeof(wire_), call_, repPos_, static_cast<uint8_t>(session_ & 0xFF), t, std::strlen(t)) : v2text::encode(call_, t, session_, wire_, sizeof(wire_));
    if (!wireLen_) return true;                                           // testo non ammesso dalla v2: lo si butta (non resta in coda a bloccare)
    if (!tx_->transmit(wire_, wireLen_)) return false;
    copiesLeft_ = 1; txBusy_ = true;                                      // la seconda copia a un secondo dalla fine della prima
    return true;
  }
  bool online() override { return net_ && net_->online(); }
  uint64_t sdFree() override { return env_->sdFree(); }
  uint64_t archiveTotal() override { return env_->archiveTotal(); }
  void removeObject(uint16_t id) override { env_->removeObject(id); }
  void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) override { env_->objectInfo(id, from, fin, size, kind, inbound, radioOnly); }
  void dataListen(const char* peer) override { winActive_ = false; win_.close(); data_->listen(peer); wantData_ = true; sessStarted_ = false; }      // il dialogo del guscio (SI in voce) prende il posto della finestra
  void dataStop() override { wantData_ = false; if (curMode_ == Mode::Voice) data_->stop(); }
  void sendObject(uint16_t id, const char* to) override {
    sendFail_ = false; sending_ = true; sendId_ = id;
    std::snprintf(sendTo_, sizeof(sendTo_), "%s", to);
    if (onEvent) onEvent(to[0] ? "Invio alla destinataria" : "CQ trasmesso");
    wantData_ = true;
    startSendPending_ = true;
  }
  void noticeR10(bool on) override { if (on) { data_->skipTexts(); wantData_ = true; } else if (!sending_) wantData_ = false; }
  bool noticeR10Ready() override { return curMode_ == Mode::Data; }
  bool sendTextR10(const char* t) override {
    if (curMode_ != Mode::Data || data_->textBusy()) return false;
    uint8_t f[200]; const size_t n = mesh::encTesto(f, sizeof(f), call_, repPos_, static_cast<uint8_t>(++noticeIdent_), t, std::strlen(t));
    return n && data_->sendText(f, n, lastNow_);
  }
  int cqRetryTargets(char (*out)[13]) override { return data_->retryTargets(out); }
  bool takeTextR10(char* out, size_t cap) override { return curMode_ == Mode::Data && data_->takeText(out, cap); }
  void abortSend() override { data_->abortSend(); sending_ = false; startSendPending_ = false; wantData_ = false; }
  bool sendPeerKnown() override { return !startSendPending_ && data_->peerKnown(); }
  Res sendResult() override {
    if (!sending_) return Res::Fail;
    if (startSendPending_) {
      if (curMode_ != Mode::Data) return Res::Pending;                    // si aspetta che la radio sia passata ai dati
      uint8_t kind = 2;
      for (int i = 0; i < kKinds; i++) if (kind_[i].id == sendId_ && kind_[i].used) kind = kind_[i].kind;
      session_ = static_cast<uint16_t>(session_ * 25173u + 13849u); if (!session_) session_ = 1;
      if (!data_->send(sendId_, static_cast<uint32_t>(fs_->size(sendId_)), kind, sendTo_, session_)) { sending_ = false; wantData_ = false; return Res::Fail; }
      startSendPending_ = false;
    }
    const Res r = data_->result();
    if (r != Res::Pending) { sending_ = false; wantData_ = false; }
    return r;
  }
  void forward(const char* from, const char* fin, uint16_t id, uint32_t size, bool viaNet) override {
    fwd_ = Res::Pending;
    if (onEvent) onEvent(viaNet ? "Inoltro via Internet" : "Inoltro via radio");
    if (!viaNet || !net_ || !net_->online()) { fwd_ = Res::Fail; return; }  // l'inoltro per radio fra nodi non c'e' ancora: fallisce, il tentativo e' in calendario
    uint8_t kind = 2;
    for (int i = 0; i < kKinds; i++) if (kind_[i].used && kind_[i].id == id) kind = kind_[i].kind;
    net_->forward(from, fin, id, size, kind);
  }
  Res forwardResult() override { if (fwd_ == Res::Pending && net_) { const Res r = net_->forwardResult(); if (r != Res::Pending) fwd_ = r; } return fwd_; }
  void notifyDelivered(const char* from, const char* fin) override { if (onEvent) { char e[24]; std::snprintf(e, sizeof(e), "Consegnato a %.8s", fin); onEvent(e); } if (net_) net_->notifyDelivered(from, fin); }
  // posizione del nodo per i TESTO V3 (locatore o GPS, sempre presente)
  void setRepeaterPosition(const uint8_t* pos7) { memcpy(repPos_, pos7, 7); }
  void (*onEvent)(const char*) = nullptr;                                 // per l'OLED: l'ultimo evento (consegna, inoltro, invio)

 private:
  // La finestra periodica: apre (a voce libera e nodo fermo), manda il BEACON, chiude. Non tocca mai una sessione cominciata, ne' un invio o un dialogo del guscio (wantData_ gia' vero).
  void windowService(double now) {
    if (!winActive_) {
      if (win_.shouldOpen(now) && curMode_ == Mode::Voice && !wantData_ && !sending_ && copiesLeft_ == 0 && !txBusy_ && !mode_->voiceBusy() && !repActive(now)) {
        win_.open(now); winActive_ = true; winBeaconDone_ = false; winOpened_++;
        data_->listen(""); wantData_ = true; sessStarted_ = false;
      }
      return;
    }
    if (curMode_ == Mode::Data && !winBeaconDone_ && !data_->textBusy()) {
      winBeaconDone_ = true;
      uint64_t u = 0; uint16_t sg = 0; uint8_t hp = 0; uint8_t f[18];
      if (winTime_ && winTime_->timeNow(&u, &sg, &hp)) {
        const double left = win_.left(now);
        const size_t n = mesh::encBeaconWindow(f, sizeof(f), call_, u, sg, hp, 0, static_cast<uint8_t>(left < 1 ? 1 : left > 250 ? 250 : left));
        if (n && data_->sendFrameOnce(f, n, now)) winBeacons_++;
      }
    }
    if (win_.shouldClose(now) && !sessStarted_ && !data_->receiving()) { winActive_ = false; win_.close(); wantData_ = false; return; }
    if (win_.elapsed(now) >= win_.lenS() + kWinSessMaxS) { winActive_ = false; win_.close(); wantData_ = false; }                 // sessione cominciata e mai finita: si lascia
  }
  // un turno di voce in corso o un pacchetto da ripetere: la radio resta sulla voce
  bool repActive(double now) const { return rep_ && rep_->voiceActive(now); }
  struct Sink : vs::FrameSink {
    NodeRadio* o = nullptr;
    void onOtherFrame(const uint8_t* f, size_t n, double, double, double now) override { o->onTesto(f, n, now); }
  };
  void onTesto(const uint8_t* f, size_t n, double now) {                  // un TESTO 14/12 sentito sul canale della voce: come il testo V2
    mesh::Testo t;
    if (!mesh::decodeTesto(f, n, &t) || !shell_) return;
    shell_->onHeard(t.call, now);
    if (!dedupe_.isNew(t.call, t.ident)) return;                          // la seconda copia
    shell_->onText(t.text, now);
  }
  enum class Mode : uint8_t { Voice, Data };
  static constexpr int kKinds = 16;
  struct KindRec { uint16_t id = 0; uint8_t kind = 2; bool used = true; KindRec() : used(false) {} KindRec(uint16_t i, uint8_t k) : id(i), kind(k), used(true) {} };
  char call_[13];
  RadioMode* mode_; V2Tx* tx_; NodeData* data_; Fs* fs_; NodeEnv* env_; NetLink* net_;
  Shell* shell_ = nullptr;
  Mode curMode_ = Mode::Voice;
  bool sessStarted_ = false;
  bool wantData_ = false, txBusy_ = false, sending_ = false, startSendPending_ = false, sendFail_ = false;
  int copiesLeft_ = 0;
  double copyAt_ = 0, lastFrameAt_ = 0, leaveWaitFrom_ = -1; uint8_t noticeIdent_ = 0;
  static constexpr double kLeaveGraceS = 3.0;      // quanto si aspetta, al massimo, che la stazione finisca di trasmettere prima di tornare alla voce
  uint8_t wire_[128] = {0}; size_t wireLen_ = 0;
  uint16_t session_ = 0x5A31, sendId_ = 0;
  char sendTo_[13] = "";
  Res fwd_ = Res::Fail;
  KindRec kind_[kKinds]; int kindNext_ = 0;
  v2text::Dedupe dedupe_;
  vs::Repeater* rep_ = nullptr;
  Sink sink_;
  uint8_t repPos_[7] = {0, 'J', 'N', '5', '3', 'a', 'a'};
  double lastNow_ = 0;
  nodewin::Scheduler win_; vs::TimeSource* winTime_ = nullptr; bool winActive_ = false, winBeaconDone_ = false; uint32_t winOpened_ = 0, winBeacons_ = 0;
  static constexpr double kWinSessMaxS = 120.0;
};

}  // namespace node
}  // namespace v3
