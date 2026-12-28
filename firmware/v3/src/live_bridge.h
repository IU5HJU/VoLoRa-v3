// Ponte telefono <-> scheda COLLEGATO AL MEZZO (Station): quello che il telefono manda parte davvero sul protocollo radio.
// Il buffer e' il telefono (nessuna microSD sulle schede mobili): la scheda tiene kLiveBlocks blocchi da 1 kB e li chiede a richiesta (E_PULL)
// quando il mittente del protocollo ne ha bisogno per riempire una finestra; i pezzi gia' passati si rileggono dalla cache o si richiedono di nuovo.
// Specifica del collegamento: docs/ble-telefono.md (stesse caratteristiche, stessi comandi ed eventi di ble_bridge.h).
// STUDIO: provato solo sul PC (tests/test_live.cpp), mai su una scheda.
#pragma once
#include <cstdint>
#include <cstring>

#include "ble_bridge.h"
#include "medium.h"
#include "msg_engine.h"

namespace v3 {
namespace ble {

constexpr int kLiveBlocks = 8;            // 8 kB di RAM: una finestra di 16 frame da 15 pezzi sono 3,8 kB (fino a 5 blocchi)
constexpr int kLiveAhead = 3;             // blocchi chiesti in anticipo oltre quello che serve
constexpr double kLiveBudgetS = 600.0;
constexpr uint8_t kDiagStall = 100, kDiagCancelled = 101, kDiagDenied = 102, kDiagNoAnswer = 103;   // 102: il destinatario ha risposto NO alla richiesta in voce; 103: nessuna risposta     // E_DIAG: oltre ai motivi del protocollo (FailKind 0-7): telefono sparito, annullato
constexpr double kRxGapBigS = 0.025;   // con pezzi grandi (piu' pacchetti radio per notifica) 25 ms
constexpr double kRxGapS = 0.015;      // un pezzo verso il telefono ogni 15 ms (23/12/2026: a raffica, circa 150 notifiche in meno di un secondo, il Bluetooth ne perdeva e la foto arrivava bucata)
constexpr size_t kRxChunkMax = 176;     // pezzo piu' grande verso il telefono: MTU 185 meno 3 meno 5 di intestazione (23/12/2026: con l'MTU negoziato si va a ~170 byte, 3,5 volte meno notifiche)
constexpr size_t kRxChunk = 48;           // byte per notifica su data_out (MTU minimo 64 meno 3 meno 5 di intestazione)

struct LiveSink {
  virtual ~LiveSink() {}
  virtual void log(const char* line) { (void)line; }                                          // riga per il registro delle prove (opzionale)
  virtual void evt(const uint8_t* d, size_t n) = 0;                                          // notifica su `evt`
  virtual size_t chunkMax() { return 48; }                                                  // byte di dati per notifica: 48 se l'MTU e' minimo (64), fino a 176 con l'MTU negoziato
  virtual bool rxChunk(uint16_t obj, uint32_t off, const uint8_t* d, size_t n) = 0;       // false = la notifica non e' partita (coda del Bluetooth piena): si riprova lo stesso pezzo (23/12/2026)
  //          // notifica su `data_out` (il guscio mette obj(2) off(3) davanti)
};

class LiveBridge : public img::ObjectSource {
 public:
  // `rxStore`: dove il mezzo mette gli oggetti che arrivano dalla radio (`rxMax` byte al massimo); la stessa che si e' data alla Station.
  LiveBridge(LiveSink* sink, img::Station* st, const char* call, bool sx1262, uint16_t rungMask, img::Store* rxStore, uint32_t rxMax)
      : sink_(sink), st_(st), sx1262_(sx1262), rungMask_(rungMask), rxStore_(rxStore), rxMax_(rxMax) {
    strncpy(call_, call ? call : "", sizeof(call_) - 1);
    nSlots_ = rxMax > 0 ? kLiveBlocks : 1;
    slot_ = new Slot[nSlots_];
    updateGate();
  }
  ~LiveBridge() { delete[] slot_; }
  LiveBridge(const LiveBridge&) = delete;
  LiveBridge& operator=(const LiveBridge&) = delete;

  struct Stats { uint32_t pulls = 0, repulls = 0, blocksIn = 0, dropped = 0, badFrames = 0, maxStallMs = 0, rxObjects = 0; bool crcMismatch = false; };
  const Stats& stats() const { return stats_; }
  bool connected() const { return connected_; }
  bool busy() const { return have_; }
  bool rxBusy() const { return rxPending_; }          // sta ancora passando al telefono un oggetto arrivato dalla radio
  uint32_t held() const { uint32_t h = 0; for (int i = 0; i < nSlots_; i++) if (slot_[i].blk >= 0) h += slot_[i].fill; return h; }

