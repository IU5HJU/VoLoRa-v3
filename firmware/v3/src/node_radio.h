// Le PORTE RADIO del nodo (07/12/2026): collega il guscio (node_shell.h) alla radio vera attraverso quattro interfacce piccole, cosi' tutta la logica si prova sul PC.
//   RadioMode  la radio e' una sola: o ascolta e parla i testi V2 (voce: parametri della voce Standard della v2), o lavora sui dati V3 (Station, gradino di incontro). Il nodo sta in voce e passa ai dati solo
//              dopo un dialogo in voce (SI) o per trasmettere; torna in voce appena finito. La voce ha sempre la precedenza.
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
#include "node_v2text.h"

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
};

class NodeRadio : public Ports {
 public:
  NodeRadio(const char* ownCall, RadioMode* mode, V2Tx* tx, NodeData* data, Fs* fs, NodeEnv* env, NetLink* net)
      : mode_(mode), tx_(tx), data_(data), fs_(fs), env_(env), net_(net) { std::snprintf(call_, sizeof(call_), "%.12s", ownCall); }
  void bind(Shell* sh) { shell_ = sh; }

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
    if (copiesLeft_ > 0 && !txBusy_ && now >= copyAt_ && !mode_->voiceBusy() && curMode_ == Mode::Voice) {
      if (tx_->transmit(wire_, wireLen_)) { copiesLeft_--; txBusy_ = true; }
    }
    if (curMode_ == Mode::Voice && copiesLeft_ == 0 && !txBusy_ && wantData_ && !mode_->voiceBusy()) { curMode_ = Mode::Data; mode_->toData(); }
    if (curMode_ == Mode::Data && !wantData_ && !sending_) { data_->stop(); curMode_ = Mode::Voice; mode_->toVoice(); }
    if (curMode_ == Mode::Data) {
      if (!sessStarted_ && data_->receiving() && shell_) { shell_->onSessionStarted(); sessStarted_ = true; }     // da qui l'attesa dei 2 minuti non taglia piu' la sessione
      NodeData::Rx rx;
      if (data_->poll(&rx)) {
        kind_[kindNext_ % kKinds] = {rx.id, rx.kind}; kindNext_++;
        data_->taken();
        wantData_ = false; sessStarted_ = false;
        if (shell_) shell_->onObjectReceived(rx.from, rx.fin, rx.size, rx.kind, rx.id, now, false, rx.radioOnly);
      }
    }
  }
  bool inDataMode() const { return curMode_ == Mode::Data; }

  // ----- Ports -----
  bool voiceBusy() override { return mode_->voiceBusy() || curMode_ != Mode::Voice || copiesLeft_ > 0 || txBusy_; }
  bool sendText(const char* t) override {
    if (curMode_ != Mode::Voice || copiesLeft_ > 0 || txBusy_ || mode_->voiceBusy()) return false;
    session_ = static_cast<uint16_t>(session_ * 25173u + 13849u); if (!session_) session_ = 1;
    wireLen_ = v2text::encode(call_, t, session_, wire_, sizeof(wire_));
    if (!wireLen_) return true;                                           // testo non ammesso dalla v2: lo si butta (non resta in coda a bloccare)
    if (!tx_->transmit(wire_, wireLen_)) return false;
    copiesLeft_ = 1; txBusy_ = true;                                      // la seconda copia a un secondo dalla fine della prima
    return true;
  }
  bool online() override { return net_ && net_->online(); }
  uint64_t sdFree() override { return env_->sdFree(); }
  uint64_t archiveTotal() override { return env_->archiveTotal(); }
  void removeObject(uint16_t id) override { env_->removeObject(id); }
  void dataListen(const char* peer) override { data_->listen(peer); wantData_ = true; sessStarted_ = false; }
  void dataStop() override { wantData_ = false; if (curMode_ == Mode::Voice) data_->stop(); }
  void sendObject(uint16_t id, const char* to) override {
    sendFail_ = false; sending_ = true; sendId_ = id;
    std::snprintf(sendTo_, sizeof(sendTo_), "%s", to);
    if (onEvent) onEvent(to[0] ? "Invio alla destinataria" : "CQ trasmesso");
    wantData_ = true;
    startSendPending_ = true;
  }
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
  void (*onEvent)(const char*) = nullptr;                                 // per l'OLED: l'ultimo evento (consegna, inoltro, invio)

 private:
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
  double copyAt_ = 0, lastFrameAt_ = 0;
  uint8_t wire_[128] = {0}; size_t wireLen_ = 0;
  uint16_t session_ = 0x5A31, sendId_ = 0;
  char sendTo_[13] = "";
  Res fwd_ = Res::Fail;
  KindRec kind_[kKinds]; int kindNext_ = 0;
  v2text::Dedupe dedupe_;
};

}  // namespace node
}  // namespace v3
