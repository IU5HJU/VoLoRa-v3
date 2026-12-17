// Protocollo immagini V3 (docs/protocollo-immagini.md): collegamento, ricevitore e mittente, senza canale, senza orologio e senza memoria dinamica.
// Porta di tools/img_proto.py; provata contro le tracce che il simulatore Python registra (tests/test_protocol.cpp, tools/gen_tracce_protocollo.py).
// Il mittente e' un PROCESSO come in Python: a ogni ripresa riceve (ora, gradino, in ricerca, risposta) e restituisce l'azione che chiede al mezzo (radio e orologio del firmware, o il
// simulatore). Le procedure sono scritte come coroutine a macro (switch/__LINE__) per avere la stessa struttura dei generatori Python: la traduzione resta meccanica e verificabile.
// STUDIO: mai eseguito su una scheda.
#pragma once
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "estimate.h"
#include "send_phase.h"
#include "frames.h"
#include "chip_limits.h"
#include "mesh_group.h"
#include "group_tx.h"

namespace v3 {
namespace img {

// ------------------------------------------------------------------------------------------------------------------------------------ costanti
constexpr double kGuardS = 0.15, kMarginUpDb = 6.0, kLossDown = 0.25, kLossUp = 0.02, kProbeOk = 0.75, kGiveUpS = 900.0;
constexpr int kWindowFrames = 16, kUpWindows = 3, kProbeCount = 8, kStatusRetries = 3, kProbeBytes = 32;
constexpr int kMaxWindow = 64, kMaxPieces = 4096, kMaxCalendar = 8;
constexpr uint8_t kScanOrder[kMaxCalendar] = {10, 11, 10, 12, 10, 13, 10, 14};

inline uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc = 0) {
  crc = ~crc;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}
inline int s8round(double v) { const long r = std::lrint(v); return r < -128 ? -128 : r > 127 ? 127 : static_cast<int>(r); }   // come int(round(v)) di Python (pari ai .5)

inline double scanDwellS(int rung) { const double a = 3.0 * (frameAirtimeS(rung, 25) + 2 * kGuardS); return a > 120.0 ? a : 120.0; }
inline double fallbackS(int rung) { const double a = 12.0 * frameAirtimeS(rung, kDataHeader + 2 * kPiece); return a > 30.0 ? a : 30.0; }
inline int scanRung(double elapsed, const uint8_t* order, int n) {
  double cycle = 0;
  for (int i = 0; i < n; i++) cycle += scanDwellS(order[i]);
  double e = std::fmod(elapsed, cycle);
  for (int i = 0; i < n; i++) {
    const double d = scanDwellS(order[i]);
    if (e < d) return order[i];
    e -= d;
  }
  return order[n - 1];
}
// calendario della ricerca ristretto ai gradini annunciati da entrambe le stazioni (se nessuno: solo R10)
inline int scanOrderFor(bool chipA, uint16_t maskA, bool chipB, uint16_t maskB, uint8_t* out) {
  const uint16_t m = commonMask(chipA, maskA, chipB, maskB);
  int n = 0;
  for (int i = 0; i < kMaxCalendar; i++) if (m >> kScanOrder[i] & 1) out[n++] = kScanOrder[i];
  if (n == 0) out[n++] = kRendezvous;
  return n;
}

// ------------------------------------------------------------------------------------------------------------------------------------ il collegamento
struct LinkEvent { bool fallback; double silence; int a, b; };   // fallback: silenzio e gradino; altrimenti cambio di gradino a -> b
class Link {
 public:
  int rung = kRendezvous;
  double lastHeard = 0.0, holdUntil = 0.0, lostSince = 0.0;
  bool hadLink = false, hold = false, lost = false;
  // ritorna il numero di eventi (al massimo 2). `order` e' il calendario della ricerca.
  int tick(double t, const uint8_t* order, int orderN, bool calendar, LinkEvent* ev) {
    int n = 0;
    if (!lost && hadLink && t - lastHeard > fallbackS(rung)) {
      lost = true;
      lostSince = lastHeard + fallbackS(rung);
      ev[n++] = LinkEvent{true, t - lastHeard, rung, 0};
    }
    if (lost && !hold && t >= holdUntil) {
      const int nw = calendar ? scanRung(t - lostSince, order, orderN) : kRendezvous;
      if (nw != rung) ev[n++] = LinkEvent{false, 0, rung, nw};
      rung = nw;
    }
    return n;
  }
  bool setRung(int r, LinkEvent* ev) { const bool ch = rung != r; if (ch) *ev = LinkEvent{false, 0, rung, r}; rung = r; return ch; }
  void onTx(double t) { lastHeard = t; }
  void onHeard(double t, int type, bool reply) {      // type < 0: frame non decodificabile
    lastHeard = t;
    hadLink = true;
    if (type == HELLO) { if (reply) hold = true; }
    else { lost = false; hold = false; }
  }
};

// ------------------------------------------------------------------------------------------------------------------------------------ il ricevitore
struct Store {            // dove vanno i pezzi ricevuti (nel firmware: RAM, telefono o microSD)
  virtual ~Store() {}
  virtual void reset(uint16_t nPieces) = 0;
  virtual void put(uint16_t piece, const uint8_t* d, size_t n) = 0;
  virtual size_t get(uint16_t piece, uint8_t* out) = 0;     // ritorna i byte del pezzo
};
struct Reply { const uint8_t* frame = nullptr; size_t len = 0; bool hasHold = false; double holdUntil = 0; int rungAfter = -1; };

class Receiver {
 public:
  // `unsupported`: gradini che la radio della scheda non sa fare (maschera di bit): non si annunciano e non si usano
  Receiver(const uint8_t* call, size_t callLen, bool sx1262, bool tcxo, int window, bool incontroHello, Store* store, uint16_t unsupported = 0, double khz = kDefaultKhz)
      : sx1262_(sx1262), tcxo_(tcxo), window_(window), hello_(incontroHello), store_(store), unsupported_(unsupported), khz_(khz) { callLen_ = callLen > kMaxCall ? kMaxCall : callLen; memcpy(call_, call, callLen_); }
  uint16_t mask() const { return static_cast<uint16_t>(rungMask(sx1262_, tcxo_, khz_) & ~unsupported_); }
  int scanOrder(uint8_t* out) const {
    if (!haveCaps_) { out[0] = kRendezvous; return 1; }
    return scanOrderFor(sx1262_, mask(), peerSx1262_, peerMask_, out);
  }
  bool windowHeard() const { return windowHeard_ > 0; }
  bool probesHeard() const { return probeHeard_ > 0; }
  int k() const { return k_; }
  bool hasDone() const { return hasDone_; }
  bool doneOk() const { return doneOk_; }
  // Cancello per le offerte: con `false` (o un oggetto piu' grande di `maxBytes`) l'OFFER resta senza risposta e il mittente chiude con "offer".
  void setAccepting(bool on, uint32_t maxBytes = 0xFFFFFFFFu) { accepting_ = on; maxBytes_ = maxBytes; }
  // Rifiuto con ABORT (14/12/2026, docs/hello-r10-nodo-v3.md 15.1): invece di tacere, un'OFFER non accettata riceve un ABORT con il motivo e la riprova. Solo per i nodi (le mobili restano
  // zitte). Motivi: GRANDE se l'oggetto supera `maxBytes`; TIPO se il tipo non e' fra quelli ammessi (`setTypeMask`); altrimenti il motivo impostato con `setRefusal` (di base OCCUPATO, riprova 20 s).
  // Mai per le OFFER di un CQ di gruppo (tutti risponderebbero insieme).
  // L'ultimo oggetto che ho mandato io (dimensione e CRC32 dell'oggetto intero): se un nodo me lo ridistribuisce (CQ), non lo voglio indietro. L'OFFER uguale resta senza risposta (14/12/2026, log del CQ da
  // IU5HJU: dopo la consegna al nodo la stessa mobile riceveva dal nodo la propria immagine, con tentativi ripetuti). Si azzera con un nuovo invio.
  void setOwnObject(uint32_t size, uint32_t crc) { ownSet_ = true; ownSize_ = size; ownCrc_ = crc; }
  void clearOwnObject() { ownSet_ = false; }
  bool ownObjectSet() const { return ownSet_; }
  uint32_t ownCrc() const { return ownCrc_; }
  void setRejectReply(bool on) { rejectReply_ = on; }
  void setRefusal(uint8_t reason, uint8_t retryS) { refuseReason_ = reason; refuseRetry_ = retryS; }
  void setTypeMask(uint32_t allowed) { typeMask_ = allowed; }       // bit n = tipo di oggetto n ammesso (tutti 1 = tutti)
  // Sveglia per la voce (14/12/2026): un HELLO con l'opzione kOptVoice non riceve risposta; qui si conta e si ricorda chi ha chiamato e quando.
  uint32_t abortsSent() const { return aborts_; }
  uint32_t wakeCount() const { return wakeCount_; }
  const char* wakeCall() const { return wakeCall_; }
  // HELLO «dati per il nodo» (17/12/2026, kOptData): ricevuto e risposto come ogni HELLO; qui si conta e si ricorda chi l'ha mandato.
  uint32_t dataHelloCount() const { return dataHelloCount_; }
  const char* dataHelloCall() const { return dataHelloCall_; }
  double wakeAt() const { return wakeAt_; }
  // quello che l'ultima offerta e l'ultimo DONE hanno detto
  int doneCount() const { return doneCount_; }
  // per il display: un oggetto e' in arrivo (offerta accettata, DONE non ancora arrivato), pezzi offerti e pezzi gia' arrivati
  bool receiving() const { return rxActive_; }
  int piecesOffered() const { return haveOffer_ ? nPieces_ : 0; }
  int piecesHave() const { int n = 0; if (haveOffer_) for (int i = 0; i < nPieces_; i++) if (hasPiece(i)) n++; return n; }
  const uint8_t* peerCall() const { return peerCall_; }
  size_t peerCallLen() const { return peerCallLen_; }
  uint8_t objType() const { return objType_; }
  uint32_t objSize() const { return objSize_; }
  uint32_t objCrc() const { return objCrc_; }
  bool offerHasPos() const { return offerHasPos_; }
  void setPosition(const uint8_t* pos7) { memcpy(ownPos_, pos7, 7); ownHasPos_ = true; }     // la mia posizione, nella risposta all'HELLO (7 byte come in OFFER)
  const uint8_t* offerPos() const { return offerPos_; }
  // OFFER di un ripetitore o di S con elenco e ruoli (02/12/2026): servono ai ripetitori e a D per il ping-pong
  const char* destCall() const { return destCall_; }
  bool radioOnly() const { return radioOnly_; }              // l'ultimo OFFER chiedeva SOLO RADIO (opzione 11 = 1, NET spento)
  const char* finalCall() const { return finalCall_; }     // destinatario finale dell'ultimo OFFER (opzione 10, invio via nodo); vuoto se non c'e'
  bool relayRole() const { return relayRole_; }
  int ppRelays() const { return ppRelays_; }
  int ppGuardMs() const { return ppGuard10_ * 10; }
  int ppRung() const { return ppRung_; }
  int ppSessions() const { return ppSessions_; }       // sessioni di ripetitori aperte con D finora
  int groupCount() const { return nGroup_; }
  const char* groupCall(int i) const { return groupCall_[i]; }
  int myIndex() const { return slot_; }
  uint16_t offerSess() const { return offerSess_; }
  // ABORT «interrotto per voce» (docs/hello-r10-nodo-v3.md §17): il mittente ascolta solo dopo le sue raffiche, quindi l'ABORT prende il posto della PROSSIMA risposta (STATUS o rapporto della prova) della sessione aperta.
  void requestAbort(uint8_t reason, uint8_t retryS) { abortReq_ = true; abortReason_ = reason; abortRetry_ = retryS; }
  bool abortRequested() const { return abortReq_; }
  size_t abortFrame(uint8_t* out, size_t cap) { abortReq_ = false; aborts_++; return encAbortRetry(out, cap, offerSess_, abortReason_, abortRetry_); }
  uint32_t offerCrc() const { return objCrc_; }
  int offerPieces() const { return nPieces_; }
  int offerLayers() const { return nl_; }
  uint16_t offerLayerEnd(int i) const { return layerEnds_[i]; }
  uint8_t doneLayers() const { return doneLayers_; }
  uint32_t doneBytes() const { return doneBytes_; }