  // per il display
  uint8_t sendKind() const { return kind_; }
  uint32_t sendSize() const { return size_; }
  bool sendRadioOnly() const { return radioOnly_; }            // invio via nodo con NET spento
  const char* sendVia() const { return via_; }                 // nodo a cui si manda ("" = nessun nodo: invio diretto)
  const char* sendDest() const { return dest_; }               // destinatario scelto per l'invio in corso ("" o "CQ": a tutti)
  // Il dialogo in voce (data_request.h) non e' andato a buon fine: l'invio non parte (E_DIAG con il motivo 102 o 103, poi E_DONE fallito)
  void abortSend(uint8_t why) { if (!have_) return; diag(why); st_->cancelSend(); finishSend(DONE_FAILED); }
  int sendPct() const { const int t = st_->piecesTotal(); return t > 0 ? 100 * st_->piecesAcked() / t : 0; }
  bool hasPosition() const { return havePos_; }
  bool positionFromBoardGps() const { return haveGps_; }        // la posizione in uso e' quella del GPS di bordo (T-Beam con fix), non quella del telefono (20/12/2026)
  // Posizione GPS della scheda (T-Beam): se c'e' un fix e' lei che va nell'OFFER ("la posizione GPS assoluta e' meglio", regole-radioamatoriali.md), altrimenti quella del telefono.
  // Blocco di 7 byte: byte 0 = 1, poi latitudine e longitudine a 24 bit (position.h). Senza fix: setGps(nullptr).
  // Orologio UTC della scheda (clock.h): il comando C_TIME del telefono lo aggiorna; senza questo puntatore la scheda risponde 'non adottata'.
  void setClock(UtcClock* c) { clock_ = c; }
  // Modo Voce (firmware con voce, 04/12/2026): niente invio e niente ricezione di oggetti (la RAM e' della voce); il testo e il Sysop restano. L'invio risponde ERR_MODE.
  void setObjectsEnabled(bool on) { objectsOn_ = on; }
  // Richiesta in voce prima dei dati (05/12/2026): in modo Voce l'invio dal telefono non parte, ma la scheda chiede al destinatario con un testo V2 (data_request.h). Se la richiesta parte risponde ERR_ASKING
  // (il telefono aspetta); poi askResult() manda ERR_ASK_NO o ERR_ASK_TIMEOUT, oppure la scheda si riavvia in modo Dati (se il destinatario ha detto SI) e il telefono rimanda l'oggetto da li'.
  typedef bool (*AskFn)(const char* dest, uint8_t kind, uint32_t size, void* ctx);
  void setAskHook(AskFn fn, void* ctx) { askFn_ = fn; askCtx_ = ctx; }
  void askResult(uint8_t code) { err(askObj_, code); }
  // Richiesta al nodo in modo DATI, senza riavvio (12/12/2026, invio via nodo): con VIA e questo gancio la scheda non parte subito con l'HELLO ma chiede al nodo di aprire i dati (TESTO V3 a R5,
  // data_dialog.h). Se la richiesta parte risponde ERR_ASKING; con il SI del nodo si chiama askGo(): il telefono riceve ERR_ASK_GO e rimanda lo stesso C_BEGIN, che stavolta parte; con il NO o
  // senza risposta si chiama askResult(ERR_ASK_NO / ERR_ASK_TIMEOUT).
  void setViaAskHook(AskFn fn, void* ctx) { viaAskFn_ = fn; viaAskCtx_ = ctx; }
  // Invio diretto (CQ o un nominativo, senza VIA) in modo Dati (14/12/2026): prima un avviso a R5 per chi e' in voce (stesso schema del VIA: ERR_ASKING, poi ERR_ASK_GO e il BEGIN rimandato passa).
  void setDirectAskHook(AskFn fn, void* ctx) { directAskFn_ = fn; directAskCtx_ = ctx; }
  // Avviso saltato (23/12/2026): se la scheda sa che il destinatario ascolta a R10 (ACK dei messaggi, 10 minuti) l'avviso a R5 sarebbe 10 s buttati: il BEGIN parte subito.
  typedef bool (*SkipFn)(const char* dest, void* ctx);
  void setDirectSkipHook(SkipFn fn, void* ctx) { directSkipFn_ = fn; directSkipCtx_ = ctx; }
  void askGo() { viaAskPassed_ = true; err(askObj_, ERR_ASK_GO); }
  // Testi (03/12/2026): i testi predeterminati stanno nell'app; la scheda riceve C_TEXT_SEND [lunghezza, testo] e li manda come frame TESTO (la scheda costruisce il frame con la sua posizione, due copie).
  // Risposta E_TEXT [esito (1 = invio partito)]. I testi ricevuti dalla radio arrivano come E_TEXT_RX.
  typedef bool (*TextSendFn)(const char* text, size_t len, void* ctx);
  void setTextSender(TextSendFn send, void* ctx) { textSend_ = send; textCtx_ = ctx; }
  // Messaggi di testo della chat (22/12/2026): il motore (msg_engine.h) e' attaccato alla Station; il ponte porta i comandi del telefono (C_MSG_SEND) e gli eventi (E_MSG_ID, E_MSG_STATE, E_MSG_RX).
  void setMsgEngine(msg::Engine* e) { msg_ = e; }
  // Dopo «SI RIAVVIO» la scheda riparte in Dati e il Bluetooth torna dopo circa 10 s, mentre la sessione radio dura di piu': per `secs` secondi dall'istante `from` accetta anche senza telefono (23/12/2026).
  void setNoPhoneWindow(double from, double secs) { noPhoneUntil_ = from + secs; updateGate(); }
  void setMsgEnabled(bool on) { msgOn_ = on; }              // false = la scheda e' in un modo che non li porta (voce diretta): errore 10
  void setGps(const uint8_t* block7) { haveGps_ = block7 != nullptr; if (block7) memcpy(gpsPos_, block7, 7); refreshPos(); }
  const uint8_t* positionBlock() const { return pos_; }
  // "JN53ab" (locatore) o "GPS" (posizione assoluta) in out (almeno 7 byte)
  void positionText(char* out) const { if (!havePos_) { out[0] = 0; return; } if (pos_[0] == 0) { memcpy(out, pos_ + 1, 6); out[6] = 0; } else strcpy(out, "GPS"); }
  // Stato della radio condivisa fra voce V2 e dati V3 (solo firmware con la voce, 03/12/2026): E_RADIO [modo, sotto-modo, occupata]. modo 1 = radio sulla voce V2, 2 = radio sui dati V3;
  // sotto-modo 0 = Modo Standard, 1 = Diretta standard; occupata 1 = la voce sta trasmettendo o ricevendo. Il primo setRadio() accende l'evento; senza, il ponte non lo manda mai (i firmware
  // senza voce restano com'erano). Si manda alla connessione e a ogni cambiamento.
  // Stato della RICEZIONE di un oggetto che arriva da un'altra stazione (24/12/2026): E_RXSTATE [fase, valore, lunghezza mittente, mittente, lunghezza descrizione, descrizione].
  // fase 0 = niente (chiude la bolla provvisoria), 1 = avviso: valore = secondi al «SI» automatico, descrizione = «IMG 15KB»; 2 = la scheda si riavvia in Dati; 3 = riavviata e PRONTA,
  // aspetta il mittente; 4 = sto ricevendo, valore = percento. Si manda a ogni cambiamento e dopo il saluto (il riavvio fa cadere il Bluetooth).
  void setRxState(uint8_t phase, uint8_t value, const char* from, const char* what) {
    size_t n = 0; rxs_[n++] = E_RXSTATE; rxs_[n++] = phase; rxs_[n++] = value;
    const size_t lf = from ? strnlen(from, 12) : 0; rxs_[n++] = static_cast<uint8_t>(lf); if (lf) { memcpy(rxs_ + n, from, lf); n += lf; }
    const size_t lw = what ? strnlen(what, 16) : 0; rxs_[n++] = static_cast<uint8_t>(lw); if (lw) { memcpy(rxs_ + n, what, lw); n += lw; }
    rxsN_ = n; rxsDirty_ = true;
  }
  // Posizione REALMENTE TRASMESSA in radio (25/12/2026): E_POSTX [tipo 0 = BEACON di posizione a R10 / 1 = voce a R5, forma 0 = locatore (centro) / 1 = GPS, lat int32 BE (gradi x 1e7), lon int32 BE].
  // La mappa dell'app disegna solo questi punti (niente scia dei punti GPS del telefono). Si tiene l'ultimo evento finche' il telefono e' collegato (poll); a telefono scollegato si perde.
  void posTx(uint8_t kind, bool gps, int32_t latE7, int32_t lonE7) {
    uint8_t* o = ptx_; o[0] = E_POSTX; o[1] = kind; o[2] = gps ? 1 : 0;
    for (int i = 0; i < 4; i++) { o[3 + i] = static_cast<uint8_t>(static_cast<uint32_t>(latE7) >> (24 - 8 * i)); o[7 + i] = static_cast<uint8_t>(static_cast<uint32_t>(lonE7) >> (24 - 8 * i)); }
    ptxDirty_ = true;
  }
  // Stazione SENTITA direttamente dalla scheda (25/12/2026): E_HEARD [tipo 0 beacon di posizione a R10 / 1 voce a R5, via 0 diretta / 1 SOLO via nodo (copia RELAYED), forma 0 locatore / 1 GPS,
  // lat int32 BE, lon int32 BE, rssi int8, snr int8, gradino, lunghezza nominativo, nominativo]. Coda di 8: a telefono scollegato i piu' vecchi si perdono.
  void heard(uint8_t kind, bool viaNode, bool gps, int32_t latE7, int32_t lonE7, int rssi, int snr, int rung, const char* call) {
    uint8_t* o = hq_[hqHead_ % kHq]; if (hqHead_ - hqTail_ >= kHq) hqTail_++;
    size_t n = 0; o[n++] = E_HEARD; o[n++] = kind; o[n++] = viaNode ? 1 : 0; o[n++] = gps ? 1 : 0;
    for (int i = 0; i < 4; i++) o[n++] = static_cast<uint8_t>(static_cast<uint32_t>(latE7) >> (24 - 8 * i));
    for (int i = 0; i < 4; i++) o[n++] = static_cast<uint8_t>(static_cast<uint32_t>(lonE7) >> (24 - 8 * i));
    o[n++] = static_cast<uint8_t>(static_cast<int8_t>(rssi < -128 ? -128 : rssi > 127 ? 127 : rssi)); o[n++] = static_cast<uint8_t>(static_cast<int8_t>(snr < -128 ? -128 : snr > 127 ? 127 : snr)); o[n++] = static_cast<uint8_t>(rung);
    const size_t lc = call ? strnlen(call, 8) : 0; o[n++] = static_cast<uint8_t>(lc); if (lc) { memcpy(o + n, call, lc); n += lc; }
    hqLen_[hqHead_ % kHq] = static_cast<uint8_t>(n); hqHead_++;
  }
  void setRadio(uint8_t mode, uint8_t sub, uint8_t busy) {
    if (radioOn_ && radio_[0] == mode && radio_[1] == sub && radio_[2] == busy) return;
    radioOn_ = true; radio_[0] = mode; radio_[1] = sub; radio_[2] = busy; radioDirty_ = true;
  }
  // Scadenza della posizione del telefono (20/12/2026): scollegato il telefono la sua ultima posizione non e' piu' «quella di adesso» (un mezzo in movimento manderebbe un punto vecchio): dopo kPhonePosTtlMs
  // dallo scollegamento si toglie e si torna al GPS di bordo (se c'e' un fix) o al locatore fisso. A telefono collegato la posizione non scade (da fermo l'app puo' non mandarne di nuove).
  static constexpr uint32_t kPhonePosTtlMs = 300000;
  void tick(uint32_t nowMs) {
    lastTickMs_ = nowMs;
    if (!connected_ && havePhone_ && discAtMs_ != 0 && static_cast<uint32_t>(nowMs - discAtMs_) > kPhonePosTtlMs) { havePhone_ = false; refreshPos(); }
  }
  bool phonePositionHeld() const { return havePhone_; }
  void onConnect() { connected_ = true; helloSeen_ = false; discAtMs_ = 0; radioDirty_ = true; rxsDirty_ = rxsN_ > 0; updateGate(); }       // helloSeen_: l'app deve rifare il saluto (si abbona agli eventi PRIMA del saluto)
  void onDisconnect() {
    connected_ = false; helloSeen_ = false; discAtMs_ = lastTickMs_ ? lastTickMs_ : 1;
    for (int i = 0; i < nSlots_; i++) if (slot_[i].blk >= 0 && !slot_[i].complete) slot_[i].blk = -1;   // un blocco a meta' si butta
    asked_ = 0;
    if (rxPending_) { char line[96]; snprintf(line, sizeof line, "telefono scollegato a meta' della consegna: oggetto %u perso (%u di %u byte passati)", static_cast<unsigned>(rxObj_), static_cast<unsigned>(rxPos_), static_cast<unsigned>(rxSize_)); sink_->log(line); }
    rxPending_ = false;                  // quello che si stava passando al telefono si perde: il mittente lo ripropone quando il telefono c'e'
    updateGate();
  }

