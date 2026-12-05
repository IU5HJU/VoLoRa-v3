// Prove del menu a bordo del V3 (src/menu_v3.h, 05/12/2026): tutte le voci in modo Voce e in modo Dati, il sottomenu Voce diretta, la conferma del cambio di modo, i casi di errore.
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
  bool go(const char* label) { for (int i = 0; i < 10; i++) { if (sel() == label) return true; next(); } return false; }
};

static MenuCaps caps(bool voiceBuild, bool voiceMode, bool voiceOk, bool gps) {
  MenuCaps c; c.voiceBuild = voiceBuild; c.voiceMode = voiceMode; c.voiceOk = voiceOk; c.gpsPresent = gps; c.gpsOn = false; c.powerDbm = 17; return c;
}
static std::string labels(const MenuSystem& m) { std::string s; for (size_t i = 0; i < m.itemCount(); i++) { if (i) s += "|"; s += m.item(i).label; } return s; }

static void testVoceMode() {
  Pad p; p.m.configure(caps(true, true, true, true));
  CHECK(labels(p.m) == "Modo Standard|Passa ai DATI|Voce diretta|Potenza 17 dBm|GPS spento|Informazioni");
  CHECK(!p.m.anyOpen());
  Effect e = p.open();
  CHECK(p.m.anyOpen() && e.beep == MenuBeep::Open && e.redraw);
  CHECK(p.sel() == "Modo Standard");                       // parte dalla voce in uso
  CHECK(p.m.starId() == 2);
  // Informazioni
  CHECK(p.go("Informazioni")); e = p.ok(); CHECK(e.act == Act::ShowInfo && !p.m.anyOpen());
  // Potenza
  p.open(); CHECK(p.go("Potenza 17 dBm")); e = p.ok(); CHECK(e.act == Act::CyclePower && !p.m.anyOpen());
  // GPS
  p.open(); CHECK(p.go("GPS spento")); e = p.ok(); CHECK(e.act == Act::ToggleGps);
  MenuCaps c = caps(true, true, true, true); c.gpsOn = true; c.powerDbm = 10; p.m.refresh(c);
  CHECK(labels(p.m) == "Modo Standard|Passa ai DATI|Voce diretta|Potenza 10 dBm|GPS acceso|Informazioni");   // le etichette seguono lo stato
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
  c.directStandard = true; p.m.refresh(c);
  p.open(); CHECK(p.m.starId() == kMenuVoiceId); CHECK(p.sel() == "Voce diretta");
  CHECK(p.go("Modo Standard")); e = p.ok(); CHECK(e.act == Act::SetStandard);
  // sottomenu: le voci non pronte si saltano, Indietro torna al menu principale
  p.open(); CHECK(p.go("Voce diretta")); p.ok();
  CHECK(p.m.starId() == kVoiceModeSId);
  p.next(); CHECK(p.sel() == "Chiedi diretta");
  e = p.ok(); CHECK(e.act == Act::AskDirect && !p.m.anyOpen());                       // chiede in voce all'ultima stazione ascoltata
  p.open(); CHECK(p.go("Voce diretta")); p.ok(); p.next(); p.next(); CHECK(p.sel() == "Diretta a tutti");
  e = p.ok(); CHECK(e.act == Act::AskDirectAll && !p.m.anyOpen());                    // e a tutti (CQ)
  p.open(); CHECK(p.go("Voce diretta")); p.ok(); p.next(); p.next(); p.next(); CHECK(p.sel() == "Indietro");   // salta "Alte prestazioni" e "Alta qualita'" (non abilitate)
  e = p.ok(); CHECK(e.act == Act::None && p.m.anyOpen() && p.sel() == "Voce diretta");
  p.esc(); CHECK(!p.m.anyOpen());
}

static void testDatiMode() {
  Pad p; p.m.configure(caps(true, false, false, true));
  CHECK(labels(p.m) == "Passa alla VOCE|Potenza 17 dBm|GPS spento|Informazioni");   // niente voci della voce V2 in modo Dati
  p.open(); CHECK(p.sel() == "Passa alla VOCE"); CHECK(p.m.starId() == 255);
  CHECK(p.go("Potenza 17 dBm")); CHECK(p.ok().act == Act::CyclePower);
  p.open(); CHECK(p.go("GPS spento")); CHECK(p.ok().act == Act::ToggleGps);
  p.open(); CHECK(p.go("Informazioni")); CHECK(p.ok().act == Act::ShowInfo);
}

