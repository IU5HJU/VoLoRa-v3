// Voce V2 dentro il firmware V3 mobile (ambienti mobile_voce_*, -DVL3_VOICE_V2). STUDIO: compila in CI, mai eseguito su una scheda.
// La voce e' il codice della v2, NON modificato (third_party/VoLoRa-v2, via i collegamenti in lib/): VoiceNode (PTT, pacchetti, parita', profili, messaggio vocale), Codec2, audio I2S (INMP441 e
// MAX98357A) e radio RadioLora. Qui c'e' solo la colla: le impostazioni dalle preferenze del V3, il notificatore che porta gli eventi sullo schermo del V3 (display_model.h, schermate della v2),
// la radio unica con i dati V3 (radio_arb.h: voce di base, dati a comando) e i comandi seriali VFREQ, VSHIFT, VOL, VMIC, VSTATO. Della v2 resta SOLO la voce Standard (3200): niente Range, Messaggio, Diretta della v2, niente riavvii per cambiare modo.
// Documentazione: docs/voce-v2-nel-v3.md.
#pragma once
#if defined(VL3_VOICE_V2)

#include <cstdarg>
#include <new>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <Arduino.h>
#include <Preferences.h>

#include "mode_handoff.h"
#include "audio_io.h"
#include "codec2_adapter.h"
#include "radio_lora.h"
#include "voice_node.h"

#include "data_request.h"
#include "display_model.h"
#include "position.h"
#include "radio_arb.h"

namespace v3 {
namespace vv2 {

// Registro della scheda (comando LOG e C_LOG del telefono): chi lo imposta riceve una riga per ogni evento della voce (04/12/2026: prima in modo Voce il registro restava vuoto)
inline void (*voiceLogHook)(const char* line) = nullptr;
static inline void vlog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static inline void vlog(const char* fmt, ...) {
  if (!voiceLogHook) return;
  char b[100]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
  voiceLogHook(b);
}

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
  const lcr::Inbox* inbox = nullptr;             // la casella della VoiceNode (per vedere il testo appena arrivato)
  bool protoText = false;                        // e' arrivato un testo del dialogo dei dati V3

  void txStarted() override { tx = true; txStartMs = millis(); haveLast = false; warn = ""; vlog("trasmissione iniziata (PTT)"); }
  void txEnded(bool limit) override {
    tx = false;
    vlog("trasmissione finita dopo %lu s%s", static_cast<unsigned long>((millis() - txStartMs) / 1000), limit ? " (limite di tempo)" : "");
    if (limit) { snprintf(limitBuf_, sizeof(limitBuf_), "LIMITE %d s", maxTurnS); setWarn(limitBuf_, 2000); }
    audio_.beep(1000, 50);                       // «roger»: fine della trasmissione
  }
  void pttDenied(lcr::DenyReason r) override {
    vlog("PTT negato (motivo %d)", static_cast<int>(r));
    switch (r) {
      case lcr::DenyReason::Receiving: setWarn("STAI RICEVENDO", 1500); break;
      case lcr::DenyReason::ChannelBusy: setWarn("CANALE OCCUPATO", 1500); break;
      case lcr::DenyReason::Transmitting: setWarn("TX IN CORSO", 1500); break;
      case lcr::DenyReason::NoCallsign: setWarn("IMPOSTA NOMINATIVO", 1500); break;
      case lcr::DenyReason::TextOnly: setWarn("SOLO TESTO", 1500); break;
      case lcr::DenyReason::NoDestination: setWarn("IMPOSTA DESTINAT.", 1500); break;
    }
  }
  void rxStarted() override { rx = true; rxCall[0] = 0; dist[0] = 0; viaNow = false; warn = ""; vlog("ricezione iniziata"); }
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
    vlog("ricezione finita da %s, frame persi %lu, recuperati %lu%s", lastCall, static_cast<unsigned long>(lost), static_cast<unsigned long>(recovered), viaNow ? ", via ripetitore" : "");
    Serial.printf("RX fine: %s, frame persi %lu, pacchetti recuperati %lu\n", lastCall, static_cast<unsigned long>(lost), static_cast<unsigned long>(recovered));
  }
  void beaconReceived(const char* c) override {
    haveLast = true; lastBeacon = true; lastVia = false; snprintf(lastCall, sizeof(lastCall), "%.12s", c); lastDist[0] = 0;
    vlog("beacon ricevuto da %s", c);
  }
  // un testo che comincia con "V3 " e' un dialogo dei dati V3 (data_request.h): lo gestisce l'Host, non e' un messaggio da leggere
  void messageReceived(bool isText, const char* c) override {
    if (isText && inbox && dr::isOurs(inbox->text())) { protoText = true; return; }
    vlog("%s ricevuto da %s", isText ? "testo" : "messaggio vocale", c);
    msgKind = isText ? 2 : 1; snprintf(msgCall, sizeof(msgCall), "%.12s", c); audio_.beep(900, 80); }
  void messageOpened(bool isText) override { msgOpen = true; (void)isText; }
  void messageClosed() override { msgKind = 0; msgOpen = false; }
  void setWarn(const char* w, uint32_t ms) { warn = w; warnUntilMs = millis() + ms; }

