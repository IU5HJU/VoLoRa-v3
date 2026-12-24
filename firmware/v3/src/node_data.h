// Le sessioni DATI del nodo (07/12/2026, porte radio): riceve un oggetto dalla radio e lo scrive sulla SD, trasmette un oggetto dalla SD a una mobile o a tutti (CQ). Usa il mezzo (medium.h, Station)
// gia' provato sul PC e sulle schede mobili; qui ci sono solo il collegamento ai file (`Fs`: la SD sul nodo, la memoria sul PC) e le regole del nodo:
//   * il nodo NON accetta offerte di dati quando non e' in attesa (`listen`/`stop`: dopo il SI del dialogo in voce si apre l'ascolto, a fine sessione o dopo i 2 minuti si chiude);
//   * ogni oggetto ricevuto va in un file con un identificativo suo; se la sessione non finisce bene il file si cancella;
//   * un oggetto trasmesso si legge dal file a richiesta (nessuna copia in RAM, 64 kB non entrano: il blocco massimo dell'heap e' circa 90 kB con Wi-Fi e Bluetooth accesi).
// Semplificazione dichiarata: l'oggetto si ritrasmette a un solo livello (la divisione in livelli di qualita' dell'immagine non si conserva sulla SD). Il CQ e' un invio a «CQ» del mezzo (gruppo a slot non ancora
// collegato al mezzo, nemmeno sulla mobile). STUDIO: provato sul PC con due stazioni (tests/test_node_data.cpp), mai su una scheda.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "medium.h"
#include "msg_engine.h"
#include "node_shell.h"

namespace v3 {
namespace node {

// I file dell'archivio, uno per oggetto. Sul nodo: la microSD (/oggetti/<id>.bin); sul PC: la memoria.
struct Fs {
  virtual ~Fs() {}
  virtual bool create(uint16_t id) = 0;                                        // crea o svuota il file
  virtual bool write(uint16_t id, size_t off, const uint8_t* d, size_t n) = 0;  // scrive a quel punto (anche oltre la fine: i pezzi possono arrivare in disordine)
  virtual bool read(uint16_t id, size_t off, size_t n, uint8_t* out) = 0;
  virtual size_t size(uint16_t id) = 0;
  virtual void remove(uint16_t id) = 0;
  virtual bool exists(uint16_t id) = 0;
  virtual void flush() {}                                                      // chiude i file aperti in scrittura (la SD tiene il file aperto durante una sessione: scrivere un pezzo da 16 byte aprendo e chiudendo ogni volta sarebbe lentissimo)
};

// Dove il ricevitore del mezzo mette i pezzi: nel file dell'oggetto in arrivo.
class FsStore : public img::Store {
 public:
  explicit FsStore(Fs* fs) : fs_(fs) {}
  void target(uint16_t id) { id_ = id; }
  void reset(uint16_t) override { fs_->create(id_); }
  void put(uint16_t piece, const uint8_t* d, size_t n) override { fs_->write(id_, static_cast<size_t>(piece) * kPiece, d, n); }
  size_t get(uint16_t piece, uint8_t* out) override {
    const size_t off = static_cast<size_t>(piece) * kPiece, sz = fs_->size(id_);
    if (off >= sz) return 0;
    const size_t m = sz - off < kPiece ? sz - off : kPiece;
    return fs_->read(id_, off, m, out) ? m : 0;
  }
 private:
  Fs* fs_;
  uint16_t id_ = 0;
};

// Da dove il mittente del mezzo legge l'oggetto da trasmettere: il file, a blocchi.
class FsSource : public img::ObjectSource {
 public:
  FsSource(Fs* fs, uint16_t id, size_t size) : fs_(fs), id_(id), size_(size) {
    uint32_t c = 0; uint8_t b[64];
    for (size_t off = 0; off < size_; off += sizeof(b)) { const size_t m = size_ - off < sizeof(b) ? size_ - off : sizeof(b); if (!fs_->read(id_, off, m, b)) { ok_ = false; break; } c = img::crc32(b, m, c); }
    crc_ = c;
  }
  bool ok() const { return ok_; }
  bool read(size_t off, size_t n, uint8_t* out) override { if (off + n > size_) return false; return fs_->read(id_, off, n, out); }
  uint32_t crcAll() override { return crc_; }
  bool crcPrefix(size_t n, uint32_t* crc) override {
    if (n >= size_) { *crc = crc_; return true; }
    uint32_t c = 0; uint8_t b[64];
    for (size_t off = 0; off < n; off += sizeof(b)) { const size_t m = n - off < sizeof(b) ? n - off : sizeof(b); if (!fs_->read(id_, off, m, b)) return false; c = img::crc32(b, m, c); }
    *crc = c; return true;
  }
 private:
  Fs* fs_;
  uint16_t id_;
  size_t size_;
  uint32_t crc_ = 0;
  bool ok_ = true;
};

class NodeData {
 public:
  struct Rx { char from[13]; char fin[13]; uint32_t size; uint8_t kind; uint16_t id; bool radioOnly; };
  static constexpr uint32_t kMaxObject = 65536;

