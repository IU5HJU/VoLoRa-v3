// OLED minimo del nodo (src/node_display.h): schermate e regola che evita di disegnare nelle fasi critiche.
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/node_display.h"
#include "testing.h"

using namespace v3;
using namespace v3::nodeui;
using A = node::Shell::Act;

static Info base() { Info i; std::snprintf(i.call, sizeof(i.call), "IU5HJU/N"); i.freqMhz = 433.475; i.sdFreeMb = 7399; i.objects = 2; i.repState = 2; return i; }
static bool fits(const disp::Screen& s) {
  return std::strlen(s.head) <= 21 && std::strlen(s.l38) <= 21 && std::strlen(s.l47) <= 21 && std::strlen(s.left) + std::strlen(s.batt) <= 21 && std::strlen(s.big) <= 24;
}

static void voiceScreens() {
  disp::Screen s; Info i = base();
  i.repState = 0; build(i, &s);
  CHECK(std::string(s.l38) == "VOCE V3 FERMA" && std::string(s.l47) == "manca il nominativo" && fits(s) && "senza nominativo la voce e' ferma: lo dice l'OLED");
  i = base(); i.iso = false; i.radioTurn = true; i.net = true; std::snprintf(i.rxCall, sizeof(i.rxCall), "IZ5FSN"); build(i, &s);
  CHECK(std::string(s.big) == "RX IZ5FSN" && std::string(s.l38) == "TX -" && std::string(s.l47) == "dalla radio, in rete" && fits(s) && "ripetitore isofrequenza spento: il nodo ascolta lo stesso e manda in rete");
  i = base(); i.radioTurn = true; std::snprintf(i.rxCall, sizeof(i.rxCall), "IZ5FSN"); std::snprintf(i.txCall, sizeof(i.txCall), "IZ5FSN"); build(i, &s);
  CHECK(std::string(s.big) == "RX IZ5FSN" && std::string(s.l38) == "TX IZ5FSN" && fits(s) && "dalla radio: RX nominativo, e TX di cio' che il nodo ripete");
  i = base(); i.radioTurn = true; std::snprintf(i.rxCall, sizeof(i.rxCall), "IZ5FSN"); build(i, &s);
  CHECK(std::string(s.l38) == "TX -" && "sentito ma non ancora ripetuto: TX -");
  i = base(); i.netTurn = true; std::snprintf(i.netCall, sizeof(i.netCall), "IK5ZZZ"); std::snprintf(i.txCall, sizeof(i.txCall), "IK5ZZZ"); build(i, &s);
  CHECK(std::string(s.big) == "NET IK5ZZZ" && std::string(s.l38) == "TX IK5ZZZ" && std::string(s.l47) == "da Internet in aria" && fits(s) && "da Internet: NET nominativo e TX in aria");
  i = base(); i.netTurn = true; std::snprintf(i.netCall, sizeof(i.netCall), "IK5PWR"); i.netDropWhy = 3; build(i, &s);
  CHECK(std::string(s.big) == "NET IK5PWR" && std::string(s.l38) == "TX -" && std::string(s.l47) == "NET: canale occupato" && fits(s) && "da Internet ma non trasmesso: l'OLED dice perche'");
  i = base(); std::snprintf(i.rxCall, sizeof(i.rxCall), "IZ5FSN"); std::snprintf(i.netCall, sizeof(i.netCall), "IK5ZZZ"); build(i, &s);
  CHECK(std::string(s.big) == "ASCOLTO" && std::string(s.l38) == "RX  IZ5FSN" && std::string(s.l47) == "NET IK5ZZZ" && "a riposo: ultimo RX e ultimo NET");
  i = base(); i.radioTurn = true; i.rxCall[0] = 0; build(i, &s);
  CHECK(std::string(s.big) == "RX ?" && "turno sentito ma nominativo ancora ignoto");
}

