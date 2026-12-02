// Una radio sola per la voce V2 e per i dati V3 (decisione del 03/12/2026: «voce V2 di base, dati a comando»).
// La scheda ascolta e parla in V2 (canale della voce) finche' i dati V3 non servono: un invio dal telefono, l'avvio di un gruppo di ripetitori, i testi, o la voce di menu «Dati V3» che tiene
// la radio sul canale dati per ricevere. Finita l'attivita' la radio torna da sola alla voce. La voce ha la precedenza: a dati fermi un PTT riporta subito la radio sulla voce; mentre i dati
// lavorano il PTT e' rifiutato («DATI V3 IN CORSO»). Logica pura: la riconfigurazione vera della radio sta in voice_v2.h. STUDIO: mai eseguito su una scheda.
#pragma once
#include <cstdint>

namespace v3 {

class RadioArb {
 public:
  enum class Mode { Voice, Data };
  static constexpr double kDataHoldS = 20.0;     // dopo l'ultima attivita' dati la radio torna alla voce
  static constexpr double kMenuHoldS = 120.0;    // «Dati V3» dal menu: ascolto del canale dati per due minuti

  Mode mode() const { return mode_; }
  uint32_t switches() const { return switches_; }
  // La voce di menu «Dati V3»: tiene (o porta) la radio sul canale dati per `s` secondi, anche senza lavoro in corso.
  void holdData(double now, double s = kMenuHoldS) { holdUntil_ = now + s; }
  void release() { holdUntil_ = 0; }
  bool holding(double now) const { return now < holdUntil_; }
  // Da chiamare a ogni giro. voiceBusy: il nodo voce non e' a riposo (ricezione, trasmissione, registrazione, riproduzione); dataWanted: la Station vuole la radio (invio, avvio, beacon, testi);
  // dataBusy: la Station sta usando il canale ora (trasmette o riceve); pttPressed: il PTT e' stato appena premuto. Ritorna il modo da usare ora (se cambia, il chiamante riconfigura la radio).
  Mode update(double now, bool voiceBusy, bool dataWanted, bool dataBusy, bool pttPressed) {
    if (mode_ == Mode::Voice) {
      if ((dataWanted || now < holdUntil_) && !voiceBusy) { mode_ = Mode::Data; lastAct_ = now; switches_++; }
    } else {
      if (dataWanted || dataBusy) lastAct_ = now;
      if (pttPressed && !dataWanted && !dataBusy) { holdUntil_ = 0; mode_ = Mode::Voice; switches_++; }
      else if (!dataWanted && !dataBusy && now >= holdUntil_ && now - lastAct_ >= kDataHoldS) { mode_ = Mode::Voice; switches_++; }
    }
    return mode_;
  }
  // Il PTT va alla voce solo se la radio e' sulla voce o se i dati sono fermi (in quel caso update() la riporta alla voce al giro dopo).
  bool pttAllowed(bool dataWanted, bool dataBusy) const { return mode_ == Mode::Voice || (!dataWanted && !dataBusy); }
  // La Station puo' lavorare solo con la radio sul canale dati.
  bool stationMayRun() const { return mode_ == Mode::Data; }

 private:
  Mode mode_ = Mode::Voice;
  double holdUntil_ = 0, lastAct_ = 0;
  uint32_t switches_ = 0;
};

}  // namespace v3
