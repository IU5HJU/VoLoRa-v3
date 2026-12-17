// Prova (14/12/2026): l'ACK del MODE-SET si perde. Il ricevitore e' gia' passato al nuovo gradino, il mittente no: si perdono. Dopo la ricerca il mittente deve
// RINEGOZIARE il gradino (prima ripartiva da R10 e saliva di un gradino ogni 3 finestre: 476 s sulle schede). Ricorda anche che toRendezvous() azzera il collegamento.
#include "sim_world.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static bool senderDone(World& w) { return w.st[0]->sendFinished(); }

struct Out { double tail; bool ok; double t; bool intact; int dropped; int lastRung; };
static double g_extra = 65.0;
static Out run(uint64_t seed, int dropAcks) {
  World w(seed, ChannelParams{-35.0, g_extra, 3.0, 1, "gradino"});      // a t=3 s il canale peggiora: durante l'invio il mittente deve scendere di gradino
  MemStore sa, sb;
  const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
  Station a(ca, 6, false, false, &w.radio[0], &sa), b(cb, 6, false, false, &w.radio[1], &sb);
  w.st[0] = &a; w.st[1] = &b;
  std::mt19937_64 o(seed + 7);
  std::vector<uint8_t> obj(40000);
  for (auto& x : obj) x = static_cast<uint8_t>(o() & 255);
  const int np = (static_cast<int>(obj.size()) + kPiece - 1) / kPiece;
  uint16_t ends[3] = {static_cast<uint16_t>(np / 3), static_cast<uint16_t>(2 * np / 3), static_cast<uint16_t>(np)};
  int dropped = 0;
  bool seenData = false;
  w.dropHook = [&](int to, const std::vector<uint8_t>& f) {
    Msg m;
    if (to == 1 && decode(f.data(), f.size(), &m) && m.type == DATA) seenData = true;       // le perdite cominciano a invio avviato: e' il caso delle schede (cambio di gradino durante il trasferimento)
    if (to != 0 || !decode(f.data(), f.size(), &m) || m.type != MODE_ACK || !seenData || dropped >= dropAcks) return false;
    dropped++; return true;                                           // i primi MODE-ACK diretti al mittente (tutte le ripetizioni del primo cambio) si perdono
  };
  double reconn = -1;
  int pa = -1, pb = -1;
  w.tickHook = [&](double t) {
    if (dropped >= dropAcks && dropAcks > 0 && reconn < 0 && a.link().rung == b.link().rung && a.link().rung >= 10 && t > 6.0) reconn = t;     // i due si sono ritrovati sul gradino di incontro
    if (getenv("TRACE") && dropAcks && (a.link().rung != pa || b.link().rung != pb)) { pa = a.link().rung; pb = b.link().rung; std::printf("  t=%.1f A=R%d B=R%d\n", t, pa, pb); }
  };
  a.startSend(obj.data(), obj.size(), ends, 3, 3600.0, static_cast<uint16_t>(1 + seed));
  w.run(6 * 3600.0, senderDone);
  Out r;
  r.t = w.t; r.tail = reconn < 0 ? 0.0 : w.t - reconn; r.dropped = dropped; r.lastRung = a.link().rung;
  r.ok = a.sendOk() || (a.sendFinished() && b.receiver().hasDone());
  r.intact = b.receiver().hasDone() && b.receiver().doneOk() && sb.joined(a.bytesDelivered()) == std::vector<uint8_t>(obj.begin(), obj.begin() + a.bytesDelivered());
  return r;
}

