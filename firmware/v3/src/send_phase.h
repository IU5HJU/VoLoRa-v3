// Fase dell'invio come testo (04/12/2026): la negoziazione dei modi e l'invio si vedono sull'OLED, nel registro della scheda e nell'app.
// Solo osservazione: i dati vengono dal mittente (img_proto.h: phase, probe...), nessun effetto sul protocollo. Provato sul PC (tests/test_send_phase.cpp). STUDIO: mai provato su una scheda.
#pragma once
#include <cstdio>
#include <cstdint>
#include "estimate.h"

namespace v3 {
namespace img {

struct PhaseView {
  bool sending = false;
  uint8_t phase = 0;            // 1 HELLO, 2 misura, 3 cambio di gradino, 4 prova, 5 trasferimento, 6 risincronizzazione
  int cur = 10;                 // gradino in uso
  int target = -1;              // gradino a cui si passa o che si prova
  bool probeFresh = false;      // il risultato della prova e' arrivato
  int probeRung = -1, probeRec = 0, probeExp = 0;
  bool hasLevel = false; double level = 0;
  int pct = 0;                  // avanzamento dell'invio
  bool forced = false;          // gradino bloccato dal comando GRADINO
};

inline const char* rungKindName(int r) { return (r >= 0 && r < kRungCount && kRungs[r].lora) ? "LoRa" : "FSK"; }
inline void rungDetailText(int r, char* b, size_t n) {
  if (r < 0 || r >= kRungCount) { std::snprintf(b, n, "-"); return; }
  const Rung& g = kRungs[r];
  if (g.lora) std::snprintf(b, n, "BW%g SF%d", g.a, static_cast<int>(g.b)); else std::snprintf(b, n, "%g kbit/s", g.a);
}

// l1 e l2: due righe da 21 caratteri al massimo (l'OLED); vuote se non si sta inviando
inline void phaseTexts(const PhaseView& v, char* l1, size_t n1, char* l2, size_t n2) {
  l1[0] = l2[0] = 0;
  if (!v.sending) return;
  char d[24];
  switch (v.phase) {
    case 1: std::snprintf(l1, n1, "Cerco il destinatario"); std::snprintf(l2, n2, "HELLO R%d %s", v.cur, rungKindName(v.cur)); break;
    case 2: std::snprintf(l1, n1, "Misuro il livello"); if (v.hasLevel) std::snprintf(l2, n2, "livello %.0f dBm", v.level); break;
    case 3: rungDetailText(v.target, d, sizeof(d)); std::snprintf(l1, n1, "Passo a R%d %s", v.target, rungKindName(v.target)); std::snprintf(l2, n2, "%s", v.forced ? "gradino bloccato" : d); break;
    case 4:
      if (v.probeFresh && v.probeRung == v.target) {
        if (v.probeExp > 0) { std::snprintf(l1, n1, "R%d %s: %d su %d", v.target, rungKindName(v.target), v.probeRec, v.probeExp); std::snprintf(l2, n2, "livello %.0f dBm", v.level); }
        else { std::snprintf(l1, n1, "R%d %s: nessuna", v.target, rungKindName(v.target)); std::snprintf(l2, n2, "risposta, scendo"); }
      } else { rungDetailText(v.target, d, sizeof(d)); std::snprintf(l1, n1, "Provo R%d %s", v.target, rungKindName(v.target)); std::snprintf(l2, n2, "%s", d); }
      break;
    case 6: std::snprintf(l1, n1, "Risincronizzo"); break;
    case 5: if (v.pct > 0) std::snprintf(l1, n1, "R%d %s %d%%", v.cur, rungKindName(v.cur), v.pct > 100 ? 100 : v.pct); else std::snprintf(l1, n1, "Invio a R%d %s", v.cur, rungKindName(v.cur)); break;
    default: break;
  }
}

}  // namespace img
}  // namespace v3
