// Il MEZZO della scheda: collega il protocollo immagini (img_proto.h) alla radio e ai timer, in tempo reale.
//   Radio    l'interfaccia che la scheda (radio_board.h, RadioLib) e il simulatore sul PC (tests/test_medium.cpp) implementano.
//   Station  una stazione: collegamento + ricevitore (che risponde da solo) + mittente (le cui azioni diventano trasmissioni e attese). Si pilota con tre eventi:
//            onRx (un frame sentito), onTxDone (trasmissione finita), poll (il tempo passa).
// Mezzo duplex: una stazione trasmette oppure ascolta. Nessuna memoria dinamica. Provato sul PC con due stazioni e un canale con perdite (tests/test_medium.cpp); mai su una scheda.
//
// Cosa fa il ricevitore da solo (nel simulatore Python lo faceva il mezzo a richiesta del mittente):
//   * risponde ai frame di richiesta (HELLO, MODE-SET, OFFER, DONE) dopo un tempo di commutazione (kGuardS);
//   * manda lo STATUS appena sente il frame con il flag di ultima finestra, oppure dopo un silenzio (un frame lungo piu' la commutazione) se ha sentito qualche DATA;
//   * manda il PROBE-REPORT appena sente l'ultimo PROBE della raffica, oppure dopo un silenzio se ne ha sentito qualcuno;
//   * dopo il MODE-ACK passa al nuovo gradino, sia che il mittente lo senta o no.
// Cosa aspetta il mittente: dopo ogni frame che chiede una risposta, la risposta fino a un tempo limite (due commutazioni piu' il tempo in aria della risposta, piu' il silenzio
// del ricevitore dove serve); scaduto, ritenta o riporta "nessuna risposta" al protocollo, che decide.
#pragma once
#include <cstring>
#include <new>

#include "beacon_time.h"
#include "clock.h"
#include "img_proto.h"
#include "msg_engine.h"
#include "pp_engine.h"
#include "texts.h"
#include "voice_direct.h"

namespace v3 {
namespace img {

struct Radio {
  virtual ~Radio() {}
  virtual void setRung(int rung) = 0;                              // configura il modem sul gradino e si mette in ascolto
  virtual bool transmit(const uint8_t* frame, size_t n) = 0;      // inizia a trasmettere (non bloccante); a fine trasmissione chiamare Station::onTxDone
  virtual double random() = 0;                                     // un numero casuale in [0, 1)
};

constexpr double kPendingRetryS = 0.02;

// BEACON di POSIZIONE sentito a R10 (18/12/2026, docs/copertura-nodi-v3.md §7 punto 1): chi, dove (blocco da 7 byte), come (RSSI, SNR), a quale gradino e quando.
struct PosHeard { char call[9]; uint8_t pos[7]; float rssi, snr; int rung; double at; };

class Station {
 public:
  // `unsupported`: gradini che la radio non sa fare (per esempio R3 sull'SX1278): non si annunciano, quindi non si usano
  Station(const uint8_t* call, size_t callLen, bool sx1262, bool tcxo, Radio* radio, Store* store, int window = kWindowFrames, bool helloWithMeasure = true, uint16_t unsupported = 0, double khz = kDefaultKhz)
      : radio_(radio), store_(store), sx1262_(sx1262), tcxo_(tcxo), window_(window), unsupported_(unsupported), khz_(khz), rx_(call, callLen, sx1262, tcxo, window, helloWithMeasure, store, unsupported, khz) {
    callLen_ = callLen > static_cast<size_t>(kMaxCall) ? static_cast<size_t>(kMaxCall) : callLen;
    memcpy(call_, call, callLen_);
    radio_->setRung(link_.rung);
  }
  ~Station() { endPp(); delete snd_; delete[] ppMem_; }
  Station(const Station&) = delete;
  Station& operator=(const Station&) = delete;

  // ----- testi e BEACON (02/12/2026) -----
  // Testo breve (frame TESTO): due copie a un secondo, senza sessione, senza orologio, senza telefono. `frame` e' un frame TESTO gia' codificato (mesh::encTesto).
  bool sendText(const uint8_t* frame, size_t n, double now) {
    if (textLeft_ > 0 || n == 0 || n > sizeof(textBuf_)) return false;
    memcpy(textBuf_, frame, n); textLen_ = n; textLeft_ = 2; textAt_ = now;
    return true;
  }
  // Un frame (per esempio il BEACON con la finestra dati del nodo) in UNA sola copia, subito: quello che dice vale per pochi secondi, la seconda copia sarebbe vecchia.
  bool sendFrameOnce(const uint8_t* frame, size_t n, double now) {
    if (textLeft_ > 0 || n == 0 || n > sizeof(textBuf_)) return false;
    memcpy(textBuf_, frame, n); textLen_ = n; textLeft_ = 1; textAt_ = now;
    return true;
  }
  uint32_t windowHurried() const { return windowHurry_; }                // HELLO anticipati perche' si e' sentita la finestra dati di un nodo
  bool textSending() const { return textLeft_ > 0; }
  // ----- messaggi di testo della chat (MSG 14/15 e MSG_ACK 14/16, 22/12/2026, docs/messaggi-testo-v3.md) -----
  // Il motore (msg_engine.h) decide COSA e QUANDO; la Station gli presta la radio: trasmette solo se e' libera (niente invio dati, ping-pong, risposte in coda, ricezione di una sessione dati),
  // cambia gradino per la copia o per l'ascolto dell'ACK e, con rest(), torna a quello del collegamento. Uso: msg::Engine e(call, st.msgAir()); st.attachMsg(&e).
  // Solo sul PC (test_msg_station.cpp): MAI provato su una scheda.
  msg::Air* msgAir() { return &msgAir_; }
  void attachMsg(msg::Engine* e) { msg_ = e; }
  int msgRung() const { return msgRung_; }                             // gradino del messaggio in corso (0 R5, 1 R10, 2 R11) o -1 se la radio sta sul gradino del collegamento
  uint32_t textCount() const { return textCount_; }                       // testi ricevuti (la seconda copia non conta)
  const mesh::Testo& lastText() const { return lastText_; }
  double lastTextRssi() const { return lastTextRssi_; }
  double lastTextSnr() const { return lastTextSnr_; }
  // BEACON periodico con l'ora (quando l'orologio e' abbastanza buono): uno ogni `intervalS` secondi piu' o meno 3
  void startBeacon(const char* call, double intervalS, double now) {
    strncpy(beaconCall_, call, 8); beaconCall_[8] = 0; beaconInterval_ = intervalS; beaconAt_ = now + radio_->random() * intervalS; beaconOn_ = true;
  }
  void stopBeacon() { beaconOn_ = false; }
  uint32_t beaconsSent() const { return beaconsSent_; }
  uint32_t beaconsAdopted() const { return beaconsAdopted_; }
  uint32_t nodeBeacons() const { return nodeBeacons_; }          // BEACON di nodi sentiti (e quando l'ultimo: nodeBeaconAt, sull'orologio di poll(now))
  double nodeBeaconAt() const { return nodeBeaconAt_; }
  // Coda dei BEACON di posizione sentiti (la costruisce la Station, non un Sender: lezione del 17/12/2026). Piena (8): si perde il piu' vecchio.
  uint32_t positionBeacons() const { return posCount_; }
  // Collegamento della voce diretta sentito a R10 (CONFIRM: chi ha chiamato conferma, ACK: chi ha risposto chiude): una coppia di nominativi, una volta ogni kLinkDedupS per la stessa coppia
  struct LinkHeard { char a[9], b[9]; float rssi, snr; double at; };
  bool takeLink(LinkHeard* out) { if (linkTail_ == linkHead_) return false; *out = linkQ_[linkTail_ % 4]; linkTail_++; return true; }
  // OBJ_PHONE (25/12/2026): «il telefono del destinatario ha salvato l'oggetto con questo CRC». Si manda DUE volte (come ogni testo) a chi ci ha mandato l'oggetto; si riceve e si mette in coda per il ponte.
  bool sendObjPhone(const char* to, uint32_t crc, double now) {
    if (textLeft_ > 0) return false;
    // Il ricevente resta sul gradino dei DATI (per esempio R1, FSK) per una trentina di secondi dopo l'ultimo pezzo, mentre il mittente e' gia' tornato a R10 in ascolto: la conferma
    // andrebbe in aria dove nessuno la sente (prova dell'autore 25/12 14:25, nessuna seconda spunta). Si porta la radio a R10 prima, se la sessione e' finita.
    if (link_.rung != kRendezvous) {
      if (txBusy_ || sending() || rx_.receiving() || ppRole_ != Pp::None || su_ != Su::None) return false;           // riprova al giro dopo
      returnToRendezvous(now);
      if (link_.rung != kRendezvous) return false;
    }
    char me[kMaxCall + 1]; memcpy(me, call_, callLen_); me[callLen_] = 0;
    uint8_t fr[24]; const size_t n = mesh::encObjPhone(fr, sizeof fr, me, to, crc);
    return n && sendText(fr, n, now);
  }
  bool takeObjPhone(char from[9], uint32_t* crc) { if (ophTail_ == ophHead_) return false; const ObjPhoneHeard& h = oph_[ophTail_ % 4]; memcpy(from, h.from, 9); *crc = h.crc; ophTail_++; return true; }
  bool takePosition(PosHeard* out) { if (posTail_ == posHead_) return false; *out = posQ_[posTail_ % kPosQ]; posTail_++; return true; }

