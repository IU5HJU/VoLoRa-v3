// Prove dell'orologio UTC (src/clock.h): sorgente con l'incertezza minore, deriva, guardia 5 sigma.
#include <cstdio>

#include "../src/clock.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
  UtcClock c;
  CHECK(!c.valid() && c.source() == ClockSource::None && c.utcMs(1000) == 0 && c.sigmaMs(1000) == 0xFFFFFFFFu, "senza ora: non valido");
  CHECK(!c.set(1000, ClockSource::None, 100, 0) && !c.set(1000, ClockSource::Phone, 0, 0), "sorgente nulla o incertezza zero: rifiutata");
  CHECK(c.set(1795000000000ull, ClockSource::Phone, 100, 5000), "prima ora del telefono adottata");
  CHECK(c.utcMs(5000) == 1795000000000ull && c.utcMs(8000) == 1795000003000ull, "l'ora avanza con i millisecondi della scheda");
  CHECK(c.sigmaMs(5000) == 100 && c.sigmaMs(5000 + 1000000) == 120, "l'incertezza cresce di 20 ppm: dopo 1000 s sono 100 + 20 ms");
  CHECK(c.guardMs(5000) == 500, "guardia = 5 sigma (500 ms con 100 ms)");
  CHECK(c.set(1795000010000ull, ClockSource::PhoneGps, 50, 15000), "ora GPS del telefono (50 ms): piu' precisa, adottata");
  CHECK(c.source() == ClockSource::PhoneGps && c.sigmaMs(15000) == 50 && c.guardMs(15000) == 250, "sorgente GPS del telefono, guardia 250 ms");
  CHECK(!c.set(1795000011000ull, ClockSource::Phone, 100, 16000), "ora di sistema (100 ms) subito dopo: meno precisa, rifiutata");
  CHECK(c.source() == ClockSource::PhoneGps, "resta la sorgente GPS");
  // la sorgente vecchia cresce e cede il posto a una piu' recente anche se dichiarava la stessa incertezza
  const uint32_t later = 15000 + 3600000;   // un'ora dopo: 50 + 72 = 122 ms
  CHECK(c.sigmaMs(later) == 122, "dopo un'ora l'incertezza della sorgente GPS e' 122 ms");
  CHECK(c.set(1795003610000ull, ClockSource::Phone, 100, later), "dopo un'ora l'ora del telefono (100 ms) e' piu' precisa: adottata");
  CHECK(c.source() == ClockSource::Phone && c.sigmaMs(later) == 100, "la sorgente adesso e' il telefono");
  // GPS di bordo: ora NMEA senza PPS 300 ms: non batte il telefono a 100 ms
  CHECK(!c.set(1795003611000ull, ClockSource::BoardGps, kClockSigmaBoardGpsMs, later + 1000), "GPS di bordo a 300 ms: non batte il telefono a 100 ms");
  CHECK(c.set(1795003612000ull, ClockSource::BoardGps, 5, later + 2000), "GPS di bordo con PPS (5 ms): adottato");
  CHECK(c.guardMs(later + 2000) == 25 && c.sigmaMs(later + 2000) == 5, "guardia 25 ms con 5 ms di incertezza");
  UtcClock d;
  d.set(1000, ClockSource::BoardGps, 1, 0);
  CHECK(d.guardMs(0) == 20, "la guardia non scende sotto 20 ms");
  // tolleranza al giro di millis() (49 giorni)
  UtcClock w;
  w.set(5000000ull, ClockSource::Phone, 100, 0xFFFFFF00u);
  CHECK(w.utcMs(0x00000100u) == 5000000ull + 512, "giro del contatore a 32 bit: l'ora continua ad avanzare");
  CHECK(UtcClock::nextBoundaryMs(12345, 1000) == 13000 && UtcClock::nextBoundaryMs(13000, 1000) == 14000, "inizio del prossimo turno");
  std::printf("firmware/v3 orologio: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
