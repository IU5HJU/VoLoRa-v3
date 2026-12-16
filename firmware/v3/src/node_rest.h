// Il nodo a due stati (docs/hello-r10-nodo-v3.md §3 e §15.5): a RIPOSO ascolta a R10 (incontro e dati); un HELLO R10 «voce» (opzione 12, senza ACK) lo SVEGLIA e passa a R5 come ripetitore della voce;
// finita la voce, scaduta la TENUTA (40 s di base, regolabile dalla pagina) il nodo manda un BEACON a R5 («torno a R10: al prossimo PTT serve la sveglia», le mobili in voce ascoltano solo R5), poi torna a R10 e manda il BEACON «sono a R10» per le mobili in Dati. I dati stanno a R10 (stato DATI, la radio non cambia). La voce vince
// sui dati: se arriva una sveglia durante una sessione dati, il nodo manda l'ABORT «interrotto per voce, riprova fra N s» e passa a R5. Una sveglia senza voce (chiamata a vuoto) rientra dopo pochi secondi.
// A RIPOSO esce a R5 per un attimo solo quando e' da mandare il BEACON dell'ora (timeBeaconDue, chiamata da chi sa quando: il ripetitore tiene il suo orologio) e torna a R10 appena spedito o dopo 1 s.
// Solo logica, senza radio: parla con l'esterno attraverso `Sink`. Provata sul PC (tests/test_node_rest.cpp). STUDIO: NON ancora collegata a NodeRadio/main_nodo.cpp, mai su una scheda.
#pragma once
#include <cstdint>
#include <cstdio>

namespace v3 {
namespace node {

struct RestSink {
  virtual ~RestSink() = default;
  virtual void setRung(int rung) = 0;                              // 10 = R10 (riposo e dati), 5 = R5 (voce)
  virtual void sendAbortVoice(uint8_t retryS) = 0;                 // ABORT «interrotto per voce» (motivo 6) con la riprova, alla sessione dati aperta
  virtual void sendBeaconLeaving() = 0;                            // BEACON a R5 PRIMA di lasciare R5 (scaduta la tenuta): «torno a R10, al prossimo PTT serve la sveglia». Le mobili in voce ascoltano solo R5
  virtual void sendBeaconRest() = 0;                               // BEACON «sono a R10, chiamami con HELLO R10» a R10, dopo il rientro (per le mobili in Dati, che ascoltano R10)
  virtual void sendBeaconTime(uint8_t holdS) = 0;                  // BEACON dell'ora a R5 (ogni 10 minuti) con la tenuta annunciata
  virtual void log(const char* line) = 0;                          // righe di misura M1-M6 (docs/hello-r10-nodo-v3.md §15.4)
};

class RestMachine {
 public:
  enum State : uint8_t { REST = 0, VOICE = 1, DATA = 2 };
  static constexpr double kHoldDefaultS = 40.0, kHoldMinS = 10.0, kHoldMaxS = 120.0;
  static constexpr double kCallTimeoutS = 6.0;                     // sveglia senza uno START entro tanti secondi: chiamata a vuoto
  static constexpr double kBeaconExcursionMaxS = 1.0;                // al massimo tanto a R5 per il BEACON dell'ora
  static constexpr double kAbortMarginS = 5.0;                     // la riprova dopo un ABORT per voce: tenuta + margine

  explicit RestMachine(RestSink* s) : sink_(s) { sink_->setRung(10); }

  void setHoldS(double s) { hold_ = s < kHoldMinS ? kHoldMinS : s > kHoldMaxS ? kHoldMaxS : s; }
  double holdS() const { return hold_; }
  State state() const { return st_; }
  bool awake() const { return st_ == VOICE; }                      // «nodo sveglio»: i frame ripetuti portano il flag RELAYED
  double awakeUntil() const { return st_ == VOICE ? until_ : 0.0; }
  uint32_t wakes() const { return wakes_; }
  uint32_t emptyCalls() const { return empty_; }
  uint32_t abortsForVoice() const { return aborts_; }

