// Ripetitore della voce standard V3 nel nodo (src/voice_repeater.h) con un mezzo radio simulato. Le mobili sono la sessione BLOCCATA di voice_direct.h (la stessa del firmware): mobile e nodi che si sentono
// o no, collisioni, CAD, elezione per qualita', conflitti di frequenza, identificazione, turno massimo, pacchetti persi.
#include <cstdio>
#include <cstring>
#include <vector>

#include "sim_voice_world.h"

using namespace v3;
using namespace vw;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void mob(LockedMobile& m, Rig& r, const char* call, int port) { m.begin(call, kPos, &r.w.ports[port]); r.add(m); }
static void node(vs::Repeater& n, Rig& r, const char* call, int port, long hz = 433475000) { n.begin(call, kPos, &r.w.ports[port], hz); r.add(n); }

int main() {
  // 1) diretta: A parla, B ascolta; A e B si sentono
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1);
    r.w.link(0, 1, -100);
    CHECK(a.pttStart(r.w.now), "PTT: canale libero");
    r.talk(a, 10); r.run(0.5);
    CHECK(b.got.size() >= 10 && b.got.size() <= 11, "B riceve i pacchetti della diretta (%zu)", b.got.size());
    CHECK(strcmp(b.rxCall(), "IU5HJU") == 0, "B sa chi parla: %s", b.rxCall());
    CHECK(!b.got.empty() && b.got[0].first && b.got[0].n == 192 && b.got[0].data[0] == 0 && b.got[5].data[0] == 5, "ordine e contenuto dei pacchetti");
    CHECK(a.txPackets() >= 10 && a.txPackets() <= 11, "A ha trasmesso %u pacchetti", static_cast<unsigned>(a.txPackets()));
    CHECK(b.sess.lostPackets() == 0, "nessun pacchetto perso");
  }
  // 2) un nodo fa da ripetitore: C sente solo il nodo
  {
    Rig r; LockedMobile a, b, c; vs::Repeater n; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
    r.w.link(0, 1, -100); r.w.link(0, 3, -105); r.w.link(3, 1, -105); r.w.link(3, 2, -105);          // A-B, A-N, N-B, N-C; C non sente A
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 10); r.run(0.5);
    CHECK(c.got.size() >= 10, "C, che non sente A, riceve %zu pacchetti dal nodo", c.got.size());
    CHECK(b.got.size() >= 10 && b.got.size() <= 11, "B sente A e il nodo ma riceve ogni pacchetto una volta sola (%zu)", b.got.size());
    CHECK(b.sess.dupPackets() >= 8 && b.sess.relayedHeard() >= 10, "B ha scartato %u copie doppie e sentito %u frame RELAYED", static_cast<unsigned>(b.sess.dupPackets()), static_cast<unsigned>(b.sess.relayedHeard()));
    CHECK(n.relayedPackets() >= 10 && n.relayedPackets() <= 11, "il nodo ha ritrasmesso %u pacchetti", static_cast<unsigned>(n.relayedPackets()));
    CHECK(strcmp(c.rxCall(), "IU5HJU") == 0, "C vede il nominativo della mobile, non quello del nodo: %s", c.rxCall());
    CHECK(n.dupPackets() == 0, "il nodo non ha sentito copie ripetute di nessuno");
    r.run(1.5);
    CHECK(!n.rxOpen(r.w.now), "turno finito");
  }
  // 2b) il rilascio del PTT subito dopo un pacchetto: l'ultimo pacchetto aspetta la cadenza e il ripetitore lo sente
  {
    Rig r; LockedMobile a, c; vs::Repeater n; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
    r.w.link(0, 3, -100); r.w.link(3, 2, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    uint8_t fr[16]; for (int i = 0; i < 12 * 3 + 2; i++) { memset(fr, 3, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    a.pttEnd(r.w.now);                                             // dopo 2 frame del quarto pacchetto: il terzo e' uscito da 0,08 s
    CHECK(a.talking() && !a.pttStart(r.w.now), "l'ultimo pacchetto aspetta la cadenza e intanto non si riparte");
    r.run(1.0);
    CHECK(!a.talking() && a.txPackets() == 4, "poi e' uscito (%u pacchetti)", static_cast<unsigned>(a.txPackets()));
    CHECK(c.got.size() == 4 && c.got.back().last, "C li ha tutti, l'ultimo con il flag di fine (%zu)", c.got.size());
    r.run(1.0);
    CHECK(!n.rxOpen(r.w.now) && n.relayedPackets() == 4, "il nodo ha ripetuto anche l'ultimo e il turno e' chiuso dal flag (%u)", static_cast<unsigned>(n.relayedPackets()));
  }
  // 3) due nodi che si sentono sulla stessa frequenza: ripete il migliore, l'altro tace
  {
    Rig r; LockedMobile a, c; vs::Repeater n1, n2; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n1, r, "IK5AAA/N", 3); node(n2, r, "IK5BBB/N", 4);
    r.w.link(0, 3, -110); r.w.link(0, 4, -95);                     // n2 sente A meglio di n1 (15 dB)
    r.w.link(3, 4, -100); r.w.link(3, 2, -105); r.w.link(4, 2, -105);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 10); r.run(0.5);
    CHECK(n2.relayedPackets() >= 10 && n1.relayedPackets() == 0, "ripete solo il nodo che sente meglio (n2 %u, n1 %u)", static_cast<unsigned>(n2.relayedPackets()), static_cast<unsigned>(n1.relayedPackets()));
    CHECK(n1.relaySilent() || n1.relayedPackets() == 0, "n1 tace per tutto il turno");
    CHECK(c.got.size() >= 10 && c.got.size() <= 11 && c.sess.dupPackets() == 0, "C riceve ogni pacchetto una sola volta, senza collisioni (%zu, doppi %u)", c.got.size(), static_cast<unsigned>(c.sess.dupPackets()));
  }
  // 4) conflitto di frequenza: il nodo sente un altro nodo sullo stesso canale e non ripete
  {
    Rig r; LockedMobile a, c; vs::Repeater n1; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n1, r, "IK5AAA/N", 3);
    r.w.link(0, 3, -100); r.w.link(3, 2, -100);
    n1.nodeSeen("IK5ZZZ/N", 433500000, r.w.now);                   // 25 kHz: si sovrappone
    n1.nodeSeen("IK5YYY/N", 434200000, r.w.now);                   // canale diverso: nessun conflitto
    char names[4][10];
    CHECK(n1.conflicts(r.w.now, names, 4) == 1 && strcmp(names[0], "IK5ZZZ/N") == 0, "conflitto con IK5ZZZ/N");
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 3); r.run(0.5);
    CHECK(n1.relayedPackets() == 0 && c.got.empty(), "il nodo in conflitto non ripete (%u) e C non sente nulla", static_cast<unsigned>(n1.relayedPackets()));
    r.w.now += 2000; r.run(0.01);
    CHECK(n1.conflicts(r.w.now) == 0, "dopo 30 minuti senza ascoltarlo il conflitto sparisce");
  }
  // 5) il canale occupato impedisce il PTT; un turno in corso pure
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); r.w.link(0, 1, -100);
    CHECK(a.pttStart(r.w.now), "A parte");
    CHECK(!a.pttStart(r.w.now), "A non riparte mentre parla");
    uint8_t fr[16]; for (int i = 0; i < 12; i++) { memset(fr, 1, 16); a.micFrame(fr, r.w.now); }
    r.run(0.05);
    CHECK(!b.pttStart(r.w.now), "B: canale occupato (CAD), PTT rifiutato");
    r.run(0.3);
    CHECK(b.rxOpen() && !b.pttStart(r.w.now), "B: sente un turno in corso, PTT rifiutato");
    r.run(2.0);
    CHECK(!b.rxOpen(), "dopo 1,5 s di silenzio il turno e' chiuso");
    a.pttEnd(r.w.now); r.run(0.5); r.run(2.0);
    CHECK(b.pttStart(r.w.now), "B puo' parlare a turno finito");
  }
  // 6) turno massimo: dopo 62 pacchetti si chiude da solo con il flag di fine
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); r.w.link(0, 1, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    uint8_t fr[16]; for (int i = 0; i < 12 * 70 && a.talking(); i++) { memset(fr, 7, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    CHECK(!a.talking() && a.sess.turnLimit() && a.txPackets() == 62, "turno chiuso a %u pacchetti (30 s)", static_cast<unsigned>(a.txPackets()));
    r.run(0.5);
    CHECK(b.got.size() == 62 && !b.rxOpen(), "B ha tutti i 62 pacchetti e il turno e' finito per il flag (%zu)", b.got.size());
  }
  // 7) pacchetti persi: lostBefore dice quanti ne mancano
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); r.w.link(0, 1, -100, 0.3);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 30); r.run(0.5);
    int audio = 0, lost = 0; for (auto& p : b.got) { audio++; lost += p.lostBefore; }
    CHECK(audio < 31 && audio + lost <= 31, "con il 30 %% di perdita: %d ricevuti, %d persi in mezzo", audio, lost);
    CHECK(audio > 10, "ma ne arriva una buona parte (%d)", audio);
    CHECK(b.sess.lostPackets() > 0, "e il ricevitore li ha contati (%u)", static_cast<unsigned>(b.sess.lostPackets()));
  }
  // 8) identificazione del nodo
  {
    Rig r; LockedMobile a, c; vs::Repeater n; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
    r.w.link(0, 3, -100); r.w.link(3, 2, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 4); r.run(10);
    CHECK(n.identifications() == 0, "subito dopo il turno non si identifica ancora");
    r.run(25);
    CHECK(n.identifications() == 1, "30 s dopo la fine della conversazione si identifica una volta (%u)", static_cast<unsigned>(n.identifications()));
    r.run(2000);
    CHECK(n.identifications() == 1, "senza altra attivita' resta zitto");
  }
  // 9) una mobile entra a meta' turno: sente l'audio subito e il nominativo al prossimo START
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); r.w.link(0, 1, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.w.link(0, 1, 0);                                             // B non sente i primi 3 pacchetti
    uint8_t fr[16]; for (int i = 0; i < 12 * 3; i++) { memset(fr, 1, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    r.w.link(0, 1, -100);
    for (int i = 0; i < 12 * 2; i++) { memset(fr, 2, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    CHECK(b.got.size() == 2 && b.got[0].first && !b.sess.peer()[0], "B sente l'audio subito ma non sa ancora chi parla (%zu pacchetti, nominativo '%s')", b.got.size(), b.sess.peer());
    for (int i = 0; i < 12 * 6; i++) { memset(fr, 3, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    r.run(0.5);
    CHECK(strcmp(b.sess.peer(), "IU5HJU") == 0, "al prossimo START (pacchetto 10) arriva il nominativo: '%s'", b.sess.peer());
    a.pttEnd(r.w.now); r.run(1.0);
  }
  // 10) la sessione bloccata e quella diretta: i frame della voce standard hanno START ogni 10 pacchetti, la sessione diretta scarta i RELAYED e la bloccata non chiama
  {
    vd::Session loc, dir; loc.begin("IU5HJU", kPos, true); dir.begin("IK5PWR", kPos, false);
    CHECK(loc.locked() && loc.state() == vd::State::Connected && loc.mode() == 0 && loc.rungNow() == 5 && !loc.call("IK5PWR", 0.0), "sessione bloccata: sempre collegata, 3200 a R5, non chiama");
    CHECK(!dir.locked() && dir.state() == vd::State::Listening && dir.rungNow() == vd::kCallRung, "sessione diretta: in ascolto a R10");
    uint8_t audio[192] = {0}, f[vd::kMaxFrame]; int starts = 0;
    CHECK(loc.startOver(0.0, true) == false && loc.startOver(0.0, false), "PTT: rifiutato a canale occupato, accettato a canale libero");
    for (int i = 0; i < 25; i++) { const size_t n = loc.txPacket(audio, 192, false, f, sizeof f, i * 0.48); vs::Frame fr; if (n && vs::dec(f, n, &fr) && fr.v.start) starts++; }
    CHECK(starts == 3, "START nei pacchetti 0, 10 e 20 (%d)", starts);
    uint8_t rel[vd::kMaxFrame]; const size_t n = loc.txPacket(audio, 192, false, f, sizeof f, 99.0);
    memcpy(rel, f, n); rel[2] = static_cast<uint8_t>(rel[2] | vd::kFlagRelayed);
    vd::Session rx; rx.begin("IZ5ABC", kPos, true); rx.onFrame(rel, n, -100, 5, 5, 1.0);
    CHECK(rx.relayedHeard() == 1 && rx.rxPackets() == 1, "la sessione bloccata ascolta anche un frame RELAYED");
    vs::Frame chk;
    CHECK(vs::dec(rel, n, &chk) && chk.relayed && vs::relayCopy(rel, n, f, sizeof f) == 0, "il ripetitore lo riconosce come voce standard RELAYED e non lo ripete");
    dir.onFrame(rel, n, -100, 5, 5, 1.0);
    CHECK(!dir.rxOver(), "la sessione diretta scarta i frame RELAYED");
  }
  CHECK(sizeof(vs::Repeater) < 3500, "Repeater occupa %zu byte (nessuna memoria dinamica)", sizeof(vs::Repeater));
  std::printf("firmware/v3 ripetitore della voce standard V3 (voice_repeater.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
