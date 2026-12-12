// Menu a bordo del V3 (05/12/2026, rifatto il 08/12/2026 dopo l'abbandono della voce V2): quali voci ci sono nei TRE modi della mobile e la conferma del cambio di modo, con i tasti della v2 (menu.h).
//   Modo Voce standard (1): Voce diretta, Passa ai DATI, Potenza, GPS (se c'e'), Informazioni
//   Modo Voce diretta  (2): Chiama <ultimo>, Voce standard, Passa ai DATI, Potenza, GPS (se c'e'), Informazioni
//   Modo Dati          (0): Passa a VOCE STD, Passa a VOCE DIR, Potenza, GPS (se c'e'), Informazioni
// Fra le due voci si passa SUBITO e senza riavvio (Act::SwitchVoice: audio e Codec2 sono condivisi, voice_hub.h); verso i Dati e dai Dati si riavvia (la RAM serve alle immagini) e prima si chiede conferma
// («No, resto in ...» e' la voce di partenza). «Potenza» apre un sottomenu con le scelte possibili (17 dBm, 14, 10, 7, 5, 2 e, sull'SX1262, fino a -9) e, in fondo, «20 dBm BOOST»: quella in uso ha il segno *.
// Il BOOST (+20 dBm, ESTREMO, con rischio per la radio e la scheda, docs/boost.md) si attiva solo dopo una schermata di AVVISO con conferma («No, resto a ... dBm» e «SI, attiva BOOST»); scegliendo poi una
// potenza normale il BOOST si spegne.
// Le righe del menu hanno 21 caratteri e i primi due sono "* " o due spazi: le etichette stanno in 19. Tutta la logica sta qui, senza Arduino, cosi' si prova sul PC (tests/test_menu_v3.cpp).
// STUDIO: la logica e' provata sul PC; sulle schede vere no.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "menu.h"

namespace v3 {
namespace menu {

constexpr uint8_t kModeGoId = 130;          // conferma: riavvia nell'altro modo
constexpr uint8_t kModeStayId = 131;        // resta nel modo attuale (voce di partenza)
constexpr uint8_t kMenuToDataId = 105;      // «Passa ai DATI» (con riavvio)
constexpr uint8_t kMenuToStdId = 106;       // dai Dati: «Passa a VOCE STD» (con riavvio)
constexpr uint8_t kMenuToDirId = 107;       // dai Dati: «Passa a VOCE DIR» (con riavvio)
constexpr uint8_t kMenuCallId = 108;        // «Chiama <ultimo>» (solo voce diretta)
constexpr uint8_t kMenuNextId = 115;        // «Prossima stazione»: sceglie un'altra stazione fra quelle trovate dalla ricerca (solo voce diretta)
constexpr uint8_t kMenuSwitchStdId = 109;   // «Voce standard»: dalla voce diretta, subito
constexpr uint8_t kMenuSwitchDirId = 114;   // «Voce diretta»: dalla voce standard, subito
constexpr uint8_t kPowerBaseId = 150;       // «Potenza»: le scelte del sottomenu hanno id 150 + indice nella tabella kPowerSteps
constexpr uint8_t kPowerBackId = 149;       // «Indietro» del sottomenu Potenza
constexpr uint8_t kPowerBoostId = 148;      // «20 dBm BOOST»: apre l'avviso con conferma (docs/boost.md)
constexpr uint8_t kBoostNoId = 132;         // avviso del BOOST: «No, resto a ... dBm» (voce di partenza)
constexpr uint8_t kBoostGoId = 133;         // avviso del BOOST: «SI, attiva BOOST»
constexpr int kPowerSteps[] = {17, 14, 10, 7, 5, 2, 0, -3, -6, -9};   // dBm, dalla massima: quelle sotto il minimo della radio non si mostrano (SX1278: 2; SX1262: -9)
constexpr size_t kPowerStepCount = sizeof(kPowerSteps) / sizeof(kPowerSteps[0]);
constexpr size_t kMaxLabel = 19;            // caratteri utili di una riga del menu

enum Mode : int { kModeData = 0, kModeStd = 1, kModeDirect = 2 };
inline const char* modeName(int m) { return m == kModeData ? "DATI" : m == kModeStd ? "VOCE STD" : "VOCE DIR"; }

struct MenuCaps {
  bool voiceBuild = false;     // firmware con la voce (ambienti mobile_voce_*): ha i tre modi
  int mode = kModeData;        // modo in uso
  bool voiceOk = false;        // modi Voce: l'audio e' partito (nominativo impostato, memoria bastata)
  bool gpsPresent = false;
  bool gpsOn = false;
  int powerDbm = 17;
  bool boostOn = false;        // il BOOST (+20 dBm) e' acceso
  int minPowerDbm = 2;         // la potenza minima della radio (SX1278 2 dBm, SX1262 -9 dBm)
  char lastPeer[10] = "";      // la stazione che «Chiama» chiama: quella scelta fra le trovate dalla ricerca, altrimenti l'ultima con cui si e' parlato
  int foundN = 0, foundIdx = 0;   // stazioni trovate dalla ricerca (voce diretta) e posizione della scelta (0 = la piu' forte)
};

enum class Act { None, CallLast, NextStation, SwitchMode, SwitchVoice, SetPower, BoostOn, ToggleGps, ShowInfo };

struct Effect {
  Act act = Act::None;
  int toMode = kModeData;      // con SwitchMode e SwitchVoice: il modo di arrivo
  int power = 17;              // con SetPower: la potenza scelta (dBm)
  bool volumeUp = false;       // menu chiuso: pressione breve del tasto volume (sale di un livello)
  bool redraw = false;
  MenuBeep beep = MenuBeep::None;
};

class MenuSystem {
 public:
  MenuSystem(const MenuSystem&) = delete;
  MenuSystem& operator=(const MenuSystem&) = delete;
  MenuSystem() : main_(items_, 0), mode_(modeItems_, 2), power_(powerItems_, 0), warn_(warnItems_, 2), mainFlow_(main_), modeFlow_(mode_), powerFlow_(power_), warnFlow_(warn_) {}

