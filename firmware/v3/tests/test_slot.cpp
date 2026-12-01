// Risposte a slot nel mezzo (medium.h): in un CQ di gruppo il ricevitore risponde all'HELLO nel proprio slot (ora + guardia + slot x (durata del frame + guardia)),
// nell'invio punto-punto subito. Come il riferimento Python (tools/sim_immagini3.py, slot_phase). Solo PC.
#include <cstdio>
#include <vector>

#include "../src/medium.h"
#include "sim_world.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct TxRadio : Radio {
  int rung = 10; bool sent = false; double sentAt = 0; double* clock = nullptr;
  void setRung(int r) override { rung = r; }
  bool transmit(const uint8_t*, size_t) override { sent = true; sentAt = *clock; return true; }
  double random() override { return 0.5; }
};

// ritorna l'istante (dopo `rx`) in cui la stazione trasmette la risposta, o -1
static double replyTime(const char* call, bool group, int slots, int round, int* slotOut) {
  double now = 100.0;
  TxRadio rad; rad.clock = &now;
  MemStore st;
  Station s(reinterpret_cast<const uint8_t*>(call), 6, false, false, &rad, &st);
  uint8_t opts[8]; size_t on = 0;
  if (group) { opts[0] = kOptSlots; opts[1] = 2; opts[2] = static_cast<uint8_t>(slots); opts[3] = static_cast<uint8_t>(round); on = 4; }
  uint8_t f[64];
  const uint8_t src[] = {'I', 'U', '5', 'H', 'J', 'U'};
  const size_t n = encHello(f, sizeof f, 0x1234, src, 6, false, 0x7FFF, 100, 100, false, nullptr, nullptr, nullptr, on ? opts : nullptr, on);
  s.onRx(f, n, -100, 5, now);
  *slotOut = s.receiver().replySlot();
  const double t0 = now;
  for (int i = 0; i < 4000 && !rad.sent; i++) { now += 0.01; s.poll(now); }
  return rad.sent ? rad.sentAt - t0 : -1.0;
}

int main() {
  int sl = 0;
  const double p2p = replyTime("IK5XYZ", false, 0, 0, &sl);
  CHECK(sl < 0, "punto-punto: nessuno slot");
  CHECK(p2p > 0.1 && p2p < 0.3, "punto-punto: risposta dopo la guardia (%.3f)", p2p);
  const char* calls[] = {"IK5XYZ", "IZ5FSN", "IW5ABC", "IU5QRS", "IK1AAA", "I0ZZZ"};
  int distinct = 0; bool seen[8] = {false};
  for (const char* c : calls) {
    int s2 = -1;
    const double t = replyTime(c, true, 4, 3, &s2);
    CHECK(s2 >= 0 && s2 < 4, "%s: slot %d fuori da 0..3", c, s2);
    if (s2 >= 0 && s2 < 4) {
      if (!seen[s2]) { seen[s2] = true; distinct++; }
      const double expect = p2p + s2 * (frameAirtimeS(10, 30) + kGuardS);
      CHECK(t > 0 && t >= expect - 0.02 && t <= expect + 0.05, "%s: slot %d risposta a %.3f s, attesa %.3f s", c, s2, t, expect);
    }
  }
  CHECK(distinct >= 2, "i nominativi si distribuiscono su piu' slot (%d)", distinct);
  std::printf("firmware/v3 risposte a slot: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
