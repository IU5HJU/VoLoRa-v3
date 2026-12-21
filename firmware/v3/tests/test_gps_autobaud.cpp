// Ricerca della velocita' del GPS (src/gps_autobaud.h)
#include <cstdio>

#include "../src/gps_autobaud.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)

int main() {
  using v3::GpsAutoBaud;
  {   // frasi valide a 9600: non si cambia mai
    GpsAutoBaud a; a.start(0);
    CHECK(a.current() == 9600 && a.poll(1000, 200, 3) == 0 && a.found() && a.poll(60000, 9999, 50) == 0);
  }
  {   // nessun carattere: non e' la velocita', non si cambia
    GpsAutoBaud a; a.start(0);
    CHECK(a.poll(13000, 0, 0) == 0 && a.poll(60000, 0, 0) == 0 && a.current() == 9600 && a.tried() == 1);
  }
  {   // caratteri senza frasi valide: dopo 12 s si prova 38400, poi 115200 ... e ci si ferma quando arriva una frase
    GpsAutoBaud a; a.start(0);
    CHECK(a.poll(5000, 100, 0) == 0);
    CHECK(a.poll(12000, 300, 0) == 38400 && a.current() == 38400);
    CHECK(a.poll(20000, 450, 0) == 0);
    CHECK(a.poll(24000, 600, 0) == 115200);
    CHECK(a.poll(36000, 900, 4) == 0 && a.found() && a.current() == 115200);
    CHECK(a.poll(90000, 5000, 80) == 0 && a.current() == 115200);
  }
  {   // giro completo senza trovare niente: torna a 9600 e riparte
    GpsAutoBaud a; a.start(0); uint32_t t = 0, c = 0, last = 0;
    for (int i = 0; i < 5; i++) { t += 12000; c += 100; last = a.poll(t, c, 0); }
    CHECK(last == 9600 && a.current() == 9600 && a.tried() == 6 && !a.found());
  }
  std::printf("gps_autobaud: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
