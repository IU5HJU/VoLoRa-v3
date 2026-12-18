// Lato mobile del nodo a due stati (docs/hello-r10-nodo-v3.md §4, §14.3, §17): quando serve svegliare il nodo prima di parlare. La mobile in voce ascolta solo R5, quindi sa che il nodo dorme in due modi:
//   - non sente un frame RELAYED da piu' di una tenuta (40 s, o quella annunciata dal nodo): «Via nodo» sveglia sempre (decisione 7 rivista);
//   - sente il BEACON «torno a R10» (mesh_group.h, mandato a R5 dal nodo allo scadere della tenuta): da ora il nodo dorme e al prossimo PTT serve la sveglia.
// Con «Locale» la mobile non chiama mai il nodo. Dopo la sveglia la conferma e' implicita: sentire un RELAYED nei primi pacchetti; se non arriva, una sola ripetizione a meta' turno (da provare in aria).
// Solo logica, senza radio. Provata sul PC (tests/test_mobile_wake.cpp). STUDIO: NON ancora collegata al PTT di main_mobile.cpp, mai su una scheda.
#pragma once
#include <cstdint>

namespace v3 {
namespace mobile {

enum class VoiceVia : uint8_t { Local = 0, RadioOnly = 1, Net = 2 };       // «Locale / Via nodo solo radio / Via nodo + rete» (di partenza: Via nodo + rete)

struct WakeDecision {
  bool wake = false;                // mandare l'HELLO R10 «voce» prima dello START
  bool tone = false;                // suonare il tono di «pronto» (attesa di circa 1,6 s)
  double delayS = 0.0;              // ritardo previsto sul primo pacchetto
};

class WakeTracker {
 public:
  static constexpr double kHoldDefaultS = 40.0, kEnoughS = 3.0;             // il nodo si considera sveglio se lo sara' ancora per almeno kEnoughS
  static constexpr double kWakeDelayS = 1.6;                                 // HELLO R10 «voce» (1,32 s) + commutazioni, modello non misurato
  static constexpr double kOwnVoiceMaxS = 120.0;                              // la propria voce rinnova la convinzione «nodo sveglio» per al massimo tanto dall'ultima conferma
  static constexpr double kAbsentS = 30.0;                                    // dopo una sveglia senza risposta il nodo si da' per assente per tanto
  static constexpr double kConfirmS = 2.0;                                   // dopo la sveglia: se entro tanti secondi dall'inizio del turno non si sente RELAYED, una ripetizione

  void setVia(VoiceVia v) { via_ = v; }
  VoiceVia via() const { return via_; }
  double holdS() const { return hold_; }

  // Un frame RELAYED sentito: il nodo e' sveglio fino a ora + tenuta. Conferma anche la sveglia in corso.
  void onRelayed(double now) { awakeUntil_ = now + hold_; confirmed_ = true; absentUntil_ = 0.0; confirmedAt_ = now; }
  // Una mia trasmissione di voce mentre il nodo e' sveglio: il nodo rinnova la tenuta ad ogni pacchetto che sente, quindi lo si considera sveglio ancora per una tenuta. Serve con la ripetizione radio spenta, quando non
  // arrivano le copie RELAYED dei pacchetti (c'e' solo il via libera dello START).
  // Ma solo per kOwnVoiceMaxS secondi dall'ultima conferma del nodo (copia RELAYED o via libera): senza conferme la convinzione non si allunga per sempre (il nodo puo' essersi riavviato o essere uscito di portata).
  void onOwnVoice(double now) { if (awakeUntil_ > now && now - confirmedAt_ < kOwnVoiceMaxS) awakeUntil_ = now + hold_; }
  // BEACON «torno a R10» (a R5): il nodo dorme da adesso. La tenuta annunciata vale per le prossime sveglie.
  void onLeaving(double now, uint8_t holdS) { (void)now; awakeUntil_ = 0.0; if (holdS >= 10) hold_ = holdS; pending_ = false; }
  // La sveglia e' stata ripetuta senza che il nodo rispondesse: per un po' si da' per assente (niente attese di 3 s a ogni PTT); un RELAYED o un BEACON del nodo lo riporta fra i presenti.
  void onWakeFailed(double now) { absentUntil_ = now + kAbsentS; awakeUntil_ = 0.0; }
  bool absent(double now) const { return now < absentUntil_; }
  // BEACON dell'ora con la tenuta (BEACON R5 del nodo ogni 10 minuti): aggiorna solo la tenuta.
  void onHoldAnnounced(uint8_t holdS) { if (holdS >= 10) hold_ = holdS; }

