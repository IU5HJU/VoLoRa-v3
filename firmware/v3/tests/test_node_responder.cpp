// Risponditore automatico del nodo in modo voce stabile (src/node_responder.h) e simulazione del dialogo: mittente (Asker della mobile), nodo e voce di fondo.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../src/node_responder.h"
#include "../src/sd_layout.h"
#include "testing.h"

using namespace v3;
using namespace v3::nodedlg;

static Caps roomy() { Caps c; c.sdFreeBytes = 100ull * 1024 * 1024; return c; }

static void unit() {
  Caps c = roomy();
  { Responder r("IU5NODO"); char t[80];
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 38000);
    CHECK(r.onText(t, 10.0, c) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR SI" && r.phase() == Phase::Voice && "richiesta per il nodo con spazio: SI (la radio aspetta ancora la fine del testo)");
    r.replySent(10.5);
    CHECK(r.phase() == Phase::Hold && r.dataOpen() && std::string(r.peer()) == "IK5PWR" && !r.hasReply() && "dopo il SI andato in aria: radio sui dati ad aspettare il mittente");
    r.poll(10.5 + 119.0); CHECK(r.phase() == Phase::Hold && "ancora in attesa a 119 s");
    r.poll(10.5 + 120.0); CHECK(r.phase() == Phase::Voice && !r.dataOpen() && r.timeouts() == 1 && "dopo 2 minuti senza mittente torna alla voce");
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 38000); r.onText(t, 200.0, c); r.replySent(200.0); r.sessionStarted();
    CHECK(r.phase() == Phase::Session && "il mittente si fa vivo: sessione");
    r.poll(200.0 + 500.0); CHECK(r.phase() == Phase::Session && "la sessione non scade a tempo");
    r.sessionEnded(); CHECK(r.phase() == Phase::Voice && "fine sessione: voce"); }
  // una richiesta per volta
  { Responder r("IU5NODO"); char t[80];
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 1, 5000); r.onText(t, 0, c); r.replySent(1.0);
    dr::encodeRequest(t, sizeof t, "IZ5FSN", "IU5NODO", 0, 100);
    CHECK(r.onText(t, 5.0, c) && std::string(r.replyText()) == "V3 IU5NODO>IZ5FSN NO OCCUPATO" && "seconda richiesta con la prima aperta: NO OCCUPATO");
    r.replySent(6.0); CHECK(r.phase() == Phase::Hold && std::string(r.peer()) == "IK5PWR" && "il NO non cambia il mittente atteso");
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 1, 5000);
    CHECK(r.onText(t, 7.0, c) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR SI" && r.repeated() == 1 && r.accepted() == 1 && "la richiesta ripetuta dal mittente atteso (il SI non gli e' arrivato): il SI si rimanda, senza contare un'altra accettazione");
    r.replySent(7.5); CHECK(r.phase() == Phase::Hold);
    r.sessionStarted();
    CHECK(!r.onText(t, 9.0, c) && "a sessione in corso una richiesta ripetuta non riceve altre risposte"); }
  // motivi del NO
  { Responder r("IU5NODO"); char t[80]; Caps full = c; full.sdFreeBytes = 1024ull * 1024 + 1000;
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 40000);
    CHECK(r.onText(t, 0, full) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR NO PIENO" && "SD con meno della riserva: NO PIENO");
    r.replySent(1.0);
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 70000);
    CHECK(r.onText(t, 2.0, c) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR NO GRANDE" && "oltre 64 kB: NO GRANDE");
    r.replySent(3.0);
    Caps noimg = c; noimg.allowImage = false;
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 1000);
    CHECK(r.onText(t, 4.0, noimg) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR NO TIPO" && "tipo non ammesso: NO TIPO");
    r.replySent(5.0);
    CHECK(r.refused() == 3 && r.accepted() == 0 && r.phase() == Phase::Voice && "tre rifiuti, nessuna sessione");
    dr::Msg m; CHECK(dr::parse("V3 IU5NODO>IK5PWR NO PIENO", &m) && m.type == dr::Type::Reply && !m.yes && std::string(m.reason) == "PIENO" && "il motivo si rilegge"); }
  // la parte della SD riservata all'OTA non e' dell'archivio (05/12/2026)
  { using namespace v3::sdl; const uint64_t MB = 1024ull * 1024ull;
    CHECK(kOtaReserveBytes == 4 * MB && std::string(kOtaFile) == "/ota/staging.bin" && std::string(kObjectsDir) == "/oggetti" && "spazio dedicato all'OTA: 4 MB, file /ota/staging.bin, archivio in /oggetti");
    CHECK(archiveFree(1024 * MB, 100 * MB, 0) == 1024 * MB - 100 * MB - 4 * MB && "file OTA non ancora creato: i suoi 4 MB contano gia' come presi");
    CHECK(archiveFree(1024 * MB, 104 * MB, 4 * MB) == 1024 * MB - 104 * MB && "file OTA creato: gia' dentro lo spazio usato, non si toglie due volte");
    CHECK(archiveFree(1024 * MB, 100 * MB, 2 * MB) == 1024 * MB - 100 * MB - 2 * MB && "file OTA a meta' creato: si toglie solo la parte mancante");
    CHECK(archiveFree(8 * MB, 6 * MB, 0) == 0 && archiveFree(2 * MB, 0, 0) == 0 && "SD quasi piena o piccola: nessuno spazio per l'archivio, mai negativo");
    CHECK(cardUsable(12 * MB) && !cardUsable(11 * MB) && "una SD sotto 12 MB non serve a un archivio: il nodo lavora senza");
    CHECK(prepNeeded(false, 0, 0) == Prep::NoCard && "senza SD il nodo lavora senza archivio");
    CHECK(prepNeeded(true, 8 * MB, 0) == Prep::TooSmall && "SD troppo piccola: nessuna preparazione");
    CHECK(prepNeeded(true, 1024 * MB, 0) == Prep::Create && "primo avvio: crea cartelle e area OTA");
    CHECK(prepNeeded(true, 1024 * MB, 1 * MB) == Prep::Create && "area incompleta: si rifa");
    CHECK(prepNeeded(true, 1024 * MB, kOtaReserveBytes) == Prep::Ready && "area pronta: ai riavvii non si rifa nulla");
    // un oggetto non puo' prendere lo spazio dell'OTA: SD da 6 MB con 1 MB usato = 5 MB liberi, 4 riservati, 1 per l'archivio
    Responder r("IU5NODO"); char t[80]; Caps cp; cp.sdFreeBytes = archiveFree(6 * MB, 1 * MB, 0);
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", 2, 40000);
    CHECK(cp.sdFreeBytes == 1 * MB && r.onText(t, 0, cp) && std::string(r.replyText()) == "V3 IU5NODO>IK5PWR NO PIENO" && "con la parte dell'OTA tolta l'archivio e' sotto la riserva: NO PIENO"); }
  // quota per mittente: al massimo il 25 % dell'archivio (06/12/2026)
  { const uint64_t MB = 1024ull * 1024ull;
    Caps q = roomy(); q.archiveTotalBytes = 4 * MB;                       // archivio da 4 MB: un mittente puo' avere 1 MB
    Responder r("IU5NODO"); char t[80]; double now = 0;
    auto deposit = [&](const char* from, uint32_t size, bool ok) {          // una richiesta completa: SI, sessione, esito
      dr::encodeRequest(t, sizeof t, from, "IU5NODO", 2, size);
      const bool reply = r.onText(t, now, q);
      const bool yes = reply && std::string(r.replyText()).find(" SI") != std::string::npos;
      r.replySent(now += 1.0);
      if (yes) { r.sessionStarted(); r.sessionEnded(ok); }
      return yes;
    };
    int accepted = 0; while (deposit("IK5PWR", 60000, true) && accepted < 100) accepted++;
    CHECK(accepted == 17 && r.senderBytes("IK5PWR") == 17 * 60000 && "un mittente ottiene al massimo il suo quarto dell'archivio (17 oggetti da 60 kB in 1 MB)");
    CHECK(!deposit("IK5PWR", 60000, true) && std::string(r.lastReason()) == "PIENO" && "oltre la quota: NO PIENO");
    CHECK(deposit("IZ5FSN", 60000, true) && r.senderBytes("IZ5FSN") == 60000 && "un altro mittente non e' toccato dalla quota del primo");
    r.objectGone("IK5PWR", 60000 * 3);
    CHECK(r.senderBytes("IK5PWR") == 14 * 60000 && deposit("IK5PWR", 60000, true) && deposit("IK5PWR", 60000, true) && deposit("IK5PWR", 60000, true) && !deposit("IK5PWR", 60000, true) && "gli oggetti consegnati o scaduti liberano la quota");
    // sessione che fallisce: la riserva si libera
    Responder f("IU5NODO");
    dr::encodeRequest(t, sizeof t, "IW5ABC", "IU5NODO", 2, 50000); f.onText(t, 0, q); f.replySent(1.0);
    CHECK(f.senderBytes("IW5ABC") == 50000 && "al SI la quota e' gia' riservata");
    f.sessionStarted(); f.sessionEnded(false);
    CHECK(f.senderBytes("IW5ABC") == 0 && "sessione fallita: riserva liberata");
    // mittente che non si fa vivo entro 2 minuti: riserva liberata
    dr::encodeRequest(t, sizeof t, "IW5ABC", "IU5NODO", 2, 50000); f.onText(t, 10.0, q); f.replySent(11.0);
    CHECK(f.senderBytes("IW5ABC") == 50000 && "riserva presa");
    f.poll(11.0 + 120.0); CHECK(f.senderBytes("IW5ABC") == 0 && f.phase() == Phase::Voice && "scaduta l'attesa senza mittente: riserva liberata");
    // senza capacita' dell'archivio (0) la quota non si controlla; con la tabella dei mittenti piena, un nuovo mittente riceve NO PIENO
    Caps noq = roomy(); Responder g("IU5NODO");
    for (int i = 0; i < 40; i++) { char c[16]; std::snprintf(c, sizeof c, "IK5A%02d", i); dr::encodeRequest(t, sizeof t, c, "IU5NODO", 2, 1000); g.onText(t, i * 200.0, noq); g.replySent(i * 200.0 + 1.0); if (std::string(g.replyText()).empty()) { g.sessionStarted(); g.sessionEnded(true); } }
    CHECK(g.accepted() == 32 && g.refused() == 8 && "con 32 mittenti che hanno oggetti la tabella e' piena: i nuovi ricevono NO PIENO fin quando qualcuno libera"); }
  // quello che non e' per il nodo si ignora
  { Responder r("IU5NODO"); char t[80];
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IZ5FSN", 2, 1000); CHECK(!r.onText(t, 0, c) && !r.hasReply() && "richiesta per un altro nominativo");
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", dr::kKindDirect, 433600); CHECK(!r.onText(t, 0, c) && !r.hasReply() && "diretta standard: e' fra mobili, il nodo non risponde");
    dr::encodeRequest(t, sizeof t, "IK5PWR", "IU5NODO", dr::kKindVoiceV3, 0); CHECK(!r.onText(t, 0, c) && "voce V3: ignorata");
    dr::encodeReply(t, sizeof t, "IK5PWR", "IU5NODO", true); CHECK(!r.onText(t, 0, c) && "una risposta SI non e' una richiesta");
    CHECK(!r.onText("Ciao a tutti", 0, c) && !r.onText("V3 rotto", 0, c) && "testi normali e rovinati"); }
  // CQ di oggetti: nessuna risposta, il nodo apre i dati dopo i secondi annunciati
  { Responder r("IU5NODO"); char t[80];
    dr::encodeCq(t, sizeof t, "IK5PWR", 2, 20000, 20);
    CHECK(!r.onText(t, 100.0, c) && !r.hasReply() && "CQ: nessuna risposta in aria");
    r.poll(119.0); CHECK(!r.dataOpen() && "prima dei 20 s annunciati ancora in voce");
    r.poll(120.0); CHECK(r.phase() == Phase::Hold && r.dataOpen() && "dopo i 20 s annunciati la radio e' sui dati");
    r.poll(120.0 + 120.0); CHECK(r.phase() == Phase::Voice && "se nessuno si fa vivo torna alla voce");
    Caps full; full.sdFreeBytes = 0;
    Responder q("IU5NODO"); dr::encodeCq(t, sizeof t, "IK5PWR", 2, 20000, 20); q.onText(t, 0, full); q.poll(30.0); CHECK(q.dataOpen() && "CQ con la SD piena: il nodo e' alleato, non archivio: si apre lo stesso"); Responder q2("IU5NODO"); q2.onText(t, 0, full); CHECK(q2.senderBytes("IK5PWR") == 0 && "il CQ non riserva quota durante la sessione"); q2.poll(30.0); q2.sessionEnded(); CHECK(q2.senderBytes("IK5PWR") == 0 && "il CQ non lascia quota riservata");
    Responder s("IU5NODO"); dr::encodeCq(t, sizeof t, "IU5NODO", 2, 20000, 20); s.onText(t, 0, c); s.poll(30.0); CHECK(!s.dataOpen() && "un CQ del nodo stesso non lo riguarda"); }
  // testo di ID V2
  { Responder r("IU5NODO"); char t[80]; dr::Msg m;
    CHECK(r.idDue(0) && "al primo giro l'ID e' dovuto");
    r.idText(t, sizeof t, 0.0); CHECK(std::string(t) == "V3 IU5NODO>NODO RICH" && dr::parse(t, &m) && m.type == dr::Type::NodeId && std::string(m.from) == "IU5NODO" && "testo di ID: «su richiesta»");
    CHECK(!r.idDue(599.0) && r.idDue(600.0) && "ogni 10 minuti");
    CHECK(std::strlen(t) <= dr::kMaxText && "entro 64 caratteri"); }
}

