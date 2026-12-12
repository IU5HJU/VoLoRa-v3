// Prove del menu a bordo del V3 (src/menu_v3.h, rifatto il 08/12/2026): le voci nei tre modi (Voce standard, Voce diretta, Dati), il passaggio a caldo fra le due voci (senza riavvio), la conferma del cambio
// di modo verso i Dati e dai Dati (con riavvio), la potenza, il GPS, i casi di errore.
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
};

static MenuCaps caps(int mode, bool voiceOk, bool gps, const char* last = "") {
  MenuCaps c; c.voiceBuild = true; c.mode = mode; c.voiceOk = voiceOk; c.gpsPresent = gps; c.gpsOn = false; c.powerDbm = 17;
  std::snprintf(c.lastPeer, sizeof(c.lastPeer), "%.9s", last);
  return c;
}
static std::string labels(const MenuSystem& m) { std::string s; for (size_t i = 0; i < m.itemCount(); i++) { if (i) s += "|"; s += m.item(i).label; } return s; }
static const char* toLabel(int to) { return to == kModeData ? "Passa ai DATI" : to == kModeStd ? "Passa a VOCE STD" : "Passa a VOCE DIR"; }

static void testVoices() {
  { Pad p; p.m.configure(caps(kModeStd, true, true));
    CHECK(labels(p.m) == "Voce diretta|Passa ai DATI|Potenza 17 dBm|GPS spento|Informazioni");
    CHECK(!p.m.anyOpen());
    Effect e = p.open();
    CHECK(p.m.anyOpen() && e.beep == MenuBeep::Open && e.redraw);
    // dalla voce standard alla diretta: SUBITO, senza conferma e senza riavvio
    CHECK(p.go("Voce diretta")); e = p.ok();
    CHECK(e.act == Act::SwitchVoice && e.toMode == kModeDirect && !p.m.anyOpen());
    // Informazioni
    p.open(); CHECK(p.go("Informazioni")); e = p.ok(); CHECK(e.act == Act::ShowInfo && !p.m.anyOpen());
    // GPS
    p.open(); CHECK(p.go("GPS spento")); e = p.ok(); CHECK(e.act == Act::ToggleGps);
    MenuCaps c = caps(kModeStd, true, true); c.gpsOn = true; c.powerDbm = 10; p.m.refresh(c);
    CHECK(labels(p.m) == "Voce diretta|Passa ai DATI|Potenza 10 dBm|GPS acceso|Informazioni");     // le etichette seguono lo stato
  }
  { Pad p; p.m.configure(caps(kModeDirect, true, false, "IK5PWR"));
    CHECK(labels(p.m) == "Chiama IK5PWR|Prossima stazione|Voce standard|Passa ai DATI|Potenza 17 dBm|Informazioni");
    p.open(); CHECK(p.sel() == "Chiama IK5PWR");
    Effect e = p.ok(); CHECK(e.act == Act::CallLast && !p.m.anyOpen());
    p.open(); CHECK(p.go("Voce standard")); e = p.ok();
    CHECK(e.act == Act::SwitchVoice && e.toMode == kModeStd && !p.m.anyOpen());                  // subito, senza riavvio
  }
  // ricerca automatica (11/12/2026): con due o piu' stazioni trovate «Prossima» e' attiva, dice quale e quante, e sceglie la prossima
  { Pad p; MenuCaps c = caps(kModeDirect, true, false, "IZ5FSN"); c.foundN = 3; c.foundIdx = 1; p.m.configure(c);
    CHECK(labels(p.m) == "Chiama IZ5FSN|Prossima 2/3|Voce standard|Passa ai DATI|Potenza 17 dBm|Informazioni");
    p.open(); CHECK(p.go("Prossima 2/3")); Effect e = p.ok(); CHECK(e.act == Act::NextStation && !p.m.anyOpen());
    c.foundN = 1; c.foundIdx = 0; p.m.refresh(c); CHECK(labels(p.m).find("Prossima stazione") != std::string::npos);
    p.open(); CHECK(p.sel() == "Chiama IZ5FSN");                                                // con una sola stazione «Prossima» e' spenta
  }
  { Pad q; q.m.configure(caps(kModeDirect, true, false, ""));                                    // nessuno chiamato prima: «Chiama» non si puo'
    CHECK(labels(q.m) == "Chiama (nessuno)|Prossima stazione|Voce standard|Passa ai DATI|Potenza 17 dBm|Informazioni");
    q.open(); CHECK(q.sel() == "Voce standard");                                                // «Chiama» e' spenta: si parte dalla prima voce attiva
    q.m.refresh(caps(kModeDirect, true, false, "IZ5FSN")); CHECK(labels(q.m).rfind("Chiama IZ5FSN|", 0) == 0);
  }
  { Pad r; r.m.configure(caps(kModeDirect, false, false, "IK5PWR"));                              // audio non partito: ne' chiamare ne' cambiare voce
    r.open(); CHECK(r.sel() == "Passa ai DATI");                                                  // le voci della voce sono spente: si parte dalla prima attiva
    CHECK(!r.go("Voce standard") && !r.go("Chiama IK5PWR"));
  }
}