static void testSwitch() {
  for (int voice = 0; voice < 2; voice++) {
    Pad p; p.m.configure(caps(true, voice == 1, voice == 1, false));
    const char* mode = voice ? "VOCE" : "DATI";
    const std::string other = voice ? "DATI" : "VOCE";
    p.open(); CHECK(p.go(voice ? "Passa ai DATI" : "Passa alla VOCE"));
    Effect e = p.ok();
    CHECK(e.act == Act::None && p.m.anyOpen());              // non riavvia subito: chiede conferma
    CHECK(p.sel() == std::string("No, resto in ") + mode);    // si parte da "No"
    CHECK(p.m.starId() == kModeStayId);
    // OK sul "No": non cambia niente
    e = p.ok(); CHECK(e.act == Act::None && !p.m.anyOpen());
    // volume lungo: annulla
    p.open(); p.go(voice ? "Passa ai DATI" : "Passa alla VOCE"); p.ok(); e = p.esc(); CHECK(e.act == Act::None && !p.m.anyOpen());
    // 10 s senza toccare: annulla
    p.open(); p.go(voice ? "Passa ai DATI" : "Passa alla VOCE"); p.ok();
    e = p.m.update(P::None, G::None, true, p.t + kMenuTimeoutMs + 100); CHECK(e.act == Act::None && !p.m.anyOpen());
    // PTT sul Si' e conferma: riavvia nell'altro modo
    p.t += 20000;
    p.open(); p.go(voice ? "Passa ai DATI" : "Passa alla VOCE"); p.ok();
    p.next(); CHECK(p.sel() == "Si, riavvia: " + other);
    e = p.ok(); CHECK(e.act == Act::SwitchMode && e.toVoice == (voice == 0) && !p.m.anyOpen());
  }
}

static void testBusyAndEdges() {
  // la scheda sta trasmettendo o ricevendo: il menu non si apre e, se e' aperto, si chiude
  Pad p; p.m.configure(caps(true, true, true, false));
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
  // voce V2 non partita (senza nominativo): niente voci della voce, ma il cambio di modo resta (e si puo' tornare ai dati)
  Pad q; q.m.configure(caps(true, true, false, false));
  CHECK(labels(q.m) == "Passa ai DATI|Potenza 17 dBm|Informazioni");
  // firmware senza la voce V2: nessuna voce di cambio modo
  Pad r; r.m.configure(caps(false, false, false, true));
  CHECK(labels(r.m) == "Voce diretta|Potenza 17 dBm|GPS spento|Informazioni");
  r.open(); CHECK(r.go("Voce diretta")); r.ok(); CHECK(r.sel() == "Indietro");     // senza la voce V2 tutte le voci "presto": resta solo Indietro
}

static void testLabelsFit() {
  const bool b[2] = {false, true};
  for (int vb = 0; vb < 2; vb++) for (int vm = 0; vm < 2; vm++) for (int vo = 0; vo < 2; vo++) for (int g = 0; g < 2; g++) {
    if (!b[vb] && (b[vm] || b[vo])) continue;
    MenuCaps c = caps(b[vb], b[vm], b[vo], b[g]);
    for (int gpsOn = 0; gpsOn < 2; gpsOn++) for (int pw = 2; pw <= 20; pw += 9) {
      c.gpsOn = gpsOn; c.powerDbm = pw;
      MenuSystem m; m.configure(c); m.refresh(c);
      for (size_t i = 0; i < m.itemCount(); i++) CHECK(strlen(m.item(i).label) <= kMaxLabel);
      for (size_t i = 0; i < 6; i++) CHECK(strlen(m.voiceItem(i).label) + (m.voiceItem(i).enabled ? 0 : 9) <= 19 + 9);   // " (presto)" taglia il fondo, come nella v2
    }
  }
  // le etichette della conferma
  MenuSystem m; MenuCaps c = caps(true, true, true, false); m.configure(c);
  Pad p; p.m.configure(c);
  p.open(); p.go("Passa ai DATI"); p.ok(); CHECK(strlen(p.sel().c_str()) <= kMaxLabel); p.next(); CHECK(strlen(p.sel().c_str()) <= kMaxLabel);
}

int main() {
  testVoceMode();
  testDatiMode();
  testSwitch();
  testBusyAndEdges();
  testLabelsFit();
  TEST_MAIN_END();
}