  NodeData(img::Station* st, Fs* fs, FsStore* store) : st_(st), fs_(fs), store_(store) { st_->receiver().setAccepting(false, kMaxObject); }
  ~NodeData() { delete src_; delete msgEng_; }
  NodeData(const NodeData&) = delete;
  NodeData& operator=(const NodeData&) = delete;
  // La posizione del nodo (7 byte, position.h) va nell'OFFER di ogni invio (regola fissa del progetto); senza, l'OFFER parte senza.
  void setPosition(const uint8_t* pos7) { std::memcpy(pos_, pos7, 7); havePos_ = true; if (msgEng_) msgEng_->setPosition(pos7); }
  // I MESSAGGI DI TESTO del nodo (25/12/2026): il motore con il ruolo NODO ripete i messaggi «via nodo» che gli sono affidati (ordine R5, R10, R11), conferma «preso in carico» e gira gli ACK.
  // Il motore usa la stessa radio dei dati (Station): lavora quando il nodo e' in modo Dati (a riposo a R10). Provato sul PC (tests/test_node_data.cpp, tests/test_msg_relay.cpp); mai su schede.
  msg::Engine* enableMessages(const char* ownCall) { if (!msgEng_) { msgEng_ = new msg::Engine(ownCall, st_->msgAir()); msgEng_->setRelay(true); st_->attachMsg(msgEng_); if (havePos_) msgEng_->setPosition(pos_); } return msgEng_; }
  msg::Engine* messages() { return msgEng_; }
  msg::Air* stationMsgAir() { return st_->msgAir(); }                // la radio dei dati (a riposo a R10): tutti i gradini
  uint16_t nextId() { while (fs_->exists(++idCounter_) || idCounter_ == 0) {} return idCounter_; }

