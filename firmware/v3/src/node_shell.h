// GUSCIO del NODO (06/12/2026, Road1/Road10/Road11/Road12 della roadmap del nodo): mette insieme il risponditore (node_responder.h), l'archivio logico con i ritentativi (node_store.h) e il dialogo in voce
// (data_request.h) e decide che cosa fa il nodo a ogni istante. NON tocca hardware: la radio, la SD, la rete e il tempo li mette il firmware dietro l'interfaccia `Ports`; qui c'e' solo la logica,
// provata sul PC con porte finte (tests/test_node_shell.cpp). STUDIO: nessuna parte e' stata eseguita su una scheda.
//
// Una cosa per volta (la radio e' una): Idle -> Ask (richiesta in voce alla destinataria a nome del mittente) -> SendLocal (l'oggetto dalla SD alla destinataria) | Fwd (all'altro nodo, via rete o radio)
// | CqAnn -> CqSend (avviso in voce, poi un solo CQ). La voce ha sempre la precedenza: ogni testo parte solo con la voce libera. Un oggetto che arriva dalla rete (inbound) si consegna solo qui e non si
// inoltra mai piu'; la destinataria che dice NO viene riavvisata dopo 10 minuti; a consegna avvenuta l'altro nodo lo sa («notifyDelivered») e il nodo di origine avvisa il mittente appena lo risente.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "data_request.h"
#include "node_responder.h"
#include "node_store.h"
#include "position.h"

