// Voce V2 dentro il firmware V3 mobile (ambienti mobile_voce_*, -DVL3_VOICE_V2). STUDIO: compila in CI, mai eseguito su una scheda.
// La voce e' il codice della v2, NON modificato (third_party/VoLoRa-v2, via i collegamenti in lib/): VoiceNode (PTT, pacchetti, parita', profili, messaggio vocale), Codec2, audio I2S (INMP441 e
// MAX98357A) e radio RadioLora. Qui c'e' solo la colla: le impostazioni dalle preferenze del V3, il notificatore che porta gli eventi sullo schermo del V3 (display_model.h, schermate della v2),
// la radio unica con i dati V3 (radio_arb.h: voce di base, dati a comando) e i comandi seriali VFREQ, VSHIFT, VOL, VMIC, VSTATO. Della v2 resta SOLO la voce Standard (3200): niente Range, Messaggio, Diretta della v2, niente riavvii per cambiare modo.
// Documentazione: docs/voce-v2-nel-v3.md.
#pragma once
#if defined(VL3_VOICE_V2)

#include <Arduino.h>
#include <Preferences.h>

#include "audio_io.h"
#include "codec2_adapter.h"
#include "radio_lora.h"
#include "voice_node.h"

#include "display_model.h"
#include "position.h"
#include "radio_arb.h"

namespace v3 {
namespace vv2 {

// Eventi della VoiceNode -> stato per lo schermo (come UiNotifier della v2, senza disegnare)
class Notifier : public lcr::INotifier {
 public:
  explicit Notifier(AudioIo& a) : audio_(a) {}
  void setOwn(const v3::Position& p) { own_ = p; }
  void setMaxTurnS(int s) { maxTurnS = s; }
  // stato
  bool tx = false, rx = false, haveLast = false, lastVia = false, lastBeacon = false, viaNow = false;
  uint32_t txStartMs = 0, lastLost = 0, lastRecovered = 0;
  char rxCall[16] = "", lastCall[16] = "", dist[12] = "", lastDist[12] = "", msgCall[16] = "";
  int maxTurnS = 30;
  uint8_t msgKind = 0;                           // 0 nessun messaggio in casella, 1 vocale, 2 testo
  bool msgOpen = false;
  const char* warn = "";
  uint32_t warnUntilMs = 0;
  uint32_t rxPackets = 0;

  void txStarted() override { tx = true; txStartMs = millis(); haveLast = false; warn = ""; }
  void txEnded(bool limit) override {
    tx = false;
    if (limit) { snprintf(limitBuf_, sizeof(limitBuf_), "LIMITE %d s", maxTurnS); setWarn(limitBuf_, 2000); }
    audio_.beep(1000, 50);                       // «roger»: fine della trasmissione
  }
  void pttDenied(lcr::DenyReason r) override {
    switch (r) {
      case lcr::DenyReason::Receiving: setWarn("STAI RICEVENDO", 1500); break;
      case lcr::DenyReason::ChannelBusy: setWarn("CANALE OCCUPATO", 1500); break;
      case lcr::DenyReason::Transmitting: setWarn("TX IN CORSO", 1500); break;
      case lcr::DenyReason::NoCallsign: setWarn("IMPOSTA NOMINATIVO", 1500); break;
      case lcr::DenyReason::TextOnly: setWarn("SOLO TESTO", 1500); break;
      case lcr::DenyReason::NoDestination: setWarn("IMPOSTA DESTINAT.", 1500); break;
    }
  }
  void rxStarted() override { rx = true; rxCall[0] = 0; dist[0] = 0; viaNow = false; warn = ""; }
  void rxCallsign(const char* c) override { snprintf(rxCall, sizeof(rxCall), "%.12s", c); }
  void rxPosition(const lcr::Position& p) override {
    v3::Position a; a.valid = p.valid; a.fromGps = p.fromGps; a.latE7 = p.latE7; a.lonE7 = p.lonE7;
    dist[0] = 0;
    if (own_.valid && a.valid) v3::formatDistance(dist, sizeof(dist), v3::distanceKm(own_, a));
  }
  void rxViaRepeater() override { viaNow = true; }
  void rxEnded(const char* c, uint32_t lost, uint32_t recovered) override {
    rx = false; haveLast = true; lastBeacon = false; lastVia = viaNow; lastLost = lost; lastRecovered = recovered;
    snprintf(lastCall, sizeof(lastCall), "%.12s", c[0] ? c : rxCall);
    snprintf(lastDist, sizeof(lastDist), "%s", dist);
    Serial.printf("RX fine: %s, frame persi %lu, pacchetti recuperati %lu\n", lastCall, static_cast<unsigned long>(lost), static_cast<unsigned long>(recovered));
  }
  void beaconReceived(const char* c) override {
    haveLast = true; lastBeacon = true; lastVia = false; snprintf(lastCall, sizeof(lastCall), "%.12s", c); lastDist[0] = 0;
  }
  void messageReceived(bool isText, const char* c) override { msgKind = isText ? 2 : 1; snprintf(msgCall, sizeof(msgCall), "%.12s", c); audio_.beep(900, 80); }
  void messageOpened(bool isText) override { msgOpen = true; (void)isText; }
  void messageClosed() override { msgKind = 0; msgOpen = false; }
  void setWarn(const char* w, uint32_t ms) { warn = w; warnUntilMs = millis() + ms; }

