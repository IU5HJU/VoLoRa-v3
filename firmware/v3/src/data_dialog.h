// Il DIALOGO prima dei dati, visto dalla mobile che manda (12/12/2026, invio via nodo): il nodo sta in voce a R5 e passa ai dati solo su richiesta (docs/roadmap-nodo-v3.md Road11), quindi chi
// manda un'immagine via nodo prima gli chiede il permesso con un TESTO V3 a R5: «V3 IU5HJU>IU5HJU/N IMG 38KB». Il nodo risponde «V3 IU5HJU/N>IU5HJU SI» (o NO con il motivo: PIENO, OCCUPATO, GRANDE,
// TIPO) e passa ai dati. La mobile resta in modo DATI e senza riavvio: per pochi secondi mette la radio a R5 (Carrier::enter), manda la richiesta, ascolta la risposta, poi torna al gradino dei dati
// (Carrier::leave). La logica del testo e dei tempi e' quella di data_request.h (Asker: 20 s di attesa, una ripetizione dopo 8 s); qui c'e' solo il collegamento con la radio, cosi' si prova sul PC.
// STUDIO: provato sul PC (tests/test_data_dialog.cpp), mai su una scheda.
#pragma once
#include <cstdint>
#include <cstring>

#include "data_request.h"

namespace v3 {
namespace dd {

// La radio per il dialogo: a R5, con i TESTO V3 (mesh::encTesto / decodeTesto) come per la voce standard.
class Carrier {
 public:
  virtual ~Carrier() = default;
  virtual bool enter() = 0;                                     // porta la radio a R5 (e ferma quello che le serve ai dati); false = non si puo' ora
  virtual void leave() = 0;                                     // torna al gradino dei dati
  virtual bool sendText(const char* text) = 0;                  // un TESTO V3 (due copie a un secondo); false = canale occupato o non partito: si riprova
  virtual bool takeText(char* out, size_t cap) = 0;             // un testo sentito (solo il testo); false se non ce ne sono
};

enum class Result : uint8_t { Idle, Working, Go, Denied, NoAnswer };
constexpr double kDirectWaitS = 10.0;     // avviso diretto a un nominativo: quanto si aspetta un SI o un NO prima di partire comunque

class Dialog {
 public:
  explicit Dialog(Carrier* c) : c_(c) {}
  bool active() const { return active_; }
  // Comincia: richiesta a `to` (il nodo) per un oggetto di `kind` e `size` byte. false = un dialogo e' gia' in corso o la radio non puo'.
  bool begin(const char* own, const char* to, uint8_t kind, uint32_t size, double now) {
    if (active_ || !dr::validCall(to) || !c_->enter()) return false;
    asker_.timing(dr::kAskWaitS, dr::kRetryS, dr::kTextTryS);
    asker_.begin(own, to, kind, size, now);
    active_ = true; direct_ = false; reason_[0] = 0;
    return true;
  }
  // Avviso a R5 prima di un invio DIRETTO dalla mobile in modo Dati (14/12/2026): `to` e' il destinatario, o CQ (stringa vuota o «CQ»). Chi e' in voce lo sente subito (PTT = SI e passa ai dati), chi e' in Dati
  // ascolta a R10 e non lo sente: per questo non e' un permesso. CQ: 20 s di avviso e poi Go. Nominativo: una sola richiesta, 10 s di attesa; con NoAnswer l'invio parte lo stesso (il destinatario puo' essere in Dati).
  bool beginDirect(const char* own, const char* to, uint8_t kind, uint32_t size, double now) {
    const bool cq = !to[0] || dr::sameCall(to, "CQ");
    if (active_ || (!cq && !dr::validCall(to)) || !c_->enter()) return false;
    asker_.timing(kDirectWaitS, kDirectWaitS + 100.0, dr::kTextTryS);
    asker_.begin(own, cq ? "" : to, kind, size, now);
    active_ = true; direct_ = true; reason_[0] = 0;
    return true;
  }
  bool direct() const { return direct_; }                       // l'ultimo dialogo era un avviso diretto (NoAnswer = l'invio parte lo stesso)
  // Un giro. Ritorna Working finche' dura, poi UNA volta Go / Denied / NoAnswer (la radio e' gia' tornata ai dati) e poi Idle.
  Result poll(double now) {
    if (!active_) return Result::Idle;
    char t[dr::kMaxText + 1];
    while (c_->takeText(t, sizeof t)) { dr::Msg m; if (dr::parse(t, &m)) asker_.onReply(m); }
    if (const char* tx = asker_.textToSend()) { if (c_->sendText(tx)) asker_.textSent(now); }
    Result r = Result::Working;
    switch (asker_.poll(now)) {
      case dr::Asker::St::Go: r = Result::Go; break;
      case dr::Asker::St::Denied: r = Result::Denied; std::snprintf(reason_, sizeof(reason_), "%s", asker_.reason()); break;
      case dr::Asker::St::NoAnswer: r = Result::NoAnswer; break;
      default: break;
    }
    if (r != Result::Working) { active_ = false; asker_.reset(); c_->leave(); }
    return r;
  }
  void cancel() { if (active_) { active_ = false; asker_.reset(); c_->leave(); } }
  const char* reason() const { return reason_; }                // il motivo del NO, se il nodo l'ha detto
  int secsLeft(double now) const { return active_ ? asker_.secsLeft(now) : 0; }
 private:
  Carrier* c_; dr::Asker asker_; bool active_ = false, direct_ = false; char reason_[12] = "";
};

}  // namespace dd
}  // namespace v3