  void onCommand(const uint8_t* b, size_t n) {
    bool ok = n > 0;
    if (ok) {
      const uint8_t c = b[0];
      if (c == C_HELLO) {
        helloSeen_ = true; for (auto& m : pm_) if (m.used) { m.tries = 0; m.sentAt = 0; }          // l'app si e' abbonata: i messaggi in attesa partono ora
        if (rxsN_ > 0) rxsDirty_ = true;           // anche lo stato della ricezione si rimanda dopo il saluto (24/12/2026)
        if (radioOn_) radioDirty_ = true;          // l'E_RADIO uscito al collegamento si perdeva (l'app non era ancora abbonata agli eventi): si rimanda dopo il saluto (23/12/2026)
        uint8_t o[32];
        const size_t cl = strlen(call_);
        o[0] = E_INFO; o[1] = kVersion; o[2] = sx1262_ ? 1 : 0;
        detail::wr(o + 3, rungMask_, 2); detail::wr(o + 5, kBlock, 3); detail::wr(o + 8, kMaxObject, 3);
        o[11] = havePos_ ? 1 : 0; o[12] = static_cast<uint8_t>(cl);
        memcpy(o + 13, call_, cl);
        notify(o, 13 + cl);
      } else if (c == C_TIME) {
        uint8_t o[5];
        ok = detail::timeCommand(clock_, b, n, static_cast<uint32_t>(now_ * 1000.0), o);
        if (ok) notify(o, 5);
      } else if (c == C_TEXT_SEND) {
        ok = textCommand(b, n);
      } else if (c == C_MSG_SEND) {
        ok = msgCommand(b, n);
      } else if (c == C_MSG_RX_ACK) {                                // [identificativo, lunghezza mittente, mittente]: il telefono ha SALVATO il messaggio, la scheda lo libera (25/12/2026)
        if (n < 3 || n != static_cast<size_t>(3 + b[2])) ok = false;
        else for (auto& m : pm_) if (m.used && m.ident == b[1] && strlen(m.frm) == b[2] && !strncasecmp(m.frm, reinterpret_cast<const char*>(b + 3), b[2])) { m.used = false; if (msg_) msg_->phoneHas(m.frm, m.ident); break; }
      } else if (c == C_RX_FROM) {                                   // [obj(2), offset(3)]: il telefono ha perso dei pezzi: si rimanda da quel punto
        if (n != 6) ok = false;
        else {
          const uint16_t obj = static_cast<uint16_t>(detail::rd(b + 1, 2)); const uint32_t off = detail::rd(b + 3, 3);
          if (rxPending_ && obj == rxObj_ && off < rxSize_) {
            char line[96]; snprintf(line, sizeof line, "il telefono chiede di rimandare obj %u da %u (aveva %u di %u byte)", static_cast<unsigned>(obj), static_cast<unsigned>(off), static_cast<unsigned>(off), static_cast<unsigned>(rxSize_)); sink_->log(line);
            rxPos_ = off; rxPassed_ = false; rxResent_++;
          } else err(obj, ERR_UNKNOWN_OBJ);
        }
      } else if (c == C_POSITION) {
        if (n != 8 || (b[1] != 0 && b[1] != 1) || (b[1] == 0 && !detail::ascii(b + 2, 6))) ok = false;
        else { memcpy(phonePos_, b + 1, 7); havePhone_ = true; refreshPos(); }
      } else if (c == C_BEGIN) {
        ok = begin(b, n);
      } else if (c == C_CANCEL || c == C_RESUME || c == C_RX_ACK) {
        if (n != 3) ok = false;
        else {
          const uint16_t obj = static_cast<uint16_t>(detail::rd(b + 1, 2));
          if (c == C_CANCEL) cancel(obj); else if (c == C_RESUME) resume(obj);      // C_RX_ACK: la copia e' gia' liberata a fine consegna
          if (c == C_RX_ACK) { char line[80]; snprintf(line, sizeof line, "il telefono ha confermato la ricezione obj %u (C_RX_ACK)", static_cast<unsigned>(obj)); sink_->log(line); if (rxPending_ && obj == rxObj_) { if (rxPhoneWanted_ && rxFromKeep_[0]) ophPend_ = true; releaseRx(); } }       // il telefono ha l'oggetto: lo si dice al mittente (OBJ_PHONE, 25/12/2026)
        }
      } else ok = false;
    }
    if (!ok) { stats_.badFrames++; err(0, ERR_BAD_FRAME); }
  }