namespace v3 {
namespace node {

enum class Res : uint8_t { Pending, Ok, Fail };

// Tutto quello che il nodo chiede al firmware. Un'operazione lunga si avvia e poi se ne chiede l'esito (Pending finche' dura).
struct Ports {
  virtual ~Ports() {}
  virtual bool voiceBusy() = 0;                                   // una voce V2 e' in corso: non si trasmette
  virtual bool sendText(const char* t) = 0;                       // testo V2 con la voce del nodo; false = non partito (canale occupato), si ritenta
  virtual bool online() = 0;                                      // Internet e reflector raggiungibili
  virtual uint64_t sdFree() = 0;                                  // byte liberi dell'ARCHIVIO (SD tolta l'area OTA)
  virtual uint64_t archiveTotal() = 0;                            // capacita' dell'archivio
  virtual void removeObject(uint16_t id) = 0;                     // cancella l'oggetto dalla SD
  // Un oggetto e' arrivato: chi lo sa fare salva sulla SD, accanto al file, chi l'ha mandato, a chi va e di che tipo (la memoria dell'archivio si perde al riavvio, il file no). Di base niente.
  virtual void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) { (void)id; (void)from; (void)fin; (void)size; (void)kind; (void)inbound; (void)radioOnly; }
  virtual void dataListen(const char* peer) = 0;                  // la radio passa ai dati ad ascoltare la sessione di `peer` ("" = un CQ)
  virtual void dataStop() = 0;                                    // torna alla voce
  virtual void sendObject(uint16_t id, const char* to) = 0;       // trasmette l'oggetto dalla SD ai dati: `to` = la destinataria, "" = un CQ (una sola volta)
  virtual Res sendResult() = 0;
  // Dopo un CQ di gruppo trasmesso dal nodo: le stazioni rimaste senza oggetto, la meglio sentita per prima e poi la peggio sentita (0-2; di base nessuna). Il guscio le ritenta una alla volta.
  virtual int cqRetryTargets(char (*out)[13]) { (void)out; return 0; }
  virtual void abortSend() {}                                     // lascia perdere l'invio dati in corso (consegna a mano senza risposta): la radio torna alla voce
  virtual bool sendPeerKnown() { return true; }                   // la destinataria ha risposto all'HELLO
  // Avviso a R10 (13/12/2026): la destinataria in modo Dati ascolta a R10 e non sente un testo a R5. noticeR10(true) tiene la radio sui dati; con la radio pronta sendTextR10 manda il testo (due copie)
  // e takeTextR10 restituisce i testi sentiti (le risposte). Di base nulla: il nodo chiama solo a R5.
  virtual void noticeR10(bool on) { (void)on; }
  virtual bool noticeR10Ready() { return false; }
  virtual bool sendTextR10(const char* t) { (void)t; return false; }
  virtual bool takeTextR10(char* out, size_t cap) { (void)out; (void)cap; return false; }
  virtual void forward(const char* from, const char* fin, uint16_t id, uint32_t size, bool viaNet) = 0;   // verso l'altro nodo: reflector se viaNet, altrimenti radio (mesh, GRUPPO, 2,4 GHz)
  virtual Res forwardResult() = 0;
  virtual void notifyDelivered(const char* from, const char* fin) = 0;     // all'altro nodo: la destinataria ha scaricato l'oggetto di `from`
};

constexpr double kAskAgainS = 600.0;       // la destinataria ha detto NO: la si riavvisa fra 10 minuti
constexpr double kFwdTimeoutS = 120.0;       // un inoltro che non risponde entro 2 minuti si considera fallito (il prossimo tentativo e' gia' in calendario)
constexpr double kR10WaitS = 45.0, kR10RetryS = 20.0, kR10TryS = 25.0;       // avviso a R10: un testo dura circa 3 s e chi risponde decide con calma (la ripetizione non deve cadere sulla risposta); 25 s per passare ai dati
constexpr double kGoDelayS = 2.5;           // pausa fra il SI della destinataria e l'HELLO del nodo (la stessa che usa la mobile verso il nodo)
constexpr double kHelloGiveUpS = 90.0;       // dopo il SI: se in 90 s la destinataria non risponde all'HELLO si lascia perdere (la radio torna alla voce). Un mobile in voce che passa ai dati si riavvia: servono una decina di secondi
constexpr double kSendTimeoutS = 1800.0;     // una trasmissione dati dalla SD non oltre mezz'ora (64 kB al gradino piu' lento sono circa 20 minuti)
constexpr double kHeardS = 600.0;          // una mobile si considera «sotto il nodo» per 10 minuti dall'ultimo ascolto (come la rubrica del reflector)

inline size_t encodeDeliveredText(char* out, size_t cap, const char* to, const char* fin) { return static_cast<size_t>(std::snprintf(out, cap, "%s: consegnato a %s", to, fin)); }
inline size_t encodeExpiredText(char* out, size_t cap, const char* to, const char* fin) { return static_cast<size_t>(std::snprintf(out, cap, "%s: scaduto per %s", to, fin)); }

// Il nominativo del nodo e' SEMPRE «<nominativo>/N» (decisione del 06/12/2026): se chi configura scrive solo IU5HJU il «/N» si aggiunge da solo; se lo scrive gia' non si raddoppia. Il nominativo compatto dei frame V3
// e' di 8 caratteri al massimo: restano 6 per la base (lettere e cifre, almeno 3). Ritorna false se non ci sta (per esempio un nominativo di 7 caratteri o con un suffisso come /P).
inline bool makeNodeCall(const char* in, char* out, size_t cap) {
  char b[16]; size_t n = 0;
  for (const char* p = in; *p && n < sizeof(b) - 1; p++) { if (*p == ' ') continue; b[n++] = static_cast<char>((*p >= 'a' && *p <= 'z') ? *p - 32 : *p); }
  b[n] = 0;
  if (n >= 2 && b[n - 2] == '/' && b[n - 1] == 'N') { n -= 2; b[n] = 0; }
  if (n < 3 || n > 6 || cap < n + 3) return false;
  for (size_t i = 0; i < n; i++) if (!((b[i] >= 'A' && b[i] <= 'Z') || (b[i] >= '0' && b[i] <= '9'))) return false;
  std::snprintf(out, cap, "%s/N", b);
  return true;
}

class Shell {
 public:
  enum class Act : uint8_t { Idle, Ask, GoWait, SendLocal, Fwd, CqAnn, CqSend };
  Shell(const char* call, Ports* p) : call_(), p_(p), resp_(call) { std::snprintf(call_, sizeof(call_), "%s", call); }

