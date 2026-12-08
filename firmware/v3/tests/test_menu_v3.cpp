// Prove del menu a bordo del V3 (src/menu_v3.h, 05/12/2026): tutte le voci nei tre modi (Dati, Voce V2, Voce V3), il sottomenu Voce diretta, la conferma del cambio di modo, i casi di errore.
// Si pilotano i tasti come sulla scheda: PTT breve = voce successiva, volume breve = conferma, volume lungo = apre il menu o esce, 10 s fermi = esce.
#include <cstring>
#include <string>

#include "../src/menu_v3.h"
#include "testing.h"

using namespace v3::menu;
using P = PttButton::Event;
using G = ButtonGesture::Event;

struct Pad {
  MenuSystem m; uint32_t t = 1000; bool idle = true;
  Effect key(P p, G g) { t += 50; return m.update(p, g, idle, t); }
  Effect open() { return key(P::None, G::Long); }
  Effect next() { Effect e = key(P::Pressed, G::None); key(P::Released, G::None); return e; }      // pressione e rilascio, come il tasto vero
  Effect ok() { return key(P::None, G::Short); }
  Effect esc() { return key(P::None, G::Long); }
  std::string sel() const { const Menu* o = m.openMenu(); return o ? o->item(o->selectedIndex()).label : ""; }
  // va alla voce con quell'etichetta (al massimo un giro); falso se non c'e'
  bool go(const char* label) { for (int i = 0; i < 12; i++) { if (sel() == label) return true; next(); } return false; }
  bool goPrefix(const char* prefix) { for (int i = 0; i < 12; i++) { if (sel().rfind(prefix, 0) == 0) return true; next(); } return false; }
};

static MenuCaps caps(bool voiceBuild, int mode, bool voiceOk, bool gps, const char* last = "") {
  MenuCaps c; c.voiceBuild = voiceBuild; c.mode = mode; c.voiceOk = voiceOk; c.gpsPresent = gps; c.gpsOn = false; c.powerDbm = 17;
  std::snprintf(c.lastPeer, sizeof(c.lastPeer), "%.9s", last);
  return c;
}
static std::string labels(const MenuSystem& m) { std::string s; for (size_t i = 0; i < m.itemCount(); i++) { if (i) s += "|"; s += m.item(i).label; } return s; }

static void testVoceMode() {
  Pad p; p.m.configure(caps(true, kModeVoice, true, true));
  CHECK(labels(p.m) == "Modo Standard|Passa ai DATI|Passa a VOCE V3|Passa a VOCE STD|Voce diretta|Potenza 17 dBm|GPS spento|Informazioni");
  CHECK(!p.m.anyOpen());
  Effect e = p.open();
  CHECK(p.m.anyOpen() && e.beep == MenuBeep::Open && e.redraw);
  CHECK(p.sel() == "Modo Standard");                       // parte dalla voce in uso
  CHECK(p.m.starId() == 2);
  // Informazioni
  CHECK(p.go("Informazioni")); e = p.ok(); CHECK(e.act == Act::ShowInfo && !p.m.anyOpen());
  // Potenza
  p.open(); CHECK(p.go("Potenza 17 dBm")); e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen());              // apre il sottomenu delle scelte
  CHECK(p.sel() == "17 dBm (massima)" && p.m.starId() == kPowerBaseId);                                 // parte dalla potenza in uso, col segno *
  p.next(); CHECK(p.sel() == "14 dBm"); p.next(); CHECK(p.sel() == "10 dBm");
  e = p.ok(); CHECK(e.act == Act::SetPower && e.power == 10 && !p.m.anyOpen());
  // GPS
  p.open(); CHECK(p.go("GPS spento")); e = p.ok(); CHECK(e.act == Act::ToggleGps);
  MenuCaps c = caps(true, kModeVoice, true, true); c.gpsOn = true; c.powerDbm = 10; p.m.refresh(c);
  CHECK(labels(p.m) == "Modo Standard|Passa ai DATI|Passa a VOCE V3|Passa a VOCE STD|Voce diretta|Potenza 10 dBm|GPS acceso|Informazioni");   // le etichette seguono lo stato
  // Modo Standard: gia' in uso, la conferma chiude e basta
  p.open(); e = p.ok(); CHECK(e.act == Act::None && !p.m.anyOpen());
  // Voce diretta -> Diretta standard
  p.open(); CHECK(p.go("Voce diretta")); e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen());
  CHECK(p.sel() == "Diretta standard");
  e = p.ok(); CHECK(e.act == Act::SetDirectStandard && !p.m.anyOpen());
  // con la diretta standard attiva Voce diretta e' la voce in uso: confermarla deve comunque aprire il sottomenu (prima restava chiuso)
  c.directStandard = true; p.m.refresh(c);
  p.open(); CHECK(p.sel() == "Voce diretta"); e = p.ok(); CHECK(p.m.anyOpen() && p.sel() == "Diretta standard"); p.esc();
  // con la diretta standard attiva il segno * e' su Voce diretta e Modo Standard si puo' scegliere
  p.open(); CHECK(p.m.starId() == kMenuVoiceId); CHECK(p.sel() == "Voce diretta");
  CHECK(p.go("Modo Standard")); e = p.ok(); CHECK(e.act == Act::SetStandard);
  // sottomenu: le voci non pronte si saltano, Indietro torna al menu principale
  p.open(); CHECK(p.go("Voce diretta")); p.ok();
  CHECK(p.m.starId() == kVoiceModeSId);
  p.next(); CHECK(p.sel() == "Chiedi diretta");
  e = p.ok(); CHECK(e.act == Act::AskDirect && !p.m.anyOpen());                       // chiede in voce all'ultima stazione ascoltata
  p.open(); CHECK(p.go("Voce diretta")); p.ok(); p.next(); p.next(); CHECK(p.sel() == "Diretta a tutti");
  e = p.ok(); CHECK(e.act == Act::AskDirectAll && !p.m.anyOpen());                    // e a tutti (CQ)
  p.open(); CHECK(p.go("Voce diretta")); p.ok(); p.next(); p.next(); p.next(); CHECK(p.sel() == "Alte prestazioni");
  e = p.ok(); CHECK(e.act == Act::AskVoiceV3 && !p.m.anyOpen());                      // chiede in voce la voce diretta V3 (terzo modo)
  p.open(); CHECK(p.go("Voce diretta")); p.ok(); p.next(); p.next(); p.next(); p.next(); CHECK(p.sel() == "Indietro");   // salta «Alta qualita'» (non pronta)
  e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen() && p.sel() == "Voce diretta");
  p.esc(); CHECK(!p.m.anyOpen());
}

