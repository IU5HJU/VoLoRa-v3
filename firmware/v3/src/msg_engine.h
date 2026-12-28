// MOTORE DEI MESSAGGI DI TESTO della chat (STUDIO del 22/12/2026, docs/messaggi-testo-v3.md): invio e ricezione dei frame MSG / MSG_ACK come PACCHETTI AUTONOMI, senza sessione dati.
// Solo la logica, senza radio: l'«aria» (trasmettere a un gradino, mettersi in ascolto, durata di un frame) e' un'interfaccia (Air), cosi' si prova sul PC con una radio simulata (tests/test_msg_engine.cpp).
// MAI provato su una scheda; il collegamento con la Station, con il BLE e con l'app non c'e' ancora.
//
// Regole (decisioni dell'autore, 22/12/2026):
//  - CQ: nessun ACK, due copie per gradino e basta. Diretto: ACK obbligatorio e ritentativi a scalare (subito, +10 s, +30 s, +2 min, +10 min), poi «non consegnato».
//  - Ogni tentativo manda DUE copie (a una pausa di 1 s dopo la fine della prima) a ciascun gradino del piano, nell'ordine R10 (mobile in Dati, nodo a riposo), R5 (mobile in Voce, nodo in voce) e, dal terzo tentativo, anche
//    R11 (una mobile in Dati e' fuori da R10 il 25 % del tempo). Dopo le copie di un gradino ci si mette in ascolto dell'ACK su QUEL gradino.
//  - Memoria «come ti ho sentito» (10 minuti per corrispondente): se l'ACK (o un frame ricevuto) dice che si e' sentiti a R5, il primo tentativo dei messaggi successivi usa solo R5.
//  - In ricezione: consegna UNA volta (scarto delle copie e dei ritentativi per 15 minuti: la finestra di 60 s del frame TESTO non basta con i ritentativi fino a +10 min), ACK a ogni messaggio diretto
//    con la richiesta (anche a una copia gia' consegnata, se il mittente ritenta), sul gradino su cui e' stata sentita la copia.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "estimate.h"
#include "mesh_group.h"