  // Un HELLO R10 «voce» sentito (a RIPOSO o in DATI). In VOICE rinnova la tenuta (la mobile non ha sentito RELAYED e richiama).
  void onWake(double now) {
    wakes_++;
    if (st_ == VOICE) { until_ = now + hold_; line("[nodo] SVEGLIA: gia' sveglio, tenuta rinnovata (%.0f s)", hold_); return; }
    if (st_ == DATA && sessionOpen_) { aborts_++; sink_->sendAbortVoice(retryByte()); line("[nodo] SVEGLIA durante una sessione dati: ABORT per voce, riprova %.0f s", hold_ + kAbortMarginS); }
    sessionOpen_ = false;
    enterVoice(now);
    callPending_ = true; callDeadline_ = now + kCallTimeoutS;
    line("[nodo] SVEGLIA: passo a R5 (tenuta %.0f s)", hold_);
  }
  // Un frame di voce sentito o ripetuto a R5: rinnova la tenuta e chiude l'attesa della chiamata.
  void onVoiceFrame(double now) {
    if (st_ != VOICE) return;
    callPending_ = false; until_ = now + hold_; lastVoice_ = now;
  }
  // Un HELLO R10 «dati» (non voce) sentito a RIPOSO: si entra in DATI; la radio resta a R10. In VOICE la radio e' a R5 e non lo sente.
  void onDataHello(double now) { if (st_ == REST) { st_ = DATA; sessionOpen_ = true; since_ = now; } else if (st_ == DATA) sessionOpen_ = true; }
  // La sessione dati e' finita (consegnata, fallita o chiusa): si torna a RIPOSO, sempre a R10.
  void onDataDone(double now) { if (st_ == DATA) { st_ = REST; sessionOpen_ = false; since_ = now; } }

  void tick(double now) {
    if (!started_) { started_ = true; since_ = now; }
    if (excursion_ && now >= excursionUntil_) { excursion_ = false; sink_->setRung(10); line("[radio] ritorno a R10 dopo il BEACON dell'ora (%.1f s)", kBeaconExcursionMaxS); }
    if (st_ == VOICE) {
      if (callPending_ && now >= callDeadline_) { empty_++; line("[nodo] chiamata a vuoto: nessuno START in %.0f s, torno a R10", kCallTimeoutS); leaveVoice(now, false); return; }
      if (!callPending_ && now >= until_) { line("[nodo] tenuta finita (%.0f s dall'ultimo pacchetto): torno a R10", hold_); leaveVoice(now, true); }
      return;
    }
  }
  // Il BEACON dell'ora e' da mandare: a riposo si esce a R5 (la radio lo spedisce da sola in voce) e si torna a R10 con timeBeaconSent o dopo kBeaconExcursionMaxS.
  void timeBeaconDue(double now) {
    if (st_ != REST || excursion_) return;
    excursion_ = true; excursionUntil_ = now + kBeaconExcursionMaxS;
    sink_->setRung(5); sink_->sendBeaconTime(static_cast<uint8_t>(hold_));
  }
  // Dopo un avvio o un riavvio (anche per un cambio di impostazioni dalla pagina): le mobili possono credere che il nodo sia ancora sveglio, perche' la tenuta dura 40 s e la loro stessa voce la rinnova.
  // Il BEACON «torno a R10» a R5 le avvisa che il nodo dorme e che al prossimo PTT serve la sveglia. Solo a riposo.
  void announceBoot(double now) {
    (void)now;
    if (st_ != REST || excursion_) return;
    sink_->setRung(5); sink_->sendBeaconLeaving(); sink_->setRung(10);
    line("[nodo] avvio: BEACON «torno a R10» a R5 per le mobili che credono il nodo ancora sveglio%s", "");
  }
  void timeBeaconSent(double now) { if (excursion_) excursionUntil_ = now; }
  bool inExcursion() const { return excursion_; }

 private:
  void enterVoice(double now) { st_ = VOICE; excursion_ = false; until_ = now + hold_; sink_->setRung(5); }
  void leaveVoice(double now, bool announce) {
    st_ = REST; callPending_ = false; since_ = now;
    if (announce) sink_->sendBeaconLeaving();                      // ancora a R5: lo sentono le mobili in voce, che da ora al prossimo PTT devono svegliare il nodo
    sink_->setRung(10);
    if (announce) sink_->sendBeaconRest();                         // a R10: le mobili in Dati in attesa anticipano l'HELLO (windowHurried)
  }
  uint8_t retryByte() const { const double r = hold_ + kAbortMarginS; return static_cast<uint8_t>(r > 254.0 ? 255 : (r < 1.0 ? 1 : static_cast<int>(r + 0.999))); }
  template <typename A> void line(const char* fmt, A a) { char b[96]; std::snprintf(b, sizeof b, fmt, a); sink_->log(b); }
  RestSink* sink_; State st_ = REST; double hold_ = kHoldDefaultS, until_ = 0, callDeadline_ = 0, since_ = 0, lastVoice_ = 0, excursionUntil_ = 0;
  bool callPending_ = false, sessionOpen_ = false, started_ = false, excursion_ = false; uint32_t wakes_ = 0, empty_ = 0, aborts_ = 0;
};

}  // namespace node
}  // namespace v3
