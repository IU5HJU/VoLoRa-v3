// Ritorno automatico alla voce (src/mode_handoff.h) e richiesta di dati dal telefono in modo Voce (ponte: ERR_ASKING, ERR_ASK_NO, ERR_ASK_TIMEOUT).
#include "../src/mode_handoff.h"
#include "testing.h"

using namespace v3::handoff;

int main() {
  AutoReturn a;
  CHECK(!a.armed() && !a.due(10000000, false) && a.secsLeft(0) == 0);            // non armato (modo Dati scelto a mano): mai
  a.arm(true, 1000);
  CHECK(a.armed() && !a.due(1000, false) && a.secsLeft(1000) == 300);
  CHECK(!a.due(1000 + 299999, false) && a.due(1000 + 300000, false));            // dopo 5 minuti fermi
  CHECK(a.secsLeft(1000 + 100000) == 200);
  // l'attivita' fa ripartire il tempo
  CHECK(!a.due(200000, true));
  CHECK(!a.due(200000 + 299999, false) && a.due(200000 + 300000, false));
  // giro del contatore a 32 bit
  AutoReturn w; w.arm(true, 0xFFFFFF00u);
  CHECK(!w.due(0xFFFFFF00u + 1000, false) && w.due(0xFFFFFF00u + 300000, false));
  // disarmato: mai
  a.arm(false, 0); CHECK(!a.due(9000000, false));
  TEST_MAIN_END();
}
