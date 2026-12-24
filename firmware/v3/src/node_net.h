// IL NODO IN RETE (07/12/2026): porta gli OGGETTI da un nodo all'altro attraverso il reflector V3, con il client di refl_client.h. Implementa `NetLink` del guscio (node_radio.h).
// Come viaggia un oggetto (protocollo «NOBJ», nostro, dentro la busta REFL_INOLTRO: il reflector non guarda il contenuto e non va modificato):
//   NA (nodo del mittente)  --INOLTRO(dest = destinatario finale, src = NA, frame NOBJ)-->  reflector  -->  NB (il nodo che ha sentito il destinatario, dal suo ANNUNCIO)
//   NB risponde con INOLTRO(dest = NA, ...): il reflector trova NA perche' ogni nodo mette ANCHE se stesso nell'annuncio.
//   frame NOBJ (14/90): START (sessione, dimensione, CRC32, tipo, mittente, destinatario, NET), START_ACK, DATA (sessione, posizione, fino a 200 byte), ACK (cumulativo; 1 = completo e CRC giusto, 2 = fallito),
//   DELIVERED (la destinataria ha scaricato: lo manda NB a NA, fino a tre volte) e DELIVERED_ACK.
//   Finestra di 4 frame, ritrasmissione dal primo non confermato dopo 3 s, tempo massimo senza progressi 30 s. Un oggetto per volta in invio e uno in ricezione.
// Il reflector manda un ESITO a ogni busta: CONSEGNATO si ignora, NON TROVATO o RIFIUTATO per la destinazione dell'invio in corso lo fa fallire subito (il guscio ritentera' a scalare).
// STUDIO: provato sul PC contro il VERO reflector C++ su socket UDP (tests/interop/test_node_net.py); mai su una scheda.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "img_proto.h"
#include "node_data.h"
#include "node_list.h"
#include "node_radio.h"
#include "pos_uplink.h"
#include "refl_client.h"
#include "voice_repeater.h"

namespace v3 {
namespace node {

constexpr uint8_t kSubNobj = 90;
enum NobjOp : uint8_t { kNobjStart = 1, kNobjStartAck = 2, kNobjData = 3, kNobjAck = 4, kNobjDelivered = 6, kNobjDeliveredAck = 7 };
constexpr size_t kNobjChunk = 200;
constexpr int kNobjWindow = 4;
constexpr double kNodiFirstS = 5.0, kNodiRetryS = 30.0, kNodiEveryS = 600.0;      // lista dei nodi (25/12/2026): la prima richiesta 5 s dopo il collegamento, ogni 30 s finche' non e' completa, poi ogni 10 minuti
constexpr double kNobjRetryS = 3.0, kNobjTimeoutS = 30.0, kNobjRxIdleS = 60.0, kAnnounceS = 30.0, kDeliveredRetryS = 5.0;
constexpr uint8_t kNobjTtl = 3;

struct Udp {
  virtual ~Udp() {}
  virtual void send(const uint8_t* d, size_t n) = 0;
  virtual int recv(uint8_t* buf, size_t cap) = 0;          // byte ricevuti, 0 se non c'e' niente
};

class NodeNet : public NetLink, public vs::VoiceUplink, public msg::RelayNet {
 private:
  struct Tx { bool active = false, started = false; Res res = Res::Fail; uint16_t sess = 0, id = 0; uint32_t size = 0, crc = 0, acked = 0, sent = 0; uint8_t kind = 2; char from[13] = "", fin[13] = ""; double lastProgress = 0, lastSend = 0; };
  struct Rx { bool active = false; uint16_t sess = 0, id = 0; uint32_t size = 0, crc = 0, next = 0, runCrc = 0; uint8_t kind = 2; bool radioOnly = false; int chunks = 0; char from[9] = "", fin[9] = "", origin[9] = ""; double lastAct = 0, lastAck = -1e9; };
  struct Origin { bool used = false; uint16_t sess = 0; char from[9] = "", fin[9] = "", origin[9] = ""; };
  struct Dl { bool used = false; uint16_t sess = 0; char origin[9] = "", from[13] = "", fin[13] = ""; int tries = 0; double last = -1e9; uint32_t next = 0; };
  static constexpr int kOrigins = 8, kDl = 4;
 public:
  NodeNet(const char* nodeCall, const refl::ReflClient::Config& cfg, uint32_t boot, uint32_t (*rng)(), Udp* udp, Fs* fs, NodeEnv* env)
      : udp_(udp), fs_(fs), env_(env), rng_(rng), client_(cfg, boot, rng) { std::snprintf(call_, sizeof(call_), "%.8s", nodeCall); }
  void bind(Shell* sh) { shell_ = sh; }
  // Diario dell'inoltro fra nodi (14/12/2026): senza, la prima prova su schede non dice dove si ferma l'oggetto. Una riga per evento, non per pacchetto.
  void setLog(void (*fn)(const char*)) { log_ = fn; }
  // Il ponte della voce (09/12/2026): la stazione ripetitore manda su la voce sentita in aria e trasmette quella che arriva dal reflector.
  void setRepeater(vs::Repeater* r) { rep_ = r; client_.setVoice(r != nullptr); if (r) r->setUplink(this); }
  void voiceUp(const uint8_t* f, size_t n) override { if (client_.sendVoice(f, n)) upOk_++; }
  void qualityUp(const uint8_t* r, size_t n) override { client_.sendQuality(r, n); }
  uint32_t uplinkAccepted() const { return upOk_; }                      // pacchetti di voce che il collegamento col reflector ha davvero accettato (il contatore del ripetitore conta anche i tentativi a collegamento giu')
  // La presentazione al reflector (mappa e distanza): si manda 3 s dopo che il collegamento e' su e poi ogni 10 minuti. Senza posizione non parte (la posizione si imposta con LOC).
  void setInfo(int32_t latE7, int32_t lonE7, uint32_t freqKhz, uint8_t ssid, const char* text) { infoOn_ = true; infoLat_ = latE7; infoLon_ = lonE7; infoKhz_ = freqKhz; applySelf(); infoLat_ = latE7; infoLon_ = lonE7; infoKhz_ = freqKhz; infoSsid_ = ssid; std::snprintf(infoText_, sizeof(infoText_), "%.40s", text); infoSent_ = false; }