  // ----- avvio del ping-pong: OFFER con ruoli, GRUPPO, sessioni dei ripetitori con D (02/12/2026) -----
  // S: manda l'OFFER (destinatario, elenco dei ripetitori con il ruolo), ascolta gli ACCEPT a slot, manda il GRUPPO due volte con start_utc = fine stimata dell'apertura, poi parte il motore.
  // Serve un orologio valido. I ripetitori e D non hanno bisogno di niente: armRelay() e armD() li mettono in attesa.
  struct PpGroupParams {
    const char* dest = ""; const char* relays[8] = {}; int nRelays = 0; int rung = 9; double guardS = 0.15; uint16_t sess = 0x5100;
    const uint8_t* obj = nullptr; size_t size = 0; const uint16_t* layerEnds = nullptr; int nl = 1; uint32_t crc = 0;
  };
  bool startPingPongGroup(const PpGroupParams& p, double now) {
    if (!clock_ || !clock_->valid() || p.nRelays < 1 || p.nRelays > 8 || !p.obj || !p.size) return false;
    endPp();
    su_ = Su::S_Offer; sp_ = p; for (int i = 0; i < p.nRelays; i++) { strncpy(spCalls_[i], p.relays[i], 8); spCalls_[i][8] = 0; sp_.relays[i] = spCalls_[i]; }
    strncpy(spDest_, p.dest, 12); spDest_[12] = 0; sp_.dest = spDest_;
    suAt_ = now; return true;
  }
  void stopPingPong() { endPp(); su_ = Su::None; }                      // ferma tutto: motore e avvio (comando PPSTOP)
  void armRelay() { su_ = Su::R_Armed; }
  void armD() { su_ = Su::D_Armed; dFirstAt_ = -1; }
  bool setupDone() const { return su_ == Su::None; }
  bool setupFailed() const { return su_ == Su::Failed; }
  int setupMembers() const { return suMembers_; }
  int setupState() const { return static_cast<int>(su_); }

  // ----- ping-pong a orologio (02/12/2026) -----
  // La stazione segue gli slot del GRUPPO con l'ora UTC del suo UtcClock (`localOffsetS`: scarto fra il tempo che le passa poll() e il suo millis(), 0 sulla scheda).
  // Finche' l'orologio non e' sotto la guardia del GRUPPO (5 sigma <= guardia) la stazione sta zitta: i turni a orologio restano sospesi.
  void setClock(UtcClock* c, double localOffsetS = 0.0) { clock_ = c; clockOff_ = localOffsetS; }
  bool startPingPongS(const ppe::Cfg& cfg, const uint8_t* obj, size_t size) { endPp(); ppEnsure(); setRung(cfg.rung); new (ppMem_) ppe::PpS(cfg, obj, size); ppRole_ = Pp::S; ppGuardMs_ = cfg.guard * 1000.0; return true; }
  bool startPingPongRelay(const ppe::Cfg& cfg, int idx, uint16_t sessD) { endPp(); ppEnsure(); setRung(cfg.rung); new (ppMem_) ppe::PpRelay(cfg, idx, &rx_, store_, sessD); ppRole_ = Pp::Relay; ppGuardMs_ = cfg.guard * 1000.0; return true; }
  bool startPingPongD(const ppe::Cfg& cfg) { endPp(); ppEnsure(); setRung(cfg.rung); new (ppMem_) ppe::PpD(cfg, &rx_); ppRole_ = Pp::D; ppGuardMs_ = cfg.guard * 1000.0; return true; }
  bool pingPongActive() const { return ppRole_ != Pp::None; }
  // La Station ha bisogno della radio sul canale dati V3: invio, avvio del gruppo, ping-pong, testi o risposte in coda, beacon in scadenza.
  bool wantsRadio(double now) const {
    return sending() || txBusy_ || ppRole_ != Pp::None || su_ != Su::None || textLeft_ > 0 || reply_.pending || ex_.st != Exec::Idle || (beaconOn_ && now >= beaconAt_ - 0.5) || (msg_ && msg_->wantsAir());
  }
  // D non ha bisogno dell'orologio (risponde dopo il frame di fine finestra); S e i ripetitori si'
  bool pingPongClockOk(double now) const {
    if (ppRole_ == Pp::D) return true;
    if (!clock_ || !clock_->valid()) return false;
    return clock_->guardMs(ppLocalMs(now)) <= ppGuardMs_;
  }