  // ---- eventi dalla radio e dalla rete ----
  // Un testo V2 sentito (anche le risposte alle nostre richieste).
  void onText(const char* text, double now) {
    dr::Msg m;
    if (dr::parse(text, &m) && m.type == dr::Type::Reply && act_ == Act::Ask) { asker_.onReply(m); return; }
    resp_.onText(text, now, caps());
  }
  // Una mobile e' stata sentita (qualunque frame): rubrica e tentativi sugli eventi.
  void onHeard(const char* call, double now) {
    int free_ = -1, same = -1;
    for (int i = 0; i < kHeardN; i++) { if (!heard_[i].call[0]) { if (free_ < 0) free_ = i; } else if (dr::sameCall(heard_[i].call, call)) same = i; }
    int k = same >= 0 ? same : (free_ >= 0 ? free_ : oldestHeard());
    std::snprintf(heard_[k].call, sizeof(heard_[k].call), "%s", call); heard_[k].t = now;
    store_.event(nodestore::Ev::HeardRecipient, call, now);
    store_.event(nodestore::Ev::HeardSender, call, now);
  }
  // BEACON di posizione di una mobile sentito a R10 (18/12/2026, docs/copertura-nodi-v3.md §7 punto 1): il nodo tiene chi, dove, RSSI, SNR, gradino e ora. Per ora SOLO raccolti (nessun invio al reflector, nessuna
  // voce nei «sentiti»): il prossimo passo li legge con takeMobilePos().
  struct MobilePos { char call[9]; uint8_t pos7[7]; bool valid; bool fromGps; int32_t latE7, lonE7; float rssi, snr; int rung; double at; };
  void onMobilePosition(const char* call, const uint8_t* pos7, float rssi, float snr, int rung, double now) {
    MobilePos m; std::snprintf(m.call, sizeof(m.call), "%.8s", call);
    Position ps; m.valid = positionFromBlock(pos7, ps) && ps.valid; m.fromGps = ps.fromGps; m.latE7 = ps.latE7; m.lonE7 = ps.lonE7;
    std::memcpy(m.pos7, pos7, 7); m.rssi = rssi; m.snr = snr; m.rung = rung; m.at = now;
    if (posHead_ - posTail_ >= kPosQ) posTail_++;                         // piena: si perde la piu' vecchia
    posQ_[posHead_ % kPosQ] = m; posHead_++; posCount_++;
  }
  // Collegamento della voce diretta fra due mobili, sentito a R10 (19/12/2026): coda come quella delle posizioni, in attesa del reflector (REFL_COLLEGAMENTO)
  struct MobileLink { char a[9], b[9]; float rssi; double at; };
  void onMobileLink(const char* a, const char* b, float rssi, double now) {
    MobileLink l; std::snprintf(l.a, sizeof(l.a), "%.8s", a); std::snprintf(l.b, sizeof(l.b), "%.8s", b); l.rssi = rssi; l.at = now;
    if (linkHead_ - linkTail_ >= kLinkQ) linkTail_++;
    linkQ_[linkHead_ % kLinkQ] = l; linkHead_++; linkCount_++;
  }
  uint32_t mobileLinkCount() const { return linkCount_; }
  bool peekMobileLink(MobileLink* out) const { if (linkTail_ == linkHead_) return false; *out = linkQ_[linkTail_ % kLinkQ]; return true; }
  void dropMobileLink() { if (linkTail_ != linkHead_) linkTail_++; }
  uint32_t mobilePosCount() const { return posCount_; }
  bool peekMobilePos(MobilePos* out) const { if (posTail_ == posHead_) return false; *out = posQ_[posTail_ % kPosQ]; return true; }      // la guarda senza toglierla (si toglie con dropMobilePos quando e' partita)
  void dropMobilePos() { if (posTail_ != posHead_) posTail_++; }
  bool takeMobilePos(MobilePos* out) { if (posTail_ == posHead_) return false; *out = posQ_[posTail_ % kPosQ]; posTail_++; return true; }
  void onNetBack(double now) { store_.event(nodestore::Ev::NetBack, "", now); }
  // La destinataria chiede al nodo cio' che ha per lei.
  void onRecipientAsks(const char* call, double now) { store_.event(nodestore::Ev::RecipientAsks, call, now); }
  // Avviso dall'altro nodo: la destinataria ha scaricato.
  void onDeliveredNotice(const char* from, const char* fin, double now) { store_.deliveredNotice(from, fin, now); }
  // La sessione dati del risponditore e' cominciata (il mittente si e' fatto vivo), o e' finita male.
  void onSessionStarted() { resp_.sessionStarted(); }
  void onSessionFailed() { resp_.sessionEnded(false); }
  // HELLO «dati per il nodo» sentito (17/12/2026): il nodo a riposo apre l'ascolto dei dati per `from` senza il dialogo a R5.
  void onDataHello(const char* from, double now) { resp_.openOnHello(from, now, caps()); }
  bool dataOpen() const { return resp_.dataOpen(); }              // attesa dei dati (dopo un SI o un HELLO dati) o sessione dati in corso
  // Un oggetto e' arrivato sulla SD: da una mobile (sessione dati del risponditore) o dall'altro nodo (inbound, rete o radio). `fin` e' il destinatario finale (opzione 10); vuoto o il nodo stesso = per il nodo.
  bool onObjectReceived(const char* from, const char* fin, uint32_t size, uint8_t kind, uint16_t id, double now, bool inbound = false, bool radioOnly = false) {
    if (!inbound) resp_.sessionEnded(true, size);
    if (!fin[0] || dr::sameCall(fin, call_)) { p_->removeObject(id); if (!inbound) resp_.objectGone(from, size); return false; }      // per il nodo stesso: nessuna consegna a un'altra stazione (i comandi passano dal Sysop)
    while (p_->sdFree() < size) { const int v = store_.evictCandidate(); if (v < 0) break; release(v, false); }
    const int i = store_.add(from, fin, size, id, now, inbound);
    if (i < 0) { p_->removeObject(id); if (!inbound) resp_.objectGone(from, size); return false; }
    store_.setKind(i, kind); store_.setRadioOnly(i, radioOnly);
    p_->objectInfo(id, from, fin, size, kind, inbound, radioOnly);
    return true;
  }

