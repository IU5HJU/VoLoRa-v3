// Menu a bordo del V3 (05/12/2026): quali voci ci sono nei TRE modi (Dati, Voce V2, Voce V3), il sottomenu della voce diretta e la conferma del cambio di modo, con i tasti della v2 (menu.h).
// Tutta la logica sta qui, senza Arduino, cosi' si prova sul PC (tests/test_menu_v3.cpp); main_mobile.cpp fa solo quello che l'esito chiede (cambiare modo, potenza, GPS, voce...).
//   Modo Voce V2:  Modo Standard, Passa ai DATI, Passa a VOCE V3, Voce diretta, Potenza, GPS (se c'e'), Informazioni
//   Modo Dati:     Passa alla VOCE, Passa a VOCE V3, Potenza, GPS (se c'e'), Informazioni   (le voci della voce V2 non ci sono: la voce e' spenta)
//   Modo Voce V3:  Chiama <ultimo>, Passa alla VOCE, Passa ai DATI, Potenza, GPS (se c'e'), Informazioni
//   Modo Voce STD (08/12/2026, voce standard V3): Passa alla VOCE, Passa ai DATI, Passa a VOCE V3, Potenza, GPS (se c'e'), Informazioni; in ogni modo c'e' anche «Passa a VOCE STD» (tranne in quello)
//   «Potenza» apre un sottomenu con le scelte possibili (17 dBm, 14, 10, 7, 5, 2 e, sull'SX1262, fino a -9): quella in uso ha il segno *.
//   Il cambio di modo riavvia la scheda e interrompe la conversazione: prima chiede conferma ("No, resto in ..." e' la voce di partenza).
// Le righe del menu hanno 21 caratteri e i primi due sono "* " o due spazi: le etichette stanno in 19. STUDIO: la logica e' provata sul PC; sulle schede vere no.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "menu.h"

namespace v3 {
namespace menu {

constexpr uint8_t kModeGoId = 130;     // conferma: riavvia nell'altro modo
constexpr uint8_t kModeStayId = 131;   // resta nel modo attuale (voce di partenza)
constexpr uint8_t kMenuToVoiceId = 106;   // «Passa alla VOCE» (voce V2)
constexpr uint8_t kMenuToVoice3Id = 107;  // «Passa a VOCE V3»
constexpr uint8_t kMenuCallId = 108;      // «Chiama <ultimo>» (solo modo Voce V3)
constexpr uint8_t kMenuToVoiceStdId = 109;  // «Passa a VOCE STD» (voce standard V3, Codec2 3200 bloccato: docs/voce-standard-v3.md)
constexpr uint8_t kVoiceAskV3Id = kVoiceModeLongId;   // «Alte prestazioni» = chiedere in voce la voce diretta V3 all'ultima stazione ascoltata
constexpr uint8_t kPowerBaseId = 150;     // «Potenza»: le scelte del sottomenu hanno id 150 + indice nella tabella kPowerSteps
constexpr uint8_t kPowerBackId = 149;     // «Indietro» del sottomenu Potenza
constexpr int kPowerSteps[] = {17, 14, 10, 7, 5, 2, 0, -3, -6, -9};   // dBm, dalla massima: quelle sotto il minimo della radio non si mostrano (SX1278: 2; SX1262: -9)
constexpr size_t kPowerStepCount = sizeof(kPowerSteps) / sizeof(kPowerSteps[0]);
constexpr size_t kMaxLabel = 19;       // caratteri utili di una riga del menu

enum Mode : int { kModeData = 0, kModeVoice = 1, kModeVoice3 = 2, kModeVoiceStd = 3 };
inline const char* modeName(int m) { return m == kModeData ? "DATI" : m == kModeVoice ? "VOCE" : m == kModeVoice3 ? "VOCE V3" : "VOCE STD"; }

struct MenuCaps {
  bool voiceBuild = false;     // firmware con la voce V2 (ambienti mobile_voce_*): ha i tre modi
  int mode = kModeData;        // modo in uso
  bool voiceOk = false;        // modo Voce V2: la voce V2 e' partita (nominativo impostato, memoria bastata); modo Voce V3: l'audio e' partito
  bool directStandard = false; // la diretta standard e' attiva
  bool gpsPresent = false;
  bool gpsOn = false;
  int powerDbm = 17;
  int minPowerDbm = 2;         // la potenza minima della radio (SX1278 2 dBm, SX1262 -9 dBm)
  char lastPeer[10] = "";      // ultima stazione con cui si e' fatta la voce diretta V3 (per «Chiama»)
};

enum class Act { None, SetStandard, SetDirectStandard, AskDirect, AskDirectAll, AskVoiceV3, CallLast, SwitchMode, SetPower, ToggleGps, ShowInfo };

struct Effect {
  Act act = Act::None;
  int toMode = kModeData;      // con SwitchMode: il modo di arrivo
  int power = 17;              // con SetPower: la potenza scelta (dBm)
  bool pttToNode = false;      // menu chiuso: il PTT va alla voce
  bool volumeUp = false;       // menu chiuso: volume breve
  bool redraw = false;
  MenuBeep beep = MenuBeep::None;
};

class MenuSystem {
 public:
  MenuSystem(const MenuSystem&) = delete;
  MenuSystem& operator=(const MenuSystem&) = delete;
  MenuSystem() : main_(items_, 0), voice_(nullptr, 0), mode_(modeItems_, 2), power_(powerItems_, 0), mainFlow_(main_), voiceFlow_(voice_), modeFlow_(mode_), powerFlow_(power_) {}