  // ----- il giro: da chiamare spesso -----
  void service(double now) {
    ms_ = static_cast<uint32_t>(now * 1000.0);
    uint8_t buf[lcr::kNodeMaxDatagram];
    int n;
    while ((n = udp_->recv(buf, sizeof(buf))) > 0) onDatagram(buf, static_cast<size_t>(n), now);
    announce(now);
    if (shell_) { LinkAdapter la(this); const int k = pumpLinks(*shell_, la, now); if (k > 0) note("collegamento di %d coppie al reflector", k); }      // voce diretta fra due mobili (19/12/2026)
    if (shell_) { PosAdapter pa(this); const int k = pumpPositions(*shell_, pa, now); if (k > 0) note("posizione di %d mobile al reflector", k); }      // i BEACON di posizione sentiti a R10 (18/12/2026)
    infoPump();
    nodiPump(now);
    txPump(now);
    rxTimeout(now);
    deliveredPump(now);
    uint8_t out[lcr::kNodeMaxDatagram];
    size_t k;
    while ((k = client_.nextDatagram(out, sizeof(out), ms_)) > 0) udp_->send(out, k);
  }

  // ----- NetLink (il guscio) -----
  bool online() override { return client_.linkUp(ms_); }
  void forward(const char* from, const char* fin, uint16_t id, uint32_t size, uint8_t kind) override {
    tx_ = Tx(); tx_.res = Res::Pending;
    if (!online() || size == 0 || size > NodeData::kMaxObject) { tx_.res = Res::Fail; note("inoltro di %u byte per %s non partito: %s", static_cast<unsigned>(size), fin, !online() ? "reflector non collegato" : "dimensione non ammessa"); return; }
    tx_.active = true; tx_.id = id; tx_.size = size; tx_.kind = kind;
    std::snprintf(tx_.from, sizeof(tx_.from), "%.12s", from); std::snprintf(tx_.fin, sizeof(tx_.fin), "%.12s", fin);
    tx_.sess = static_cast<uint16_t>(rng_() & 0xFFFF); if (!tx_.sess) tx_.sess = 1;
    uint32_t c = 0; uint8_t b[64];
    for (uint32_t off = 0; off < size; off += sizeof(b)) { const size_t m = size - off < sizeof(b) ? size - off : sizeof(b); if (!fs_->read(id, off, m, b)) { tx_.res = Res::Fail; tx_.active = false; return; } c = img::crc32(b, m, c); }
    tx_.crc = c; tx_.lastProgress = tx_.lastSend = nowS_(); note("inoltro: %u byte (tipo %u) di %s per %s, sessione %u", static_cast<unsigned>(size), static_cast<unsigned>(kind), from, fin, static_cast<unsigned>(tx_.sess)); sendStart();
  }
  Res forwardResult() override { const Res r = tx_.res; if (r != Res::Pending) tx_ = Tx(); return r == Res::Pending ? Res::Pending : r; }
  void notifyDelivered(const char* from, const char* fin) override {
    for (int i = 0; i < kOrigins; i++) {
      Origin& o = origins_[i];
      if (!o.used || std::strcmp(o.from, from) || std::strcmp(o.fin, fin)) continue;
      for (int k = 0; k < kDl; k++) if (!dl_[k].used) { dl_[k] = Dl(); dl_[k].used = true; dl_[k].sess = o.sess; std::snprintf(dl_[k].origin, sizeof(dl_[k].origin), "%s", o.origin); std::snprintf(dl_[k].from, sizeof(dl_[k].from), "%s", from); std::snprintf(dl_[k].fin, sizeof(dl_[k].fin), "%s", fin); dl_[k].next = 0; break; }
      o.used = false;
      return;
    }
  }
  struct PosAdapter : PosSink {
    NodeNet* n;
    explicit PosAdapter(NodeNet* nn) : n(nn) {}
    bool online() override { return n->client_.linkUp(n->ms_); }
    bool sendPosition(const refl::Posizione& p) override { return n->client_.sendPosizione(p); }
  };
  struct LinkAdapter : LinkSink {
    NodeNet* n;
    explicit LinkAdapter(NodeNet* nn) : n(nn) {}
    bool online() override { return n->client_.linkUp(n->ms_); }
    bool sendLink(const refl::Collegamento& c) override { return n->client_.sendCollegamento(c); }
  };
  // La lista dei nodi collegati al reflector (nominativo, frequenza, posizione): tenuta in RAM e, se il firmware da' un Store, nella SD (/nodi/). Si rilegge subito all'avvio.
  void setNodiStore(nodes::Store* st) { nodi_ = nodes::List(st); if (nodi_.restore()) note("lista dei nodi riletta dalla SD: %d nodi", nodi_.size()); applySelf(); }
  // I messaggi di testo via nodo verso un destinatario che questo nodo non sente (25/12/2026): il motore manda il MSG al reflector (INOLTRO); qui arrivano i MSG e gli ACK degli altri nodi e gli esiti.
  void setMessages(msg::Engine* e) { eng_ = e; if (eng_) eng_->setRelayNet(this); }
  bool forward(const char* dest, const uint8_t* f, size_t n) override { return client_.sendInoltro(dest, call_, kNobjTtl, f, n); }
  bool heardRecently(const char* call, double now) override {
    if (!shell_) return false;
    char calls[refl::kMaxAnnounce * 3][13]; uint32_t ages[refl::kMaxAnnounce * 3];
    const int h = shell_->heardList(calls, ages, refl::kMaxAnnounce * 3, now);
    for (int i = 0; i < h; i++) if (!strcasecmp(calls[i], call) && ages[i] <= 600) return true;
    return false;
  }
  const nodes::List& nodeList() const { return nodi_; }
  const nodes::List* nodesPtr() override { return nodi_.usable() ? &nodi_ : nullptr; }
  bool reflectorV3() const { return client_.reflectorIsV3(); }
  const refl::ReflClient& client() const { return client_; }

