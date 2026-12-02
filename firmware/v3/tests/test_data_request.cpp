// Prova della richiesta di dati V3 in voce V2 (data_request.h).
#include <cstring>
#include <string>
#include "testing.h"
#include "../src/data_request.h"
using namespace v3::dr;
#define CHK(c, m) CHECK((c) && m)

int main() {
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
  // testi che NON sono nostri o malformati: restano messaggi V2 normali
  CHK(!parse("Ciao a tutti", &m) && m.type == Type::None, "testo normale");
  CHK(!parse("V3", &m) && !parse("V3 ", &m) && !parse("V3 IU5HJU", &m), "troncati");
  CHK(!parse("V3 IU5HJU>IK5XYZ IMG", &m) && !parse("V3 IU5HJU>IK5XYZ BOH 38KB", &m) && !parse("V3 IU5HJU>IK5XYZ IMG 38MB", &m), "campi sbagliati");
  CHK(!parse("V3 IU5HJU>CQ SI", &m) && !parse("V3 IU5HJU>CQ IMG 38KB", &m) && !parse("V3 IU5HJU>CQ IMG 38KB 999S", &m), "CQ malformato");
  CHK(!parse("V3 iu5hju>ik5xyz IMG 38KB", &m), "i nominativi sono in maiuscolo");
  CHK(sameCall("iu5hju", "IU5HJU") && !sameCall("IU5HJU", "IU5HJV"), "confronto dei nominativi senza maiuscole");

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
  CHK(a.poll(320) == Asker::St::Wait && a.poll(321.1) == Asker::St::NoAnswer, "nessuna risposta in 20 s: rinuncia");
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
  // CQ
  parse("V3 IU5HJU>CQ IMG 38KB 20S", &m);
  CHK(r.onMsg(m, "IK5XYZ", 100.0) && r.state() == Responder::St::AskedCq, "il CQ apre un dialogo");
  CHK(r.answer(true, 105.0) && r.wasCq() && r.answeredYes() && r.textToSend() == nullptr && r.state() == Responder::St::Idle, "CQ SI: nessuna risposta in aria, la scheda va sui dati");
  parse("V3 IK5XYZ>CQ IMG 38KB 20S", &m);
  CHK(!r.onMsg(m, "IK5XYZ", 110.0), "il proprio CQ non apre il dialogo");
  TEST_MAIN_END();
}
