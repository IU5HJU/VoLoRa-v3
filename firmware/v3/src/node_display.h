// OLED MINIMO del NODO (07/12/2026): il sysop vede a colpo d'occhio che cosa sta facendo il nodo. Modello delle schermate (stesso disegno e stessi font della mobile, display_model.h/display_draw.h) piu' una
// REGOLA che evita di disegnare nelle fasi critiche, come gia' deciso per la ricezione della mobile (docs/negoziazione-fsk.md, display-v3.md): durante una sessione dati si disegna UNA volta sola all'inizio
// (la schermata «RICEVO da ...» o «INVIO a ...») e poi NIENTE fino alla fine; a sessione finita si aspetta che la radio sia tranquilla da 0,6 s (con l'FSK i frame arrivano ogni 4-6 ms e il disegno costa
// circa 25 ms di I2C) e si ridisegna. A riposo si ridisegna solo se la schermata e' cambiata e non piu' di due volte al secondo; mai a intervalli fissi. Logica pura, provata sul PC (tests/test_node_display.cpp).
// STUDIO: mai visto su un OLED vero.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "display_model.h"
#include "node_shell.h"

namespace v3 {
namespace nodeui {

constexpr uint32_t kQuietMs = 600;        // dopo l'ultimo frame radio si aspetta tanto prima di ridisegnare (stessa regola della mobile in FSK)
constexpr uint32_t kMinRedrawMs = 500;    // a riposo non piu' di due ridisegni al secondo
constexpr uint32_t kLastEventMs = 20000;  // l'ultimo evento resta sulla riga per 20 s

struct Info {
  char call[13] = "";                 // «IU5HJU/N» (vuoto: non impostato)
  double freqMhz = 0;
  node::Shell::Act act = node::Shell::Act::Idle;
  nodedlg::Phase phase = nodedlg::Phase::Voice;
  char peer[13] = "";                 // con chi sta parlando il nodo (sessione o consegna)
  bool toPeerKnown = false;
  char fin[13] = "";                  // destinatario dell'oggetto in consegna o inoltro
  int objects = 0;                    // oggetti in archivio
  bool radioOk = true, sdOk = true, net = false;
  char ip[16] = "";                  // indirizzo del Wi-Fi di casa («192.168.1.167»), vuoto = Wi-Fi non collegato: in basso a destra al posto di «rete su/giu» (18/12/2026: il router lo cambia a ogni avvio)
  uint32_t sdFreeMb = 0;
  char lastEvent[22] = "";            // «Consegnato a IK5PWR» ...
  uint32_t lastEventAgoMs = 1u << 30;
  // voce standard (09/12/2026): il nodo ascolta SEMPRE la voce V3 (se c'e' il nominativo). repState: 0 voce ferma (manca il nominativo), 2 in ascolto; `iso` = ripetitore isofrequenza acceso in piu'
  bool iso = false;                          // il ripetitore isofrequenza e' acceso (in piu': ripete in aria la voce sentita in aria)
  int repState = 0;
  int netDropWhy = 0;                        // 0 il pacchetto da Internet si trasmette; 1 si ascolta un turno in aria; 2 pacchetto in coda; 3 canale occupato
  bool radioTurn = false, netTurn = false;   // un turno in corso sentito in aria / arrivato da Internet
  char rxCall[10] = "", netCall[10] = "", txCall[10] = "";   // RX: ultimo sentito in aria; NET: ultimo da Internet; TX: il turno che il nodo sta trasmettendo (vuoto = niente)
};

// Vero se la radio e' in una fase critica: sessione dati in corso o in attesa (ricezione), trasmissione dalla SD, inoltro per radio. Qui il disegno puo' farsi solo una volta all'inizio.
inline bool critical(const Info& i) {
  using A = node::Shell::Act;
  if (i.phase != nodedlg::Phase::Voice) return true;
  if (i.act == A::SendLocal || i.act == A::CqSend) return true;
  if (i.act == A::Fwd && !i.net) return true;                // inoltro per radio (senza Internet)
  return false;
}

inline void build(const Info& i, disp::Screen* s) {
  using A = node::Shell::Act;
  *s = disp::Screen();
  char b[40];
  if (i.call[0]) std::snprintf(s->head, sizeof(s->head), "%.9s %.3f", i.call, i.freqMhz); else std::snprintf(s->head, sizeof(s->head), "NODO %.3f", i.freqMhz);
  s->badge = 'N';
  std::snprintf(s->left, sizeof(s->left), i.sdOk ? "SD %uMB" : "NO SD", static_cast<unsigned>(i.sdFreeMb > 99999 ? 99999 : i.sdFreeMb));
  std::snprintf(s->batt, sizeof(s->batt), "rete %s", i.net ? "su" : "giu");
  if (i.ip[0]) {                                                                                  // con il Wi-Fi collegato in basso a destra c'e' l'indirizzo della pagina; la SD si accorcia se serve (21 colonne in tutto)
    std::snprintf(s->batt, sizeof(s->batt), "%.15s", i.ip);
    char sd[16];
    if (i.sdFreeMb >= 1000) { const unsigned g10 = static_cast<unsigned>((i.sdFreeMb > 99999 ? 99999 : i.sdFreeMb) + 50) / 100; std::snprintf(sd, sizeof(sd), "SD %u.%uG", g10 / 10, g10 % 10); }      // «SD 7.4G»: a 21 colonne con l'indirizzo non starebbe «SD 7399MB»
    else std::snprintf(sd, sizeof(sd), "SD %uM", static_cast<unsigned>(i.sdFreeMb));
    if (i.sdOk) std::snprintf(s->left, sizeof(s->left), "%s", std::strlen(sd) + std::strlen(s->batt) <= 21 ? sd : "SD");
  }
  if (!i.radioOk) { std::snprintf(s->big, sizeof(s->big), "ERRORE"); disp::put(s->l38, sizeof(s->l38), "radio"); }
  else if (!i.call[0]) { std::snprintf(s->big, sizeof(s->big), "SOLO RX"); disp::put(s->l38, sizeof(s->l38), "Imposta il nominativo"); disp::put(s->l47, sizeof(s->l47), "dalla pagina web USB"); }
  else if (i.repState == 2 && (i.radioTurn || i.netTurn) && i.phase == nodedlg::Phase::Voice) {      // voce in corso: da dove viene (RX = radio, NET = Internet) e che cosa ripete il nodo (TX)
    std::snprintf(s->big, sizeof(s->big), i.radioTurn ? "RX %.9s" : "NET %.9s", i.radioTurn ? (i.rxCall[0] ? i.rxCall : "?") : (i.netCall[0] ? i.netCall : "?"));
    std::snprintf(b, sizeof(b), "TX %.9s", i.txCall[0] ? i.txCall : "-"); disp::put(s->l38, sizeof(s->l38), b);
    if (i.radioTurn) disp::put(s->l47, sizeof(s->l47), i.txCall[0] ? "dalla radio, ripeto" : (i.net ? "dalla radio, in rete" : "dalla radio"));
    else if (i.txCall[0]) disp::put(s->l47, sizeof(s->l47), "da Internet in aria");
    else disp::put(s->l47, sizeof(s->l47), i.netDropWhy == 3 ? "NET: canale occupato" : i.netDropWhy ? "NET: radio in ascolto" : "NET: non trasmesso");
  }
  else if (i.phase != nodedlg::Phase::Voice) {
    std::snprintf(s->big, sizeof(s->big), "RICEVO");
    std::snprintf(b, sizeof(b), "da %.12s", i.peer[0] ? i.peer : "..."); disp::put(s->l38, sizeof(s->l38), b);
    disp::put(s->l47, sizeof(s->l47), "sessione dati");
  } else if (i.act == A::Ask) {
    std::snprintf(s->big, sizeof(s->big), "AVVISO");
    std::snprintf(b, sizeof(b), "a %.12s", i.fin); disp::put(s->l38, sizeof(s->l38), b);
    disp::put(s->l47, sizeof(s->l47), "attendo risposta");
  } else if (i.act == A::SendLocal) {
    std::snprintf(s->big, sizeof(s->big), "INVIO");
    std::snprintf(b, sizeof(b), "a %.12s", i.fin); disp::put(s->l38, sizeof(s->l38), b);
    disp::put(s->l47, sizeof(s->l47), "dalla SD");
  } else if (i.act == A::Fwd) {
    std::snprintf(s->big, sizeof(s->big), "INOLTRO");
    std::snprintf(b, sizeof(b), "per %.12s", i.fin); disp::put(s->l38, sizeof(s->l38), b);
    disp::put(s->l47, sizeof(s->l47), i.net ? "via Internet" : "via radio");
  } else if (i.act == A::CqAnn || i.act == A::CqSend) {
    std::snprintf(s->big, sizeof(s->big), "CQ");
    disp::put(s->l38, sizeof(s->l38), i.act == A::CqAnn ? "avviso in voce" : "trasmissione unica");
    std::snprintf(b, sizeof(b), "%d oggetti in archivio", i.objects); disp::put(s->l47, sizeof(s->l47), b);
  } else {
    std::snprintf(s->big, sizeof(s->big), "ASCOLTO");
    const bool ev = i.lastEvent[0] && i.lastEventAgoMs < kLastEventMs;
    if (ev) disp::put(s->l38, sizeof(s->l38), i.lastEvent);
    else if (i.repState == 0) disp::put(s->l38, sizeof(s->l38), "VOCE V3 FERMA");
    else if (i.rxCall[0] || i.netCall[0]) { std::snprintf(b, sizeof(b), "RX  %.9s", i.rxCall[0] ? i.rxCall : "-"); disp::put(s->l38, sizeof(s->l38), b); }     // a riposo: chi si e' sentito per ultimo, in aria e da Internet
    else disp::put(s->l38, sizeof(s->l38), i.objects ? "oggetti in attesa" : "archivio vuoto");
    if (!ev && i.repState == 0) disp::put(s->l47, sizeof(s->l47), "manca il nominativo");
    else if (!ev && i.repState == 2 && (i.rxCall[0] || i.netCall[0])) { std::snprintf(b, sizeof(b), "NET %.9s", i.netCall[0] ? i.netCall : "-"); disp::put(s->l47, sizeof(s->l47), b); }
    else { std::snprintf(b, sizeof(b), "Archivio: %d oggett%s", i.objects, i.objects == 1 ? "o" : "i"); disp::put(s->l47, sizeof(s->l47), b); }
  }
  s->bigFits = std::strlen(s->big) <= static_cast<size_t>(disp::kBigCols);
}

// Decide quando ridisegnare. Si chiama a ogni giro con la schermata voluta, se la fase e' critica, l'ora e l'istante dell'ultimo frame radio.
class Gate {
 public:
  void enable(bool on) { enabled_ = on; have_ = false; critSeen_ = false; }
  bool enabled() const { return enabled_; }
  bool shouldDraw(const disp::Screen& s, bool isCritical, uint32_t nowMs, uint32_t lastRadioMs) {
    if (!enabled_) return false;
    if (isCritical) {                                          // una volta sola, all'ingresso nella fase critica; poi nulla fino alla fine
      if (critSeen_) return false;
      critSeen_ = true;
      return commit(s, nowMs);
    }
    if (critSeen_) {                                           // la fase critica e' finita: si aspetta che la radio sia tranquilla da 0,6 s
      if (nowMs - lastRadioMs < kQuietMs) return false;
      critSeen_ = false;
      return commit(s, nowMs);
    }
    if (have_ && s == last_) return false;                     // niente di nuovo: nessun ridisegno (e nessun ridisegno periodico)
    if (have_ && nowMs - lastMs_ < kMinRedrawMs) return false;
    return commit(s, nowMs);
  }
  uint32_t draws() const { return draws_; }

 private:
  bool commit(const disp::Screen& s, uint32_t nowMs) { last_ = s; have_ = true; lastMs_ = nowMs; draws_++; return true; }
  bool enabled_ = true, have_ = false, critSeen_ = false;
  uint32_t lastMs_ = 0, draws_ = 0;
  disp::Screen last_;
};

}  // namespace nodeui
}  // namespace v3