  // C_TEXT_SEND [lunghezza, testo (1-150 caratteri ASCII stampabili, senza graffe)]. Risposta E_TEXT [esito].
  bool textCommand(const uint8_t* b, size_t n) {
    if (!textSend_ || n < 3 || n != static_cast<size_t>(2 + b[1]) || b[0] != C_TEXT_SEND) return false;
    const char* t = reinterpret_cast<const char*>(b + 2);
    const bool sent = mesh::isValidText(t, b[1]) && textSend_(t, b[1], textCtx_);
    const uint8_t o[2] = {E_TEXT, static_cast<uint8_t>(sent ? 1 : 0)};
    notify(o, 2);
    return true;
  }
  // C_MSG_SEND [flag, lunghezza destinatario, destinatario, lunghezza testo, testo]. Risposta E_MSG_ID [identificativo] o E_ERR.
  bool msgCommand(const uint8_t* b, size_t n) {
    if (!msg_ || n < 5) return false;
    const size_t dl = b[2];
    if (dl < 1 || dl > 8 || n < 4 + dl) return false;
    const size_t tl = b[3 + dl];
    // flag bit 1 (25/12/2026): in coda [lunghezza nodo, nodo] = il messaggio va VIA NODO (il nodo lo girera' al destinatario)
    const bool hasVia = (b[1] & 2) != 0; char via[9] = "";
    if (hasVia) {
      if (n < 4 + dl + tl + 2) return false;
      const size_t vl = b[4 + dl + tl];
      if (vl < 1 || vl > 8 || n != 5 + dl + tl + vl) return false;
      memcpy(via, b + 5 + dl + tl, vl); via[vl] = 0;
    } else if (n != 4 + dl + tl) return false;
    char to[9]; memcpy(to, b + 3, dl); to[dl] = 0;
    uint8_t d6[6];
    if (!mesh::packCall(to, d6)) return false;
    if (!msgOn_) { err(0, ERR_MODE); return true; }
    if (!havePos_) { err(0, ERR_NO_POSITION); return true; }
    if (msg_->queueFull()) { err(0, ERR_BUSY); return true; }
    msg_->setPosition(pos_);
    const int id = msg_->submit(to, b + 4 + dl, tl, (b[1] & 1) != 0, now_, hasVia ? via : nullptr);
    if (id < 0) return false;
    const uint8_t o[2] = {E_MSG_ID, static_cast<uint8_t>(id)};
    notify(o, 2);
    return true;
  }
  // gli eventi del motore verso il telefono (solo a telefono collegato: altrimenti restano nelle code del motore)
  // (gli stati dei messaggi propri, E_MSG_STATE, escono solo dopo il saluto C_HELLO: prima l'app non e' abbonata e andrebbero persi, 25/12/2026)
  void pollMsg(double now) {
    if (!msg_) return;
    msg::Status s;
    while (connected_ && helloSeen_ && msg_->takeStatus(&s)) { const uint8_t o[7] = {E_MSG_STATE, s.ident, static_cast<uint8_t>(s.kind), s.heard, static_cast<uint8_t>(static_cast<int8_t>(s.rssi)), static_cast<uint8_t>(static_cast<int8_t>(s.snr)), static_cast<uint8_t>(s.attempts)}; notify(o, 7); }
    { static uint32_t lastFull = 0; const uint32_t df = msg_->droppedFull(); if (df != lastFull) { lastFull = df; char l[96]; snprintf(l, sizeof l, "messaggi: %u persi, coda verso il telefono piena", static_cast<unsigned>(df)); sink_->log(l); } }
    // MESSAGGI ARRIVATI DALLA RADIO (25/12/2026): non si buttano piu' appena passati al telefono. Prima uscivano nel momento in cui il telefono si collegava, quando l'app non aveva ancora
    // fatto l'abbonamento agli eventi: sparivano senza traccia (la scheda li aveva ACKati, il mittente vedeva la doppia spunta). Ora restano nella scheda finche' il telefono li CONFERMA
    // (C_MSG_RX_ACK dopo averli salvati); si mandano solo dopo il saluto (C_HELLO), si rimandano ogni 4 s (8 volte per collegamento) e si tengono 30 minuti.
    msg::Incoming in;
    while (true) {
      PendMsg* slot = nullptr; for (auto& m : pm_) if (!m.used) { slot = &m; break; }
      if (!slot || !msg_->takeIncoming(&in)) break;
      uint8_t* o = slot->d; size_t p = 0;
      const size_t fl = strlen(in.frm), tl = strlen(in.to);
      // flag: bit 0 CQ, bit 1 MeshCom, bit 2 copia ripetuta da un nodo, bit 3 aggiornamento del percorso di un messaggio gia' consegnato, bit 4-5 percorsi (1 diretto, 2 dal nodo)
      o[p++] = E_MSG_RX; o[p++] = static_cast<uint8_t>(static_cast<int8_t>(in.rssi)); o[p++] = static_cast<uint8_t>(static_cast<int8_t>(in.snr)); o[p++] = in.rung;
      o[p++] = static_cast<uint8_t>((in.cq ? 1 : 0) | (in.meshcom ? 2 : 0) | (in.relayed ? 4 : 0) | (in.update ? 8 : 0) | ((in.route & 3) << 4));  o[p++] = in.ident;
      o[p++] = static_cast<uint8_t>(fl); memcpy(o + p, in.frm, fl); p += fl;
      o[p++] = static_cast<uint8_t>(tl); memcpy(o + p, in.to, tl); p += tl;
      memcpy(o + p, in.pos, 7); p += 7;
      o[p++] = static_cast<uint8_t>(in.len); memcpy(o + p, in.text, in.len); p += in.len;
      slot->n = static_cast<uint8_t>(p); slot->ident = in.ident; snprintf(slot->frm, sizeof slot->frm, "%s", in.frm); slot->rung = in.rung;
      slot->born = now; slot->sentAt = 0; slot->tries = 0; slot->upd = in.update; slot->used = true;
    }
    for (auto& m : pm_) {
      if (!m.used) continue;
      if (now - m.born > 1800.0) { m.used = false; continue; }
      if (!connected_ || !helloSeen_ || m.tries >= 8 || (m.tries > 0 && now - m.sentAt < 4.0)) continue;
      { char l[100]; snprintf(l, sizeof l, "messaggio da %.8s (identificativo %u, R%d) passato al telefono%s", m.frm, static_cast<unsigned>(m.ident), m.rung == 0 ? 5 : m.rung == 1 ? 10 : 11, m.tries ? " (di nuovo: manca la conferma)" : ""); sink_->log(l); }
      notify(m.d, m.n); m.sentAt = now; m.tries++;
      if (m.upd) m.used = false;                                          // l'aggiornamento del percorso si manda una volta sola (e' solo un'informazione in piu')
    }
  }
  // un testo arrivato dalla radio: E_TEXT_RX [rssi, snr, lunghezza nominativo, nominativo, posizione (7), identificativo, lunghezza, testo]
  void pollText() {
    if (st_->textCount() == seenText_) return;
    seenText_ = st_->textCount();
    if (!connected_) return;
    const mesh::Testo& t = st_->lastText();
    uint8_t o[4 + 8 + 7 + 2 + 150]; size_t p = 0;
    const size_t cl = strlen(t.call);
    o[p++] = E_TEXT_RX; o[p++] = static_cast<uint8_t>(static_cast<int8_t>(st_->lastTextRssi())); o[p++] = static_cast<uint8_t>(static_cast<int8_t>(st_->lastTextSnr())); o[p++] = static_cast<uint8_t>(cl);
    memcpy(o + p, t.call, cl); p += cl; memcpy(o + p, t.pos, 7); p += 7; o[p++] = t.ident; o[p++] = static_cast<uint8_t>(t.len); memcpy(o + p, t.text, t.len); p += t.len;
    notify(o, p);
  }

  void onData(const uint8_t* b, size_t n) {
    if (n <= static_cast<size_t>(kDataHdr)) { stats_.badFrames++; return; }
    const uint16_t obj = static_cast<uint16_t>(detail::rd(b, 2));
    const uint32_t off = detail::rd(b + 2, 3);
    const size_t pn = n - kDataHdr;
    if (!have_ || obj_ != obj) return;
    const uint32_t k = off / kBlock;
    if (k >= 64 || !(asked_ >> k & 1) || k >= nblocks()) { stats_.dropped++; return; }
    int si = findSlot(k);
    if (si >= 0 && slot_[si].complete) { stats_.dropped++; return; }
    if (si < 0) { stats_.dropped++; return; }                       // lo slot lo ha assegnato la richiesta
    Slot& sl = slot_[si];
    const uint32_t start = k * kBlock, ln = blockLen(k);
    if (off != start + sl.fill || sl.fill + pn > ln) { stats_.dropped++; return; }
    memcpy(sl.data + sl.fill, b + kDataHdr, pn);
    sl.fill = static_cast<uint16_t>(sl.fill + pn);
    if (sl.fill == ln) { sl.complete = true; stats_.blocksIn++; advanceCrc(); }
  }