  // Costruisce le voci: si chiama all'avvio e dopo ogni passaggio a caldo fra le due voci.
  void configure(const MenuCaps& c) {
    caps_ = c;
    n_ = 0;
    if (c.voiceBuild && c.mode == kModeDirect) items_[n_++] = {labelCall_, kMenuCallId, c.voiceOk};
    if (c.voiceBuild && c.mode == kModeDirect) items_[n_++] = {labelNext_, kMenuNextId, c.voiceOk && c.foundN >= 2};
    if (c.voiceBuild && c.mode == kModeDirect) items_[n_++] = {"Voce standard", kMenuSwitchStdId, c.voiceOk};
    if (c.voiceBuild && c.mode == kModeStd) items_[n_++] = {"Voce diretta", kMenuSwitchDirId, c.voiceOk};
    if (c.voiceBuild && c.mode != kModeData) items_[n_++] = {"Passa ai DATI", kMenuToDataId, true};
    if (c.voiceBuild && c.mode == kModeData) items_[n_++] = {"Passa a VOCE STD", kMenuToStdId, true};
    if (c.voiceBuild && c.mode == kModeData) items_[n_++] = {"Passa a VOCE DIR", kMenuToDirId, true};
    items_[n_++] = {labelPower_, kMenuPowerId, true};
    if (c.gpsPresent) items_[n_++] = {labelGps_, kMenuGpsId, true};
    items_[n_++] = {"Informazioni", kMenuInfoId, true};
    main_ = Menu(items_, n_);
    refreshModeItems();
    mode_ = Menu(modeItems_, 2);
    buildPower(c);
    refresh(c);
  }
  // Ogni giro: le voci con un valore dicono lo stato attuale.
  void refresh(const MenuCaps& c) {
    caps_.gpsOn = c.gpsOn; caps_.powerDbm = c.powerDbm; caps_.voiceOk = c.voiceOk; caps_.boostOn = c.boostOn;
    std::snprintf(caps_.lastPeer, sizeof(caps_.lastPeer), "%.9s", c.lastPeer); caps_.foundN = c.foundN; caps_.foundIdx = c.foundIdx;
    if (c.foundN >= 2) std::snprintf(labelNext_, sizeof(labelNext_), "Prossima %d/%d", c.foundIdx + 1, c.foundN); else std::snprintf(labelNext_, sizeof(labelNext_), "Prossima stazione");
    std::snprintf(labelPower_, sizeof(labelPower_), "Potenza %d dBm", c.powerDbm);
    std::snprintf(labelGps_, sizeof(labelGps_), "GPS %s", c.gpsOn ? "acceso" : "spento");
    if (c.lastPeer[0]) std::snprintf(labelCall_, sizeof(labelCall_), "Chiama %.8s", c.lastPeer); else std::snprintf(labelCall_, sizeof(labelCall_), "Chiama (nessuno)");
    for (size_t i = 0; i < n_; i++) {
      if (items_[i].id == kMenuCallId) items_[i].enabled = c.voiceOk && c.lastPeer[0];
      if (items_[i].id == kMenuNextId) items_[i].enabled = c.voiceOk && c.foundN >= 2;
      if (items_[i].id == kMenuSwitchStdId || items_[i].id == kMenuSwitchDirId) items_[i].enabled = c.voiceOk;
    }
  }