namespace v3 {
namespace msg {

constexpr uint32_t kSendFailMax = 400;      // giri di tick con il send() che fallisce prima di saltare la copia (~10 s)
constexpr double kCopyGapS = 1.0;            // pausa fra la fine della prima copia e la seconda
constexpr double kAckGuardS = 0.8;           // margine, oltre l'aria dell'ACK, in cui si aspetta l'ACK
constexpr double kAckDelayS = 0.4;           // il ricevente risponde dopo un attimo
constexpr double kAwaitPhoneS = 1800.0;         // il mittente aspetta il secondo ACK (telefono) 30 minuti
constexpr double kPhoneAckRepeatS = 8.0;      // il secondo ACK (telefono) si ripete 2 volte a 8 s
constexpr double kReAckGapS = 3.0;           // una copia arrivata meno di 3 s dopo l'ultimo ACK non ne provoca un altro
constexpr double kRetryDelayS[] = {10.0, 30.0, 120.0, 600.0};   // fra l'inizio di un tentativo e l'inizio del successivo
constexpr int kAttempts = 5;
constexpr double kPeerTtlS = 600.0;          // memoria «come ti ho sentito»
constexpr double kDedupeS = 900.0;           // finestra di scarto delle copie e dei ritentativi
constexpr int kQueueMax = 4, kPeers = 8, kInbox = 6, kStatusQ = 12, kDedupeN = 24, kAckQ = 4;
constexpr int kRungId[3] = {5, 10, 11};      // codice del gradino nel frame -> gradino R5 / R10 / R11 (estimate.h)

// La radio vista dal motore.
class Air {
 public:
  virtual ~Air() = default;
  virtual bool send(const uint8_t* f, size_t n, uint8_t rung) = 0;   // comincia a trasmettere a quel gradino; false = canale occupato o radio non pronta: si riprova al giro dopo
  virtual void listen(uint8_t rung) = 0;                              // il motore vuole sentire su questo gradino (finestra dell'ACK)
  virtual void rest() = 0;                                            // il motore non ha piu' bisogno della radio: torni al suo gradino di riposo
  virtual bool supports(uint8_t rung) const { (void)rung; return true; }       // la radio puo' usare questo gradino adesso? (il nodo in voce sta a R5 e non esce: 25/12/2026)
  virtual const char* whyNot() const { return ""; }                    // perche' l'ultimo send() e' fallito (diagnosi, 28/12/2026)
  virtual double airtimeS(size_t n, uint8_t rung) const { return frameAirtimeS(kRungId[rung], static_cast<int>(n)); }
};

struct Incoming { char frm[9], to[9], via[9] = ""; uint8_t ident = 0; bool cq = false, meshcom = false, hasVia = false, relayed = false, update = false; uint8_t route = 0, rung = 1; int rssi = 0, snr = 0; uint8_t pos[7]; uint8_t text[mesh::kTextMax + 1]; size_t len = 0; };       // relayed: la copia sentita (la prima) e' stata RIPETUTA da un nodo. route: da dove e' arrivato il messaggio, bit 0 = DIRETTO dalla scheda del mittente, bit 1 = RIPETUTO da un nodo (27/12/2026: la bolla lo dice). update: non e' un messaggio nuovo, e' lo stesso con un percorso in piu' (arrivata anche l'altra copia)
// Copy (23/12/2026): una copia e' uscita a questo gradino (campo heard = codice del gradino 0 R5, 1 R10, 2 R11; attempts = numero del tentativo, da 1): l'app mostra a quale gradino e' stato trasmesso
enum class StatusKind : uint8_t { Sent, Delivered, Failed, Copy, Phone, Node, NetInfo };       // NetInfo (25/12/2026): quello che il nodo ha saputo dal reflector sul destinatario (heard = fascia `net`, mesh_group.h)       // Node (25/12/2026): il NODO scelto a mano ha preso in carico il messaggio (ACK del nodo), poi lo gira lui       // Phone (25/12/2026): il telefono del destinatario ha confermato il messaggio (secondo ACK)
struct Status { uint8_t ident = 0; StatusKind kind = StatusKind::Sent; uint8_t heard = 0; int rssi = 0, snr = 0; int attempts = 0; };

// Il nodo in rete (25/12/2026): per un destinatario che il nodo NON sente il messaggio va al reflector (busta REFL_INOLTRO con il frame MSG dentro), che lo manda al nodo che l'ha sentito.
class RelayNet {
 public:
  virtual ~RelayNet() = default;
  virtual bool online() = 0;
  virtual bool forward(const char* dest, const uint8_t* frame, size_t n) = 0;       // INOLTRO verso la stazione `dest` (o il nodo `dest`): il reflector sceglie il gateway
  virtual bool heardRecently(const char* call, double now) = 0;                       // il nodo ha sentito questa stazione da poco (rubrica)?
};

class Engine {
 public:
  Engine(const char* me, Air* air) : air_(air) { snprintf(me_, sizeof me_, "%.8s", me); for (char* p = me_; *p; p++) *p = static_cast<char>(toupper(static_cast<unsigned char>(*p))); memset(pos_, 0, sizeof pos_); }
  void setAir(Air* a) { air_ = a; }                       // la radio da usare (Station in modo Dati, hub della voce in Voce standard)
  void setPosition(const uint8_t pos7[7]) { memcpy(pos_, pos7, 7); }
  // RUOLO NODO (25/12/2026): ripete i messaggi che gli sono indirizzati «via nodo» (campo nodo = il suo nominativo) verso il destinatario, con l'ordine dei gradini rovesciato (R5, R10, R11: le mobili
  // stanno per lo piu' in Voce), il bit «ripetuto» e senza campo nodo; conferma «preso in carico» al mittente e gira al mittente gli ACK del destinatario. Un CQ via nodo si ridistribuisce senza ACK.
  void setRelay(bool on) { relay_ = on; }
  void setRelayNet(RelayNet* n) { net_ = n; }
  // Un MSG arrivato dal reflector da un altro nodo (busta INOLTRO, 25/12/2026): lo ripeto in radio al destinatario; l'ACK del destinatario lo rimando a quel nodo (`origin`) via reflector.
  void onNetMsg(const uint8_t* f, size_t n, const char* origin, double now) {
    lastNow_ = now; mesh::Msg m;
    if (!relay_ || !mesh::decodeMsg(f, n, &m) || !m.relayed || !strcasecmp(m.to, me_) || nq_ >= kQueueMax) return;
    for (auto& e : seen_) if (e.used && e.ident == m.ident && !strcasecmp(e.frm, m.frm) && now - e.t <= kDedupeS && e.h == textHash(m)) return;       // gia' preso
    Seen* old = &seen_[0]; for (auto& e : seen_) { if (!e.used || now - e.t > kDedupeS) { old = &e; break; } if (e.t < old->t) old = &e; }
    old->used = true; snprintf(old->frm, sizeof old->frm, "%s", m.frm); old->ident = m.ident; old->h = textHash(m); old->t = now; old->lastAck = -1e9; old->mask = 0; old->phone = false; old->ackReq = false;
    Out& o = q_[nq_]; memset(&o, 0, sizeof o);
    snprintf(o.frm, sizeof o.frm, "%s", m.frm); snprintf(o.to, sizeof o.to, "%s", m.to); snprintf(o.origin, sizeof o.origin, "%s", origin); o.relay = true; o.ident = m.ident; o.cq = false; o.ack = m.ack; o.meshcom = m.meshcom; o.len = m.len;
    memcpy(o.text, m.text, m.len); memcpy(o.pos, m.pos, 7); nq_++; relayN_++;
    if (o.ack) { Relayed* r = &rel_[0]; for (auto& e : rel_) { if (!e.used || now - e.t > kAwaitPhoneS) { r = &e; break; } if (e.t < r->t) r = &e; } snprintf(r->frm, sizeof r->frm, "%s", m.frm); snprintf(r->to, sizeof r->to, "%s", m.to); snprintf(r->origin, sizeof r->origin, "%s", origin); r->ident = m.ident; r->t = now; r->used = true; r->lastFwd = -1e9; r->srcRung = 0; }
  }
  // L'esito del reflector per un messaggio che ho mandato in rete: consegnato a un gateway (aspetto l'ACK) oppure destinatario non trovato / rifiutato (si ripete in radio subito).
  void onNetResult(const char* dest, uint8_t code, int ageMin, double now) {
    for (int i = 0; i < nq_; i++) {
      Out& o = q_[i];
      if (!o.relay || !o.net || o.netDone || strcasecmp(o.to, dest)) continue;
      o.netDone = true; o.netCode = code;
      announceNet(o.frm, o.ident, code == 0 ? mesh::kNetFresh : code == 3 ? mesh::netClassFromAgeMin(ageMin < 0 ? 1440 : ageMin) : mesh::kNetNotFound, now);                               // 0 consegnato, 3 consegnato all'ultimo nodo che l'ha sentita (vecchio), 1 non trovata, 2 rifiutata: la radio parte comunque, non si aspetta
      return;
    }
  }
  uint32_t relayedCount() const { return relayN_; }
  // Richiesta «NODI» da una mobile (25/12/2026): il nodo la prende con takeNodiRequest e risponde con reply() (un MSG con ACK al richiedente, testo compatto ASCII)
  struct NodiReq { char frm[9] = ""; uint8_t ident = 0, pos[7] = {0}, rung = 1; double t = 0; bool used = false; };
  bool takeNodiRequest(NodiReq* r) { if (!nreq_) return false; *r = pendReq_[0]; for (int i = 1; i < nreq_; i++) pendReq_[i - 1] = pendReq_[i]; nreq_--; return true; }

  // Mette un messaggio in coda. Restituisce l'identificativo (0-255) o -1 se non valido o la coda e' piena.
  // via: il NODO a cui si manda il messaggio perche' lo giri al destinatario (nominativo, per esempio «IU5HJU/N»); nullptr = diretto. Nel frame sono il bit «via nodo» e il campo nodo (25/12/2026).
  int submit(const char* to, const uint8_t* text, size_t n, bool meshcom, double now, const char* via = nullptr) {
    (void)now;
    if (nq_ >= kQueueMax) return -1;
    Out& o = q_[nq_];
    memset(&o, 0, sizeof o);
    snprintf(o.to, sizeof o.to, "%.8s", to); for (char* p = o.to; *p; p++) *p = static_cast<char>(toupper(static_cast<unsigned char>(*p)));
    uint8_t probe[200];
    if (via && !via[0]) via = nullptr;
    if (via) { snprintf(o.via, sizeof o.via, "%.8s", via); for (char* p = o.via; *p; p++) *p = static_cast<char>(toupper(static_cast<unsigned char>(*p))); o.hasVia = true; }
    if (mesh::encMsg(probe, sizeof probe, me_, o.to, pos_, 0, text, n, !(mesh::isCqCall(o.to) || mesh::isNodiCall(o.to)), mesh::kMsgRungR10, o.hasVia ? o.via : nullptr, meshcom) == 0) return -1;
    o.cq = mesh::isCqCall(o.to) || mesh::isNodiCall(o.to); o.ack = !o.cq; o.meshcom = meshcom; o.len = n; memcpy(o.text, text, n); memcpy(o.pos, pos_, 7);
    o.ident = ident_++;
    nq_++;
    return o.ident;
  }