  // Invio indirizzato (30/11/2026): HELLO e OFFER portano il destinatario (opzione 5). Se non e' il mio nominativo ne' CQ, la sessione e' di altri: si ricorda (le ultime 4) e si resta zitti;
  // lo stesso vale per i frame successivi di quella sessione. Senza l'opzione vale come prima. Una sessione mai vista si tratta come prima.
  bool notForMe(const Msg& f) {
    if ((f.type == HELLO && !f.reply) || f.type == OFFER) {
      const uint8_t* d; size_t dn;
      if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptDest, &d, &dn)) {
        const bool cq = dn == 2 && toupper(d[0]) == 'C' && toupper(d[1]) == 'Q';
        bool mine = dn == callLen_;
        for (size_t i = 0; mine && i < dn; i++) mine = toupper(d[i]) == toupper(call_[i]);
        if (!cq && !mine && !isRelayFor(f)) { if (!isIgnored(f.sess)) { ignored_[nIgnored_ % 4] = f.sess; nIgnored_++; } return true; }
        forget(f.sess);
        return false;
      }
    }
    return isIgnored(f.sess);
  }
  // Ripetitore (01/12/2026): l'OFFER e' per un altro destinatario, ma sono nell'elenco dei partecipanti con il ruolo 1: la sessione e' anche mia
  bool isRelayFor(const Msg& f) const {
    const uint8_t *g, *r; size_t gn, rn;
    if (!f.hasOpts || !detail::findOpt(f.opts, f.optsLen, kOptGroup, &g, &gn) || !detail::findOpt(f.opts, f.optsLen, kOptRole, &r, &rn)) return false;
    const int idx = listIndex(g, gn);
    return idx >= 0 && static_cast<size_t>(idx) < rn && r[idx] == 1;
  }
  // CQ di gruppo (30/11/2026): slot di risposta (-1 = invio punto-punto: si risponde subito). Dopo l'OFFER e' la posizione nell'elenco dei partecipanti; prima, quello dell'HELLO.
  int replySlot() const { return (!haveGsess_ || gsess_ != sess_) ? -1 : (slot_ >= 0 ? slot_ : helloSlot_); }
  Reply onFrame(const Msg& f, double rssi, double snr, double t, int rung, bool lost) {
    Reply r;
    if (notForMe(f)) return r;
    if (haveGsess_ && gsess_ == f.sess && !inGroup_ && f.type != HELLO && f.type != OFFER) return r;   // candidato del CQ di gruppo che non e' nell'elenco (o ha rifiutato): zitto
    sess_ = f.sess;
    switch (f.type) {
      case HELLO:
        if (helloIsVoice(f)) {                                       // sveglia per la voce: nessuna risposta (il nodo passa a R5), chi la raccoglie legge wakeCount()
          wakeCount_++; wakeAt_ = t;
          const size_t cl = f.callLen > kMaxCall ? kMaxCall : f.callLen;
          memcpy(wakeCall_, f.call, cl); wakeCall_[cl] = 0;
          return r;
        }
        if (!f.reply) {
          if (helloIsData(f)) { dataHelloCount_++; const size_t cl = f.callLen > kMaxCall ? kMaxCall : f.callLen; memcpy(dataHelloCall_, f.call, cl); dataHelloCall_[cl] = 0; }
          haveCaps_ = true; peerSx1262_ = f.chip != 0; peerMask_ = f.rungMask;
          { const int a = piecesPerFrame(rung, sx1262_), b = piecesPerFrame(rung, peerSx1262_); k_ = a < b ? a : b; }
          if (lost) { const double h = 12.0 * frameAirtimeS(rung, kProbeBytes); r.hasHold = true; r.holdUntil = t + (h > 60.0 ? h : 60.0); }
          {                                                           // CQ di gruppo: HELLO con gli slot di risposta
            const uint8_t* sv; size_t sn2;
            if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptSlots, &sv, &sn2) && sn2 == 2 && sv[0] > 0) {
              const uint8_t* kv; size_t kn;
              if (detail::findOpt(f.opts, f.optsLen, kOptGroup, &kv, &kn) && listIndex(kv, kn) >= 0) return r;      // sono fra i gia' sentiti: tace
              char c[kMaxCall + 1];
              memcpy(c, call_, callLen_); c[callLen_] = 0;
              helloSlot_ = mesh::slotOf(c, sv[1], sv[0]);
              slot_ = -1; inGroup_ = false; gsess_ = f.sess; haveGsess_ = true;
            }
          }
          int rs = 0, sn = 0;
          if (hello_) { rs = s8round(rssi); sn = s8round(snr); }
          r.len = encHello(buf_, sizeof(buf_), sess_, call_, callLen_, sx1262_, mask(), static_cast<uint8_t>(maxFrame(kRendezvous, sx1262_)), 100, true, hello_ ? &rs : nullptr, hello_ ? &sn : nullptr, ownHasPos_ ? ownPos_ : nullptr, nullptr, 0);   // la risposta porta la posizione di chi risponde (07/12/2026: serve alla mappa di chi invia)
          r.frame = buf_;
          return r;
        }
        return r;
      case PROBE:
        if (f.idx == 0) { sumR_ = sumS_ = 0; nSamples_ = 0; probeHeard_ = 0; }
        addSample(rssi, snr);
        probeHeard_++; probeCount_ = f.count; probeRung_ = f.rung;
        return r;
      case MODE_SET:
        k_ = f.k;
        r.len = encModeAck(buf_, sizeof(buf_), sess_, f.rung); r.frame = buf_; r.rungAfter = f.rung;
        return r;
      case OFFER:
        if (ownSet_ && f.size == ownSize_ && f.crc == ownCrc_) { ignoreAppend(f.sess); return r; }       // e' il mio stesso oggetto che torna indietro: nessuna risposta
        if (!accepting_ || f.size > maxBytes_ || !typeAllowed(f.objType)) {                  // non accetta: tace (o, per i nodi, ABORT con motivo), anche per i frame successivi di questa sessione
          ignoreAppend(f.sess);
          const bool group = f.hasOpts && [&] { const uint8_t* gv; size_t gn; return detail::findOpt(f.opts, f.optsLen, kOptGroup, &gv, &gn); }();
          if (rejectReply_ && !group) {
            uint8_t reason = refuseReason_, retry = refuseRetry_;
            if (f.size > maxBytes_ && accepting_) { reason = ABORT_BIG; retry = kRetryNever; }
            else if (!typeAllowed(f.objType) && accepting_) { reason = ABORT_TYPE; retry = kRetryNever; }
            r.len = encAbortRetry(buf_, sizeof(buf_), f.sess, reason, retry); r.frame = buf_; aborts_++;
          }
          return r;
        }
        {
          const uint8_t* gv; size_t gn;
          if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptGroup, &gv, &gn)) {         // CQ di gruppo: sono nell'elenco? la mia posizione e' il mio slot
            const int idx = listIndex(gv, gn);
            if (idx < 0) { ignoreAppend(f.sess); return r; }
            inGroup_ = true; slot_ = idx; gsess_ = f.sess; haveGsess_ = true;        // anche senza HELLO a slot (ripetitori, 02/12/2026): si risponde nel proprio slot
          }
        }
        if (rxActive_ && haveOffer_ && offerSess_ != f.sess && objSize_ == f.size && nPieces_ == f.nPieces && objCrc_ == f.crc && nl_ == f.nl && sameLayers(f)) {
          if (ppRelays_) ppSessions_++;
          r.len = encAccept(buf_, sizeof(buf_), sess_, f.nl, static_cast<uint8_t>(window_), 1); r.frame = buf_;       // lo stesso oggetto in un'altra sessione (un ripetitore, 01/12/2026): una mappa sola, non si ricomincia
          return r;
        }
        offerSess_ = f.sess;
        {
          const uint8_t* pv; size_t pn;
          if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptPp, &pv, &pn) && pn == 3) { ppRelays_ = pv[0]; ppGuard10_ = pv[1]; ppRung_ = pv[2]; ppSessions_ = 1; }     // ping-pong (02/12/2026)
          const uint8_t* dv; size_t dn;
          destCall_[0] = 0;
          if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptDest, &dv, &dn) && dn <= kMaxCall) { memcpy(destCall_, dv, dn); destCall_[dn] = 0; }
          finalCall_[0] = 0; radioOnly_ = false;
          { const uint8_t* rv; size_t rn; if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptRoute, &rv, &rn) && rn == 1 && rv[0] == 1) radioOnly_ = true; }
          if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptFinal, &dv, &dn) && dn <= kMaxCall) { memcpy(finalCall_, dv, dn); finalCall_[dn] = 0; }
          relayRole_ = isRelayFor(f);
          nGroup_ = 0;
          if (f.hasOpts && detail::findOpt(f.opts, f.optsLen, kOptGroup, &dv, &dn)) {
            size_t i = 0;
            while (i < dn && nGroup_ < 8) { const size_t l = dv[i]; if (l == 0 || l > kMaxCall || i + 1 + l > dn) break; memcpy(groupCall_[nGroup_], dv + i + 1, l); groupCall_[nGroup_][l] = 0; nGroup_++; i += 1 + l; }
          }
        }
        rxActive_ = true;
        objType_ = f.objType; objSize_ = f.size; objCrc_ = f.crc; offerHasPos_ = f.hasPos;
        if (f.hasPos) memcpy(offerPos_, f.pos, 7);
        peerCallLen_ = f.callLen > kMaxCall ? kMaxCall : f.callLen; memcpy(peerCall_, f.call, peerCallLen_); peerCall_[peerCallLen_] = 0;
        nPieces_ = f.nPieces > kMaxPieces ? kMaxPieces : f.nPieces; haveOffer_ = true; nl_ = f.nl;
        for (int i = 0; i < f.nl; i++) layerEnds_[i] = f.layerEnds[i];
        memset(have_, 0, sizeof(have_));
        store_->reset(nPieces_);
        r.len = encAccept(buf_, sizeof(buf_), sess_, f.nl, static_cast<uint8_t>(window_), 1); r.frame = buf_;
        return r;
      case DATA: {
        windowHeard_++;
        if (f.widx > winMax_) winMax_ = f.widx;
        if (f.flags & F_LAST_WINDOW) winLast_ = f.widx;
        addSample(rssi, snr);
        const size_t np = (f.payloadLen + kPiece - 1) / kPiece;
        for (size_t i = 0; i < np; i++) {
          const size_t idx = f.offset + i;
          if (idx < static_cast<size_t>(nPieces_)) {
            const size_t o = i * kPiece, n = f.payloadLen - o < kPiece ? f.payloadLen - o : kPiece;
            store_->put(static_cast<uint16_t>(idx), f.payload + o, n);
            have_[idx >> 3] |= static_cast<uint8_t>(1u << (idx & 7));
          }
        }
        return r;
      }
      case DONE: {
        int nOk = 0;
        while (nOk < nPieces_ && hasPiece(nOk)) nOk++;
        // i primi nbytes byte dei pezzi consecutivi: lunghezza e CRC
        uint32_t crc = 0;
        size_t have = 0;
        uint8_t pb[kPiece];
        for (int i = 0; i < nOk && have < f.nbytes; i++) {
          size_t n = store_->get(static_cast<uint16_t>(i), pb);
          if (n > f.nbytes - have) n = f.nbytes - have;
          crc = crc32Update(crc, pb, n);
          have += n;
        }
        hasDone_ = true; doneOk_ = have == f.nbytes && crc == f.crc; doneLayers_ = f.layers; doneBytes_ = f.nbytes; doneCount_++; rxActive_ = false;
        r.len = encStatus(buf_, sizeof(buf_), sess_, static_cast<uint16_t>(nOk), 0, 0, 0, 0, f.layers, 1); r.frame = buf_;
        return r;
      }
      default: return r;
    }
  }

  // quanti frame sono partiti nella finestra, dagli indici dei frame sentiti: dal frame di ultima finestra se si e' sentito, altrimenti dal piu' alto indice sentito
  int sentBlocks() const { return (winLast_ >= 0 ? winLast_ : winMax_) + 1; }
  // STATUS alla fine di una finestra: base = primo pezzo mancante, un bit per blocco di k pezzi; la perdita e' misurata sui frame della finestra.
  size_t status(uint8_t* out, size_t cap) {
    const int sentBlocks = this->sentBlocks(), k = k_;
    int base = 0;
    while (base < nPieces_ && hasPiece(base)) base++;
    uint64_t bm = 0;
    for (int i = 0; i < 64; i++) {
      const int lo = base + i * k;
      if (lo >= nPieces_) break;
      bool all = true;
      for (int p = lo; p < lo + k && p < nPieces_; p++) if (!hasPiece(p)) { all = false; break; }
      if (all) bm |= 1ULL << (63 - i);
    }
    const double rs = nSamples_ ? static_cast<double>(sumR_ / nSamples_) : -128.0, sn = nSamples_ ? static_cast<double>(sumS_ / nSamples_) : -128.0;
    const double loss = sentBlocks ? 100.0 * (1 - static_cast<double>(windowHeard_ < sentBlocks ? windowHeard_ : sentBlocks) / sentBlocks) : 0.0;
    int ld = 0;
    if (haveOffer_) for (int i = 0; i < nl_; i++) if (base >= layerEnds_[i]) ld++;
    sumR_ = sumS_ = 0; nSamples_ = 0; windowHeard_ = 0; winMax_ = winLast_ = -1;
    return encStatus(out, cap, sess_, static_cast<uint16_t>(base), bm, s8round(rs), s8round(sn), static_cast<int>(loss), static_cast<uint8_t>(ld), 0);
  }
  // il PROBE-REPORT a timer, dopo la raffica: 0 se non ha sentito nessun PROBE
  size_t probeReport(uint8_t* out, size_t cap) {
    if (probeHeard_ == 0) return 0;
    const double rs = static_cast<double>(sumR_ / nSamples_), sn = static_cast<double>(sumS_ / nSamples_);
    const size_t n = encProbeReport(out, cap, sess_, static_cast<uint8_t>(probeRung_), static_cast<uint8_t>(probeCount_), static_cast<uint8_t>(probeHeard_), s8round(rs), s8round(sn));
    sumR_ = sumS_ = 0; nSamples_ = 0; probeHeard_ = 0;
    return n;
  }

 private:
  static uint32_t crc32Update(uint32_t crc, const uint8_t* d, size_t n) { return crc32(d, n, crc); }
  bool hasPiece(int i) const { return (have_[i >> 3] >> (i & 7)) & 1; }
  void addSample(double r, double s) { sumR_ += r; sumS_ += s; nSamples_++; }
  bool sx1262_, tcxo_;
  int window_;
  bool hello_;
  Store* store_;
  uint16_t unsupported_;
  double khz_;
  uint8_t call_[kMaxCall + 1];
  size_t callLen_ = 0;
  uint16_t sess_ = 0;
  // posizione del mio nominativo (senza distinguere maiuscole) in un elenco 'lunghezza + ASCII'; -1 se non c'e' o l'elenco e' troncato
  int listIndex(const uint8_t* v, size_t n) const {
    size_t i = 0;
    int pos = 0;
    while (i < n) {
      const size_t l = v[i];
      if (l == 0 || i + 1 + l > n) return -1;
      bool same = l == callLen_;
      for (size_t k = 0; same && k < l; k++) same = toupper(v[i + 1 + k]) == toupper(call_[k]);
      if (same) return pos;
      i += 1 + l; pos++;
    }
    return -1;
  }
  void ignoreAppend(uint16_t s) { ignored_[nIgnored_ % 4] = s; nIgnored_++; }
  bool typeAllowed(uint8_t t) const { return t >= 32 || ((typeMask_ >> t) & 1u); }
  int helloSlot_ = -1, slot_ = -1;
  uint16_t gsess_ = 0;
  bool haveGsess_ = false, inGroup_ = false;
  uint16_t ignored_[4] = {0, 0, 0, 0};
  int nIgnored_ = 0;
  bool isIgnored(uint16_t s) const { const int n = nIgnored_ < 4 ? nIgnored_ : 4; for (int i = 0; i < n; i++) if (ignored_[i] == s) return true; return false; }
  void forget(uint16_t s) { const int n = nIgnored_ < 4 ? nIgnored_ : 4; for (int i = 0; i < n; i++) if (ignored_[i] == s) { ignored_[i] = ignored_[n - 1]; nIgnored_ = n - 1; return; } }
  bool haveCaps_ = false, peerSx1262_ = false;
  uint16_t peerMask_ = 0;
  bool haveOffer_ = false;
  int nPieces_ = 0, nl_ = 0;
  uint16_t layerEnds_[kMaxLayers];
  uint8_t have_[kMaxPieces / 8];
  long double sumR_ = 0, sumS_ = 0;
  int nSamples_ = 0, windowHeard_ = 0, probeHeard_ = 0, probeCount_ = 0, probeRung_ = 0;
  uint16_t offerSess_ = 0; bool abortReq_ = false; uint8_t abortReason_ = 0, abortRetry_ = 0;
  int ppRelays_ = 0, ppGuard10_ = 0, ppRung_ = 0, nGroup_ = 0, ppSessions_ = 0;
  bool relayRole_ = false;
  char destCall_[kMaxCall + 1] = {0};
  char finalCall_[kMaxCall + 1] = {0};
  bool radioOnly_ = false;
  char groupCall_[8][kMaxCall + 1] = {};
  bool sameLayers(const Msg& f) const { for (int i = 0; i < f.nl; i++) if (layerEnds_[i] != f.layerEnds[i]) return false; return true; }
  bool ownSet_ = false; uint32_t ownSize_ = 0, ownCrc_ = 0;
  bool rejectReply_ = false; uint8_t refuseReason_ = ABORT_BUSY, refuseRetry_ = 20; uint32_t typeMask_ = 0xFFFFFFFFu, aborts_ = 0, wakeCount_ = 0, dataHelloCount_ = 0; double wakeAt_ = 0; char wakeCall_[kMaxCall + 1] = {0}, dataHelloCall_[kMaxCall + 1] = {0};
  bool hasDone_ = false, doneOk_ = false, accepting_ = true, offerHasPos_ = false, rxActive_ = false;
  uint32_t maxBytes_ = 0xFFFFFFFFu, objSize_ = 0, objCrc_ = 0, doneBytes_ = 0;
  uint8_t peerCall_[kMaxCall + 1] = {0}, objType_ = 0, offerPos_[7] = {0}, ownPos_[7] = {0}, doneLayers_ = 0;
  bool ownHasPos_ = false;
  size_t peerCallLen_ = 0;
  int doneCount_ = 0;
  int k_ = 1, winMax_ = -1, winLast_ = -1;
  uint8_t buf_[64];
};