 private:
  AudioIo& audio_;
  v3::Position own_;
  char limitBuf_[24] = "";
};

// La radio della v2 con un orecchio: i pacchetti del modo 5 (risposte dei ripetitori ai comandi del Sysop) si copiano da parte e si mandano al telefono (E_SYSOP_RX), che li verifica con la chiave
// custodita dall'app. La VoiceNode della v2 li vede lo stesso (senza chiave li scarta). Tutto il resto passa uguale alla radio vera.
class TapRadio : public lcr::IRadio {
 public:
  explicit TapRadio(RadioLora& r) : r_(r) {}
  bool channelBusy() override { return r_.channelBusy(); }
  bool send(const uint8_t* d, size_t n) override { return r_.send(d, n); }
  void startReceive() override { r_.startReceive(); }
  bool setMeshcom(bool on) override { return r_.setMeshcom(on); }
  bool setParams(const lcr::Profile& p, uint32_t f) override { return r_.setParams(p, f); }
  bool setPower(int dbm) override { return r_.setPower(dbm); }
  bool fskBegin(float a, float b, float c, int d, int e) override { return r_.fskBegin(a, b, c, d, e); }
  bool fskSend(uint8_t p, uint16_t n) override { return r_.fskSend(p, n); }
  void fskEnd() override { r_.fskEnd(); }
  size_t receive(uint8_t* buf, size_t cap, int* rssi) override {
    const size_t n = r_.receive(buf, cap, rssi);
    if (n >= 6 && (buf[0] >> 4) == 2 && (buf[0] & 0x0F) == 5 && n <= sizeof(sysopBuf_)) {          // modo 5 (Sysop) della v2
      memcpy(sysopBuf_, buf, n); sysopLen_ = n; sysopRssi_ = static_cast<int8_t>(r_.lastRssi()); sysopSnr_ = static_cast<int8_t>(r_.lastSnr());
    }
    return n;
  }
  bool hasSnr() const override { return r_.hasSnr(); }
  float lastSnr() const override { return r_.lastSnr(); }
  // un pacchetto del Sysop in attesa di andare al telefono: lo si prende una volta sola
  size_t takeSysop(uint8_t* out, size_t cap, int8_t* rssi, int8_t* snr) {
    if (!sysopLen_ || sysopLen_ > cap) { sysopLen_ = 0; return 0; }
    const size_t n = sysopLen_; memcpy(out, sysopBuf_, n); *rssi = sysopRssi_; *snr = sysopSnr_; sysopLen_ = 0;
    return n;
  }
 private:
  RadioLora& r_;
  uint8_t sysopBuf_[64];
  size_t sysopLen_ = 0;
  int8_t sysopRssi_ = 0, sysopSnr_ = 0;
};