  // ----- comandi -----
  // Manda un oggetto (il buffer deve restare valido fino alla fine). false se un invio e' gia' in corso o l'oggetto e' troppo grande.
  bool startSend(const uint8_t* obj, size_t len, const uint16_t* layerEnds, int nl, double budgetS, uint16_t sess, int probesR10 = kProbeCount) {
    new (&mem_) MemSource(obj, len);
    return startSend(&mem_, len, layerEnds, nl, budgetS, sess, probesR10);
  }
  // Variante con sorgente esterna (per esempio il telefono): `src` deve restare valida fino alla fine dell'invio.
  bool startSend(ObjectSource* obj, size_t len, const uint16_t* layerEnds, int nl, double budgetS, uint16_t sess, int probesR10 = kProbeCount, uint8_t objType = 0, const uint8_t* pos7 = nullptr, const uint8_t* dest = nullptr, size_t destLen = 0, const uint8_t* via = nullptr, size_t viaLen = 0, bool radioOnly = false) {
    if ((snd_ && !snd_->finished()) || len == 0 || len > 65536 || nl < 1 || nl > kMaxLayers) return false;
    delete snd_; snd_ = nullptr;
    snd_ = new Sender(sess, call_, callLen_, sx1262_, tcxo_, obj, len, layerEnds, nl, budgetS, window_, probesR10, unsupported_, objType, khz_);
    rx_.setOwnObject(static_cast<uint32_t>(len), obj->crcAll());      // il mio oggetto non lo accetto se mi torna indietro (nodo che ridistribuisce il CQ)
    if (pos7) snd_->setPosition(pos7);
    viaSend_ = via && viaLen;
    if (via && viaLen) { snd_->setDest(via, viaLen); snd_->setFinal(dest, destLen); snd_->setRadioOnly(radioOnly); snd_->setDataHello(true); }      // via nodo: HELLO e OFFER al nodo (opzione 5), destinatario finale solo nell'OFFER (opzione 10)
    else { snd_->setDest(dest, destLen); snd_->setDataHello(false); }
    // CQ (destinatario «CQ», senza VIA): CQ DI GRUPPO a slot (14/12/2026). Prima la Station lo mandava come punto-punto verso un destinatario chiamato «CQ»: tutti i ricevitori in zona
    // rispondevano nello stesso istante e uno solo entrava nella sessione (log del 14/12: il nodo si', IZ5FSN no). Ora ognuno risponde nel proprio slot, entrano fino a 8 stazioni e il gradino
    // lo decide quella che sente peggio. Il ricevitore a slot c'era gia' (Receiver::onFrame, HELLO con opzione slot).
    if (!(via && viaLen) && dest && destLen == 2 && toupper(dest[0]) == 'C' && toupper(dest[1]) == 'Q') snd_->setGroup(kGroupMax);      // solo il «CQ» esplicito (l'app lo manda): il destinatario vuoto resta punto-punto come per i vecchi chiamanti e le prove
    snd_->setForcedRung(forcedRung_);
    ex_ = Exec();
    ex_.st = Exec::Resume;
    ans_ = Answer();
    return true;
  }
  // Annulla l'invio in corso (il mezzo lascia perdere: nessun ABORT in aria, il ricevente chiude per silenzio)
  void cancelSend() { if (snd_ && !snd_->finished()) { delete snd_; snd_ = nullptr; ex_ = Exec(); ans_ = Answer(); } }
  int piecesAcked() const { return snd_ ? snd_->piecesAcked() : 0; }
  int piecesTotal() const { return snd_ ? snd_->nPieces() : 0; }
  bool sending() const { return snd_ && !snd_->finished(); }
  bool sendFinished() const { return snd_ && snd_->finished(); }
  bool sendOk() const { return snd_ && snd_->ok(); }
  FailKind sendFailure() const { return snd_ ? snd_->failure() : FAIL_NONE; }
  uint8_t sendAbortReason() const { return snd_ ? snd_->abortReason() : 0; }       // con FAIL_ABORT: perche' l'altra stazione ha interrotto
  uint8_t sendAbortRetryS() const { return snd_ ? snd_->abortRetryS() : 0; }       // e fra quanto riprovare (0 = mai, 1-254 s, 255 = oltre 254 s)
  int layersDelivered() const { return snd_ ? snd_->layersDelivered() : 0; }
  // diagnostica della negoziazione dei gradini (solo con un invio in corso)
  bool negHasLevel() const { return snd_ && snd_->hasLevel(); }
  double negLevel() const { return snd_ ? snd_->levelEstimate() : 0.0; }
  uint16_t negCommonMask() const { return snd_ ? snd_->commonRungMask() : 0; }
  void setPosition(const uint8_t* pos7) { rx_.setPosition(pos7); }                       // la mia posizione nelle risposte all'HELLO
  bool negPeerHasPos() const { return snd_ && snd_->peerHasPos(); }
  const uint8_t* negPeerPos() const { return snd_ ? snd_->peerPos() : nullptr; }
  const uint8_t* negPeerCall() const { return snd_ ? snd_->peerCallBytes() : nullptr; }
  size_t negPeerCallLen() const { return snd_ ? snd_->peerCallLen() : 0; }
  bool sendingVia() const { return viaSend_; }                                           // l'invio in corso passa da un nodo (chi risponde all'HELLO e' il nodo)
  bool negPeerKnown() const { return snd_ && snd_->peerCapsKnown(); }
  // Blocca il mittente a un gradino (GRADINO <0-14>): -1 = negoziazione normale. Vale per gli invii che partono dopo.
  void setForcedRung(int r) { forcedRung_ = (r >= 0 && r < kRungCount) ? r : -1; if (snd_ && !snd_->finished()) snd_->setForcedRung(forcedRung_); }
  int forcedRung() const { return forcedRung_; }
  bool forcedMissed() const { return snd_ && snd_->forcedMissed(); }
  void clearForcedMiss() { if (snd_) snd_->clearForcedMiss(); }
  void setBurstGapS(double g) { burstGapS_ = g < 0 ? 0 : g > 0.1 ? 0.1 : g; }
  double burstGapS() const { return burstGapS_; }
  // fase dell'invio (osservazione per l'OLED e l'app): 0 nessuna, 1 HELLO, 2 misura, 3 cambio di gradino, 4 prova, 5 trasferimento, 6 risincronizzazione
  uint8_t sendPhase() const { return snd_ ? snd_->phase() : 0; }
  int sendPhaseTarget() const { return snd_ ? snd_->phaseTarget() : -1; }
  uint32_t sendPhaseSeq() const { return snd_ ? snd_->phaseSeq() : 0; }
  bool popPhaseEvent(PhaseView* v) { return snd_ && snd_->popPhaseEvent(v); }
  bool probeFresh() const { return snd_ && snd_->probeFresh(); }
  int probeRung() const { return snd_ ? snd_->probeRung() : -1; }
  int probeReceived() const { return snd_ ? snd_->probeReceived() : 0; }
  int probeExpected() const { return snd_ ? snd_->probeExpected() : 0; }
  double probeLevel() const { return snd_ ? snd_->probeLevel() : 0.0; }
  uint32_t bytesDelivered() const { return snd_ ? snd_->bytesDelivered() : 0; }
  // ultimo frame sentito (per il display)
  double lastRssi() const { return lastRssi_; }
  double lastSnr() const { return lastSnr_; }
  double lastRxAt() const { return lastRxAt_; }
  uint32_t rxFrames() const { return rxFrames_; }
  Sender* sender() { return snd_; }
  // Il frame «dati per il nodo» della SONDA a R10 (17/12/2026): un HELLO con l'opzione kOptData verso `dest` (il nodo). Non richiede un invio in corso (la prima versione lo prendeva dal Sender, che esiste
  // solo durante un invio: la sonda non partiva mai e il dialogo andava subito a R5).
  size_t dataProbeFrame(uint8_t* out, size_t cap, uint16_t sess, const char* dest) const {
    uint8_t o[16]; size_t on = 0; const size_t dl = strlen(dest);
    if (dl >= 1 && dl <= 12) { o[on++] = kOptDest; o[on++] = static_cast<uint8_t>(dl); for (size_t i = 0; i < dl; i++) o[on++] = static_cast<uint8_t>(toupper(dest[i])); }
    o[on++] = kOptData; o[on++] = 0;
    return encHello(out, cap, sess, call_, callLen_, sx1262_, static_cast<uint16_t>(rungMask(sx1262_, tcxo_, khz_) & ~unsupported_), static_cast<uint8_t>(maxFrame(10, sx1262_)), 100, false, nullptr, nullptr, nullptr, o, on);
  }
  const Receiver& receiver() const { return rx_; }
  Receiver& receiver() { return rx_; }
  const Link& link() const { return link_; }
  // Fine di una sessione (17/12/2026, log dell'autore): la Station restava al gradino dei dati (R4...) per 30 s, finche' scattava «collegamento perso: ricerca», e in quei 30 s non sentiva il
  // nuovo HELLO a R10 della mobile (la seconda foto di fila non partiva). Si torna subito a R10, senza dire «collegamento perso».
  void returnToRendezvous(double now) {
    LinkEvent ev;
    if (link_.setRung(kRendezvous, &ev)) radio_->setRung(kRendezvous);
    link_.hadLink = false; link_.lost = false; link_.hold = false; link_.lastHeard = now;
  }
  // Il nodo, finita una sessione, riporta la stazione sul gradino di incontro prima di rimettersi in ascolto dei dati (07/12/2026)
  void parkAtRung(int r) { link_ = Link(); setRung(r); }      // per le prove: la radio resta su un gradino senza collegamento, come dopo una sessione con un'altra stazione
  void toRendezvous() { link_ = Link(); setRung(kRendezvous); }      // collegamento nuovo: la ricerca a calendario di una sessione chiusa non deve portare il nodo a R11 (14/12/2026)