  bool anyOpen() const { return main_.isOpen() || mode_.isOpen() || power_.isOpen() || warn_.isOpen(); }
  bool boostWarnOpen() const { return warn_.isOpen(); }                  // la schermata di AVVISO del BOOST (display_model.h, buildBoostWarn)
  size_t boostWarnSelected() const { return warn_.selectedIndex(); }
  const char* boostWarnLabel(size_t i) const { return warnItems_[i].label; }
  const Menu* openMenu() const { return warn_.isOpen() ? &warn_ : power_.isOpen() ? &power_ : mode_.isOpen() ? &mode_ : main_.isOpen() ? &main_ : nullptr; }
  // il segno * della voce in uso nel menu aperto
  uint8_t starId() const {
    if (mode_.isOpen()) return kModeStayId;
    if (power_.isOpen()) return curPowerId();
    return 255;
  }
  size_t itemCount() const { return n_; }
  const MenuItem& item(size_t i) const { return items_[i]; }
  const MenuItem& modeItem(size_t i) const { return modeItems_[i]; }
  size_t powerCount() const { return nPower_; }
  const MenuItem& powerItem(size_t i) const { return powerItems_[i]; }

  Effect update(PttButton::Event ptt, ButtonGesture::Event vol, bool nodeIdle, uint32_t nowMs) {
    Effect e;
    if (warn_.isOpen()) {                                               // AVVISO del BOOST: si parte da «No»; solo «SI» lo attiva
      const auto a = warnFlow_.update(ptt, vol, nodeIdle, kBoostNoId, nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected && a.outcome.id == kBoostGoId) e.act = Act::BoostOn;
      return e;
    }
    if (power_.isOpen()) {                                              // sottomenu Potenza: le scelte possibili, quella in uso col segno *
      const auto a = powerFlow_.update(ptt, vol, nodeIdle, curPowerId(), nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
        if (a.outcome.id == kPowerBackId) { main_.open(kMenuPowerId, nowMs); e.redraw = true; }         // si torna sulla voce «Potenza»
        else if (a.outcome.id == kPowerBoostId) { if (!caps_.boostOn) openBoostWarn(nowMs); e.redraw = true; }     // il BOOST: prima l'avviso con conferma
        else if (a.outcome.id >= kPowerBaseId && a.outcome.id < kPowerBaseId + kPowerStepCount) { e.act = Act::SetPower; e.power = kPowerSteps[a.outcome.id - kPowerBaseId]; }
      }
      return e;
    }
    if (mode_.isOpen()) {                                               // conferma del cambio di modo (solo verso i Dati e dai Dati: riavvia)
      const auto a = modeFlow_.update(ptt, vol, nodeIdle, kModeStayId, nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected && a.outcome.id == kModeGoId) { e.act = Act::SwitchMode; e.toMode = target_; }
      return e;
    }
    const auto a = mainFlow_.update(ptt, vol, nodeIdle, 255, nowMs);
    copy(e, a);
    e.volumeUp = a.volumeUp;
    if (a.outcome.kind == Menu::Outcome::Kind::Closed && a.outcome.id == kMenuPowerId) { power_.open(curPowerId(), nowMs); e.redraw = true; }     // tornati con Indietro sulla voce Potenza: si riapre
    if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
      switch (a.outcome.id) {
        case kMenuToDataId: askMode(kModeData, nowMs); e.redraw = true; break;
        case kMenuToStdId: askMode(kModeStd, nowMs); e.redraw = true; break;
        case kMenuToDirId: askMode(kModeDirect, nowMs); e.redraw = true; break;
        case kMenuSwitchStdId: e.act = Act::SwitchVoice; e.toMode = kModeStd; break;           // fra le due voci: subito, senza riavvio
        case kMenuSwitchDirId: e.act = Act::SwitchVoice; e.toMode = kModeDirect; break;
        case kMenuCallId: e.act = Act::CallLast; break;
        case kMenuNextId: e.act = Act::NextStation; break;
        case kMenuPowerId: power_.open(curPowerId(), nowMs); e.redraw = true; break;
        case kMenuGpsId: e.act = Act::ToggleGps; break;
        case kMenuInfoId: e.act = Act::ShowInfo; break;
        default: break;
      }
    }
    return e;
  }