  // ----- ricezione -----
  // La radio e' sui dati e si aspetta l'offerta di `peer`: da qui il ricevitore accetta. L'oggetto arrivera' nel file con questo identificativo.
  void listen(const char* peer) {
    (void)peer;
    if (listening_) return;
    id_ = nextId(); store_->target(id_);
    seenDone_ = st_->receiver().doneCount();
    st_->receiver().setAccepting(true, kMaxObject);
    listening_ = true;
  }
  void stop() {
    if (!listening_) return;
    st_->receiver().setAccepting(false, kMaxObject);
    if (!got_) fs_->remove(id_);                                   // sessione non finita: niente file a meta'
    else fs_->flush();
    listening_ = false; got_ = false;
  }
  bool listeningNow() const { return listening_; }
  // La stazione ha ancora qualcosa da trasmettere (per esempio la conferma finale, che parte dopo il tempo di commutazione): la radio non va lasciata prima (12/12/2026: il nodo tornava alla voce
  // appena preso l'oggetto, la conferma finale non usciva mai e la mobile chiudeva con «motivo 7, conferma finale non arrivata» pur con il 100% dei pezzi confermati).
  bool txPending(double now) const { return st_->wantsRadio(now); }
  void returnToRendezvous(double now) { st_->returnToRendezvous(now); }      // fine sessione: la radio dei dati torna a R10 subito
  bool receiving() const { return listening_ && st_->receiver().receiving(); }      // la sessione e' cominciata (offerta accettata, DONE non ancora arrivato)
  // A ogni giro: true quando un oggetto e' arrivato intero. Dopo averlo preso la sessione e' finita: ascolto chiuso (stop() lo cancellerebbe: got_).
  bool poll(Rx* out) {
    if (!listening_) return false;
    img::Receiver& rx = st_->receiver();
    if (rx.doneCount() == seenDone_) return false;
    seenDone_ = rx.doneCount();
    if (!rx.doneOk()) { fs_->create(id_); return false; }          // fallita: si riparte con lo stesso file, se il mittente ritenta
    const size_t fl = rx.peerCallLen() > 12 ? 12 : rx.peerCallLen();
    std::memcpy(out->from, rx.peerCall(), fl); out->from[fl] = 0;
    std::snprintf(out->fin, sizeof(out->fin), "%.12s", rx.finalCall());
    // Un CQ mandato direttamente (destinatario «CQ», senza VIA) che il nodo ha accettato di ricevere (14/12/2026): il nodo non lo tiene per se', lo conserva come oggetto per CQ e lo ridistribuisce
    // (avviso, 20 s, una sola trasmissione) a chi in zona non l'ha avuto. Prima restava senza destinatario finale e veniva buttato come «per il nodo stesso» (log delle 07:20).
    if (!out->fin[0] && dr::sameCall(rx.destCall(), "CQ")) std::snprintf(out->fin, sizeof(out->fin), "CQ");
    out->size = rx.doneBytes(); out->kind = rx.objType(); out->id = id_; out->radioOnly = rx.radioOnly();
    got_ = true;
    fs_->flush();
    return true;
  }
  // L'ultimo oggetto ricevuto e' stato preso in carico dall'archivio: la sessione e' chiusa e il file resta.
  void taken() { listening_ = false; got_ = false; st_->receiver().setAccepting(false, kMaxObject); }