  bool busy() const { return nq_ > 0; }
  bool queueFull() const { return nq_ >= kQueueMax; }
  // la radio serve: un messaggio da mandare o un ACK da dare
  bool wantsAir() const { if (nq_ > 0) return true; for (const auto& p : pend_) if (p.due > 0) return true; return false; }
  // istante del prossimo tick utile (0 = nessuno)
  double nextWake(double now) const {
    double w = 0;
    auto min = [&](double t) { if (w == 0 || t < w) w = t; };
    for (const auto& p : pend_) if (p.due > 0) min(p.due);
    if (nq_ > 0) min(ph_ == Ph::Idle ? now : t_);
    return w;
  }

  void tick(double now) {
    lastNow_ = now;
    sendAcks(now);
    if (nq_ == 0) return;
    Out& o = q_[0];
    switch (ph_) {
      case Ph::Idle: start(now); break;
      case Ph::WaitAttempt: if (now >= t_) { plan(now); ph_ = Ph::Send; } break;
      case Ph::Send:     // una copia alla volta, a gradini alternati (R10, R5, R10, R5: 23/12/2026). Dopo ogni copia di un diretto si ascolta SUBITO l'ACK (la radio e' a meta' duplex: una copia in partenza coprirebbe l'ACK)
        if (now >= t_ && sendCopy(o, now)) { if (o.ack) { t_ = now + airS_; ph_ = Ph::ListenStart; } else { t_ = now + airS_; ph_ = Ph::Gap; } }
        else if (now >= t_ && sendFail_ >= kSendFailMax) {                  // la radio non parte da troppo tempo: si salta questa copia e si lascia la radio a riposo (28/12/2026: il nodo restava a R5 per minuti)
          if (log_) log_("copia saltata: la radio non e' partita per troppo tempo; torno a riposo");
          sendFail_ = 0; air_->rest(); nextStep(now);
        }
        break;
      case Ph::ListenStart: if (now >= t_) { air_->listen(step_[si_]); t_ = now + ackWindowS(); ph_ = Ph::Listen; } break;
      case Ph::Listen: if (now >= t_) nextStep(now); break;
      case Ph::Gap: if (now >= t_) nextStep(now); break;
    }
  }

  void onFrame(const uint8_t* f, size_t n, uint8_t rung, int rssi, int snr, double now) {
    lastNow_ = now;
    if (rung > mesh::kMsgRungR11) return;
    mesh::MsgAck a;
    if (mesh::decodeMsgAck(f, n, &a)) {
      if (log_) { char b[120]; snprintf(b, sizeof b, "ACK R%d %s>%s id %u (RSSI %d)%s", rung == 0 ? 5 : rung == 1 ? 10 : 11, a.frm, a.to, static_cast<unsigned>(a.ident), rssi, a.phone ? " telefono" : ""); log_(b); }
      onAck(a, rung, rssi, snr, now); return;
    }
    mesh::Msg m;
    if (mesh::decodeMsg(f, n, &m)) {
      if (log_) { char b[140]; snprintf(b, sizeof b, "MSG R%d %s>%s%s%s id %u%s%s (RSSI %d, SNR %d)", rung == 0 ? 5 : rung == 1 ? 10 : 11, m.frm, m.to, m.hasVia ? " via " : "", m.hasVia ? m.via : "", static_cast<unsigned>(m.ident), m.relayed ? " RIPETUTO" : "", m.ack ? "" : " senza ACK", rssi, snr); log_(b); }
      onMsg(m, rung, rssi, snr, now);
    }
  }
  // Diario (opzionale): una riga per ogni MSG/ACK sentito. Nel nodo serve a vedere se ha sentito il messaggio, e a che gradino (26/12/2026).
  void setLog(void (*fn)(const char*)) { log_ = fn; }
  // Solo per le prove a banco: ignora i messaggi «via nodo» arrivati in DIRETTO (spento di base; il nodo non lo usa).
  void setOnlyViaNode(bool v) { onlyViaNode_ = v; }
  bool onlyViaNode() const { return onlyViaNode_; }

  // Primo identificativo dopo l'accensione (24/12/2026): un riavvio (ogni cambio di modo riavvia la scheda!) rimetteva il contatore a 0 e, nei 15 minuti di scarto delle copie, i primi messaggi
  // nuovi del mittente passavano per copie dei vecchi: ACK mandato, niente al telefono. Dalla main si passa un valore casuale.
  void setFirstIdent(uint8_t v) { ident_ = v; }
  // Il telefono ha SALVATO il messaggio di `frm` con quell'identificativo (C_MSG_RX_ACK): si manda il secondo ACK (25/12/2026). Se il primo ACK non e' ancora partito, i due si fondono.
  void phoneHas(const char* frm, uint8_t ident) {
    for (auto& e : seen_) {
      if (!(e.used && e.ident == ident && e.ackReq && !strcasecmp(e.frm, frm) && lastNow_ - e.t <= kDedupeS)) continue;
      e.phone = true;
      for (auto& p : pend_) if (p.due > 0 && p.ident == ident && !strcasecmp(p.to, frm)) { p.phone = true; p.again = 2; return; }
      for (auto& p : pend_) if (p.due <= 0) { p.from[0] = 0; p.net = 0; snprintf(p.to, sizeof p.to, "%s", frm); p.ident = ident; p.heard = e.mask ? e.mask : 1; p.rung = e.rung; p.rssi = e.rssi; p.snr = e.snr; p.phone = true; p.again = 2; p.due = lastNow_ + 0.05; return; }
      return;                                                                  // nessun posto: il secondo ACK partira' con il prossimo duplicato (il flag e' in e.phone)
    }
  }
  uint32_t droppedFull() const { return dropFull_; }                          // messaggi arrivati e ACKati ma persi perche' la coda verso il telefono era piena
  uint32_t dupCount() const { return dupN_; }                                 // copie scartate (stesso mittente, identificativo e testo)
  bool takeIncoming(Incoming* o) { if (!nin_) return false; *o = in_[0]; for (int i = 1; i < nin_; i++) in_[i - 1] = in_[i]; nin_--; return true; }
  bool takeStatus(Status* s) { if (!nst_) return false; *s = st_[0]; for (int i = 1; i < nst_; i++) st_[i - 1] = st_[i]; nst_--; return true; }
  // Dove ASCOLTA il corrispondente: la maschera dei gradini che l'ultimo ACK ha detto di aver sentito (10 minuti). Solo R10 = in modo Dati; solo R5 = in Voce.
  uint8_t peerListens(const char* call, double now) const { return peerHeard(call, now); }
  uint8_t peerHeard(const char* call, double now) const { const Peer* p = findPeer(call); return p && now - p->t <= kPeerTtlS ? p->heard : 0; }

