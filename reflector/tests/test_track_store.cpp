// Registro delle posizioni per la mappa pubblica (tools/track_store.h, aggiunto da reflector/tracce.patch).
#include <cstdio>
#include <cstdlib>
#include <string>

#include "track_store.h"

static int fails = 0, total = 0;
#define CHECK(c) do { total++; if (!(c)) { fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)

int main() {
  const int32_t la = 438600000, lo = 110100000;            // circa 43.86 N, 11.01 E
  { TrackStore t; CHECK(t.json(0) == "{}" && "vuoto");
    CHECK(t.add("iu5hju", la, lo, 1000) && t.add("IU5HJU", la + 5000, lo, 10000) && t.points() == 2 && "due punti (54 m) di una stazione, nominativo in maiuscolo");
    CHECK(t.calls() == 1);
    const std::string j = t.json(20000);
    CHECK(j == "{\"IU5HJU\":[[43.860000,11.010000,19],[43.860500,11.010000,10]]}" && "JSON: dal piu' vecchio, secondi fa"); }
  { TrackStore t; t.add("IU5HJU", la, lo, 1000);
    CHECK(!t.add("IU5HJU", la + 10, lo, 5000) && "meno di 10 m e meno di un minuto: no");
    CHECK(t.add("IU5HJU", la + 10, lo, 70000) && "stessa posizione ma passato un minuto: si'");
    CHECK(t.add("IU5HJU", la + 2000, lo, 71000) && "spostato di 22 m: si'"); }
  { TrackStore t;                                          // nominativi e coordinate non validi
    CHECK(!t.add("", la, lo, 1) && !t.add("IU5HJU\"}", la, lo, 1) && !t.add("A B", la, lo, 1) && !t.add("ABCDEFGHIJKLM", la, lo, 1) && "nominativo vuoto, con virgolette, con spazio o troppo lungo: no");
    CHECK(!t.add("IU5HJU", 910000000, lo, 1) && !t.add("IU5HJU", la, 1810000000, 1) && t.points() == 0 && "coordinate fuori dai limiti: no");
    CHECK(t.add("IU5HJU/N", la, lo, 1) && t.add("IZ5-FSN", la, lo, 1) && "/ e - ammessi"); }
  { TrackStore t;                                          // 6 ore e numero massimo di punti
    t.add("IU5HJU", la, lo, 0);
    CHECK(t.json(TrackStore::kKeepMs) != "{}" && t.json(TrackStore::kKeepMs + 1000) == "{}" && "oltre le 6 ore il punto non esce");
    for (int i = 1; i <= 200; i++) t.add("IZ5FSN", la + i * 3000, lo, static_cast<uint32_t>(i) * 61000u);
    CHECK(t.points() <= TrackStore::kMaxPoints + 1 && "al massimo 120 punti per stazione"); }
  { TrackStore t;                                          // al massimo 60 stazioni: via la piu' vecchia
    for (int i = 0; i < 62; i++) { char c[16]; std::snprintf(c, sizeof c, "S%d", i); t.add(c, la, lo, static_cast<uint32_t>(i + 1) * 1000u); }
    CHECK(t.calls() == TrackStore::kMaxCalls && "60 stazioni al massimo");
    CHECK(t.json(70000).find("\"S0\"") == std::string::npos && t.json(70000).find("\"S61\"") != std::string::npos && "e' uscita la piu' vecchia, resta la nuova"); }
  std::printf("track_store: %d controlli, %d falliti\n", total, fails);
  return fails ? 1 : 0;
}