  // ----- eventi -----
  void onRx(const uint8_t* f, size_t n, double rssi, double snr, double now) {
    lastRssi_ = rssi; lastSnr_ = snr; lastRxAt_ = now; rxFrames_++; lastNow_ = now;
    if (ppRole_ != Pp::None) { ppOnRx(f, n, now); return; }
    if (su_ != Su::None && suOnRx(f, n, now)) return;
    if (n >= 2 && (f[0] >> 4) == mesh::kVersion) {
      if ((f[0] & 15) == mesh::kTMesh && f[1] == mesh::kSubTesto) { onText(f, n, now, rssi, snr); return; }
      if ((f[0] & 15) == mesh::kTMesh && (f[1] == mesh::kSubMsg || f[1] == mesh::kSubMsgAck)) { onMsgFrame(f, n, now, rssi, snr); return; }
      if ((f[0] & 15) == mesh::kTMesh && f[1] == mesh::kSubObjPhone) { onObjPhone(f, n); return; }
      if ((f[0] & 15) == mesh::kTBeacon) { if (n == 15) onBeaconPosition(f, n, now, rssi, snr); else onBeacon(f, n, now); return; }
      if ((f[0] & 15) == mesh::kTMesh && f[1] == vd::kSubSess) { onSessionFrame(f, n, now, rssi, snr); return; }      // chiamata della voce diretta fra due mobili, sentita a R10 (19/12/2026)
    }
    Msg m;
    if (!decode(f, n, &m)) { link_.onHeard(now, -1, false); return; }
    link_.onHeard(now, m.type, m.type == HELLO && m.reply);
    // ABORT per la mia sessione: l'altra stazione interrompe (nodo occupato, SD piena, voce...). L'invio si ferma subito, senza altri frame; chi sta sopra (ponte, app) decide se riprovare.
    if (m.type == ABORT && snd_ && !snd_->finished() && m.sess == snd_->sess()) { snd_->onAbort(m.reason, m.retryS); ex_ = Exec(); ans_ = Answer(); return; }
    // CQ di gruppo: il mittente ascolta le risposte a slot; lo slot si riconosce dall'istante di inizio del frame
    if (ex_.st == Exec::GCollect && m.type == ex_.expect && isForSender(m)) {
      const double start = now - frameAirtimeS(link_.rung, static_cast<int>(n));
      int sl = static_cast<int>(std::floor((start - ex_.winStart) / ex_.slotLen + 0.5));
      if (sl < 0) sl = 0;
      if (sl < ex_.act.nslots && sl < kGroupMax) {
        int pos = 0;
        while (pos < ans_.n && ans_.slot[pos] < sl) pos++;
        if (!(pos < ans_.n && ans_.slot[pos] == sl) && ans_.n < kGroupMax) {       // una sola risposta per slot (la prima)
          for (int j = ans_.n; j > pos; j--) { ans_.slot[j] = ans_.slot[j - 1]; ans_.slotMsg[j] = ans_.slotMsg[j - 1]; }
          ans_.slot[pos] = static_cast<uint8_t>(sl); ans_.slotMsg[pos] = m; ans_.slotMsg[pos].hasOpts = false; ans_.slotMsg[pos].opts = nullptr; ans_.n++;
        }
      }
      return;
    }
    // frame per il mittente: solo se li sta aspettando
    if (ex_.st == Exec::WaitReply && m.type == ex_.expect && isForSender(m)) {
      ans_.kind = Answer::FrameIn;
      ans_.msg = m;
      ex_.st = Exec::Resume;
      return;
    }
    if (isForSender(m)) return;
    // frame per il ricevitore; un invio indirizzato a un altro nominativo non si tocca e non si risponde
    if (rx_.notForMe(m)) return;
    const Reply r = rx_.onFrame(m, rssi, snr, now, link_.rung, link_.lost);
    if (r.hasHold) link_.holdUntil = r.holdUntil;
    if (r.frame) { Msg rm; const int rt = decode(r.frame, r.len, &rm) ? rm.type : -1; scheduleFrame(r.frame, r.len, now + kGuardS + slotDelay(rt), r.rungAfter); }
    if (m.type == DATA) {
      if (m.flags & F_LAST_WINDOW) scheduleReport(Rep::Status, now + kGuardS + slotDelay(STATUS));
      else dataIdleAt_ = now + idleData();
    } else if (m.type == PROBE) {
      if (m.idx + 1 >= m.count) scheduleReport(Rep::Probe, now + kGuardS + slotDelay(PROBE_REPORT));
      else probeIdleAt_ = now + idleProbe();
    }
  }
  void onTxDone(double now) {
    if (ppRole_ != Pp::None) { txBusy_ = false; txKind_ = Tx::None; return; }
    if (txKind_ == Tx::Setup) { txBusy_ = false; txKind_ = Tx::None; link_.onTx(now); suTxDone(now); return; }
    if (txKind_ == Tx::Text || txKind_ == Tx::Beacon) { txBusy_ = false; txKind_ = Tx::None; link_.onTx(now); return; }
    txBusy_ = false;
    lastTxEnd_ = now;
    link_.onTx(now);
    if (txKind_ == Tx::Reply) {
      if (reply_.rungAfter >= 0) setRung(reply_.rungAfter);      // il ricevitore passa al nuovo gradino dopo il MODE-ACK, sia che il mittente lo senta o no
      reply_.rungAfter = -1;
    } else if (txKind_ == Tx::Sender) {
      if (ex_.act.kind == Action::GExchange || ex_.act.kind == Action::GModeSet) {
        startCollect(now, ex_.act.expect, ex_.act.nslots);
      } else if (ex_.act.kind == Action::GProbe) {
        if (ex_.sent >= ex_.act.count) startCollect(now, PROBE_REPORT, ex_.act.nslots);
      } else if (ex_.act.kind == Action::Exchange || ex_.act.kind == Action::ModeSet) {
        ex_.st = Exec::WaitReply;
        ex_.deadline = now + replyWait();
      } else if (ex_.sent >= ex_.act.count) {                    // raffica finita
        if (ex_.act.kind == Action::Probe) { ex_.st = Exec::WaitReply; ex_.expect = PROBE_REPORT; ex_.deadline = now + idleProbe() + replyWait(); }
        else { ans_ = Answer(); ex_.st = Exec::Resume; }
      }
      if ((ex_.act.kind == Action::Probe || ex_.act.kind == Action::Burst || ex_.act.kind == Action::GProbe) && ex_.sent < ex_.act.count) ex_.notBefore = now + burstGapS_;      // pausa fra i frame di una raffica: il ricevitore vero ha bisogno di rimettersi in ascolto (di base 0: nel simulatore il ricevitore e' perfetto)
    }
    txKind_ = Tx::None;
  }
  // il tempo passa (chiamare spesso: almeno ogni `nextWake`)
  void poll(double now) {
    lastNow_ = now;
    if (ppRole_ != Pp::None) { ppPoll(now); return; }
    linkTick(now);
    if (txBusy_) return;
    if (su_ != Su::None && suPoll(now)) return;
    if (textLeft_ > 0 && now >= textAt_) { startTx(textBuf_, textLen_, Tx::Text); textLeft_--; textAt_ = now + kTextRepeatGapS; return; }
    if (msg_) { msg_->tick(now); if (txBusy_) return; }
    if (beaconOn_ && now >= beaconAt_ && !sending()) { sendBeacon(now); return; }
    idleTimers(now);
    if (reply_.pending && now >= reply_.at) { sendReply(now); return; }
    if (snd_ && !snd_->finished()) driveSender(now);
  }
  // entro quando serve il prossimo poll
  double nextWake(double now) const {
    double w = now + 0.1;
    if (ppRole_ != Pp::None) return ppNextWake(now, w);
    if (txBusy_) return w;                     // sta trasmettendo: ci sveglia la fine della trasmissione
    auto min = [&](double t) { if (t > 0 && t < w) w = t; };
    if (reply_.pending) min(reply_.at);
    if (textLeft_ > 0) min(textAt_);
    if (msg_) { double mw = msg_->nextWake(now); if (mw > 0) { if (msgReadyAt_ > mw) mw = msgReadyAt_; min(mw); } }
    if (su_ != Su::None) min(suAt_ > 0 ? suAt_ : now + 0.05);
    if (beaconOn_) min(beaconAt_);
    if (ex_.st == Exec::WaitReply || ex_.st == Exec::Timer || ex_.st == Exec::GCollect) min(ex_.deadline);
    if (ex_.st == Exec::Sending) min(ex_.notBefore);
    min(dataIdleAt_); min(probeIdleAt_);
    return w < now ? now : w;
  }