 private:
  void (*log_)(const char*) = nullptr;
  bool onlyViaNode_ = false; uint32_t sendFail_ = 0;
  enum class Ph : uint8_t { Idle, WaitAttempt, Send, ListenStart, Listen, Gap };
  struct Out { uint8_t netCode; char to[9]; char via[9]; char frm[9]; char origin[9]; bool hasVia, relay, net, netDone, netEligible; double holdUntil; uint8_t ident; bool cq, ack, meshcom; size_t len; uint8_t text[mesh::kTextMax + 1]; uint8_t pos[7]; };
  struct Peer { char call[9]; uint8_t heard = 0; double t = -1e9; int rssi = 0, snr = 0; bool used = false; };
  struct Seen { char frm[9]; uint8_t ident; uint16_t h; double t, lastAck; uint8_t mask; uint8_t route; bool used; bool phone, ackReq; uint8_t rung; int rssi, snr; };
  struct AwaitPhone { char via[9]; char to[9]; uint8_t ident; double t; bool used; bool final_ = false; };       // final_: dopo l'ACK del nodo si aspetta l'ACK del destinatario girato dal nodo
  struct Relayed { char frm[9], to[9], origin[9]; uint8_t ident; double t; bool used; double lastFwd; uint8_t srcRung; };       // srcRung: il gradino su cui ho sentito il mittente (li' ascolta: gli giro l'ACK su quello)
  struct PendAck { char to[9]; char from[9]; uint8_t net; uint8_t ident, heard, rung; double due; int rssi, snr; bool phone; uint8_t again; uint8_t sec = 0; };       // from: vuoto = io; pieno = ACK del destinatario girato dal nodo

  static void up(char* d, const char* s) { size_t i = 0; for (; s[i] && i < 8; i++) d[i] = static_cast<char>(toupper(static_cast<unsigned char>(s[i]))); d[i] = 0; }
  Peer* findPeer(const char* call) { char c[9]; up(c, call); for (auto& p : peers_) if (p.used && !strcmp(p.call, c)) return &p; return nullptr; }
  const Peer* findPeer(const char* call) const { char c[9]; up(c, call); for (const auto& p : peers_) if (p.used && !strcmp(p.call, c)) return &p; return nullptr; }
  void notePeer(const char* call, uint8_t mask, int rssi, int snr, double now) {
    Peer* p = findPeer(call);
    if (!p) { Peer* old = &peers_[0]; for (auto& q : peers_) { if (!q.used) { old = &q; break; } if (q.t < old->t) old = &q; } p = old; *p = Peer(); p->used = true; up(p->call, call); }
    if (now - p->t > kPeerTtlS) p->heard = 0;
    p->heard |= mask; p->t = now; p->rssi = rssi; p->snr = snr;
  }
  void pushStatus(uint8_t ident, StatusKind k, uint8_t heard, int rssi, int snr, int attempts) {
    if (nst_ >= kStatusQ) { for (int i = 1; i < nst_; i++) st_[i - 1] = st_[i]; nst_--; }
    Status& s = st_[nst_++]; s.ident = ident; s.kind = k; s.heard = heard; s.rssi = rssi; s.snr = snr; s.attempts = attempts;
  }

