// Finestra dati di un nodo vista dalla mobile (src/node_window.h): conto dall'annuncio del BEACON da 18 byte, beacon perso, annuncio scaduto, dati sempre aperti.
#include <cstdio>

#include "../src/node_window.h"
#include "testing.h"

using namespace v3::nodewin;

int main() {
  // beacon sentito a t=100 con «finestra fra 20 s» e durata 10 s, cadenza 60 s
  { Tracker t;
    CHECK(t.state(0) == State::Unknown && t.secondsToOpen(0) < 0 && t.mayCall(0) && "senza annuncio non si sa niente: si chiama come oggi");
    t.note(100.0, 20, 10);
    CHECK(t.known(100) && t.state(100) == State::Waiting && std::fabs(t.secondsToOpen(100) - 20.0) < 1e-9 && "20 s all'apertura");
    CHECK(!t.mayCall(100) && !t.mayCall(119.9) && "prima dell'apertura non si chiama");
    CHECK(t.state(120) == State::Open && std::fabs(t.secondsOpenLeft(120) - 10.0) < 1e-9 && t.mayCall(120) && "alle 120 la finestra e' aperta per 10 s");
    CHECK(t.mayCall(126.9) && !t.mayCall(127.1) && "serve il tempo per concludere l'incontro (3 s): oltre i 127 s non si chiama");
    CHECK(t.state(130) == State::Waiting && std::fabs(t.secondsToOpen(130) - 50.0) < 1e-9 && "alle 130 chiusa, prossima fra 50 s");
    CHECK(t.state(180) == State::Open && t.state(189.9) == State::Open && t.state(190) == State::Waiting && "beacon perso: il conto prosegue, finestra ogni 60 s");
    CHECK(t.state(100 + 3 * 60) == State::Waiting && t.state(100 + 3 * 60 + 1) == State::Unknown && "oltre tre cadenze dall'ultimo beacon l'annuncio non vale piu': si torna a chiamare come oggi");
    CHECK(t.mayCall(100 + 3 * 60 + 5) && "annuncio scaduto: HELLO come oggi");
    t.note(300.0, 5, 10);
    CHECK(t.state(305) == State::Open && t.state(320) == State::Waiting && "un nuovo beacon corregge il conto"); }
  // la durata del beacon in aria sposta il punto di partenza (R10: 1,3 s)
  { Tracker t; t.note(100.0, 20, 10, 1.3);
    CHECK(std::fabs(t.secondsToOpen(100) - 18.7) < 1e-9 && "il conto parte dall'inizio del beacon"); }
  // finestra che si apre subito
  { Tracker t; t.note(50.0, 0, 10); CHECK(t.state(50) == State::Open && std::fabs(t.secondsOpenLeft(50) - 10.0) < 1e-9 && "winIn = 0: aperta adesso"); }
  // dati sempre aperti (nodo con la seconda radio)
  { Tracker t; t.note(10.0, v3::mesh::kWinAlwaysOpen, 10);
    CHECK(t.state(10) == State::Open && t.state(100) == State::Open && t.mayCall(100) && t.secondsOpenLeft(100) > 1e6 && "255: sempre aperti");
    CHECK(t.state(10 + 3 * 60 + 1) == State::Unknown && "anche l'annuncio di dati sempre aperti scade senza un nuovo beacon"); }
  // cadenza diversa (impostata dal sysop: 120 s)
  { Tracker t; t.note(0.0, 30, 10, 0.0, 120.0);
    CHECK(t.state(30) == State::Open && t.state(40) == State::Waiting && t.state(150) == State::Open && t.known(360) && !t.known(361) && "cadenza di 120 s, validita' di tre cadenze"); }
  // durata lunga di una sessione (20 s)
  { Tracker t; t.note(0.0, 10, 20); CHECK(t.state(29.9) == State::Open && t.state(30) == State::Waiting && "finestra allungata a 20 s"); }
  // lato nodo: la finestra si apre una cadenza dopo l'avvio, dura 10 s, la cadenza si conta dall'apertura vera
  { Scheduler s; CHECK(!s.enabled() && !s.shouldOpen(100) && "spenta di base");
    s.configure(60.0, 10.0); CHECK(s.enabled() && !s.shouldOpen(0) && !s.shouldOpen(59.9) && s.shouldOpen(60.0) && "la prima finestra una cadenza dopo l'avvio");
    s.open(70.0); CHECK(s.isOpen() && !s.shouldOpen(71) && std::fabs(s.left(75.0) - 5.0) < 1e-9 && !s.shouldClose(79.9) && s.shouldClose(80.0) && "aperta dalle 70: chiude alle 80");
    s.close(); CHECK(!s.isOpen() && !s.shouldOpen(129.9) && s.shouldOpen(130.0) && "la seguente 60 s dopo l'apertura vera (se la voce ha fatto aspettare, e' piu' in la)");
    s.configure(0.0, 10.0); CHECK(!s.enabled() && !s.shouldOpen(1000) && "0 = spenta"); }
  TEST_MAIN_END();
}