// Il «nodo» della voce con tutto il necessario; nessun oggetto grosso e' statico (la RAM statica del V3 e' al limite): tutto sullo heap.
class Host {
 public:
  // La voce chiede circa 167 KB di heap (misurati sulla T3: Codec2 41 KB, audio I2S 75 KB, VoiceNode 50 KB).
  // Se ne manca, la voce NON parte (e non lascia nulla allocato) e la scheda continua con i soli dati V3: prima la memoria finiva e il Bluetooth abortiva in un ciclo di riavvii.
  static constexpr uint32_t kNeedHeap = 170000;     // MISURATO sulla T3 (04/12/2026): Codec2 41 KB, audio 75 KB, VoiceNode 50 KB (sizeof, di cui 29 KB di RxStream), radio e notificatore: circa 167 KB
  uint32_t heapAtStart = 0;
  const char* failWhy = "";
  // Da chiamare DOPO il Bluetooth (che vuole blocchi grandi di memoria) e con il nominativo noto.
  bool begin(const char* call, int powerDbm, Preferences& prefs) {
    prefs_ = &prefs;
    heapAtStart = ESP.getFreeHeap();
    Serial.printf("[voce] heap libero %u byte (blocco massimo %u), la voce ne chiede circa %u\n", static_cast<unsigned>(heapAtStart), static_cast<unsigned>(ESP.getMaxAllocHeap()), static_cast<unsigned>(kNeedHeap));
    if (heapAtStart < kNeedHeap) { failWhy = "memoria insufficiente"; Serial.println("[voce] MEMORIA INSUFFICIENTE: la voce V2 non parte (solo dati V3)"); return false; }
    lcr::Settings& s = settings_;                      // direttamente nel membro (heap): una copia sullo stack costa circa 2 KB e il loopTask ne ha 8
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
    const lcr::Profile& prof = lcr::profileFor(settings_.profile);
    // Il VoiceNode (50 KB in un blocco solo) si riserva PER PRIMO: dopo Codec2 e audio l'heap e' frammentato e il blocco non si trova piu' (abort misurato sulla T3: 67 KB liberi ma nessun blocco da 50 KB).
    Serial.printf("[voce] dimensioni: VoiceNode %u, AudioIo %u, Codec2Adapter %u byte\n", static_cast<unsigned>(sizeof(lcr::VoiceNode)), static_cast<unsigned>(sizeof(AudioIo)), static_cast<unsigned>(sizeof(Codec2Adapter)));
    nodeMem_ = malloc(sizeof(lcr::VoiceNode));
    audioMem_ = malloc(sizeof(AudioIo));                // anche l'oggetto audio e' un blocco unico e grande: riservato subito, finche' c'e' il blocco massimo
    Serial.printf("[voce] blocchi riservati, heap libero %u byte, blocco massimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    if (!nodeMem_ || !audioMem_) {
      free(nodeMem_); free(audioMem_); nodeMem_ = audioMem_ = nullptr; Serial.println("ERRORE memoria per il nodo voce o per l'audio"); failWhy = "memoria insufficiente"; return false; }
    // ORDINE (misurato sulla T3, 04/12/2026): prima l'audio, poi Codec2. L'audio vuole 22 KB di buffer DMA in tanti pezzi e uno stack da 8 KB in un blocco solo; dopo Codec2 l'heap non ha piu' blocchi da 8 KB (massimo 6,6 KB) e il task del microfono non nasce.
    // Il blocco grande che serve a Codec2 si tiene fermo (codecHold) mentre parte l'audio e si libera subito prima di Codec2.
    void* codecHold = heap_caps_malloc(36000, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    Serial.printf("[voce] blocco per Codec2: %s\n", codecHold ? "riservato" : "NON trovato");
    audio_ = new (audioMem_) AudioIo();
    Serial.printf("[voce] heap libero prima dell'avvio audio: %u byte, blocco massimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    if (!audio_->begin()) {                                                  // l'audio non e' partito (nessun task avviato): si libera tutto
      Serial.printf("ERRORE audio I2S non parte (memoria? microfono e amplificatore collegati?), heap libero %u byte, blocco massimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
      {                                                                      // diagnosi: il driver I2S e' installato? E un blocco da 8 KB (stack del task del microfono) si trova?
        i2s_pin_config_t nop = {};
        nop.mck_io_num = nop.bck_io_num = nop.ws_io_num = nop.data_out_num = nop.data_in_num = I2S_PIN_NO_CHANGE;
        const esp_err_t st = i2s_set_pin(I2S_NUM_0, &nop);
        void* t = heap_caps_malloc(8704, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        Serial.printf("[voce] diagnosi audio: driver I2S %s (codice %d), blocco da 8704 byte %s, blocco massimo DMA %u\n", st == ESP_OK ? "INSTALLATO" : "NON installato", static_cast<int>(st), t ? "TROVATO" : "NON trovato", static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)));
        if (t) free(t);
      }
      i2s_driver_uninstall(I2S_NUM_0);
      failWhy = "audio I2S"; audio_->~AudioIo(); audio_ = nullptr; free(codecHold); free(audioMem_); free(nodeMem_); nodeMem_ = audioMem_ = nullptr; return false;
    }
    Serial.printf("[voce] heap libero dopo l'audio: %u byte, blocco massimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    free(codecHold); codecHold = nullptr;
    {                                                                         // 07/12/2026: Codec2 costa circa 41 kB (misurato) e dentro la sua libreria un'allocazione fallita e' un assert (aborto, e riavvii a ogni accensione: visto sulla T3 e sul T-Beam di IU5SEK).
      // La RAM a 8 bit davvero libera (ESP.getFreeHeap() conta anche memoria usabile solo a 32 bit) deve bastare per Codec2 e per le allocazioni che seguono; se no la voce non parte e restano i dati V3.
      const size_t free8 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      const size_t need = 41200 + sizeof(RadioLora) + sizeof(Notifier) + sizeof(TapRadio) + 4096;
      Serial.printf("[voce] RAM a 8 bit libera prima di Codec2: %u byte (blocco massimo %u), servono almeno %u\n", static_cast<unsigned>(free8), static_cast<unsigned>(big), static_cast<unsigned>(need));
      if (free8 < need) {
        Serial.println("[voce] MEMORIA INSUFFICIENTE per Codec2: la voce V2 non parte (solo dati V3)");
        failWhy = "memoria insufficiente"; free(nodeMem_); nodeMem_ = nullptr; return false;                 // il task del microfono gira gia': l'oggetto audio resta dov'e' (come per l'errore di Codec2)
      }
    }
    Serial.printf("[voce] blocco per Codec2 liberato: heap libero %u byte, blocco massimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    heap_caps_register_failed_alloc_callback([](size_t size, uint32_t caps, const char* fn) { ets_printf("[voce] ALLOCAZIONE FALLITA: %u byte, caps 0x%x, in %s\n", static_cast<unsigned>(size), static_cast<unsigned>(caps), fn ? fn : "?"); });   // diagnosi: Codec2 asserisce se un'allocazione fallisce
    codec_ = new Codec2Adapter();
    if (!codec_->begin(prof.codecMode)) {                                    // il task del microfono gira gia': l'oggetto audio resta dov'e' (niente delete), la voce non parte
      Serial.println("ERRORE Codec2 non parte"); failWhy = "Codec2"; delete codec_; codec_ = nullptr; free(nodeMem_); nodeMem_ = nullptr; return false;
    }
    Serial.printf("[voce] heap libero dopo Codec2: %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
    {                                                                         // 07/12/2026: controllo PRIMA delle ultime allocazioni (radio della voce, notificatore, tap): ESP.getFreeHeap() conta anche memoria che non si puo' usare per i dati
      // (solo a 32 bit); se la RAM vera non basta, la voce non parte e la scheda resta con i dati V3, invece di abortire e riavviarsi a ogni accensione («ALLOCAZIONE FALLITA», visto sulla T3).
      const size_t free8 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      const size_t need = sizeof(RadioLora) + sizeof(Notifier) + sizeof(TapRadio) + 4096;
      Serial.printf("[voce] RAM a 8 bit libera dopo Codec2: %u byte (blocco massimo %u), servono almeno %u\n", static_cast<unsigned>(free8), static_cast<unsigned>(big), static_cast<unsigned>(need));
      if (free8 < need || big < 2048) {
        Serial.println("[voce] MEMORIA INSUFFICIENTE per concludere l'avvio: la voce V2 non parte (solo dati V3)");
        failWhy = "memoria insufficiente"; delete codec_; codec_ = nullptr; free(nodeMem_); nodeMem_ = nullptr; return false;
      }
    }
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
    tap_ = new TapRadio(*vradio_);
    node_ = new (nodeMem_) lcr::VoiceNode(cfg, *tap_, *codec_, audio_->mic(), audio_->speaker(), *notifier_);
    notifier_->inbox = &node_->inbox();
    strncpy(call_, settings_.callsign, sizeof(call_) - 1);
    ok_ = true;
    Serial.printf("[voce] heap libero a voce pronta: %u byte (usati %u)\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(heapAtStart - ESP.getFreeHeap()));
    Serial.printf("[voce] V2 pronta: profilo %s, %.3f MHz, SF%d BW%.0f, %d dBm, shift %ld kHz, volume %d\n", prof.name, static_cast<double>(settings_.freqMhz()), prof.sf, static_cast<double>(prof.bwKhz),
                  settings_.powerDbm, static_cast<long>(settings_.shiftKhz), settings_.volume);
    return true;
  }
  bool ok() const { return ok_; }
  const char* failReason() const { return failWhy; }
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
    if (!pressed) { if (pttConsumed_) { pttConsumed_ = false; return true; } if (arb_.mode() == RadioArb::Mode::Voice) node_->pttReleased(ms); return true; }
    if (resp_.dialog()) { answerKey(true, now); pttConsumed_ = true; return true; }                 // PTT = SI alla richiesta di dati V3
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
    lastNow_ = now;
    const RadioArb::Mode before = arb_.mode();
    const RadioArb::Mode m = arb_.update(now, voiceBusy(), dataWanted, dataBusy, false);
    if (m != before) { if (m == RadioArb::Mode::Voice) toVoice(); else toData(); }
    audio_->loop(ms);
    if (m == RadioArb::Mode::Voice) node_->tick(ms);
    dialogs(ms, now);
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
  // ---- dialogo in voce prima dei dati V3 (data_request.h) ----
  bool dialogActive() const { return ok_ && resp_.dialog(); }
  // PTT (SI) o volume (NO) alla richiesta ricevuta
  void answerKey(bool yes, double now) {
    if (!resp_.answer(yes, now)) return;
    if (yes && resp_.wasCq()) { goKind_ = resp_.kind(); goFreq_ = resp_.size(); snprintf(goPeer_, sizeof(goPeer_), "%s", resp_.from()); }                         // CQ: nessuna risposta da mandare, si passa subito ai dati; con una richiesta si passa dopo che il SI e' andato in aria (dialogs)
    notifier_->setWarn(!yes ? "RIFIUTATO" : resp_.kind() == dr::kKindDirect ? "OK: PASSO ALLA DIRETTA" : resp_.kind() == dr::kKindVoiceV3 ? "OK: PASSO A VOCE V3" : "OK: PASSO AI DATI", 2500);
  }
  // Passaggio ai dati con riavvio (05/12/2026, due modi Voce/Dati): dopo il SI, mandato in aria o per il CQ, la scheda deve riavviarsi in modo Dati: main_mobile.cpp lo chiede qui, una volta sola.
  // Ritorna il tipo accettato (0-2 dati V3 = riavvio in modo Dati; 3 diretta standard = a caldo; 4 voce diretta V3) oppure -1.
  int takeGoKind() { const int g = goKind_; goKind_ = -1; return g; }
  const char* lastHeardCall() const { return notifier_ && notifier_->haveLast ? notifier_->lastCall : ""; }
  uint8_t askKind() const { return askKind_; }
  const char* goPeer() const { return goPeer_; }      // l'altra stazione dell'accordo (chi ha chiesto, o chi ha risposto SI)
  uint32_t goFreqKhz() const { return goFreq_; }      // frequenza accordata per la diretta standard (dopo takeGoKind o askPoll Go)
  // Chiede la diretta standard sulla MIA frequenza di diretta (VFREQD): chi accetta passa a quella.
  bool askDirect(const char* dest, double now) { return askForData(dest, dr::kKindDirect, settings_.directFreqKhz(), now); }
  // Il mittente, in modo Voce: chiede al destinatario con un testo V2 (dest "CQ" = avviso a tutti). Falso se la voce non c'e' o una richiesta e' gia' aperta.
  bool askForData(const char* dest, uint8_t kind, uint32_t size, double now) {
    if (!ok_ || asker_.state() != dr::Asker::St::Idle) return false;
    if (kind == dr::kKindVoiceV3 && !handoff::kVoiceV3Available) return false;        // la voce diretta V3 non c'e' ancora nel firmware
    asker_.begin(call_, std::strcmp(dest, "CQ") == 0 ? "" : dest, kind, size, now);
    return true;
  }
  enum class AskEnd : uint8_t { None, Go, Denied, NoAnswer };
  bool askOpen() const { return asker_.state() != dr::Asker::St::Idle; }
  // Da chiamare a ogni giro mentre una richiesta e' aperta: dice come e' finita (una volta sola).
  AskEnd askPoll(double now) {
    if (!ok_ || asker_.state() == dr::Asker::St::Idle) return AskEnd::None;
    const dr::Asker::St s = asker_.poll(now);
    if (s == dr::Asker::St::Go) { askKind_ = asker_.kind(); goFreq_ = asker_.size(); snprintf(goPeer_, sizeof(goPeer_), "%s", asker_.peer()); asker_.reset(); return AskEnd::Go; }
    if (s == dr::Asker::St::Denied) { asker_.reset(); notifier_->setWarn("RICHIESTA: NO", 3000); return AskEnd::Denied; }
    if (s == dr::Asker::St::NoAnswer) { asker_.reset(); notifier_->setWarn("NESSUNA RISPOSTA", 3000); return AskEnd::NoAnswer; }
    return AskEnd::None;
  }
  // Il mittente: l'invio dal telefono parte solo dopo il dialogo. Ritorna true se i dati possono partire; *abortWhy != 0: rinuncia (NO o nessuna risposta).
  // Con la radio gia' sui dati (invio precedente, o «Dati V3») non c'e' dialogo.
  bool gateSend(double now, bool sending, const char* dest, uint8_t kind, uint32_t size, int* abortWhy) {
    *abortWhy = 0;
    if (!ok_) return true;
    if (!sending) { if (asker_.state() != dr::Asker::St::Idle) asker_.reset(); return true; }
    if (asker_.state() == dr::Asker::St::Idle) {
      if (arb_.mode() == RadioArb::Mode::Data) asker_.goNow();
      else asker_.begin(call_, std::strcmp(dest, "CQ") == 0 ? "" : dest, kind, size, now);
    }
    const dr::Asker::St s = asker_.poll(now);
    if (s == dr::Asker::St::Go) return true;
    if (s == dr::Asker::St::Denied) { *abortWhy = 102; notifier_->setWarn("RICHIESTA: NO", 3000); }
    else if (s == dr::Asker::St::NoAnswer) { *abortWhy = 103; notifier_->setWarn("NESSUNA RISPOSTA", 3000); }
    return false;
  }
  // Sysop (dall'app): il telefono manda il pacchetto V2 del modo 5 gia' firmato; la scheda lo trasmette tale e quale (due copie, come la v2). Esiti per E_SYSOP: 1 accettato, 0 rifiutato (canale occupato,
  // si sta trasmettendo o ricevendo), 2 pacchetto non valido, 3 il nominativo del comando non e' quello della scheda.
  uint8_t sysopTx(const uint8_t* wire, size_t n, uint32_t ms) {
    if (!ok_) return 0xFE;
    lcr::Packet p;
    if (!lcr::decodePacket(wire, n, p) || p.mode != lcr::kModeSysop || p.payloadLen != lcr::kSysopCommandBytes || (p.payload[0] & lcr::kSysopReplyBit) || p.session == 0) return 2;
    if (strncmp(p.callsign, call_, lcr::kMaxCallsign) != 0) return 3;
    if (arb_.mode() != RadioArb::Mode::Voice) { notifier_->setWarn("DATI V3 IN CORSO", 1500); return 0; }
    return node_->sendSingle(p, ms) ? 1 : 0;
  }
  size_t takeSysopRx(uint8_t* out, size_t cap, int8_t* rssi, int8_t* snr) { return tap_ ? tap_->takeSysop(out, cap, rssi, snr) : 0; }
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
  // freqKhz != 0 (diretta accordata in voce): si usa quella frequenza, senza salvarla (la VFREQD salvata resta); tornando a Standard si rimette la VFREQD salvata.
  bool setDirectStandard(bool on, uint32_t freqKhz = 0) {
    if (!ok_) return false;
    if (on && freqKhz) settings_.freqDirKhz = freqKhz;
    else if (!on) settings_.freqDirKhz = prefs_->getUInt("vfreqd", settings_.freqKhz);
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
    if (resp_.dialog()) {                                               // dialogo in voce: mi chiedono (PTT = SI, volume = NO) oppure un CQ
      in.voxDlg = resp_.state() == dr::Responder::St::AskedCq ? 3 : 2; in.voxDlgKind = resp_.kind() == dr::kKindDirect ? 1 : resp_.kind() == dr::kKindVoiceV3 ? 2 : 0;
      snprintf(in.voxDlgPeer, sizeof(in.voxDlgPeer), "%s", resp_.from()); snprintf(in.voxDlgWhat, sizeof(in.voxDlgWhat), "%s", resp_.what()); in.voxDlgSecs = resp_.secsLeft(lastNow_);
    } else if (asker_.state() == dr::Asker::St::Wait || asker_.state() == dr::Asker::St::Ask) {      // chiedo io (o avviso il CQ)
      in.voxDlg = asker_.cq() ? 4 : 1; in.voxDlgKind = asker_.kind() == dr::kKindDirect ? 1 : asker_.kind() == dr::kKindVoiceV3 ? 2 : 0;
      snprintf(in.voxDlgPeer, sizeof(in.voxDlgPeer), "%s", asker_.peer()); snprintf(in.voxDlgWhat, sizeof(in.voxDlgWhat), "%s", asker_.what());
      in.voxDlgSecs = asker_.state() == dr::Asker::St::Wait ? asker_.secsLeft(lastNow_) : static_cast<int>(dr::kAskWaitS);
    }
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
  // un testo del dialogo arrivato; le risposte e le richieste da mandare; i tempi
  void dialogs(uint32_t ms, double now) {
    if (notifier_->protoText && !voiceBusy()) {
      notifier_->protoText = false;
      dr::Msg m;
      if (dr::parse(node_->inbox().text(), &m)) {
        if (m.type == dr::Type::Reply) asker_.onReply(m);
        else if (resp_.onMsg(m, call_, now)) {
          if (resp_.kind() == dr::kKindVoiceV3 && !handoff::kVoiceV3Available) { resp_.answer(false, now); Serial.printf("[voce] %s chiede la voce diretta V3: non disponibile, rispondo NO\n", m.from); }
          else { audio_->beep(700, 80); audio_->pause(60); audio_->beep(900, 120); Serial.printf("[dati] %s chiede %s (PTT = SI, volume = NO)\n", m.from, resp_.what()); }
        }
      }
      clearInbox(ms);                                                   // il testo del dialogo non resta in casella
    }
    resp_.poll(now);
    if (arb_.mode() != RadioArb::Mode::Voice || voiceBusy()) return;
    if (const char* t = resp_.textToSend()) {
      if (node_->sendText(t, ms)) { const bool yes = resp_.answeredYes(); resp_.textSent(); if (yes) { goKind_ = resp_.kind(); goFreq_ = resp_.size(); snprintf(goPeer_, sizeof(goPeer_), "%s", resp_.from()); } Serial.printf("[dati] risposta %s mandata\n", yes ? "SI" : "NO"); }
    } else if (const char* q = asker_.textToSend()) {
      if (node_->sendText(q, ms)) { asker_.textSent(now); Serial.printf("[dati] richiesta mandata: %s\n", q); }
    }
  }
  // Svuota la casella dei messaggi con l'interfaccia pubblica della v2: un clic apre il testo, la pressione seguente lo chiude e lo cancella (nessuna modifica alla v2)
  void clearInbox(uint32_t ms) {
    if (!node_->inbox().has()) return;
    node_->pttPressed(ms); node_->pttReleased(ms + 20); node_->pttPressed(ms + 40); node_->pttReleased(ms + 60);
    notifier_->msgKind = 0; notifier_->msgOpen = false;
  }
  // voce -> dati: la radio del V3 si riconfigura sul gradino in uso (il chip riparte con i parametri V3): lo fa la funzione data da main_mobile.cpp
  void toData() { if (toDataHook) toDataHook(); }
  void toVoice() { if (vradio_) vradio_->fskEnd(); }       // fskEnd() della v2 rifa' l'inizializzazione LoRa della voce (reset del chip, parametri del profilo, ascolto)

  bool ok_ = false, direct_ = false, pttConsumed_ = false;
  int goKind_ = -1;
  uint32_t goFreq_ = 0;
  char goPeer_[13] = "";
  uint8_t askKind_ = 0;
  char call_[13] = "";
  double lastNow_ = 0;
  dr::Asker asker_;
  dr::Responder resp_;
  Preferences* prefs_ = nullptr;
  lcr::Settings settings_;
  Codec2Adapter* codec_ = nullptr;
  AudioIo* audio_ = nullptr;
  RadioLora* vradio_ = nullptr;
  Notifier* notifier_ = nullptr;
  TapRadio* tap_ = nullptr;
  lcr::VoiceNode* node_ = nullptr;
  void* nodeMem_ = nullptr;
  void* audioMem_ = nullptr;
  RadioArb arb_;
};

}  // namespace vv2
}  // namespace v3

#endif  // VL3_VOICE_V2