// ------------------------------------------------------------------------------------------------ dialogo completo con voce di fondo e perdita dei testi
struct Sim {
  double now = 0;
  uint32_t rnd;
  double textLoss = 0.0;           // probabilita' di perdere un testo V2 in ciascun verso
  explicit Sim(uint32_t s) : rnd(s * 2654435761u + 12345u) { for (int i = 0; i < 8; i++) r01(); }
  double r01() { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return (rnd >> 8) / 16777216.0; }
  struct Result { bool ok = false; bool denied = false; std::string reason; double t = 0; };
  // il mittente chiede al nodo; il testo di richiesta e la risposta si possono perdere; la voce occupa il canale in certi istanti
  Result run(const Caps& caps, uint8_t kind, uint32_t size, double voiceBusyUntil) {
    Responder node("IU5NODO");
    dr::Asker a;
    a.begin("IK5PWR", "IU5NODO", kind, size, now);
    Result res;
    for (int step = 0; step < 2000; step++) {                            // 0,05 s a passo, 100 s
      now += 0.05;
      const bool busy = now < voiceBusyUntil;                              // il canale e' occupato dalla voce: il testo non parte
      if (const char* q = a.textToSend()) {
        if (!busy) {
          a.textSent(now);
          if (r01() >= textLoss && node.onText(q, now, caps)) { /* risposta pronta */ }
        }
      }
      if (node.hasReply() && !busy) {
        const std::string rep = node.replyText();
        node.replySent(now);
        if (r01() >= textLoss) { dr::Msg m; if (dr::parse(rep.c_str(), &m)) a.onReply(m); }
      }
      node.poll(now);
      const dr::Asker::St st = a.poll(now);
      if (st == dr::Asker::St::Go) { res.ok = node.phase() == Phase::Hold; res.t = now; return res; }
      if (st == dr::Asker::St::Denied) { res.denied = true; res.reason = a.reason(); res.t = now; return res; }
      if (st == dr::Asker::St::NoAnswer) { res.t = now; return res; }
    }
    return res;
  }
};