  double ackWindowS() const { return kAckDelayS + air_->airtimeS(18, step_[si_]) + kAckGuardS; }
  // ---- invio
  void start(double now) {
    Out& o = q_[0];
    attempt_ = 0; t0_ = now; t_ = now > o.holdUntil ? now : o.holdUntil; sentEmitted_ = false;       // un messaggio mandato in rete aspetta l'esito e l'ACK prima di usare la radio (holdUntil)
    ph_ = Ph::WaitAttempt;
  }
  void plan(double now) {
    Out& o = q_[0];
    uint8_t r[3]; int nr = 0;
    if (o.relay || relay_) { r[nr++] = mesh::kMsgRungR5; r[nr++] = mesh::kMsgRungR10; if (attempt_ >= 2) r[nr++] = mesh::kMsgRungR11; }                 // il nodo rovescia l'ordine: R5 (mobili in Voce), R10, R11 di riserva
    else if (attempt_ == 0 && !o.cq && !o.hasVia && (peerHeard(o.to, now) & mesh::kHeardR5) && !(peerHeard(o.to, now) & mesh::kHeardR10)) { r[nr++] = mesh::kMsgRungR5; }   // «si puo' andare piu' veloci»: ha sentito solo R5 (NON per il via nodo, 27/12/2026: il nodo a riposo ascolta a R10, la copia a R10 serve sempre)
    else if (attempt_ < 2) { r[nr++] = mesh::kMsgRungR10; r[nr++] = mesh::kMsgRungR5; }                    // DECISO il 23/12/2026: prima R10 (mobile in Dati, NODO a riposo: vale anche per il via nodo), poi R5 (voce)
    else { r[nr++] = mesh::kMsgRungR10; r[nr++] = mesh::kMsgRungR5; r[nr++] = mesh::kMsgRungR11; }         // R11 di riserva (la mobile in Dati ci sta 1 blocco su 4)
    { int k = 0; for (int i = 0; i < nr; i++) if (air_->supports(r[i])) r[k++] = r[i]; nr = k; if (nr == 0) r[nr++] = mesh::kMsgRungR5; }       // solo i gradini che la radio puo' usare adesso
    if (o.relay && o.netEligible && attempt_ > 0 && net_ && net_->online() && !net_->heardRecently(o.to, now)) {         // a ogni ritentativo si riprova anche via Internet: nel frattempo un nodo potrebbe aver sentito il destinatario
      uint8_t nb[256]; const size_t nk = mesh::encMsg(nb, sizeof nb, o.frm, o.to, o.pos, o.ident, o.text, o.len, o.ack, mesh::kMsgRungR5, nullptr, o.meshcom, true);
      if (nk) { o.netDone = false; o.net = net_->forward(o.to, nb, nk); }
    }
    ns_ = 0; si_ = 0; copied_ = 0;
    for (int pass = 0; pass < 2; pass++) for (int k = 0; k < nr; k++) step_[ns_++] = r[k];                 // INTERCALATE: R10, R5, R10, R5 (due copie per gradino come prima): chi e' in Voce riceve la prima copia a R5 dopo circa 4 s invece di 9
    t_ = now; airS_ = 0;
  }
  bool sendCopy(Out& o, double now) {
    uint8_t buf[256];
    const uint8_t rung = step_[si_];
    const size_t n = mesh::encMsg(buf, sizeof buf, o.relay ? o.frm : me_, o.to, o.pos, o.ident, o.text, o.len, o.ack, rung, o.hasVia ? o.via : nullptr, o.meshcom, o.relay);
    if (!n || !air_->send(buf, n, rung)) {
      if (log_ && (sendFail_++ % 40) == 0) { char b[110]; snprintf(b, sizeof b, "TX R%d MSG %s>%s id %u NON partita (%s): ci riprovo (%u volte)", rung == 0 ? 5 : rung == 1 ? 10 : 11, o.relay ? o.frm : me_, o.to, static_cast<unsigned>(o.ident), air_->whyNot(), static_cast<unsigned>(sendFail_)); log_(b); }
      return false;
    }
    sendFail_ = 0;
    if (log_) { char b[110]; snprintf(b, sizeof b, "TX R%d MSG %s>%s id %u%s (tentativo %d)", rung == 0 ? 5 : rung == 1 ? 10 : 11, o.relay ? o.frm : me_, o.to, static_cast<unsigned>(o.ident), o.relay ? " RIPETUTO" : "", attempt_ + 1); log_(b); }
    airS_ = air_->airtimeS(n, rung);
    if (!sentEmitted_) { sentEmitted_ = true; pushStatus(o.ident, StatusKind::Sent, 0, 0, 0, 1); }
    if (!(copied_ & (1u << rung))) { copied_ = static_cast<uint8_t>(copied_ | (1u << rung)); pushStatus(o.ident, StatusKind::Copy, rung, 0, 0, attempt_ + 1); }          // una notizia per gradino e tentativo (non per ogni copia)
    (void)now;
    return true;
  }
  void nextStep(double now) {
    si_++;
    if (si_ < ns_) { ph_ = Ph::Send; t_ = step_[si_] == step_[si_ - 1] ? now + kCopyGapS : now; return; }       // due copie dello stesso gradino di fila (solo se il gradino e' uno): 1 s di pausa
    attemptDone(now);
  }
  void attemptDone(double now) {
    Out& o = q_[0];
    attempt_++;
    if (!o.ack) { finish(now); return; }                                    // CQ: due copie per gradino e basta
    if (attempt_ >= kAttempts) { pushStatus(o.ident, StatusKind::Failed, 0, 0, 0, attempt_); finish(now); return; }
    double at = t0_; for (int i = 0; i < attempt_; i++) at += kRetryDelayS[i];
    t_ = at > now ? at : now;
    air_->rest(); if (log_) log_("riposo: la radio torna al gradino di prima");
    ph_ = Ph::WaitAttempt;
  }
  void finish(double now) {
    (void)now;
    for (int i = 1; i < nq_; i++) q_[i - 1] = q_[i];
    nq_--;
    ph_ = Ph::Idle;
    air_->rest(); if (log_) log_("riposo: la radio torna al gradino di prima");
  }

