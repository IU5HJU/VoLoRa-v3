// Prove dell'abbinamento PPS - frase RMC (src/pps.h).
#include <cstdio>

#include "../src/pps.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
  PpsTracker t;
  uint32_t at = 0;
  CHECK(!t.pair(500, &at) && !t.regular() && t.count() == 0, "senza impulsi: nessun abbinamento");
  t.edge(1000);
  CHECK(!t.pair(1300, &at), "un solo impulso: non si sa se e' regolare");
  t.edge(2001);
  CHECK(!t.pair(2300, &at) && !t.regular(), "due impulsi: un solo intervallo, serve conferma");
  t.edge(3000);
  CHECK(t.regular() && t.pair(3250, &at) && at == 3000, "tre impulsi regolari: la frase a 250 ms dall'impulso si abbina al fronte (3000)");
  CHECK(t.pair(3950, &at) && at == 3000, "frase a 950 ms: ancora abbinata");
  CHECK(!t.pair(3951, &at), "frase a 951 ms: troppo tardi, e' del secondo dopo");
  t.edge(4020);
  CHECK(t.regular() && t.pair(4400, &at) && at == 4020, "20 ms di scarto: ancora regolare");
  t.edge(5300);
  CHECK(!t.regular() && !t.pair(5400, &at), "un impulso fuori tempo (1280 ms): non regolare, nessun abbinamento");
  t.edge(6300);
  t.edge(7300);
  CHECK(t.regular() && t.pair(7500, &at) && at == 7300, "dopo due intervalli giusti torna regolare");
  // giro del contatore a 32 bit
  PpsTracker z;
  z.edge(0xFFFFFC00u);
  z.edge(0xFFFFFC00u + 1000u);
  z.edge(0xFFFFFC00u + 2000u);   // = 0x000003D0 dopo il giro
  CHECK(z.regular() && z.pair(0xFFFFFC00u + 2300u, &at) && at == 0xFFFFFC00u + 2000u, "giro del contatore a 32 bit: abbinamento corretto");
  CHECK(z.count() == 3, "conta gli impulsi");
  std::printf("firmware/v3 PPS: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