// ------------------------------------------------------------------------------------------------------------------------------------ il mittente
struct Action {
  enum Kind { None, Exchange, Probe, ModeSet, Burst, Status, Wait, Rand, SetRung, HoldClear, Legacy, GExchange, GProbe, GModeSet, GStatus } kind = None;     // G...: CQ di gruppo, le risposte arrivano a slot
  const uint8_t* frame = nullptr;   // Exchange, ModeSet: il frame
  size_t len = 0;
  uint8_t expect = 0;               // Exchange: tipo atteso
  int tries = 0;                    // Exchange
  int count = 0;                    // Probe, Burst: numero di frame (si leggono con Sender::frameAt)
  int target = 0;                   // ModeSet, SetRung
  double seconds = 0;               // Wait
  int nslots = 0;                   // GExchange, GProbe, GModeSet, GStatus: slot di risposta da ascoltare
};
struct Answer {
  enum Kind { None, FrameIn, Rnd, Bool, Slots } kind = None;
  Msg msg;                          // FrameIn: il frame decodificato
  int n = 0;                        // Slots: risposte sentite (in ordine di slot; i puntatori alle opzioni dei Msg non valgono)
  uint8_t slot[kGroupMax];
  Msg slotMsg[kGroupMax];
  double rnd = 0;
  bool b = false;
};
// Dove stanno i byte dell'oggetto da mandare. In memoria (MemSource) oppure altrove (il telefono, con una piccola cache nella scheda):
// read() dice false se i byte non ci sono ancora (il mezzo aspetta e riprova).
struct ObjectSource {
  virtual ~ObjectSource() {}
  virtual bool read(size_t off, size_t n, uint8_t* out) = 0;
  virtual uint32_t crcAll() = 0;                          // CRC32 di tutto l'oggetto (nota dall'inizio)
  virtual bool crcPrefix(size_t n, uint32_t* crc) = 0;    // CRC32 dei primi n byte (false se non ancora noto)
};
class MemSource : public ObjectSource {
 public:
  MemSource(const uint8_t* d, size_t n) : d_(d), n_(n) {}
  bool read(size_t off, size_t n, uint8_t* out) override { if (off + n > n_) return false; memcpy(out, d_ + off, n); return true; }
  uint32_t crcAll() override { return crc32(d_, n_); }
  bool crcPrefix(size_t n, uint32_t* crc) override { if (n > n_) n = n_; *crc = crc32(d_, n); return true; }
 private:
  const uint8_t* d_;
  size_t n_;
};
constexpr size_t kMaxFramePayload = 256;
enum FrameRes { FR_OK, FR_PENDING, FR_ERR };