 private:
  AudioIo& audio_;
  v3::Position own_;
  char limitBuf_[24] = "";
};

// Il «nodo» della voce con tutto il necessario; nessun oggetto grosso e' statico (la RAM statica del V3 e' al limite): tutto sullo heap.
class Host {
 public:
  // Da chiamare dopo che la radio del V3 e' partita (BoardRadio::begin) e con il nominativo noto.
  bool begin(const char* call, int powerDbm, Preferences& prefs) {
    prefs_ = &prefs;
    lcr::Settings s;
    strncpy(s.callsign, call, lcr::kMaxCallsign);
    const uint32_t f = prefs.getUInt("vfreq", 433475);
    s.freqKhz = s.freqRangeKhz = s.freqMsgKhz = f;
    s.shiftKhz = prefs.getInt("vshift", 0);
    s.powerDbm = powerDbm;
    s.volume = prefs.getInt("vvol", lcr::kDefaultVolume);
    s.micFloorDb = prefs.getInt("vmic", lcr::kDefaultMicFloorDb);
    s.freqDirKhz = prefs.getUInt("vfreqd", f);        // frequenza della diretta standard (di base come lo Standard)
    direct_ = prefs.getBool("vdir", false);
    s.profile = direct_ ? lcr::kProfileDirect : lcr::kProfileStandard;   // Standard = voce V2 con shift; Diretta = stessa voce V2 (stessi parametri e Codec2 3200) su frequenza comune, simplex (decisioni del 03/12/2026)
    s.posTx = true;                                  // nominativo, rapporto e posizione sono sempre trasmessi (regole del progetto)
    settings_ = s;
    const lcr::Profile& prof = lcr::profileFor(settings_.profile);
    codec_ = new Codec2Adapter();
    if (!codec_->begin(prof.codecMode)) { Serial.println("ERRORE Codec2 non parte"); return false; }
    audio_ = new AudioIo();
    if (!audio_->begin()) { Serial.println("ERRORE audio I2S non parte (microfono e amplificatore collegati?)"); return false; }
    audio_->setVolumeStep(settings_.volume);
    audio_->setMicFloor(settings_.micFloorDb);
    vradio_ = new RadioLora();
    if (!vradio_->begin(settings_)) { Serial.printf("ERRORE radio della voce non parte (%d)\n", vradio_->lastError()); return false; }
    notifier_ = new Notifier(*audio_);
    notifier_->setMaxTurnS(static_cast<int>(prof.maxTurnMs / 1000));
    lcr::NodeConfig cfg;
    strncpy(cfg.callsign, settings_.callsign, lcr::kMaxCallsign);
    cfg.fec = true;
    cfg.newSessionId = []() -> uint16_t { return static_cast<uint16_t>(esp_random()); };
    cfg.profile = settings_.profile;
    cfg.sendPosition = true;
    cfg.sweepMaxDbm = lcr::kMaxPowerDbm;
    cfg.sweepMinDbm = lcr::kMinPowerDbm;
    cfg.sweepRestoreDbm = settings_.powerDbm;
    node_ = new lcr::VoiceNode(cfg, *vradio_, *codec_, audio_->mic(), audio_->speaker(), *notifier_);
    ok_ = true;
    Serial.printf("[voce] V2 pronta: profilo %s, %.3f MHz, SF%d BW%.0f, %d dBm, shift %ld kHz, volume %d\n", prof.name, static_cast<double>(settings_.freqMhz()), prof.sf, static_cast<double>(prof.bwKhz),
                  settings_.powerDbm, static_cast<long>(settings_.shiftKhz), settings_.volume);
    return true;
  }
  bool ok() const { return ok_; }
  void (*toDataHook)() = nullptr;
  RadioArb& arb() { return arb_; }
  const RadioArb& arb() const { return arb_; }
  lcr::VoiceNode* node() { return node_; }
  AudioIo* audio() { return audio_; }
  Notifier* notifier() { return notifier_; }
  uint8_t profileId() const { return settings_.profile; }
  char profileLetter() const { return direct_ ? 'D' : 'S'; }
  bool directStandard() const { return direct_; }
  double freqMhz() const { return static_cast<double>(settings_.freqMhz()); }
  float lastRssi() const { return vradio_ ? vradio_->lastRssi() : 0.0f; }
  float lastSnr() const { return vradio_ ? vradio_->lastSnr() : 0.0f; }
  bool voiceBusy() const { return node_ && (node_->state() != lcr::VoiceNode::State::Idle || node_->recPhase() != lcr::VoiceNode::RecPhase::None || node_->messageOpen()); }
  bool nodeIdle() const { return !voiceBusy(); }

