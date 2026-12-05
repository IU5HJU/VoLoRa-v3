// Menu a bordo del V3 (05/12/2026): quali voci ci sono in modo Voce e in modo Dati, il sottomenu della voce diretta e la conferma del cambio di modo, con i tasti della v2 (menu.h).
// Tutta la logica sta qui, senza Arduino, cosi' si prova sul PC (tests/test_menu_v3.cpp); main_mobile.cpp fa solo quello che l'esito chiede (cambiare modo, potenza, GPS, voce...).
//   Modo Voce:  Modo Standard, Passa ai DATI, Voce diretta, Potenza, GPS (se c'e'), Informazioni
//   Modo Dati:  Passa alla VOCE, Potenza, GPS (se c'e'), Informazioni   (le voci della voce V2 non ci sono: la voce e' spenta)
//   Il cambio di modo riavvia la scheda e interrompe la conversazione: prima chiede conferma ("No, resto in ..." e' la voce di partenza).
// Le righe del menu hanno 21 caratteri e i primi due sono "* " o due spazi: le etichette stanno in 19. STUDIO: la logica e' provata sul PC; sulle schede vere no.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "menu.h"

namespace v3 {
namespace menu {

constexpr uint8_t kModeGoId = 130;     // conferma: riavvia nell'altro modo
constexpr uint8_t kModeStayId = 131;   // resta nel modo attuale (voce di partenza)
constexpr size_t kMaxLabel = 19;       // caratteri utili di una riga del menu

struct MenuCaps {
  bool voiceBuild = false;     // firmware con la voce V2 (ambienti mobile_voce_*)
  bool voiceMode = false;      // modo Voce in uso (altrimenti Dati)
  bool voiceOk = false;        // la voce V2 e' partita (nominativo impostato, memoria bastata)
  bool directStandard = false; // la diretta standard e' attiva
  bool gpsPresent = false;
  bool gpsOn = false;
  int powerDbm = 17;
};

enum class Act { None, SetStandard, SetDirectStandard, AskDirect, AskDirectAll, SwitchMode, CyclePower, ToggleGps, ShowInfo };

struct Effect {
  Act act = Act::None;
  bool toVoice = false;        // con SwitchMode: il modo di arrivo
  bool pttToNode = false;      // menu chiuso: il PTT va alla voce
  bool volumeUp = false;       // menu chiuso: volume breve
  bool redraw = false;
  MenuBeep beep = MenuBeep::None;
};

class MenuSystem {
 public:
  MenuSystem(const MenuSystem&) = delete;
  MenuSystem& operator=(const MenuSystem&) = delete;
  MenuSystem() : main_(items_, 0), voice_(nullptr, 0), mode_(modeItems_, 2), mainFlow_(main_), voiceFlow_(voice_), modeFlow_(mode_) {}

  // Costruisce le voci: si chiama una volta all'avvio (il modo e la voce non cambiano finche' non si riavvia).
  void configure(const MenuCaps& c) {
    caps_ = c;
    n_ = 0;
    if (c.voiceBuild && c.voiceMode && c.voiceOk) items_[n_++] = {"Modo Standard", 2, true};
    if (c.voiceBuild) items_[n_++] = {c.voiceMode ? "Passa ai DATI" : "Passa alla VOCE", kMenuDataId, true};
    if (!c.voiceBuild || (c.voiceMode && c.voiceOk)) items_[n_++] = {"Voce diretta", kMenuVoiceId, true};
    items_[n_++] = {labelPower_, kMenuPowerId, true};
    if (c.gpsPresent) items_[n_++] = {labelGps_, kMenuGpsId, true};
    items_[n_++] = {"Informazioni", kMenuInfoId, true};
    main_ = Menu(items_, n_);
    const bool vok = c.voiceBuild && c.voiceMode && c.voiceOk;
    voiceItems_[0] = {"Diretta standard", kVoiceModeSId, vok};           // subito, senza chiedere (ci si e' gia' accordati a voce)
    voiceItems_[1] = {"Chiedi diretta", kVoiceAskId, vok};               // chiede all'ultima stazione ascoltata e passa insieme, solo se accetta
    voiceItems_[2] = {"Diretta a tutti", kVoiceAskAllId, vok};           // la stessa richiesta a tutti (CQ)
    voiceItems_[3] = {"Alte prestazioni", kVoiceModeLongId, false};      // voce diretta V3 a scalini: non ancora nel firmware
    voiceItems_[4] = {"Alta qualita'", kVoiceModeHighId, false};         // G.711 in FSK: non ancora nel firmware
    voiceItems_[5] = {"Indietro", kVoiceBackId, true};
    voice_ = Menu(voiceItems_, 6);
    modeItems_[0] = {c.voiceMode ? "No, resto in VOCE" : "No, resto in DATI", kModeStayId, true};
    modeItems_[1] = {c.voiceMode ? "Si, riavvia: DATI" : "Si, riavvia: VOCE", kModeGoId, true};
    mode_ = Menu(modeItems_, 2);
    refresh(c);
  }
  // Ogni giro: le voci con un valore dicono lo stato attuale.
  void refresh(const MenuCaps& c) {
    caps_.directStandard = c.directStandard; caps_.gpsOn = c.gpsOn; caps_.powerDbm = c.powerDbm; caps_.voiceOk = c.voiceOk;
    std::snprintf(labelPower_, sizeof(labelPower_), "Potenza %d dBm", c.powerDbm);
    std::snprintf(labelGps_, sizeof(labelGps_), "GPS %s", c.gpsOn ? "acceso" : "spento");
  }