 private:
  struct MsgAir : msg::Air {
    explicit MsgAir(Station* s) : st(s) {}
    Station* st;
    bool send(const uint8_t* f, size_t n, uint8_t rung) override { return st->msgSend(f, n, rung); }
    void listen(uint8_t rung) override { st->msgListen(rung); }
    void rest() override { st->msgRest(); }
    const char* whyNot() const override { return st->msgWhy_; }
  };
  bool msgFree() const { return !(txBusy_ || sending() || ppRole_ != Pp::None || su_ != Su::None || textLeft_ > 0 || reply_.pending || ex_.st != Exec::Idle || rx_.receiving()); }
  // Cambio di gradino del modem (misurato dai log dell'autore, 22/12/2026: ~25-30 ms bloccanti, la radio non ascolta): dopo ogni cambio si aspetta kMsgSwitchGuardS (tempo di sicurezza, ~3 volte la misura)
  // prima di trasmettere, cosi' il modem e' di sicuro pronto. Il motore riprova al giro dopo (send() = false).
  static constexpr double kMsgSwitchGuardS = 0.10;
  void msgSwitchTo(int rungNo) {
    const int cur = msgRung_ >= 0 ? msg::kRungId[msgRung_] : link_.rung;
    if (cur != rungNo || msgReconf_) { radio_->setRung(rungNo); msgReadyAt_ = lastNow_ + kMsgSwitchGuardS; msgReconf_ = false; }       // msgReconf_: la TX e' stata rifiutata, forse la riconfigurazione del modem era fallita: si rifa' anche se il gradino «e' gia' quello»
  }
  const char* msgWhy_ = "";                                                         // perche' l'ultimo msgSend() e' fallito (per il registro del motore)
  const char* msgBusyWhy() const { return txBusy_ ? "trasmissione in corso" : sending() ? "sessione dati in invio" : ppRole_ != Pp::None ? "ping-pong" : su_ != Su::None ? "setup" : textLeft_ > 0 ? "testo in uscita" : reply_.pending ? "risposta in attesa" : ex_.st != Exec::Idle ? "scambio in corso" : rx_.receiving() ? "ricezione in corso" : "occupata"; }
  bool msgSend(const uint8_t* f, size_t n, uint8_t rung) {
    if (rung > mesh::kMsgRungR11) { msgWhy_ = "gradino non valido"; return false; }
    if (!msgFree()) { msgWhy_ = msgBusyWhy(); return false; }
    msgSwitchTo(msg::kRungId[rung]); msgRung_ = rung;
    if (lastNow_ < msgReadyAt_) { msgWhy_ = "cambio di gradino (0,1 s)"; return false; }                                      // il modem si sta riconfigurando
    startTx(f, n, Tx::Text);
    if (!txBusy_) {
      msgWhy_ = "la radio non ha accettato il frame";
      if (++msgRefuse_ % 20 == 0) msgReconf_ = true;             // 28/12/2026: dopo una riconfigurazione fallita la radio rifiutava per sempre (la Station credeva di essere gia' su quel gradino) e il nodo restava a R5 per minuti
    } else msgRefuse_ = 0;
    return txBusy_;
  }
  void msgListen(uint8_t rung) { if (rung > mesh::kMsgRungR11) return; msgSwitchTo(msg::kRungId[rung]); msgRung_ = rung; }
  void msgRest() { if (msgRung_ >= 0 || msgReconf_) { msgSwitchTo(link_.rung); msgRung_ = -1; } }
  void onMsgFrame(const uint8_t* f, size_t n, double now, double rssi, double snr) {
    if (!msg_) return;
    const int cur = msgRung_ >= 0 ? msg::kRungId[msgRung_] : link_.rung;                  // il gradino su cui la radio sta ascoltando adesso
    const int code = cur == 5 ? 0 : cur == 10 ? 1 : cur == 11 ? 2 : -1;
    if (code < 0) return;
    msg_->onFrame(f, n, static_cast<uint8_t>(code), static_cast<int>(rssi), static_cast<int>(snr), now);
  }
  msg::Engine* msg_ = nullptr;
  int msgRung_ = -1; bool msgReconf_ = false; uint32_t msgRefuse_ = 0;
  double msgReadyAt_ = -1, lastNow_ = 0;
  MsgAir msgAir_{this};
  int forcedRung_ = -1;
  double burstGapS_ = 0.0;
  struct Exec {
    enum St { Idle, Resume, Sending, WaitReply, Timer, GCollect } st = Idle;
    Action act;
    int sent = 0, triesLeft = 0;
    uint8_t expect = 0;
    double deadline = 0, notBefore = 0, winStart = 0, slotLen = 0;
  };
  void onText(const uint8_t* f, size_t n, double now, double rssi, double snr) {
    mesh::Testo t;
    if (!mesh::decodeTesto(f, n, &t) || textDedupe_.isCopy(t.call, t.ident, now)) return;
    lastText_ = t; lastTextRssi_ = rssi; lastTextSnr_ = snr; textCount_++;
  }
  // Una mobile che CERCA (CQ), CHIAMA, RISPONDE, CONFERMA o fa l'ACK in voce diretta manda nominativo e posizione a R10: chi li sente (il nodo a riposo) li tratta come un BEACON di posizione, cosi' arrivano
  // al reflector e in mappa. L'ESCI non porta niente di nuovo. Non e' un frame per questa stazione: nessun effetto sul collegamento.
  void onSessionFrame(const uint8_t* f, size_t n, double now, double rssi, double snr) {
    vd::Sess s;
    if (!vd::decSess(f, n, &s) || s.kind == vd::kSessExit) return;
    PosHeard h;
    snprintf(h.call, sizeof h.call, "%s", s.frm); memcpy(h.pos, s.pos, 7);
    h.rssi = static_cast<float>(rssi); h.snr = static_cast<float>(snr); h.rung = link_.rung; h.at = now;
    if (posHead_ - posTail_ >= kPosQ) posTail_++;
    posQ_[posHead_ % kPosQ] = h; posHead_++; posCount_++;
    if (s.kind == vd::kSessConfirm || s.kind == vd::kSessAck) {         // la coppia e' ordinata come chiamante/rispondente a seconda del frame: per non duplicare si confronta senza ordine
      const bool same = lastLinkAt_ > -1e8 && now - lastLinkAt_ < kLinkDedupS && ((vd::sameCall(lastLinkA_, s.frm) && vd::sameCall(lastLinkB_, s.to)) || (vd::sameCall(lastLinkA_, s.to) && vd::sameCall(lastLinkB_, s.frm)));
      if (!same) {
        LinkHeard l; snprintf(l.a, sizeof l.a, "%s", s.frm); snprintf(l.b, sizeof l.b, "%s", s.to); l.rssi = h.rssi; l.snr = h.snr; l.at = now;
        if (linkHead_ - linkTail_ >= 4) linkTail_++;
        linkQ_[linkHead_ % 4] = l; linkHead_++;
        snprintf(lastLinkA_, sizeof lastLinkA_, "%s", s.frm); snprintf(lastLinkB_, sizeof lastLinkB_, "%s", s.to); lastLinkAt_ = now;
      }
    }
  }
  void onObjPhone(const uint8_t* f, size_t n) {
    mesh::ObjPhone o; if (!mesh::decodeObjPhone(f, n, &o)) return;
    char me[kMaxCall + 1]; memcpy(me, call_, callLen_); me[callLen_] = 0;
    if (strcasecmp(o.to, me) != 0) return;                                   // non e' per me
    if (ophHead_ - ophTail_ >= 4) ophTail_++;
    ObjPhoneHeard& h = oph_[ophHead_ % 4]; snprintf(h.from, sizeof h.from, "%s", o.frm); h.crc = o.crc; ophHead_++;
  }
  void onBeaconPosition(const uint8_t* f, size_t n, double now, double rssi, double snr) {
    PosHeard h;
    if (!mesh::decodeBeaconPosition(f, n, h.call, h.pos)) return;
    h.rssi = static_cast<float>(rssi); h.snr = static_cast<float>(snr); h.rung = link_.rung; h.at = now;
    if (posHead_ - posTail_ >= kPosQ) posTail_++;
    posQ_[posHead_ % kPosQ] = h; posHead_++; posCount_++;
  }
  void onBeacon(const uint8_t* f, size_t n, double now) {
    mesh::BeaconTime b;
    if (!mesh::decodeBeaconTime(f, n, &b)) return;
    { const size_t cl = strlen(b.call); if (cl >= 2 && b.call[cl - 2] == '/' && toupper(b.call[cl - 1]) == 'N') { nodeBeaconAt_ = now; nodeBeacons_++; } }      // BEACON di un NODO (nominativo con /N) a R10: la mobile in Dati sa che c'e' un nodo (posizione automatica, 17/12/2026)
    // Finestra dati di un nodo (14/12/2026): se e' aperta adesso (winIn = 0) e il nostro HELLO sta aspettando il tentativo dopo, lo si fa partire subito: il nodo ascolta i dati solo per pochi secondi.
    if (b.hasWindow && b.winIn == 0 && b.winLen >= 3 && snd_ && snd_->helloWaiting() && ex_.st == Exec::Timer) {
      ex_.deadline = now + 0.3 + radio_->random() * 0.4; windowHurry_++;
    }
    if (!clock_ || !b.hasTime) return;
    if (onBeaconTime(*clock_, b, frameAirtimeS(link_.rung, static_cast<int>(n)) * 1000.0, ppLocalMs(now))) beaconsAdopted_++;
  }
  void sendBeacon(double now) {
    uint8_t* buf = beaconBuf_; size_t len; uint64_t utc; uint16_t sg; uint8_t hp;
    if (clock_ && beaconTimeToSend(*clock_, ppLocalMs(now), &utc, &sg, &hp)) len = mesh::encBeaconTime(buf, 16, beaconCall_, utc, sg, hp);
    else len = mesh::encBeacon(buf, 16, beaconCall_);
    beaconAt_ = now + beaconInterval_ + (radio_->random() * 2.0 - 1.0) * 3.0;
    if (len == 0) return;
    beaconsSent_++;
    startTx(buf, len, Tx::Beacon);
  }
  // ----- avvio del ping-pong (macchine a stati) -----
  enum class Su { None, S_Offer, S_OfferTx, S_Collect, S_Group, S_GroupTx, S_Start, R_Armed, R_Delay, R_Hello, R_HelloTx, R_HelloWait, R_Offer, R_OfferTx, R_OfferWait, D_Armed, Failed };
  static constexpr double kSetupPerRelayS = 10.0;     // tempo riservato a ogni ripetitore per aprire la sessione (HELLO e OFFER a R10: circa 8 s senza perdite); a turno, cosi' non si scontrano
  static constexpr int kSetupTries = 4;
  uint8_t* sbuf() { return setupBuf_; }
  void suSend(const uint8_t* f, size_t n) { memcpy(setupBuf_, f, n); startTx(setupBuf_, n, Tx::Setup); }
  double suAirS(size_t n) const { return frameAirtimeS(link_.rung, static_cast<int>(n)); }
  void suFail() { su_ = Su::Failed; suAt_ = -1; }
  size_t suBuildOffer(uint16_t sess, const uint8_t* opts, size_t on, uint8_t* out, size_t cap, bool relayToD) {
    (void)relayToD;
    if (relayToD) {
      uint16_t layers[kMaxLayers]; const int nl = rx_.offerLayers() < kMaxLayers ? rx_.offerLayers() : kMaxLayers;
      for (int i = 0; i < nl; i++) layers[i] = rx_.offerLayerEnd(i);
      return encOffer(out, cap, sess, call_, callLen_, 0, rx_.objSize(), kPiece, static_cast<uint16_t>(rx_.offerPieces()), 0, 0, layers, static_cast<size_t>(nl), rx_.offerCrc(), nullptr, opts, on);
    }
    return 0;
  }
  bool suOnRx(const uint8_t* f, size_t n, double now) {
    Msg m;
    const bool img = decode(f, n, &m);
    if (su_ == Su::S_Collect && img && m.type == ACCEPT && m.sess == sp_.sess) {
      const double start = now - suAirS(n);
      int sl = static_cast<int>(floor((start - suWinStart_) / suSlotLen_ + 0.5));
      if (sl < 0) sl = 0;
      if (sl < sp_.nRelays) suAccepted_ |= 1u << sl;
      return true;
    }
    if (su_ == Su::R_HelloWait && img && m.type == HELLO && m.reply && m.sess == suSessD_) { su_ = Su::R_Offer; suAt_ = now + kGuardS; return true; }
    if (su_ == Su::R_OfferWait && img && m.type == ACCEPT && m.sess == suSessD_) {
      su_ = Su::None; suAt_ = -1;
      startPingPongRelay(suCfg_, suIdx_, suSessD_);                       // sessione aperta: da qui il motore segue gli slot del GRUPPO
      return true;
    }
    if (su_ == Su::R_Armed && n > 2 && (f[0] >> 4) == mesh::kVersion && (f[0] & 15) == mesh::kTMesh && f[1] == mesh::kSubGroup) {
      mesh::Group g;
      if (!mesh::decodeGroup(f, n, &g) || g.mode != mesh::kModePingPong || !rx_.relayRole() || rx_.destCall()[0] == 0) return true;
      int idx = -1;
      char mine[kMaxCall + 1]; memcpy(mine, call_, callLen_); mine[callLen_] = 0;
      for (int i = 0; i < g.n; i++) { bool same = strlen(g.m[i].call) == callLen_; for (size_t k = 0; same && k < callLen_; k++) same = toupper(g.m[i].call[k]) == toupper(mine[k]); if (same && g.m[i].state == mesh::kAdmit) { idx = i; break; } }
      if (idx < 0) return true;
      suCfg_.make(static_cast<int>(rx_.objSize()), g.n, g.rung, g.guard10 * 0.01, static_cast<double>(g.start));
      for (int i = 0; i < g.n && i < pp::kMaxRelays; i++) { memset(suCfg_.rcall[i], 0, sizeof(suCfg_.rcall[i])); strncpy(suCfg_.rcall[i], g.m[i].call, 8); }
      suIdx_ = idx; suSessD_ = static_cast<uint16_t>(0x5200 + idx); suTries_ = 0; suTries2_ = 0;
      su_ = Su::R_Delay; suAt_ = now + 0.3 + idx * kSetupPerRelayS;        // a turno: ogni ripetitore apre la sua sessione nel suo tempo
      return true;
    }
    return false;
  }
  void suTxDone(double now) {
    switch (su_) {
      case Su::S_OfferTx: su_ = Su::S_Collect; suAccepted_ = 0; suWinStart_ = now + kGuardS; suSlotLen_ = suAirS(8) + kGuardS; suAt_ = suWinStart_ + sp_.nRelays * suSlotLen_ + kGuardS; break;
      case Su::S_GroupTx: if (suGroupLeft_ > 0) { su_ = Su::S_Group; suAt_ = now + 1.0; } else { su_ = Su::S_Start; suAt_ = suT0_ - 0.5 - suUtcOffset_; } break;
      case Su::R_HelloTx: su_ = Su::R_HelloWait; suAt_ = now + 2 * kGuardS + suAirS(40); break;
      case Su::R_OfferTx: su_ = Su::R_OfferWait; suAt_ = now + 2 * kGuardS + suAirS(12); break;
      default: break;
    }
  }
  // true se ha trasmesso (o deve tenere occupato il giro)
  bool suPoll(double now) {
    if (suAt_ > 0 && now < suAt_) return false;
    switch (su_) {
      case Su::S_Offer: {
        uint8_t o[112]; size_t on = 0;
        o[on++] = kOptDest; o[on++] = static_cast<uint8_t>(strlen(sp_.dest)); memcpy(o + on, sp_.dest, strlen(sp_.dest)); on += strlen(sp_.dest);
        const size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
        for (int i = 0; i < sp_.nRelays; i++) { const size_t l = strlen(sp_.relays[i]); o[on++] = static_cast<uint8_t>(l); memcpy(o + on, sp_.relays[i], l); on += l; }
        o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
        o[on++] = kOptRole; o[on++] = static_cast<uint8_t>(sp_.nRelays); for (int i = 0; i < sp_.nRelays; i++) o[on++] = 1;
        uint8_t fr[260];
        const size_t len = encOffer(fr, sizeof(fr), sp_.sess, call_, callLen_, 0, static_cast<uint32_t>(sp_.size), kPiece, static_cast<uint16_t>((sp_.size + kPiece - 1) / kPiece), 0, 0, sp_.layerEnds, static_cast<size_t>(sp_.nl), sp_.crc, nullptr, o, on);
        if (!len) { suFail(); return false; }
        su_ = Su::S_OfferTx; suAt_ = -1; suSend(fr, len); return true;
      }
      case Su::S_Collect: {                                              // finestra degli ACCEPT chiusa: chi ha risposto entra nel GRUPPO
        mesh::Member mem[8]; int cnt = 0;
        for (int i = 0; i < sp_.nRelays; i++) if (suAccepted_ >> i & 1) { memset(mem[cnt].call, 0, sizeof(mem[cnt].call)); strncpy(mem[cnt].call, sp_.relays[i], 8); mem[cnt].state = mesh::kAdmit; mem[cnt].turn = static_cast<uint8_t>(cnt); cnt++; }
        if (!cnt) { suFail(); return false; }
        suMembers_ = cnt;
        const double airGroup = suAirS(19 + 7 * static_cast<size_t>(cnt));
        const double utcNow = ppUtcS(now);
        const double settle = 2 * (airGroup + 1.0) + cnt * kSetupPerRelayS + 3.0;
        suT0_ = ceil(utcNow + settle); suUtcOffset_ = utcNow - now;
        suCfg_.make(static_cast<int>(sp_.size), cnt, sp_.rung, sp_.guardS, suT0_);
        for (int i = 0; i < cnt; i++) { memset(suCfg_.rcall[i], 0, sizeof(suCfg_.rcall[i])); strncpy(suCfg_.rcall[i], mem[i].call, 8); }
        suCfg_.sessS = sp_.sess;
        uint8_t fr[260];
        const size_t len = mesh::encGroup(fr, sizeof(fr), 0xBEEF, 1, static_cast<uint8_t>(sp_.rung), static_cast<uint16_t>(suCfg_.K), static_cast<uint8_t>(suCfg_.k * kPiece), 0, static_cast<uint32_t>(suT0_), mem, cnt,
                                          mesh::kModePingPong, static_cast<uint32_t>(sp_.guardS * 1000.0 + 0.5), 0);
        if (!len) { suFail(); return false; }
        suGroupLeft_ = 2;
        su_ = Su::S_GroupTx; suAt_ = -1; suGroupLeft_--; suSend(fr, len); memcpy(suGroupBuf_, fr, len); suGroupLen_ = len; return true;
      }
      case Su::S_Group: suGroupLeft_--; su_ = Su::S_GroupTx; suAt_ = -1; suSend(suGroupBuf_, suGroupLen_); return true;
      case Su::S_Start: {
        const double utcNow = ppUtcS(now);
        if (utcNow < suT0_ - 0.5) { suAt_ = now + (suT0_ - 0.5 - utcNow); return false; }
        su_ = Su::None; suAt_ = -1;
        startPingPongS(suCfg_, sp_.obj, sp_.size);
        return false;
      }
      case Su::R_Delay: su_ = Su::R_Hello; suAt_ = -1; return false;
      case Su::R_Hello: {
        if (++suTries_ > kSetupTries) { suFail(); return false; }
        uint8_t o[16]; size_t on = 0; const char* d = rx_.destCall();
        o[on++] = kOptDest; o[on++] = static_cast<uint8_t>(strlen(d)); memcpy(o + on, d, strlen(d)); on += strlen(d);
        uint8_t fr[120];
        const size_t len = encHello(fr, sizeof(fr), suSessD_, call_, callLen_, sx1262_, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, o, on);
        su_ = Su::R_HelloTx; suAt_ = -1; suSend(fr, len); return true;
      }
      case Su::R_HelloWait: su_ = Su::R_Hello; suAt_ = -1; return false;                       // nessuna risposta: nuovo tentativo
      case Su::R_Offer: {
        if (++suTries2_ > kSetupTries) { suFail(); return false; }
        uint8_t o[24]; size_t on = 0; const char* d = rx_.destCall();
        o[on++] = kOptDest; o[on++] = static_cast<uint8_t>(strlen(d)); memcpy(o + on, d, strlen(d)); on += strlen(d);
        o[on++] = kOptPp; o[on++] = 3; o[on++] = static_cast<uint8_t>(suCfg_.m); o[on++] = static_cast<uint8_t>(suCfg_.guard * 100.0 + 0.5); o[on++] = static_cast<uint8_t>(suCfg_.rung);
        uint8_t fr[260];
        const size_t len = suBuildOffer(suSessD_, o, on, fr, sizeof(fr), true);
        if (!len) { suFail(); return false; }
        su_ = Su::R_OfferTx; suAt_ = -1; suSend(fr, len); return true;
      }
      case Su::R_OfferWait: su_ = Su::R_Offer; suAt_ = -1; return false;
      case Su::D_Armed: {
        if (rx_.ppRelays() <= 0) return false;
        if (dFirstAt_ < 0) dFirstAt_ = now;
        if (rx_.ppSessions() >= rx_.ppRelays() || now - dFirstAt_ > rx_.ppRelays() * kSetupPerRelayS + 10.0) {
          if (reply_.pending) return false;                                // prima l'ACCEPT dell'ultimo ripetitore, poi si cambia gradino
          ppe::Cfg c; c.make(static_cast<int>(rx_.objSize()), rx_.ppRelays(), rx_.ppRung(), rx_.ppGuardMs() / 1000.0, 0.0);
          su_ = Su::None; startPingPongD(c);
        }
        return false;
      }
      default: return false;
    }
  }
  enum class Pp { None, S, Relay, D };
  uint32_t ppLocalMs(double now) const { return static_cast<uint32_t>(llround((now + clockOff_) * 1000.0)); }
  double ppUtcS(double now) const { return ppRole_ == Pp::D || !clock_ ? now : static_cast<double>(clock_->utcMs(ppLocalMs(now))) / 1000.0; }
  void endPp() {
    if (ppRole_ == Pp::S) reinterpret_cast<ppe::PpS*>(ppMem_)->~PpS();
    else if (ppRole_ == Pp::Relay) reinterpret_cast<ppe::PpRelay*>(ppMem_)->~PpRelay();
    else if (ppRole_ == Pp::D) reinterpret_cast<ppe::PpD*>(ppMem_)->~PpD();
    ppRole_ = Pp::None;
  }
  void ppOnRx(const uint8_t* f, size_t n, double now) {
    const double u = ppUtcS(now);
    if (ppRole_ == Pp::S) reinterpret_cast<ppe::PpS*>(ppMem_)->onRx(f, n, u);
    else if (ppRole_ == Pp::Relay) reinterpret_cast<ppe::PpRelay*>(ppMem_)->onRx(f, n, u);
    else reinterpret_cast<ppe::PpD*>(ppMem_)->onRx(f, n, u);
  }
  void ppPoll(double now) {
    if (txBusy_ || !pingPongClockOk(now)) return;
    const double u = ppUtcS(now) + 0.0005;                          // mezzo millisecondo di tolleranza sull'arrotondamento dell'ora
    ppe::Tx tx;
    bool go = false;
    if (ppRole_ == Pp::S) go = reinterpret_cast<ppe::PpS*>(ppMem_)->poll(u, &tx);
    else if (ppRole_ == Pp::Relay) go = reinterpret_cast<ppe::PpRelay*>(ppMem_)->poll(u, &tx);
    else go = reinterpret_cast<ppe::PpD*>(ppMem_)->poll(u, &tx);
    if (go && tx.len) startTx(tx.buf, tx.len, Tx::Sender);
  }
  double ppNextWake(double now, double w) const {
    if (txBusy_) return w;
    if (!pingPongClockOk(now)) return w;                            // controlla spesso finche' l'orologio non e' buono
    double nu = 0;
    if (ppRole_ == Pp::S) nu = reinterpret_cast<const ppe::PpS*>(ppMem_)->next();
    else if (ppRole_ == Pp::Relay) nu = reinterpret_cast<const ppe::PpRelay*>(ppMem_)->next();
    else { nu = reinterpret_cast<const ppe::PpD*>(ppMem_)->next(); if (nu > 1e17) return w; return nu < now ? now + 0.001 : (nu < w ? nu : w); }
    const double d = nu - ppUtcS(now);
    const double t = now + (d < 0.001 ? 0.001 : d);
    return t < w ? t : w;
  }
  struct Rep { enum Kind { None, Frame, Status, Probe }; };
  struct Pending { bool pending = false; Rep::Kind kind = Rep::None; double at = 0; uint8_t buf[64]; size_t len = 0; int rungAfter = -1; };
  enum class Tx { None, Reply, Sender, Text, Beacon, Setup };