  // il tempo passa (chiamare spesso)
  void poll(double now) {
    pollText();
    pollMsg(now);
    if (ophPend_ && st_->sendObjPhone(rxFromKeep_, rxCrcKeep_, now)) { ophPend_ = false; char l[100]; snprintf(l, sizeof l, "conferma del telefono mandata a %.12s (OBJ_PHONE, CRC %08x)", rxFromKeep_, static_cast<unsigned>(rxCrcKeep_)); sink_->log(l); }
    { char fr[9]; uint32_t cr; while (connected_ && helloSeen_ && st_->takeObjPhone(fr, &cr)) {        // il telefono di chi ha ricevuto la mia immagine l'ha salvata: lo dico all'app
        uint8_t o[24]; size_t p = 0; o[p++] = E_OBJ_PHONE; for (int i = 0; i < 4; i++) o[p++] = static_cast<uint8_t>(cr >> (24 - 8 * i)); const size_t lf = strlen(fr); o[p++] = static_cast<uint8_t>(lf); memcpy(o + p, fr, lf); p += lf; notify(o, p);
        char l[100]; snprintf(l, sizeof l, "%.8s: il suo telefono ha l'oggetto (OBJ_PHONE, CRC %08x)", fr, static_cast<unsigned>(cr)); sink_->log(l); } }
    if (connected_ && hqTail_ != hqHead_) { notify(hq_[hqTail_ % kHq], hqLen_[hqTail_ % kHq]); hqTail_++; }       // una stazione sentita per giro
    if (ptxDirty_ && connected_) { ptxDirty_ = false; notify(ptx_, 11); }
    if (rxsDirty_ && connected_ && rxsN_ > 0) { rxsDirty_ = false; notify(rxs_, rxsN_); }
    if (radioOn_ && radioDirty_ && connected_) { const uint8_t o[4] = {E_RADIO, radio_[0], radio_[1], radio_[2]}; radioDirty_ = false; notify(o, 4); }
    now_ = now;
    if (noPhoneUntil_ > 0) updateGate();                       // scade la finestra senza telefono
    pumpRx();
    watchRx();
    if (!have_) return;
    if (st_->sendFinished()) { diag(static_cast<uint8_t>(st_->sendFailure())); retryEvent(); abortEvent(); finishSend(st_->sendOk() ? DONE_DELIVERED : DONE_FAILED); return; }
    if (stallSince_ > 0) {
      const double d = now - stallSince_;
      if (d * 1000 > stats_.maxStallMs) stats_.maxStallMs = static_cast<uint32_t>(d * 1000);
      if (d > kStallTimeoutS) { diag(kDiagStall); st_->cancelSend(); finishSend(DONE_FAILED); return; }
    }
    progress();
  }

  // ----- ObjectSource: i byte dell'oggetto, dalla cache o dal telefono -----
  bool read(size_t off, size_t n, uint8_t* out) override {
    if (!have_ || n == 0) return false;
    const uint32_t k0 = static_cast<uint32_t>(off / kBlock), k1 = static_cast<uint32_t>((off + n - 1) / kBlock);
    bool all = true;
    for (uint32_t k = k0; k <= k1; k++) if (findComplete(k) < 0) all = false;
    if (!all) {
      if (stallSince_ == 0) stallSince_ = now_ > 0 ? now_ : 1e-9;
      requestFrom(k0, k1);
      return false;
    }
    stallSince_ = 0;
    size_t done = 0;
    for (uint32_t k = k0; k <= k1; k++) {
      const int si = findComplete(k);
      slot_[si].used = ++useTick_;
      const size_t start = static_cast<size_t>(k) * kBlock;
      const size_t from = off + done > start ? off + done - start : 0;
      size_t take = blockLen(k) - from;
      if (take > n - done) take = n - done;
      memcpy(out + done, slot_[si].data + from, take);
      done += take;
    }
    return true;
  }
  uint32_t crcAll() override { return crc_; }
  bool crcPrefix(size_t n, uint32_t* crc) override {
    for (int i = 0; i < nl_; i++) if (endBytes_[i] == n && prefOk_[i]) { *crc = pref_[i]; return true; }
    if (n == size_ && crcNext_ >= nblocks()) { *crc = crcRun_; return true; }
    return false;
  }

 private:
  struct Slot { int16_t blk = -1; uint16_t fill = 0; bool complete = false; uint32_t used = 0; uint8_t data[kBlock]; };

  void refreshPos() {
    if (haveGps_) { memcpy(pos_, gpsPos_, 7); havePos_ = true; }
    else if (havePhone_) { memcpy(pos_, phonePos_, 7); havePos_ = true; }
    else havePos_ = false;
  }
  void notify(const uint8_t* d, size_t n) { if (connected_) sink_->evt(d, n); }
  void err(uint16_t obj, uint8_t code) { uint8_t o[4]; o[0] = E_ERR; detail::wr(o + 1, obj, 2); o[3] = code; notify(o, 4); }
  uint32_t nblocks() const { return (size_ + kBlock - 1) / kBlock; }
  uint32_t blockLen(uint32_t k) const { const uint32_t rest = size_ - k * kBlock; return rest < kBlock ? rest : kBlock; }
  int findSlot(uint32_t k) const { for (int i = 0; i < nSlots_; i++) if (slot_[i].blk == static_cast<int>(k)) return i; return -1; }
  int findComplete(uint32_t k) const { const int i = findSlot(k); return (i >= 0 && slot_[i].complete) ? i : -1; }
  // Accetta le offerte della radio se il telefono c'e' (o se e' appena ripartita per ricevere: finestra senza telefono, setNoPhoneWindow) e non c'e' un altro oggetto in corso o da consegnare.
  void updateGate() { st_->receiver().setAccepting((connected_ || now_ < noPhoneUntil_) && !have_ && !rxPending_ && holdSince_ < 0, rxMax_); }

  void done(uint16_t obj, uint8_t status) {
    int at = -1;
    for (int i = 0; i < lastN_; i++) if (last_[i].obj == obj) at = i;
    if (at >= 0) last_[at].status = status;
    else {
      if (lastN_ == 4) { for (int i = 1; i < 4; i++) last_[i - 1] = last_[i]; lastN_ = 3; }
      last_[lastN_].obj = obj; last_[lastN_].status = status; lastN_++;
    }
    uint8_t o[4]; o[0] = E_DONE; detail::wr(o + 1, obj, 2); o[3] = status; notify(o, 4);
  }
  // CQ di gruppo: a fine invio il mittente ricorda la stazione con la copertura MIGLIORE e quella con la PEGGIORE fra le rimaste senza oggetto (fuori dalla media, uscite, senza DONE) e il telefono
  // chiede all'operatore se ritentare, prima alla migliore e poi alla peggiore, punto-punto al proprio gradino (decisione del 30/11/2026, docs/simulatore-immagini.md). E_RETRY [obj(2), n, (len, nominativo)...].
  // ABORT dell'altra stazione (docs/hello-r10-nodo-v3.md 15.3): E_ABORT [obj(2), motivo, riprova]; l'app decide se rimandare lo stesso invio da capo.
  void abortEvent() {
    if (st_->sendFailure() != img::FAIL_ABORT) return;
    uint8_t o[5]; o[0] = E_ABORT; detail::wr(o + 1, obj_, 2); o[3] = st_->sendAbortReason(); o[4] = st_->sendAbortRetryS(); notify(o, 5);
    char line[80]; snprintf(line, sizeof(line), "invio interrotto dall'altra stazione: motivo %u, riprova %u", static_cast<unsigned>(o[3]), static_cast<unsigned>(o[4])); sink_->log(line);
  }
  void retryEvent() {
    img::Sender* s = st_->sender();
    if (!s || s->groupSize() < 1) return;
    char r[2][img::kMaxCall + 1];
    const int n = s->retryTargets(r);
    if (n < 1) return;
    uint8_t o[4 + 2 * (1 + img::kMaxCall)]; size_t k = 0;
    o[k++] = E_RETRY; detail::wr(o + k, obj_, 2); k += 2; o[k++] = static_cast<uint8_t>(n);
    for (int j = 0; j < n; j++) { const size_t l = strlen(r[j]); o[k++] = static_cast<uint8_t>(l); memcpy(o + k, r[j], l); k += l; }
    notify(o, k);
    char line[80]; snprintf(line, sizeof(line), "CQ: senza l'oggetto restano %s%s%s (migliore, peggiore): reinvio proposto", r[0], n > 1 ? ", " : "", n > 1 ? r[1] : "");
    sink_->log(line);
  }
  // Riepilogo di fine invio (E_DIAG 0x8A): obj(2) motivo(1) livelli(1) byte(3) gradino(1) % confermata(1) secondi(2). Il motivo e' il FailKind del protocollo
  // (0 = consegnato; 1 hello, 2 negoziazione, 3 offerta, 4 budget, 5 progresso, 6 ricerca, 7 DONE) oppure 100 telefono sparito, 101 annullato. Serve a capire perche' un invio e' fallito.
  void diag(uint8_t why) {
    uint8_t o[12];
    o[0] = E_DIAG; detail::wr(o + 1, obj_, 2); o[3] = why; o[4] = static_cast<uint8_t>(st_->layersDelivered()); detail::wr(o + 5, st_->bytesDelivered(), 3);
    o[8] = static_cast<uint8_t>(st_->link().rung);
    const int t = st_->piecesTotal();
    o[9] = static_cast<uint8_t>(t > 0 ? 100 * st_->piecesAcked() / t : 0);
    const double el = now_ - beganAt_;
    const uint32_t secs = static_cast<uint32_t>(el < 0 ? 0 : el > 65535 ? 65535 : el);
    detail::wr(o + 10, secs, 2);
    notify(o, 12);
    char line[112];
    snprintf(line, sizeof(line), "fine invio obj %u: motivo %u, livelli %u, byte %u, R%u, %u%% confermato, %u s", static_cast<unsigned>(obj_), why, o[4], static_cast<unsigned>(st_->bytesDelivered()), o[8], o[9], static_cast<unsigned>(secs));
    sink_->log(line);
  }
  void finishSend(uint8_t status) {
    const uint16_t obj = obj_;
    have_ = false;
    for (int i = 0; i < nSlots_; i++) { slot_[i].blk = -1; slot_[i].fill = 0; slot_[i].complete = false; }
    asked_ = 0;
    stallSince_ = 0;
    done(obj, status);
    updateGate();
  }