  bool anyOpen() const { return main_.isOpen() || voice_.isOpen() || mode_.isOpen(); }
  const Menu* openMenu() const { return mode_.isOpen() ? &mode_ : voice_.isOpen() ? &voice_ : main_.isOpen() ? &main_ : nullptr; }
  // il segno * della voce in uso nel menu aperto
  uint8_t starId() const {
    if (mode_.isOpen()) return kModeStayId;
    const bool v = caps_.voiceBuild && caps_.voiceMode && caps_.voiceOk;
    if (voice_.isOpen()) return v && caps_.directStandard ? kVoiceModeSId : 255;
    return v ? (caps_.directStandard ? kMenuVoiceId : 2) : 255;
  }
  size_t itemCount() const { return n_; }
  const MenuItem& voiceItem(size_t i) const { return voiceItems_[i]; }
  const MenuItem& item(size_t i) const { return items_[i]; }

  Effect update(PttButton::Event ptt, ButtonGesture::Event vol, bool nodeIdle, uint32_t nowMs) {
    Effect e;
    const bool v = caps_.voiceBuild && caps_.voiceMode && caps_.voiceOk;
    const uint8_t curMain = v ? (caps_.directStandard ? kMenuVoiceId : 2) : 255;
    const uint8_t curSub = v && caps_.directStandard ? kVoiceModeSId : 255;
    if (mode_.isOpen()) {                                               // conferma del cambio di modo
      const auto a = modeFlow_.update(ptt, vol, nodeIdle, kModeStayId, nowMs);
      copy(e, a);
      if (a.outcome.kind == Menu::Outcome::Kind::Selected && a.outcome.id == kModeGoId) { e.act = Act::SwitchMode; e.toVoice = !caps_.voiceMode; }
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
      }
      return e;
    }
    const auto a = mainFlow_.update(ptt, vol, nodeIdle, curMain, nowMs);
    copy(e, a);
    e.pttToNode = a.pttToNode; e.volumeUp = a.volumeUp;
    if (a.outcome.kind == Menu::Outcome::Kind::Closed && a.outcome.id == kMenuVoiceId) {     // Voce diretta e' la voce in uso (diretta standard attiva): si apre lo stesso il sottomenu
      voice_.open(curSub, nowMs); e.redraw = true;
    }
    if (a.outcome.kind == Menu::Outcome::Kind::Selected) {
      switch (a.outcome.id) {
        case 2: e.act = Act::SetStandard; break;
        case kMenuDataId: mode_.open(kModeStayId, nowMs); e.redraw = true; break;
        case kMenuVoiceId: voice_.open(curSub, nowMs); e.redraw = true; break;
        case kMenuPowerId: e.act = Act::CyclePower; break;
        case kMenuGpsId: e.act = Act::ToggleGps; break;
        case kMenuInfoId: e.act = Act::ShowInfo; break;
        default: break;
      }
    }
    return e;
  }

 private:
  static void copy(Effect& e, const MenuFlow::Actions& a) { e.redraw = a.redraw; e.beep = a.beep; }
  MenuCaps caps_;
  MenuItem items_[8];
  MenuItem modeItems_[2];
  MenuItem voiceItems_[6];
  size_t n_ = 0;
  char labelPower_[24] = "Potenza", labelGps_[24] = "GPS";
  Menu main_, voice_, mode_;
  MenuFlow mainFlow_, voiceFlow_, modeFlow_;
};

}  // namespace menu
}  // namespace v3
