// Registro dei collegamenti in voce diretta (tools/link_store.h, patch collegamenti.patch).
#include <cstdio>
#include <string>

#include "link_store.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)

int main() {
  LinkStore s;
  CHECK(s.json(0) == "[]");
  CHECK(s.add("iz5fsn", "IU5HJU", -38, 1000) && s.pairs() == 1);
  CHECK(s.json(13000) == "[{\"a\":\"IU5HJU\",\"b\":\"IZ5FSN\",\"age\":12,\"rssi\":-38}]");      // coppia senza ordine, maiuscole, eta' in secondi
  CHECK(s.add("IU5HJU", "IZ5FSN", -40, 5000) && s.pairs() == 1 && s.json(6000).find("\"rssi\":-40") != std::string::npos && "stessa coppia, aggiornata");
  CHECK(!s.add("IU5HJU", "IU5HJU", -40, 5000) && !s.add("", "IU5HJU", -40, 5000) && "coppie non valide");
  CHECK(s.json(5000 + LinkStore::kKeepMs + 1) == "[]" && "scade dopo 15 minuti");
  for (int i = 0; i < 40; i++) { char a[16]; std::snprintf(a, sizeof a, "IK5A%02d", i); s.add(a, "IU5HJU", -50, 10000u + static_cast<uint32_t>(i)); }
  CHECK(s.pairs() <= LinkStore::kMaxPairs && "al massimo 20 coppie");
  std::printf("collegamenti: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
