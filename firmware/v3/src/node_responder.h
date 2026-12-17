// Risponditore automatico del NODO in modo voce stabile (05/12/2026, Road11 della roadmap del nodo, docs/roadmap-nodo-v3.md). Il nodo sta in voce V2 e interpreta il testo V2 che precede un invio di dati V3
// (data_request.h): una richiesta per il suo nominativo, o un CQ di oggetti, e decide da solo (nessuno preme un tasto). Decisioni dell'autore: SI se la SD ha spazio per l'oggetto, il nodo non ha un'altra
// sessione aperta e il tipo e' ammesso; altrimenti NO con un motivo breve (PIENO, OCCUPATO, GRANDE, TIPO); una richiesta per volta; 2 minuti di attesa dopo il SI; il nodo si segnala nel suo testo di ID V2
// («V3 NODO>NODO RICH») ogni 10 minuti. Le richieste di voce diretta (DIR, VOX) NON sono per il nodo: si ignorano. Logica pura, provata in tests/test_node_responder.cpp. STUDIO: mai usata su una scheda.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "data_request.h"
#include "sd_layout.h"

namespace v3 {
namespace nodedlg {

constexpr double kHoldS = 120.0;            // dopo il SI la radio resta sui dati ad aspettare il mittente
constexpr double kIdEveryS = 600.0;         // il testo di ID V2 con «su richiesta» ogni 10 minuti
constexpr uint32_t kMaxObject = 65536;      // come il ponte del telefono e il reflector
constexpr uint64_t kSdReserve = 1024ull * 1024ull;   // si lascia libero almeno 1 MB sulla SD

// Quanto spazio dell'archivio ha gia' preso ogni mittente (decisione del 06/12/2026: al massimo il 25 % dell'archivio per nominativo). Si riserva alla risposta SI, si conferma a sessione riuscita
// (l'oggetto resta sulla SD) e si libera se la sessione non parte o fallisce, o quando l'archivio cancella l'oggetto (release).
class SenderQuota {
 public:
  static constexpr int kN = 32;
  uint64_t used(const char* call) const { for (int i = 0; i < n_; i++) if (dr::sameCall(e_[i].call, call)) return e_[i].bytes; return 0; }
  // false se il mittente non ha un posto nella tabella (piena di mittenti con oggetti)
  bool reserve(const char* call, uint64_t bytes) {
    int i = find(call);
    if (i < 0) {
      if (n_ == kN) { int z = -1; for (int k = 0; k < n_; k++) if (e_[k].bytes == 0) { z = k; break; } if (z < 0) return false; i = z; }
      else i = n_++;
      std::snprintf(e_[i].call, sizeof(e_[i].call), "%s", call); e_[i].bytes = 0;
    }
    e_[i].bytes += bytes;
    return true;
  }
  void release(const char* call, uint64_t bytes) { const int i = find(call); if (i >= 0) e_[i].bytes = e_[i].bytes > bytes ? e_[i].bytes - bytes : 0; }
 private:
  int find(const char* call) const { for (int i = 0; i < n_; i++) if (dr::sameCall(e_[i].call, call)) return i; return -1; }
  struct Entry { char call[13]; uint64_t bytes; };
  Entry e_[kN];
  int n_ = 0;
};
constexpr double kQuotaShare = 0.25;        // quota per mittente: un quarto dell'archivio

struct Caps {
  uint64_t sdFreeBytes = 0;                 // spazio libero per l'ARCHIVIO: quello della SD tolta la parte riservata all'OTA (sd_layout.h, archiveFree)
  uint64_t archiveTotalBytes = 0;           // capacita' dell'archivio (SD tolta la parte dell'OTA); 0 = la quota per mittente non si controlla
  bool allowText = true, allowFile = true, allowImage = true;
  bool busy = false;                        // il nodo sta gia' facendo altro con la radio (consegna, inoltro, CQ proprio): richieste NO OCCUPATO, i CQ non si aprono
};

enum class Phase : uint8_t { Voice, Hold, Session };   // Voice: in ascolto sulla voce; Hold: SI dato, la radio sui dati ad aspettare il mittente; Session: la sessione dati e' in corso

class Responder {
 public:
  explicit Responder(const char* call) { std::snprintf(call_, sizeof(call_), "%s", call); }