  // ----- richieste di blocchi -----
  bool evictable(int i, uint32_t k0, uint32_t k1) const {
    const Slot& s = slot_[i];
    if (s.blk < 0) return true;
    if (!s.complete) return false;
    if (static_cast<uint32_t>(s.blk) >= crcNext_) return false;     // il CRC corrente passa da qui: non si butta quello che non e' ancora stato contato
    if (static_cast<uint32_t>(s.blk) >= k0 && static_cast<uint32_t>(s.blk) <= k1) return false;
    return true;
  }
  int allocSlot(uint32_t k, uint32_t k0, uint32_t k1) {
    int best = -1;
    for (int i = 0; i < nSlots_; i++) {
      if (!evictable(i, k0, k1)) continue;
      if (slot_[i].blk < 0) { best = i; break; }
      if (best < 0 || slot_[i].used < slot_[best].used) best = i;
    }
    if (best < 0) return -1;
    if (slot_[best].blk >= 0) asked_ &= ~(1ULL << slot_[best].blk);
    slot_[best].blk = static_cast<int16_t>(k); slot_[best].fill = 0; slot_[best].complete = false; slot_[best].used = ++useTick_;
    return best;
  }
  void requestFrom(uint32_t k0, uint32_t k1) {
    if (!connected_) return;
    uint32_t last = k1 + 0;
    if (last < k0 + kLiveAhead) last = k0 + kLiveAhead;
    if (last >= nblocks()) last = nblocks() - 1;
    for (uint32_t k = k0; k <= last; k++) {
      if (findComplete(k) >= 0 || (asked_ >> k & 1)) continue;
      if (allocSlot(k, k0, last) < 0) break;
      asked_ |= 1ULL << k;
      stats_.pulls++;
      if (served_ >> k & 1) stats_.repulls++;
      served_ |= 1ULL << k;
      uint8_t o[8];
      o[0] = E_PULL; detail::wr(o + 1, obj_, 2); detail::wr(o + 3, k * kBlock, 3); detail::wr(o + 6, blockLen(k), 2);
      notify(o, 8);
    }
  }

  // CRC corrente e CRC dei prefissi alle fine dei livelli: si fanno quando i blocchi passano la prima volta in ordine
  void advanceCrc() {
    for (;;) {
      if (crcNext_ >= nblocks()) return;
      const int si = findComplete(crcNext_);
      if (si < 0) return;
      const uint32_t start = crcNext_ * kBlock, ln = blockLen(crcNext_);
      for (int i = 0; i < nl_; i++)
        if (!prefOk_[i] && endBytes_[i] > start && endBytes_[i] <= start + ln) { pref_[i] = img::crc32(slot_[si].data, endBytes_[i] - start, crcRun_); prefOk_[i] = true; }
      crcRun_ = img::crc32(slot_[si].data, ln, crcRun_);
      crcNext_++;
      if (crcNext_ == nblocks() && crcRun_ != crc_) stats_.crcMismatch = true;
    }
  }