  // ---- il giro del nodo ----
  void step(double now) {
    now_ = now;
    resp_.poll(now);
    syncListening();
    if (resp_.hasReply() && !p_->voiceBusy() && p_->sendText(resp_.replyText())) resp_.replySent(now);
    syncListening();
    switch (act_) {
      case Act::Ask: case Act::CqAnn: runAsk(now); return;
      case Act::GoWait: if (now >= goAt_) { const nodestore::Entry g = store_.entry(idx_); p_->sendObject(g.id, g.fin); act_ = Act::SendLocal; actAt_ = now; if (manual_) manualStage_ = Stage::Sending; } return;
      case Act::SendLocal: runSendLocal(now); return;
      case Act::Fwd: runFwd(now); return;
      case Act::CqSend: runCqSend(now); return;
      case Act::Idle: break;
    }
    if (resp_.phase() != nodedlg::Phase::Voice || resp_.hasReply()) return;
    if (resp_.idDue(now) && !p_->voiceBusy()) { char t[64]; resp_.idText(t, sizeof(t), now); p_->sendText(t); }
    nodestore::Action a;
    if (store_.poll(now, &a)) handle(a, now);
  }

  Act act() const { return act_; }
  // CHIAMATA DELLA DESTINATARIA (13/12/2026, logica dell'autore): il nodo non aspetta di sentire la destinataria. Prima le manda l'avviso a R5, come fa una mobile con il nodo («V3 N>B IMG 9KB A»):
  // la sua mobile, in voce, mostra la richiesta e con SI passa al modo Dati. Se a R5 non risponde nessuno, lo stesso avviso a R10 (la destinataria puo' essere gia' in modo Dati). Con il SI il nodo
  // comincia la negoziazione a R10 e manda l'immagine. Parte da sola a ogni tentativo dell'archivio (startCall(..., false)) e a mano dalla pagina di rete (deliverNow).
  enum class Manual : uint8_t { None, Working, Delivered, NoAnswer, Denied, Failed };
  enum class Stage : uint8_t { R5, R10, Sending };
  // Toglie un oggetto dall'archivio su richiesta della pagina web (17/12/2026, «Elimina» accanto a ogni foto): SD, voce dell'archivio e quota del mittente. Un oggetto che il nodo sta consegnando o inoltrando
  // adesso non si tocca (Busy). Un file che sulla SD c'e' ma l'archivio non ricorda (dopo un riavvio) si cancella lo stesso (NoObject = l'archivio non lo conosceva, il file e' stato tolto).
  enum class DropResult : uint8_t { Dropped, Orphan, Busy };
  DropResult dropObject(uint16_t id) {
    for (int i = 0; i < nodestore::Store::kN; i++) {
      const nodestore::Entry& e = store_.entry(i);
      if (e.st == nodestore::St::Free || e.id != id) continue;
      if (act_ != Act::Idle && idx_ == i) return DropResult::Busy;
      release(i, false);
      return DropResult::Dropped;
    }
    p_->removeObject(id);
    return DropResult::Orphan;
  }
  enum class DeliverStart : uint8_t { Started, NoObject, Busy, NoRecipient };
  DeliverStart deliverNow(uint16_t id, double now) {
    if (act_ != Act::Idle || resp_.phase() != nodedlg::Phase::Voice || resp_.hasReply()) return DeliverStart::Busy;
    for (int i = 0; i < nodestore::Store::kN; i++) {
      const nodestore::Entry& e = store_.entry(i);
      if ((e.st != nodestore::St::Stored && e.st != nodestore::St::Forwarded) || e.id != id) continue;       // anche uno gia' inoltrato via Internet: la destinataria puo' essere qui sotto
      if (!e.fin[0] || dr::sameCall(e.fin, "CQ") || dr::sameCall(e.fin, call_)) return DeliverStart::NoRecipient;
      startCall(i, now, true);
      return DeliverStart::Started;
    }
    return DeliverStart::NoObject;
  }
  Stage manualStage() const { return manualStage_; }
  void setColdCall(bool on) { coldCall_ = on; }
  void setCallR10(bool on) { callR10_ = on; }
  Manual manualState() const { return manualState_; }
  const char* manualFin() const { return manualFin_; }
  // Il destinatario finale dell'oggetto su cui il nodo sta lavorando (per l'OLED); vuoto se non sta consegnando.
  const char* currentFin() const { return (act_ != Act::Idle && idx_ >= 0) ? store_.entry(idx_).fin : ""; }
  nodedlg::Responder& responder() { return resp_; }
  nodestore::Store& store() { return store_; }
  // Le stazioni sentite negli ultimi 10 minuti (per l'annuncio al reflector): nominativi ed eta' in secondi. Ritorna quante.
  int heardList(char (*calls)[13], uint32_t* ageS, int cap, double now) const {
    int n = 0;
    for (int i = 0; i < kHeardN && n < cap; i++) if (heard_[i].call[0] && now - heard_[i].t <= kHeardS) { std::snprintf(calls[n], 13, "%s", heard_[i].call); ageS[n] = static_cast<uint32_t>(now - heard_[i].t); n++; }
    return n;
  }
  bool isHeard(const char* call, double now) const { for (int i = 0; i < kHeardN; i++) if (heard_[i].call[0] && dr::sameCall(heard_[i].call, call) && now - heard_[i].t <= kHeardS) return true; return false; }