static void testDatiMode() {
  Pad p; p.m.configure(caps(true, kModeData, false, true));
  CHECK(labels(p.m) == "Passa alla VOCE|Passa a VOCE V3|Passa a VOCE STD|Potenza 17 dBm|GPS spento|Informazioni");   // niente voci della voce V2 in modo Dati
  p.open(); CHECK(p.sel() == "Passa alla VOCE"); CHECK(p.m.starId() == 255);
  CHECK(p.go("Potenza 17 dBm")); CHECK(p.ok().act == Act::None && p.m.anyOpen()); p.esc(); CHECK(!p.m.anyOpen());
  p.open(); CHECK(p.go("GPS spento")); CHECK(p.ok().act == Act::ToggleGps);
  p.open(); CHECK(p.go("Informazioni")); CHECK(p.ok().act == Act::ShowInfo);
}

static void testVoice3Mode() {
  Pad p; p.m.configure(caps(true, kModeVoice3, true, false, "IK5PWR"));
  CHECK(labels(p.m) == "Chiama IK5PWR|Passa ai DATI|Passa alla VOCE|Passa a VOCE STD|Potenza 17 dBm|Informazioni");
  p.open(); CHECK(p.sel() == "Chiama IK5PWR");
  Effect e = p.ok(); CHECK(e.act == Act::CallLast && !p.m.anyOpen());
  // senza nessuno da chiamare la voce c'e' ma non si sceglie
  Pad q; q.m.configure(caps(true, kModeVoice3, true, false, ""));
  CHECK(labels(q.m).rfind("Chiama (nessuno)|", 0) == 0);
  q.open(); CHECK(q.sel() == "Passa ai DATI");                      // la voce non scegliibile si salta: si parte dalla prima scegliibile
  // l'audio non e' partito: neanche con un ultimo nominativo
  Pad r; r.m.configure(caps(true, kModeVoice3, false, false, "IK5PWR"));
  r.open(); CHECK(r.sel() == "Passa ai DATI");
  // il menu segue il nominativo che cambia (dopo una sessione)
  Pad s; s.m.configure(caps(true, kModeVoice3, true, false, ""));
  s.m.refresh(caps(true, kModeVoice3, true, false, "IZ5FSN"));
  CHECK(labels(s.m).rfind("Chiama IZ5FSN|", 0) == 0); s.open(); CHECK(s.sel() == "Chiama IZ5FSN");
  // nessuna voce della voce V2 e nessun sottomenu Voce diretta
  CHECK(labels(p.m).find("Voce diretta") == std::string::npos && labels(p.m).find("Modo Standard") == std::string::npos);
}