  // ---- ricezione
  void onAck(const mesh::MsgAck& a, uint8_t rung, int rssi, int snr, double now) {
    if (relay_ && strcasecmp(a.to, me_) != 0) { onRelayAck(a, now); return; }       // l'ACK del destinatario per un messaggio che sto girando: lo giro al mittente
    if (strcasecmp(a.to, me_) != 0) return;
    notePeer(a.frm, a.heard, rssi, snr, now);
    (void)rung;
    if (a.net && !a.phone) for (auto& e : aw_) if (e.used && e.final_ && e.via[0] && e.ident == a.ident && !strcasecmp(e.via, a.frm) && now - e.t <= kAwaitPhoneS) pushStatus(e.ident, StatusKind::NetInfo, a.net, a.rssi, a.snr, 0);       // il nodo dice dopo il «preso in carico» che cosa ha saputo dal reflector
    if (nq_ > 0) {
      Out& o = q_[0];
      if (!o.cq && o.hasVia && o.ident == a.ident && !strcasecmp(a.frm, o.via) && strcasecmp(a.frm, o.to)) {       // il NODO ha preso in carico il messaggio: da qui ritenta lui; io aspetto l'ACK del destinatario che mi gira
        pushStatus(o.ident, StatusKind::Node, a.heard, a.rssi, a.snr, attempt_ + (ph_ == Ph::WaitAttempt || ph_ == Ph::Idle ? 0 : 1));
        if (a.net) pushStatus(o.ident, StatusKind::NetInfo, a.net, a.rssi, a.snr, 0);
        AwaitPhone* w = &aw_[0]; for (auto& e : aw_) { if (!e.used || now - e.t > kAwaitPhoneS) { w = &e; break; } if (e.t < w->t) w = &e; }
        snprintf(w->to, sizeof w->to, "%s", o.to); snprintf(w->via, sizeof w->via, "%s", o.via); w->ident = o.ident; w->t = now; w->used = true; w->final_ = true;
        finish(now);
        return;
      }
      if (!o.cq && o.ident == a.ident && !strcasecmp(a.frm, o.to)) {
        pushStatus(o.ident, StatusKind::Delivered, a.heard, a.rssi, a.snr, attempt_ + (ph_ == Ph::WaitAttempt || ph_ == Ph::Idle ? 0 : 1));
        if (a.phone) pushStatus(o.ident, StatusKind::Phone, a.heard, a.rssi, a.snr, 0);
        else { AwaitPhone* w = &aw_[0]; for (auto& e : aw_) { if (!e.used || now - e.t > kAwaitPhoneS) { w = &e; break; } if (e.t < w->t) w = &e; } snprintf(w->to, sizeof w->to, "%s", o.to); w->ident = o.ident; w->t = now; w->used = true; }       // il secondo ACK puo' arrivare dopo
        finish(now);
        return;
      }
    }
    for (auto& e : aw_) if (e.used && e.final_ && e.ident == a.ident && !strcasecmp(e.to, a.frm) && now - e.t <= kAwaitPhoneS) {       // l'ACK del destinatario (girato dal nodo, o sentito in diretto)
      pushStatus(e.ident, StatusKind::Delivered, a.heard, a.rssi, a.snr, 0); e.final_ = false; e.t = now;
      if (a.phone) { pushStatus(e.ident, StatusKind::Phone, a.heard, a.rssi, a.snr, 0); e.used = false; }       // 28/12/2026: l'ACK fuso (consegna + telefono insieme) prima era scartato e il mittente non vedeva mai «consegnato»
      return;
    }
    if (a.phone) for (auto& e : aw_) if (e.used && !e.final_ && e.ident == a.ident && !strcasecmp(e.to, a.frm) && now - e.t <= kAwaitPhoneS) { pushStatus(e.ident, StatusKind::Phone, a.heard, a.rssi, a.snr, 0); e.used = false; return; }       // ACK tardivo: il telefono ha il messaggio
  }
  void onMsg(const mesh::Msg& m, uint8_t rung, int rssi, int snr, double now) {
    if (mesh::isNodiCall(m.to)) {                                            // richiesta della lista dei nodi: la raccolgono solo i nodi (dedupe come le altre copie)
      if (!relay_ || strcasecmp(m.frm, me_) == 0) return;
      for (auto& e : nodiReq_) if (e.used && e.ident == m.ident && !strcasecmp(e.frm, m.frm) && now - e.t <= kDedupeS) return;
      NodiReq* o = &nodiReq_[0]; for (auto& e : nodiReq_) { if (!e.used || now - e.t > kDedupeS) { o = &e; break; } if (e.t < o->t) o = &e; }
      *o = NodiReq(); o->used = true; o->t = now; o->ident = m.ident; snprintf(o->frm, sizeof o->frm, "%s", m.frm); memcpy(o->pos, m.pos, 7); o->rung = rung;
      if (nreq_ < kNodiPend) { pendReq_[nreq_++] = *o; }
      return;
    }
    const bool forMe = strcasecmp(m.to, me_) == 0, cq = mesh::isCqCall(m.to);
    if (onlyViaNode_ && forMe && m.hasVia && !m.relayed) { if (log_) log_("copia DIRETTA di un messaggio via nodo scartata (prova «solo via nodo»)"); return; }                 // PROVA A BANCO (27/12/2026): la copia diretta di un messaggio «via nodo» si ignora (niente ACK, niente telefono): passa solo se la ripete un nodo
    if (relay_ && !m.relayed && !forMe && m.hasVia && !strcasecmp(m.via, me_)) { onRelayRequest(m, rung, rssi, snr, now); return; }       // un messaggio che mi e' stato affidato (via nodo)
    if (relay_ && m.relayed) return;                                         // gia' ripetuto da un altro nodo: non si ripete mai due volte
    if (!forMe && !cq) return;                                              // per un altro (i nodi lo ripeteranno: non qui)
    if (strcasecmp(m.frm, me_) == 0) return;                                // il nostro stesso messaggio ripetuto da un nodo
    const uint8_t bit = static_cast<uint8_t>(1u << rung);
    // NON si ricorda il gradino su cui si e' sentita la sua copia: dice dove sentiamo LUI (e un mittente in Voce manda sempre anche la copia a R5), non dove ascolta lui. Solo gli ACK dicono dove ascolta (23/12/2026).
    Seen* s = nullptr; const uint8_t rb = m.relayed ? 2 : 1;       // percorso di questa copia: 1 diretta, 2 ripetuta da un nodo
    uint16_t th = static_cast<uint16_t>(2166136261u); for (size_t i = 0; i < m.len; i++) th = static_cast<uint16_t>((th ^ static_cast<uint8_t>(m.text[i])) * 16777619u); th = static_cast<uint16_t>(th ^ m.len);
    for (auto& e : seen_) if (e.used && e.ident == m.ident && e.h == th && !strcasecmp(e.frm, m.frm) && now - e.t <= kDedupeS) { s = &e; break; }       // stesso mittente, identificativo E testo: una copia (stesso identificativo con testo diverso e' un messaggio nuovo)
    if (!s) {
      Seen* old = &seen_[0];
      for (auto& e : seen_) { if (!e.used || now - e.t > kDedupeS) { old = &e; break; } if (e.t < old->t) old = &e; }
      s = old; s->used = true; snprintf(s->frm, sizeof s->frm, "%s", m.frm); s->ident = m.ident; s->h = th; s->t = now; s->lastAck = -1e9; s->mask = 0; s->route = 0; s->phone = false; s->ackReq = forMe && m.ack;
      if (nin_ >= kInbox) dropFull_++;
      if (nin_ < kInbox) {
        Incoming& in = in_[nin_++];
        in = Incoming();
        snprintf(in.frm, sizeof in.frm, "%s", m.frm); snprintf(in.to, sizeof in.to, "%s", m.to); in.ident = m.ident; in.cq = cq; in.meshcom = m.meshcom; in.hasVia = m.hasVia; in.relayed = m.relayed; in.route = rb; if (m.hasVia) snprintf(in.via, sizeof in.via, "%s", m.via); in.rung = rung; in.rssi = rssi; in.snr = snr;
        memcpy(in.pos, m.pos, 7); memcpy(in.text, m.text, m.len); in.text[m.len] = 0; in.len = m.len;
      }
    }
    if (s && s->mask) dupN_++;
    if (!(s->route & rb)) {                                                      // un percorso nuovo per un messaggio gia' visto: la bolla dice «dal nodo e diretto» (27/12/2026)
      const bool nuovo = s->route == 0; s->route |= rb;
      if (!nuovo && !cq) {
        bool fatto = false; for (int i = 0; i < nin_; i++) if (in_[i].ident == m.ident && !in_[i].update && !strcasecmp(in_[i].frm, m.frm)) { in_[i].route = s->route; fatto = true; }       // ancora in coda verso il telefono: si aggiorna lì
        if (!fatto && nin_ < kInbox) { Incoming& u = in_[nin_++]; u = Incoming(); snprintf(u.frm, sizeof u.frm, "%s", m.frm); snprintf(u.to, sizeof u.to, "%s", m.to); u.ident = m.ident; u.meshcom = m.meshcom; u.rung = rung; u.rssi = rssi; u.snr = snr; u.route = s->route; u.update = true; memcpy(u.pos, m.pos, 7); memcpy(u.text, m.text, m.len); u.text[m.len] = 0; u.len = m.len; }
      }
    }
    s->mask |= bit; s->rung = rung; s->rssi = rssi; s->snr = snr;
    if (forMe && m.ack && now - s->lastAck > kReAckGapS) {
      for (auto& p : pend_) if (p.due > 0 && p.ident == m.ident && !strcasecmp(p.to, m.frm)) { p.heard |= bit; if (s->phone) { p.phone = true; if (!p.again) p.again = 2; } return; }       // ACK gia' in programma: si aggiunge il gradino
      for (auto& p : pend_) if (p.due <= 0) { p.from[0] = 0; p.net = 0; snprintf(p.to, sizeof p.to, "%s", m.frm); p.ident = m.ident; p.heard = s->mask; p.rung = rung; p.rssi = rssi; p.snr = snr; p.phone = s->phone; p.again = s->phone ? 2 : 0; p.due = now + kAckDelayS; return; }
    }
  }
  void sendAcks(double now) {
    for (auto& p : pend_) {
      if (p.due <= 0 || now < p.due) continue;
      uint8_t b[32];
      const size_t n = mesh::encMsgAck(b, sizeof b, p.from[0] ? p.from : me_, p.to, p.ident, p.heard, static_cast<int8_t>(p.rssi < -128 ? -128 : p.rssi > 127 ? 127 : p.rssi), static_cast<int8_t>(p.snr < -128 ? -128 : p.snr > 127 ? 127 : p.snr), p.phone, p.net);
      if (n && air_->send(b, n, p.rung)) {
        if (log_) { char lb[110]; snprintf(lb, sizeof lb, "TX R%d ACK %s>%s id %u%s", p.rung == 0 ? 5 : p.rung == 1 ? 10 : 11, p.from[0] ? p.from : me_, p.to, static_cast<unsigned>(p.ident), p.from[0] ? " (girato dal nodo)" : p.phone ? " telefono" : ""); log_(lb); }
        for (auto& e : seen_) if (e.used && e.ident == p.ident && !strcasecmp(e.frm, p.to)) e.lastAck = now;
        if (p.from[0] && !p.sec) { p.sec = 1; p.rung = p.rung == mesh::kMsgRungR5 ? mesh::kMsgRungR10 : mesh::kMsgRungR5; p.due = now + kCopyGapS; }       // ACK del destinatario girato dal nodo: R5 e poi R10 (27/12/2026). Il nodo a riposo ha sentito il mittente a R10, ma un mittente in Voce ascolta solo R5
        else if (p.phone && p.again) { p.again--; p.due = now + kPhoneAckRepeatS; } else { p.due = 0; p.phone = false; p.again = 0; p.sec = 0; }       // il secondo ACK si ripete: il mittente potrebbe non ascoltare in quel momento
      }
    }
  }