  // Costruisce le voci: si chiama una volta all'avvio (il modo e la voce non cambiano finche' non si riavvia).
  void configure(const MenuCaps& c) {
    caps_ = c;
    n_ = 0;
    const bool v2 = c.voiceBuild && c.mode == kModeVoice && c.voiceOk;
    const bool v3 = c.voiceBuild && c.mode == kModeVoice3;
    if (v3) items_[n_++] = {labelCall_, kMenuCallId, c.voiceOk};
    if (v2) items_[n_++] = {"Modo Standard", 2, true};
    if (c.voiceBuild && c.mode != kModeData) items_[n_++] = {"Passa ai DATI", kMenuDataId, true};
    if (c.voiceBuild && c.mode != kModeVoice) items_[n_++] = {"Passa alla VOCE", kMenuToVoiceId, true};
    if (c.voiceBuild && c.mode != kModeVoice3) items_[n_++] = {"Passa a VOCE V3", kMenuToVoice3Id, true};
    if (c.voiceBuild && c.mode != kModeVoiceStd) items_[n_++] = {"Passa a VOCE STD", kMenuToVoiceStdId, true};
    if (!c.voiceBuild || v2) items_[n_++] = {"Voce diretta", kMenuVoiceId, true};
    items_[n_++] = {labelPower_, kMenuPowerId, true};
    if (c.gpsPresent) items_[n_++] = {labelGps_, kMenuGpsId, true};
    items_[n_++] = {"Informazioni", kMenuInfoId, true};
    main_ = Menu(items_, n_);
    voiceItems_[0] = {"Diretta standard", kVoiceModeSId, v2};           // subito, senza chiedere (ci si e' gia' accordati a voce)
    voiceItems_[1] = {"Chiedi diretta", kVoiceAskId, v2};               // chiede all'ultima stazione ascoltata e passa insieme, solo se accetta
    voiceItems_[2] = {"Diretta a tutti", kVoiceAskAllId, v2};           // la stessa richiesta a tutti (CQ)
    voiceItems_[3] = {"Alte prestazioni", kVoiceAskV3Id, v2};           // chiede in voce la voce diretta V3 (terzo modo, con riavvio) all'ultima stazione ascoltata
    voiceItems_[4] = {"Alta qualita'", kVoiceModeHighId, false};        // G.711 in FSK: non ancora nel firmware
    voiceItems_[5] = {"Indietro", kVoiceBackId, true};
    voice_ = Menu(voiceItems_, 6);
    refreshModeItems();
    mode_ = Menu(modeItems_, 2);
    buildPower(c);
    refresh(c);
  }
  // Ogni giro: le voci con un valore dicono lo stato attuale.
  void refresh(const MenuCaps& c) {
    caps_.directStandard = c.directStandard; caps_.gpsOn = c.gpsOn; caps_.powerDbm = c.powerDbm; caps_.voiceOk = c.voiceOk;
    std::snprintf(caps_.lastPeer, sizeof(caps_.lastPeer), "%.9s", c.lastPeer);
    std::snprintf(labelPower_, sizeof(labelPower_), "Potenza %d dBm", c.powerDbm);
    std::snprintf(labelGps_, sizeof(labelGps_), "GPS %s", c.gpsOn ? "acceso" : "spento");
    if (c.lastPeer[0]) std::snprintf(labelCall_, sizeof(labelCall_), "Chiama %.8s", c.lastPeer); else std::snprintf(labelCall_, sizeof(labelCall_), "Chiama (nessuno)");
    for (size_t i = 0; i < n_; i++) if (items_[i].id == kMenuCallId) items_[i].enabled = c.voiceOk && c.lastPeer[0];
  }

  bool anyOpen() const { return main_.isOpen() || voice_.isOpen() || mode_.isOpen() || power_.isOpen(); }
  const Menu* openMenu() const { return power_.isOpen() ? &power_ : mode_.isOpen() ? &mode_ : voice_.isOpen() ? &voice_ : main_.isOpen() ? &main_ : nullptr; }
  // il segno * della voce in uso nel menu aperto
  uint8_t starId() const {
    if (mode_.isOpen()) return kModeStayId;
    if (power_.isOpen()) return powerId(caps_.powerDbm);
    const bool v = caps_.voiceBuild && caps_.mode == kModeVoice && caps_.voiceOk;
    if (voice_.isOpen()) return v && caps_.directStandard ? kVoiceModeSId : 255;
    return v ? (caps_.directStandard ? kMenuVoiceId : 2) : 255;
  }
  size_t itemCount() const { return n_; }
  const MenuItem& item(size_t i) const { return items_[i]; }
  const MenuItem& voiceItem(size_t i) const { return voiceItems_[i]; }
  const MenuItem& modeItem(size_t i) const { return modeItems_[i]; }
  size_t powerCount() const { return nPower_; }
  const MenuItem& powerItem(size_t i) const { return powerItems_[i]; }

