// Testi e BEACON con l'ora dentro la Station (medium.h): testo da una Station a due, doppia copia scartata, comandi TEXT/SENDTEXT; catena di Station che si passano l'ora dai BEACON.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "sim_world_n.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void testTexts() {
  WorldN w(5, 3);
  std::vector<MemStore> stores(3);
  const char* calls[3] = {"IU5HJU", "IK5XYZ", "IZ5FSN"};
  std::vector<std::unique_ptr<Station>> sts;
  for (int i = 0; i < 3; i++) { sts.emplace_back(new Station(reinterpret_cast<const uint8_t*>(calls[i]), 6, false, false, &w.radio[i], &stores[i], kWindowFrames, true)); w.st[i] = sts[i].get(); }
  w.link(0, 1, sensitivityDbm(10) + 20); w.link(0, 2, sensitivityDbm(10) + 20);
  PresetTexts p;
  TextResult r = textCommand("TEXT 1 Arrivo tra 10 minuti", p);
  CHECK(r.cmd == TextCmd::Reply && std::string(r.reply) == "OK text1=Arrivo tra 10 minuti", "TEXT 1: %s", r.reply);
  r = textCommand("text 2 a{b", p); CHECK(std::string(r.reply).rfind("ERR", 0) == 0 && p.count() == 1, "testo con graffe rifiutato");
  r = textCommand("TEXT 7 ok", p); CHECK(std::string(r.reply).rfind("ERR", 0) == 0, "posto 7 rifiutato");
  r = textCommand("TEXT 1", p); CHECK(std::string(r.reply) == "TEXT1=Arrivo tra 10 minuti", "lettura");
  r = textCommand("TEXT", p); CHECK(std::string(r.reply).find("TEXT1=Arrivo") == 0 && std::string(r.reply).find("TEXT5=") != std::string::npos, "elenco: %s", r.reply);
  r = textCommand("SENDTEXT 2", p); CHECK(std::string(r.reply).rfind("ERR", 0) == 0 && r.cmd == TextCmd::Reply, "SENDTEXT di un posto vuoto");
  r = textCommand("SENDTEXT 1", p); CHECK(r.cmd == TextCmd::Send && r.slot == 1, "SENDTEXT 1");
  r = textCommand("CALL IU5HJU", p); CHECK(r.cmd == TextCmd::NotMine, "gli altri comandi non sono dei testi");
  r = textCommand("TEXT 1 NONE", p); CHECK(p.count() == 0, "NONE svuota");
  p.set(1, "Arrivo tra 10 minuti", 20);
  // invio dal posto 1: due copie, una sola consegna
  const uint8_t pos7[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};
  uint8_t fr[200];
  size_t n = mesh::encTesto(fr, sizeof fr, "IU5HJU", pos7, 7, p.get(1), strlen(p.get(1)));
  CHECK(n > 0 && sts[0]->sendText(fr, n, 1.0), "invio avviato");
  w.run(10.0, [&]() { return false; });
  CHECK(sts[1]->textCount() == 1 && sts[2]->textCount() == 1, "una consegna per ricevente nonostante due copie (%u, %u)", sts[1]->textCount(), sts[2]->textCount());
  CHECK(std::string(sts[1]->lastText().text) == "Arrivo tra 10 minuti" && std::string(sts[1]->lastText().call) == "IU5HJU" && sts[1]->lastText().ident == 7, "contenuto");
  CHECK(sts[1]->lastText().pos[0] == 0 && sts[1]->lastText().pos[1] == 'J', "la posizione arriva sempre");
  CHECK(sts[1]->lastTextRssi() > -130 && !sts[0]->textSending(), "RSSI misurato da chi riceve; invio concluso");
  // un secondo invio (altro identificativo) e' un nuovo testo
  n = mesh::encTesto(fr, sizeof fr, "IU5HJU", pos7, 8, "ok", 2);
  sts[0]->sendText(fr, n, w.t + 1.0);
  w.run(w.t + 12.0, [&]() { return false; });
  CHECK(sts[1]->textCount() == 2 && std::string(sts[1]->lastText().text) == "ok", "secondo invio: un altro testo");
}

static void testBeaconChain() {
  const int N = 5;
  WorldN w(11, N);
  std::vector<MemStore> stores(N);
  std::vector<UtcClock> clocks(N);
  std::vector<std::unique_ptr<Station>> sts;
  std::vector<double> off(N);
  const double base = 1796134800.0;
  for (int i = 0; i < N; i++) {
    char b[12]; std::snprintf(b, sizeof b, "IZ5N%02d", i % 100);
    sts.emplace_back(new Station(reinterpret_cast<const uint8_t*>(b), 6, false, false, &w.radio[i], &stores[i], kWindowFrames, true));
    w.st[i] = sts[i].get();
    off[i] = 1000.0 + 5000.0 * i;
    sts[i]->setClock(&clocks[i], off[i]);
    sts[i]->startBeacon(b, 30.0, 0.0);
    if (i > 0) w.link(i - 1, i, sensitivityDbm(10) + 15);
  }
  // la stazione 0 ha un GPS con PPS: ora giusta, incertezza 5 ms, rinnovata ogni secondo
  double lastGps = -10;
  double maxErr[N] = {0};
  w.run(1800.0, [&]() {
    if (w.t - lastGps >= 1.0) { lastGps = w.t; clocks[0].set(static_cast<uint64_t>(llround((base + w.t) * 1000.0)), ClockSource::BoardGps, 5, static_cast<uint32_t>(llround((w.t + off[0]) * 1000.0))); }
    if (w.t > 120.0) for (int i = 0; i < N; i++) if (clocks[i].valid()) {
      const uint32_t ms = static_cast<uint32_t>(llround((w.t + off[i]) * 1000.0));
      const double err = std::fabs(static_cast<double>(clocks[i].utcMs(ms)) - (base + w.t) * 1000.0);
      if (err > maxErr[i]) maxErr[i] = err;
      CHECK(err <= clocks[i].sigmaMs(ms), "stazione %d a %.0f s: errore %.0f ms oltre l'incertezza %u ms", i, w.t, err, clocks[i].sigmaMs(ms));
    }
    return false;
  });
  for (int i = 1; i < N; i++) {
    const uint32_t ms = static_cast<uint32_t>(llround((w.t + off[i]) * 1000.0));
    std::printf("  stazione %d: %s, salti %u, incertezza %u ms, errore massimo %.0f ms, BEACON adottati %u\n", i, clocks[i].valid() ? "con l'ora" : "senza ora", clocks[i].hops(), clocks[i].valid() ? clocks[i].sigmaMs(ms) : 0, maxErr[i], sts[i]->beaconsAdopted());
    if (i <= 4) CHECK(clocks[i].valid() && clocks[i].hops() == i && clocks[i].source() == ClockSource::Beacon, "stazione %d: ora a %d salti dai BEACON", i, i);
  }
}

int main() {
  testTexts();
  testBeaconChain();
  std::printf("firmware/v3 testi e BEACON dentro la Station (medium.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