 private:
  static void copy(Effect& e, const MenuFlow::Actions& a) { e.redraw = a.redraw; e.beep = a.beep; }
  // conferma del cambio di modo: parte da «No, resto in <modo attuale>»
  void refreshModeItems() {
    char stay[24], go[24];
    std::snprintf(stay, sizeof(stay), "No, resto in %s", modeName(caps_.mode));
    if (std::strlen(stay) > kMaxLabel) std::snprintf(stay, sizeof(stay), "No: resto %s", modeName(caps_.mode));
    std::snprintf(go, sizeof(go), "Si, riavvia: %s", modeName(target_));
    if (std::strlen(go) > kMaxLabel) std::snprintf(go, sizeof(go), "Si: vai a %s", modeName(target_));
    std::snprintf(stayLabel_, sizeof(stayLabel_), "%s", stay); std::snprintf(goLabel_, sizeof(goLabel_), "%s", go);
    modeItems_[0] = {stayLabel_, kModeStayId, true};
    modeItems_[1] = {goLabel_, kModeGoId, true};
  }
  uint8_t curPowerId() const { return caps_.boostOn ? kPowerBoostId : powerId(caps_.powerDbm); }       // la voce con il segno *: il BOOST se acceso, altrimenti la potenza normale
  void openBoostWarn(uint32_t nowMs) {
    std::snprintf(warnNo_, sizeof(warnNo_), "No, resto a %d dBm", caps_.powerDbm);
    warnItems_[0] = {warnNo_, kBoostNoId, true};
    warnItems_[1] = {"SI, attiva BOOST", kBoostGoId, true};
    warn_ = Menu(warnItems_, 2);
    warn_.open(kBoostNoId, nowMs);
  }
  static uint8_t powerId(int dbm) { for (size_t i = 0; i < kPowerStepCount; i++) if (kPowerSteps[i] == dbm) return static_cast<uint8_t>(kPowerBaseId + i); return 255; }
  void buildPower(const MenuCaps& c) {
    nPower_ = 0;
    powerItems_[nPower_++] = {"20 dBm BOOST", kPowerBoostId, true};          // ESTREMO: in cima, appena prima dei 17 dBm; l'avviso con conferma lo precede
    for (size_t i = 0; i < kPowerStepCount; i++) {
      if (kPowerSteps[i] < c.minPowerDbm) continue;
      std::snprintf(powerLabels_[nPower_], sizeof(powerLabels_[0]), "%d dBm%s", kPowerSteps[i], kPowerSteps[i] == 17 ? " (massima)" : kPowerSteps[i] == c.minPowerDbm ? " (minima)" : "");
      powerItems_[nPower_] = {powerLabels_[nPower_], static_cast<uint8_t>(kPowerBaseId + i), true};
      nPower_++;
    }
    powerItems_[nPower_] = {"Indietro", kPowerBackId, true};
    nPower_++;
    power_ = Menu(powerItems_, nPower_);
  }
  void askMode(int target, uint32_t nowMs) { target_ = target; refreshModeItems(); mode_.open(kModeStayId, nowMs); }
  MenuCaps caps_;
  MenuItem items_[10];
  MenuItem modeItems_[2];
  MenuItem powerItems_[kPowerStepCount + 2];
  MenuItem warnItems_[2];
  char warnNo_[24] = "No";
  char powerLabels_[kPowerStepCount + 2][24] = {};
  size_t nPower_ = 0;
  size_t n_ = 0;
  int target_ = kModeData;
  char labelPower_[24] = "Potenza", labelGps_[24] = "GPS", labelCall_[24] = "Chiama", labelNext_[24] = "Prossima stazione", stayLabel_[24] = "", goLabel_[24] = "";
  Menu main_, mode_, power_, warn_;
  MenuFlow mainFlow_, modeFlow_, powerFlow_, warnFlow_;
};

}  // namespace menu
}  // namespace v3