static void testPower() {
  // SX1278 (minimo 2 dBm): sei scelte e Indietro; SX1262 (minimo -9 dBm): dieci
  { Pad p; MenuCaps c = caps(true, kModeVoice, true, false); c.minPowerDbm = 2; p.m.configure(c);
    CHECK(p.m.powerCount() == 7 && std::string(p.m.powerItem(0).label) == "17 dBm (massima)" && std::string(p.m.powerItem(5).label) == "2 dBm (minima)" && std::string(p.m.powerItem(6).label) == "Indietro"); }
  { Pad p; MenuCaps c = caps(true, kModeData, false, false); c.minPowerDbm = -9; p.m.configure(c);
    CHECK(p.m.powerCount() == 11 && std::string(p.m.powerItem(9).label) == "-9 dBm (minima)"); }
  // la potenza in uso e' quella col segno e da cui si parte; Indietro torna al menu; 10 s fermi escono
  { Pad p; MenuCaps c = caps(true, kModeVoice, true, false); c.powerDbm = 5; p.m.configure(c);
    p.open(); CHECK(p.go("Potenza 5 dBm")); p.ok(); CHECK(p.sel() == "5 dBm" && p.m.starId() == kPowerBaseId + 4);
    Effect e = p.ok(); CHECK(e.act == Act::None && !p.m.anyOpen());
    p.open(); p.go("Potenza 5 dBm"); p.ok(); CHECK(p.go("Indietro")); e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen() && p.sel().rfind("Potenza", 0) == 0);
    p.esc(); CHECK(!p.m.anyOpen());
    p.open(); p.go("Potenza 5 dBm"); p.ok(); e = p.m.update(P::None, G::None, true, p.t + kMenuTimeoutMs + 100); CHECK(e.act == Act::None && !p.m.anyOpen());
    p.t += 20000; p.open(); p.go("Potenza 5 dBm"); p.ok(); p.idle = false; e = p.next(); CHECK(!p.m.anyOpen() && e.act == Act::None); }
  // le potenze si scelgono tutte
  { Pad p; MenuCaps c = caps(true, kModeVoice, true, false); c.minPowerDbm = 2; p.m.configure(c);
    const int expect[6] = {17, 14, 10, 7, 5, 2};
    for (int i = 0; i < 6; i++) { p.t += 20000; p.open(); p.go("Potenza 17 dBm"); p.ok(); for (int k = 0; k < i; k++) p.next(); Effect e = p.ok();
      CHECK(i == 0 ? (e.act == Act::None) : (e.act == Act::SetPower && e.power == expect[i])); } }
}

static const char* toLabel(int to) { return to == kModeData ? "Passa ai DATI" : to == kModeVoice ? "Passa alla VOCE" : to == kModeVoice3 ? "Passa a VOCE V3" : "Passa a VOCE STD"; }

static void testVoiceStdMode() {                                // voce standard V3 (08/12/2026): le voci del menu in questo modo
  Pad p; p.m.configure(caps(true, kModeVoiceStd, true, false, "IK5PWR"));
  CHECK(labels(p.m) == "Passa ai DATI|Passa alla VOCE|Passa a VOCE V3|Potenza 17 dBm|Informazioni");
  CHECK(std::string(modeName(kModeVoiceStd)) == "VOCE STD");
}

static void testSwitch() {
  const int modes[4] = {kModeData, kModeVoice, kModeVoice3, kModeVoiceStd};
  for (int from = 0; from < 4; from++) for (int to = 0; to < 4; to++) {
    if (from == to) continue;
    Pad p; p.m.configure(caps(true, modes[from], true, false, "IK5PWR"));
    const char* label = toLabel(to);
    p.open(); CHECK(p.go(label));
    Effect e = p.ok();
    CHECK(e.act == Act::None && p.m.anyOpen());              // non riavvia subito: chiede conferma
    const std::string stay = std::string(std::strlen(modeName(from)) + 13 <= kMaxLabel ? "No, resto in " : "No: resto ") + modeName(from);
    CHECK(p.sel() == stay);                                    // si parte da «No»
    CHECK(p.m.starId() == kModeStayId);
    // OK sul «No»: non cambia niente
    e = p.ok(); CHECK(e.act == Act::None && !p.m.anyOpen());
    // volume lungo: annulla
    p.open(); p.go(label); p.ok(); e = p.esc(); CHECK(e.act == Act::None && !p.m.anyOpen());
    // 10 s senza toccare: annulla
    p.open(); p.go(label); p.ok();
    e = p.m.update(P::None, G::None, true, p.t + kMenuTimeoutMs + 100); CHECK(e.act == Act::None && !p.m.anyOpen());
    // PTT sul Si' e conferma: riavvia nel modo scelto
    p.t += 20000;
    p.open(); p.go(label); p.ok();
    p.next(); CHECK(p.sel().rfind("Si", 0) == 0 && p.sel().find(modeName(to)) != std::string::npos);
    e = p.ok(); CHECK(e.act == Act::SwitchMode && e.toMode == to && !p.m.anyOpen());
  }
}

