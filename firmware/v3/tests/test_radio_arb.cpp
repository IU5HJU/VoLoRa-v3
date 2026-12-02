// Prova dell'arbitro della radio fra voce V2 e dati V3 (radio_arb.h).
#include "testing.h"
#include "../src/radio_arb.h"
using namespace v3;
using M = RadioArb::Mode;
#define CHK(c, m) CHECK((c) && m)

int main() {
  RadioArb a;
  CHK(a.mode() == M::Voice && !a.stationMayRun(), "all'avvio la radio e' sulla voce");
  CHK(a.update(1, false, false, false, false) == M::Voice, "a riposo resta sulla voce");
  // un invio dal telefono porta la radio sui dati
  CHK(a.update(2, false, true, false, false) == M::Data && a.stationMayRun() && a.switches() == 1, "un invio V3 porta la radio sul canale dati");
  CHK(a.update(3, false, true, true, false) == M::Data, "durante l'invio resta sui dati");
  // finito l'invio: aspetta 20 s dall'ultima attivita'
  CHK(a.update(4, false, false, false, false) == M::Data, "appena finito resta sui dati");
  CHK(a.update(22.9, false, false, false, false) == M::Data, "19,9 s dopo l'ultima attivita': ancora sui dati");
  CHK(a.update(23.1, false, false, false, false) == M::Voice && a.switches() == 2, "oltre 20 s torna da sola alla voce");
  // la voce occupata non viene interrotta
  CHK(a.update(30, true, true, false, false) == M::Voice, "con la voce in ricezione i dati aspettano");
  CHK(a.update(31, false, true, false, false) == M::Data, "finita la voce i dati partono");
  // la ricezione dati in corso tiene la radio
  CHK(a.update(60, false, false, true, false) == M::Data, "ricezione V3 in corso: resta sui dati");
  CHK(a.update(75, false, false, true, false) == M::Data, "ancora in corso a 75 s");
  CHK(a.update(79, false, false, false, false) == M::Data, "4 s dopo la fine della ricezione: ancora sui dati");
  // PTT con i dati fermi: voce subito
  CHK(a.pttAllowed(false, false) && a.update(80, false, false, false, true) == M::Voice, "PTT a dati fermi: la radio torna subito alla voce");
  // PTT con i dati che lavorano: rifiutato
  a.update(100, false, true, false, false);
  CHK(a.mode() == M::Data && !a.pttAllowed(true, false) && !a.pttAllowed(false, true), "PTT con i dati in corso: non permesso");
  CHK(a.update(101, false, true, false, true) == M::Data, "il PTT non toglie la radio a un invio in corso");
  // voce di menu «Dati V3»
  RadioArb b;
  b.holdData(10);
  CHK(b.update(10.5, false, false, false, false) == M::Data && b.holding(11), "«Dati V3» porta la radio sui dati anche senza lavoro");
  CHK(b.update(100, false, false, false, false) == M::Data, "dopo 90 s e' ancora sui dati (due minuti di ascolto)");
  CHK(b.update(131, false, false, false, false) == M::Voice, "scaduti i due minuti torna alla voce");
  RadioArb c;
  c.holdData(0);
  c.update(1, false, false, false, false);
  CHK(c.update(2, false, false, false, true) == M::Voice && !c.holding(3), "il PTT durante l'ascolto «Dati V3» riporta alla voce e annulla l'attesa");
  RadioArb d;
  d.holdData(0);
  CHK(d.update(1, true, false, false, false) == M::Voice, "voce occupata: l'ascolto dei dati aspetta");
  TEST_MAIN_END();
}