  // ---- ruolo nodo
  // Dice al mittente (via ACK del nodo) che cosa il reflector ha risposto: se il «preso in carico» non e' ancora partito ci si aggancia, altrimenti ne parte un altro con la fascia.
  void announceNet(const char* frm, uint8_t ident, uint8_t cls, double now) {
    for (auto& p : pend_) if (p.due > 0 && p.ident == ident && !p.from[0] && !strcasecmp(p.to, frm)) { p.net = cls; return; }
    uint8_t heard = 1, rung = 1;
    for (auto& e : seen_) if (e.used && e.ident == ident && !strcasecmp(e.frm, frm) && e.mask) { heard = e.mask; rung = e.rung; }
    for (auto& r : rel_) if (r.used && r.ident == ident && !strcasecmp(r.frm, frm)) rung = r.srcRung;
    for (auto& p : pend_) if (p.due <= 0) { p.from[0] = 0; snprintf(p.to, sizeof p.to, "%s", frm); p.ident = ident; p.heard = heard; p.rung = rung; p.rssi = 0; p.snr = 0; p.phone = false; p.again = 0; p.net = cls; p.due = now + 0.05; return; }
  }
  void onRelayRequest(const mesh::Msg& m, uint8_t rung, int rssi, int snr, double now) {
    const bool cq = mesh::isCqCall(m.to);
    const uint8_t bit = static_cast<uint8_t>(1u << rung);
    uint16_t th = static_cast<uint16_t>(2166136261u); for (size_t i = 0; i < m.len; i++) th = static_cast<uint16_t>((th ^ static_cast<uint8_t>(m.text[i])) * 16777619u); th = static_cast<uint16_t>(th ^ m.len);
    Seen* s = nullptr; int netIdx = -1;
    for (auto& e : seen_) if (e.used && e.ident == m.ident && e.h == th && !strcasecmp(e.frm, m.frm) && now - e.t <= kDedupeS) { s = &e; break; }
    if (!s) {
      if (nq_ >= kQueueMax) return;                                          // coda piena: niente conferma, il mittente ritentera'
      Seen* old = &seen_[0];
      for (auto& e : seen_) { if (!e.used || now - e.t > kDedupeS) { old = &e; break; } if (e.t < old->t) old = &e; }
      s = old; s->used = true; snprintf(s->frm, sizeof s->frm, "%s", m.frm); s->ident = m.ident; s->h = th; s->t = now; s->lastAck = -1e9; s->mask = 0; s->phone = false; s->ackReq = m.ack;
      Out& o = q_[nq_]; memset(&o, 0, sizeof o);
      snprintf(o.frm, sizeof o.frm, "%s", m.frm); snprintf(o.to, sizeof o.to, "%s", m.to); o.relay = true; o.hasVia = false; o.ident = m.ident; o.cq = cq; o.ack = m.ack && !cq; o.meshcom = m.meshcom; o.len = m.len;
      memcpy(o.text, m.text, m.len); memcpy(o.pos, m.pos, 7);
      nq_++; relayN_++;
      if (!cq && net_ && net_->online() && !net_->heardRecently(m.to, now)) {            // il destinatario non e' fra le stazioni sentite da questo nodo: lo cerco via reflector (un altro nodo puo' sentirlo)
        uint8_t b[256]; const size_t k = mesh::encMsg(b, sizeof b, m.frm, m.to, m.pos, m.ident, m.text, m.len, m.ack, mesh::kMsgRungR5, nullptr, m.meshcom, true);
        (void)k; o.netEligible = true; netIdx = nq_ - 1;                                // SUBITO e in parallelo alla radio (decisione dell'autore 25/12/2026): l'invio parte dopo aver messo in programma il «preso in carico»
      }
      if (o.ack) { Relayed* r = &rel_[0]; for (auto& e : rel_) { if (!e.used || now - e.t > kAwaitPhoneS) { r = &e; break; } if (e.t < r->t) r = &e; } snprintf(r->frm, sizeof r->frm, "%s", m.frm); snprintf(r->to, sizeof r->to, "%s", m.to); r->origin[0] = 0; r->ident = m.ident; r->t = now; r->used = true; r->lastFwd = -1e9; r->srcRung = rung; }
    }
    s->mask |= bit; s->rung = rung; s->rssi = rssi; s->snr = snr;
    if (m.ack && !cq && now - s->lastAck > kReAckGapS) {                    // «preso in carico»: ACK al mittente (da me, il nodo)
      bool ackDone = false;
      for (auto& p : pend_) if (p.due > 0 && p.ident == m.ident && !strcasecmp(p.to, m.frm) && !p.from[0]) { p.heard |= bit; ackDone = true; break; }
      if (!ackDone) for (auto& p : pend_) if (p.due <= 0) { p.from[0] = 0; p.net = 0; snprintf(p.to, sizeof p.to, "%s", m.frm); p.ident = m.ident; p.heard = s->mask; p.rung = rung; p.rssi = rssi; p.snr = snr; p.phone = false; p.again = 0; p.due = now + kAckDelayS; break; }
    }
    if (netIdx >= 0 && netIdx < nq_) {                                       // ora, con il «preso in carico» in programma, il messaggio va al reflector (l'esito potra' agganciarvi la fascia)
      Out& o = q_[netIdx];
      uint8_t b[256]; const size_t k = mesh::encMsg(b, sizeof b, o.frm, o.to, o.pos, o.ident, o.text, o.len, o.ack, mesh::kMsgRungR5, nullptr, o.meshcom, true);
      o.net = true;                                                           // prima dell'invio: l'esito potrebbe tornare subito
      if (!(k && net_->forward(o.to, b, k))) o.net = false;
    }
  }
  void onRelayAck(const mesh::MsgAck& a, double now) {
    for (auto& r : rel_) {
      if (!r.used || now - r.t > kAwaitPhoneS || r.ident != a.ident || strcasecmp(r.frm, a.to) || strcasecmp(r.to, a.frm)) continue;
      if (now - r.lastFwd < kReAckGapS) return;
      r.lastFwd = now;
      if (nq_ > 0 && q_[0].relay && q_[0].ident == a.ident && !strcasecmp(q_[0].to, a.frm) && !a.phone) finish(now);      // il destinatario ha risposto: basta ripetere
      if (r.origin[0]) {                                                  // il messaggio mi e' arrivato dal reflector: l'ACK torna al nodo di origine, che lo girera' al mittente
        uint8_t b[32]; const size_t k = mesh::encMsgAck(b, sizeof b, a.frm, a.to, a.ident, a.heard, a.rssi, a.snr, a.phone);
        if (k && net_) net_->forward(r.origin, b, k);
        return;
      }
      for (auto& p : pend_) if (p.due <= 0) { snprintf(p.from, sizeof p.from, "%s", a.frm); snprintf(p.to, sizeof p.to, "%s", a.to); p.ident = a.ident; p.heard = a.heard; p.net = 0; p.sec = 0; p.rung = mesh::kMsgRungR5; p.rssi = a.rssi; p.snr = a.snr; p.phone = a.phone; p.again = 0; p.due = now + kAckDelayS; for (auto& q : pend_) if (&q != &p && q.due > 0 && !q.from[0] && q.ident == a.ident && !strcasecmp(q.to, a.to) && q.due + 2.0 > p.due) p.due = q.due + 2.0; return; }       // l'ACK finale parte DOPO il «preso in carico» al mittente: senza quello il mittente lo scarta
      return;
    }
  }