static void screens() {
  disp::Screen s; Info i = base();
  build(i, &s);
  CHECK(std::string(s.head) == "IU5HJU/N 433.475" && s.badge == 'N' && std::string(s.big) == "ASCOLTO" && "a riposo: nominativo, frequenza, lettera N e ASCOLTO");
  CHECK(std::string(s.l47) == "Archivio: 2 oggetti" && std::string(s.left) == "SD 7399MB" && std::string(s.batt) == "rete giu" && "archivio, SD e rete");
  {   // 18/12/2026: con il Wi-Fi collegato in basso a destra c'e' l'indirizzo della pagina (il router lo cambia a ogni avvio); senza Wi-Fi resta «rete su/giu»
    Info j = i; std::snprintf(j.ip, sizeof(j.ip), "192.168.1.167"); build(j, &s);
    CHECK(std::string(s.batt) == "192.168.1.167" && std::string(s.left) == "SD 7.4G" && fits(s) && "l'indirizzo sta in basso a destra e la SD diventa «SD 7.4G»");
    std::snprintf(j.ip, sizeof(j.ip), "192.168.100.254"); build(j, &s);
    CHECK(std::string(s.batt) == "192.168.100.254" && std::string(s.left) == "SD" && fits(s) && "indirizzo lungo: la SD si accorcia e tutto sta in 21 colonne");
    j.ip[0] = 0; build(j, &s);
    CHECK(std::string(s.batt) == "rete giu" && "senza indirizzo torna «rete giu»");
  }
  i.lastEventAgoMs = 5000; std::snprintf(i.lastEvent, sizeof(i.lastEvent), "Consegnato a IK5PWR"); build(i, &s);
  CHECK(std::string(s.l38) == "Consegnato a IK5PWR" && "l'ultimo evento resta sulla riga per 20 s");
  i.lastEventAgoMs = 25000; build(i, &s);
  CHECK(std::string(s.l38) == "oggetti in attesa" && "dopo 20 s torna la riga normale");
  i = base(); i.phase = nodedlg::Phase::Session; std::snprintf(i.peer, sizeof(i.peer), "IU5HJU"); build(i, &s);
  CHECK(std::string(s.big) == "RICEVO" && std::string(s.l38) == "da IU5HJU" && "sessione dati: RICEVO da ...");
  i = base(); i.act = A::Ask; std::snprintf(i.fin, sizeof(i.fin), "IK5PWR"); build(i, &s);
  CHECK(std::string(s.big) == "AVVISO" && std::string(s.l38) == "a IK5PWR" && "avviso alla destinataria");
  i.act = A::SendLocal; build(i, &s);
  CHECK(std::string(s.big) == "INVIO" && std::string(s.l47) == "dalla SD" && "invio dalla SD");
  i.act = A::Fwd; i.net = true; build(i, &s);
  CHECK(std::string(s.big) == "INOLTRO" && std::string(s.l47) == "via Internet" && std::string(s.batt) == "rete su" && "inoltro via Internet");
  i.net = false; build(i, &s);
  CHECK(std::string(s.l47) == "via radio" && "inoltro via radio");
  i.act = A::CqSend; build(i, &s);
  CHECK(std::string(s.big) == "CQ" && "CQ");
  i = base(); i.radioOk = false; build(i, &s);
  CHECK(std::string(s.big) == "ERRORE" && "radio non parte: ERRORE");
  i = base(); i.call[0] = 0; build(i, &s);
  CHECK(std::string(s.big) == "SOLO RX" && std::string(s.l47) == "dalla pagina web USB" && "nominativo non impostato");
  i = base(); i.sdOk = false; build(i, &s);
  CHECK(std::string(s.left) == "NO SD" && "senza SD");
  bool all = true;
  for (int k = 0; k < 8; k++) { i = base(); i.act = static_cast<A>(k % 6); i.phase = (k == 7) ? nodedlg::Phase::Session : nodedlg::Phase::Voice; std::snprintf(i.fin, sizeof(i.fin), "IK5PWR/N"); std::snprintf(i.peer, sizeof(i.peer), "IU5HJU/N"); i.sdFreeMb = 7000000; build(i, &s); all = all && fits(s); }
  CHECK(all && "tutte le righe entrano nei 21 caratteri");
}

static void gate() {
  Gate g; disp::Screen s; Info i = base();
  build(i, &s);
  CHECK(g.shouldDraw(s, false, 1000, 0) && "la prima volta si disegna");
  CHECK(!g.shouldDraw(s, false, 1200, 0) && !g.shouldDraw(s, false, 9000, 0) && "schermata uguale: nessun ridisegno, nemmeno periodico");
  i.objects = 3; build(i, &s);
  CHECK(!g.shouldDraw(s, false, 1300, 0) && "cambio troppo vicino al precedente: aspetta");
  CHECK(g.shouldDraw(s, false, 1600, 0) && "cambio dopo 500 ms: si disegna");
  // sessione dati: una volta sola all'ingresso, poi nulla
  i.phase = nodedlg::Phase::Session; std::snprintf(i.peer, sizeof(i.peer), "IU5HJU"); build(i, &s);
  CHECK(critical(i) && g.shouldDraw(s, true, 2000, 1990) && "ingresso nella fase critica: UN disegno");
  uint32_t before = g.draws();
  bool none = true;
  for (uint32_t t = 2010; t < 12000; t += 7) { i.objects = static_cast<int>(t % 5); build(i, &s); if (g.shouldDraw(s, true, t, t - 5)) none = false; }
  CHECK(none && g.draws() == before && "durante la sessione (anche con la schermata che cambia) nessun disegno");
  // fine sessione: si aspetta 0,6 s di quiete
  i = base(); i.objects = 3; build(i, &s);
  CHECK(!g.shouldDraw(s, false, 12000, 11800) && "sessione finita ma un frame 200 ms fa: ancora fermo");
  CHECK(!g.shouldDraw(s, false, 12300, 11800) && "500 ms dall'ultimo frame: ancora fermo");
  CHECK(g.shouldDraw(s, false, 12500, 11800) && "700 ms dall'ultimo frame: ridisegna");
  CHECK(!g.shouldDraw(s, false, 12700, 11800) && "e poi niente finche' non cambia");
  g.enable(false);
  i.objects = 9; build(i, &s);
  CHECK(!g.shouldDraw(s, false, 20000, 0) && !g.shouldDraw(s, true, 21000, 0) && "DISPLAY 0: mai");
  g.enable(true);
  CHECK(g.shouldDraw(s, false, 30000, 0) && "DISPLAY 1: si ridisegna");
}

static void criticalPhases() {
  Info i = base();
  CHECK(!critical(i) && "a riposo non e' critico");
  i.act = A::Ask; CHECK(!critical(i) && "l'avviso in voce non e' critico");
  i.act = A::CqAnn; CHECK(!critical(i) && "l'avviso del CQ non e' critico");
  i.act = A::SendLocal; CHECK(critical(i) && "la trasmissione dalla SD e' critica");
  i.act = A::CqSend; CHECK(critical(i) && "il CQ e' critico");
  i.act = A::Fwd; i.net = true; CHECK(!critical(i) && "l'inoltro via Internet non tocca la radio");
  i.net = false; CHECK(critical(i) && "l'inoltro per radio e' critico");
  i = base(); i.phase = nodedlg::Phase::Hold; CHECK(critical(i) && "dopo il SI la radio e' sui dati: critico");
  i.phase = nodedlg::Phase::Session; CHECK(critical(i) && "sessione in corso: critico");
}

int main() {
  screens(); voiceScreens(); gate(); criticalPhases();
  TEST_MAIN_END();
}
