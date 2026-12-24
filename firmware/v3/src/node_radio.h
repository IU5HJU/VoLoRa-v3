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

#include "mesh_group.h"
#include "node_data.h"
#include "node_list.h"
#include "node_rest.h"
#include "node_shell.h"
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
  virtual const nodes::List* nodesPtr() { return nullptr; }        // la lista dei nodi collegati al reflector (25/12/2026), se completa; nullptr = non la conosce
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
  ~NodeRadio() override { delete rest_; }
  void bind(Shell* sh) { shell_ = sh; }
  // Ripetitore della voce standard V3: la stazione (ruolo Node) ascolta e ritrasmette sulla radio in voce; i TESTO 14/12 che non sono voce arrivano qui. nullptr = come prima (testi V2).
  void setRepeater(vs::Repeater* st) { rep_ = st; if (rep_) rep_->setSink(&sink_); }
  bool repeaterOn() const { return rep_ != nullptr; }

  // ----- il nodo a due stati (docs/hello-r10-nodo-v3.md §3, §17): a riposo la radio sta a R10 (modo Dati), la sveglia HELLO R10 «voce» la porta a R5 (modo Voce) per la tenuta, poi BEACON a R5 e di nuovo R10 -----
  // Senza enableRest() il nodo e' come prima: a riposo in voce, ai dati a richiesta. Con la voce a R5 i dati aspettano (la voce vince); quando il nodo torna a R10 riprendono.
  void enableRest() {
    if (rest_) return;
    restSink_.o = this; rest_ = new RestMachine(&restSink_);
    curMode_ = Mode::Data; mode_->toData(); lastWake_ = data_->wakeCount();
  }
  RestMachine* rest() { return rest_; }
  void noteVoice(double now) { if (rest_) rest_->onVoiceFrame(now); }        // un pacchetto di voce sentito o ripetuto (di norma lo capisce da sola il ripetitore con voiceActive)
  void (*onBeaconRest)() = nullptr;                                          // «sono a R10» per le mobili in Dati (frame con la finestra dati, lo fa chi ha l'ora)
  void (*onRestLog)(const char*) = nullptr;                                  // righe di misura M3, M6 (diario)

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
  void txDone(double now) { txBusy_ = false; if (copiesLeft_ > 0) copyAt_ = now + v2text::kCopyGapMs / 1000.0; restApplyPending(); }

  // ----- il giro: cambio di modo, seconda copia del testo, sessioni dati -----
  void service(double now) {
    lastNow_ = now;
    if (rest_) serviceRest(now);
    {   // BEACON di posizione di una mobile sentito a R10 (18/12/2026): va al guscio che lo tiene; riga di diario con chi, dove, come
      img::PosHeard ph;
      while (data_->takePosition(&ph)) {
        if (shell_) shell_->onMobilePosition(ph.call, ph.pos, ph.rssi, ph.snr, ph.rung, now);
        if (onRestLog) {
          Position ps; char l[120];
          if (positionFromBlock(ph.pos, ps) && ps.valid) std::snprintf(l, sizeof l, "[posizione] %s %.5f,%.5f R%d RSSI %.0f dBm SNR %.1f dB", ph.call, ps.latE7 / 1e7, ps.lonE7 / 1e7, ph.rung, static_cast<double>(ph.rssi), static_cast<double>(ph.snr));
          else std::snprintf(l, sizeof l, "[posizione] %s senza posizione valida R%d RSSI %.0f dBm", ph.call, ph.rung, static_cast<double>(ph.rssi));
          onRestLog(l);
        }
      }
    }
    {   // collegamento della voce diretta sentito a R10 (19/12/2026)
      img::Station::LinkHeard lh;
      while (data_->takeLink(&lh)) {
        if (shell_) shell_->onMobileLink(lh.a, lh.b, lh.rssi, now);
        if (onRestLog) { char l[120]; std::snprintf(l, sizeof l, "[collegamento] %s <-> %s voce diretta, RSSI %.0f dBm", lh.a, lh.b, static_cast<double>(lh.rssi)); onRestLog(l); }
      }
    }
    if (msg::Engine* me = data_->messages()) {            // la radio dei messaggi segue il modo: in voce R5 con il ripetitore, a riposo la radio dei dati (tutti i gradini)
      voiceAir_.o = this;
      msg::Air* want = (curMode_ == Mode::Voice && rep_) ? static_cast<msg::Air*>(&voiceAir_) : data_->stationMsgAir();
      if (want != airSet_) { airSet_ = want; me->setAir(want); }
      if (curMode_ == Mode::Voice && rep_) me->tick(now);                                       // in modo Dati lo fa la stazione; in voce lo facciamo qui
    }
    if (msg::Engine* me = data_->messages()) {            // richieste «NODI» delle mobili (25/12/2026): risposta con i 6 nodi piu' vicini, un messaggio con ACK, testo compatto ASCII
      msg::Engine::NodiReq rq;
      while (me->takeNodiRequest(&rq)) answerNodi(*me, rq, now);
    }
    if (rep_ && curMode_ == Mode::Voice) rep_->loop(now);                                       // la stazione legge la radio (porta) e ripete; con i dati la radio e' sorda
    if (copiesLeft_ > 0 && !txBusy_ && now >= copyAt_ && !mode_->voiceBusy() && curMode_ == Mode::Voice && !repActive(now)) {      // la seconda copia aspetta che il ripetitore sia libero
      if (tx_->transmit(wire_, wireLen_)) { copiesLeft_--; txBusy_ = true; }
    }
    if (!rest_ && curMode_ == Mode::Voice && copiesLeft_ == 0 && !txBusy_ && wantData_ && !mode_->voiceBusy() && !repActive(now)) { curMode_ = Mode::Data; mode_->toData(); }
    if (!rest_ && curMode_ == Mode::Data && !wantData_ && !sending_) {
      if (leaveWaitFrom_ < 0) leaveWaitFrom_ = now;
      if (data_->txPending(now) && now - leaveWaitFrom_ < kLeaveGraceS) return;       // la conferma finale all'ultimo oggetto deve uscire prima di lasciare i dati (al massimo kLeaveGraceS)
      leaveWaitFrom_ = -1;
      data_->stop(); curMode_ = Mode::Voice; mode_->toVoice();
    } else if (!rest_ || curMode_ != Mode::Data) leaveWaitFrom_ = -1;
    if (curMode_ == Mode::Data) {
      if (!sessStarted_ && data_->receiving() && shell_) { shell_->onSessionStarted(); sessStarted_ = true; }     // da qui l'attesa dei 2 minuti non taglia piu' la sessione
      { char hc[13]; while (data_->takeHeard(hc, sizeof(hc))) if (shell_) shell_->onHeard(hc, now); }      // chi si sente in Dati vale come «sentito» (annuncio al reflector)
      NodeData::Rx rx;
      if (data_->poll(&rx)) {
        kind_[kindNext_ % kKinds] = {rx.id, rx.kind}; kindNext_++;
        data_->taken();
        wantData_ = false; sessStarted_ = false;
        if (shell_) shell_->onObjectReceived(rx.from, rx.fin, rx.size, rx.kind, rx.id, now, false, rx.radioOnly);
      }
    }
  }
  void answerNodi(msg::Engine& me, const msg::Engine::NodiReq& rq, double now) {
    Position pr; const bool havePos = positionFromBlock(rq.pos, pr) && pr.valid;
    nodes::Entry e[nodes::kTextMaxNodes]; int k = 0;
    const nodes::List* l = net_ ? net_->nodesPtr() : nullptr;
    if (l) k = l->nearest(pr.latE7, pr.lonE7, havePos, e, nodes::kTextMaxNodes);
    char t[nodes::kTextMax + 1]; const size_t n = nodes::encodeText(e, k, t, sizeof t);
    const int id = n ? me.submit(rq.frm, reinterpret_cast<const uint8_t*>(t), n, true, now) : -1;
    if (onRestLog) { char ln[280]; std::snprintf(ln, sizeof ln, "[nodi] richiesta di %s (R%d): %d nodi, risposta %s: %s", rq.frm, rq.rung == 0 ? 5 : rq.rung == 1 ? 10 : 11, k, id >= 0 ? "in coda" : "NON accodata", t); onRestLog(ln); }
  }
  bool inDataMode() const { return curMode_ == Mode::Data; }
  bool inVoiceMode() const { return curMode_ == Mode::Voice; }

  // ----- Ports -----
  bool voiceBusy() override { return mode_->voiceBusy() || curMode_ != Mode::Voice || copiesLeft_ > 0 || txBusy_ || repActive(lastNow_); }
  bool sendText(const char* t) override {
    if (rest_ && curMode_ == Mode::Data) return sendTextR10(t);              // a riposo il nodo sta a R10: i testi del dialogo escono li' (TESTO 14/12 in due copie)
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
  void dataListen(const char* peer) override { data_->listen(peer); wantData_ = true; sessStarted_ = false; }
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
  // un turno di voce in corso o un pacchetto da ripetere: la radio resta sulla voce
  bool repActive(double now) const { return rep_ && rep_->voiceActive(now); }
  struct Sink : vs::FrameSink {
    NodeRadio* o = nullptr;
    void onOtherFrame(const uint8_t* f, size_t n, double rssi, double snr, double now) override { o->onOtherFrame(f, n, rssi, snr, now); }
  };
  // I frame V3 che non sono voce sul canale della voce (R5): i messaggi di testo (MSG, MSG_ACK) vanno al motore del nodo; il resto e' il TESTO 14/12 (25/12/2026)
  void onOtherFrame(const uint8_t* f, size_t n, double rssi, double snr, double now) {
    if (n >= 2 && (f[0] & 15) == mesh::kTMesh && (f[1] == mesh::kSubMsg || f[1] == mesh::kSubMsgAck)) {
      if (msg::Engine* me = data_->messages()) me->onFrame(f, n, 0, static_cast<int>(rssi), static_cast<int>(snr), now);        // codice 0 = R5
      return;
    }
    onTesto(f, n, now);
  }
  // La radio dei messaggi quando il nodo e' IN VOCE a R5: trasmette solo a voce ferma e solo a R5 (non esce: romperebbe la voce delle mobili); le copie a R10 e R11 le fa a riposo.
  struct VoiceMsgAir : msg::Air {
    NodeRadio* o = nullptr;
    bool send(const uint8_t* f, size_t n, uint8_t rung) override { return rung == mesh::kMsgRungR5 && o->rep_ && o->rep_->sendOther(f, n, o->lastNow_); }
    void listen(uint8_t) override {}
    void rest() override {}
    bool supports(uint8_t rung) const override { return rung == mesh::kMsgRungR5; }
  };
  VoiceMsgAir voiceAir_;
  msg::Air* airSet_ = nullptr;
  void onTesto(const uint8_t* f, size_t n, double now) {                  // un TESTO 14/12 sentito sul canale della voce: come il testo V2
    mesh::Testo t;
    if (!mesh::decodeTesto(f, n, &t) || !shell_) return;
    shell_->onHeard(t.call, now);
    if (!dedupe_.isNew(t.call, t.ident)) return;                          // la seconda copia
    shell_->onText(t.text, now);
  }
  enum class Mode : uint8_t { Voice, Data };
  // --- nodo a due stati ---
  struct RestSinkImpl : RestSink {
    NodeRadio* o = nullptr;
    void setRung(int r) override { o->restSetRung(r); }
    void sendAbortVoice(uint8_t retry) override { o->data_->requestAbortVoice(retry); o->abortSince_ = o->lastNow_; }
    void sendBeaconLeaving() override {
      uint8_t f[12]; const size_t n = mesh::encBeaconLeaving(f, sizeof f, o->call_, static_cast<uint8_t>(o->rest_->holdS()));
      if (n && o->tx_->transmit(f, n)) o->txBusy_ = true;
    }
    void sendBeaconRest() override { if (o->onBeaconRest) o->onBeaconRest(); }
    void sendBeaconTime(uint8_t) override {}                                  // lo manda il ripetitore (voice_repeater.h) con il suo orologio, quando la radio e' a R5
    void log(const char* l) override { if (o->onRestLog) o->onRestLog(l); }
  };
  void restSetRung(int r) {
    if (r == 5) { restWantData_ = false; restWantVoice_ = true; restApplyPending(); return; }       // a R5: aspetta che l'ABORT per voce, se c'e', sia uscito a R10
    restWantData_ = true; restApplyPending();                                  // a R10: aspetta che il BEACON di ritorno sia uscito
  }
  void restApplyPending() {
    if (!rest_) return;
    if (restWantVoice_ && curMode_ != Mode::Voice) {
      const bool abortOut = abortSince_ >= 0 && (data_->abortPending() || data_->txPending(lastNow_)) && lastNow_ - abortSince_ < kAbortWaitS;      // l'ABORT per voce esce a R10 al posto della prossima risposta della sessione (la mobile ascolta solo dopo le sue raffiche): si aspetta, al massimo kAbortWaitS
      if (!abortOut) { if (data_->abortPending()) data_->dropAbort(); restWantVoice_ = false; abortSince_ = -1; curMode_ = Mode::Voice; mode_->toVoice(); }
    } else if (restWantVoice_) { restWantVoice_ = false; abortSince_ = -1; }
    if (restWantData_ && !txBusy_ && curMode_ != Mode::Data) { restWantData_ = false; curMode_ = Mode::Data; mode_->toData(); }
  }
  void serviceRest(double now) {
    rest_->tick(now);
    if (bootAnn_ < 2 && now >= (bootAnn_ == 0 ? 3.0 : 8.0)) { bootAnn_++; rest_->announceBoot(now); }      // dopo l'avvio, due volte (3 s e 8 s): le mobili sono in ascolto a R5 e ricevono il BEACON «torno a R10»
    const uint32_t w = data_->wakeCount();
    if (w != lastWake_) { lastWake_ = w; rest_->onWake(now); }
    const uint32_t dh = data_->dataHelloCount();
    if (dh != lastDataHello_) { lastDataHello_ = dh; if (shell_) shell_->onDataHello(data_->dataHelloCall(), now); }      // HELLO «dati per il nodo» (opzione 13): l'ascolto si apre senza il dialogo a R5                 // un HELLO R10 «voce» sentito a riposo (o durante i dati)
    if (curMode_ == Mode::Voice && repActive(now)) rest_->onVoiceFrame(now);   // la voce rinnova la tenuta
    const bool dataNow = curMode_ == Mode::Data && (data_->receiving() || sending_ || (shell_ && shell_->dataOpen()));      // anche l'attesa dei dati (HELLO dati o SI sentito) e' «dati»: il nodo a riposo non esce a R5 per il BEACON dell'ora mentre la mobile negozia (17/12/2026)
    if (dataNow && !dataWas_) rest_->onDataHello(now);
    if (!dataNow && dataWas_) { rest_->onDataDone(now); backToR10_ = true; }
    if (backToR10_ && curMode_ == Mode::Data && !data_->txPending(now) && !data_->textBusy()) { backToR10_ = false; data_->returnToRendezvous(now); }      // sessione finita (e la conferma finale e' uscita): a R10 subito, non fra 30 s
    dataWas_ = dataNow;
    if (rep_ && curMode_ == Mode::Data && rest_->state() == RestMachine::REST && !sending_ && !data_->receiving() && !data_->textBusy()) {      // il BEACON dell'ora a R10 esce dal nodo a riposo (gia' a R10, senza uscite)
      uint8_t bf[24]; const size_t bn = rep_->timeBeacon10AtRest(now, false, bf, sizeof bf);
      if (bn) data_->sendFrameOnce(bf, bn, now);
    }
    if (rep_ && curMode_ == Mode::Data && rest_->state() == RestMachine::REST && rep_->timeBeaconDue(now)) rest_->timeBeaconDue(now);      // il BEACON dell'ora e' da mandare: breve uscita a R5
    if (rest_->inExcursion() && rep_ && rep_->timeBeacons() != timeSentSeen_) rest_->timeBeaconSent(now);
    timeSentSeen_ = rep_ ? rep_->timeBeacons() : 0;
    restApplyPending();
  }
  static constexpr int kKinds = 16;
  struct KindRec { uint16_t id = 0; uint8_t kind = 2; bool used = true; KindRec() : used(false) {} KindRec(uint16_t i, uint8_t k) : id(i), kind(k), used(true) {} };
  char call_[13];
  RadioMode* mode_; V2Tx* tx_; NodeData* data_; Fs* fs_; NodeEnv* env_; NetLink* net_;
  Shell* shell_ = nullptr;
  Mode curMode_ = Mode::Voice;
  RestMachine* rest_ = nullptr; int bootAnn_ = 0; RestSinkImpl restSink_; uint32_t lastWake_ = 0, timeSentSeen_ = 0; bool restWantData_ = false, restWantVoice_ = false, dataWas_ = false; double abortSince_ = -1; static constexpr double kAbortWaitS = 4.0;
  bool sessStarted_ = false;
  uint32_t lastDataHello_ = 0; bool backToR10_ = false;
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
};

}  // namespace node
}  // namespace v3
