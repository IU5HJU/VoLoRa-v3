// Prova delle fasi dell'invio (src/send_phase.h e le fasi del mittente in img_proto.h) sul PC: testi per l'OLED e passi della negoziazione con due stazioni simulate.
#include <cstdio>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "sim_world.h"
#include "../src/send_phase.h"
#include "testing.h"

using namespace v3::img;

int main() {
  // 1) testi
  char l1[24], l2[24];
  PhaseView v; v.sending = true; v.cur = 10;
  v.phase = 1; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "Cerco il destinatario") && !std::strcmp(l2, "HELLO R10 LoRa"));
  v.phase = 3; v.target = 0; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "Passo a R0 FSK") && !std::strcmp(l2, "150 kbit/s"));
  v.phase = 4; v.target = 4; v.probeFresh = false; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "Provo R4 LoRa") && !std::strcmp(l2, "BW500 SF7"));
  v.probeFresh = true; v.probeRung = 4; v.probeRec = 8; v.probeExp = 8; v.level = -52.4; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "R4 LoRa: 8 su 8") && !std::strcmp(l2, "livello -52 dBm"));
  v.target = 0; v.probeRung = 0; v.probeRec = 0; v.probeExp = 0; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "R0 FSK: nessuna") && std::strlen(l2) > 0);
  v.phase = 5; v.cur = 6; v.pct = 45; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(!std::strcmp(l1, "R6 LoRa 45%"));
  v.sending = false; phaseTexts(v, l1, sizeof(l1), l2, sizeof(l2));
  CHECK(l1[0] == 0 && l2[0] == 0);
  // tutte le righe stanno nei 21 caratteri dell'OLED
  for (int ph = 1; ph <= 6; ph++) for (int r = 0; r < kRungCount; r++) for (int f = 0; f < 2; f++) {
    PhaseView w; w.sending = true; w.phase = static_cast<uint8_t>(ph); w.cur = r; w.target = r; w.probeFresh = f; w.probeRung = r; w.probeRec = 8; w.probeExp = 8; w.hasLevel = true; w.level = -100; w.pct = 100;
    phaseTexts(w, l1, sizeof(l1), l2, sizeof(l2));
    CHECK(std::strlen(l1) <= 21 && std::strlen(l2) <= 21);
  }
  // 2) le fasi del mittente in una vera negoziazione: HELLO, misura, cambio, prova, trasferimento
  {
    World w(1, ChannelParams{-40.0, 0.0, 0.0, 0.0, "nessuno"});
    MemStore sa, sb;
    const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
    Station a(ca, 6, false, true, &w.radio[0], &sa, kWindowFrames, true, 0), b(cb, 6, false, true, &w.radio[1], &sb, kWindowFrames, true, 0);
    w.st[0] = &a; w.st[1] = &b;
    std::vector<uint8_t> obj(2000);
    std::mt19937 rng(5);
    for (auto& x : obj) x = static_cast<uint8_t>(rng());
    const int np = static_cast<int>((obj.size() + kPiece - 1) / kPiece);
    uint16_t ends[1] = {static_cast<uint16_t>(np)};
    const uint8_t posB[7] = {1, 0xD4, 0xCC, 0xCD, 0x88, 0x00, 0x00};
    b.setPosition(posB);                                         // 07/12/2026: la risposta all'HELLO porta la posizione di chi risponde
    a.startSend(obj.data(), obj.size(), ends, 1, 600.0, 4242);
    std::set<int> phases; std::vector<PhaseView> evs;
    w.wakeHook = [](double t) { return t + 0.05; };
    for (int guard = 0; guard < 2000000 && !a.sendFinished(); guard++) {
      w.run(w.t + 0.02, [](World&) { return false; });
      PhaseView ev;
      while (a.popPhaseEvent(&ev)) { evs.push_back(ev); phases.insert(ev.phase); }
      if (w.t > 3600) break;
    }
    { PhaseView ev; while (a.popPhaseEvent(&ev)) { evs.push_back(ev); phases.insert(ev.phase); } }
    CHECK(a.negPeerHasPos() && !std::memcmp(a.negPeerPos(), posB, 7));
    CHECK(a.negPeerCallLen() == 6 && !std::memcmp(a.negPeerCall(), cb, 6));
    CHECK(!a.sendingVia());
    bool sawProbeResult = false, sawFskTarget = false, sawFskProbeOk = false;
    for (const auto& e : evs) {
      if (e.phase == 4 && e.probeFresh && e.probeExp > 0) sawProbeResult = true;
      if ((e.phase == 3 || e.phase == 4) && e.target >= 0 && e.target <= 2) sawFskTarget = true;
      if (e.phase == 4 && e.probeFresh && e.probeRung <= 2 && e.probeRec >= 0.75 * e.probeExp && e.probeExp > 0) sawFskProbeOk = true;
    }
    std::vector<int> order; for (const auto& e : evs) if (order.empty() || order.back() != e.phase) order.push_back(e.phase);
    CHECK(a.sendFinished() && a.sendOk());
    CHECK(phases.count(1) && phases.count(2) && phases.count(5));
    CHECK(order.size() >= 3 && order.front() == 1 && order.back() == 5);
    CHECK(sawFskProbeOk);                 // la prova a un gradino FSK riesce e il risultato si legge (ricevute su attese)
    CHECK(sawFskTarget);                  // con due schede a -40 dBm la negoziazione punta a un gradino FSK (R0-R2)
    CHECK(sawProbeResult);                // e il risultato della prova (ricevute su attese) e' leggibile
  }
  // 3) gradino bloccato (GRADINO): si negozia solo il passaggio a quel gradino, poi non si sale e non si scende
  for (int forced : {0, 2, 4, 6, 10}) {
    World w(2, ChannelParams{-40.0, 0.0, 0.0, 0.0, "nessuno"});
    MemStore sa, sb;
    const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
    Station a(ca, 6, false, true, &w.radio[0], &sa, kWindowFrames, true, 0), b(cb, 6, false, true, &w.radio[1], &sb, kWindowFrames, true, 0);
    w.st[0] = &a; w.st[1] = &b;
    a.setForcedRung(forced);
    std::vector<uint8_t> obj(forced >= 10 ? 400 : 3000);
    std::mt19937 rng(9);
    for (auto& x : obj) x = static_cast<uint8_t>(rng());
    const int np = static_cast<int>((obj.size() + kPiece - 1) / kPiece);
    uint16_t ends[1] = {static_cast<uint16_t>(np)};
    a.startSend(obj.data(), obj.size(), ends, 1, 3000.0, 777);
    std::vector<PhaseView> evs;
    bool rungsOk = true; unsigned used = 0;
    for (int guard = 0; guard < 2000000 && !a.sendFinished(); guard++) {
      w.run(w.t + 0.02, [](World&) { return false; });
      PhaseView ev; while (a.popPhaseEvent(&ev)) evs.push_back(ev);
      if (a.sendPhase() == 5 && a.link().rung != forced) rungsOk = false;       // in trasferimento il gradino e' quello bloccato
      if (w.t > 7200) break;
    }
    used = w.radio[0].used;
    bool onlyTarget = true;
    for (const auto& e : evs) if ((e.phase == 3 || e.phase == 4) && e.target != forced && e.target != -1 && e.target != 10) onlyTarget = false;
    CHECK(a.sendFinished() && a.sendOk());
    CHECK(rungsOk);
    CHECK(onlyTarget);                                                     // nessun passaggio a un altro gradino (a parte il gradino di incontro R10 di partenza)
    CHECK((used & ~((1u << forced) | (1u << 10))) == 0);                   // la radio non ha mai usato altri gradini che R10 e quello bloccato
    CHECK(!a.forcedMissed());
  }
  {   // un gradino che l'SX1278 non ha (R3, SF6) non si ottiene: negoziazione normale e avviso
    World w(2, ChannelParams{-40.0, 0.0, 0.0, 0.0, "nessuno"});
    MemStore sa, sb;
    const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
    Station a(ca, 6, false, true, &w.radio[0], &sa, kWindowFrames, true, 1u << 3, 433475), b(cb, 6, false, true, &w.radio[1], &sb, kWindowFrames, true, 1u << 3, 433475);
    w.st[0] = &a; w.st[1] = &b;
    a.setForcedRung(3);
    std::vector<uint8_t> obj(2000, 7);
    uint16_t ends[1] = {static_cast<uint16_t>((2000 + 15) / 16)};
    a.startSend(obj.data(), obj.size(), ends, 1, 3000.0, 778);
    w.run(3600.0, [](World& ww) { return ww.st[0]->sendFinished(); });
    CHECK(a.sendOk());
    CHECK(a.forcedMissed() || a.link().rung != 3);
  }
  TEST_MAIN_END();
}