  // Un testo V2 sentito dal nodo. Ritorna true se il nodo deve rispondere (replyText()).
  bool onText(const char* text, double now, const Caps& caps) {
    dr::Msg m;
    if (!dr::parse(text, &m)) return false;
    if (m.type == dr::Type::Request && dr::sameCall(m.to, call_)) return handleRequest(m, now, caps);
    if (m.type == dr::Type::Cq && !dr::sameCall(m.from, call_)) return handleCq(m, now, caps);
    return false;
  }
  bool hasReply() const { return reply_[0] != 0; }
  const char* replyText() const { return reply_; }
  // Il testo di risposta e' uscito (canale libero): se era un SI si apre l'attesa dei dati.
  void replySent(double now) {
    if (!reply_[0]) return;
    reply_[0] = 0;
    if (pendingYes_) { phase_ = Phase::Hold; holdUntil_ = now + kHoldS; pendingYes_ = false; }
    else if (phase_ == Phase::Hold) holdUntil_ = now + kHoldS;                 // SI rimandato: l'attesa riparte da qui
  }
  // HELLO «dati per il nodo» sentito a riposo (17/12/2026, docs/hello-r10-nodo-v3.md §22): niente dialogo a R5. Si apre l'attesa dei dati per `peer` come dopo un SI, ma tipo e dimensione non si sanno ancora:
  // il tipo e il limite di dimensione li controlla il ricevitore all'OFFER (ABORT con motivo), la quota del mittente si conta a sessione finita (sessionEnded con la dimensione vera).
  // false = il nodo non puo' (dialogo o sessione in corso, altra richiesta, nodo occupato, SD senza spazio): l'ACK dell'HELLO parte lo stesso, l'OFFER avra' il rifiuto con motivo.
  bool openOnHello(const char* peer, double now, const Caps& caps) {
    if (phase_ != Phase::Voice || reply_[0] || pendingYes_ || caps.busy || !peer || !peer[0]) return false;
    if (caps.sdFreeBytes < kSdReserve) return false;
    std::snprintf(peer_, sizeof(peer_), "%s", peer);
    phase_ = Phase::Hold; holdUntil_ = now + kHoldS; curSize_ = 0; helloOpened_ = true; ++accepted_;
    return true;
  }
  // La sessione dati e' cominciata (il mittente si e' fatto vivo) o finita.
  void sessionStarted() { if (phase_ == Phase::Hold) phase_ = Phase::Session; }
  // ok = l'oggetto e' arrivato (resta sull'archivio e conta nella quota del mittente); altrimenti la riserva si libera
  void sessionEnded(bool ok = true, uint64_t bytes = 0) {
    if (!ok) releaseCurrent();
    else if (helloOpened_ && bytes && peer_[0]) quota_.reserve(peer_, bytes);        // aperta dall'HELLO: la quota si conta ora, a oggetto arrivato
    phase_ = Phase::Voice; peer_[0] = 0; cqAt_ = -1; curSize_ = 0; helloOpened_ = false;
  }
  // l'archivio ha cancellato o consegnato un oggetto di quel mittente
  void objectGone(const char* from, uint64_t bytes) { quota_.release(from, bytes); }
  uint64_t senderBytes(const char* from) const { return quota_.used(from); }
  // A ogni giro: scade l'attesa, si apre la finestra di un CQ annunciato.
  void poll(double now) {
    if (phase_ == Phase::Hold && now >= holdUntil_) { releaseCurrent(); phase_ = Phase::Voice; peer_[0] = 0; curSize_ = 0; helloOpened_ = false; ++timeouts_; }
    if (cqAt_ >= 0 && phase_ == Phase::Voice && now >= cqAt_) { phase_ = Phase::Hold; holdUntil_ = now + kHoldS; cqAt_ = -1; }
  }
  Phase phase() const { return phase_; }
  bool dataOpen() const { return phase_ != Phase::Voice; }       // la radio e' sui dati (non ascolta la voce)
  const char* peer() const { return peer_; }
  // Il testo di ID da trasmettere con la voce V2 del nodo ogni 10 minuti; true se e' ora.
  bool idDue(double now) const { return lastId_ < 0 || now - lastId_ >= kIdEveryS; }
  size_t idText(char* out, size_t cap, double now) { lastId_ = now; return dr::encodeNodeId(out, cap, call_); }
  uint32_t accepted() const { return accepted_; }
  uint32_t refused() const { return refused_; }
  uint32_t timeouts() const { return timeouts_; }
  uint32_t repeated() const { return repeated_; }       // SI rimandati a un mittente che aveva ripetuto la richiesta
  const char* lastReason() const { return lastReason_; }