static void testData() {
  Pad p; p.m.configure(caps(kModeData, false, false));
  CHECK(labels(p.m) == "Passa a VOCE STD|Passa a VOCE DIR|Potenza 17 dBm|Informazioni");            // niente voci di voce in modo Dati
  Pad q; q.m.configure(caps(kModeData, false, true));
  CHECK(labels(q.m) == "Passa a VOCE STD|Passa a VOCE DIR|Potenza 17 dBm|GPS spento|Informazioni");
}

static void testPower() {
  Pad p; p.m.configure(caps(kModeStd, true, false));
  p.open(); CHECK(p.go("Potenza 17 dBm")); Effect e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen());              // apre il sottomenu delle scelte
  CHECK(p.sel() == "17 dBm (massima)" && p.m.starId() == kPowerBaseId);                                 // parte dalla potenza in uso, col segno *
  p.next(); CHECK(p.sel() == "14 dBm"); p.next(); CHECK(p.sel() == "10 dBm");
  e = p.ok(); CHECK(e.act == Act::SetPower && e.power == 10 && !p.m.anyOpen());
  // le potenze si scelgono tutte
  { Pad r; MenuCaps c = caps(kModeStd, true, false); c.minPowerDbm = 2; r.m.configure(c);
    const int expect[6] = {17, 14, 10, 7, 5, 2};
    for (int i = 0; i < 6; i++) { r.t += 20000; r.open(); r.go("Potenza 17 dBm"); r.ok(); for (int k = 0; k < i; k++) r.next(); Effect x = r.ok();
      CHECK(i == 0 ? (x.act == Act::None) : (x.act == Act::SetPower && x.power == expect[i])); } }
  // SX1262: arriva a -9 dBm
  { Pad r; MenuCaps c = caps(kModeStd, true, false); c.minPowerDbm = -9; r.m.configure(c); r.open(); r.go("Potenza 17 dBm"); r.ok();
    int n = 0; for (int i = 0; i < 12; i++) { n++; if (r.sel() == "-9 dBm (minima)") break; r.next(); } CHECK(r.sel() == "-9 dBm (minima)" && n <= 11); }
}

static void testBoost() {
  // «20 dBm BOOST»: prima l'AVVISO con conferma; si parte da «No»; solo «SI, attiva BOOST» lo accende
  { Pad p; p.m.configure(caps(kModeStd, true, false));
    p.open(); CHECK(p.go("Potenza 17 dBm")); p.ok();
    CHECK(p.go("20 dBm BOOST")); Effect e = p.ok();
    CHECK(e.act == Act::None && p.m.boostWarnOpen() && "l'avviso si apre, il BOOST non parte");
    CHECK(p.m.boostWarnSelected() == 0 && std::string(p.m.boostWarnLabel(0)) == "No, resto a 17 dBm" && std::string(p.m.boostWarnLabel(1)) == "SI, attiva BOOST");
    p.next(); CHECK(p.m.boostWarnSelected() == 1); e = p.ok();
    CHECK(e.act == Act::BoostOn && !p.m.boostWarnOpen() && !p.m.anyOpen() && "con la conferma il BOOST parte"); }
  { Pad p; p.m.configure(caps(kModeStd, true, false));                                           // «No» (voce di partenza): niente BOOST
    p.open(); p.go("Potenza 17 dBm"); p.ok(); p.go("20 dBm BOOST"); p.ok();
    Effect e = p.ok(); CHECK(e.act == Act::None && !p.m.boostWarnOpen() && "«No» annulla"); }
  { Pad p; p.m.configure(caps(kModeStd, true, false));                                           // uscita lunga e timeout: niente BOOST
    p.open(); p.go("Potenza 17 dBm"); p.ok(); p.go("20 dBm BOOST"); p.ok(); p.next();
    Effect e = p.esc(); CHECK(e.act == Act::None && !p.m.boostWarnOpen());
    p.open(); p.go("Potenza 17 dBm"); p.ok(); p.go("20 dBm BOOST"); p.ok(); p.next(); p.t += 11000; e = p.key(P::None, G::None);
    CHECK(e.act == Act::None && !p.m.boostWarnOpen()); }
  { Pad p; MenuCaps c = caps(kModeStd, true, false); c.boostOn = true; p.m.configure(c);        // gia' acceso: il segno * e' sul BOOST, nessun nuovo avviso
    p.open(); p.go("Potenza 17 dBm"); p.ok();
    CHECK(p.sel() == "20 dBm BOOST" && p.m.starId() == kPowerBoostId);
    Effect e = p.ok(); CHECK(e.act == Act::None && !p.m.boostWarnOpen()); }
}

