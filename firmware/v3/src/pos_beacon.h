// Posizione GPS AUTOMATICA della mobile a R10 (decisioni dell'autore del 16-17/12/2026, docs/posizione-r10-v3.md §1-§5): nominativo e posizione in un BEACON di posizione (15 byte, 1,155 s a R10, nessun ACK).
// Qui c'e' SOLO la decisione «mando adesso?»: il quando, i blocchi e la potenza. Nessuna radio e nessun orologio (il chiamante passa l'ora): si prova sul PC (tests/test_pos_beacon.cpp).
// Il frame lo costruisce mesh::encBeaconPosition (mesh_group.h), non un oggetto che esiste solo durante un invio (lezione del 17/12/2026, CLAUDE.md).
//
// REGOLE (tutte approvate dall'autore):
//  1. FERMO: ogni 10 minuti. IN MOVIMENTO: spostamento >= 20 m E almeno 60 s dall'ultimo invio (i 60 s sono regolabili).
//  2. «Fermo» = in 60 s lo spostamento e' sotto i 20 m (rumore del GPS).
//  3. Solo se si e' sentito un nodo negli ultimi 15 minuti (BEACON, copia RELAYED, ACK di una sonda): senza nodo in ascolto si spreca aria.
//  4. La voce vince: niente invio con il PTT premuto, voce in ricezione, nodo «sveglio» (RELAYED negli ultimi 40 s) o sessione dati in corso. Bloccato = resta in attesa e parte appena possibile
//     (sempre l'ULTIMA posizione, mai una coda).
//  5. In modo Voce l'invio e' una breve USCITA a R10 (~1,5 s): `excursion` lo dice al chiamante, che deve tornare a R5.
//  7. PRIMO BEACON DOPO L'AVVIO (21/12/2026, richiesta dell'autore): se la posizione e' solo il locatore fisso (di casa), si aspetta fino a kFirstWaitS secondi una posizione GPS (di bordo o del telefono);
//     se arriva, il primo BEACON parte subito con quella; se no, dopo kFirstWaitS parte con il locatore (la posizione e' sempre trasmessa). Senza questo, dopo un riavvio lontano da casa la mappa
//     disegnava una traccia fino al locatore di casa e tornava. Vale solo per il primo invio: poi il ciclo e' quello di sempre.
//  6. +20 dBm solo con l'intervallo dall'ultimo invio >= 116 s (1% di 1,155 s): `boost` lo dice; di base la potenza resta quella normale.
// STUDIO: provato sul PC, mai su schede.
#pragma once
#include <cstdint>

#include "position.h"

