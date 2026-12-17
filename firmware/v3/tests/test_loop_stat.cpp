#include "../src/loop_stat.h"
#include "testing.h"

int main() {
  v3::LoopStat s;
  CHECK(s.count() == 0 && s.maxUs() == 0 && s.avgUs() == 0 && s.slow() == 0 && "all'inizio tutto a zero");
  s.add(1000); s.add(3000); s.add(2000);
  CHECK(s.count() == 3 && s.maxUs() == 3000 && s.avgUs() == 2000 && s.slow() == 0 && "massimo, media e conteggio");
  s.add(50000); CHECK(s.slow() == 0 && "50 ms esatti non e' ancora lento");
  s.add(50001); s.add(120000);
  CHECK(s.slow() == 2 && s.maxUs() == 120000 && "oltre 50 ms conta come lento");
  s.reset(); CHECK(s.count() == 0 && s.maxUs() == 0 && s.slow() == 0 && "reset");
  for (int i = 0; i < 100000; i++) s.add(4000000000u);
  CHECK(s.avgUs() == 4000000000u && "la somma non va in overflow a 32 bit");
  TEST_MAIN_END();
}