  // Il PTT arriva dal menu del V3 (act.pttToNode). Con la radio sui dati fermi la voce torna subito; con i dati in corso il PTT e' rifiutato.
  // Ritorna true se e' andato alla voce.
  bool ptt(bool pressed, uint32_t ms, double now, bool dataWanted, bool dataBusy, bool* switchedToVoice) {
    *switchedToVoice = false;
    if (!ok_) return false;
    if (!pressed) { if (arb_.mode() == RadioArb::Mode::Voice) node_->pttReleased(ms); return true; }
    if (!arb_.pttAllowed(dataWanted, dataBusy)) { notifier_->setWarn("DATI V3 IN CORSO", 1500); return false; }
    const RadioArb::Mode before = arb_.mode();
    const RadioArb::Mode m = arb_.update(now, voiceBusy(), dataWanted, dataBusy, true);
    if (m != before) { toVoice(); *switchedToVoice = true; }
    node_->pttPressed(ms);
    return true;
  }
  // Un giro del ciclo principale. Ritorna true se la radio e' sui dati (il chiamante fa girare la Station e il servizio della radio V3).
  bool loop(uint32_t ms, double now, bool dataWanted, bool dataBusy) {
    if (!ok_) return true;
    const RadioArb::Mode before = arb_.mode();
    const RadioArb::Mode m = arb_.update(now, voiceBusy(), dataWanted, dataBusy, false);
    if (m != before) { if (m == RadioArb::Mode::Voice) toVoice(); else toData(); }
    audio_->loop(ms);
    if (m == RadioArb::Mode::Voice) node_->tick(ms);
    if (notifier_->warn[0] && ms >= notifier_->warnUntilMs) notifier_->warn = "";
    return m == RadioArb::Mode::Data;
  }
  void setPosition(const lcr::Position& p, const v3::Position& own) { if (node_) node_->setOwnPosition(p, true); if (notifier_) notifier_->setOwn(own); }
  void volumeUp() {
    if (!audio_) return;
    const int next = audio_->volumeStep() >= lcr::AudioBackEnd::kVolumeSteps ? 1 : audio_->volumeStep() + 1;
    audio_->setVolumeStep(next);
    audio_->beep(600, 40);
  }
  void beep(float hz, uint32_t ms) { if (audio_) audio_->beep(hz, ms); }
  bool applyRadio() {
    if (!vradio_) return false;
    const bool r = vradio_->begin(settings_);
    if (arb_.mode() == RadioArb::Mode::Data) toData();                 // la radio era sui dati: si rimette com'era
    return r;
  }
  void setPower(int dbm) { if (vradio_) vradio_->setPower(dbm); settings_.powerDbm = dbm; }
  // «Diretta standard» (menu Voce diretta) o «Modo Standard»: la stessa voce V2 (stessi parametri radio, Codec2 3200, stessi pacchetti: si sente con ogni scheda V2 sulla stessa frequenza), ma la diretta usa la
  // frequenza comune FREQDIR e trasmette sulla stessa frequenza con cui ascolta (niente shift, simplex). Cambio a caldo, senza riavvio: la radio della v2 si reinizializza (ogni cambio lascia nello
  // heap i due piccoli oggetti RadioLib della v2, circa 300 byte: i cambi sono rari).
  bool setDirectStandard(bool on) {
    if (!ok_) return false;
    direct_ = on;
    prefs_->putBool("vdir", on);
    settings_.profile = on ? lcr::kProfileDirect : lcr::kProfileStandard;
    return applyRadio();
  }
  // Riempie lo schermo (display_model.h) con lo stato della voce
  void fillDisplay(disp::Input& in, uint32_t ms) {
    in.voxOn = ok_;
    if (!ok_) return;
    in.voxProfile = profileLetter();
    in.volume = audio_->volumeStep();
    in.dataHold = arb_.mode() == RadioArb::Mode::Data;
    if (!in.dataHold) in.freqMhz = freqMhz();
    in.voxMaxS = notifier_->maxTurnS;
    if (notifier_->tx) { in.vox = disp::Input::Vox::Tx; in.voxTxS = static_cast<int>((ms - notifier_->txStartMs) / 1000); }
    else if (notifier_->rx) {
      in.vox = disp::Input::Vox::Rx; in.voxCall = notifier_->rxCall; in.voxRssi = static_cast<int>(lastRssi()); in.voxSnr = lastSnr();
      snprintf(in.voxDist, sizeof(in.voxDist), "%s", notifier_->dist);
    } else in.vox = disp::Input::Vox::Idle;
    in.voxHaveLast = notifier_->haveLast; in.voxLastCall = notifier_->lastCall; in.voxLost = notifier_->lastLost; in.voxRecovered = notifier_->lastRecovered;
    in.voxVia = notifier_->lastVia; in.voxBeacon = notifier_->lastBeacon;
    if (in.vox == disp::Input::Vox::Idle) { snprintf(in.voxDist, sizeof(in.voxDist), "%s", notifier_->lastDist); in.voxRssi = static_cast<int>(lastRssi()); in.voxSnr = lastSnr(); }
    in.voxWarn = notifier_->warn;
    in.voxMsg = notifier_->msgKind;
    if (notifier_->msgKind == 2 && node_) in.voxText = node_->inbox().text();
  }
  // Comandi seriali; ritorna true se la riga era una di quelle della voce
  bool command(const char* line) {
    if (!strncasecmp(line, "VFREQ ", 6)) {
      const double mhz = atof(line + 6);
      if (mhz < 400.0 || mhz > 480.0) { Serial.println("ERR VFREQ <MHz>, per esempio VFREQ 433.475 (campo della radio)"); return true; }
      settings_.freqKhz = settings_.freqRangeKhz = settings_.freqMsgKhz = static_cast<uint32_t>(mhz * 1000.0 + 0.5);
      prefs_->putUInt("vfreq", settings_.freqKhz);
      applyRadio();
      Serial.printf("OK frequenza della voce Standard %.3f MHz salvata e applicata\n", mhz); return true;
    }
    if (!strncasecmp(line, "VFREQD ", 7)) {
      const double mhz = atof(line + 7);
      if (mhz < 400.0 || mhz > 480.0) { Serial.println("ERR VFREQD <MHz>, per esempio VFREQD 433.500 (frequenza comune della diretta standard)"); return true; }
      settings_.freqDirKhz = static_cast<uint32_t>(mhz * 1000.0 + 0.5);
      prefs_->putUInt("vfreqd", settings_.freqDirKhz);
      applyRadio();
      Serial.printf("OK frequenza della diretta standard %.3f MHz salvata e applicata\n", mhz); return true;
    }
    if (!strncasecmp(line, "VSHIFT ", 7)) {
      const int kHz = atoi(line + 7);
      if (kHz < -10000 || kHz > 10000) { Serial.println("ERR VSHIFT <kHz> da -10000 a 10000 (0 = simplex)"); return true; }
      settings_.shiftKhz = kHz; prefs_->putInt("vshift", kHz); applyRadio();
      Serial.printf("OK shift %d kHz salvato e applicato (solo Standard: la diretta e' simplex)\n", kHz); return true;
    }
    if (!strncasecmp(line, "VOL ", 4)) {
      const int v = atoi(line + 4);
      if (v < 0 || v > lcr::AudioBackEnd::kVolumeSteps) { Serial.println("ERR VOL 0-10"); return true; }
      if (audio_) audio_->setVolumeStep(v);
      prefs_->putInt("vvol", v); Serial.printf("OK volume %d\n", v); return true;
    }
    if (!strncasecmp(line, "VMIC ", 5)) {
      const int v = atoi(line + 5);
      if (v < -80 || v > -36) { Serial.println("ERR VMIC da -80 a -36 dBFS (fondo del microfono)"); return true; }
      if (audio_) audio_->setMicFloor(v);
      prefs_->putInt("vmic", v); Serial.printf("OK fondo del microfono %d dBFS\n", v); return true;
    }
    if (!strncasecmp(line, "VSTATO", 6)) {
      Serial.printf("[voce] %s, profilo %c, %.3f MHz, radio sui %s (cambi %lu), volume %d, RX %s, TX %s, RSSI %.0f SNR %.1f, heap libero %u\n", ok_ ? "attiva" : "NON attiva", profileLetter(), freqMhz(),
                    arb_.mode() == RadioArb::Mode::Voice ? "voce" : "dati V3", static_cast<unsigned long>(arb_.switches()), audio_ ? audio_->volumeStep() : 0,
                    notifier_ && notifier_->rx ? "in corso" : "no", notifier_ && notifier_->tx ? "in corso" : "no", static_cast<double>(lastRssi()), static_cast<double>(lastSnr()), static_cast<unsigned>(ESP.getFreeHeap()));
      return true;
    }
    return false;
  }

 private:
  // voce -> dati: la radio del V3 si riconfigura sul gradino in uso (il chip riparte con i parametri V3): lo fa la funzione data da main_mobile.cpp
  void toData() { if (toDataHook) toDataHook(); }
  void toVoice() { if (vradio_) vradio_->fskEnd(); }       // fskEnd() della v2 rifa' l'inizializzazione LoRa della voce (reset del chip, parametri del profilo, ascolto)

  bool ok_ = false, direct_ = false;
  Preferences* prefs_ = nullptr;
  lcr::Settings settings_;
  Codec2Adapter* codec_ = nullptr;
  AudioIo* audio_ = nullptr;
  RadioLora* vradio_ = nullptr;
  Notifier* notifier_ = nullptr;
  lcr::VoiceNode* node_ = nullptr;
  RadioArb arb_;
};

}  // namespace vv2
}  // namespace v3

#endif  // VL3_VOICE_V2