namespace v3 {
namespace posb {

constexpr double kStillEveryS = 600.0;     // fermo: un invio ogni 10 minuti
constexpr double kMoveM = 20.0;            // spostamento minimo, e soglia del «fermo»
constexpr double kMovingMinS = 60.0;       // in movimento: almeno cosi' tanto dall'ultimo invio (regolabile)
constexpr double kStillWindowS = 60.0;     // finestra in cui si misura lo spostamento per dire «fermo»
constexpr double kNodeAwakeS = 40.0;       // tenuta del nodo: RELAYED visto da meno di cosi' = nodo sveglio a R5
constexpr double kFirstWaitS = 120.0;      // primo BEACON dopo l'avvio: attesa massima di una posizione GPS quando c'e' solo il locatore
constexpr double kBoostMinS = 116.0;       // intervallo minimo per restare sotto l'1% di tempo d'aria a +20 dBm (15 B a R10 = 1,155 s)

enum class Why : uint8_t { Send, NoPosition, NotDue, Ptt, VoiceRx, NodeAwake, DataSession, Off, WaitGps };

struct Inputs {
  double now = 0;               // secondi (qualunque origine monotona)
  bool voiceMode = false;       // la mobile e' in modo Voce (l'invio e' un'uscita a R10)
  bool ptt = false;             // PTT premuto
  bool voiceRx = false;         // sta ricevendo voce
  bool dataSession = false;     // sessione dati o dialogo con il nodo in corso
  double nodeAwakeAgoS = -1;    // secondi dall'ultima copia RELAYED; < 0 = mai
};

struct Decision {
  bool send = false;
  bool excursion = false;       // uscita a R10 (modo Voce): poi si torna a R5
  bool boost = false;           // l'intervallo permette +20 dBm
  Why why = Why::NotDue;
};

class PosBeacon {
 public:
  void setEnabled(bool on) { enabled_ = on; }
  bool enabled() const { return enabled_; }
  void setMovingMinS(double s) { movingMinS_ = s < 30.0 ? 30.0 : s; }          // sotto 30 s non si va: 4 mobili in movimento riempirebbero R10
  double movingMinS() const { return movingMinS_; }
  // Una posizione nuova (dal GPS del telefono, dalla scheda o fissa). Serve per dire «fermo» o «in movimento».
  void onPosition(const Position& p, double now) {
    if (!p.valid) return;
    cur_ = p; haveCur_ = true;
    if (!haveFirst_) { haveFirst_ = true; firstAt_ = now; }
    if (!haveRef_) { ref_ = p; refAt_ = now; haveRef_ = true; return; }
    if (now - refAt_ >= kStillWindowS) {
      moving_ = distanceKm(ref_, p) * 1000.0 >= kMoveM;
      ref_ = p; refAt_ = now;
    }
  }
  bool moving() const { return moving_; }                                 // solo informativo (display, log): la decisione usa lo spostamento dall'ultimo punto mandato
  // Il chiamante ha trasmesso il BEACON di posizione: da qui ripartono gli intervalli.
  void sent(double now) { lastAt_ = now; lastPos_ = cur_; haveSent_ = true; ++sentCount_; }
  // L'ultima volta che si e' tentato senza riuscire (canale occupato): si riprova al giro dopo, gli intervalli non ripartono.
  uint32_t sentCount() const { return sentCount_; }
  double lastSentAt() const { return haveSent_ ? lastAt_ : -1.0; }

  Decision poll(const Inputs& in) const {
    Decision d;
    if (!enabled_) { d.why = Why::Off; return d; }
    if (!haveCur_) { d.why = Why::NoPosition; return d; }
    if (!haveSent_ && !cur_.fromGps && in.now - firstAt_ < kFirstWaitS) { d.why = Why::WaitGps; return d; }      // primo invio: solo il locatore di casa, si aspetta il GPS
    if (!due(in.now)) { d.why = Why::NotDue; return d; }
    if (in.ptt) { d.why = Why::Ptt; return d; }
    if (in.voiceRx) { d.why = Why::VoiceRx; return d; }
    if (in.nodeAwakeAgoS >= 0 && in.nodeAwakeAgoS < kNodeAwakeS) { d.why = Why::NodeAwake; return d; }
    if (in.dataSession) { d.why = Why::DataSession; return d; }
    d.send = true; d.why = Why::Send; d.excursion = in.voiceMode;
    d.boost = !haveSent_ || in.now - lastAt_ >= kBoostMinS;
    return d;
  }
  static const char* text(Why w) {
    switch (w) {
      case Why::Send: return "invio";
      case Why::NoPosition: return "nessuna posizione";
      case Why::NotDue: return "non e' ancora ora";
      case Why::Ptt: return "PTT premuto";
      case Why::VoiceRx: return "sto ricevendo voce";
      case Why::NodeAwake: return "il nodo e' sveglio (voce in corso)";
      case Why::DataSession: return "sessione dati in corso";
      case Why::WaitGps: return "aspetto una posizione GPS (al massimo 2 minuti dall'avvio, poi parte il locatore)";
      default: return "spento";
    }
  }

 private:
  bool due(double now) const {
    if (!haveSent_) return true;                                          // il primo invio parte appena le condizioni lo permettono
    const double el = now - lastAt_;
    if (el >= kStillEveryS) return true;                                  // fermo (o lentissimo): il battito dei 10 minuti
    return el >= movingMinS_ && distanceKm(lastPos_, cur_) * 1000.0 >= kMoveM;      // in movimento: 20 m dall'ultimo punto mandato E 60 s
  }
  bool enabled_ = true, haveCur_ = false, haveRef_ = false, haveSent_ = false, moving_ = false, haveFirst_ = false;
  double firstAt_ = 0;
  Position cur_, ref_, lastPos_;
  double refAt_ = 0, lastAt_ = 0, movingMinS_ = kMovingMinS;
  uint32_t sentCount_ = 0;
};

}  // namespace posb
}  // namespace v3