  static bool isForSender(const Msg& m) { return m.type == PROBE_REPORT || m.type == MODE_ACK || m.type == ACCEPT || m.type == STATUS || (m.type == HELLO && m.reply); }
  // CQ di gruppo: attesa fino al mio slot (0 nell'invio punto-punto). Lo slot dura il frame di risposta piu' lungo previsto + guardia.
  double slotDelay(int replyType) const {
    const int sl = rx_.replySlot();
    if (sl <= 0) return 0.0;
    size_t b = 0;
    switch (replyType) { case HELLO: b = 30; break; case ACCEPT: case MODE_ACK: b = 8; break; case PROBE_REPORT: b = 12; break; case STATUS: b = 24; break; default: return 0.0; }
    return sl * (frameAirtimeS(link_.rung, b) + kGuardS);
  }
  static size_t slotBytes(int type) { switch (type) { case HELLO: return 30; case PROBE_REPORT: return 12; case STATUS: return 24; default: return 8; } }
  // CQ di gruppo: finito di trasmettere, il mittente ascolta `nslots` slot (ognuno: frame di risposta piu' lungo previsto + guardia)
  void startCollect(double now, int expectType, int nslots) {
    (void)now;
    ans_ = Answer(); ans_.kind = Answer::Slots;
    ex_.st = Exec::GCollect; ex_.expect = static_cast<uint8_t>(expectType);
    ex_.winStart = lastTxEnd_ + kGuardS;
    ex_.slotLen = frameAirtimeS(link_.rung, static_cast<int>(slotBytes(expectType))) + kGuardS;
    ex_.act.nslots = nslots;
    ex_.deadline = ex_.winStart + nslots * ex_.slotLen + kGuardS;
  }
  double replyWait() const { return 2 * kGuardS + frameAirtimeS(link_.rung, 48); }
  double idleData() const { return frameAirtimeS(link_.rung, maxFrame(link_.rung, sx1262_)) + 2 * kGuardS; }
  double idleProbe() const { return frameAirtimeS(link_.rung, kProbeBytes) + 2 * kGuardS; }
  void setRung(int r) { link_.rung = r; radio_->setRung(r); }

