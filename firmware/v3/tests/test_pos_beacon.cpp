// Posizione automatica a R10 (src/pos_beacon.h): intervalli, fermo e movimento, blocchi, nessuna condizione sul nodo sentito (18/12/2026), uscita in voce, +20 dBm.
#include "../src/pos_beacon.h"
#include "testing.h"

using namespace v3;
using namespace v3::posb;

static Position at(double lat, double lon) { Position p; p.valid = true; p.fromGps = true; p.latE7 = static_cast<int32_t>(lat * 1e7); p.lonE7 = static_cast<int32_t>(lon * 1e7); return p; }
static Inputs ok(double now) { Inputs i; i.now = now; return i; }

int main() {
  const double kDeg20m = 20.0 / 111195.0;          // 20 m in gradi di latitudine
  {   // senza posizione non si manda; con la posizione il primo invio parte subito
    PosBeacon b; CHECK(!b.poll(ok(0)).send && b.poll(ok(0)).why == Why::NoPosition && "senza posizione: niente");
    b.onPosition(at(43.8, 11.0), 0);
    const Decision d = b.poll(ok(1)); CHECK(d.send && d.why == Why::Send && !d.excursion && "il primo invio parte appena c'e' la posizione");
    CHECK(d.boost && "il primo invio puo' essere a +20 dBm (nessun invio prima)"); }
  {   // fermo: ogni 10 minuti
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0); b.sent(1);
    for (double t = 60; t <= 600; t += 60) b.onPosition(at(43.8, 11.0), t);
    CHECK(!b.moving() && "fermo");
    CHECK(!b.poll(ok(500)).send && b.poll(ok(500)).why == Why::NotDue && "fermo: dopo 500 s non e' ora");
    CHECK(!b.poll(ok(600.9)).send && "599,9 s dall'ultimo: non ancora");
    CHECK(b.poll(ok(601)).send && b.poll(ok(601)).boost && "dopo 600 s: invio, e a +20 dBm (intervallo oltre 116 s)");
    b.sent(601); CHECK(!b.poll(ok(700)).send && "dopo l'invio gli intervalli ripartono"); }
  {   // in movimento: 20 m E 60 s
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0); b.sent(0);
    b.onPosition(at(43.8 + 5 * kDeg20m, 11.0), 60);                       // 100 m in 60 s: in movimento
    CHECK(b.moving() && "in movimento");
    CHECK(b.poll(ok(60)).send && "60 s e piu' di 20 m: invio");
    CHECK(!b.poll(ok(59)).send && "meno di 60 s: no, anche se si e' mossi");
    b.sent(60); b.onPosition(at(43.8 + 5 * kDeg20m + 0.3 * kDeg20m, 11.0), 125);
    CHECK(!b.poll(ok(125)).send && "60 s passati ma spostamento di 6 m dall'ultimo punto mandato: no");
    b.onPosition(at(43.8 + 7 * kDeg20m, 11.0), 130); CHECK(b.poll(ok(130)).send && "poi oltre 20 m dall'ultimo mandato: si");
    CHECK(!b.poll(ok(130)).boost && "in movimento a 60-70 s dall'ultimo invio: niente +20 dBm (sopra l'1%)"); }
  {   // 60 s regolabile, ma mai sotto 30 s
    PosBeacon b; b.setMovingMinS(10); CHECK(b.movingMinS() == 30.0 && "sotto 30 s non si va");
    b.setMovingMinS(120); CHECK(b.movingMinS() == 120.0 && "regolabile"); }
  {   // 18/12/2026: nessuna condizione sul nodo sentito
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0);
    Inputs i = ok(1); CHECK(b.poll(i).send && b.poll(i).why == Why::Send && "18/12/2026: la posizione a R10 si manda SEMPRE, anche senza aver sentito un nodo (R10 e' piu' sensibile di R5)"); }
  {   // i blocchi: la voce vince; resta in attesa e parte appena si libera, con la posizione di ADESSO
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0);
    Inputs i = ok(5); i.ptt = true; CHECK(b.poll(i).why == Why::Ptt && !b.poll(i).send && "PTT premuto: bloccato");
    i = ok(5); i.voiceRx = true; CHECK(b.poll(i).why == Why::VoiceRx && "voce in ricezione: bloccato");
    i = ok(5); i.nodeAwakeAgoS = 39; CHECK(b.poll(i).why == Why::NodeAwake && "nodo sveglio (RELAYED 39 s fa): bloccato");
    i = ok(5); i.nodeAwakeAgoS = 41; CHECK(b.poll(i).send && "RELAYED di 41 s fa: il nodo dorme, si manda");
    i = ok(5); i.dataSession = true; CHECK(b.poll(i).why == Why::DataSession && "sessione dati: bloccato");
    CHECK(b.poll(ok(500)).send && "tolti i blocchi parte (anche molto dopo), una volta sola e con l'ultima posizione");
    b.sent(500); CHECK(!b.poll(ok(501)).send && "dopo l'invio nessuna coda di invii arretrati"); }
  {   // modo Voce: l'invio e' un'uscita a R10
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0); Inputs i = ok(1); i.voiceMode = true;
    const Decision d = b.poll(i); CHECK(d.send && d.excursion && "in Voce: invio come uscita a R10"); }
  {   // spento
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0); b.setEnabled(false); CHECK(!b.poll(ok(1)).send && b.poll(ok(1)).why == Why::Off && "spento: niente"); }
  {   // posizione non valida ignorata
    PosBeacon b; Position bad; b.onPosition(bad, 0); CHECK(!b.poll(ok(1)).send && "posizione non valida: ignorata"); }
  {   // 20/12/2026 (aggiornato il 21/12): T-Beam senza telefono, all'avvio c'e' solo il locatore fisso e il GPS prende il fix tardi (150 s). Il primo BEACON aspetta 120 s e poi porta il locatore;
      // quando arriva il GPS (km dal centro del locatore) il BEACON successivo e' dovuto dopo 60 s dall'ultimo, senza aspettare i 10 minuti.
    PosBeacon b; Position loc; loc.valid = true; loc.fromGps = false; loc.latE7 = static_cast<int32_t>(43.7292 * 1e7); loc.lonE7 = static_cast<int32_t>(10.9583 * 1e7);
    b.onPosition(loc, 0); CHECK(!b.poll(ok(2)).send && "all'avvio col solo locatore si aspetta il GPS"); CHECK(b.poll(ok(121)).send && "dopo 120 s senza GPS parte il locatore"); b.sent(121);
    b.onPosition(at(43.73167, 10.91835), 150);                                      // fix preso dopo 150 s: 3,5 km dal centro del locatore
    CHECK(!b.poll(ok(150)).send && b.poll(ok(150)).why == Why::NotDue && "sono passati solo 29 s dall'ultimo BEACON: non ancora");
    CHECK(b.poll(ok(182)).send && b.poll(ok(182)).why == Why::Send && "il fix e' lontano dal locatore: dopo 60 s dall'ultimo parte il BEACON con il GPS");
    b.sent(182); CHECK(!b.poll(ok(250)).send && "poi si torna a un BEACON ogni 10 minuti da fermo");
    b.onPosition(at(43.73168, 10.91836), 300);                                      // rumore del GPS (un metro): fermo
    CHECK(!b.poll(ok(340)).send && b.poll(ok(340)).why == Why::NotDue && "il rumore del GPS non basta per un nuovo BEACON");
    CHECK(b.poll(ok(783)).send && "da fermo: ogni 10 minuti dall'ultimo"); }
  {   // 21/12/2026, primo BEACON dopo l'avvio: con il solo locatore di casa si aspettano fino a 120 s una posizione GPS
    Position loc; loc.valid = true; loc.fromGps = false; loc.latE7 = static_cast<int32_t>(43.7292 * 1e7); loc.lonE7 = static_cast<int32_t>(10.9583 * 1e7);
    { PosBeacon b; b.onPosition(loc, 0.5);
      CHECK(!b.poll(ok(1)).send && b.poll(ok(1)).why == Why::WaitGps && "all'avvio con il solo locatore: si aspetta il GPS");
      CHECK(!b.poll(ok(100)).send && b.poll(ok(100)).why == Why::WaitGps && "ancora in attesa a 100 s");
      CHECK(!b.poll(ok(120.4)).send && "120 s dal primo punto (0,5 s) non ancora passati");
      CHECK(b.poll(ok(121)).send && b.poll(ok(121)).why == Why::Send && "dopo 120 s senza GPS parte il locatore: la posizione e' sempre trasmessa"); }
    { PosBeacon b; b.onPosition(loc, 0.5);
      b.onPosition(at(43.80190, 11.10980), 20);                                          // il GPS prende il fix a 20 s
      CHECK(b.poll(ok(20)).send && "arriva il GPS: il primo BEACON parte subito con quello, senza aspettare i 120 s"); }
    { PosBeacon b; b.onPosition(at(43.79, 11.09), 0.5);
      CHECK(b.poll(ok(1)).send && "con una posizione GPS all'avvio (telefono, fix a caldo) nessuna attesa"); }
    { PosBeacon b; b.onPosition(loc, 0.5); b.poll(ok(121)); b.sent(121);                // dopo il primo invio l'attesa non c'e' piu': solo locatore = un BEACON ogni 10 minuti
      CHECK(!b.poll(ok(500)).send && b.poll(ok(500)).why == Why::NotDue && "dopo il primo invio: ciclo normale");
      CHECK(b.poll(ok(722)).send && "ogni 10 minuti anche con il solo locatore (stazione fissa senza GPS)"); }
    { PosBeacon b; CHECK(!b.poll(ok(200)).send && b.poll(ok(200)).why == Why::NoPosition && "nessuna posizione: niente (come prima)"); }
  }
  TEST_MAIN_END();
}
