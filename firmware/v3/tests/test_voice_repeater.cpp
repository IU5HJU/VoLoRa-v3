// Ripetitore della voce standard V3 nel nodo (src/voice_repeater.h) con un mezzo radio simulato. Le mobili sono la sessione BLOCCATA di voice_direct.h (la stessa del firmware): mobile e nodi che si sentono
// o no, collisioni, CAD, elezione per qualita', conflitti di frequenza, identificazione, turno massimo, pacchetti persi.
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "../src/position.h"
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
    CHECK(a.got.empty() && strcmp(a.rxCall(), "IU5HJU") != 0, "A non riascolta le copie del nodo dei propri pacchetti dopo il rilascio del PTT (%zu pacchetti, chiamante %s)", a.got.size(), a.rxCall());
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
    CHECK(!a.talking() && a.txPackets() == 5, "poi e' uscito: START piccolo + 4 pacchetti (%u)", static_cast<unsigned>(a.txPackets()));
    CHECK(c.got.size() == 4 && c.got.back().last, "C li ha tutti, l'ultimo con il flag di fine (%zu)", c.got.size());
    r.run(1.0);
    CHECK(!n.rxOpen(r.w.now) && n.relayedPackets() == 5, "il nodo ha ripetuto anche lo START piccolo e l'ultimo, e il turno e' chiuso dal flag (%u)", static_cast<unsigned>(n.relayedPackets()));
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
  // 6) turno massimo: dopo 62 pacchetti (il START piccolo e 61 di audio) si chiude da solo con il flag di fine
  {
    Rig r; LockedMobile a, b; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); r.w.link(0, 1, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    uint8_t fr[16]; for (int i = 0; i < 12 * 70 && a.talking(); i++) { memset(fr, 7, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    CHECK(!a.talking() && a.sess.turnLimit() && a.txPackets() == 62, "turno chiuso a %u pacchetti (30 s)", static_cast<unsigned>(a.txPackets()));
    r.run(0.5);
    CHECK(b.got.size() == 61 && !b.rxOpen(), "B ha tutti i 61 pacchetti di audio (il 62esimo posto e' il START piccolo) e il turno e' finito per il flag (%zu)", b.got.size());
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
    CHECK(starts == 4, "START nei pacchetti 0, 1, 10 e 20 (%d)", starts);               // il pacchetto 0 senza START piccolo qui: tutti con audio
    uint8_t rel[vd::kMaxFrame]; const size_t n = loc.txPacket(audio, 192, false, f, sizeof f, 99.0);
    memcpy(rel, f, n); rel[2] = static_cast<uint8_t>(rel[2] | vd::kFlagRelayed);
    vd::Session rx; rx.begin("IZ5ABC", kPos, true); rx.onFrame(rel, n, -100, 5, 5, 1.0);
    CHECK(rx.relayedHeard() == 1 && rx.rxPackets() == 1, "la sessione bloccata ascolta anche un frame RELAYED");
    vs::Frame chk;
    CHECK(vs::dec(rel, n, &chk) && chk.relayed && vs::relayCopy(rel, n, f, sizeof f) == 0, "il ripetitore lo riconosce come voce standard RELAYED e non lo ripete");
    dir.onFrame(rel, n, -100, 5, 5, 1.0);
    CHECK(!dir.rxOver(), "la sessione diretta scarta i frame RELAYED");
  }
  // 11) ponte del reflector (09/12/2026): il nodo N1 sente A e manda su la voce; il reflector (qui un filo senza ritardo) la da a N2, che la trasmette in aria con RELAYED per C
  {
    struct Wire : vs::VoiceUplink {
      vs::Repeater* to = nullptr; Rig* rig = nullptr; int sent = 0; bool relayedSeen = false;
      void voiceUp(const uint8_t* f, size_t n) override {
        uint8_t c[vd::kMaxFrame]; if (n > sizeof c) return;
        if (f[2] & vs::kRelayedBit) relayedSeen = true;                                     // il nodo non deve mai mandare su una copia RELAYED
        memcpy(c, f, n); c[2] = static_cast<uint8_t>(c[2] | vs::kRelayedBit);              // il reflector le da gia' RELAYED
        sent++; to->downlink(c, n, rig->w.now);
      }
    };
    Rig r; LockedMobile a, c; vs::Repeater n1, n2; Wire up1, up2;
    mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n1, r, "IU5HJU/N", 3); node(n2, r, "IK5PWR/N", 4);
    up1.to = &n2; up1.rig = &r; up2.to = &n1; up2.rig = &r; n1.setUplink(&up1); n2.setUplink(&up2);
    r.w.link(0, 3, -100); r.w.link(4, 2, -100);                    // A sente N1; C sente solo N2; N1 e N2 non si sentono in aria
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 10); r.run(1.0);
    CHECK(up1.sent >= 10 && up1.sent <= 11 && n1.uplinked() == static_cast<uint32_t>(up1.sent), "N1 manda su i pacchetti che sente in aria (%d)", up1.sent);
    CHECK(c.got.size() >= 10 && c.got.size() <= 11 && strcmp(c.rxCall(), "IU5HJU") == 0, "C, lontano, li sente da N2 una volta sola (%zu) e sa chi parla: %s", c.got.size(), c.rxCall());
    CHECK(n2.downSent() >= 10 && n2.downDropped() == 0 && n2.uplinked() == 0 && up2.sent == 0, "N2 ha trasmesso %u pacchetti e non ha rimandato su niente", static_cast<unsigned>(n2.downSent()));
    CHECK(!up1.relayedSeen && !up2.relayedSeen, "nessuna copia RELAYED mandata su: niente giri a vuoto");
    CHECK(n2.voiceActive(r.w.now), "il turno da Internet e' ancora aperto (il flag di fine non c'e': la mobile ha rilasciato il PTT a pacchetto pieno)");
    r.run(2.0);
    CHECK(!n2.voiceActive(r.w.now), "dopo 1,5 s di silenzio il turno da Internet e' chiuso");
    r.run(31);
    CHECK(n2.identifications() == 1, "N2 si identifica dopo il turno ricevuto da Internet (%u)", static_cast<unsigned>(n2.identifications()));
  }
  // 11b) l'aria ha la precedenza: un frame da Internet mentre N sente un turno in aria o il canale e' occupato si scarta; senza RELAYED (frame non del reflector) non si trasmette
  {
    Rig r; LockedMobile a, b; vs::Repeater n; mob(a, r, "IU5HJU", 0); mob(b, r, "IK5PWR", 1); node(n, r, "IZ5ZZZ/N", 3);
    r.w.link(0, 3, -100); r.w.link(3, 1, -100);
    uint8_t audio[192] = {1}, f[vd::kMaxFrame];
    vd::Session loc; loc.begin("IW5AAA", kPos, true); loc.startOver(0.0, false);
    size_t len = loc.txPacket(audio, 192, false, f, sizeof f, 0.0);
    CHECK(a.pttStart(r.w.now), "PTT");
    uint8_t fr[16]; for (int i = 0; i < 12 * 2; i++) { memset(fr, 1, 16); a.micFrame(fr, r.w.now); r.run(0.040); }
    uint8_t rel[vd::kMaxFrame]; memcpy(rel, f, len); rel[2] = static_cast<uint8_t>(rel[2] | vs::kRelayedBit);
    n.downlink(rel, len, r.w.now);
    CHECK(n.downSent() == 0 && n.downDropped() == 1, "turno in aria in corso: il frame da Internet si scarta (%u)", static_cast<unsigned>(n.downDropped()));
    a.pttEnd(r.w.now); r.run(3.0);
    n.downlink(f, len, r.w.now);                                   // senza RELAYED: non e' una copia del reflector
    CHECK(n.downSent() == 0, "un frame non RELAYED dal reflector non si trasmette");
    n.downlink(rel, len, r.w.now);
    CHECK(n.downSent() == 1, "a canale libero si trasmette");
  }
  // 11c) «solo radio» (VRETE OFF, 09/12/2026): il nodo ripete in aria ma NON porta il turno in rete
  {
    struct Count : vs::VoiceUplink { int n = 0; void voiceUp(const uint8_t*, size_t) override { n++; } };
    for (int radioOnly = 0; radioOnly < 2; radioOnly++) {
      Rig r; LockedMobile a, c; vs::Repeater n; Count up; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
      n.setUplink(&up); a.sess.setRadioOnly(radioOnly != 0);
      r.w.link(0, 3, -100); r.w.link(3, 2, -100);
      CHECK(a.pttStart(r.w.now), "PTT");
      r.talk(a, 6); r.run(1.0);
      CHECK(c.got.size() >= 6 && n.relayedPackets() >= 6, "il nodo ripete in aria in ogni caso (%zu)", c.got.size());
      CHECK(radioOnly ? up.n == 0 : up.n >= 6, "VRETE %s: pacchetti mandati in rete %d", radioOnly ? "OFF" : "ON", up.n);
      CHECK(strcmp(c.rxCall(), "IU5HJU") == 0, "il bit solo-radio non rovina il frame: C sa chi parla (%s)", c.rxCall());
    }
    vd::Session dir; dir.begin("IK5PWR", kPos, false);
    uint8_t audio[192] = {0}, f[vd::kMaxFrame]; vd::Session loc; loc.begin("IU5HJU", kPos, true); loc.setRadioOnly(true); loc.startOver(0.0, false);
    const size_t len = loc.txPacket(audio, 192, false, f, sizeof f, 0.0);
    CHECK(len && (f[2] & vd::kFlagRadioOnly), "la sessione bloccata con VRETE OFF mette il bit 6");
    dir.onFrame(f, len, -100, 5, 5, 1.0);
    CHECK(!dir.rxOver(), "la voce diretta scarta un frame con il bit 6 (riservato)");
  }
  // 13) NODO 14/8: lo stesso frame del riferimento Python, e due nodi sulla stessa frequenza che si sentono si accorgono del conflitto da soli (prima serviva nodeSeen a mano)
  {
    uint8_t f[16];
    const size_t k = mesh::encNodeInfo(f, sizeof f, "IU5HJU/N", 77, 433475, 3);
    const uint8_t want[14] = {0x3e, 0x08, 0x4d, 0xf1, 0x92, 0x51, 0xf9, 0x58, 0x4d, 0x00, 0x06, 0x9d, 0x43, 0x03};     // tools/frame_mesh.py enc_node_info("IU5HJU/N", 77, 433475, 3)
    mesh::NodeInfoFrame ni;
    CHECK(k == 14 && memcmp(f, want, 14) == 0, "frame NODO identico al riferimento Python");
    CHECK(mesh::decodeNodeInfo(want, 14, &ni) && strcmp(ni.call, "IU5HJU/N") == 0 && ni.nodeId == 77 && ni.serviceKhz == 433475 && ni.caps == 3, "e si rilegge");
    Rig r; LockedMobile a; vs::Repeater n1, n2; mob(a, r, "IU5HJU", 0); node(n1, r, "IU5HJU/N", 3); node(n2, r, "IK5ZZZ/N", 4);
    r.w.link(0, 3, -100); r.w.link(3, 4, -100);                    // A sente N1, N1 e N2 si sentono
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 4); r.run(40);                                       // N1 si identifica 30 s dopo il turno, con il frame NODO
    char names[4][10];
    CHECK(n1.identifications() == 1 && n2.conflicts(r.w.now, names, 4) == 1 && strcmp(names[0], "IU5HJU/N") == 0, "N2 sente il frame NODO di N1 e segnala il conflitto (stessa frequenza)");
    CHECK(n1.conflicts(r.w.now) == 0, "N1 non si segnala conflitto con se' stesso");
  }
  // 14) intervallo di identificazione (IDINT, 09/12/2026): di base 10 minuti, configurabile da 1 a 10
  {
    vs::Identification def, uno, fuori;
    uno.setEveryMinutes(1); fuori.setEveryMinutes(11);                      // 11 e' fuori campo: resta 10
    for (double t : {0.0, 20.0, 40.0, 55.0}) { def.turnEnded(t); uno.turnEnded(t); fuori.turnEnded(t); }
    CHECK(!def.due(60.0) && uno.due(60.0) && !fuori.due(60.0), "con attivita' continua: ogni 1 minuto si identifica, di base (10) e fuori campo (resta 10) no");
  }
  // 15) un pacchetto START con l'intestazione illeggibile non si butta: l'audio si ascolta (09/12/2026)
  {
    vd::Session tx, rx; tx.begin("IU5HJU", kPos, true); rx.begin("IZ5FSN", kPos, true);
    uint8_t audio[192] = {1}, f[vd::kMaxFrame];
    tx.startOver(0.0, false);
    const size_t n0 = tx.txPacket(audio, 192, false, f, sizeof f, 0.0);                       // seq 0, con START
    uint8_t bad[vd::kMaxFrame]; memcpy(bad, f, n0); bad[10] = 2;                              // tipo di posizione sconosciuto: l'intestazione non si legge
    rx.onFrame(bad, n0, -90, 5, 5, 1.0);
    CHECK(rx.rxPackets() == 1 && rx.startBad() == 1 && rx.rejected() == 0 && !rx.peer()[0] && rx.audioQueued() == 1, "START illeggibile: l'audio c'e', il nominativo no, nessun pacchetto perso");
    const size_t n1 = tx.txPacket(audio, 192, false, f, sizeof f, 0.48);
    rx.onFrame(f, n1, -90, 5, 5, 1.5);
    CHECK(rx.rxPackets() == 2 && rx.lostPackets() == 0 && rx.audioQueued() == 2, "il turno prosegue senza buchi");
    uint8_t junk[40] = {0x3E, 13, 1, 0}; rx.onFrame(junk, sizeof junk, -90, 5, 5, 2.0);       // un START troppo corto non e' voce
    CHECK(rx.rejected() == 1, "un frame che non e' voce si scarta e si conta");
  }
  // 16) parita' XOR (come la v2, 09/12/2026): un pacchetto perso per gruppo si rifa'; due no
  {
    auto run = [&](std::vector<int> drop, int npk, uint32_t* rec, uint32_t* lost, int* queued, int* lostBeforeSum) {
      vd::Session tx, rx; tx.begin("IU5HJU", kPos, true); rx.begin("IZ5FSN", kPos, true);
      uint8_t f[vd::kMaxFrame], pf[vd::kParityLen]; tx.startOver(0.0, false);
      double t = 1.0; *queued = 0; *lostBeforeSum = 0; int sentData = 0; (void)sentData;
      for (int i = 0; i < npk; i++, t += 0.48) {
        uint8_t audio[192]; for (int k = 0; k < 192; k++) audio[k] = static_cast<uint8_t>(i * 7 + k);
        const bool last = i == npk - 1;
        const size_t n = tx.txPacket(audio, 192, last, f, sizeof f, t);
        bool dropped = false; for (int d : drop) if (d == i) dropped = true;
        if (!dropped) rx.onFrame(f, n, -90, 5, 5, t);
        if (tx.parityPending()) { const size_t pl = tx.parityFrame(pf, sizeof pf); rx.onFrame(pf, pl, -90, 5, 5, t + 0.2); }
        rx.tick(t + 0.2);
        vd::RxAudio a; while (rx.popAudio(&a)) { (*queued)++; *lostBeforeSum += a.lostBefore; if (a.n == 192 && !a.lostBefore) { /* contenuto controllato sotto */ } }
      }
      for (int k = 0; k < 8; k++) { rx.tick(t + 2.0 + k); vd::RxAudio a; while (rx.popAudio(&a)) { (*queued)++; *lostBeforeSum += a.lostBefore; } }
      *rec = rx.recovered(); *lost = rx.lostPackets();
    };
    uint32_t rec, lost; int q, lb;
    run({}, 8, &rec, &lost, &q, &lb);
    CHECK(rec == 0 && lost == 0 && q == 8 && lb == 0, "senza perdite: 8 pacchetti, niente da rifare");
    run({2}, 8, &rec, &lost, &q, &lb);
    CHECK(rec == 1 && q == 8 && lb == 0, "un pacchetto perso nel gruppo: rifatto con la parita', nessun buco (%u rifatti, %d ascoltati)", rec, q);
    run({0}, 8, &rec, &lost, &q, &lb);
    CHECK(rec == 1 && q == 8 && lb == 0, "anche il pacchetto START (il numero 0) si rifa' (senza nominativo)");
    run({1, 2}, 8, &rec, &lost, &q, &lb);
    CHECK(rec == 0 && q == 6 && lb == 2, "due persi nello stesso gruppo: non si rifanno, restano 2 buchi (%d ascoltati, %d buchi)", q, lb);
    run({1, 5}, 8, &rec, &lost, &q, &lb);
    CHECK(rec == 2 && q == 8 && lb == 0, "uno per gruppo in due gruppi: si rifanno tutti e due");
    run({5}, 6, &rec, &lost, &q, &lb);                                   // gruppo finale parziale: 4 e 5, il 5 e' l'ultimo e si perde
    CHECK(rec == 1 && q == 6, "l'ultimo pacchetto del turno, perso, si rifa' dalla parita' del gruppo parziale (%d)", q);
    // il contenuto rifatto e' identico all'originale
    vd::Session tx, rx; tx.begin("IU5HJU", kPos, true); rx.begin("IZ5FSN", kPos, true);
    uint8_t f[vd::kMaxFrame], pf[vd::kParityLen]; tx.startOver(0.0, false); uint8_t want[192];
    for (int i = 0; i < 4; i++) {
      uint8_t audio[192]; for (int k = 0; k < 192; k++) audio[k] = static_cast<uint8_t>(i * 31 + k * 3);
      if (i == 2) memcpy(want, audio, 192);
      const size_t n = tx.txPacket(audio, 192, false, f, sizeof f, 1.0 + i * 0.48);
      if (i != 2) rx.onFrame(f, n, -90, 5, 5, 1.0 + i * 0.48);
    }
    CHECK(tx.parityPending(), "dopo 4 pacchetti la parita' e' pronta");
    const size_t pl = tx.parityFrame(pf, sizeof pf); rx.onFrame(pf, pl, -90, 5, 5, 2.6);
    vd::RxAudio a; int i = 0; bool same = false; while (rx.popAudio(&a)) { if (i == 2) same = a.n == 192 && memcmp(a.data, want, 192) == 0; i++; }
    CHECK(i == 4 && same, "l'audio rifatto e' identico a quello perso");
  }
  // 17) START con la posizione da locatore fisso (LOC): si legge (09/12/2026: prima usciva binaria col tipo 0 e il nominativo non arrivava mai)
  {
    uint8_t blk[7]; v3::Position pos;
    CHECK(v3::locatorBlock("JN53ml", blk) && blk[0] == 0 && std::memcmp(blk + 1, "JN53ml", 6) == 0 && v3::positionFromBlock(blk, pos), "il blocco del locatore fisso e' tipo 0 con le 6 lettere, e si rilegge");
    vd::Session tx, rx; tx.begin("IU5HJU", blk, true); rx.begin("IZ5FSN", kPos, true);
    uint8_t audio[192] = {1}, f[vd::kMaxFrame]; tx.startOver(0.0, false);
    const size_t n = tx.txPacket(audio, 192, false, f, sizeof f, 0.0);
    rx.onFrame(f, n, -90, 5, 5, 1.0);
    CHECK(rx.startBad() == 0 && std::strcmp(rx.peer(), "IU5HJU") == 0 && rx.havePeerPos(), "il START col locatore fisso si legge: nominativo e posizione arrivano");
    uint8_t bin[7] = {0, 0xBE, 0x4F, 0xA5, 0x87, 0xBB, 0xBC};            // quello che usciva prima
    vd::Session tx2, rx2; tx2.begin("IU5HJU", bin, true); rx2.begin("IZ5FSN", kPos, true); tx2.startOver(0.0, false);
    const size_t n2 = tx2.txPacket(audio, 192, false, f, sizeof f, 0.0); rx2.onFrame(f, n2, -90, 5, 5, 1.0);
    CHECK(rx2.startBad() == 1 && vd::startWhy(f, n2) == 2, "il blocco binario col tipo 0 e' proprio il caso che falliva (motivo 2)");
  }
  // 19b) il BEACON dell'ora a R10 del nodo A RIPOSO (17/12/2026): stessa regola di tempo, senza uscita di gradino
  {
    struct Clk2 : vs::TimeSource { uint64_t u = 1'800'000'000'000ull; bool timeNow(uint64_t* o, uint16_t* sg, uint8_t* hp) override { *o = u; *sg = 80; *hp = 0; return true; } };
    auto count = [&](bool busy, bool on, bool* decodedOk) {
      Rig r; vs::Repeater n; Clk2 c; node(n, r, "IU5HJU/N", 3); n.setTimeSource(&c, 600.0); n.setTime10(on);
      int got = 0; uint8_t f[24]; const uint64_t base = c.u;
      for (uint64_t t = 0; t < 1'300'000; t += 100) { c.u = base + t; const size_t k = n.timeBeacon10AtRest(0, busy, f, sizeof f);
        if (k) { got++; mesh::BeaconTime bt; if (decodedOk) *decodedOk = mesh::decodeBeaconTime(f, k, &bt) && bt.hasTime && std::string(bt.call) == "IU5HJU/N" && bt.utcMs >= base; } }
      return got; };
    bool dec = false;
    CHECK(count(false, true, &dec) == 2 && dec, "a riposo: un BEACON dell'ora a R10 ogni 10 minuti (due in 1300 s), con l'ora e il nominativo del nodo");
    CHECK(count(true, true, nullptr) == 0, "canale occupato per tutta la finestra: niente (al massimo 4 tentativi)");
    CHECK(count(false, false, nullptr) == 0, "con il flag time10 spento non esce");
  }
  // 19) il nodo come riferimento d'ora (11/12/2026): un BEACON con l'ora ogni minuto, a canale libero e senza voce in corso; senza ora niente
  {
    struct Clk : vs::TimeSource { bool ok = true; uint64_t base = 1'800'000'000'000ull; double* now = nullptr;
      bool timeNow(uint64_t* u, uint16_t* sg, uint8_t* hp) override { if (!ok) return false; *u = base + static_cast<uint64_t>(*now * 1000.0); *sg = 120; *hp = 0; return true; } };
    Rig r; vs::Repeater n; Clk clk; clk.now = &r.w.now; node(n, r, "IU5HJU/N", 3); n.setTimeSource(&clk, 60.0);
    r.w.link(3, 1, -90);                                                  // la porta 1 e' una mobile finta che ascolta soltanto
    auto drain = [&](std::vector<std::vector<uint8_t>>* out) { uint8_t b[300]; double rs, sn; size_t k; while ((k = r.w.ports[1].poll(b, sizeof b, &rs, &sn)) > 0) out->emplace_back(b, b + k); };
    std::vector<std::vector<uint8_t>> got;
    clk.ok = false; r.run(30.0); drain(&got);
    CHECK(got.empty() && n.timeBeacons() == 0, "senza un'ora il nodo non manda nessun BEACON con l'ora (%zu)", got.size());
    clk.ok = true; r.run(2.0); drain(&got);
    CHECK(n.timeBeacons() == 1 && got.size() == 1, "appena ha l'ora manda il BEACON (%u)", static_cast<unsigned>(n.timeBeacons()));
    mesh::BeaconTime bt;
    CHECK(!got.empty() && got[0].size() == 16 && mesh::decodeBeaconTime(got[0].data(), got[0].size(), &bt) && bt.hasTime && !strcmp(bt.call, "IU5HJU/N") && bt.sigmaMs == 120 && bt.hops == 0 && bt.utcMs >= clk.base && bt.utcMs < clk.base + 40000, "il BEACON: nominativo /N, incertezza 120 ms, 0 salti, UTC dell'inizio");
    got.clear(); r.run(125.0); drain(&got);
    CHECK(n.timeBeacons() == 3 && got.size() == 2, "poi uno ogni minuto (%u)", static_cast<unsigned>(n.timeBeacons()));
    // di base uno ogni 10 minuti (non invasivo), il primo dopo 5-25 s dall'avvio (dal nominativo), e si puo' spegnere
    { Rig r2; vs::Repeater n2; Clk c2; c2.now = &r2.w.now; node(n2, r2, "IU5HJU/N", 3); n2.setTimeSource(&c2);
      r2.w.link(3, 1, -90);
      CHECK(n2.timeEvery() == 600.0, "di base un BEACON con l'ora ogni 10 minuti");
      r2.run(4.0); CHECK(n2.timeBeacons() == 0, "non esce nei primi secondi");
      r2.run(30.0); CHECK(n2.timeBeacons() == 1, "il primo esce entro 25 s dall'avvio (%u)", static_cast<unsigned>(n2.timeBeacons()));
      r2.run(500.0); CHECK(n2.timeBeacons() == 1, "poi niente per 10 minuti (%u)", static_cast<unsigned>(n2.timeBeacons()));
      r2.run(120.0); CHECK(n2.timeBeacons() == 2, "e uno dopo 10 minuti (%u)", static_cast<unsigned>(n2.timeBeacons()));
      n2.setTimeEvery(0); r2.run(1300.0); CHECK(n2.timeBeacons() == 2, "con 0 minuti e' spento"); }
    // a R10 (11/12/2026): una volta per periodo, a un istante dettato dall'orologio e dal nominativo, nella finestra RISERVATA ai nodi (8,1-8,4 s del ciclo da 10 s, che le mobili non usano)
    { Rig r3; vs::Repeater n3; Clk c3; c3.now = &r3.w.now; node(n3, r3, "IU5HJU/N", 3); n3.setTimeSource(&c3, 600.0);
      r3.w.link(3, 1, -90); r3.w.link(3, 2, -90); r3.w.ports[2].listen = 10;                // la 1 ascolta a R5, la 2 a R10 (voce diretta a riposo)
      auto take = [&](int port, std::vector<std::vector<uint8_t>>* out) { uint8_t b[300]; double rs, sn; size_t k; while ((k = r3.w.ports[port].poll(b, sizeof b, &rs, &sn)) > 0) out->emplace_back(b, b + k); };
      std::vector<std::vector<uint8_t>> g5, g10; std::vector<double> at10;
      for (int t = 0; t < 1250 * 10; t++) { r3.run(0.1); take(1, &g5); const size_t before = g10.size(); take(2, &g10); if (g10.size() > before) at10.push_back(r3.w.now); }
      mesh::BeaconTime b10;
      CHECK(n3.timeBeacons() == 3 && n3.timeBeacons10() == 2 && g10.size() == 2 && at10.size() == 2, "in 1250 s: 3 beacon a R5 (primo dopo l'avvio) e 2 a R10, uno per periodo (%u, %u)", static_cast<unsigned>(n3.timeBeacons()), static_cast<unsigned>(n3.timeBeacons10()));
      CHECK(g5.size() == 3, "quelli a R10 non li sentono le mobili a R5 (%zu)", g5.size());
      CHECK(!g10.empty() && mesh::decodeBeaconTime(g10[0].data(), g10[0].size(), &b10) && b10.hasTime && !strcmp(b10.call, "IU5HJU/N") && b10.sigmaMs == 120, "il BEACON a R10 e' lo stesso formato con l'ora");
      bool inWin = !at10.empty(); for (double t : at10) { const double ph = std::fmod(t, 10.0) - frameAirtimeS(10, 16); inWin = inWin && ph >= 8.0 && ph < 8.7; }       // l'istante di partenza (t = fine trasmissione nel mondo di prova)
      CHECK(inWin, "il BEACON a R10 parte sempre nella finestra riservata ai nodi (8,0-8,7 s del ciclo da 10 s)");
      CHECK(at10.size() == 2 && std::fabs((at10[1] - at10[0]) - 600.0) < 0.5, "e a distanza di un periodo (600 s): %.1f", at10.size() == 2 ? at10[1] - at10[0] : 0.0);
      CHECK(r3.w.ports[3].rung == 5, "dopo il R10 il nodo e' tornato al gradino della voce"); }
    // un nodo e una mobile con lo stesso nominativo base (IU5HJU e IU5HJU/N): la finestra dei nodi non e' mai quella delle mobili, qualunque sia lo slot della mobile
    { vd::Session m; m.begin("IU5HJU", kPos); vs::Repeater n; n.begin("IU5HJU/N", kPos, nullptr, 433475000);
      bool apart = true; for (int slot = 0; slot < vd::kSearchSlots; slot++) apart = apart && (slot * vd::kSearchSlotS + vd::kSearchStartS + frameAirtimeS(10, static_cast<int>(vd::kSessCqTimeLen)) <= vd::kNodeWindowS + 0.15);
      CHECK(apart && vd::kNodeWindowS == vd::kSearchSlots * vd::kSearchSlotS, "i CQ delle mobili (4 slot, partenza nei primi 0,2 s, 1,8 s in aria) finiscono entro l'inizio della finestra dei nodi");
      CHECK(m.searchSlot() >= 0 && m.searchSlot() < vd::kSearchSlots && n.timeSlotHash() != 0, "lo slot della mobile e' fra 0 e 3 e il nodo usa un altro hash"); }
    // REGOLA AUTOMATICA: con almeno 3 turni di voce nel periodo precedente il BEACON a R10 si salta (le mobili sentono gia' il R5); con meno si manda; 0 = non salta mai
    { Rig r6; vs::Repeater n6; Clk c6; c6.now = &r6.w.now; node(n6, r6, "IU5HJU/N", 3); n6.setTimeSource(&c6, 600.0);
      LockedMobile m6; mob(m6, r6, "IK5PWR", 0); r6.w.link(0, 3, -100); r6.w.link(3, 2, -90); r6.w.ports[2].listen = 10;
      CHECK(n6.time10Skip() == 3, "di base si salta con 3 turni nel periodo");
      const double slot = static_cast<double>(n6.timeSlotHash() % 60u) * 10.0 + 8.4;              // l'istante del nodo dentro il periodo (finestra 8,1-8,4 s)
      auto upTo = [&](double t) { if (t > r6.w.now) r6.run(t - r6.w.now); };
      upTo(slot + 5.0);                                                                            // periodo 1: nessun turno
      CHECK(n6.timeBeacons10() == 1 && n6.timeBeacons10Skipped() == 0, "periodo senza voce: il R10 esce (%u, saltati %u)", static_cast<unsigned>(n6.timeBeacons10()), static_cast<unsigned>(n6.timeBeacons10Skipped()));
      for (int k = 0; k < 3; k++) { upTo(600.0 + slot - 120.0 + 20.0 * k); CHECK(m6.pttStart(r6.w.now), "PTT %d", k); r6.talk(m6, 3); }       // tre turni poco prima dello slot del periodo 2
      upTo(600.0 + slot + 5.0);
      CHECK(n6.recentTurns(r6.w.now) >= 3 && n6.timeBeacons10() == 1 && n6.timeBeacons10Skipped() == 1, "periodo con 3 turni: il R10 e' saltato (turni %u, R10 %u, saltati %u)", n6.recentTurns(r6.w.now), static_cast<unsigned>(n6.timeBeacons10()), static_cast<unsigned>(n6.timeBeacons10Skipped()));
      CHECK(n6.timeBeacons() >= 2, "il R5 esce comunque");
      upTo(1200.0 + slot + 5.0);
      CHECK(n6.timeBeacons10() == 2 && n6.timeBeacons10Skipped() == 1, "periodo dopo, tornato calmo: il R10 esce di nuovo (%u)", static_cast<unsigned>(n6.timeBeacons10())); }
    { Rig r7; vs::Repeater n7; Clk c7; c7.now = &r7.w.now; node(n7, r7, "IU5HJU/N", 3); n7.setTimeSource(&c7, 600.0); n7.setTime10Skip(0);
      LockedMobile m7; mob(m7, r7, "IK5PWR", 0); r7.w.link(0, 3, -100); r7.w.link(3, 2, -90); r7.w.ports[2].listen = 10;
      const double slot = static_cast<double>(n7.timeSlotHash() % 60u) * 10.0 + 8.4;
      for (int k = 0; k < 5; k++) { if (600.0 + slot - 200.0 + 20.0 * k > r7.w.now) r7.run(600.0 + slot - 200.0 + 20.0 * k - r7.w.now); m7.pttStart(r7.w.now); r7.talk(m7, 3); }
      r7.run(600.0 + slot + 5.0 - r7.w.now);
      CHECK(n7.timeBeacons10Skipped() == 0 && n7.timeBeacons10() == 2, "con 0 la regola e' spenta: esce sempre (%u)", static_cast<unsigned>(n7.timeBeacons10())); }
    // regressione del 12/12/2026: il nodo a riposo (ora valida, nessuna voce) NON fa il CAD a ogni giro: il CAD interrompe la ricezione e il nodo restava sordo («sentiti in aria 0»)
    { Rig rq; vs::Repeater nq; Clk cq; cq.now = &rq.w.now; node(nq, rq, "IU5HJU/N", 3); nq.setTimeSource(&cq, 600.0);
      rq.w.link(3, 2, -90); rq.w.ports[2].listen = 10; rq.run(300.0);
      CHECK(rq.w.ports[3].busyCalls < 20, "nodo a riposo per 300 s: pochi CAD a R5 (%u)", static_cast<unsigned>(rq.w.ports[3].busyCalls)); }
    // flag spento: nessun beacon a R10, quello a R5 resta
    { Rig r5; vs::Repeater n5; Clk c5; c5.now = &r5.w.now; node(n5, r5, "IU5HJU/N", 3); n5.setTimeSource(&c5, 600.0); n5.setTime10(false);
      r5.w.link(3, 2, -90); r5.w.ports[2].listen = 10; r5.run(1300.0);
      CHECK(n5.timeBeacons() >= 2 && n5.timeBeacons10() == 0 && !n5.time10(), "con il flag spento: R5 si' (%u), R10 no (%u)", static_cast<unsigned>(n5.timeBeacons()), static_cast<unsigned>(n5.timeBeacons10())); }
    // R10 occupato: ritenta nella finestra dei cicli dopo, al massimo 4 volte
    { Rig r4; vs::Repeater n4; Clk c4; c4.now = &r4.w.now; node(n4, r4, "IU5HJU/N", 3); n4.setTimeSource(&c4, 600.0);
      r4.w.link(3, 2, -90); r4.w.ports[2].listen = 10; r4.w.ports[3].r10busy = true;
      r4.run(700.0);
      CHECK(n4.timeBeacons() >= 1 && n4.timeBeacons10() == 0 && n4.timeBeacons10Busy() == 4, "R10 occupato: 4 tentativi (%u), nessun beacon a R10 (%u)", static_cast<unsigned>(n4.timeBeacons10Busy()), static_cast<unsigned>(n4.timeBeacons10()));
      r4.w.ports[3].r10busy = false; r4.run(600.0);
      CHECK(n4.timeBeacons10() == 1, "libero al periodo dopo: esce (%u)", static_cast<unsigned>(n4.timeBeacons10())); }
    // con un turno in corso non esce: la voce ha la precedenza
    LockedMobile a; mob(a, r, "IK5PWR", 0); r.w.link(0, 3, -100);
    got.clear(); const uint32_t before = n.timeBeacons();
    r.run(55.0);                                                          // quasi scaduto il minuto
    CHECK(a.pttStart(r.w.now), "PTT"); r.talk(a, 6);
    const uint32_t during = n.timeBeacons(); r.run(3.0);
    CHECK(during == before || n.timeBeacons() == before + 1, "non esce nel mezzo di un turno");
  }

  // 18) ripetitore isofrequenza SPENTO (09/12/2026): il nodo ascolta lo stesso, manda in rete, e trasmette in radio cio' che arriva da Internet; non ripete radio->radio
  {
    struct Count : vs::VoiceUplink { int n = 0, q = 0; uint8_t rep[32] = {0}; size_t qlen = 0;
      void voiceUp(const uint8_t*, size_t) override { n++; }
      void qualityUp(const uint8_t* r, size_t l) override { q++; qlen = l; if (l <= sizeof rep) memcpy(rep, r, l); } };
    Rig r; LockedMobile a, c; vs::Repeater n; Count up; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
    n.setUplink(&up); n.setRelay(false);
    r.w.link(0, 3, -100); r.w.link(3, 2, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.talk(a, 6); r.run(1.0);
    CHECK(up.n >= 6 && n.relayedPackets() == 0 && c.got.empty(), "senza ripetitore: i pacchetti sentiti vanno in rete (%d), niente copia in aria (%u), C non li sente (%zu)", up.n, static_cast<unsigned>(n.relayedPackets()), c.got.size());
    CHECK(strcmp(n.rxCall(), "IU5HJU") == 0 && n.rxPackets() >= 6, "il nodo ascolta e sa chi parla: %s", n.rxCall());
    r.run(5.0);                                                                       // a fine turno il nodo manda su UN rapporto di ricezione (19 byte, come la v2)
    CHECK(up.q == 1 && up.qlen == 19 && up.rep[0] == 1 && up.rep[4] == 4 && (up.rep[5] & 2) && ((up.rep[6] << 8) | up.rep[7]) == up.n && up.rep[9] == 0, "rapporto di qualita': %d rapporti, %zu byte, ricevuti %d su %d, persi %d, flag %d, modo %d", up.q, up.qlen, (up.rep[6] << 8) | up.rep[7], up.n, up.rep[9], up.rep[5], up.rep[4]);
    vd::Session loc; loc.begin("IK5ZZZ", kPos, true); loc.setRadioOnly(false); loc.startOver(0.0, false);
    uint8_t audio[192] = {2}, f[vd::kMaxFrame]; const size_t len = loc.txPacket(audio, 192, false, f, sizeof f, 0.0);
    f[2] = static_cast<uint8_t>(f[2] | vd::kFlagRelayed);
    r.run(2.0);                                                          // il turno di A e' finito: la radio ha la precedenza, poi si trasmette
    n.downlink(f, len, r.w.now); r.run(0.5);
    CHECK(n.downSent() == 1 && c.got.size() == 1 && strcmp(n.netCall(), "IK5ZZZ") == 0, "da Internet il nodo trasmette in radio anche senza ripetitore (%zu, NET %s)", c.got.size(), n.netCall());
  }
  // 18b) ripetitore SPENTO: lo START-only della mobile che sveglia il nodo si ripete UNA volta con RELAYED (via libera), l'audio no (16/12/2026, docs/talk-permit-dmr-v3.md)
  {
    struct Ear : vs::VoiceUplink { void voiceUp(const uint8_t*, size_t) override {} };
    Rig r; LockedMobile a, c; vs::Repeater n; Ear up; mob(a, r, "IU5HJU", 0); mob(c, r, "IZ5ABC", 2); node(n, r, "IU5HJU/N", 3);
    n.setUplink(&up); n.setRelay(false);
    r.w.link(0, 3, -100); r.w.link(3, 0, -100); r.w.link(3, 2, -100);
    CHECK(a.pttStart(r.w.now), "PTT");
    r.run(0.4);
    CHECK(n.permitCopies() == 1 && n.relayedPackets() == 0, "il nodo ha ripetuto lo START-only una volta come via libera (%u) e nessuna ripetizione di turno (%u)", static_cast<unsigned>(n.permitCopies()), static_cast<unsigned>(n.relayedPackets()));
    CHECK(strcmp(c.rxCall(), "IU5HJU") == 0, "la copia con RELAYED e' davvero in aria: C, che sente solo il nodo, legge il nominativo della mobile (%s)", c.rxCall());
    r.talk(a, 8); r.run(1.0);
    CHECK(n.permitCopies() == 1 && n.relayedPackets() == 0 && c.got.empty(), "l'audio non si ripete: copie via libera %u, ripetizioni %u, C non sente audio (%zu)", static_cast<unsigned>(n.permitCopies()), static_cast<unsigned>(n.relayedPackets()), c.got.size());
  }
  // 19) turno di 1 s: il START iniziale si perde, il nominativo arriva dall'ultimo pacchetto (come il END della v2)
  {
    vd::Session tx, rx; tx.begin("IU5HJU", kPos, true); rx.begin("IZ5FSN", kPos, true);
    uint8_t audio[192] = {3}, f[vd::kMaxFrame]; tx.startOver(0.0, false);
    for (int i = 0; i < 3; i++) {
      const bool last = i == 2;
      const size_t n = tx.txPacket(audio, 192, last, f, sizeof f, 0.48 * i);
      CHECK(((f[2] & vd::kFlagStart) != 0) == (i == 0 || i == 1 || last), "pacchetto %d: START %s (il primo, il secondo e l'ultimo portano il nominativo)", i, (f[2] & vd::kFlagStart) ? "si" : "no");
      if (i != 0) rx.onFrame(f, n, -90, 5, 5, 1.0 + 0.48 * i);           // il primo si perde
    }
    rx.tick(3.0);
    CHECK(std::strcmp(rx.peer(), "IU5HJU") == 0 && rx.havePeerPos(), "turno corto con il START perso: il nominativo arriva dall'ultimo pacchetto (%s)", rx.peer());
  }
  // 20) START dedicato come nella v2 (09/12/2026): pacchetto 0 piccolo, senza audio, subito; l'audio parte dal 1
  {
    vd::Session tx, rx; tx.begin("IU5HJU", kPos, true); rx.begin("IZ5FSN", kPos, true);
    uint8_t f[vd::kMaxFrame], pf[vd::kParityLen]; tx.startOver(0.0, false);
    const size_t n0 = tx.txStartOnly(f, sizeof f, 0.0);
    CHECK(n0 == 22 && (f[2] & vd::kFlagStart) && f[3] == 0, "il pacchetto 0 e' un START di 22 byte, senza audio (%zu)", n0);
    rx.onFrame(f, n0, -90, 5, 5, 1.0);
    CHECK(std::strcmp(rx.peer(), "IU5HJU") == 0 && rx.havePeerPos() && rx.audioQueued() == 0 && rx.startBad() == 0, "chi ascolta ha subito il nominativo e la posizione, senza audio da riprodurre");
    uint8_t a[4][192]; size_t len[4];
    for (int i = 1; i <= 3; i++) {
      for (int k = 0; k < 192; k++) a[i][k] = static_cast<uint8_t>(i * 17 + k);
      len[i] = tx.txPacket(a[i], 192, false, f, sizeof f, 0.5 * i);
      CHECK(((f[2] & vd::kFlagStart) != 0) == (i == 1) && f[3] == i, "pacchetto %d: audio, START solo nel 1 (il primo di audio)", i);
      if (i == 2) { tx.parityPending(); continue; }                         // il 2 si perde
      rx.onFrame(f, len[i], -90, 5, 5, 1.0 + 0.5 * i);
    }
    CHECK(tx.parityPending(), "il gruppo 0..3 comprende il START: la parita' e' pronta dopo il pacchetto 3");
    const size_t pl = tx.parityFrame(pf, sizeof pf); rx.onFrame(pf, pl, -90, 5, 5, 3.0);
    vd::RxAudio ra; int got = 0; bool same = false;
    while (rx.popAudio(&ra)) { got++; if (got == 2) same = ra.n == 192 && std::memcmp(ra.data, a[2], 192) == 0; }
    CHECK(got == 3 && same && rx.recovered() == 1, "il pacchetto 2 perso si rifa' con la parita' (con il START nel gruppo): %d pacchetti di audio", got);
    // il START perso: la parita' non puo' rifare il nominativo, ma il posto si chiude e l'audio passa
    vd::Session tx2, rx2; tx2.begin("IU5HJU", kPos, true); rx2.begin("IZ5FSN", kPos, true); tx2.startOver(0.0, false);
    tx2.txStartOnly(f, sizeof f, 0.0);                           // pacchetto 0: perso
    for (int i = 1; i <= 3; i++) { const size_t l = tx2.txPacket(a[1], 192, false, f, sizeof f, 0.5 * i); rx2.onFrame(f, l, -90, 5, 5, 1.0 + 0.5 * i); }
    const size_t pl2 = tx2.parityFrame(pf, sizeof pf); rx2.onFrame(pf, pl2, -90, 5, 5, 3.0);
    int got2 = 0; while (rx2.popAudio(&ra)) got2++;
    CHECK(got2 == 3 && rx2.lostPackets() == 0 && std::strcmp(rx2.peer(), "IU5HJU") == 0, "START piccolo perso: l'audio passa intero e il nominativo arriva dal pacchetto 1 (non dopo 5 s)");
    // pacchetti 10 e ultimo: di nuovo con il nominativo
    vd::Session tx3; tx3.begin("IU5HJU", kPos, true); tx3.startOver(0.0, false);
    bool okStart = true;
    for (int i = 0; i < 12; i++) {
      const bool last = i == 11;
      const size_t l = i == 0 ? tx3.txStartOnly(f, sizeof f, 0.0) : tx3.txPacket(a[1], 192, last, f, sizeof f, 0.5 * i);
      (void)l;
      if (((f[2] & vd::kFlagStart) != 0) != (i == 0 || i == 1 || i == 10 || last)) okStart = false;
    }
    CHECK(okStart, "il nominativo e' nei pacchetti 0, 1, 10 e nell'ultimo");
  }
  // 21) un START senza audio non rovina la voce diretta (stesso formato, nessun START di questo tipo viene mai mandato in diretta)
  {
    vd::Session dir; dir.begin("IK5PWR", kPos, false);
    vd::Session tx; tx.begin("IU5HJU", kPos, true); tx.startOver(0.0, false);
    uint8_t f[vd::kMaxFrame]; const size_t n0 = tx.txStartOnly(f, sizeof f, 0.0);
    dir.onFrame(f, n0, -90, 5, 5, 1.0);
    CHECK(dir.audioQueued() == 0 && !dir.peer()[0], "la voce diretta ignora un frame START senza audio della voce standard");
  }
  // 22) identificativo a mano (IDENTIFICA / pulsante nella pagina, 09/12/2026): esce subito se il canale e' libero, senza aspettare gli intervalli, e poi anche il frame NODO
  {
    Rig r; vs::Repeater n; LockedMobile c; node(n, r, "IU5HJU/N", 3, 440000000L); mob(c, r, "IZ5ABC", 2); r.w.link(3, 2, -100);
    r.run(1.0);
    CHECK(n.identifications() == 0, "a riposo il nodo non si identifica da solo");
    n.requestIdentify(); r.run(1.0);
    CHECK(n.identifications() == 1 && !n.identifyPending(), "a richiesta il nodo si identifica subito (%u)", static_cast<unsigned>(n.identifications()));
    r.run(1.0);
    CHECK(n.identifications() == 1, "e una volta sola");
    n.setIdentify(false); n.requestIdentify(); r.run(1.0);
    CHECK(n.identifications() == 1 && n.identifyPending(), "senza posizione (identificazione spenta) non esce niente e la richiesta resta in sospeso");
  }
  // 12) il segnaposto del ponte (nodo v2 senza posizione) non e' un luogo
  {
    const uint8_t no[7] = {0, 'A', 'A', '0', '0', 'a', 'a'}, no2[7] = {0, 'A', 'A', '0', '0', 'A', 'A'}, loc[7] = {0, 'J', 'N', '5', '3', 'a', 'b'}, gps[7] = {1, 'A', 'A', '0', '0', 'a', 'a'};
    CHECK(isNoPositionBlock(no) && isNoPositionBlock(no2) && !isNoPositionBlock(loc) && !isNoPositionBlock(gps), "segnaposto AA00aa riconosciuto, un locatore vero e un GPS no");
  }
  CHECK(sizeof(vs::Repeater) < 3500, "Repeater occupa %zu byte (nessuna memoria dinamica)", sizeof(vs::Repeater));
  std::printf("firmware/v3 ripetitore della voce standard V3 (voice_repeater.h): %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