 private:
  static constexpr int kHeardN = 16;
  struct Heard { char call[13] = ""; double t = 0; };
  nodedlg::Caps caps() { nodedlg::Caps c; c.sdFreeBytes = p_->sdFree(); c.archiveTotalBytes = p_->archiveTotal(); c.busy = act_ != Act::Idle; return c; }
  int oldestHeard() const { int k = 0; for (int i = 1; i < kHeardN; i++) if (heard_[i].t < heard_[k].t) k = i; return k; }
  void syncListening() {
    if (resp_.dataOpen() && !listening_) { p_->dataListen(resp_.peer()); listening_ = true; }
    else if (!resp_.dataOpen() && listening_) { p_->dataStop(); listening_ = false; }
  }
  // Libera un oggetto dall'archivio: SD e quota del mittente.
  void release(int i, bool keepForRetry = true) {
    const nodestore::Entry e = store_.entry(i);
    if (keepForRetry && cqRetry_.used && cqRetry_.id == e.id) {          // finita la prima stazione del reinvio: lo stesso oggetto va alla seconda
      const bool ok = store_.retarget(i, cqRetry_.fin, now_); cqRetry_ = CqRetry{};
      if (ok) return;
    }
    store_.drop(i); p_->removeObject(e.id);
    if (!e.inbound) resp_.objectGone(e.from, e.size);
  }
  void handle(const nodestore::Action& a, double now) {
    const int i = a.idx; const nodestore::Entry e = store_.entry(i);
    switch (a.type) {
      case nodestore::Action::TryForward:
        netTried_ = false;
        if (isHeard(e.fin, now)) { asker_.timing(dr::kAskWaitS, dr::kRetryS, dr::kTextTryS); asker_.begin(call_, e.fin, e.kind, e.size, now, e.from); r10_ = false; act_ = Act::Ask; idx_ = i; }
        else if (!e.inbound && !e.radioOnly && p_->online()) { netTried_ = true; startForward(i, now); }   // INTERNET PER PRIMO (25/12/2026, decisione dell'autore): la destinataria non e' sotto questo nodo, il reflector sa quale nodo l'ha sentita (memoria a 24 ore); se non la trova o fallisce, la si chiama in radio
        else if (coldCall_) startCall(i, now, false);                  // la destinataria non si e' fatta sentire: la si chiama (avviso a R5 e, se non risponde, a R10)
        else if (!e.inbound) startForward(i, now);
        break;
      case nodestore::Action::SendCq:
        asker_.begin(call_, "", e.kind, e.size, now); act_ = Act::CqAnn; idx_ = i;
        break;
      case nodestore::Action::ConfirmToSender: {
        char t[64]; encodeDeliveredText(t, sizeof(t), e.from, e.fin);
        if (!p_->voiceBusy() && p_->sendText(t)) release(i); else store_.reissue(i);
        break;
      }
      case nodestore::Action::ExpiredToSender: {
        if (!e.inbound) { char t[64]; encodeExpiredText(t, sizeof(t), e.from, e.fin); if (p_->voiceBusy() || !p_->sendText(t)) { store_.reissue(i); break; } }
        release(i);
        break;
      }
      default: break;
    }
  }
  void startCall(int i, double now, bool manual) {
    const nodestore::Entry e = store_.entry(i);
    asker_.timing(dr::kAskWaitS, dr::kRetryS, dr::kTextTryS); asker_.begin(call_, e.fin, e.kind, e.size, now, e.from); r10_ = false; act_ = Act::Ask; idx_ = i; actAt_ = now;
    manual_ = manual; manualStage_ = Stage::R5;
    if (manual) { manualState_ = Manual::Working; std::snprintf(manualFin_, sizeof(manualFin_), "%s", e.fin); }
  }
  void startForward(int i, double now) {
    const nodestore::Entry e = store_.entry(i);
    p_->forward(e.from, e.fin, e.id, e.size, p_->online() && !e.radioOnly); act_ = Act::Fwd; idx_ = i; actAt_ = now;     // NET spento nell'app (opzione 11): solo radio anche se il nodo e' online
  }
  void runAsk(double now) {
    if (const char* t = asker_.textToSend()) { if (r10_ ? p_->sendTextR10(t) : (!p_->voiceBusy() && p_->sendText(t))) asker_.textSent(now); }
    if (r10_) { char b[120]; while (p_->takeTextR10(b, sizeof(b))) { dr::Msg m; if (dr::parse(b, &m)) asker_.onReply(m); } }       // le risposte a R10 arrivano dai dati
    const dr::Asker::St st = asker_.poll(now);
    const int i = idx_;
    const nodestore::Entry e = store_.entry(i);
    if (st == dr::Asker::St::Go) {
      if (act_ == Act::CqAnn) { p_->sendObject(e.id, ""); act_ = Act::CqSend; actAt_ = now; }
      else { act_ = Act::GoWait; goAt_ = now + kGoDelayS; actAt_ = now; if (manual_) manualStage_ = Stage::Sending; }      // 14/12/2026: l'HELLO non parte subito dopo il SI: la mobile manda ancora la seconda copia del SI (un secondo dopo la prima) e un HELLO che ci cade si perde (16 s dal SI al primo trasferimento, contro 6 quando inizia la mobile)
      asker_.reset();
      if (r10_) { r10_ = false; p_->noticeR10(false); }                // la radio e' gia' sui dati: l'invio parte da li'
    } else if (st == dr::Asker::St::Denied) {
      store_.deferTo(i, now + kAskAgainS); asker_.reset(); act_ = Act::Idle;
      if (r10_) { r10_ = false; p_->noticeR10(false); }
      if (manual_) { manual_ = false; manualState_ = Manual::Denied; }
    } else if (st == dr::Asker::St::NoAnswer) {
      asker_.reset();
      if (act_ == Act::Ask && !r10_ && callR10_) {                     // nessuna risposta a R5: si riprova a R10 (la destinataria puo' essere in modo Dati)
        r10_ = true; manualStage_ = Stage::R10; p_->noticeR10(true);
        asker_.timing(kR10WaitS, kR10RetryS, kR10TryS); asker_.begin(call_, e.fin, e.kind, e.size, now, e.from);
      } else {
        act_ = Act::Idle;
        if (r10_) { r10_ = false; p_->noticeR10(false); }
        if (manual_) { manual_ = false; manualState_ = Manual::NoAnswer; }
        else if (!e.inbound && !netTried_) startForward(i, now);       // non e' qui: se c'e' Internet si prova l'altro nodo (se l'Internet e' gia' stato provato per primo, si aspetta il prossimo tentativo)
      }
    }
  }
  void runSendLocal(double now) {
    Res r = p_->sendResult(); if (r == Res::Pending && now - actAt_ > kSendTimeoutS) r = Res::Fail;
    bool noAnswer = false;
    if (r == Res::Pending && now - actAt_ > kHelloGiveUpS && !p_->sendPeerKnown()) { p_->abortSend(); r = Res::Fail; noAnswer = true; }       // dopo il SI la destinataria non risponde all'HELLO: si lascia perdere e la radio torna alla voce
    if (r == Res::Pending) return;
    const int i = idx_; const nodestore::Entry e = store_.entry(i);
    act_ = Act::Idle;
    if (manual_) { manual_ = false; manualState_ = r == Res::Ok ? Manual::Delivered : noAnswer ? Manual::NoAnswer : Manual::Failed; }
    if (r == Res::Fail) return;                                        // il prossimo tentativo e' gia' in calendario
    store_.attemptDone(i, true);
    if (e.inbound) { p_->notifyDelivered(e.from, e.fin); release(i); }   // l'altro nodo lo sapra' e avvisera' il mittente
    // altrimenti: consegnato, la conferma parte quando il nodo risente il mittente
  }
  void runFwd(double now) {
    Res r = p_->forwardResult(); if (r == Res::Pending && now - actAt_ > kFwdTimeoutS) r = Res::Fail;
    if (r == Res::Pending) return;
    act_ = Act::Idle;
    if (r == Res::Ok) store_.forwarded(idx_);                          // niente piu' tentativi: si aspetta l'avviso di consegna fino alla scadenza
    else if (netTried_ && coldCall_) { netTried_ = true; startCall(idx_, now, false); }      // il reflector non la trova (o l'inoltro e' fallito): la si chiama in radio, come prima del 25/12/2026
  }
  void runCqSend(double now) {
    Res r = p_->sendResult(); if (r == Res::Pending && now - actAt_ > kSendTimeoutS) r = Res::Fail;
    if (r == Res::Pending) return;
    const nodestore::Entry e = store_.entry(idx_);
    // Reinvio automatico (14/12/2026): chi in zona e' rimasto senza oggetto lo riceve punto-punto dal nodo, prima la stazione meglio sentita e poi la peggio sentita (stessa logica del telefono, senza operatore).
    char tg[2][13]; const int n = p_->cqRetryTargets(tg); int m = 0;
    char keep[2][13];
    for (int j = 0; j < n; j++) if (!dr::sameCall(tg[j], e.from) && !dr::sameCall(tg[j], call_)) { std::snprintf(keep[m], sizeof(keep[m]), "%s", tg[j]); m++; }
    if (m > 0 && store_.retarget(idx_, keep[0], now)) {
      cqRetry_ = CqRetry{}; if (m > 1) { cqRetry_.used = true; cqRetry_.id = e.id; std::snprintf(cqRetry_.fin, sizeof(cqRetry_.fin), "%s", keep[1]); }
      act_ = Act::Idle;
      return;
    }
    store_.cqDone(idx_); p_->removeObject(e.id); if (!e.inbound) resp_.objectGone(e.from, e.size);       // una sola volta, riuscito o no, poi si cancella
    act_ = Act::Idle;
  }