 private:
  bool refuse(const dr::Msg& m, const char* why) {
    dr::encodeReplyReason(reply_, sizeof(reply_), call_, m.from, why);
    std::snprintf(lastReason_, sizeof(lastReason_), "%s", why);
    pendingYes_ = false; ++refused_;
    return true;
  }
  bool kindAllowed(uint8_t k, const Caps& c) const { return k == 0 ? c.allowText : k == 1 ? c.allowFile : c.allowImage; }
  // spazio e dimensione: l'oggetto deve entrare nella SD lasciando la riserva
  const char* check(const dr::Msg& m, const Caps& c) const {
    if (!kindAllowed(m.kind, c)) return "TIPO";
    if (m.size > kMaxObject) return "GRANDE";
    if (c.sdFreeBytes < kSdReserve + m.size) return "PIENO";
    if (c.archiveTotalBytes && quota_.used(m.from) + m.size > static_cast<uint64_t>(c.archiveTotalBytes * kQuotaShare)) return "PIENO";     // il mittente ha gia' il suo quarto dell'archivio
    return nullptr;
  }
  bool handleRequest(const dr::Msg& m, double now, const Caps& caps) {
    (void)now;
    if (dr::isVoiceKind(m.kind)) return false;                   // DIR e VOX sono fra mobili, non per il nodo
    if (caps.busy && phase_ == Phase::Voice && !reply_[0] && !pendingYes_) return refuse(m, "OCCUPATO");
    if (phase_ != Phase::Voice || reply_[0] || pendingYes_) {     // una richiesta per volta
      if (phase_ == Phase::Hold && dr::sameCall(m.from, peer_) && !reply_[0] && !pendingYes_) {   // il mittente ripete la richiesta: il SI non gli e' arrivato, lo si rimanda (senza contare un'altra accettazione)
        dr::encodeReply(reply_, sizeof(reply_), call_, m.from, true); ++repeated_;
        return true;
      }
      if (phase_ != Phase::Voice && dr::sameCall(m.from, peer_)) return false;     // richiesta ripetuta con il SI ancora da mandare, o a sessione in corso: nessuna risposta in piu'
      return refuse(m, "OCCUPATO");
    }
    if (const char* why = check(m, caps)) return refuse(m, why);
    if (!quota_.reserve(m.from, m.size)) return refuse(m, "PIENO");
    dr::encodeReply(reply_, sizeof(reply_), call_, m.from, true);
    std::snprintf(peer_, sizeof(peer_), "%s", m.from);
    curSize_ = m.size;
    pendingYes_ = true; ++accepted_;
    return true;
  }
  // CQ di oggetti (06/12/2026): nessuna risposta in aria. Il nodo e' un ALLEATO nella consegna, non un archivio: non conserva nulla sulla SD, quindi non controlla lo spazio ne' riserva la quota del mittente
  // (curSize_ resta 0: niente da rilasciare). Si apre dopo i secondi annunciati solo se il tipo e' ammesso e il nodo e' libero.
  bool handleCq(const dr::Msg& m, double now, const Caps& caps) {
    if (dr::isVoiceKind(m.kind)) return false;
    if (phase_ != Phase::Voice || cqAt_ >= 0 || caps.busy || !kindAllowed(m.kind, caps)) return false;
    std::snprintf(peer_, sizeof(peer_), "%s", m.from);
    curSize_ = 0;
    cqAt_ = now + (m.secs ? m.secs : dr::kCqAnnounceS);
    ++accepted_;
    return false;
  }
  void releaseCurrent() { if (peer_[0] && curSize_) quota_.release(peer_, curSize_); }
  SenderQuota quota_;
  uint32_t curSize_ = 0;
  bool helloOpened_ = false;
  char call_[13] = "", peer_[13] = "", reply_[dr::kMaxText + 1] = "", lastReason_[12] = "";
  Phase phase_ = Phase::Voice;
  double holdUntil_ = 0, cqAt_ = -1, lastId_ = -1;
  bool pendingYes_ = false;
  uint32_t accepted_ = 0, refused_ = 0, timeouts_ = 0, repeated_ = 0;
};

}  // namespace nodedlg
}  // namespace v3