  // PTT premuto: serve la sveglia? Con «Locale» mai.
  WakeDecision onPtt(double now) {
    WakeDecision d; turnStart_ = now; repeats_ = 0; confirmed_ = false; pending_ = false;
    if (via_ == VoiceVia::Local || now < absentUntil_) return d;                 // «Locale», oppure il nodo non ha risposto da poco: niente sveglia
    if (awakeUntil_ - now >= kEnoughS) { confirmed_ = true; return d; }       // il nodo e' sveglio ancora a lungo: si parla subito
    d.wake = true; d.tone = true; d.delayS = kWakeDelayS;
    pending_ = true; wakes_++;
    return d;
  }
  // Scarto casuale (secondi, 0-1,5) da aggiungere all'attesa prima della ripetizione: due mobili che svegliano insieme non devono ripetere insieme (si scoprono nel simulatore, tests/test_rest_sim.cpp).
  void setRepeatJitterS(double s) { jitter_ = s < 0 ? 0 : s > 1.5 ? 1.5 : s; }
  // A meta' turno (chiamare ogni tanto durante la voce): la sveglia non e' stata confermata? Una sola ripetizione.
  bool shouldRepeatWake(double now) {
    if (!pending_ || confirmed_ || repeats_ >= 1 || now - turnStart_ < kConfirmS + jitter_) return false;
    repeats_++; wakes_++; return true;
  }
  bool awake(double now) const { return awakeUntil_ - now >= kEnoughS; }
  uint32_t wakes() const { return wakes_; }
  // Secondi dall'ultima copia RELAYED (o via libera) sentita; < 0 = mai. Serve alla posizione automatica in voce: con il nodo sveglio (a R5) non si esce a R10 (docs/posizione-r10-v3.md §4).
  double relayedAgoS(double now) const { return confirmedAt_ < -1e8 ? -1.0 : now - confirmedAt_; }

 private:
  VoiceVia via_ = VoiceVia::Net; double hold_ = kHoldDefaultS, awakeUntil_ = 0.0, turnStart_ = 0.0, jitter_ = 0.0, absentUntil_ = 0.0, confirmedAt_ = -1e9;
  bool confirmed_ = false, pending_ = false; int repeats_ = 0; uint32_t wakes_ = 0;
};

// La sequenza al PTT (docs/hello-r10-nodo-v3.md §4): chi comanda la radio chiama step() a ogni giro mentre il PTT e' premuto da abbastanza. SendWake: mandare l'HELLO R10 «voce» (la chiamata blocca per la sua
// durata) e poi chiamare wakeSent(); StartTurn: ora si puo' aprire il turno in voce a R5. Con «Locale» o con il nodo sveglio si va subito a StartTurn.
class WakeSequencer {
 public:
  enum class Act : uint8_t { Wait, SendWake, StartTurn };
  static constexpr double kSettleS = 0.3;                      // dopo l'HELLO il nodo cambia gradino (circa 0,15 s) e si mette in ascolto: un margine prima dello START
  Act step(double now, WakeTracker& t) {
    switch (st_) {
      case St::Idle: { const WakeDecision d = t.onPtt(now); if (!d.wake) return Act::StartTurn; st_ = St::Sending; return Act::SendWake; }
      case St::Sending: return Act::Wait;                      // si aspetta wakeSent()
      case St::Settling: if (now >= readyAt_) { st_ = St::Idle; return Act::StartTurn; } return Act::Wait;
    }
    return Act::Wait;
  }
  void wakeSent(double now, double settleS = kSettleS) { st_ = St::Settling; readyAt_ = now + settleS; }       // settleS = 0 se l'assestamento e' gia' passato (i bip della sveglia lo coprono)
  void cancel() { st_ = St::Idle; }                            // PTT rilasciato prima dello START
  bool active() const { return st_ != St::Idle; }
 private:
  enum class St : uint8_t { Idle, Sending, Settling } st_ = St::Idle; double readyAt_ = 0.0;
};

// Il «via libera» del nodo (docs/talk-permit-dmr-v3.md, O2), SOLO durante la sveglia: dopo l'HELLO R10 la mobile manda lo START-only a R5 (e' il pacchetto 0 del turno) e ascolta al massimo kWaitS: se
// sente la copia RELAYED del proprio START il nodo l'ha ricevuta (via libera: l'ultimo bip, poi si parla); altrimenti ripete la sveglia (al massimo kMaxTries volte in tutto) e poi dice «nodo assente».
// Nelle trasmissioni normali a R5 non si usa.
class PermitProbe {
 public:
  enum class Ev : uint8_t { None, Granted, Retry, Failed };
  static constexpr double kWaitS = 0.30;                       // ascolto dopo lo START-only: ritardo del nodo (0-0,12 s) + due frame da 0,03 s + margine
  static constexpr int kMaxTries = 2;                          // sveglie in tutto per ogni PTT
  void reset() { waiting_ = false; granted_ = false; tries_ = 0; }
  void startAttempt(double now) { waiting_ = true; granted_ = false; since_ = now; tries_++; }
  bool waiting() const { return waiting_; }
  int tries() const { return tries_; }
  void onOwnStartRelayed() { if (waiting_) granted_ = true; }  // chiamata quando si sente la copia RELAYED con il proprio nominativo (pacchetto 0)
  Ev poll(double now) {
    if (!waiting_) return Ev::None;
    if (granted_) { waiting_ = false; return Ev::Granted; }
    if (now - since_ < kWaitS) return Ev::None;
    waiting_ = false;
    return tries_ < kMaxTries ? Ev::Retry : Ev::Failed;
  }
 private:
  bool waiting_ = false, granted_ = false; int tries_ = 0; double since_ = 0.0;
};

}  // namespace mobile
}  // namespace v3