  bool begin(const uint8_t* b, size_t n) {
    // stesso formato di Bridge::begin
    if (n < 16) return false;
    const uint16_t obj = static_cast<uint16_t>(detail::rd(b + 1, 2));
    const uint8_t kind = b[3];
    const uint32_t size = detail::rd(b + 4, 3), crc = detail::rd(b + 7, 4);
    const uint8_t nl = b[15];
    if (nl > kMaxLayers) return false;
    size_t p = 16 + 3 * static_cast<size_t>(nl);
    if (p >= n) return false;
    const size_t dl = b[p];
    if (p + 1 + dl >= n) return false;
    if (!detail::ascii(b + p + 1, dl)) return false;
    const uint8_t* destPtr = b + p + 1;     // destinatario scelto dall'operatore (CQ o un nominativo)
    p += 1 + dl;
    const size_t nm = b[p];
    const size_t base = p + 1 + nm;
    if (n < base) return false;
    if (!detail::utf8Valid(b + p + 1, nm)) return false;
    const uint8_t* viaPtr = nullptr; size_t vl = 0;       // campo VIA facoltativo (06/12/2026): il nodo a cui si manda l'oggetto, che poi lo porta al destinatario
    bool radioOnly = false;                                // byte facoltativo dopo il VIA: 1 = solo radio (NET spento)
    if (n != base) {
      vl = b[base];
      if (vl == 0 || vl > 12 || (n != base + 1 + vl && n != base + 2 + vl) || !detail::ascii(b + base + 1, vl)) return false;
      if (n == base + 2 + vl) { if (b[base + 1 + vl] != 1) return false; radioOnly = true; }
      viaPtr = b + base + 1;
    }
    if (!objectsOn_) {
      if (!askFn_ || call_[0] == 0) { err(obj, call_[0] == 0 ? ERR_NO_CALL : ERR_MODE); return true; }
      if (kind != kKindText && kind != kKindFile && kind != kKindImage) { err(obj, ERR_BAD_KIND); return true; }
      if (size == 0 || size > kMaxObject || (kind == kKindText && size > kMaxText)) { err(obj, ERR_TOO_BIG); return true; }
      char d[13]; const uint8_t* ap = viaPtr ? viaPtr : destPtr; const size_t al = viaPtr ? vl : dl;     // con VIA la richiesta in voce va al nodo
      const size_t cl = al < sizeof(d) - 1 ? al : sizeof(d) - 1; memcpy(d, ap, cl); d[cl] = 0;
      askObj_ = obj;
      err(obj, askFn_(d, kind, size, askCtx_) ? ERR_ASKING : ERR_BUSY);
      return true;
    }
    if (call_[0] == 0) { err(obj, ERR_NO_CALL); return true; }
    if (kind != kKindText && kind != kKindFile && kind != kKindImage) { err(obj, ERR_BAD_KIND); return true; }
    if (!havePos_) { err(obj, ERR_NO_POSITION); return true; }
    if (size == 0 || size > kMaxObject || (kind == kKindText && size > kMaxText)) { err(obj, ERR_TOO_BIG); return true; }
    if (have_ || st_->sending() || rxPending_) { err(obj, ERR_BUSY); return true; }
    if (viaAskFn_ && viaPtr) {                                                  // via nodo in modo Dati: prima il permesso del nodo (una volta: il BEGIN rimandato passa)
      if (viaAskPassed_) viaAskPassed_ = false;
      else { char d[13]; const size_t cl = vl < sizeof(d) - 1 ? vl : sizeof(d) - 1; memcpy(d, viaPtr, cl); d[cl] = 0; askObj_ = obj; err(obj, viaAskFn_(d, kind, size, viaAskCtx_) ? ERR_ASKING : ERR_BUSY); return true; }
    }
    if (directAskFn_ && !viaPtr && dl > 0) {                                    // diretto in modo Dati: prima l'avviso a R5 (una volta: il BEGIN rimandato passa)
      char sk[13]; { const size_t cl = dl < sizeof(sk) - 1 ? dl : sizeof(sk) - 1; memcpy(sk, destPtr, cl); sk[cl] = 0; }
      if (viaAskPassed_) viaAskPassed_ = false;
      else if (directSkipFn_ && directSkipFn_(sk, directSkipCtx_)) { char line[96]; snprintf(line, sizeof line, "avviso a R5 saltato: %s ascolta a R10", sk); sink_->log(line); }
      else { char d[13]; const size_t cl = dl < sizeof(d) - 1 ? dl : sizeof(d) - 1; memcpy(d, destPtr, cl); d[cl] = 0; askObj_ = obj; err(obj, directAskFn_(d, kind, size, directAskCtx_) ? ERR_ASKING : ERR_BUSY); return true; }
    }
    // sessione
    obj_ = obj; kind_ = kind; size_ = size; crc_ = crc;
    { const size_t cl = dl < sizeof(dest_) - 1 ? dl : sizeof(dest_) - 1; memcpy(dest_, destPtr, cl); dest_[cl] = 0; }
    radioOnly_ = radioOnly;
    { const size_t cl = vl < sizeof(via_) - 1 ? vl : sizeof(via_) - 1; if (viaPtr) memcpy(via_, viaPtr, cl); via_[cl] = 0; }
    nl_ = nl ? nl : 1;
    const uint32_t nPieces = (size + kPiece - 1) / kPiece;
    uint16_t endPieces[kMaxLayers];
    for (int i = 0; i < nl_; i++) {
      uint32_t e = nl ? detail::rd(b + 16 + 3 * i, 3) : size;
      uint32_t ep = (e + kPiece - 1) / kPiece;
      if (ep > nPieces) ep = nPieces;
      endPieces[i] = static_cast<uint16_t>(ep);
      uint32_t eb = ep * kPiece;
      endBytes_[i] = eb < size ? eb : size;
      prefOk_[i] = false;
    }
    endPieces[nl_ - 1] = static_cast<uint16_t>(nPieces);    // l'ultimo livello e' l'oggetto intero
    endBytes_[nl_ - 1] = size;
    for (int i = 0; i < nSlots_; i++) { slot_[i].blk = -1; slot_[i].fill = 0; slot_[i].complete = false; slot_[i].used = 0; }
    asked_ = 0; served_ = 0; crcNext_ = 0; crcRun_ = 0; stallSince_ = 0; pct_ = 0; lastProgress_ = now_;
    have_ = true;
    beganAt_ = now_;
    { char line[96]; snprintf(line, sizeof(line), "inizio invio obj %u: tipo %u, %u byte, %u livelli", static_cast<unsigned>(obj), kind, static_cast<unsigned>(size), nl_); sink_->log(line); }
    if (!st_->startSend(this, size, endPieces, nl_, kLiveBudgetS, obj, img::kProbeCount, kind, pos_, destPtr, dl, viaPtr, vl, radioOnly)) { have_ = false; err(obj, ERR_BUSY); return true; }
    updateGate();
    const double eta = estimateSeconds(size, st_->link().rung, sx1262_);
    uint8_t o[9];
    o[0] = E_BEGIN_OK; detail::wr(o + 1, obj, 2); detail::wr(o + 3, static_cast<uint32_t>(eta + 0.5), 3); o[6] = static_cast<uint8_t>(st_->link().rung); detail::wr(o + 7, kBlock, 2);
    notify(o, 9);
    return true;
  }
  void cancel(uint16_t obj) {
    if (!have_ || obj_ != obj) { err(obj, ERR_UNKNOWN_OBJ); return; }
    diag(kDiagCancelled);
    st_->cancelSend();
    finishSend(DONE_CANCELLED);
  }
  void resume(uint16_t obj) {
    int at = -1;
    for (int i = 0; i < lastN_; i++) if (last_[i].obj == obj) at = i;
    if (at >= 0 && (!have_ || obj_ != obj)) { uint8_t o[4]; o[0] = E_DONE; detail::wr(o + 1, obj, 2); o[3] = last_[at].status; notify(o, 4); return; }
    if (!have_ || obj_ != obj) { err(obj, ERR_UNKNOWN_OBJ); return; }
    asked_ = 0;                          // quello che era stato chiesto prima della caduta va richiesto di nuovo
    stallSince_ = stallSince_ > 0 ? now_ : 0;
  }
  void progress() {
    const int tot = st_->piecesTotal();
    if (tot <= 0) return;
    int pct = 100 * st_->piecesAcked() / tot;
    if (pct > 99) pct = 99;
    if (pct - pct_ >= 10 && now_ - lastProgress_ >= 2.0) {
      pct_ = pct; lastProgress_ = now_;
      const double eta = estimateSeconds(size_, st_->link().rung, sx1262_) * (100 - pct) / 100;
      uint8_t o[9];
      o[0] = E_PROGRESS; detail::wr(o + 1, obj_, 2); o[3] = static_cast<uint8_t>(pct); o[4] = static_cast<uint8_t>(st_->link().rung);
      detail::wr(o + 5, static_cast<uint32_t>(eta), 3);
      notify(o, 8);
    }
  }