static void testSwitch() {
  // i cambi di modo con riavvio sono solo verso i Dati e dai Dati: conferma, «No» di partenza, annulla, timeout
  const int pairs[4][2] = {{kModeStd, kModeData}, {kModeDirect, kModeData}, {kModeData, kModeStd}, {kModeData, kModeDirect}};
  for (auto& pr : pairs) {
    const int from = pr[0], to = pr[1];
    Pad p; p.m.configure(caps(from, true, false, "IK5PWR"));
    const char* label = toLabel(to);
    p.open(); CHECK(p.go(label));
    Effect e = p.ok();
    CHECK(e.act == Act::None && p.m.anyOpen());              // non riavvia subito: chiede conferma
    const std::string stay = std::string(std::strlen(modeName(from)) + 13 <= kMaxLabel ? "No, resto in " : "No: resto ") + modeName(from);
    CHECK(p.sel() == stay);                                    // si parte da «No»
    CHECK(p.m.starId() == kModeStayId);
    e = p.ok(); CHECK(e.act == Act::None && !p.m.anyOpen());                                  // OK sul «No»: non cambia niente
    p.open(); p.go(label); p.ok(); e = p.esc(); CHECK(e.act == Act::None && !p.m.anyOpen());   // volume lungo: annulla
    p.open(); p.go(label); p.ok();                                                            // 10 s senza toccare: annulla
    e = p.m.update(P::None, G::None, true, p.t + kMenuTimeoutMs + 100); CHECK(e.act == Act::None && !p.m.anyOpen());
    p.t += 20000;
    p.open(); p.go(label); p.ok();                                                            // PTT sul Si' e conferma: riavvia nel modo scelto
    p.next(); CHECK(p.sel().rfind("Si", 0) == 0 && p.sel().find(modeName(to)) != std::string::npos);
    e = p.ok(); CHECK(e.act == Act::SwitchMode && e.toMode == to && !p.m.anyOpen());
  }
  // tutte le etichette della conferma stanno nella riga
  for (auto& pr : pairs) {
    Pad p; p.m.configure(caps(pr[0], true, false, "IK5PWR"));
    p.open(); p.go(toLabel(pr[1])); p.ok();
    CHECK(p.sel().size() <= kMaxLabel); p.next(); CHECK(p.sel().size() <= kMaxLabel);
  }
}

static void testBusyAndEdges() {
  // il menu non si apre mentre il nodo non e' a riposo (si parla, si ascolta, si chiama)
  Pad p; p.m.configure(caps(kModeStd, true, false)); p.idle = false;
  Effect e = p.open(); CHECK(!p.m.anyOpen() && e.act == Act::None);
  p.idle = true; p.open(); CHECK(p.m.anyOpen());
  // 10 s senza tasti: chiude da solo
  e = p.m.update(P::None, G::None, true, p.t + kMenuTimeoutMs + 100); CHECK(!p.m.anyOpen());
  // le etichette di tutte le voci stanno in 19 caratteri
  for (int mode = 0; mode < 3; mode++) {
    Pad q; MenuCaps c = caps(mode, true, true, "IZ5-FSN/P"); c.gpsOn = true; c.powerDbm = -9; c.minPowerDbm = -9; q.m.configure(c);
    for (size_t i = 0; i < q.m.itemCount(); i++) CHECK(std::strlen(q.m.item(i).label) <= kMaxLabel);
  }
  // un firmware senza la voce (voiceBuild falso): solo Potenza, GPS, Informazioni
  Pad r; MenuCaps c; c.voiceBuild = false; c.gpsPresent = true; r.m.configure(c);
  CHECK(labels(r.m) == "Potenza 17 dBm|GPS spento|Informazioni");
}

static void testVolume() {                                       // il tasto volume a menu chiuso fa salire il livello; a menu aperto conferma e basta
  Pad p; p.m.configure(caps(kModeStd, true, false));
  Effect e = p.ok();
  CHECK(e.volumeUp && e.act == Act::None && !p.m.anyOpen() && "volume breve a menu chiuso: un livello in piu'");
  p.open(); e = p.ok(); CHECK(!e.volumeUp && "volume breve a menu aperto: conferma la voce, non cambia il volume");
}

int main() {
  testVoices();
  testData();
  testPower();
  testBoost();
  testSwitch();
  testBusyAndEdges();
  testVolume();
  TEST_MAIN_END();
}