 private:
  // ---- datagrammi ricevuti ----
  void onDatagram(const uint8_t* d, size_t n, double now) {
    const refl::ReflClient::Event ev = client_.onDatagram(d, n, ms_);
    if (ev.type == refl::ReflClient::Event::GotNodi) { if (nodi_.onFrame(ev.nodi, now)) { nodiAt_ = now; nodiDone_ = true; note("lista dei nodi dal reflector: %d nodi", nodi_.size()); } return; }
    if (ev.type == refl::ReflClient::Event::GotVoice) { if (rep_) rep_->downlink(ev.voice, ev.voiceLen, now); return; }
    if (ev.type == refl::ReflClient::Event::GotEsito) {
      if (eng_) eng_->onNetResult(ev.dest, ev.code, ev.ageMin, now);
      if (tx_.active && tx_.res == Res::Pending && !std::strcmp(ev.dest, tx_.fin) && (ev.code == refl::kEsitoNonTrovato || ev.code == refl::kEsitoRifiutato)) { tx_.res = Res::Fail; tx_.active = false; note("inoltro per %s: il reflector dice %s", tx_.fin, ev.code == refl::kEsitoNonTrovato ? "NON TROVATO (nessun nodo l'ha sentita di recente)" : "RIFIUTATO"); }
      return;
    }
    if (ev.type != refl::ReflClient::Event::GotInoltro) return;
    const uint8_t* in = ev.inoltro.inner; const size_t len = ev.inoltro.innerLen;
    if (len >= 2 && in[0] == static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh) && (in[1] == mesh::kSubMsg || in[1] == mesh::kSubMsgAck)) {      // un messaggio di testo di un altro nodo, o l'ACK del destinatario
      if (eng_) { if (in[1] == mesh::kSubMsg) eng_->onNetMsg(in, len, ev.inoltro.src, now); else eng_->onFrame(in, len, 0, -100, 0, now); }
      return;
    }
    if (len < 3 || in[0] != static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh) || in[1] != kSubNobj) return;
    char src[9]; std::snprintf(src, sizeof(src), "%s", ev.inoltro.src);
    const uint16_t sess = len >= 5 ? static_cast<uint16_t>((in[3] << 8) | in[4]) : 0;
    switch (in[2]) {
      case kNobjStart: onStart(src, in, len, now); break;
      case kNobjStartAck: if (tx_.active && sess == tx_.sess && len >= 6) { if (in[5] == 0) { tx_.started = true; tx_.lastProgress = now; note("inoltro: l'altro nodo ha accettato (START_ACK), partono i dati"); } else { tx_.res = Res::Fail; tx_.active = false; note("inoltro: l'altro nodo ha RIFIUTATO (occupato, SD piena o oggetto troppo grande)"); } } break;
      case kNobjData: onData(src, in, len, now); break;
      case kNobjAck: if (tx_.active && sess == tx_.sess && len >= 9) {
          const uint32_t next = (static_cast<uint32_t>(in[5]) << 16) | (in[6] << 8) | in[7]; const uint8_t st = in[8];
          if (st == 1) { tx_.res = Res::Ok; tx_.active = false; note("inoltro riuscito: %u byte, CRC giusto dall'altro nodo", static_cast<unsigned>(tx_.size)); }
          else if (st == 2) { tx_.res = Res::Fail; tx_.active = false; note("inoltro fallito: l'altro nodo dice CRC sbagliato o errore di scrittura"); }
          else if (next > tx_.acked) { tx_.acked = next; tx_.lastProgress = now; }
        } break;
      case kNobjDelivered: if (len >= 17) {
          char f[9], g[9]; if (mesh::unpackCall(in + 5, f) && mesh::unpackCall(in + 11, g) && shell_) { shell_->onDeliveredNotice(f, g, now); note("avviso dall'altro nodo: l'oggetto di %s e' stato consegnato a %s", f, g); }
          uint8_t a[5] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjDeliveredAck, in[3], in[4]};
          client_.sendInoltro(src, call_, kNobjTtl, a, sizeof(a));
        } break;
      case kNobjDeliveredAck: for (int k = 0; k < kDl; k++) if (dl_[k].used && dl_[k].sess == sess) dl_[k].used = false; break;
      default: break;
    }
  }

  // ---- ricezione di un oggetto da un altro nodo ----
  void onStart(const char* origin, const uint8_t* in, size_t len, double now) {
    if (len < 26) return;
    const uint16_t sess = static_cast<uint16_t>((in[3] << 8) | in[4]);
    const uint32_t size = (static_cast<uint32_t>(in[5]) << 16) | (in[6] << 8) | in[7];
    const uint32_t crc = (static_cast<uint32_t>(in[8]) << 24) | (static_cast<uint32_t>(in[9]) << 16) | (in[10] << 8) | in[11];
    if (rx_.active && rx_.sess == sess) { sendStartAck(origin, sess, 0); return; }       // lo START si e' ripetuto: la conferma non e' arrivata
    if (sess == lastDoneSess_) { sendAck(origin, sess, size, 1); return; }
    if (rx_.active || size == 0 || size > NodeData::kMaxObject || env_->sdFree() < size + (1ull << 20) || !shell_) { note("da %s rifiutato: %s", origin, rx_.active ? "ne sto gia' ricevendo un altro" : (size == 0 || size > NodeData::kMaxObject) ? "dimensione non ammessa" : "SD senza spazio"); sendStartAck(origin, sess, 1); return; }
    Rx r; r.active = true; r.sess = sess; r.size = size; r.crc = crc; r.kind = in[12]; r.radioOnly = (in[25] & 1) != 0; r.lastAct = now;
    if (!mesh::unpackCall(in + 13, r.from) || !mesh::unpackCall(in + 19, r.fin)) { sendStartAck(origin, sess, 1); return; }
    std::snprintf(r.origin, sizeof(r.origin), "%s", origin);
    uint16_t id = static_cast<uint16_t>(rng_() & 0xFFFF); while (!id || fs_->exists(id)) id++;
    r.id = id;
    if (!fs_->create(id)) { sendStartAck(origin, sess, 1); return; }
    rx_ = r;
    note("in arrivo da %s: %u byte (tipo %u) di %s per %s", origin, static_cast<unsigned>(size), static_cast<unsigned>(r.kind), r.from, r.fin);
    sendStartAck(origin, sess, 0);
  }
  void onData(const char* origin, const uint8_t* in, size_t len, double now) {
    if (len < 8) return;
    const uint16_t sess = static_cast<uint16_t>((in[3] << 8) | in[4]);
    const uint32_t off = (static_cast<uint32_t>(in[5]) << 16) | (in[6] << 8) | in[7];
    if (!rx_.active || rx_.sess != sess) { if (sess == lastDoneSess_) sendAck(origin, sess, lastDoneSize_, 1); return; }
    rx_.lastAct = now;
    const size_t n = len - 8;
    if (off == rx_.next && n > 0 && rx_.next + n <= rx_.size) {
      if (!fs_->write(rx_.id, off, in + 8, n)) { fail(origin); return; }
      rx_.runCrc = img::crc32(in + 8, n, rx_.runCrc); rx_.next += static_cast<uint32_t>(n); rx_.chunks++;
      if (rx_.next == rx_.size) {
        fs_->flush();
        if (rx_.runCrc == rx_.crc) {
          const Rx r = rx_; rx_ = Rx(); lastDoneSess_ = r.sess; lastDoneSize_ = r.size;
          sendAck(origin, r.sess, r.size, 1);
          rememberOrigin(r);
          note("ricevuto da %s: %u byte, CRC giusto, in archivio per %s", origin, static_cast<unsigned>(r.size), r.fin);
          shell_->onObjectReceived(r.from, r.fin, r.size, r.kind, r.id, now, true, r.radioOnly);
        } else fail(origin);
        return;
      }
      if (rx_.chunks % 2 == 0) { sendAck(origin, rx_.sess, rx_.next, 0); rx_.lastAck = now; }
    } else if (now - rx_.lastAck >= 0.5) { sendAck(origin, rx_.sess, rx_.next, 0); rx_.lastAck = now; }       // fuori ordine o doppione: si dice dove siamo
  }
  void fail(const char* origin) { note("ricezione da %s fallita (CRC o scrittura)", origin); sendAck(origin, rx_.sess, rx_.next, 2); fs_->remove(rx_.id); rx_ = Rx(); }
  void rxTimeout(double now) { if (rx_.active && now - rx_.lastAct > kNobjRxIdleS) { note("ricezione da %s lasciata: nessun dato da %d s", rx_.origin, static_cast<int>(kNobjRxIdleS)); fs_->remove(rx_.id); rx_ = Rx(); } }
  void sendStartAck(const char* to, uint16_t sess, uint8_t st) { uint8_t a[6] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjStartAck, static_cast<uint8_t>(sess >> 8), static_cast<uint8_t>(sess), st}; client_.sendInoltro(to, call_, kNobjTtl, a, sizeof(a)); }
  void sendAck(const char* to, uint16_t sess, uint32_t next, uint8_t st) { uint8_t a[9] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjAck, static_cast<uint8_t>(sess >> 8), static_cast<uint8_t>(sess), static_cast<uint8_t>(next >> 16), static_cast<uint8_t>(next >> 8), static_cast<uint8_t>(next), st}; client_.sendInoltro(to, call_, kNobjTtl, a, sizeof(a)); }

  // ---- invio ----
  void sendStart() {
    uint8_t s[26] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjStart, static_cast<uint8_t>(tx_.sess >> 8), static_cast<uint8_t>(tx_.sess), static_cast<uint8_t>(tx_.size >> 16), static_cast<uint8_t>(tx_.size >> 8), static_cast<uint8_t>(tx_.size),
                     static_cast<uint8_t>(tx_.crc >> 24), static_cast<uint8_t>(tx_.crc >> 16), static_cast<uint8_t>(tx_.crc >> 8), static_cast<uint8_t>(tx_.crc), tx_.kind};
    if (!mesh::packCall(tx_.from, s + 13) || !mesh::packCall(tx_.fin, s + 19)) { tx_.res = Res::Fail; tx_.active = false; return; }
    s[25] = 0;
    client_.sendInoltro(tx_.fin, call_, kNobjTtl, s, sizeof(s));
  }
  void txPump(double now) {
    if (!tx_.active || tx_.res != Res::Pending) return;
    if (now - tx_.lastProgress > kNobjTimeoutS) { tx_.res = Res::Fail; tx_.active = false; note("inoltro per %s: nessun progresso da %d s (%s)", tx_.fin, static_cast<int>(kNobjTimeoutS), tx_.started ? "i dati non vengono confermati" : "l'altro nodo non risponde allo START"); return; }
    if (!tx_.started) { if (now - tx_.lastSend >= kNobjRetryS) { tx_.lastSend = now; sendStart(); } return; }
    if (tx_.sent < tx_.acked) tx_.sent = tx_.acked;
    if (now - tx_.lastSend >= kNobjRetryS && tx_.acked < tx_.size && tx_.sent > tx_.acked) { tx_.sent = tx_.acked; }       // niente conferme da 3 s: si riparte dal primo non confermato
    while (tx_.sent < tx_.size && tx_.sent < tx_.acked + kNobjWindow * kNobjChunk) {
      const size_t n = tx_.size - tx_.sent < kNobjChunk ? tx_.size - tx_.sent : kNobjChunk;
      uint8_t f[8 + kNobjChunk] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjData, static_cast<uint8_t>(tx_.sess >> 8), static_cast<uint8_t>(tx_.sess), static_cast<uint8_t>(tx_.sent >> 16), static_cast<uint8_t>(tx_.sent >> 8), static_cast<uint8_t>(tx_.sent)};
      if (!fs_->read(tx_.id, tx_.sent, n, f + 8)) { tx_.res = Res::Fail; tx_.active = false; return; }
      if (!client_.sendInoltro(tx_.fin, call_, kNobjTtl, f, 8 + n)) break;           // coda piena: al prossimo giro
      tx_.sent += static_cast<uint32_t>(n); tx_.lastSend = now;
    }
  }
  void deliveredPump(double now) {
    for (int k = 0; k < kDl; k++) {
      Dl& d = dl_[k];
      if (!d.used || now - d.last < kDeliveredRetryS) continue;
      if (d.tries >= 3) { d.used = false; continue; }
      uint8_t f[17] = {static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh), kSubNobj, kNobjDelivered, static_cast<uint8_t>(d.sess >> 8), static_cast<uint8_t>(d.sess)};
      if (!mesh::packCall(d.from, f + 5) || !mesh::packCall(d.fin, f + 11)) { d.used = false; continue; }
      client_.sendInoltro(d.origin, call_, kNobjTtl, f, sizeof(f));
      d.tries++; d.last = now;
    }
  }
  void rememberOrigin(const Rx& r) {
    Origin& o = origins_[originNext_ % kOrigins]; originNext_++;
    o = Origin(); o.used = true; o.sess = r.sess; std::snprintf(o.from, sizeof(o.from), "%s", r.from); std::snprintf(o.fin, sizeof(o.fin), "%s", r.fin); std::snprintf(o.origin, sizeof(o.origin), "%s", r.origin);
  }
  // ---- annuncio: il nodo dice al reflector quali stazioni sente, e se stesso ----
  void announce(double now) {
    if (!client_.linkUp(ms_) || !shell_) return;
    if (annAt_ > 0 && now - annAt_ < kAnnounceS) return;
    annAt_ = now > 0 ? now : 0.001;
    refl::AnnEntry e[refl::kMaxAnnounce]; int n = 0;
    std::snprintf(e[n].call, sizeof(e[n].call), "%s", call_); e[n].ageS = 0; n++;
    char calls[refl::kMaxAnnounce][13]; uint32_t ages[refl::kMaxAnnounce];
    const int h = shell_->heardList(calls, ages, refl::kMaxAnnounce - 1, now);
    for (int i = 0; i < h && n < refl::kMaxAnnounce; i++) { std::snprintf(e[n].call, sizeof(e[n].call), "%.8s", calls[i]); e[n].ageS = static_cast<uint16_t>(ages[i] > 65535 ? 65535 : ages[i]); n++; }
    client_.sendAnnuncio(e, n);
    if (n != annLastN_) { annLastN_ = n; char b[96]; int k = 0; for (int i = 0; i < n && k < 80; i++) k += std::snprintf(b + k, sizeof(b) - k, "%s%s", i ? " " : "", e[i].call); note("annuncio al reflector: %d stazioni (%s)", n, b); }
  }
  double nowS_() const { return ms_ / 1000.0; }

  Udp* udp_; Fs* fs_; NodeEnv* env_; uint32_t (*rng_)();
  refl::ReflClient client_;
  vs::Repeater* rep_ = nullptr;
  uint32_t upOk_ = 0;
  bool infoOn_ = false, infoSent_ = false, infoUp_ = false; int32_t infoLat_ = 0, infoLon_ = 0; uint32_t infoKhz_ = 0, infoUpMs_ = 0, infoLastMs_ = 0; uint8_t infoSsid_ = 11; char infoText_[41] = "";
  void infoPump() {
    const bool up = online();
    if (!up) { infoUp_ = false; infoSent_ = false; return; }
    if (!infoUp_) { infoUp_ = true; infoUpMs_ = ms_; }
    if (!infoOn_ || ms_ - infoUpMs_ < 3000) return;
    if (!infoSent_ || ms_ - infoLastMs_ >= 600000) { if (client_.sendNodeInfo(infoLat_, infoLon_, infoKhz_, 4, infoSsid_, infoText_)) { infoSent_ = true; infoLastMs_ = ms_; } }
  }
  // La richiesta della lista dei nodi: 5 s dopo che il collegamento e' su, poi ogni 30 s finche' non arriva completa, poi ogni 10 minuti. A collegamento giu' si ricomincia.
  void nodiPump(double now) {
    if (!client_.linkUp(ms_)) { nodiUp_ = false; nodiDone_ = false; return; }
    if (!nodiUp_) { nodiUp_ = true; nodiNext_ = now + kNodiFirstS; }
    if (now < nodiNext_) return;
    if (client_.sendNodiRichiesta()) nodiNext_ = now + (nodiDone_ ? kNodiEveryS : kNodiRetryS); else nodiNext_ = now + 1.0;
    nodiDone_ = false;
  }
  void applySelf() { if (!infoOn_) return; refl::NodoRef r; memset(&r, 0, sizeof r); snprintf(r.call, sizeof r.call, "%.8s", call_); r.freqKhz = infoKhz_; r.latE7 = infoLat_; r.lonE7 = infoLon_; r.v3 = true; nodi_.setSelf(r); }
  msg::Engine* eng_ = nullptr;
  nodes::List nodi_; bool nodiUp_ = false, nodiDone_ = false; double nodiNext_ = 0, nodiAt_ = -1;
  Shell* shell_ = nullptr;
  void (*log_)(const char*) = nullptr; int annLastN_ = -1;
  void note(const char* fmt, ...) {
    if (!log_) return;
    char b[160]; va_list ap; va_start(ap, fmt); std::vsnprintf(b, sizeof(b), fmt, ap); va_end(ap); log_(b);
  }
  char call_[13];
  uint32_t ms_ = 0;
  double annAt_ = 0;
  Tx tx_; Rx rx_;
  uint16_t lastDoneSess_ = 0; uint32_t lastDoneSize_ = 0;
  Origin origins_[kOrigins]; int originNext_ = 0;
  Dl dl_[kDl];
};

}  // namespace node
}  // namespace v3