  void linkTick(double now) {
    uint8_t order[kMaxCalendar];
    int n;
    if (snd_ && !snd_->finished()) n = snd_->scanOrderOrRendezvous(order); else n = rx_.scanOrder(order);
    LinkEvent ev[4];
    const int before = link_.rung;
    link_.tick(now, order, n, true, ev);
    if (link_.rung != before) radio_->setRung(link_.rung);
  }
  void scheduleFrame(const uint8_t* f, size_t n, double at, int rungAfter) {
    reply_.pending = true; reply_.kind = Rep::Frame; reply_.at = at; reply_.len = n > sizeof(reply_.buf) ? sizeof(reply_.buf) : n; reply_.rungAfter = rungAfter;
    memcpy(reply_.buf, f, reply_.len);
  }
  void scheduleReport(Rep::Kind k, double at) {
    if (reply_.pending && reply_.kind == Rep::Frame) return;     // una risposta a una richiesta ha la precedenza
    reply_.pending = true; reply_.kind = k; reply_.at = at; reply_.rungAfter = -1;
    if (k == Rep::Status) dataIdleAt_ = -1; else probeIdleAt_ = -1;
  }
  void idleTimers(double now) {
    // CQ di gruppo: chi ha perso l'ultimo frame tace (fuori dal suo slot si scontrerebbe con gli altri): ci pensa la ripetizione del mittente
    if (dataIdleAt_ > 0 && now >= dataIdleAt_) { dataIdleAt_ = -1; if (rx_.replySlot() < 0 && rx_.windowHeard()) scheduleReport(Rep::Status, now); }
    if (probeIdleAt_ > 0 && now >= probeIdleAt_) { probeIdleAt_ = -1; if (rx_.replySlot() < 0 && rx_.probesHeard()) scheduleReport(Rep::Probe, now); }
  }
  void sendReply(double now) {
    (void)now;
    size_t n = reply_.len;
    if (reply_.kind == Rep::Status) n = rx_.status(reply_.buf, sizeof(reply_.buf));
    else if (reply_.kind == Rep::Probe) n = rx_.probeReport(reply_.buf, sizeof(reply_.buf));
    if (n > 0 && rx_.abortRequested() && (reply_.kind == Rep::Status || reply_.kind == Rep::Probe)) n = rx_.abortFrame(reply_.buf, sizeof(reply_.buf));       // il nodo deve lasciare R10 per la voce: l'ABORT prende il posto della risposta
    reply_.pending = false;
    if (n == 0) return;
    startTx(reply_.buf, n, Tx::Reply);
  }
  void startTx(const uint8_t* f, size_t n, Tx kind) {
    txKind_ = kind;
    txBusy_ = true;
    if (!radio_->transmit(f, n)) { txBusy_ = false; txKind_ = Tx::None; }   // la radio non ha accettato: il protocollo se ne accorge dai tempi
  }