  static constexpr int kNodiPend = 4;
  NodiReq nodiReq_[8] = {}, pendReq_[kNodiPend] = {}; int nreq_ = 0;
  static uint16_t textHash(const mesh::Msg& m) { uint16_t th = static_cast<uint16_t>(2166136261u); for (size_t i = 0; i < m.len; i++) th = static_cast<uint16_t>((th ^ static_cast<uint8_t>(m.text[i])) * 16777619u); return static_cast<uint16_t>(th ^ m.len); }
  RelayNet* net_ = nullptr;
  Air* air_;
  bool relay_ = false; uint32_t relayN_ = 0; Relayed rel_[4] = {};
  char me_[9];
  uint8_t pos_[7];
  uint8_t ident_ = 0; uint32_t dropFull_ = 0, dupN_ = 0; double lastNow_ = 0;
  AwaitPhone aw_[4] = {};
  Out q_[kQueueMax]; int nq_ = 0;
  Ph ph_ = Ph::Idle; double t_ = 0, t0_ = 0, airS_ = 0; int attempt_ = 0; bool sentEmitted_ = false;
  uint8_t step_[6]; int ns_ = 0, si_ = 0; uint8_t copied_ = 0;
  Peer peers_[kPeers];
  Seen seen_[kDedupeN] = {};
  PendAck pend_[kAckQ] = {};
  Incoming in_[kInbox]; int nin_ = 0;
  Status st_[kStatusQ]; int nst_ = 0;
};

}  // namespace msg
}  // namespace v3