enum FailKind { FAIL_NONE, FAIL_HELLO, FAIL_NEGOZIAZIONE, FAIL_OFFER, FAIL_BUDGET, FAIL_PROGRESSO, FAIL_RICERCA, FAIL_DONE, FAIL_GRUPPO, FAIL_ABORT };      // FAIL_ABORT (16/12/2026): l'altra stazione (di solito il nodo) ha interrotto con un ABORT; motivo e riprova in Sender::abortReason()/abortRetryS()

#define VL_CO_BEGIN switch (pc) { case 0:
#define VL_CO_YIELD(a) do { pc = __LINE__; return (a); case __LINE__:; } while (0)
#define VL_CO_FINISH do { done = true; pc = 0; return Action(); } while (0)
#define VL_CO_FAIL(k) do { s.fail_ = (k); done = true; pc = 0; return Action(); } while (0)
#define VL_CO_END } done = true; pc = 0; return Action()
#define VL_CO_AWAIT(sub, ...) do { sub.start(__VA_ARGS__); for (;;) { tmp = sub.step(s); if (sub.done) break; VL_CO_YIELD(tmp); } if (s.fail_ != FAIL_NONE) VL_CO_FINISH; } while (0)

class Sender {
 public:
  Sender(uint16_t sess, const uint8_t* call, size_t callLen, bool sx1262, bool tcxo, ObjectSource* obj, size_t objLen, const uint16_t* layerEnds, int nl, double budget, int window, int probesR10, uint16_t unsupported = 0, uint8_t objType = 0, double khz = kDefaultKhz)
      : sess_(sess), sx1262_(sx1262), tcxo_(tcxo), obj_(obj), objLen_(objLen), objType_(objType), nl_(nl), budget_(budget), window_(window), probesR10_(probesR10), unsupported_(unsupported), khz_(khz) {
    callLen_ = callLen > kMaxCall ? kMaxCall : callLen; memcpy(call_, call, callLen_);
    for (int i = 0; i < nl && i < kMaxLayers; i++) layerEnds_[i] = layerEnds[i];
    nPieces_ = static_cast<int>((objLen + kPiece - 1) / kPiece);
    memset(acked_, 0, sizeof(acked_));      // prima del trasferimento il bitmap non era azzerato: con l'oggetto sullo heap l'avanzamento mostrava un 47% inventato gia' al primo contatto (04/12/2026)
  }
  // Una ripresa: il mezzo passa ora, gradino, "in ricerca" e la risposta all'azione precedente (la prima volta: Answer vuota). Ritorna la prossima azione.
  Action resume(const Answer& a, double t, int rung, bool lost) {
    ans_ = a; t_ = t; rung_ = rung; lost_ = lost;
    if (fin_) return Action();
    Action act = top_.step(*this);
    if (top_.done) fin_ = true;
    return act;
  }
  bool finished() const { return fin_; }
  FailKind failure() const { return fail_; }
  uint16_t sess() const { return sess_; }
  // ABORT ricevuto dall'altra stazione (docs/hello-r10-nodo-v3.md 15.3): l'invio si ferma subito, nessun altro frame in aria. Motivo (AbortReason) e riprova (0 = mai, 1-254 s, 255 = oltre).
  void onAbort(uint8_t reason, uint8_t retryS) { if (fin_) return; abortReason_ = reason; abortRetryS_ = retryS; fail_ = FAIL_ABORT; fin_ = true; }
  uint8_t abortReason() const { return abortReason_; }
  uint8_t abortRetryS() const { return abortRetryS_; }
  bool ok() const { return fin_ && fail_ == FAIL_NONE; }
  // calendario della ricerca (solo R10 finche' non si conosce l'altra stazione)
  int scanOrderOrRendezvous(uint8_t* out) const { if (!peerKnown_) { out[0] = kRendezvous; return 1; } return scanOrder(out); }
  int layersDelivered() const { return resLayers_; }
  uint32_t bytesDelivered() const { return resBytes_; }
  double tHello() const { return tHello_; }
  bool helloWaiting() const { return helloWaiting_; }
  double tTransfer0() const { return tTransfer0_; }
  // i frame di un'azione Probe o Burst
  FrameRes frameAt(const Action& a, int i, uint8_t* out, size_t cap, size_t* len) {
    if (a.kind == Action::Probe || a.kind == Action::GProbe) { *len = encProbe(out, cap, sess_, static_cast<uint8_t>(probeRung_), static_cast<uint8_t>(i), static_cast<uint8_t>(a.count), kProbeBytes - 7); return *len != 0 ? FR_OK : FR_ERR; }
    if (a.kind != Action::Burst || i >= a.count) return FR_ERR;
    const BurstItem& b = burst_[i];
    if (b.abort) { *len = encAbort(out, cap, sess_, 1); return FR_OK; }
    const size_t from = static_cast<size_t>(b.start) * kPiece, to = (static_cast<size_t>(b.start) + b.pieces) * kPiece;
    const size_t end = to < objLen_ ? to : objLen_;
    const size_t n = end > from ? end - from : 0;
    uint8_t buf[kMaxFramePayload];
    if (n > sizeof(buf)) return FR_ERR;
    if (n && !obj_->read(from, n, buf)) return FR_PENDING;
    *len = encData(out, cap, sess_, static_cast<uint16_t>(b.start), buf, n, b.flags, b.widx);
    return *len != 0 ? FR_OK : FR_ERR;
  }
  // posizione (7 byte: tipo + locatore/GPS) da mettere nell'OFFER; senza, l'OFFER non la porta (prove di conformita')
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); hasPos_ = true; }
  // destinatario (1-12 caratteri ASCII): va in HELLO e OFFER come opzione 5, maiuscolo; vuoto = come prima
  void setDest(const uint8_t* d, size_t n) {
    destOptLen_ = 0;
    if (!d || n == 0 || n > 12) return;
    destOpt_[0] = kOptDest; destOpt_[1] = static_cast<uint8_t>(n);
    for (size_t i = 0; i < n; i++) destOpt_[2 + i] = static_cast<uint8_t>(toupper(d[i]));
    destOptLen_ = n + 2;
  }
  // destinatario FINALE (invio via nodo, 06/12/2026): va solo nell'OFFER come opzione 10; l'opzione 5 e' il nodo a cui si manda. Vuoto = nessun destinatario finale.
  void setFinal(const uint8_t* d, size_t n) {
    finalOptLen_ = 0;
    if (!d || n == 0 || n > 12) return;
    finalOpt_[0] = kOptFinal; finalOpt_[1] = static_cast<uint8_t>(n);
    for (size_t i = 0; i < n; i++) finalOpt_[2 + i] = static_cast<uint8_t>(toupper(d[i]));
    finalOptLen_ = n + 2;
  }
  // via nodo con NET spento (06/12/2026): il nodo non deve usare Internet; opzione 11 = 1 nell'OFFER, solo se c'e' un destinatario finale
  void setRadioOnly(bool r) { radioOnly_ = r; }
  // CQ di gruppo: `nSlots` risposte al massimo (1-8); il destinatario di HELLO e OFFER e' "CQ". Da chiamare prima del primo poll.
  void setGroup(int nSlots) {
    group_ = nSlots < 1 ? 1 : (nSlots > kGroupMax ? kGroupMax : nSlots);
    destOpt_[0] = kOptDest; destOpt_[1] = 2; destOpt_[2] = 'C'; destOpt_[3] = 'Q'; destOptLen_ = 4;
  }
  int groupSize() const { return nMem_; }
  bool memberAlive(int i) const { return i >= 0 && i < nMem_ && memAlive_[i]; }
  bool memberDone(int i) const { return doneGot_ >> i & 1; }
  const uint8_t* memberCall(int i) const { return heard_[memHeard_[i]].call; }
  // Stazioni da ritentare dopo l'invio: la copertura migliore e la peggiore fra quelle rimaste senza oggetto (fuori dalla media, uscite, senza DONE). Ritorna quante (0-2) e i nominativi.
  int retryTargets(char out[2][kMaxCall + 1]) const {
    double lv[2 * kGroupMax]; bool has[2 * kGroupMax]; int who[2 * kGroupMax]; int n = 0;
    bool isMem[kGroupMax] = {};
    for (int i = 0; i < nMem_; i++) isMem[memHeard_[i]] = true;
    for (int h = 0; h < nHeard_; h++) if (!isMem[h]) { lv[n] = heard_[h].level; has[n] = heard_[h].has; who[n++] = h; }
    for (int i = 0; i < nMem_; i++) if (!(memAlive_[i] && (doneGot_ >> i & 1))) { const int h = memHeard_[i]; lv[n] = heard_[h].level; has[n] = heard_[h].has; who[n++] = h; }
    int sel[2];
    const int m = v3::retryTargets(lv, has, n, sel);
    for (int j = 0; j < m; j++) { memcpy(out[j], heard_[who[sel[j]]].call, heard_[who[sel[j]]].callLen); out[j][heard_[who[sel[j]]].callLen] = 0; }
    return m;
  }
  int nPieces() const { return nPieces_; }
  int piecesAcked() const { int n = 0; for (int i = 0; i < nPieces_; i++) if (acked(i)) n++; return n; }

  // Diagnostica della negoziazione (03/12/2026): livello stimato dalla risposta all'HELLO o dalle PROBE (dBm), maschera dei gradini comuni con l'altra scheda e il gradino piu' veloce con margine
  bool hasLevel() const { return hasRssiEst_ || hasHelloMetrics_; }
  double levelEstimate() const { return hasHelloMetrics_ ? helloRssi_ : rssiEst_; }
  uint16_t commonRungMask() const { return commonMask(sx1262_, mask(), peerSx1262_, caps_.rungMask); }
  bool peerCapsKnown() const { return peerKnown_; }
  // chi ha risposto all'HELLO e dove si trova (se la risposta porta la posizione): per la mappa dell'app
  bool peerHasPos() const { return peerKnown_ && caps_.hasPos; }
  const uint8_t* peerPos() const { return caps_.pos; }
  const uint8_t* peerCallBytes() const { return caps_.call; }
  size_t peerCallLen() const { return caps_.callLen; }
  // Fase dell'invio per l'OLED e l'app (04/12/2026): cosa sta facendo il mittente e a quale gradino. Solo osservazione: non cambia il protocollo.
  enum Phase : uint8_t { PH_IDLE = 0, PH_HELLO = 1, PH_MEASURE = 2, PH_SWITCH = 3, PH_PROBE = 4, PH_TRANSFER = 5, PH_RESYNC = 6 };
  uint8_t phase() const { return phase_; }
  int phaseTarget() const { return phaseTarget_; }        // gradino a cui si sta passando (PH_SWITCH) o che si sta provando (PH_PROBE); -1 se non c'e'
  uint32_t phaseSeq() const { return phaseSeq_; }         // cresce a ogni cambio di fase: serve a scrivere una riga di registro per ogni passo
  int probeRung() const { return probeShownRung_; }       // ultimo gradino provato e il risultato (PROBE ricevute su attese, livello stimato)
  int probeReceived() const { return probeRec_; }
  int probeExpected() const { return probeExp_; }
  double probeLevel() const { return probeLevel_; }
  bool probeFresh() const { return probeFresh_; }          // il risultato della prova e' arrivato (la fase PH_PROBE resta la stessa)
  // Coda dei passi (osservazione): a ogni cambio di fase e a ogni risultato di prova si accoda un evento; il guscio li ritira e li scrive nel registro, sull'OLED e all'app.
  // Servono perche' una negoziazione che va bene passa da misura, cambio, prova e trasferimento nella stessa chiamata e lo stato istantaneo non farebbe vedere niente.
  bool popPhaseEvent(PhaseView* out) { if (evTail_ == evHead_) return false; *out = ev_[evTail_]; evTail_ = (evTail_ + 1) % kEvQ; return true; }
  void noteProbe(int rung, bool ok, int rec, int exp, double level) { probeShownRung_ = rung; probeRec_ = ok ? rec : 0; probeExp_ = ok ? exp : 0; probeLevel_ = ok ? level : 0; probeFresh_ = true; phaseSeq_++; pushEv(); }
  // Gradino bloccato (comando seriale GRADINO, 04/12/2026): -1 = negoziazione normale; 0-14 = si negozia solo il passaggio a quel gradino e non si scende ne' si sale. Serve alle prove sul campo.
  void setForcedRung(int r) { forced_ = (r >= 0 && r < kRungCount) ? r : -1; }
  int forcedRung() const { return forced_; }
  bool forcedMissed() const { return forcedMiss_; }
  void clearForcedMiss() { forcedMiss_ = false; }
  void setPhase(uint8_t p, int target = -1) { if (phase_ != p || phaseTarget_ != target) { phase_ = p; phaseTarget_ = target; probeFresh_ = false; phaseSeq_++; pushEv(); } }
  void pushEv() {
    PhaseView v; v.sending = true; v.phase = phase_; v.cur = rung_; v.target = phaseTarget_; v.probeFresh = probeFresh_; v.probeRung = probeShownRung_; v.probeRec = probeRec_; v.probeExp = probeExp_;
    v.hasLevel = probeFresh_ ? (probeExp_ > 0) : hasLevel(); v.level = probeFresh_ ? probeLevel_ : levelEstimate(); v.forced = forced_ >= 0;
    ev_[evHead_] = v; evHead_ = (evHead_ + 1) % kEvQ; if (evHead_ == evTail_) evTail_ = (evTail_ + 1) % kEvQ;      // piena: si perde il piu' vecchio
  }
 private:
  struct BurstItem { bool abort; int start; int pieces; uint8_t flags; uint8_t widx; };

  // ----- comodi -----
  uint16_t mask() const { return static_cast<uint16_t>(rungMask(sx1262_, tcxo_, khz_) & ~unsupported_); }
  int kFor(int rung) const { const int a = piecesPerFrame(rung, sx1262_), b = piecesPerFrame(rung, peerSx1262_); return a < b ? a : b; }
  int allowed(int* out) const {
    const uint16_t m = commonMask(sx1262_, mask(), peerSx1262_, caps_.rungMask);
    int n = 0;
    for (int r = 0; r < kRungCount; r++) if (m >> r & 1) out[n++] = r;
    return n;
  }
  int scanOrder(uint8_t* out) const { return scanOrderFor(sx1262_, mask(), peerSx1262_, caps_.rungMask, out); }
  Action exchange(const uint8_t* fr, size_t n, uint8_t expect, int tries) { Action a; a.kind = Action::Exchange; a.frame = fr; a.len = n; a.expect = expect; a.tries = tries; return a; }
  Action mkHello() { const size_t n = helloFrame(); return exchange(tx_, n, HELLO, 1); }
  Action mkProbe() { Action a; a.kind = Action::Probe; a.count = rung_ <= kRendezvous ? probesR10_ : 4; probeRung_ = rung_; return a; }
  Action mkModeSet(int target, int k, int rep) {
    txLen_ = encModeSet(tx_, sizeof(tx_), sess_, static_cast<uint8_t>(target), static_cast<uint8_t>(k), static_cast<uint8_t>(rep));
    Action a; a.kind = Action::ModeSet; a.frame = tx_; a.len = txLen_; a.target = target; return a;
  }
  Action gexchange(const uint8_t* fr, size_t n, uint8_t expect, int nslots) { Action a; a.kind = Action::GExchange; a.frame = fr; a.len = n; a.expect = expect; a.nslots = nslots; a.tries = 1; return a; }
  Action mkGProbe() { Action a; a.kind = Action::GProbe; a.count = rung_ <= kRendezvous ? probesR10_ : 4; a.nslots = nMem_; probeRung_ = rung_; return a; }
  Action mkGModeSet(int target, int k, int rep) {
    txLen_ = encModeSet(tx_, sizeof(tx_), sess_, static_cast<uint8_t>(target), static_cast<uint8_t>(k), static_cast<uint8_t>(rep));
    Action a; a.kind = Action::GModeSet; a.frame = tx_; a.len = txLen_; a.target = target; a.nslots = nMem_; a.expect = MODE_ACK; return a;
  }
  Action mkGStatus() { Action a; a.kind = Action::GStatus; a.nslots = nMem_; a.expect = STATUS; return a; }
  // HELLO del giro `rnd`: destinatario CQ, slot, e chi e' gia' stato sentito (tace)
  Action mkHelloGroup(int rnd) {
    uint8_t o[96]; size_t on = 0;
    memcpy(o, destOpt_, destOptLen_); on = destOptLen_;
    o[on++] = kOptSlots; o[on++] = 2; o[on++] = static_cast<uint8_t>(group_); o[on++] = static_cast<uint8_t>(rnd & 255);
    if (nHeard_ > 0) {
      const int cnt = nHeard_ < kGroupMax ? nHeard_ : kGroupMax;
      size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
      for (int i = 0; i < cnt; i++) { o[on++] = heard_[i].callLen; memcpy(o + on, heard_[i].call, heard_[i].callLen); on += heard_[i].callLen; }
      o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
    }
    txLen_ = encHello(tx_, sizeof(tx_), sess_, call_, callLen_, sx1262_, mask(), static_cast<uint8_t>(maxFrame(10, sx1262_)), 100, false, nullptr, nullptr, nullptr, o, on);
    return gexchange(tx_, txLen_, HELLO, group_);
  }
  // OFFER con l'elenco dei partecipanti (la posizione e' lo slot di risposta)
  Action mkOfferGroup(uint32_t crc) {
    uint8_t o[112]; size_t on = 0;
    memcpy(o, destOpt_, destOptLen_); on = destOptLen_;
    size_t lenAt = on + 1; o[on++] = kOptGroup; o[on++] = 0;
    for (int i = 0; i < nMem_; i++) { const Heard& h = heard_[memHeard_[i]]; o[on++] = h.callLen; memcpy(o + on, h.call, h.callLen); on += h.callLen; }
    o[lenAt] = static_cast<uint8_t>(on - lenAt - 1);
    txLen_ = encOffer(tx_, sizeof(tx_), sess_, call_, callLen_, objType_, static_cast<uint32_t>(objLen_), kPiece, static_cast<uint16_t>(nPieces_), 0, 0, layerEnds_, static_cast<size_t>(nl_), crc, nullptr, o, on);
    return gexchange(tx_, txLen_, ACCEPT, nMem_);
  }
  bool memberOfSlot(int slot) const { return slot >= 0 && slot < nMem_ && memAlive_[slot]; }
  int aliveCount() const { int n = 0; for (int i = 0; i < nMem_; i++) if (memAlive_[i]) n++; return n; }
  // Chi ha risposto all'HELLO di gruppo (sentito al gradino attuale): registra i nuovi, nell'ordine degli slot. Ritorna quanti sono nuovi.
  int collectHeard() {
    int nw = 0;
    for (int j = 0; j < ans_.n; j++) {
      const Msg& m = ans_.slotMsg[j];
      bool known = false;
      for (int h = 0; h < nHeard_ && !known; h++) {
        known = heard_[h].callLen == m.callLen;
        for (int q = 0; known && q < m.callLen; q++) known = toupper(heard_[h].call[q]) == toupper(m.call[q]);
      }
      if (known || nHeard_ >= group_) continue;
      Heard& h = heard_[nHeard_++];
      h.callLen = m.callLen > kMaxCall ? kMaxCall : m.callLen;
      for (int q = 0; q < h.callLen; q++) h.call[q] = static_cast<uint8_t>(toupper(m.call[q]));
      h.call[h.callLen] = 0;
      h.chip1262 = m.chip != 0; h.mask = m.rungMask; h.has = m.hasMeasure; h.snr = m.snr;
      h.level = m.hasMeasure ? levelDbm(m.rssi, m.snr, rung_) : 0.0;
      nw++;
    }
    return nw;
  }
  // Fine dell'incontro: media ponderata, chi resta dentro, capacita' del gruppo
  void finishHelloGroup(double t0) {
    uint16_t maskAll = 0xFFFF; bool anyOther = false, any1278 = false, allMeas = true;
    double lv[kGroupMax];
    for (int i = 0; i < nHeard_; i++) {
      maskAll &= heard_[i].mask;
      if (heard_[i].chip1262 != sx1262_) anyOther = true;
      if (!heard_[i].chip1262) any1278 = true;
      if (!heard_[i].has) allMeas = false;
      lv[i] = heard_[i].level;
    }
    if (anyOther) maskAll &= static_cast<uint16_t>(~(1u << 3));
    int al[kRungCount], na = 0;
    { const uint16_t cm = commonMask(sx1262_, mask(), !any1278, maskAll);
      for (int r = 0; r < kRungCount; r++) if (cm >> r & 1) al[na++] = r;
      if (!na) al[na++] = kRendezvous; }
    bool inside[kGroupMax];
    const int rungG = weightedSplit(lv, nHeard_, allMeas, al, na, inside);
    nMem_ = 0;
    uint16_t mk = 0xFFFF; bool memAny1278 = false, memOther = false;
    int nMs = 0; double minLvl = 1e9; int minSnr = 127;
    for (int i = 0; i < nHeard_; i++) {
      if (!inside[i]) continue;
      memHeard_[nMem_] = i; memAlive_[nMem_] = true; memSilent_[nMem_] = 0; nMem_++;
      mk &= heard_[i].mask;
      if (!heard_[i].chip1262) memAny1278 = true;
      if (heard_[i].chip1262 != sx1262_) memOther = true;
      if (heard_[i].has) { nMs++; if (heard_[i].level < minLvl) minLvl = heard_[i].level; if (heard_[i].snr < minSnr) minSnr = heard_[i].snr; }
    }
    if (memOther) mk &= static_cast<uint16_t>(~(1u << 3));
    peerSx1262_ = !memAny1278; peerKnown_ = true;
    caps_ = Msg(); caps_.chip = peerSx1262_ ? 1 : 0; caps_.rungMask = mk;
    hasHelloMetrics_ = false;
    if (nMs > 0) {
      hasHelloMetrics_ = true; helloSnr_ = minSnr;
      helloRssi_ = rungG >= 0 ? sensitivityDbm(rungG) + kMarginUpDb : minLvl;
    }
    acks_.reset(nPieces_, nMem_);
    kNow_ = kFor(kRendezvous);
    tHello_ = t_ - t0;
  }

  Action mkSetRung(int r) { Action a; a.kind = Action::SetRung; a.target = r; return a; }
  Action mkBurst(int n) { Action a; a.kind = Action::Burst; a.count = n; return a; }
  Action mkStatus() { Action a; a.kind = Action::Status; return a; }
  Action mkOffer(uint32_t crc) {
    txLen_ = encOffer(tx_, sizeof(tx_), sess_, call_, callLen_, objType_, static_cast<uint32_t>(objLen_), kPiece, static_cast<uint16_t>(nPieces_), 0, 0, layerEnds_, static_cast<size_t>(nl_), crc, hasPos_ ? pos_ : nullptr, offerOpts(), offerOptLen());
    return exchange(tx_, txLen_, ACCEPT, 2);
  }
  Action mkDone(int li, uint32_t* nbytes) {
    const size_t endp = static_cast<size_t>(layerEnds_[li - 1]) * kPiece;
    *nbytes = static_cast<uint32_t>(endp < objLen_ ? endp : objLen_);
    uint32_t c = 0;
    if (!obj_->crcPrefix(*nbytes, &c)) c = 0;      // non succede: i livelli finiscono dopo che i loro byte sono gia' passati
    txLen_ = encDone(tx_, sizeof(tx_), sess_, call_, callLen_, static_cast<uint8_t>(li), *nbytes, c);
    return exchange(tx_, txLen_, STATUS, 4);
  }
  Action mkDoneGroup(int li, uint32_t* nbytes) {
    const size_t endp = static_cast<size_t>(layerEnds_[li - 1]) * kPiece;
    *nbytes = static_cast<uint32_t>(endp < objLen_ ? endp : objLen_);
    uint32_t c = 0;
    if (!obj_->crcPrefix(*nbytes, &c)) c = 0;
    txLen_ = encDone(tx_, sizeof(tx_), sess_, call_, callLen_, static_cast<uint8_t>(li), *nbytes, c);
    return gexchange(tx_, txLen_, STATUS, nMem_);
  }
  // Unisce gli STATUS dei partecipanti (stl[slot], bit in `have`): un pezzo e' confermato se lo hanno TUTTI i partecipanti vivi; RSSI e SNR del piu' debole, perdita del peggiore
  void mergeGroup(const Msg* stl, uint32_t have, int k, Msg* out, double* level) {
    for (int i = 0; i < nMem_; i++) acks_.setAlive(i, memAlive_[i]);
    bool first = true;
    *out = Msg(); out->type = STATUS;
    for (int i = 0; i < nMem_; i++) {
      if (!(have >> i & 1)) continue;
      const Msg& m = stl[i];
      acks_.onStatus(i, m.base, m.bitmap, k);
      const double lv = levelDbm(m.rssi, m.snr, rung_);
      if (first) { out->rssi = m.rssi; out->snr = m.snr; out->lossPct = m.lossPct; out->layersDone = m.layersDone; *level = lv; first = false; }
      else { if (m.rssi < out->rssi) out->rssi = m.rssi; if (m.snr < out->snr) out->snr = m.snr; if (m.lossPct > out->lossPct) out->lossPct = m.lossPct; if (m.layersDone < out->layersDone) out->layersDone = m.layersDone; if (lv < *level) *level = lv; }
    }
    acks_.merged(k, &out->base, &out->bitmap);
  }
  Action wait(double s) { Action a; a.kind = Action::Wait; a.seconds = s; return a; }
  Action simple(Action::Kind k) { Action a; a.kind = k; return a; }
  // HELLO di apertura. Via nodo (17/12/2026) porta anche l'opzione kOptData («dati per il nodo»): il nodo a riposo risponde con l'ACK e apre l'ascolto senza il dialogo a R5.
  size_t helloFrame() {
    uint8_t o[16]; size_t on = destOptLen_; if (on) memcpy(o, destOpt_, on);
    if (dataHello_) { o[on++] = kOptData; o[on++] = 0; }
    return txLen_ = encHello(tx_, sizeof(tx_), sess_, call_, callLen_, sx1262_, mask(), static_cast<uint8_t>(maxFrame(10, sx1262_)), 100, false, nullptr, nullptr, nullptr, on ? o : nullptr, on);
  }
 public:
  void setDataHello(bool on) { dataHello_ = on; }
 private:
  double giveUp() const { const double a = 4.0 * window_ * frameAirtimeS(rung_, kDataHeader + 2 * kPiece); return a > kGiveUpS ? a : kGiveUpS; }
  int predictedBest(double prx, const int* al, int n, double margin) const {
    const double ms[2] = {margin, 3.0};
    for (int j = 0; j < 2; j++) for (int i = 0; i < n; i++) if (prx - sensitivityDbm(al[i]) >= ms[j]) return al[i];
    return al[n - 1];
  }
  bool acked(int p) const { return (acked_[p >> 3] >> (p & 7)) & 1; }
  void setAcked(int p) { acked_[p >> 3] |= static_cast<uint8_t>(1u << (p & 7)); }

  // ----- le procedure (coroutine) -----
  struct Hello { int pc = 0; bool done = false; double wait, t0; Action tmp;
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      wait = 5.0; t0 = s.t_;
      for (;;) {
        VL_CO_YIELD(s.mkHello());
        if (s.ans_.kind == Answer::FrameIn) {
          s.caps_ = s.ans_.msg; s.peerSx1262_ = s.ans_.msg.chip != 0; s.peerKnown_ = true;
          if (s.ans_.msg.hasMeasure) { s.hasHelloMetrics_ = true; s.helloRssi_ = levelDbm(s.ans_.msg.rssi, s.ans_.msg.snr, s.rung_); s.helloSnr_ = s.ans_.msg.snr; }
          s.kNow_ = s.kFor(kRendezvous); s.tHello_ = s.t_ - t0;
          VL_CO_FINISH;
        }
        if (s.rung_ != kRendezvous) VL_CO_YIELD(s.mkSetRung(kRendezvous));      // 14/12/2026: il primo HELLO esce dove la radio e' rimasta (puo' essere il gradino dell'ultima sessione con la stessa stazione); se nessuno risponde si va al gradino di incontro, dove l'altra stazione ascolta a riposo (log: 86 s di HELLO a R0)
        VL_CO_YIELD(s.simple(Action::Rand));
        s.helloWaiting_ = true;
        VL_CO_YIELD(s.wait(wait * (0.8 + 0.4 * s.ans_.rnd)));
        s.helloWaiting_ = false;
        wait = wait * 2 < 60.0 ? wait * 2 : 60.0;
        if (s.t_ - t0 > 600.0) VL_CO_FAIL(FAIL_HELLO);
      }
      VL_CO_END;
    } };
  struct HelloGroup { int pc = 0; bool done = false; double wait, t0; int rnd, empty; Action tmp;
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      wait = 5.0; t0 = s.t_; rnd = 0; empty = 0; s.nHeard_ = 0;
      for (;;) {
        VL_CO_YIELD(s.mkHelloGroup(rnd));
        { const int nw = s.collectHeard(); rnd++; empty = nw == 0 ? empty + 1 : 0; }
        if (s.nHeard_ > 0 && (empty >= 2 || rnd >= 8)) break;        // due giri di fila senza novita': chi manca non c'e'
        if (s.nHeard_ == 0) {
          VL_CO_YIELD(s.simple(Action::Rand));
          VL_CO_YIELD(s.wait(wait * (0.8 + 0.4 * s.ans_.rnd)));
          wait = wait * 2 < 60.0 ? wait * 2 : 60.0;
          if (s.t_ - t0 > 600.0) VL_CO_FAIL(FAIL_HELLO);
        }
      }
      s.finishHelloGroup(t0);
      VL_CO_END;
    } };
  struct OfferGroup { int pc = 0; bool done = false; int attempt, before; uint32_t got; uint32_t crc; Action tmp;
    void start() { pc = 0; done = false; }
    static int pop(uint32_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      crc = s.obj_->crcAll(); got = 0;
      for (attempt = 0; attempt < 4; attempt++) {
        VL_CO_YIELD(s.mkOfferGroup(crc));
        before = pop(got);
        for (int j = 0; j < s.ans_.n; j++) if (s.ans_.slot[j] < s.nMem_) got |= 1u << s.ans_.slot[j];
        if (pop(got) == s.nMem_ || (got && pop(got) == before)) break;     // tutti, o nessuna novita': chi manca ha rifiutato o non sente
      }
      if (!got) VL_CO_FAIL(FAIL_OFFER);
      for (int i = 0; i < s.nMem_; i++) s.memAlive_[i] = got >> i & 1;
      s.offerSent_ = true;
      VL_CO_END;
    } };
  struct ProbeP { int pc = 0; bool done = false; bool ok; int rec, exp, snr; double rssi; Action tmp;      // rssi = livello stimato (dBm)
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      if (s.group_) {
        VL_CO_YIELD(s.mkGProbe());
        ok = false;                                               // il partecipante che sente meno decide
        for (int j = 0; j < s.ans_.n; j++) {
          if (!s.memberOfSlot(s.ans_.slot[j])) continue;
          const Msg& m = s.ans_.slotMsg[j];
          const double lv = levelDbm(m.rssi, m.snr, s.rung_);
          if (!ok) { ok = true; rec = m.received; exp = m.expected; rssi = lv; snr = m.snr; }
          else { if (m.received < rec) rec = m.received; if (lv < rssi) rssi = lv; if (m.snr < snr) snr = m.snr; }
        }
        VL_CO_FINISH;
      }
      VL_CO_YIELD(s.mkProbe());
      ok = s.ans_.kind == Answer::FrameIn;
      if (ok) { rec = s.ans_.msg.received; exp = s.ans_.msg.expected; rssi = levelDbm(s.ans_.msg.rssi, s.ans_.msg.snr, s.rung_); snr = s.ans_.msg.snr; }
      VL_CO_END;
    } };
  struct SwitchP { int pc = 0; bool done = false; bool ok; int target, k, rep, from; uint32_t acked; Action tmp;
    void start(int tg) { pc = 0; done = false; target = tg; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      k = s.kFor(target);
      if (s.group_) {
        acked = 0;
        for (rep = 0; rep < 3; rep++) {
          VL_CO_YIELD(s.mkGModeSet(target, k, rep));
          for (int j = 0; j < s.ans_.n; j++) if (s.memberOfSlot(s.ans_.slot[j])) acked |= 1u << s.ans_.slot[j];
          { bool all = true; for (int i = 0; i < s.nMem_; i++) if (s.memAlive_[i] && !(acked >> i & 1)) all = false; if (all) break; }
          VL_CO_YIELD(s.wait(frameAirtimeS(s.rung_, 8) + 2 * kGuardS));
        }
        if (!acked) { ok = false; VL_CO_FINISH; }
        for (int i = 0; i < s.nMem_; i++) if (s.memAlive_[i] && !(acked >> i & 1)) s.memAlive_[i] = false;       // non ha confermato il cambio: resta indietro, fuori dal gruppo
        VL_CO_YIELD(s.mkSetRung(target));
        s.kNow_ = k;
        VL_CO_YIELD(s.wait(kGuardS));
        ok = true;
        VL_CO_FINISH;
      }
      from = s.rung_;
      for (rep = 0; rep < 3; rep++) {
        VL_CO_YIELD(s.mkModeSet(target, k, rep));
        if (s.ans_.kind == Answer::FrameIn) {
          VL_CO_YIELD(s.mkSetRung(target));
          s.kNow_ = k;
          VL_CO_YIELD(s.wait(kGuardS));
          ok = true;
          VL_CO_FINISH;
        }
        VL_CO_YIELD(s.wait(frameAirtimeS(s.rung_, 8) + 2 * kGuardS));
      }
      // 17/12/2026 (log dell'autore: foto da 73 e 81 s invece di 15): il ricevitore passa al nuovo gradino dopo aver mandato il MODE-ACK, sia che il mittente lo senta o no. Se SOLO l'ACK si e' perso, le
      // ripetizioni al gradino vecchio non le sente piu' nessuno e la ricerca costa 30 s o piu' (test_ack_perso: un ACK perso +37 s, tre +260 s). Dopo le tre ripetizioni di sempre se ne prova UNA al gradino
      // nuovo: se il ricevitore c'e' gia', rimanda l'ACK e si continua senza ricerca. (La terza ripetizione resta al gradino vecchio: sostituirla perderebbe i casi in cui e' il MODE-SET a non essere stato sentito.)
      if (target != from) {
        VL_CO_YIELD(s.mkSetRung(target));
        VL_CO_YIELD(s.mkModeSet(target, k, 2));
        if (s.ans_.kind == Answer::FrameIn) {
          s.kNow_ = k;
          VL_CO_YIELD(s.wait(kGuardS));
          ok = true;
          VL_CO_FINISH;
        }
        if (s.rung_ == target && !s.lost_) VL_CO_YIELD(s.mkSetRung(from));       // nessuna risposta nemmeno al gradino nuovo: si torna dov'eravamo (se il collegamento e' gia' in ricerca, il gradino lo decide lei)
      }
      ok = false;
      VL_CO_END;
    } };
  struct Resync { int pc = 0; bool done = false; double t0; Action tmp;
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      if (s.group_) VL_CO_FAIL(FAIL_RICERCA);                 // nel gruppo la ricerca a calendario non e' ancora prevista
      t0 = s.t_;
      VL_CO_YIELD(s.simple(Action::HoldClear));
      while (!s.lost_) { VL_CO_YIELD(s.wait(1.0)); }          // il mittente entra in ricerca con lo stesso timer del ricevitore
      for (;;) {
        VL_CO_YIELD(s.mkHello());
        if (s.ans_.kind == Answer::FrameIn) {
          s.kNow_ = s.kFor(s.rung_);
          if (s.ans_.msg.hasMeasure) { s.hasHelloMetrics_ = true; s.helloRssi_ = levelDbm(s.ans_.msg.rssi, s.ans_.msg.snr, s.rung_); s.helloSnr_ = s.ans_.msg.snr; }       // 14/12/2026: dopo la ricerca si rinegozia il gradino, non si riparte dal gradino di incontro
          VL_CO_FINISH;
        }
        VL_CO_YIELD(s.simple(Action::Rand));
        VL_CO_YIELD(s.wait(frameAirtimeS(s.rung_, 25) * (1.0 + s.ans_.rnd)));
        {
          uint8_t order[kMaxCalendar];
          const int n = s.scanOrder(order);
          double sum = 0;
          for (int i = 0; i < n; i++) sum += scanDwellS(order[i]);
          const double lim = 3.0 * sum > kGiveUpS ? 3.0 * sum : kGiveUpS;
          if (s.t_ - t0 > lim) VL_CO_FAIL(FAIL_RICERCA);
        }
      }
      VL_CO_END;
    } };
  struct Negotiate { int pc = 0; bool done = false; int al[kRungCount], nAl, fails, attempt, target, slower; bool m_ok, lock; int rec, exp, snr; double rssi; Action tmp;      // rssi = livello stimato (dBm)
    ProbeP probe; SwitchP sw; Resync resync;
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      nAl = s.allowed(al);
      if (s.justReconnected_) { s.justReconnected_ = false; s.hasHelloMetrics_ = false; VL_CO_FINISH; }      // solo dopo un OFFER senza risposta: il collegamento era buono, non serve rinegoziare
      fails = 0;
      for (attempt = 0; attempt < 8; attempt++) {
        if (s.hasHelloMetrics_) { m_ok = true; rec = 1; exp = 1; rssi = s.helloRssi_; snr = s.helloSnr_; s.hasHelloMetrics_ = false; }
        else { s.setPhase(PH_PROBE, s.rung_); VL_CO_AWAIT(probe, ); m_ok = probe.ok; rec = probe.rec; exp = probe.exp; rssi = probe.rssi; snr = probe.snr; s.noteProbe(s.rung_, m_ok, rec, exp, rssi); }
        if (!m_ok) {
          fails++;
          if (fails >= 2) { VL_CO_AWAIT(resync, ); fails = 0; }
          else { VL_CO_YIELD(s.wait(5.0)); }
          continue;
        }
        s.hasRssiEst_ = true; s.rssiEst_ = rssi;
        target = s.predictedBest(rssi, al, nAl, kMarginUpDb);
        if (s.forced_ >= 0) {                                     // gradino bloccato (comando GRADINO): si va a quello, se i due chip lo hanno in comune; sennò negoziazione normale
          bool have = false;
          for (int i = 0; i < nAl; i++) if (al[i] == s.forced_) have = true;
          if (have) target = s.forced_; else s.forcedMiss_ = true;
        }
        lock = s.forced_ >= 0 && target == s.forced_;
        if (target == s.rung_) VL_CO_FINISH;
        if (!lock && target > s.rung_ && rec >= kProbeOk * exp) VL_CO_FINISH;
        s.setPhase(PH_SWITCH, target);
        VL_CO_AWAIT(sw, target);
        if (!sw.ok) { s.setPhase(PH_RESYNC); VL_CO_AWAIT(resync, ); continue; }
        for (;;) {
          s.setPhase(PH_PROBE, s.rung_);
          VL_CO_AWAIT(probe, );
          s.noteProbe(s.rung_, probe.ok, probe.rec, probe.exp, probe.rssi);
          if (lock) VL_CO_FINISH;                                 // bloccato: si trasferisce a quel gradino anche se la prova e' andata male (il risultato resta nell'elenco dei passi)
          if (probe.ok && probe.rec >= kProbeOk * probe.exp) VL_CO_FINISH;
          slower = -1;
          for (int i = 0; i < nAl; i++) if (al[i] > s.rung_) { slower = al[i]; break; }
          if (slower < 0) VL_CO_FINISH;
          s.setPhase(PH_SWITCH, slower);
          VL_CO_AWAIT(sw, slower);
          if (!sw.ok) { s.setPhase(PH_RESYNC); VL_CO_AWAIT(resync, ); break; }
        }
      }
      VL_CO_FAIL(FAIL_NEGOZIAZIONE);
      VL_CO_END;
    } };
  struct StepDown { int pc = 0; bool done = false; bool ok; int al[kRungCount], n, slower; Action tmp; SwitchP sw;
    void start() { pc = 0; done = false; }
    Action step(Sender& s) {
      VL_CO_BEGIN
      n = s.allowed(al); slower = -1;
      for (int i = 0; i < n; i++) if (al[i] > s.rung_) { slower = al[i]; break; }
      if (slower < 0) { ok = true; VL_CO_FINISH; }
      VL_CO_AWAIT(sw, slower);
      ok = sw.ok;
      VL_CO_END;
    } };
  struct Transfer { int pc = 0; bool done = false; Action tmp;
    int attempt, al[kRungCount], nAl, ridBest, base, tl, end, k, goodWindows, upBlock, frontier, nRuns, lastStart, lastPieces, retxCount, newStart, newCount, li, st_attempt, faster, cand, oldRung;
    double lastProgress, est0, loss;
    bool haveAcc, stOk;
    Msg st, stl[kGroupMax];
    uint32_t crcObj, nbytes, stlHave, got;
    double stLevel;
    Negotiate neg; Resync resync; StepDown down; SwitchP sw; ProbeP probe;
    void start() { pc = 0; done = false; }
    static int layerTarget(Sender& s, int ackedPrefix) {
      const double elapsed = s.t_ - s.tTransfer0_;
      int best = 0;
      for (int i = 0; i < s.nl_; i++) {
        const int rem = s.layerEnds_[i] > ackedPrefix ? s.layerEnds_[i] - ackedPrefix : 0;
        const double est = rem ? estimateSeconds(static_cast<uint32_t>(rem) * kPiece, s.rung_, s.sx1262_) : 0.0;
        if (elapsed + est <= s.budget_) best = i;
      }
      return best;
    }
    // costruisce la finestra: prima i pezzi non confermati gia' inviati, poi i nuovi, in frame di al massimo k pezzi consecutivi; al massimo `window` frame
    void buildWindow(Sender& s) {
      const int lim = frontier < end ? frontier : end;
      retxCount = 0;
      for (int p = base; p < lim; p++) if (!s.acked(p)) retxCount++;
      newStart = frontier > base ? frontier : base;
      const int room = s.window_ * k - retxCount;
      newCount = newStart < end ? (end - newStart < (room > 0 ? room : 0) ? end - newStart : (room > 0 ? room : 0)) : 0;
      nRuns = 0;
      int runStart = -1, runLen = 0;
      auto push = [&](int p) -> bool {                      // false = finestra piena
        if (runLen > 0 && p == runStart + runLen && runLen < k) { runLen++; return true; }
        if (runLen > 0) { Sender::BurstItem& b = s.burst_[nRuns++]; b = Sender::BurstItem{false, runStart, runLen, 0, 0}; }
        if (nRuns >= s.window_) { runLen = 0; return false; }
        runStart = p; runLen = 1;
        return true;
      };
      bool full = false;
      for (int p = base; p < lim && !full; p++) if (!s.acked(p)) full = !push(p);
      for (int j = 0; j < newCount && !full; j++) full = !push(newStart + j);
      if (!full && runLen > 0) { Sender::BurstItem& b = s.burst_[nRuns++]; b = Sender::BurstItem{false, runStart, runLen, 0, 0}; }
      for (int i = 0; i < nRuns; i++) {                     // flag e fronte
        Sender::BurstItem& b = s.burst_[i];
        uint8_t fl = 0;
        if (i == nRuns - 1) fl |= F_LAST_WINDOW;
        if (b.start >= base && b.start < lim && !s.acked(b.start)) fl |= F_RETX;
        const int endp = b.start + b.pieces;
        for (int e = 0; e < s.nl_; e++) if (s.layerEnds_[e] == endp) fl |= F_LAYER_END;
        if (endp == s.nPieces_) fl |= F_LAST_OBJECT;
        b.flags = fl;
        b.widx = static_cast<uint8_t>(i);
        if (endp > frontier) frontier = endp;
      }
    }
    Action step(Sender& s) {
      VL_CO_BEGIN
      crcObj = s.obj_->crcAll();
      haveAcc = s.offerSent_;                                      // CQ di gruppo: l'OFFER e' gia' andato con l'elenco dei partecipanti
      for (attempt = 0; attempt < 4 && !s.offerSent_; attempt++) {
        VL_CO_YIELD(s.mkOffer(crcObj));
        haveAcc = s.ans_.kind == Answer::FrameIn;
        if (haveAcc) break;
        VL_CO_AWAIT(resync, );
        s.justReconnected_ = true;
        VL_CO_AWAIT(neg, );
      }
      if (!haveAcc) VL_CO_FAIL(FAIL_OFFER);
      s.tTransfer0_ = s.t_;
      nAl = s.allowed(al);
      ridBest = s.forced_ >= 0 ? s.rung_ : s.hasRssiEst_ ? (s.rung_ < s.predictedBest(s.rssiEst_, al, nAl, 3.0) ? s.rung_ : s.predictedBest(s.rssiEst_, al, nAl, 3.0)) : s.rung_;
      est0 = estimateSeconds(static_cast<uint32_t>(s.layerEnds_[0]) * kPiece, ridBest, s.sx1262_);
      if (est0 > s.budget_) {
        s.burst_[0] = Sender::BurstItem{true, 0, 0, 0, 0};
        VL_CO_YIELD(s.mkBurst(1));
        VL_CO_FAIL(FAIL_BUDGET);
      }
      memset(s.acked_, 0, sizeof(s.acked_));
      frontier = 0; goodWindows = 0; upBlock = 0; lastProgress = s.t_;
      for (;;) {
        base = 0;
        while (base < s.nPieces_ && s.acked(base)) base++;
        tl = layerTarget(s, base);
        end = s.layerEnds_[tl];
        if (base >= end) break;
        k = s.kNow_;
        buildWindow(s);
        VL_CO_YIELD(s.mkBurst(nRuns));
        stOk = false; stlHave = 0;
        for (st_attempt = 0; st_attempt < kStatusRetries; st_attempt++) {
          if (s.group_) {
            VL_CO_YIELD(s.mkGStatus());
            for (int j = 0; j < s.ans_.n; j++) if (s.memberOfSlot(s.ans_.slot[j])) { stl[s.ans_.slot[j]] = s.ans_.slotMsg[j]; stlHave |= 1u << s.ans_.slot[j]; }
            if (stlHave) { s.mergeGroup(stl, stlHave, k, &st, &stLevel); stOk = true; break; }
          } else {
            VL_CO_YIELD(s.mkStatus());
            if (s.ans_.kind == Answer::FrameIn) { st = s.ans_.msg; stOk = true; break; }
          }
          VL_CO_YIELD(s.wait(frameAirtimeS(s.rung_, 20) + kGuardS));
          lastStart = s.burst_[nRuns - 1].start; lastPieces = s.burst_[nRuns - 1].pieces;
          s.burst_[0] = Sender::BurstItem{false, lastStart, lastPieces, static_cast<uint8_t>(F_LAST_WINDOW | F_RETX), static_cast<uint8_t>(nRuns - 1)};
          VL_CO_YIELD(s.mkBurst(1));
        }
        if (!stOk && s.forced_ >= 0) {                              // gradino bloccato: non si scende; si riprova finche' non scade il tempo senza progressi
          if (s.t_ - lastProgress > s.giveUp()) VL_CO_FAIL(FAIL_PROGRESSO);
          continue;
        }
        if (!stOk) {
          VL_CO_AWAIT(down, );
          if (!down.ok) {
            VL_CO_AWAIT(resync, );
            VL_CO_AWAIT(neg, );
          }
          goodWindows = 0;
          if (s.t_ - lastProgress > s.giveUp()) VL_CO_FAIL(FAIL_PROGRESSO);
          continue;
        }
        if (s.group_) {                                            // chi non risponde per 3 finestre di fila esce dal gruppo
          for (int i = 0; i < s.nMem_; i++) {
            if (!s.memAlive_[i]) continue;
            s.memSilent_[i] = (stlHave >> i & 1) ? 0 : s.memSilent_[i] + 1;
            if (s.memSilent_[i] >= 3) s.memAlive_[i] = false;
          }
          if (!s.aliveCount()) VL_CO_FAIL(FAIL_GRUPPO);
          s.mergeGroup(stl, stlHave, k, &st, &stLevel);              // senza i partecipanti usciti
        } else stLevel = levelDbm(st.rssi, st.snr, s.rung_);
        s.hasRssiEst_ = true; s.rssiEst_ = stLevel;
        {
          const int lim = st.base < s.nPieces_ ? st.base : s.nPieces_;
          for (int p = 0; p < lim; p++) if (!s.acked(p)) { s.setAcked(p); lastProgress = s.t_; }
          for (int i = 0; i < 64; i++) {
            if (st.bitmap >> (63 - i) & 1) {
              const int lo = st.base + i * k;
              for (int p = lo; p < lo + k && p < s.nPieces_; p++) if (!s.acked(p)) { s.setAcked(p); lastProgress = s.t_; }
            }
          }
        }
        loss = st.lossPct / 100.0;
        {
          if (s.forced_ >= 0) { goodWindows = 0; }                    // gradino bloccato: nessuna salita e nessuna discesa
          else if (loss > kLossDown) {
            goodWindows = 0;
            VL_CO_AWAIT(down, );
            if (!down.ok) {
            VL_CO_AWAIT(resync, );
            VL_CO_AWAIT(neg, );
          }
          } else if (loss < kLossUp) {
            goodWindows++;
            if (goodWindows >= kUpWindows && upBlock <= 0) {
              goodWindows = 0;
              nAl = s.allowed(al);
              faster = -1;
              for (int i = 0; i < nAl; i++) if (al[i] < s.rung_) faster = al[i];
              if (faster >= 0) {
                cand = faster;
                if (stLevel - sensitivityDbm(cand) >= kMarginUpDb) {
                  oldRung = s.rung_;
                  VL_CO_AWAIT(sw, cand);
                  if (sw.ok) {
                    VL_CO_AWAIT(probe, );
                    if (!probe.ok || probe.rec < kProbeOk * probe.exp) {
                      VL_CO_AWAIT(sw, oldRung);
                      if (!sw.ok) {
            VL_CO_AWAIT(resync, );
            VL_CO_AWAIT(neg, );
          }
                      upBlock = 5;
                    }
                  } else {
                    VL_CO_AWAIT(resync, );
                    VL_CO_AWAIT(neg, );
                    upBlock = 5;
                  }
                }
              }
            }
            upBlock--;
          } else { goodWindows = 0; upBlock--; }
        }
        if (s.t_ - lastProgress > s.giveUp()) VL_CO_FAIL(FAIL_PROGRESSO);
      }
      li = 0;
      for (int e = 0; e < s.nl_; e++) if (base >= s.layerEnds_[e]) li++;
      if (s.group_) {
        got = 0;
        for (attempt = 0; attempt < 4; attempt++) {
          VL_CO_YIELD(s.mkDoneGroup(li, &nbytes));
          for (int j = 0; j < s.ans_.n; j++) if (s.memberOfSlot(s.ans_.slot[j])) got |= 1u << s.ans_.slot[j];
          { bool all = true; for (int i = 0; i < s.nMem_; i++) if (s.memAlive_[i] && !(got >> i & 1)) all = false; if (all) break; }
        }
        s.doneGot_ = got;
        if (!got) VL_CO_FAIL(FAIL_DONE);
      } else {
        VL_CO_YIELD(s.mkDone(li, &nbytes));
        if (s.ans_.kind != Answer::FrameIn) VL_CO_FAIL(FAIL_DONE);       // il mittente non sa se il ricevitore ha sentito il DONE: lo dichiara non confermato
      }
      s.resLayers_ = li; s.resBytes_ = nbytes;
      VL_CO_END;
    } };
  struct Top { int pc = 0; bool done = false; Action tmp; Hello hello; HelloGroup helloG; OfferGroup offerG; Negotiate neg; Transfer xfer;
    Action step(Sender& s) {
      VL_CO_BEGIN
      s.setPhase(PH_HELLO);
      if (s.group_) {
        VL_CO_AWAIT(helloG, );
        VL_CO_AWAIT(offerG, );
      } else {
        VL_CO_AWAIT(hello, );
      }
      s.setPhase(PH_MEASURE);
      VL_CO_AWAIT(neg, );
      s.setPhase(PH_TRANSFER);
      VL_CO_AWAIT(xfer, );
      VL_CO_END;
    } };

  // ----- stato -----
  uint16_t sess_;
  bool sx1262_, tcxo_;
  uint8_t call_[kMaxCall + 1];
  size_t callLen_ = 0;
  ObjectSource* obj_;
  bool hasPos_ = false;
  uint8_t pos_[7] = {0};
  uint8_t destOpt_[14] = {0};
  bool dataHello_ = false;
  size_t destOptLen_ = 0;
  uint8_t finalOpt_[14] = {0};
  size_t finalOptLen_ = 0;
  bool radioOnly_ = false;
  uint8_t offerOpt_[36] = {0};
  size_t offerOptLen() const { return destOptLen_ + finalOptLen_ + (finalOptLen_ && radioOnly_ ? 3 : 0); }
  const uint8_t* offerOpts() {
    if (offerOptLen() == 0) return nullptr;
    memcpy(offerOpt_, destOpt_, destOptLen_); memcpy(offerOpt_ + destOptLen_, finalOpt_, finalOptLen_);
    if (finalOptLen_ && radioOnly_) { uint8_t* r = offerOpt_ + destOptLen_ + finalOptLen_; r[0] = kOptRoute; r[1] = 1; r[2] = 1; }
    return offerOpt_;
  }
  size_t objLen_;
  uint8_t objType_;
  uint16_t layerEnds_[kMaxLayers];
  int nl_, nPieces_;
  double budget_;
  int window_, probesR10_;
  uint16_t unsupported_;
  double khz_;
  // dal mezzo a ogni ripresa
  double t_ = 0;
  int rung_ = kRendezvous;
  bool lost_ = false;
  Answer ans_;
  // quello che il mittente impara
  Msg caps_;
  // CQ di gruppo (solo se group_ > 0)
  struct Heard { uint8_t call[kMaxCall + 1]; uint8_t callLen = 0; bool chip1262 = false, has = false; uint16_t mask = 0; int snr = 0; double level = 0; };
  int group_ = 0, nHeard_ = 0, nMem_ = 0;
  Heard heard_[kGroupMax];
  int memHeard_[kGroupMax] = {};
  bool memAlive_[kGroupMax] = {};
  int memSilent_[kGroupMax] = {};
  uint32_t doneGot_ = 0;
  bool offerSent_ = false;
  GroupAcks acks_;
  bool helloWaiting_ = false;                        // l'HELLO aspetta il prossimo tentativo (la Station lo puo' anticipare se sente la finestra dati di un nodo)
  bool peerKnown_ = false, peerSx1262_ = false, hasHelloMetrics_ = false, hasRssiEst_ = false, justReconnected_ = false;
  double helloRssi_ = 0, rssiEst_ = 0;      // livelli stimati (dBm)
  int helloSnr_ = 0, kNow_ = 0, probeRung_ = 0;
  int forced_ = -1; bool forcedMiss_ = false;
  uint8_t phase_ = 0; int phaseTarget_ = -1; uint32_t phaseSeq_ = 0; int probeShownRung_ = -1, probeRec_ = 0, probeExp_ = 0; double probeLevel_ = 0; bool probeFresh_ = false;
  static constexpr int kEvQ = 12; PhaseView ev_[kEvQ]; int evHead_ = 0, evTail_ = 0;
  double tHello_ = 0, tTransfer0_ = 0;
  int resLayers_ = 0;
  uint32_t resBytes_ = 0;
  FailKind fail_ = FAIL_NONE; uint8_t abortReason_ = 0, abortRetryS_ = 0;
  bool fin_ = false;
  // buffer
  uint8_t tx_[256];
  size_t txLen_ = 0;
  uint8_t acked_[kMaxPieces / 8];
  BurstItem burst_[kMaxWindow + 1];
  Top top_;
};

}  // namespace img
}  // namespace v3
