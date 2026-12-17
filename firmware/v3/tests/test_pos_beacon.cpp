// Posizione automatica a R10 (src/pos_beacon.h): intervalli, fermo e movimento, blocchi, nodo sentito, uscita in voce, +20 dBm.
#include "../src/pos_beacon.h"
#include "testing.h"

using namespace v3;
using namespace v3::posb;

static Position at(double lat, double lon) { Position p; p.valid = true; p.fromGps = true; p.latE7 = static_cast<int32_t>(lat * 1e7); p.lonE7 = static_cast<int32_t>(lon * 1e7); return p; }
static Inputs ok(double now) { Inputs i; i.now = now; i.nodeHeardAgoS = 30; return i; }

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
  {   // nodo sentito entro 15 minuti
    PosBeacon b; b.onPosition(at(43.8, 11.0), 0);
    Inputs i = ok(1); i.nodeHeardAgoS = -1; CHECK(!b.poll(i).send && b.poll(i).why == Why::NoNode && "mai sentito un nodo: niente");
    i.nodeHeardAgoS = 901; CHECK(!b.poll(i).send && "nodo sentito 901 s fa: troppo vecchio");
    i.nodeHeardAgoS = 899; CHECK(b.poll(i).send && "899 s: si manda"); }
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
  TEST_MAIN_END();
}