  // ----- invio -----
  // Trasmette il file `id` (di `size` byte) a `to` ("" = CQ). false se la stazione e' occupata o il file non si legge.
  bool send(uint16_t id, uint32_t size, uint8_t kind, const char* to, uint16_t sess) {
    if (st_->sending()) return false;
    delete src_; src_ = new FsSource(fs_, id, size);
    if (!src_->ok()) { delete src_; src_ = nullptr; return false; }
    const uint16_t ends[1] = {static_cast<uint16_t>((size + kPiece - 1) / kPiece)};
    const char* dest = (to && to[0]) ? to : "CQ";
    if (!st_->startSend(src_, size, ends, 1, kSendBudgetS, sess, img::kProbeCount, kind, havePos_ ? pos_ : nullptr, reinterpret_cast<const uint8_t*>(dest), std::strlen(dest))) return false;
    sending_ = true;
    return true;
  }
  Res result() {
    if (!sending_) return Res::Fail;
    if (st_->sending()) return Res::Pending;
    sending_ = false;
    return st_->sendOk() ? Res::Ok : Res::Fail;
  }
  void abortSend() { if (sending_) { st_->cancelSend(); sending_ = false; } }
  bool peerKnown() const { return st_->negPeerKnown(); }
  // testi a R10 (avviso alla destinataria in modo Dati e sua risposta): la Station li manda in due copie e tiene l'ultimo ricevuto
  bool textBusy() const { return st_->textSending(); }
  bool sendText(const uint8_t* f, size_t n, double now) { return st_->sendText(f, n, now); }
  bool sendFrameOnce(const uint8_t* f, size_t n, double now) { return st_->sendFrameOnce(f, n, now); }
  // Il nodo a due stati (node_rest.h): sveglie per la voce sentite a R10, e ABORT «interrotto per voce» alla sessione dati aperta (la voce vince, la mobile riprova da capo dopo `retryS`).
  uint32_t wakeCount() const { return st_->receiver().wakeCount(); }
  uint32_t dataHelloCount() const { return st_->receiver().dataHelloCount(); }       // HELLO «dati per il nodo» sentiti (17/12/2026)
  const char* dataHelloCall() const { return st_->receiver().dataHelloCall(); }
  void requestAbortVoice(uint8_t retryS) { st_->receiver().requestAbort(img::ABORT_VOICE, retryS); }      // l'ABORT esce al posto della prossima risposta della sessione aperta
  bool abortPending() const { return st_->receiver().abortRequested(); }
  void dropAbort() { uint8_t tmp[8]; st_->receiver().abortFrame(tmp, sizeof tmp); }       // scaduto il tempo: l'ABORT non esce piu'      // il BEACON con la finestra dati: una copia
  bool takePosition(img::PosHeard* o) { return st_->takePosition(o); }      // BEACON di posizione di una mobile sentito a R10 (18/12/2026)
  bool takeLink(img::Station::LinkHeard* o) { return st_->takeLink(o); }      // collegamento della voce diretta sentito a R10 (19/12/2026)
  void skipTexts() { seenText_ = st_->textCount(); }
  bool takeText(char* out, size_t cap) {
    if (st_->textCount() < seenText_) seenText_ = 0;
    if (st_->textCount() == seenText_) return false;
    seenText_ = st_->textCount(); std::snprintf(out, cap, "%s", st_->lastText().text); return true;
  }       // l'HELLO ha avuto risposta: la destinataria c'e'
  // Chi si sente in Dati (14/12/2026): l'autore di un testo a R10 e il mittente della sessione in corso. Alimentano i «sentiti» del nodo, quindi l'annuncio al reflector: senza, una mobile che
  // sta in Dati e non parla a R5 non e' mai «sentita» dal suo nodo e il reflector non sa dove portarle un oggetto (NON TROVATO).
  bool takeHeard(char* out, size_t cap) {
    if (st_->textCount() < heardText_) heardText_ = 0;
    if (st_->textCount() != heardText_) { heardText_ = st_->textCount(); std::snprintf(out, cap, "%.12s", st_->lastText().call); return out[0] != 0; }
    const img::Receiver& rx = st_->receiver();
    if (listening_ && rx.receiving() && rx.peerCallLen() > 0) {
      if (!heardSess_) { heardSess_ = true; const size_t l = rx.peerCallLen() > 12 ? 12 : rx.peerCallLen(); const size_t m = l < cap - 1 ? l : cap - 1; std::memcpy(out, rx.peerCall(), m); out[m] = 0; return true; }
    } else heardSess_ = false;
    return false;
  }
  // Dopo un CQ di gruppo: le stazioni rimaste senza oggetto (la meglio e la peggio sentita), per il reinvio del nodo.
  int retryTargets(char (*out)[13]) {
    img::Sender* s = st_->sender();
    if (!s || s->groupSize() < 1) return 0;
    char r[2][img::kMaxCall + 1];
    const int n = s->retryTargets(r);
    for (int j = 0; j < n; j++) std::snprintf(out[j], 13, "%.12s", r[j]);
    return n;
  }
  static constexpr double kSendBudgetS = 1500.0;

 private:
  img::Station* st_;
  msg::Engine* msgEng_ = nullptr;
  Fs* fs_;
  FsStore* store_;
  FsSource* src_ = nullptr;
  uint16_t id_ = 0, idCounter_ = 0;
  int seenDone_ = 0; uint32_t seenText_ = 0, heardText_ = 0; bool heardSess_ = false;
  bool listening_ = false, got_ = false, sending_ = false, havePos_ = false;
  uint8_t pos_[7] = {0};
};

}  // namespace node
}  // namespace v3