static void dialog() {
  Caps c = roomy();
  { Sim s(1); auto r = s.run(c, 2, 38000, 0.0); CHECK(r.ok && r.t < 1.0 && "dialogo senza perdite: SI e il nodo sui dati in meno di 1 s"); }
  { Sim s(2); auto r = s.run(c, 2, 38000, 6.0); CHECK(r.ok && r.t > 6.0 && r.t < 8.0 && "con la voce in corso la richiesta aspetta che il canale si liberi (6 s) e poi passa"); }
  { Sim s(3); Caps full; full.sdFreeBytes = 0; auto r = s.run(full, 2, 38000, 0.0); CHECK(r.denied && r.reason == "PIENO" && "SD piena: il mittente riceve NO PIENO"); }
  { Sim s(4); auto r = s.run(c, 2, 38000, 15.0); CHECK(!r.ok && !r.denied && "se la voce occupa il canale oltre i 10 s la richiesta non parte (nessuna risposta)"); }
  int okc = 0, n = 200;
  for (int i = 0; i < n; i++) { Sim s(1000 + i); s.textLoss = 0.10; okc += s.run(c, 2, 38000, 0.0).ok; }
  CHECK(okc > n * 0.86 && okc < n * 0.99);
  std::printf("dialogo con il 10%% di testi persi (con una ripetizione dopo 8 s): %d/%d riusciti\n", okc, n);
}

int main() {
  unit();
  dialog();
  TEST_MAIN_END();
}