int main(int argc, char** argv) {
  if (argc > 1) g_extra = atof(argv[1]);
  for (uint64_t seed = 1; seed <= 4; seed++) {
    const Out base = run(seed, 0), lost = run(seed, 3);
    std::printf("seme %llu: senza perdite %.0f s (R%d); con 3 MODE-ACK persi (%d) %.0f s (R%d), consegnato %d, identico %d\n", (unsigned long long)seed, base.t, base.lastRung, lost.dropped, lost.t, lost.lastRung, lost.ok, lost.intact);
    std::printf("   dal rientro sul gradino di incontro alla fine: %.0f s\n", lost.tail);
    CHECK(base.ok && base.intact, "seme %llu: senza perdite l'oggetto deve arrivare", (unsigned long long)seed);
    CHECK(lost.dropped == 3, "seme %llu: la prova deve perdere 3 ACK (persi %d)", (unsigned long long)seed, lost.dropped);
    CHECK(lost.ok && lost.intact, "seme %llu: con gli ACK persi l'oggetto deve arrivare identico", (unsigned long long)seed);
    CHECK(lost.tail < 60.0, "seme %llu: dopo il rientro sul gradino di incontro si deve rinegoziare e finire presto: %.0f s (limite 60 s)", (unsigned long long)seed, lost.tail);
  }
  {   // UN solo MODE-ACK perso (il caso comune, log dell'autore 17/12/2026: foto da 73 e 81 s invece di 15): l'ultima ripetizione al gradino nuovo ritrova il ricevitore, niente ricerca
    for (uint64_t seed = 1; seed <= 4; seed++) {
      const Out base = run(seed, 0), one = run(seed, 1);
      std::printf("seme %llu: un MODE-ACK perso: %.0f s contro %.0f s senza perdite\n", (unsigned long long)seed, one.t, base.t);
      CHECK(one.dropped == 1 && one.ok && one.intact, "seme %llu: con un ACK perso l'oggetto arriva identico (persi %d)", (unsigned long long)seed, one.dropped);
      CHECK(one.t < base.t + 25.0, "seme %llu: con un solo ACK perso non c'e' una ricerca di 30 s o piu': %.0f s contro %.0f s (limite +25 s)", (unsigned long long)seed, one.t, base.t);
    }
  }
  {   // il nodo rientra in Dati: il gradino e' R10 e resta R10, anche con il collegamento di una sessione chiusa andato in 'perso'
    World w(1, ChannelParams{-35.0, 0, 0, 1, "fisso"});
    MemStore sa, sb;
    const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
    Station a(ca, 6, false, false, &w.radio[0], &sa), b(cb, 6, false, false, &w.radio[1], &sb);
    w.st[0] = &a; w.st[1] = &b;
    std::vector<uint8_t> obj(2000, 0x5A);
    uint16_t ends[1] = {static_cast<uint16_t>((2000 + kPiece - 1) / kPiece)};
    a.startSend(obj.data(), obj.size(), ends, 1, 600.0, 77);
    w.run(3600.0, senderDone);
    CHECK(a.sendOk(), "invio di partenza non riuscito");
    const double t0 = w.t;
    w.run(t0 + 400.0, [](World&) { return false; });                  // silenzio lungo: il collegamento va in 'perso' e la ricerca gira sul calendario
    b.toRendezvous();
    CHECK(b.link().rung == kRendezvous && !b.link().lost, "toRendezvous deve azzerare il collegamento (gradino R%d, perso %d)", b.link().rung, b.link().lost);
    const double t1 = w.t;
    w.run(t1 + 300.0, [](World&) { return false; });
    CHECK(b.link().rung == kRendezvous, "in ascolto a riposo il gradino deve restare R%d, e' R%d", kRendezvous, b.link().rung);
  }
  {   // 14/12/2026 (log delle 23:18): la mobile A resta a R0 dopo una ricezione e il suo primo HELLO esce a R0 mentre B ascolta a R10: l'invio deve partire presto
    for (uint64_t seed = 1; seed <= 3; seed++) {
      World w(seed, ChannelParams{-35.0, 0, 0, 1, "fisso"});
      MemStore sa, sb;
      const uint8_t ca[] = {'I', 'U', '5', 'H', 'J', 'U'}, cb[] = {'I', 'K', '5', 'X', 'Y', 'Z'};
      Station a(ca, 6, false, false, &w.radio[0], &sa), b(cb, 6, false, false, &w.radio[1], &sb);
      w.st[0] = &a; w.st[1] = &b;
      a.parkAtRung(0);
      std::vector<uint8_t> obj(3000, 0x33);
      uint16_t ends[1] = {static_cast<uint16_t>((3000 + kPiece - 1) / kPiece)};
      a.startSend(obj.data(), obj.size(), ends, 1, 600.0, static_cast<uint16_t>(90 + seed));
      w.run(300.0, senderDone);
      std::printf("HELLO da R0 con B a R10, seme %llu: %s in %.0f s\n", (unsigned long long)seed, a.sendOk() ? "consegnato" : "NON consegnato", w.t);
      CHECK(a.sendOk() && w.t < 40.0, "seme %llu: l'invio con la radio ferma a R0 deve partire presto (%.0f s, consegnato %d)", (unsigned long long)seed, w.t, a.sendOk());
    }
  }
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
