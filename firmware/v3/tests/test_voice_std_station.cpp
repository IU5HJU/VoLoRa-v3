// Stazione della voce standard V3 (src/voice_std_station.h) con un mezzo radio simulato: mobile e nodi che si sentono o no, collisioni, CAD, ripetitore con elezione per qualita',
// conflitti di frequenza, identificazione, turno massimo, pacchetti persi.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/voice_std_station.h"

using namespace v3;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// ------------------------------------------------------------------------------------------------ il mezzo: chi sente chi, a che livello, con quale perdita; sovrapposizioni = perdita
struct World;
struct Port : vs::RadioPort {
  World* w = nullptr; int id = 0; double txUntil = 0;
  std::vector<std::vector<uint8_t>> inbox; std::vector<double> inRssi;
  bool send(const uint8_t* f, size_t n) override;
  size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) override {
    if (inbox.empty()) return 0;
    const auto& v = inbox.front(); const size_t k = std::min(cap, v.size());
    memcpy(buf, v.data(), k); *rssi = inRssi.front(); *snr = 5;
    inbox.erase(inbox.begin()); inRssi.erase(inRssi.begin());
    return k;
  }
  bool busy() override;
};
struct Tx { int from; double start, end; std::vector<uint8_t> f; };
struct World {
  static constexpr int N = 8;
  double now = 0; Port ports[N]; double rssi[N][N]; double loss[N][N];     // rssi[a][b]: livello con cui b sente a (0 = non si sentono)
  std::vector<Tx> txs; uint32_t seed = 1;
  double rnd() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; }
  World() { for (int i = 0; i < N; i++) { ports[i].w = this; ports[i].id = i; for (int j = 0; j < N; j++) { rssi[i][j] = 0; loss[i][j] = 0; } } }
  void link(int a, int b, double level, double l = 0) { rssi[a][b] = rssi[b][a] = level; loss[a][b] = loss[b][a] = l; }
  void step(double dt) {
    now += dt;
    for (size_t i = 0; i < txs.size();) {
      Tx& t = txs[i];
      if (t.end <= now) {
        for (int b = 0; b < N; b++) {
          if (b == t.from || rssi[t.from][b] == 0) continue;
          bool clash = false;                                          // un'altra trasmissione sentita da b che si sovrappone
          for (const Tx& o : txs) if (&o != &t && o.from != b && rssi[o.from][b] != 0 && o.start < t.end && o.end > t.start) clash = true;
          if (ports[b].txUntil > t.start) clash = true;                // b stava trasmettendo
          if (clash || rnd() < loss[t.from][b]) continue;
          ports[b].inbox.push_back(t.f); ports[b].inRssi.push_back(rssi[t.from][b]);
        }
        txs.erase(txs.begin() + static_cast<long>(i));
      } else i++;
    }
  }
};
bool Port::send(const uint8_t* f, size_t n) {
  const double air = frameAirtimeS(5, static_cast<int>(n));
  w->txs.push_back({id, w->now, w->now + air, std::vector<uint8_t>(f, f + n)});
  txUntil = w->now + air;
  return true;
}
bool Port::busy() { for (const Tx& t : w->txs) if (t.from != id && w->rssi[t.from][id] != 0 && t.start <= w->now && t.end > w->now) return true; return false; }

static const uint8_t kPos[7] = {0, 'J', 'N', '5', '3', 'm', 'l'};
struct Dev { vs::Station st; };
static void run(World& w, std::vector<vs::Station*>& all, double secs) {
  const double end = w.now + secs;
  while (w.now < end) { w.step(0.005); for (auto* s : all) s->loop(w.now); }
}
static void drainAll(vs::Station& s, std::vector<vs::RxPacket>& v) { vs::RxPacket p; while (s.popAudio(&p)) v.push_back(p); }