  // ----- il mittente -----
  void begin(const Action& a, double now) {
    ex_.act = a;
    switch (a.kind) {
      case Action::None: ex_.st = Exec::Idle; break;
      case Action::Exchange: ex_.st = Exec::Sending; ex_.triesLeft = a.tries; ex_.expect = a.expect; ex_.notBefore = now; break;
      case Action::ModeSet: ex_.st = Exec::Sending; ex_.triesLeft = 1; ex_.expect = MODE_ACK; ex_.notBefore = now; break;
      case Action::Probe: case Action::Burst: ex_.st = Exec::Sending; ex_.sent = 0; ex_.notBefore = now; break;
      case Action::GExchange: ex_.st = Exec::Sending; ex_.triesLeft = 1; ex_.expect = a.expect; ex_.notBefore = now; break;
      case Action::GModeSet: ex_.st = Exec::Sending; ex_.triesLeft = 1; ex_.expect = MODE_ACK; ex_.notBefore = now; break;
      case Action::GProbe: ex_.st = Exec::Sending; ex_.sent = 0; ex_.notBefore = now; break;
      case Action::GStatus: startCollect(now, STATUS, a.nslots); break;
      case Action::Status: ex_.st = Exec::WaitReply; ex_.expect = STATUS; ex_.deadline = now + idleData() + replyWait(); break;
      case Action::Wait: ex_.st = Exec::Timer; ex_.deadline = now + a.seconds; break;
      case Action::Rand: ans_ = Answer(); ans_.kind = Answer::Rnd; ans_.rnd = radio_->random(); ex_.st = Exec::Resume; break;
      case Action::SetRung: setRung(a.target); ans_ = Answer(); ex_.st = Exec::Resume; break;
      case Action::HoldClear: link_.hold = false; ans_ = Answer(); ex_.st = Exec::Resume; break;
      case Action::Legacy: default: ans_ = Answer(); ex_.st = Exec::Resume; break;       // la vecchia ricerca a R10 non esiste nel firmware
    }
  }
  void driveSender(double now) {
    for (int guard = 0; guard < 16; guard++) {
      switch (ex_.st) {
        case Exec::Resume: {
          const Action a = snd_->resume(ans_, now, link_.rung, link_.lost);
          ans_ = Answer();
          begin(a, now);
          if (snd_->finished()) { ex_.st = Exec::Idle; return; }
          continue;
        }
        case Exec::Sending: {
          if (now < ex_.notBefore) return;
          uint8_t buf[260];
          size_t n = 0;
          if (ex_.act.kind == Action::Exchange || ex_.act.kind == Action::ModeSet || ex_.act.kind == Action::GExchange || ex_.act.kind == Action::GModeSet) { memcpy(buf, ex_.act.frame, ex_.act.len); n = ex_.act.len; }
          else {
            const FrameRes fr = snd_->frameAt(ex_.act, ex_.sent, buf, sizeof(buf), &n);
            if (fr == FR_PENDING) { ex_.notBefore = now + kPendingRetryS; return; }      // i byte non sono ancora arrivati dal telefono
            if (fr == FR_ERR) { ans_ = Answer(); ex_.st = Exec::Resume; continue; }
          }
          if (ex_.act.kind == Action::Probe || ex_.act.kind == Action::Burst || ex_.act.kind == Action::GProbe) ex_.sent++;
          startTx(buf, n, Tx::Sender);
          return;
        }
        case Exec::WaitReply:
          if (now < ex_.deadline) return;
          if ((ex_.act.kind == Action::Exchange || ex_.act.kind == Action::ModeSet) && --ex_.triesLeft > 0) {
            ex_.st = Exec::Sending; ex_.notBefore = now + kGuardS;      // un altro tentativo dopo una commutazione
            return;
          }
          ans_ = Answer();                                                 // nessuna risposta
          ex_.st = Exec::Resume;
          continue;
        case Exec::GCollect:
          if (now < ex_.deadline) return;
          ex_.st = Exec::Resume;                                          // ans_ porta le risposte sentite (anche nessuna)
          continue;
        case Exec::Timer:
          if (now < ex_.deadline) return;
          ans_ = Answer();
          ex_.st = Exec::Resume;
          continue;
        default: return;
      }
    }
  }

  Radio* radio_;
  Store* store_;
  UtcClock* clock_ = nullptr;
  double clockOff_ = 0, ppGuardMs_ = 0;
  Pp ppRole_ = Pp::None;
  Su su_ = Su::None;
  PpGroupParams sp_;
  char spCalls_[8][9] = {}, spDest_[13] = {};
  uint8_t setupBuf_[260], suGroupBuf_[200];
  size_t suGroupLen_ = 0;
  int suGroupLeft_ = 0, suMembers_ = 0, suIdx_ = 0, suTries_ = 0, suTries2_ = 0;
  uint32_t suAccepted_ = 0;
  double suAt_ = -1, suWinStart_ = 0, suSlotLen_ = 0, suT0_ = 0, suUtcOffset_ = 0, dFirstAt_ = -1;
  uint16_t suSessD_ = 0;
  ppe::Cfg suCfg_;
  uint8_t textBuf_[200];
  size_t textLen_ = 0;
  int textLeft_ = 0;
  double textAt_ = 0;
  TextDedupe textDedupe_;
  mesh::Testo lastText_;
  double lastTextRssi_ = 0, lastTextSnr_ = 0;
  uint32_t windowHurry_ = 0;
  uint32_t textCount_ = 0, beaconsSent_ = 0, beaconsAdopted_ = 0, nodeBeacons_ = 0;
  double nodeBeaconAt_ = -1e9;
  static constexpr uint32_t kPosQ = 8;
  LinkHeard linkQ_[4]; uint32_t linkHead_ = 0, linkTail_ = 0; char lastLinkA_[9] = "", lastLinkB_[9] = ""; double lastLinkAt_ = -1e9;
  static constexpr double kLinkDedupS = 30.0;
  struct ObjPhoneHeard { char from[9]; uint32_t crc; }; ObjPhoneHeard oph_[4]; uint32_t ophHead_ = 0, ophTail_ = 0;
  PosHeard posQ_[kPosQ]; uint32_t posHead_ = 0, posTail_ = 0, posCount_ = 0;
  bool beaconOn_ = false;
  char beaconCall_[9] = {0};
  uint8_t beaconBuf_[16];
  double beaconInterval_ = 30.0, beaconAt_ = 0;
  // Il motore del ping-pong (circa 9 KB) e il mittente (circa 12 KB) si allocano sullo heap solo quando servono (prima stavano dentro la Station: 27 KB sempre occupati; la RAM della T3 e' al limite, 04/12/2026)
  static constexpr size_t kPpMem = sizeof(ppe::PpS) > sizeof(ppe::PpRelay) ? sizeof(ppe::PpS) : sizeof(ppe::PpRelay);
  static_assert(alignof(ppe::PpS) <= 8 && alignof(ppe::PpRelay) <= 8 && alignof(ppe::PpD) <= 8 && alignof(Sender) <= 8, "l'allocazione sullo heap dell'ESP32 e' allineata a 8 byte");
  unsigned char* ppMem_ = nullptr;
  void ppEnsure() { if (!ppMem_) ppMem_ = new unsigned char[kPpMem]; }
  bool sx1262_, tcxo_;
  int window_;
  uint16_t unsupported_;
  double khz_;
  uint8_t call_[kMaxCall + 1];
  size_t callLen_ = 0;
  Link link_;
  Receiver rx_;
  bool viaSend_ = false;
  Sender* snd_ = nullptr;
  MemSource mem_{nullptr, 0};
  Exec ex_;
  Answer ans_;
  Pending reply_;
  bool txBusy_ = false;
  double lastRssi_ = 0, lastSnr_ = 0, lastRxAt_ = -1e9;
  uint32_t rxFrames_ = 0;
  Tx txKind_ = Tx::None;
  double dataIdleAt_ = -1, probeIdleAt_ = -1, lastTxEnd_ = 0;
};

}  // namespace img
}  // namespace v3
