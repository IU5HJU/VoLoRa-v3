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
  static constexpr double kConfirmS = 2.0;                                   // dopo la sveglia: se entro tanti secondi dall'inizio del turno non si sente RELAYED, una ripetizione

  void setVia(VoiceVia v) { via_ = v; }
  VoiceVia via() const { return via_; }
  double holdS() const { return hold_; }

  // Un frame RELAYED sentito: il nodo e' sveglio fino a ora + tenuta. Conferma anche la sveglia in corso.
  void onRelayed(double now) { awakeUntil_ = now + hold_; confirmed_ = true; }
  // BEACON «torno a R10» (a R5): il nodo dorme da adesso. La tenuta annunciata vale per le prossime sveglie.
  void onLeaving(double now, uint8_t holdS) { (void)now; awakeUntil_ = 0.0; if (holdS >= 10) hold_ = holdS; pending_ = false; }
  // BEACON dell'ora con la tenuta (BEACON R5 del nodo ogni 10 minuti): aggiorna solo la tenuta.
  void onHoldAnnounced(uint8_t holdS) { if (holdS >= 10) hold_ = holdS; }

  // PTT premuto: serve la sveglia? Con «Locale» mai.
  WakeDecision onPtt(double now) {
    WakeDecision d; turnStart_ = now; repeats_ = 0; confirmed_ = false; pending_ = false;
    if (via_ == VoiceVia::Local) return d;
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

 private:
  VoiceVia via_ = VoiceVia::Net; double hold_ = kHoldDefaultS, awakeUntil_ = 0.0, turnStart_ = 0.0, jitter_ = 0.0;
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

}  // namespace mobile
}  // namespace v3