int main() {
  // 1) diretta: A parla, B ascolta; A e B si sentono
  {
    World w; vs::Station a, b; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); b.begin(vs::Station::Role::Mobile, "IK5PWR", kPos, &w.ports[1], 433475000);
    w.link(0, 1, -100); std::vector<vs::Station*> all{&a, &b};
    bool st = false; std::vector<vs::RxPacket> got;
    // la coda di ricezione e' di 4 pacchetti: si svuota a ogni giro come fa il guscio con l'audio
    const double end = w.now + 0.1; (void)end;
    st = a.pttStart(w.now); CHECK(st, "PTT: canale libero");
    uint8_t fr[16]; int total = 0;
    for (int p = 0; p < 10; p++) { for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(b, got); } }
    a.pttEnd(w.now); run(w, all, 0.5); drainAll(b, got); total = static_cast<int>(got.size());
    CHECK(total == 11 || total == 10, "B riceve i pacchetti della diretta (%d)", total);
    CHECK(strcmp(b.rxCall(), "IU5HJU") == 0, "B sa chi parla: %s", b.rxCall());
    CHECK(!got.empty() && got[0].first && got[0].n == 192 && got[0].data[0] == 0 && got[5].data[0] == 5, "ordine e contenuto dei pacchetti");
    CHECK(a.txPackets() == 10 || a.txPackets() == 11, "A ha trasmesso %u pacchetti", static_cast<unsigned>(a.txPackets()));
    CHECK(b.lostPackets() == 0, "nessun pacchetto perso");
  }
  // 2) un nodo fa da ripetitore: C sente solo il nodo
  {
    World w; vs::Station a, b, c, n; const uint8_t* P = kPos;
    a.begin(vs::Station::Role::Mobile, "IU5HJU", P, &w.ports[0], 433475000); b.begin(vs::Station::Role::Mobile, "IK5PWR", P, &w.ports[1], 433475000);
    c.begin(vs::Station::Role::Mobile, "IZ5ABC", P, &w.ports[2], 433475000); n.begin(vs::Station::Role::Node, "IU5HJU/N", P, &w.ports[3], 433475000);
    w.link(0, 1, -100); w.link(0, 3, -105); w.link(3, 1, -105); w.link(3, 2, -105);          // A-B, A-N, N-B, N-C; C non sente A
    std::vector<vs::Station*> all{&a, &b, &c, &n};
    uint8_t fr[16]; std::vector<vs::RxPacket> gotB, gotC;
    CHECK(a.pttStart(w.now), "PTT");
    for (int p = 0; p < 10; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(b, gotB); drainAll(c, gotC); }
    a.pttEnd(w.now); run(w, all, 0.5); drainAll(b, gotB); drainAll(c, gotC);
    CHECK(gotC.size() >= 10, "C, che non sente A, riceve %zu pacchetti dal nodo", gotC.size());
    CHECK(gotB.size() >= 10 && gotB.size() <= 11, "B sente A e il nodo ma riceve ogni pacchetto una volta sola (%zu)", gotB.size());
    CHECK(b.dupPackets() >= 8, "B ha scartato %u copie doppie", static_cast<unsigned>(b.dupPackets()));
    CHECK(n.relayedPackets() >= 10 && n.relayedPackets() <= 11, "il nodo ha ritrasmesso %u pacchetti", static_cast<unsigned>(n.relayedPackets()));
    CHECK(n.relayOwner() || n.rxCall()[0], "il nodo conosce il turno");
    CHECK(strcmp(c.rxCall(), "IU5HJU") == 0, "C vede il nominativo del mobile, non quello del nodo: %s", c.rxCall());
    // un frame RELAYED non viene mai ripetuto: il nodo non lo rimanda nemmeno se lo risente
    CHECK(n.dupPackets() == 0, "il nodo non ha sentito copie ripetute di nessuno");
    // il mobile non puo' parlare mentre sente un turno in corso
    run(w, all, 1.5);
    CHECK(n.rxOpen(w.now) == false, "turno finito");
  }
  // 2b) il rilascio del PTT subito dopo un pacchetto: l'ultimo pacchetto (corto) aspetta la cadenza e il ripetitore lo sente
  {
    World w; vs::Station a, c, n; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); c.begin(vs::Station::Role::Mobile, "IZ5ABC", kPos, &w.ports[2], 433475000);
    n.begin(vs::Station::Role::Node, "IU5HJU/N", kPos, &w.ports[3], 433475000);
    w.link(0, 3, -100); w.link(3, 2, -100); std::vector<vs::Station*> all{&a, &c, &n};
    uint8_t fr[16]; std::vector<vs::RxPacket> g;
    CHECK(a.pttStart(w.now), "PTT");
    for (int i = 0; i < 12 * 3 + 2; i++) { memset(fr, 3, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(c, g); }
    a.pttEnd(w.now);                                               // dopo 2 frame del quarto pacchetto: uscito da 0,08 s
    CHECK(a.finishing(), "l'ultimo pacchetto aspetta la cadenza");
    CHECK(!a.pttStart(w.now), "e intanto non si riparte");
    run(w, all, 1.0); drainAll(c, g);
    CHECK(!a.finishing() && a.txPackets() == 4, "poi e' uscito (%u pacchetti)", static_cast<unsigned>(a.txPackets()));
    CHECK(g.size() == 4 && g.back().n == 32, "C li ha tutti, l'ultimo con i 2 frame rimasti (%zu, %d byte)", g.size(), g.empty() ? 0 : g.back().n);
    run(w, all, 1.0);
    CHECK(!n.rxOpen(w.now) && n.relayedPackets() == 4, "il nodo ha ripetuto anche l'ultimo e il turno e' chiuso dal flag (%u)", static_cast<unsigned>(n.relayedPackets()));
  }
  // 3) due nodi che si sentono sulla stessa frequenza: ripete il migliore, l'altro tace
  {
    World w; vs::Station a, c, n1, n2;
    a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); c.begin(vs::Station::Role::Mobile, "IZ5ABC", kPos, &w.ports[2], 433475000);
    n1.begin(vs::Station::Role::Node, "IK5AAA/N", kPos, &w.ports[3], 433475000); n2.begin(vs::Station::Role::Node, "IK5BBB/N", kPos, &w.ports[4], 433475000);
    w.link(0, 3, -110); w.link(0, 4, -95);                         // n2 sente A meglio di n1 (15 dB)
    w.link(3, 4, -100); w.link(3, 2, -105); w.link(4, 2, -105);
    std::vector<vs::Station*> all{&a, &c, &n1, &n2};
    uint8_t fr[16]; std::vector<vs::RxPacket> gotC;
    CHECK(a.pttStart(w.now), "PTT");
    for (int p = 0; p < 10; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(c, gotC); }
    a.pttEnd(w.now); run(w, all, 0.5); drainAll(c, gotC);
    CHECK(n2.relayedPackets() >= 10 && n1.relayedPackets() == 0, "ripete solo il nodo che sente meglio (n2 %u, n1 %u)", static_cast<unsigned>(n2.relayedPackets()), static_cast<unsigned>(n1.relayedPackets()));
    CHECK(n1.relaySilent() || n1.relayedPackets() == 0, "n1 tace per tutto il turno");
    CHECK(gotC.size() >= 10 && gotC.size() <= 11 && c.dupPackets() == 0, "C riceve ogni pacchetto una sola volta, senza collisioni (%zu, doppi %u)", gotC.size(), static_cast<unsigned>(c.dupPackets()));
  }
  // 4) conflitto di frequenza: il nodo sente un altro nodo sullo stesso canale e non ripete
  {
    World w; vs::Station a, c, n1;
    a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); c.begin(vs::Station::Role::Mobile, "IZ5ABC", kPos, &w.ports[2], 433475000);
    n1.begin(vs::Station::Role::Node, "IK5AAA/N", kPos, &w.ports[3], 433475000);
    w.link(0, 3, -100); w.link(3, 2, -100);
    std::vector<vs::Station*> all{&a, &c, &n1};
    n1.nodeSeen("IK5ZZZ/N", 433500000, w.now);                     // 25 kHz: si sovrappone
    n1.nodeSeen("IK5YYY/N", 434200000, w.now);                     // canale diverso: nessun conflitto
    char names[4][10];
    CHECK(n1.conflicts(w.now, names, 4) == 1 && strcmp(names[0], "IK5ZZZ/N") == 0, "conflitto con IK5ZZZ/N");
    uint8_t fr[16]; std::vector<vs::RxPacket> gotC;
    CHECK(a.pttStart(w.now), "PTT");
    for (int p = 0; p < 3; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(c, gotC); }
    a.pttEnd(w.now); run(w, all, 0.5);
    CHECK(n1.relayedPackets() == 0 && gotC.empty(), "il nodo in conflitto non ripete (%u) e C non sente nulla", static_cast<unsigned>(n1.relayedPackets()));
    w.now += 2000; run(w, all, 0.01);
    CHECK(n1.conflicts(w.now) == 0, "dopo 30 minuti senza ascoltarlo il conflitto sparisce");
  }
  // 5) il canale occupato impedisce il PTT; un turno in corso pure
  {
    World w; vs::Station a, b; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); b.begin(vs::Station::Role::Mobile, "IK5PWR", kPos, &w.ports[1], 433475000);
    w.link(0, 1, -100); std::vector<vs::Station*> all{&a, &b};
    CHECK(a.pttStart(w.now), "A parte");
    CHECK(!a.pttStart(w.now), "A non riparte mentre parla");
    uint8_t fr[16]; for (int i = 0; i < 12; i++) { memset(fr, 1, 16); a.micFrame(fr, w.now); }
    run(w, all, 0.05);
    CHECK(!b.pttStart(w.now), "B: canale occupato (CAD), PTT rifiutato");
    run(w, all, 0.3);
    CHECK(b.rxOpen(w.now) && !b.pttStart(w.now), "B: sente un turno in corso, PTT rifiutato");
    run(w, all, 2.0);
    CHECK(!b.rxOpen(w.now), "dopo 1,5 s di silenzio il turno e' chiuso");
    a.pttEnd(w.now); run(w, all, 0.5); run(w, all, 2.0);
    CHECK(b.pttStart(w.now), "B puo' parlare a turno finito");
  }
  // 6) turno massimo: dopo 62 pacchetti si chiude da solo con il flag di fine
  {
    World w; vs::Station a, b; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); b.begin(vs::Station::Role::Mobile, "IK5PWR", kPos, &w.ports[1], 433475000);
    w.link(0, 1, -100); std::vector<vs::Station*> all{&a, &b};
    CHECK(a.pttStart(w.now), "PTT");
    uint8_t fr[16]; int n = 0; std::vector<vs::RxPacket> got;
    for (int i = 0; i < 12 * 70 && a.talking(); i++) { memset(fr, 7, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(b, got); n++; }
    CHECK(!a.talking() && a.turnLimitHit() && a.txPackets() == 62, "turno chiuso a %u pacchetti (30 s)", static_cast<unsigned>(a.txPackets()));
    run(w, all, 0.5); drainAll(b, got);
    CHECK(got.size() == 62 && !b.rxOpen(w.now), "B ha tutti i 62 pacchetti e il turno e' finito per il flag (%zu)", got.size());
    (void)n;
  }
  // 7) pacchetti persi: lostBefore dice quanti ne mancano
  {
    World w; vs::Station a, b; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); b.begin(vs::Station::Role::Mobile, "IK5PWR", kPos, &w.ports[1], 433475000);
    w.link(0, 1, -100, 0.3); std::vector<vs::Station*> all{&a, &b};
    CHECK(a.pttStart(w.now), "PTT");
    uint8_t fr[16]; int audio = 0, lost = 0; std::vector<vs::RxPacket> got;
    for (int p = 0; p < 30; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(b, got); }
    a.pttEnd(w.now); run(w, all, 0.5); drainAll(b, got);
    for (auto& p : got) { audio++; lost += p.lostBefore; }
    CHECK(audio < 31 && audio + lost <= 31 && audio + lost >= audio, "con il 30 %% di perdita: %d ricevuti, %d persi in mezzo", audio, lost);
    CHECK(audio > 10, "ma ne arriva una buona parte (%d)", audio);
  }
  // 8) identificazione del nodo
  {
    World w; vs::Station a, c, n; a.begin(vs::Station::Role::Mobile, "IU5HJU", kPos, &w.ports[0], 433475000); c.begin(vs::Station::Role::Mobile, "IZ5ABC", kPos, &w.ports[2], 433475000);
    n.begin(vs::Station::Role::Node, "IU5HJU/N", kPos, &w.ports[3], 433475000);
    w.link(0, 3, -100); w.link(3, 2, -100); std::vector<vs::Station*> all{&a, &c, &n};
    uint8_t fr[16]; std::vector<vs::RxPacket> g;
    CHECK(a.pttStart(w.now), "PTT");
    for (int p = 0; p < 4; p++) for (int i = 0; i < 12; i++) { memset(fr, p, 16); a.micFrame(fr, w.now); run(w, all, 0.040); drainAll(c, g); }
    a.pttEnd(w.now); run(w, all, 10);
    CHECK(n.identifications() == 0, "subito dopo il turno non si identifica ancora");
    run(w, all, 25);
    CHECK(n.identifications() == 1, "30 s dopo la fine della conversazione si identifica una volta (%u)", static_cast<unsigned>(n.identifications()));
    run(w, all, 2000);
    CHECK(n.identifications() == 1, "senza altra attivita' resta zitto");
  }
  CHECK(sizeof(vs::Station) < 4500, "Station occupa %zu byte (nessuna memoria dinamica)", sizeof(vs::Station));
  std::printf("firmware/v3 stazione voce standard V3 (voice_std_station.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