  // ----- dalla radio al telefono -----
  void releaseRx() { rxPending_ = false; rxPassed_ = false; updateGate(); }
  void watchRx() {
    if (rxPending_ && rxPassed_ && now_ - rxDoneAt_ > 60.0) { char line[80]; snprintf(line, sizeof line, "obj %u: nessuna conferma dal telefono in 60 s, lo lascio", static_cast<unsigned>(rxObj_)); sink_->log(line); releaseRx(); }
    img::Receiver& rx = st_->receiver();
    if (rx.doneCount() == seenDone_) return;
    if (rx.doneOk() && !connected_ && !rxPending_ && (holdSince_ < 0 || now_ - holdSince_ < kHoldNoPhoneS)) {
      // Arrivato con il telefono ancora scollegato (dopo il riavvio per ricevere un'immagine il Bluetooth torna dopo circa 10 s): si tiene l'oggetto nel buffer, che e' gia' riservato, fino a 60 s (23/12/2026)
      if (holdSince_ < 0) { holdSince_ = now_; char line[96]; snprintf(line, sizeof line, "oggetto di %u byte ricevuto senza telefono: lo tengo fino a %.0f s", static_cast<unsigned>(rx.doneBytes()), kHoldNoPhoneS); sink_->log(line); updateGate(); }
      return;                                                                    // seenDone_ non avanza: si riprova al giro dopo
    }
    holdSince_ = -1;
    seenDone_ = rx.doneCount();
    if (!rx.doneOk() || !connected_ || rxPending_) {
      if (rx.doneOk()) {                                                       // arrivato alla scheda ma NON passato al telefono: lo si dice nel registro (23/12/2026, foto con doppia spunta e niente nell'app)
        char line[110]; snprintf(line, sizeof line, "oggetto di %u byte ricevuto dalla radio ma NON passato al telefono: %s", static_cast<unsigned>(rx.doneBytes()), !connected_ ? "telefono non collegato" : "un altro oggetto e' ancora in consegna");
        sink_->log(line);
      }
      updateGate(); return;
    }
    // CRC dei byte consegnati (il frame E_RX lo porta prima dei dati)
    const uint32_t nb = rx.doneBytes();
    uint32_t crc = 0;
    uint8_t pb[kPiece];
    size_t got = 0;
    for (uint32_t p = 0; got < nb; p++) {
      size_t m = rxStore_->get(static_cast<uint16_t>(p), pb);
      if (m > nb - got) m = nb - got;
      if (m == 0) break;
      crc = img::crc32(pb, m, crc);
      got += m;
    }
    rxObj_++;
    rxCrcKeep_ = crc;
    rxSize_ = nb; rxPos_ = 0; rxPending_ = true; rxPassed_ = false;
    char from[13];
    size_t fl = rx.peerCallLen() > 12 ? 12 : rx.peerCallLen();
    memcpy(from, rx.peerCall(), fl);
    uint8_t o[48];
    o[0] = E_RX; detail::wr(o + 1, rxObj_, 2); o[3] = rx.objType(); detail::wr(o + 4, nb, 3); detail::wr(o + 7, crc, 4); o[11] = static_cast<uint8_t>(fl);
    memcpy(o + 12, from, fl);
    // In coda (21/12/2026, richiesta dell'app Chat): a chi era diretto l'oggetto, dall'opzione destinatario dell'OFFER («CQ» per un CQ di gruppo). Le app che non lo conoscono si fermano al nominativo
    // (controllano solo la lunghezza minima): [lunghezza destinatario (0 = non indicato), destinatario].
    const char* dc = rx.destCall();
    const size_t dl = strlen(dc) > 12 ? 12 : strlen(dc);
    o[12 + fl] = static_cast<uint8_t>(dl);
    memcpy(o + 13 + fl, dc, dl);
    from[fl] = 0; snprintf(rxFromKeep_, sizeof rxFromKeep_, "%s", from);
    { char d2[13]; memcpy(d2, dc, dl); d2[dl] = 0; rxPhoneWanted_ = strcasecmp(d2, "CQ") != 0; }       // a un CQ di gruppo non si conferma il telefono (i destinatari sono tanti)
    notify(o, 13 + fl + dl);
    { char line[110]; from[fl] = 0; snprintf(line, sizeof line, "offerto al telefono (E_RX) obj %u: tipo %u, %u byte, da %s", static_cast<unsigned>(rxObj_), static_cast<unsigned>(rx.objType()), static_cast<unsigned>(nb), from); sink_->log(line); }
    stats_.rxObjects++;
    updateGate();
  }
  void pumpRx() {
    if (!rxPending_ || !connected_) return;
    size_t cmax = sink_->chunkMax(); if (cmax > kRxChunkMax) cmax = kRxChunkMax; if (cmax < 16) cmax = 16;
    if (now_ - rxLastAt_ < (cmax > 64 ? kRxGapBigS : kRxGapS)) return;
    for (int c = 0; c < 1 && rxPos_ < rxSize_; c++) {
      uint8_t buf[kRxChunkMax];
      size_t n = 0;
      while (n < cmax && rxPos_ + n < rxSize_) {                        // i pezzi da 16 B dal negozio del mezzo
        const uint32_t pos = rxPos_ + static_cast<uint32_t>(n);
        uint8_t pb[kPiece];
        const size_t m = rxStore_->get(static_cast<uint16_t>(pos / kPiece), pb);
        const size_t from = pos % kPiece;
        if (m <= from) break;                                                // pezzo mancante nel negozio: si manda quello che c'e' (prima n = kRxChunk spediva byte non letti)
        size_t take = m - from;
        if (take > cmax - n) take = cmax - n;
        if (take > rxSize_ - pos) take = rxSize_ - pos;
        memcpy(buf + n, pb + from, take);
        n += take;
      }
      if (n == 0 || n > cmax) break;
      if (!sink_->rxChunk(rxObj_, rxPos_, buf, n)) { rxRetries_++; break; }                 // coda piena: lo stesso pezzo riparte al giro dopo (prima si perdeva in silenzio e l'oggetto arrivava bucato)
      rxPos_ += static_cast<uint32_t>(n); rxLastAt_ = now_;
    }
    if (rxPos_ >= rxSize_ && !rxPassed_) {
      rxPassed_ = true; rxDoneAt_ = now_;                                                  // tutto passato: l'oggetto resta qui finche' il telefono non conferma (C_RX_ACK) o chiede un pezzo perso (C_RX_FROM)
      char line[96]; snprintf(line, sizeof line, "passati al telefono obj %u: %u byte (attendo C_RX_ACK)", static_cast<unsigned>(rxObj_), static_cast<unsigned>(rxSize_)); sink_->log(line);
    }
  }

  LiveSink* sink_;
  img::Station* st_;
  bool sx1262_;
  uint16_t rungMask_;
  img::Store* rxStore_;
  uint32_t rxMax_;
  char call_[13] = {0};
  uint8_t pos_[7] = {0};
  UtcClock* clock_ = nullptr;
  AskFn askFn_ = nullptr;
  void* askCtx_ = nullptr;
  uint16_t askObj_ = 0;
  TextSendFn textSend_ = nullptr;
  msg::Engine* msg_ = nullptr;
  SkipFn directSkipFn_ = nullptr; void* directSkipCtx_ = nullptr;
  bool msgOn_ = true;
  void* textCtx_ = nullptr;
  uint32_t seenText_ = 0;
  char dest_[13] = "";
  char via_[13] = "";
  AskFn viaAskFn_ = nullptr; void* viaAskCtx_ = nullptr; bool viaAskPassed_ = false;
  AskFn directAskFn_ = nullptr; void* directAskCtx_ = nullptr;
  bool radioOnly_ = false;
  bool objectsOn_ = true;
  bool radioOn_ = false, radioDirty_ = false;
  uint8_t rxs_[40]; size_t rxsN_ = 0; bool rxsDirty_ = false;
  uint8_t ptx_[11]; bool ptxDirty_ = false;
  struct PendMsg { uint8_t d[210]; uint8_t n = 0, ident = 0, rung = 0, tries = 0; char frm[9] = ""; double born = 0, sentAt = 0; bool used = false, upd = false; };
  PendMsg pm_[6]; bool helloSeen_ = true;
  static constexpr uint32_t kHq = 8; uint8_t hq_[kHq][24]; uint8_t hqLen_[kHq]; uint32_t hqHead_ = 0, hqTail_ = 0;
  uint8_t radio_[3] = {0, 0, 0};
  bool havePos_ = false, havePhone_ = false, haveGps_ = false, connected_ = true, have_ = false;
  uint32_t lastTickMs_ = 0, discAtMs_ = 0;
  uint8_t phonePos_[7] = {0}, gpsPos_[7] = {0};
  double now_ = 0, stallSince_ = 0, lastProgress_ = 0, beganAt_ = 0;
  Stats stats_;
  // oggetto in uscita
  uint16_t obj_ = 0;
  uint8_t kind_ = 0;
  uint32_t size_ = 0, crc_ = 0;
  int nl_ = 1, pct_ = 0;
  uint32_t endBytes_[kMaxLayers] = {0}, pref_[kMaxLayers] = {0};
  bool prefOk_[kMaxLayers] = {false};
  uint32_t crcRun_ = 0, crcNext_ = 0, useTick_ = 0;
  uint64_t asked_ = 0, served_ = 0;
  Slot* slot_ = nullptr;                       // sullo heap: senza oggetti (modo Voce, rxMax 0) ne basta uno solo e si risparmiano circa 7 kB
  int nSlots_ = kLiveBlocks;
  struct Last { uint16_t obj; uint8_t status; } last_[4];
  int lastN_ = 0;
  // oggetto in ingresso
  int seenDone_ = 0;
  bool rxPending_ = false;
  uint16_t rxObj_ = 0; uint32_t rxCrcKeep_ = 0; char rxFromKeep_[13] = ""; bool rxPhoneWanted_ = false, ophPend_ = false;
  static constexpr double kHoldNoPhoneS = 60.0;
  double holdSince_ = -1, noPhoneUntil_ = 0;
  uint32_t rxSize_ = 0, rxPos_ = 0, rxRetries_ = 0, rxResent_ = 0; bool rxPassed_ = false; double rxDoneAt_ = 0, rxLastAt_ = -1;
};

}  // namespace ble
}  // namespace v3
