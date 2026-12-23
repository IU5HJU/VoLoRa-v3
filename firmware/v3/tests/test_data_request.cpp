// Prova della richiesta di dati V3 in voce V2 (data_request.h).
#include <cstring>
#include <string>
#include "testing.h"
#include "../src/data_request.h"
using namespace v3::dr;
#define CHK(c, m) CHECK((c) && m)

int main() {
  {                                                                // richiesta iniziata dal nodo a nome del mittente originale (06/12/2026)
    char t[80]; encodeRequestFrom(t, sizeof t, "IU5HJU/N", "IK5PWR", 2, 38000, "IU5HJU");
    CHK(std::string(t) == "V3 IU5HJU/N>IK5PWR IMG 38KB IU5HJU", "testo della richiesta del nodo con il mittente originale");
    Msg m; CHK(parse(t, &m) && m.type == Type::Request && std::string(m.from) == "IU5HJU/N" && std::string(m.to) == "IK5PWR" && std::string(m.orig) == "IU5HJU" && m.kind == 2 && m.size == 38000, "la richiesta del nodo si decodifica con il mittente originale");
    CHK(parse("V3 IU5HJU>IK5PWR IMG 38KB", &m) && m.orig[0] == 0, "senza mittente originale il campo e' vuoto");
    CHK(!parse("V3 IU5HJU/N>IK5PWR IMG 38KB ???", &m), "mittente originale non valido: non e' una nostra richiesta");
    CHK(!parse("V3 IU5HJU/N>CQ IMG 38KB IU5HJU", &m), "un CQ non porta il mittente originale");
    Asker a; a.begin("IU5HJU/N", "IK5PWR", 2, 38000, 0.0, "IU5HJU");
    CHK(std::string(a.textToSend()) == "V3 IU5HJU/N>IK5PWR IMG 38KB IU5HJU", "l'Asker del nodo manda la richiesta con il mittente originale");
  }
  char t[80];
  encodeRequest(t, sizeof(t), "IU5HJU", "IK5XYZ", 2, 38000);
  CHK(std::string(t) == "V3 IU5HJU>IK5XYZ IMG 38KB", "testo della richiesta");
  Msg m;
  CHK(parse(t, &m) && m.type == Type::Request && !std::strcmp(m.from, "IU5HJU") && !std::strcmp(m.to, "IK5XYZ") && m.kind == 2 && m.size == 38000, "la richiesta si rilegge");
  encodeRequest(t, sizeof(t), "IU5HJU", "IK5XYZ", 0, 120);
  CHK(std::string(t) == "V3 IU5HJU>IK5XYZ TXT 120B" && parse(t, &m) && m.size == 120 && m.kind == 0, "testo breve in byte");
  encodeRequest(t, sizeof(t), "IU5HJU/P", "IK5XYZ", 1, 12345);
  CHK(std::string(t) == "V3 IU5HJU/P>IK5XYZ FILE 13KB" && parse(t, &m) && m.kind == 1 && m.size == 13000, "file: KB per eccesso, nominativo con /P");
  encodeReply(t, sizeof(t), "IK5XYZ", "IU5HJU", true);
  CHK(std::string(t) == "V3 IK5XYZ>IU5HJU SI" && parse(t, &m) && m.type == Type::Reply && m.yes, "risposta SI");
  encodeReply(t, sizeof(t), "IK5XYZ", "IU5HJU", false);
  CHK(parse(t, &m) && m.type == Type::Reply && !m.yes, "risposta NO");
  encodeCq(t, sizeof(t), "IU5HJU", 2, 38000, 20);
  CHK(std::string(t) == "V3 IU5HJU>CQ IMG 38KB 20S" && parse(t, &m) && m.type == Type::Cq && m.secs == 20 && m.size == 38000, "CQ");
  // voce diretta (05/12/2026): la diretta standard porta la frequenza, la voce V3 nessun parametro
  encodeRequest(t, sizeof(t), "IU5HJU", "IK5XYZ", kKindDirect, 433600);
  CHK(std::string(t) == "V3 IU5HJU>IK5XYZ DIR 433.600" && parse(t, &m) && m.type == Type::Request && m.kind == kKindDirect && m.size == 433600 && !std::strcmp(m.to, "IK5XYZ"), "richiesta di diretta standard con la frequenza");
  encodeRequest(t, sizeof(t), "IU5HJU", "IK5XYZ", kKindDirect, 433475);
  CHK(std::string(t) == "V3 IU5HJU>IK5XYZ DIR 433.475" && parse(t, &m) && m.size == 433475, "frequenza con tre decimali");
  CHK(parse("V3 IU5HJU>IK5XYZ DIR 433.6", &m) && m.size == 433600 && parse("V3 IU5HJU>IK5XYZ DIR 433.05", &m) && m.size == 433050, "frequenza con meno decimali");
  encodeRequest(t, sizeof(t), "IU5HJU", "IK5XYZ", kKindVoiceV3, 0);
  CHK(std::string(t) == "V3 IU5HJU>IK5XYZ VOX" && parse(t, &m) && m.type == Type::Request && m.kind == kKindVoiceV3, "richiesta di voce diretta V3");
  encodeCq(t, sizeof(t), "IU5HJU", kKindDirect, 433600, 20);
  CHK(std::string(t) == "V3 IU5HJU>CQ DIR 433.600 20S" && parse(t, &m) && m.type == Type::Cq && m.kind == kKindDirect && m.size == 433600 && m.secs == 20, "diretta standard a tutti (CQ)");
  encodeCq(t, sizeof(t), "IU5HJU", kKindVoiceV3, 0, 20);
  CHK(std::string(t) == "V3 IU5HJU>CQ VOX 20S" && parse(t, &m) && m.type == Type::Cq && m.kind == kKindVoiceV3, "voce V3 a tutti (CQ)");
  CHK(!parse("V3 IU5HJU>IK5XYZ DIR", &m) && !parse("V3 IU5HJU>CQ DIR 20S", &m) && !parse("V3 IU5HJU>CQ DIR 433.600", &m) && !parse("V3 IU5HJU>CQ DIR 433.600 999S", &m) && !parse("V3 IU5HJU>IK5XYZ DIR 38KB", &m), "voce diretta malformata");
  CHK(!parse("V3 IU5HJU>IK5XYZ DIR 399.999", &m) && !parse("V3 IU5HJU>IK5XYZ DIR 480.001", &m) && !parse("V3 IU5HJU>IK5XYZ DIR 4336.00", &m) && !parse("V3 IU5HJU>IK5XYZ DIR 433,600", &m) && !parse("V3 IU5HJU>IK5XYZ DIR 43.600", &m), "frequenza fuori dai 400-480 MHz o scritta male: non e' una richiesta nostra");
  CHK(parse("V3 IU5HJU>IK5XYZ DIR 400.000", &m) && parse("V3 IU5HJU>IK5XYZ DIR 480.000", &m), "estremi ammessi");
  CHK(!parse("V3 IU5HJU>IK5XYZ VOX 20S", &m) && !parse("V3 IU5HJU>CQ VOX", &m), "VOX: ne' parametri sul singolo ne' CQ senza secondi");
  { Responder r; Msg q; parse("V3 IK5ABC>IU5HJU DIR 433.600", &q); CHK(r.onMsg(q, "IU5HJU", 10.0) && r.kind() == kKindDirect && r.size() == 433600 && std::string(r.what()) == "DIR 433.600" && r.dialog(), "il destinatario vede DIR e la frequenza");
    CHK(r.answer(true, 12.0) && r.answeredYes() && std::string(r.textToSend()) == "V3 IU5HJU>IK5ABC SI" && r.size() == 433600, "SI alla diretta, la frequenza resta"); }
  { Asker k; k.begin("IU5HJU", "IK5XYZ", kKindDirect, 433600, 100.0); CHK(std::string(k.textToSend()) == "V3 IU5HJU>IK5XYZ DIR 433.600" && std::string(k.what()) == "DIR 433.600" && k.kind() == kKindDirect && k.size() == 433600, "il mittente della diretta");
    k.begin("IU5HJU", "", kKindVoiceV3, 0, 100.0); CHK(std::string(k.textToSend()) == "V3 IU5HJU>CQ VOX 20S" && k.cq() && std::string(k.what()) == "VOCE V3", "CQ di voce diretta V3"); }
  // tutti i testi sono messaggi V2 validi: ASCII stampabile senza graffe, al massimo 150 caratteri (isValidText della v2), anche con nominativi lunghi
  { const char* longCall = "IU5HJU/QRP/9"; char u[160];
    for (uint8_t k = 0; k <= kKindVoiceV3; k++) {
      encodeRequest(u, sizeof(u), longCall, longCall, k, k == kKindDirect ? 480000 : 65536); CHK(std::strlen(u) <= 150 && std::strlen(u) <= kMaxText, "richiesta entro 64 caratteri");
      encodeCq(u, sizeof(u), longCall, k, k == kKindDirect ? 480000 : 65536, 120); CHK(std::strlen(u) <= kMaxText, "CQ entro 64 caratteri");
      for (const char* c = u; *c; c++) CHK(*c >= 0x20 && *c <= 0x7E && *c != '{' && *c != '}', "carattere ammesso nei testi v2");
    }
    encodeReply(u, sizeof(u), longCall, longCall, true); CHK(std::strlen(u) <= kMaxText, "risposta entro 64 caratteri"); }
  // testi che NON sono nostri o malformati: restano messaggi V2 normali
  CHK(!parse("Ciao a tutti", &m) && m.type == Type::None, "testo normale");
  CHK(!parse("V3", &m) && !parse("V3 ", &m) && !parse("V3 IU5HJU", &m), "troncati");
  CHK(!parse("V3 IU5HJU>IK5XYZ IMG", &m) && !parse("V3 IU5HJU>IK5XYZ BOH 38KB", &m) && !parse("V3 IU5HJU>IK5XYZ IMG 38MB", &m), "campi sbagliati");
  CHK(!parse("V3 IU5HJU>CQ SI", &m) && !parse("V3 IU5HJU>CQ IMG 38KB", &m) && !parse("V3 IU5HJU>CQ IMG 38KB 999S", &m), "CQ malformato");
  CHK(!parse("V3 iu5hju>ik5xyz IMG 38KB", &m), "i nominativi sono in maiuscolo");
  CHK(sameCall("iu5hju", "IU5HJU") && !sameCall("IU5HJU", "IU5HJV"), "confronto dei nominativi senza maiuscole");

  // ripetizione della richiesta dopo 8 s senza risposta (05/12/2026)
  { Asker k; k.begin("IU5HJU", "IK5XYZ", 2, 38000, 100.0);
    k.textSent(100.0);
    CHK(k.poll(107.9) == Asker::St::Wait && !k.retried(), "prima degli 8 s si aspetta");
    CHK(k.poll(108.0) == Asker::St::Ask && k.retried() && std::string(k.textToSend()) == "V3 IU5HJU>IK5XYZ IMG 38KB", "dopo 8 s senza risposta la richiesta si rimanda (stesso testo)");
    k.textSent(108.5);
    CHK(k.state() == Asker::St::Wait && k.secsLeft(108.5) == 20, "dopo la ripetizione si aspetta di nuovo 20 s");
    CHK(k.poll(116.0) == Asker::St::Wait && !k.textToSend(), "una sola ripetizione");
    CHK(k.poll(128.4) == Asker::St::Wait && k.poll(128.6) == Asker::St::NoAnswer, "poi la rinuncia");
    Asker j; j.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); j.textSent(0.0); Msg rep; parse("V3 IK5XYZ>IU5HJU SI", &rep); j.onReply(rep);
    CHK(j.poll(9.0) == Asker::St::Go && !j.retried(), "con la risposta arrivata non si ripete");
    // la ripetizione non riesce a partire (canale occupato): si resta in attesa della prima risposta
    Asker b; b.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); b.textSent(0.0); b.poll(8.0);
    CHK(b.poll(18.0) == Asker::St::Wait && b.state() == Asker::St::Wait, "ripetizione bloccata 10 s: si torna ad aspettare la risposta alla prima");
    Msg yes; parse("V3 IK5XYZ>IU5HJU SI", &yes); b.onReply(yes); CHK(b.state() == Asker::St::Go, "e la risposta alla prima e' ancora buona");
    Asker c2; c2.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); c2.textSent(0.0); c2.poll(8.0); CHK(c2.poll(20.0) == Asker::St::NoAnswer, "ripetizione bloccata fino alla scadenza della prima: nessuna risposta");
    Asker q; q.begin("IU5HJU", "", 2, 38000, 0.0); q.textSent(0.0); CHK(q.poll(9.0) == Asker::St::Wait && !q.retried(), "il CQ non si ripete (nessuna risposta attesa)"); }
  // il mittente, richiesta con SI
  Asker a;
  a.begin("IU5HJU", "IK5XYZ", 2, 38000, 100.0);
  CHK(a.state() == Asker::St::Ask && std::string(a.textToSend()) == "V3 IU5HJU>IK5XYZ IMG 38KB" && std::string(a.what()) == "IMG 38KB" && !a.cq(), "il mittente ha una richiesta da mandare");
  CHK(a.poll(103) == Asker::St::Ask, "ancora a provare");
  a.textSent(104);
  CHK(a.state() == Asker::St::Wait && a.textToSend() == nullptr && a.secsLeft(110) == 14, "richiesta mandata: aspetta 20 s");
  Msg rep; parse("V3 IK5ABC>IU5HJU SI", &rep); a.onReply(rep);
  CHK(a.state() == Asker::St::Wait, "la risposta di un altro nominativo non vale");
  parse("V3 IK5XYZ>IU5HJU SI", &rep); a.onReply(rep);
  CHK(a.state() == Asker::St::Go, "SI dal destinatario: via libera ai dati");
  // NO
  a.begin("IU5HJU", "IK5XYZ", 2, 38000, 200.0); a.textSent(201);
  parse("V3 IK5XYZ>IU5HJU NO", &rep); a.onReply(rep);
  CHK(a.state() == Asker::St::Denied, "NO: il mittente rinuncia");
  // nessuna risposta
  a.begin("IU5HJU", "IK5XYZ", 2, 38000, 300.0); a.textSent(301);
  CHK(a.poll(309.1) == Asker::St::Ask, "senza risposta la richiesta si rimanda dopo 8 s"); a.textSent(309.5);
  CHK(a.poll(329.4) == Asker::St::Wait && a.poll(329.6) == Asker::St::NoAnswer, "nessuna risposta in 20 s dalla ripetizione: rinuncia");
  // richiesta che non riesce a partire (canale occupato)
  a.begin("IU5HJU", "IK5XYZ", 2, 38000, 400.0);
  CHK(a.poll(409) == Asker::St::Ask && a.poll(410) == Asker::St::NoAnswer, "la richiesta non parte in 10 s: rinuncia");
  // CQ
  a.begin("IU5HJU", "", 2, 38000, 500.0);
  CHK(a.cq() && std::string(a.textToSend()) == "V3 IU5HJU>CQ IMG 38KB 20S", "CQ: avviso");
  a.textSent(501); parse("V3 IK5XYZ>IU5HJU NO", &rep); a.onReply(rep);
  CHK(a.state() == Asker::St::Wait && a.poll(520) == Asker::St::Wait && a.poll(521) == Asker::St::Go, "CQ: nessun dialogo, dopo 20 s si passa ai dati");
  a.goNow(); CHK(a.state() == Asker::St::Go, "radio gia' sui dati: via subito");

  // il destinatario
  { Responder rr; Msg q; parse("V3 IU5HJU/N>IK5FKA IMG 9KB IZ5FSN", &q);       // l'avviso del nodo porta il mittente originale (13/12/2026)
    CHK(rr.onMsg(q, "IK5FKA", 1.0) && rr.dialog() && std::strcmp(rr.from(), "IU5HJU/N") == 0 && std::strcmp(rr.orig(), "IZ5FSN") == 0 && rr.size() == 9000, "l'avviso del nodo: chi lo manda, il mittente originale e la dimensione");
    Msg q2; parse("V3 IU5HJU/N>IK5FKA IMG 9KB", &q2); Responder r2; r2.onMsg(q2, "IK5FKA", 1.0);
    CHK(r2.orig()[0] == 0, "senza mittente originale orig() e' vuoto");
    rr.answer(true, 2.0); CHK(std::strcmp(rr.textToSend(), "V3 IK5FKA>IU5HJU/N SI") == 0, "la risposta SI al nodo ha il formato che il nodo aspetta"); }
  Responder r;
  parse("V3 IU5HJU>IK5ABC IMG 38KB", &m);
  CHK(!r.onMsg(m, "IK5XYZ", 10.0) && r.state() == Responder::St::Idle, "una richiesta per un altro non apre il dialogo");
  parse("V3 IU5HJU>IK5XYZ IMG 38KB", &m);
  CHK(r.onMsg(m, "IK5XYZ", 10.0) && r.dialog() && std::string(r.from()) == "IU5HJU" && std::string(r.what()) == "IMG 38KB" && r.secsLeft(12) == 18, "la richiesta per me apre il dialogo di 20 s");
  CHK(r.answer(true, 15.0) && r.state() == Responder::St::Reply && std::string(r.textToSend()) == "V3 IK5XYZ>IU5HJU SI" && r.answeredYes() && !r.wasCq(), "SI: da mandare la risposta");
  r.textSent();
  CHK(r.state() == Responder::St::Idle && r.textToSend() == nullptr, "risposta mandata");
  r.onMsg(m, "IK5XYZ", 20.0);
  CHK(r.answer(false, 22.0) && std::string(r.textToSend()) == "V3 IK5XYZ>IU5HJU NO" && !r.answeredYes(), "NO");
  r.poll(43); CHK(r.state() == Responder::St::Idle, "la risposta non partita scade");
  r.onMsg(m, "IK5XYZ", 50.0); r.poll(70.1);
  CHK(r.state() == Responder::St::Idle && !r.answer(true, 71.0), "senza risposta in 20 s il dialogo si chiude");
  {   // 23/12/2026: SI RIAVVIO, PRONTO, accettazione automatica con conto alla rovescia
    Msg m;
    CHK(parse("V3 IK5XYZ>IU5HJU SI RIAVVIO", &m) && m.type == Type::Reply && m.yes && m.restart, "«SI RIAVVIO» e' una risposta SI con il riavvio");
    CHK(parse("V3 IK5XYZ>IU5HJU SI", &m) && !m.restart, "il semplice SI non ha il riavvio (compatibile con le schede vecchie)");
    CHK(parse("V3 IK5XYZ>IU5HJU PRONTO", &m) && m.type == Type::Ready && std::string(m.from) == "IK5XYZ", "PRONTO");
    CHK(!parse("V3 IK5XYZ>CQ PRONTO", &m) && !parse("V3 IK5XYZ>CQ SI RIAVVIO", &m), "ne' PRONTO ne' SI RIAVVIO a tutti");
    char t[80]; encodeReplyRestart(t, sizeof t, "IK5XYZ", "IU5HJU"); CHK(std::string(t) == "V3 IK5XYZ>IU5HJU SI RIAVVIO", "testo della risposta con il riavvio");
    encodeReady(t, sizeof t, "IK5XYZ", "IU5HJU"); CHK(std::string(t) == "V3 IK5XYZ>IU5HJU PRONTO", "testo del PRONTO");
    // il mittente: SI RIAVVIO -> aspetta il PRONTO
    Asker a; a.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); a.textSent(0.1);
    Msg r; parse("V3 IK5XYZ>IU5HJU SI RIAVVIO", &r); a.onReply(r);
    CHK(a.poll(5.0) == Asker::St::WaitReady && a.restarting(), "dopo SI RIAVVIO il mittente aspetta");
    CHK(a.poll(20.0) == Asker::St::WaitReady, "ancora in attesa a 15 s dal SI");
    Msg rd; parse("V3 IK5XYZ>IU5HJU PRONTO", &rd); a.onReply(rd);
    CHK(a.poll(21.0) == Asker::St::Go && a.gotReady(), "il PRONTO da' il via subito");
    Asker b; b.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); b.textSent(0.1); b.onReply(r); b.poll(5.0);
    CHK(b.poll(5.0 + kReadyWaitS - 1) == Asker::St::WaitReady && b.poll(5.0 + kReadyWaitS + 0.5) == Asker::St::Go && !b.gotReady(), "senza PRONTO si parte comunque dopo 40 s");
    Asker c2; c2.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); c2.textSent(0.1); c2.onReply(rd);
    CHK(c2.poll(1.0) == Asker::St::Wait, "un PRONTO non richiesto non da' il via");
    Asker d; d.begin("IU5HJU", "IK5XYZ", 2, 38000, 0.0); d.textSent(0.1); Msg ok; parse("V3 IK5XYZ>IU5HJU SI", &ok); d.onReply(ok);
    CHK(d.poll(1.0) == Asker::St::Go, "il SI semplice da' il via come sempre");
    // il destinatario in Voce: conto alla rovescia di 5 s, accetta da solo con la risposta SI RIAVVIO
    Responder rs; rs.setAuto(kAutoAcceptS, true);
    Msg q; parse("V3 IU5HJU>IK5XYZ IMG 11KB", &q);
    CHK(rs.onMsg(q, "IK5XYZ", 100.0) && rs.autoLeft(100.0) == 5 && rs.autoLeft(102.5) == 3, "conto alla rovescia: 5 s");
    rs.poll(104.9); CHK(rs.state() == Responder::St::Asked && !rs.takeAuto(), "prima dei 5 s non accetta");
    rs.poll(105.1); CHK(rs.state() == Responder::St::Reply && rs.answeredYes() && std::string(rs.textToSend()) == "V3 IK5XYZ>IU5HJU SI RIAVVIO" && rs.takeAuto() && !rs.takeAuto(), "dopo 5 s accetta da solo: SI RIAVVIO, notizia una sola volta");
    Responder rn; rn.setAuto(kAutoAcceptS, true); rn.onMsg(q, "IK5XYZ", 200.0);
    CHK(rn.answer(false, 202.0) && std::string(rn.textToSend()) == "V3 IK5XYZ>IU5HJU NO", "un NO prima dei 5 s annulla");
    rn.textSent(); rn.poll(206.0); CHK(rn.state() == Responder::St::Idle && !rn.takeAuto(), "annullato: non accetta piu' da solo");
    Responder rc; rc.setAuto(kAutoAcceptS, true); Msg cq; parse("V3 IU5HJU>CQ IMG 38KB 20S", &cq); rc.onMsg(cq, "IK5XYZ", 300.0); rc.poll(310.0);
    CHK(rc.state() == Responder::St::AskedCq && rc.autoLeft(310.0) == -1, "un CQ non si accetta da soli");
    Responder rm; rm.onMsg(q, "IK5XYZ", 400.0); rm.poll(420.0);
    CHK(!rm.takeAuto(), "senza setAuto l'accettazione resta manuale");
  }
  // CQ
  parse("V3 IU5HJU>CQ IMG 38KB 20S", &m);
  CHK(r.onMsg(m, "IK5XYZ", 100.0) && r.state() == Responder::St::AskedCq, "il CQ apre un dialogo");
  CHK(r.answer(true, 105.0) && r.wasCq() && r.answeredYes() && r.textToSend() == nullptr && r.state() == Responder::St::Idle, "CQ SI: nessuna risposta in aria, la scheda va sui dati");
  parse("V3 IK5XYZ>CQ IMG 38KB 20S", &m);
  CHK(!r.onMsg(m, "IK5XYZ", 110.0), "il proprio CQ non apre il dialogo");
  TEST_MAIN_END();
}
