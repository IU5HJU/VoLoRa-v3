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
  // SONDA a R10 (17/12/2026, docs/hello-r10-nodo-v3.md §22): prima del testo a R5 si prova l'HELLO «dati per il nodo» a R10. Un nodo a riposo risponde con l'ACK e apre i dati da solo; un nodo in voce non lo sente.
  // Di base la sonda non c'e' (il dialogo parte direttamente a R5, come prima).
  virtual bool probeBegin() { return false; }                   // prepara la radio per la sonda (R10); false = niente sonda
  virtual bool probeSend(const char*) { return false; }         // un HELLO «dati per il nodo» verso il nodo; false = canale occupato: si riprova
  virtual bool probeReply(const char*) { return false; }        // sentito l'ACK (HELLO di risposta) del nodo
  virtual void probeEnd() {}                                    // la radio torna com'era
};

// Scarto della seconda copia di un testo sentito nel dialogo (23/12/2026). Prima si confrontavano solo mittente e identificativo: dopo il riavvio dell'altra scheda il contatore ricomincia da 1 e il
// «PRONTO» aveva lo stesso identificativo del «SI RIAVVIO» appena sentito (prova su schede del 23/12, 16:34): scartato come copia, il mittente aspettava i 40 s. Ora conta anche il TESTO.
class TextCopy {
 public:
  bool isCopy(const char* call, uint8_t ident, const char* text) {
    const bool same = have_ && ident == ident_ && std::strcmp(call, call_) == 0 && std::strcmp(text, text_) == 0;
    have_ = true; ident_ = ident; std::snprintf(call_, sizeof(call_), "%s", call); std::snprintf(text_, sizeof(text_), "%s", text);
    return same;
  }
  void reset() { have_ = false; }
 private:
  bool have_ = false; uint8_t ident_ = 0; char call_[13] = "", text_[dr::kMaxText + 1] = "";
};

enum class Result : uint8_t { Idle, Working, Go, Denied, NoAnswer };
constexpr double kProbeWaitS = 4.0;       // attesa dell'ACK alla sonda: HELLO da circa 1,65 s a R10 + risposta da circa 1,3 s, con le guardie
constexpr double kDirectWaitS = 10.0;     // avviso diretto a un nominativo: quanto si aspetta un SI o un NO prima di partire comunque

class Dialog {
 public:
  explicit Dialog(Carrier* c) : c_(c) {}
  bool active() const { return active_; }
  // Comincia: richiesta a `to` (il nodo) per un oggetto di `kind` e `size` byte. false = un dialogo e' gia' in corso o la radio non puo'.
  // Con la sonda (17/12/2026): prima l'HELLO «dati per il nodo» a R10 (un nodo a riposo risponde e apre i dati: Go senza testo); senza ACK entro kProbeWaitS si passa al testo a R5 come prima (nodo in voce).
  bool begin(const char* own, const char* to, uint8_t kind, uint32_t size, double now) {
    if (active_ || !dr::validCall(to)) return false;
    direct_ = false; reason_[0] = 0; probed_ = false; left_ = false; ready_ = false;
    if (c_->probeBegin()) {
      std::snprintf(own_, sizeof(own_), "%s", own); std::snprintf(to_, sizeof(to_), "%s", to); kind_ = kind; size_ = size;
      stage_ = Stage::Probe; probeSent_ = false; probeAt_ = now; active_ = true;
      return true;
    }
    if (!c_->enter()) return false;
    asker_.timing(dr::kAskWaitS, dr::kRetryS, dr::kTextTryS);
    asker_.begin(own, to, kind, size, now);
    stage_ = Stage::Text; active_ = true;
    return true;
  }
  bool probed() const { return probed_; }                       // l'ultimo Go e' venuto dalla sonda a R10 (nessun testo, nessun SI da aspettare)
  // Avviso a R5 prima di un invio DIRETTO dalla mobile in modo Dati (14/12/2026): `to` e' il destinatario, o CQ (stringa vuota o «CQ»). Chi e' in voce lo sente subito (PTT = SI e passa ai dati), chi e' in Dati
  // ascolta a R10 e non lo sente: per questo non e' un permesso. CQ: 20 s di avviso e poi Go. Nominativo: una sola richiesta, 10 s di attesa; con NoAnswer l'invio parte lo stesso (il destinatario puo' essere in Dati).
  bool beginDirect(const char* own, const char* to, uint8_t kind, uint32_t size, double now) {
    const bool cq = !to[0] || dr::sameCall(to, "CQ");
    if (active_ || (!cq && !dr::validCall(to)) || !c_->enter()) return false;
    asker_.timing(kDirectWaitS, kDirectWaitS + 100.0, dr::kTextTryS);
    asker_.begin(own, cq ? "" : to, kind, size, now);
    active_ = true; direct_ = true; reason_[0] = 0; stage_ = Stage::Text; probed_ = false; left_ = false; ready_ = false;
    return true;
  }
  bool readyHeard() const { return ready_; }                    // l'ultimo Go e' venuto dal PRONTO di un destinatario che si e' riavviato (si puo' partire subito)
  bool direct() const { return direct_; }                       // l'ultimo dialogo era un avviso diretto (NoAnswer = l'invio parte lo stesso)
  // Un giro. Ritorna Working finche' dura, poi UNA volta Go / Denied / NoAnswer (la radio e' gia' tornata ai dati) e poi Idle.
  Result poll(double now) {
    if (!active_) return Result::Idle;
    if (stage_ == Stage::Probe) {
      if (!probeSent_) { if (c_->probeSend(to_)) { probeSent_ = true; probeAt_ = now; } }
      else if (c_->probeReply(to_)) { c_->probeEnd(); active_ = false; probed_ = true; return Result::Go; }
      const bool lateSend = !probeSent_ && now - probeAt_ >= kProbeWaitS * 2;
      if (lateSend || (probeSent_ && now - probeAt_ >= kProbeWaitS)) {          // nessun ACK: il nodo e' in voce (o non sente): testo a R5 come prima
        c_->probeEnd();
        if (!c_->enter()) { active_ = false; return Result::NoAnswer; }
        asker_.timing(dr::kAskWaitS, dr::kRetryS, dr::kTextTryS);
        asker_.begin(own_, to_, kind_, size_, now);
        stage_ = Stage::Text;
      }
      return Result::Working;
    }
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
    if (r == Result::Working && asker_.restarting() && !left_) { c_->leave(); left_ = true; }       // SI RIAVVIO: la radio torna ai dati e si aspetta il PRONTO del destinatario (a R10)
    if (r != Result::Working) { ready_ = asker_.gotReady(); active_ = false; asker_.reset(); if (!left_) c_->leave(); left_ = false; }
    return r;
  }
  void cancel() { if (active_) { if (stage_ == Stage::Probe) c_->probeEnd(); else { asker_.reset(); c_->leave(); } active_ = false; } }
  const char* reason() const { return reason_; }                // il motivo del NO, se il nodo l'ha detto
  int secsLeft(double now) const { return active_ ? asker_.secsLeft(now) : 0; }
 private:
  enum class Stage : uint8_t { Text, Probe };
  Carrier* c_; dr::Asker asker_; bool active_ = false, direct_ = false, probed_ = false, probeSent_ = false, left_ = false, ready_ = false; Stage stage_ = Stage::Text; double probeAt_ = 0;
  char reason_[12] = "", own_[16] = "", to_[16] = ""; uint8_t kind_ = 0; uint32_t size_ = 0;
};

}  // namespace dd
}  // namespace v3