  Effect update(PttButton::Event ptt, ButtonGesture::Event vol, bool nodeIdle, uint32_t nowMs) {
    Effect e;
    const bool v = caps_.voiceBuild && caps_.mode == kModeVoice && caps_.voiceOk;
    const uint8_t curMain = v ? (caps_.directStandard ? kMenuVoiceId : 2) : 255;
    const uint8_t curSub = v && caps_.directStandard ? kVoiceModeSId : 255;
    if (power_.isOpen()) {                                              // sottomenu Potenza: le scelte possibili, quella in uso col segno *
      const auto a = powerFlow_.update(ptt, vol, nodeIdle, powerId(caps_.powerDbm), nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
        if (a.outcome.id == kPowerBackId) { main_.open(kMenuPowerId, nowMs); e.redraw = true; }         // si torna sulla voce «Potenza»
        else if (a.outcome.id >= kPowerBaseId && a.outcome.id < kPowerBaseId + kPowerStepCount) { e.act = Act::SetPower; e.power = kPowerSteps[a.outcome.id - kPowerBaseId]; }
      }
      return e;
    }
    if (mode_.isOpen()) {                                               // conferma del cambio di modo
      const auto a = modeFlow_.update(ptt, vol, nodeIdle, kModeStayId, nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected && a.outcome.id == kModeGoId) { e.act = Act::SwitchMode; e.toMode = target_; }
      return e;
    }
    if (voice_.isOpen()) {                                              // sottomenu Voce diretta
      const auto a = voiceFlow_.update(ptt, vol, nodeIdle, curSub, nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
        if (a.outcome.id == kVoiceBackId) { main_.open(curMain, nowMs); e.redraw = true; }
        else if (a.outcome.id == kVoiceModeSId) e.act = Act::SetDirectStandard;
        else if (a.outcome.id == kVoiceAskId) e.act = Act::AskDirect;
        else if (a.outcome.id == kVoiceAskAllId) e.act = Act::AskDirectAll;
        else if (a.outcome.id == kVoiceAskV3Id) e.act = Act::AskVoiceV3;
      }
      return e;
    }
    const auto a = mainFlow_.update(ptt, vol, nodeIdle, curMain, nowMs);
    copy(e, a);
    e.pttToNode = a.pttToNode; e.volumeUp = a.volumeUp;
    if (a.outcome.kind == Menu::Outcome::Kind::Closed && a.outcome.id == kMenuVoiceId) {     // Voce diretta e' la voce in uso (diretta standard attiva): si apre lo stesso il sottomenu
      voice_.open(curSub, nowMs); e.redraw = true;
    }
    if (a.outcome.kind == Menu::Outcome::Kind::Closed && a.outcome.id == kMenuPowerId) { power_.open(powerId(caps_.powerDbm), nowMs); e.redraw = true; }     // tornati con Indietro sulla voce Potenza: si riapre
    if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
      switch (a.outcome.id) {
        case 2: e.act = Act::SetStandard; break;
        case kMenuDataId: askMode(kModeData, nowMs); e.redraw = true; break;
        case kMenuToVoiceId: askMode(kModeVoice, nowMs); e.redraw = true; break;
        case kMenuToVoice3Id: askMode(kModeVoice3, nowMs); e.redraw = true; break;
        case kMenuToVoiceStdId: askMode(kModeVoiceStd, nowMs); e.redraw = true; break;
        case kMenuCallId: e.act = Act::CallLast; break;
        case kMenuVoiceId: voice_.open(curSub, nowMs); e.redraw = true; break;
        case kMenuPowerId: power_.open(powerId(caps_.powerDbm), nowMs); e.redraw = true; break;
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
  static uint8_t powerId(int dbm) { for (size_t i = 0; i < kPowerStepCount; i++) if (kPowerSteps[i] == dbm) return static_cast<uint8_t>(kPowerBaseId + i); return 255; }
  void buildPower(const MenuCaps& c) {
    nPower_ = 0;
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
  MenuItem voiceItems_[6];
  MenuItem powerItems_[kPowerStepCount + 1];
  char powerLabels_[kPowerStepCount + 1][24] = {};
  size_t nPower_ = 0;
  size_t n_ = 0;
  int target_ = kModeData;
  char labelPower_[24] = "Potenza", labelGps_[24] = "GPS", labelCall_[24] = "Chiama", stayLabel_[24] = "", goLabel_[24] = "";
  Menu main_, voice_, mode_, power_;
  MenuFlow mainFlow_, voiceFlow_, modeFlow_, powerFlow_;
};

}  // namespace menu
}  // namespace v3
