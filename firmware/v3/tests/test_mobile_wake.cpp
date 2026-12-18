// Lato mobile del nodo a due stati (src/mobile_wake.h) e il BEACON «torno a R10» (mesh_group.h): quando si sveglia il nodo prima di parlare.
#include <cstdio>
#include <cstring>

#include "../src/mesh_group.h"
#include "../src/mobile_wake.h"

using namespace v3::mobile;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

#include "../src/frames.h"
int main() {
  {   // BEACON di POSIZIONE (17/12/2026, predisposto) e HELLO «dati per il nodo»
    uint8_t pos[7] = {0, 'J', 'N', '5', '3', 'f', 'm'}, b[24], p2[7]; char call[9];
    const size_t n = v3::mesh::encBeaconPosition(b, sizeof b, "IU5HJU", pos);
    CHECK(n == 15 && v3::mesh::decodeBeaconPosition(b, n, call, p2) && std::strcmp(call, "IU5HJU") == 0 && std::memcmp(pos, p2, 7) == 0, "BEACON di posizione: 15 byte, nominativo e posizione");
    char c2[9]; uint8_t h = 0; v3::mesh::BeaconTime t;
    CHECK(!v3::mesh::decodeBeacon(b, n, c2) && !v3::mesh::decodeBeaconTime(b, n, &t) && !v3::mesh::decodeBeaconLeaving(b, n, c2, &h), "i decoder del BEACON vecchi lo scartano");
    b[7] = 1; CHECK(!v3::mesh::decodeBeaconPosition(b, n, call, p2), "un altro sottotipo non e' di posizione");
    CHECK(v3::mesh::encBeaconPosition(b, 14, "IU5HJU", pos) == 0, "buffer troppo piccolo: 0");
    uint8_t f[64]; const uint8_t opt[4] = {v3::img::kOptData, 0, 0, 0};
    const uint8_t callb[6] = {'I', 'U', '5', 'H', 'J', 'U'};
    size_t fn = v3::img::encHello(f, sizeof f, 7, callb, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, opt, 2);
    v3::img::Msg m; CHECK(fn > 0 && v3::img::decode(f, fn, &m) && v3::img::helloIsData(m) && !v3::img::helloIsVoice(m), "HELLO con opzione 13: e' «dati», non e' la sveglia per la voce");
    const uint8_t opt12[2] = {v3::img::kOptVoice, 0};
    fn = v3::img::encHello(f, sizeof f, 7, callb, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, opt12, 2);
    CHECK(fn > 0 && v3::img::decode(f, fn, &m) && v3::img::helloIsVoice(m) && !v3::img::helloIsData(m), "HELLO con opzione 12: e' la sveglia, non e' «dati»");
    fn = v3::img::encHello(f, sizeof f, 7, callb, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, nullptr, 0);
    CHECK(fn > 0 && v3::img::decode(f, fn, &m) && !v3::img::helloIsData(m) && !v3::img::helloIsVoice(m), "HELLO normale: ne' sveglia ne' «dati»");
  }
  {   // il BEACON «torno a R10»
    uint8_t b[16]; char call[9]; uint8_t hold = 0;
    const size_t n = v3::mesh::encBeaconLeaving(b, sizeof b, "IU5HJU/N", 40);
    CHECK(n == 9 && v3::mesh::decodeBeaconLeaving(b, n, call, &hold) && std::strcmp(call, "IU5HJU/N") == 0 && hold == 40, "BEACON «torno a R10»: 9 byte, nominativo e tenuta");
    char c2[9]; v3::mesh::BeaconTime t;
    CHECK(!v3::mesh::decodeBeacon(b, n, c2) && !v3::mesh::decodeBeaconTime(b, n, &t), "i decoder del BEACON vecchi lo scartano");
    uint8_t b7[16]; const size_t n7 = v3::mesh::encBeacon(b7, sizeof b7, "IU5HJU/N");
    CHECK(!v3::mesh::decodeBeaconLeaving(b7, n7, call, &hold), "un BEACON normale non e' «torno a R10»");
    b[7] = 2; CHECK(!v3::mesh::decodeBeaconLeaving(b, n, call, &hold), "un tipo sconosciuto si scarta");
  }
  {   // mai sentito il nodo: «Via nodo» sveglia al primo PTT, con il tono e 1,6 s
    WakeTracker w; const WakeDecision d = w.onPtt(100.0);
    CHECK(d.wake && d.tone && d.delayS > 1.5 && d.delayS < 1.7, "primo PTT senza RELAYED: sveglia, tono, circa 1,6 s");
  }
  {   // nodo sveglio per un RELAYED sentito: si parla subito
    WakeTracker w; w.onRelayed(100.0);
    CHECK(!w.onPtt(120.0).wake && w.awake(120.0), "RELAYED 20 s fa (tenuta 40 s): nessuna sveglia");
    CHECK(w.onPtt(139.0).wake, "a 39 s restano meno di 3 s di tenuta: si sveglia");
    CHECK(w.onPtt(160.0).wake, "dopo 60 s senza RELAYED: si sveglia");
  }
  {   // BEACON «torno a R10»: il nodo dorme subito, anche se il RELAYED era recente
    WakeTracker w; w.onRelayed(100.0); w.onLeaving(110.0, 60);
    CHECK(!w.awake(111.0) && w.onPtt(112.0).wake, "dopo il BEACON «torno a R10» il PTT successivo sveglia");
    CHECK(w.holdS() == 60.0, "la tenuta annunciata (60 s) vale per le prossime volte");
    w.onRelayed(200.0); CHECK(w.awake(230.0) && !w.awake(262.0), "con la tenuta di 60 s il RELAYED dura 60 s");
    CHECK(w.relayedAgoS(230.0) > 29.9 && w.relayedAgoS(230.0) < 30.1, "secondi dall'ultimo RELAYED (posizione automatica in voce)");
    { WakeTracker n0; CHECK(n0.relayedAgoS(50.0) < 0, "mai sentito un RELAYED: negativo"); }
  }
  {   // «Locale»: mai la sveglia
    WakeTracker w; w.setVia(VoiceVia::Local);
    const WakeDecision d = w.onPtt(5.0);
    CHECK(!d.wake && !d.tone && d.delayS == 0.0, "Locale: nessuna sveglia, nessun ritardo");
    w.setVia(VoiceVia::RadioOnly); CHECK(w.onPtt(10.0).wake, "Via nodo solo radio: sveglia");
    w.setVia(VoiceVia::Net); CHECK(w.onPtt(20.0).wake, "Via nodo + rete: sveglia");
  }
  {   // conferma implicita e una sola ripetizione
    WakeTracker w; w.onPtt(0.0);
    CHECK(!w.shouldRepeatWake(1.0), "troppo presto per ripetere");
    CHECK(w.shouldRepeatWake(2.5), "nessun RELAYED a 2,5 s: si ripete la sveglia");
    CHECK(!w.shouldRepeatWake(5.0) && w.wakes() == 2, "una sola ripetizione per turno");
    WakeTracker w2; w2.onPtt(0.0); w2.onRelayed(1.2);
    CHECK(!w2.shouldRepeatWake(3.0) && w2.wakes() == 1, "RELAYED sentito: sveglia confermata, nessuna ripetizione");
    WakeTracker w3; w3.onRelayed(0.0); w3.onPtt(5.0);
    CHECK(!w3.shouldRepeatWake(9.0) && w3.wakes() == 0, "nodo gia' sveglio: nessuna sveglia da ripetere");
  }
  {   // la tenuta annunciata dal BEACON dell'ora
    WakeTracker w; w.onHoldAnnounced(90); w.onRelayed(0.0);
    CHECK(w.awake(80.0), "tenuta 90 s dal BEACON dell'ora"); w.onHoldAnnounced(3); CHECK(w.holdS() == 90.0, "una tenuta assurda (<10 s) si ignora");
  }
  {   // la sequenza al PTT
    WakeTracker w; WakeSequencer q;
    CHECK(q.step(10.0, w) == WakeSequencer::Act::SendWake && q.active(), "nodo che dorme: prima si manda la sveglia");
    CHECK(q.step(10.01, w) == WakeSequencer::Act::Wait, "mentre la sveglia e' in aria si aspetta (una sola decisione per turno)");
    q.wakeSent(11.5);
    CHECK(q.step(11.6, w) == WakeSequencer::Act::Wait && q.step(11.9, w) == WakeSequencer::Act::StartTurn && !q.active(), "dopo 0,3 s dall'HELLO si apre il turno");
    w.onRelayed(12.0);
    CHECK(q.step(13.0, w) == WakeSequencer::Act::StartTurn && w.wakes() == 1, "nodo sveglio: nessuna sveglia, subito lo START");
    { WakeTracker w4; WakeSequencer q4; q4.step(1.0, w4); q4.wakeSent(2.0, 0.0); CHECK(q4.step(2.0, w4) == WakeSequencer::Act::StartTurn, "assestamento 0 (coperto dai bip): subito lo START"); }
    WakeTracker l; l.setVia(VoiceVia::Local); WakeSequencer q2;
    CHECK(q2.step(1.0, l) == WakeSequencer::Act::StartTurn, "Locale: subito lo START");
    WakeTracker c; WakeSequencer q3; q3.step(5.0, c); q3.cancel();
    CHECK(!q3.active() && q3.step(6.0, c) == WakeSequencer::Act::SendWake, "PTT rilasciato a meta': la sequenza riparte da capo al prossimo");
  }
  {   // via libera del nodo (solo durante la sveglia)
    PermitProbe p; p.startAttempt(10.0);
    CHECK(p.poll(10.1) == PermitProbe::Ev::None && p.waiting(), "ascolta fino a 0,3 s");
    p.onOwnStartRelayed(); CHECK(p.poll(10.15) == PermitProbe::Ev::Granted && !p.waiting(), "copia del proprio START sentita: via libera");
    PermitProbe q; q.startAttempt(20.0);
    CHECK(q.poll(20.31) == PermitProbe::Ev::Retry && q.tries() == 1, "nessuna copia in 0,3 s: si ripete la sveglia");
    q.startAttempt(23.0); CHECK(q.poll(23.31) == PermitProbe::Ev::Failed && q.tries() == 2, "ancora niente: nodo assente");
    q.reset(); CHECK(q.tries() == 0 && q.poll(99.0) == PermitProbe::Ev::None, "nuovo PTT: si riparte");
    PermitProbe r; r.onOwnStartRelayed(); CHECK(r.poll(1.0) == PermitProbe::Ev::None, "una copia sentita senza sonda in corso non conta");
    WakeTracker w; w.onWakeFailed(100.0);
    CHECK(w.absent(110.0) && !w.onPtt(110.0).wake, "dopo una sveglia fallita il nodo e' assente: i PTT seguenti non perdono 3 s");
    CHECK(!w.absent(131.0) && w.onPtt(131.0).wake, "dopo 30 s si riprova");
    w.onWakeFailed(200.0); w.onRelayed(205.0); CHECK(!w.absent(206.0), "un RELAYED riporta il nodo fra i presenti");
  }
  {   // ripetizione radio spenta: nessuna copia dell'audio, solo il via libera dello START; la tenuta si rinnova con la propria voce
    WakeTracker w; w.onRelayed(100.0);                       // la copia dello START
    for (double t = 105.0; t < 140.0; t += 5.0) w.onOwnVoice(t);
    CHECK(w.awake(170.0) && !w.awake(185.0), "parlando fino a 140 s il nodo si considera sveglio fino a 180 s");
    WakeTracker lungo; lungo.onRelayed(100.0); for (double t = 105.0; t < 400.0; t += 5.0) lungo.onOwnVoice(t);
    CHECK(!lungo.awake(405.0), "senza nuove conferme la propria voce non tiene sveglio il nodo oltre 120 s (riavvio o fuori portata)");
    WakeTracker d; d.onOwnVoice(10.0); CHECK(!d.awake(11.0), "se il nodo non e' sveglio la propria voce non lo sveglia (serve la sveglia)");
  }
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