  char call_[13];
  Ports* p_;
  nodedlg::Responder resp_;
  nodestore::Store store_;
  dr::Asker asker_;
  Act act_ = Act::Idle;
  int idx_ = -1;
  double actAt_ = 0, goAt_ = 0, now_ = 0;
  struct CqRetry { bool used = false; uint16_t id = 0; char fin[13] = ""; } cqRetry_;       // la seconda stazione del reinvio dopo un CQ
  bool listening_ = false;
  bool netTried_ = false;                                                 // in questo tentativo l'Internet e' gia' stato provato per primo
  bool manual_ = false, r10_ = false, coldCall_ = false, callR10_ = true;      // coldCall_: la chiamata da sola la accende il firmware (setColdCall)
  Manual manualState_ = Manual::None; Stage manualStage_ = Stage::R5; char manualFin_[13] = "";
  Heard heard_[kHeardN];
  static constexpr uint32_t kPosQ = 16;
  static constexpr uint32_t kLinkQ = 8;
  MobileLink linkQ_[kLinkQ]; uint32_t linkHead_ = 0, linkTail_ = 0, linkCount_ = 0;
  MobilePos posQ_[kPosQ]; uint32_t posHead_ = 0, posTail_ = 0, posCount_ = 0;
};

}  // namespace node
}  // namespace v3
