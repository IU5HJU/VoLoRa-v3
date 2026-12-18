// La posizione del nodo scritta a mano (src/position_text.h): locatore o coordinate decimali.
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/position_text.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)
using namespace v3;
using namespace v3::postext;

static bool gps(const char* t, double la, double lo, const char* canon = nullptr) {
  Result r; const char* e = nullptr;
  if (!parse(t, &r, &e) || r.kind != Kind::Gps || r.block[0] != 1) { std::printf("  non accettato: \"%s\" (%s)\n", t, e ? e : ""); return false; }
  Position p; if (!positionFromBlock(r.block, p) || !p.valid) return false;
  if (std::fabs(p.latE7 / 1e7 - la) > 3e-5 || std::fabs(p.lonE7 / 1e7 - lo) > 3e-5) { std::printf("  fuori posto: \"%s\" -> %.6f %.6f\n", t, p.latE7 / 1e7, p.lonE7 / 1e7); return false; }
  if (canon && std::strcmp(r.canon, canon) != 0) { std::printf("  canonica: \"%s\" invece di \"%s\"\n", r.canon, canon); return false; }
  return true;
}
static bool rifiutata(const char* t, const char* parte = nullptr) { Result r; const char* e = nullptr; const bool ok = parse(t, &r, &e); return !ok && e && (!parte || std::strstr(e, parte)); }

int main() {
  {   // locatore
    Result r; CHECK(parse("jn53KT", &r) && r.kind == Kind::Locator && std::strcmp(r.canon, "JN53kt") == 0 && r.block[0] == 0 && std::memcmp(r.block + 1, "JN53kt", 6) == 0);
    CHECK(parse("  JN53kt  ", &r) && std::strcmp(r.canon, "JN53kt") == 0);
    CHECK(rifiutata("XX53kt") && rifiutata("JN53k") && rifiutata("JN53ktx") && rifiutata("") && rifiutata("   "));
  }
  {   // coordinate in tutti i modi in cui una persona le scrive
    CHECK(gps("43.7693, 11.2559", 43.7693, 11.2559, "43.76930,11.25590"));
    CHECK(gps("43.7693 11.2559", 43.7693, 11.2559));
    CHECK(gps("43.7693,11.2559", 43.7693, 11.2559));
    CHECK(gps("43.7693;11.2559", 43.7693, 11.2559));
    CHECK(gps("43,7693 11,2559", 43.7693, 11.2559, "43.76930,11.25590"));
    CHECK(gps("43,7693; 11,2559", 43.7693, 11.2559));
    CHECK(gps("  43.7693 ,  11.2559  ", 43.7693, 11.2559));
    CHECK(gps("-33.8688, 151.2093", -33.8688, 151.2093));
    CHECK(gps("43.7693, -11.2559", 43.7693, -11.2559));
    CHECK(gps("+43.7693 +11.2559", 43.7693, 11.2559));
    CHECK(gps("43 11", 43.0, 11.0));
    CHECK(gps("90, 180", 90.0, 180.0) && gps("-90 -180", -90.0, -180.0));
  }
  {   // errori: messaggio utile, niente posizioni inventate
    CHECK(rifiutata("43.7693", "locatore") && rifiutata("43.7693,", "locatore") && rifiutata("43,7693,11,2559", "locatore") && rifiutata("43,7693", "locatore"));
    CHECK(rifiutata("abc, def", "locatore") && rifiutata("43.7693 11.2559 5", "locatore") && rifiutata("43.7.3 11.2", "locatore") && rifiutata("4e1 11", "locatore"));
    CHECK(rifiutata("91, 11", "Latitudine") && rifiutata("43.7, 181", "Latitudine") && rifiutata("-90.0001 0", "Latitudine"));
    CHECK(rifiutata("43.7693 11.2559 12345678901234567890123456789012345678901234567890123456789012345", "locatore"));
  }
  {   // il blocco e' quello che il resto del firmware legge (stessa risoluzione del GPS del telefono: 24 bit)
    Result r; CHECK(parse("43.7693, 11.2559", &r)); Position p; CHECK(positionFromBlock(r.block, p) && p.fromGps && std::abs(p.latE7 - 437693000) < 200 && std::abs(p.lonE7 - 112559000) < 200);
    Result q; CHECK(parse("JN53kt", &q)); Position pl; CHECK(positionFromBlock(q.block, pl) && !pl.fromGps && pl.valid);
  }
  std::printf("tests/test_position_text.cpp: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