static void testBusyAndEdges() {
  // la scheda sta trasmettendo o ricevendo: il menu non si apre e, se e' aperto, si chiude
  Pad p; p.m.configure(caps(true, kModeVoice, true, false));
  p.idle = false; p.open(); CHECK(!p.m.anyOpen());
  p.idle = true; p.open(); CHECK(p.m.anyOpen());
  p.idle = false; Effect e = p.next(); CHECK(!p.m.anyOpen() && e.beep == MenuBeep::Cancel);
  // anche nella conferma del cambio di modo
  p.idle = true; p.open(); p.go("Passa ai DATI"); p.ok(); CHECK(p.m.anyOpen());
  p.idle = false; e = p.next(); CHECK(!p.m.anyOpen() && e.act == Act::None);
  // menu chiuso: PTT e volume vanno alla voce
  p.idle = true; e = p.key(P::Pressed, G::None); CHECK(e.pttToNode && !p.m.anyOpen());
  e = p.key(P::Released, G::None); CHECK(e.pttToNode);
  e = p.key(P::None, G::Short); CHECK(e.volumeUp);
  // voce V2 non partita (senza nominativo): niente voci della voce, ma i cambi di modo restano
  Pad q; q.m.configure(caps(true, kModeVoice, false, false));
  CHECK(labels(q.m) == "Passa ai DATI|Passa a VOCE V3|Passa a VOCE STD|Potenza 17 dBm|Informazioni");
  // firmware senza la voce V2: nessuna voce di cambio modo
  Pad r; r.m.configure(caps(false, kModeData, false, true));
  CHECK(labels(r.m) == "Voce diretta|Potenza 17 dBm|GPS spento|Informazioni");
  r.open(); CHECK(r.go("Voce diretta")); r.ok(); CHECK(r.sel() == "Indietro");     // senza la voce V2 tutte le voci «presto»: resta solo Indietro
}

static void testLabelsFit() {
  const bool b[2] = {false, true};
  for (int vb = 0; vb < 2; vb++) for (int mode = 0; mode < 3; mode++) for (int vo = 0; vo < 2; vo++) for (int g = 0; g < 2; g++) {
    if (!b[vb] && (mode != kModeData || b[vo])) continue;
    MenuCaps c = caps(b[vb], mode, b[vo], b[g], "IW5ABC/QRP");
    for (int gpsOn = 0; gpsOn < 2; gpsOn++) for (int pw = 2; pw <= 20; pw += 9) {
      c.gpsOn = gpsOn; c.powerDbm = pw;
      MenuSystem m; m.configure(c); m.refresh(c);
      for (size_t i = 0; i < m.itemCount(); i++) CHECK(strlen(m.item(i).label) <= kMaxLabel);
      for (size_t i = 0; i < 6; i++) CHECK(strlen(m.voiceItem(i).label) + (m.voiceItem(i).enabled ? 0 : 9) <= 19 + 9);   // " (presto)" taglia il fondo, come nella v2
    }
  }
  // le etichette della conferma: tutte le coppie di modi
  for (int from = 0; from < 4; from++) for (int to = 0; to < 4; to++) {
    if (from == to) continue;
    Pad p; p.m.configure(caps(true, from, true, false, "IK5PWR"));
    p.open(); p.go(toLabel(to)); p.ok();
    CHECK(strlen(p.sel().c_str()) <= kMaxLabel); p.next(); CHECK(strlen(p.sel().c_str()) <= kMaxLabel);
  }
}

int main() {
  testVoceMode();
  testVoiceStdMode();
  testDatiMode();
  testVoice3Mode();
  testPower();
  testSwitch();
  testBusyAndEdges();
  testLabelsFit();
  TEST_MAIN_END();
}
