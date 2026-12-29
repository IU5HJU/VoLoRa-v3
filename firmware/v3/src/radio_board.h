// Driver radio per la scheda (RadioLib): implementa v3::img::Radio per il mezzo (medium.h). SX1278 sulla T3, SX1262 sul T-Beam e sulla Heltec WiFi LoRa 32 V3. STUDIO: mai eseguito su una scheda.
// Ogni gradino (docs/protocollo-immagini.md, punto 3) e' un modo LoRa (banda, SF, CR 4/5) o FSK (bit rate, deviazione, filtro di ricezione); cambiare gradino riconfigura la radio e la
// rimette in ascolto. Non supportato: R3 (LoRa 500/SF6) sull'SX1278, che vuole l'intestazione implicita (lunghezza fissa): il firmware non lo annuncia.
#pragma once
#include <Arduino.h>
#include <RadioLib.h>

#include "board.h"
#include "boost.h"
#include "freq.h"
#include "medium.h"

#if defined(RADIO_SX1262)
#define VL3_CHIP "SX1262"
constexpr bool kBoardSx1262 = true;
static SX1262 vl3Radio = new Module(pins::kRadioCs, pins::kRadioDio1, pins::kRadioRst, pins::kRadioBusy);
#else
#define VL3_CHIP "SX1278"
constexpr bool kBoardSx1262 = false;
static SX1278 vl3Radio = new Module(pins::kRadioCs, pins::kRadioDio0, pins::kRadioRst, pins::kRadioDio1);
#endif

namespace v3 {
namespace img {

constexpr float kFreqMhz = 433.475f;     // valore di partenza del canale di incontro (docs/band-plan.md): si cambia con setFrequencyKhz (freq.h), liberamente nel campo del chip
constexpr int kPowerDbm = boost::kNormalDbm;   // +17 dBm: massimo in continuo dell'SX1278 (docs/confronto-datasheet.md); con BOOST +20 dBm (boost.h)
constexpr uint8_t kSyncWord = 0x5D;      // diverso da quello della v2

// Preambolo FSK in bit (RadioLib lo converte in byte: 16 bit = 2 byte). Con 16 bit il preambolo era lungo esattamente quanto il rivelatore di preambolo dell'SX1278 (2 byte, zero margine) e
// piu' corto di quanto il datasheet consiglia per l'assestamento di AGC e recupero del clock: a segnale fortissimo si perdevano 1-3 PROBE su 8, di piu' ai gradini piu' veloci (04/12/2026).
// 48 bit = 6 byte: 4 byte in piu' per frame (circa +0,2 ms a 150 kbit/s).
constexpr uint16_t kFskPreambleBits = 48;
static volatile bool vl3Irq = false;
static volatile uint32_t vl3IrqCount = 0;                 // interrupt della radio dall'avvio: se non cresce mentre l'altra scheda trasmette, il ricevitore e' sordo (STATO)
static void IRAM_ATTR vl3OnIrq() { vl3Irq = true; vl3IrqCount = vl3IrqCount + 1; }

class BoardRadio : public Radio {
 public:
  bool begin() { return setRungImpl(kRendezvous); }
  // Frequenza del canale (kHz): solo il campo di sintonia del chip e' controllato. Riconfigura il gradino attuale. false (e niente cambia) se fuori campo o se la radio non risponde.
  bool setFrequencyKhz(double khz) {
    if (!inTuning(kBoardSx1262, khz)) return false;
    const double old = freqKhz_;
    freqKhz_ = khz;
    ok_ = setRungImpl(rung_);
    if (!ok_) { freqKhz_ = old; ok_ = setRungImpl(rung_); return false; }
    return true;
  }
  double frequencyKhz() const { return freqKhz_; }
  uint32_t lastSwitchUs() const { return lastSwitchUs_; }       // durata dell'ultima riconfigurazione del modem (22/12/2026)
  void setRung(int r) override { rung_ = r; if (v2_) return; ok_ = setRungImpl(r); }      // in modo V2 il gradino si ricorda ma la radio non si tocca (setV3() lo applica)
  bool transmit(const uint8_t* f, size_t n) override {
    if (!ok_) return false;
    const int st = vl3Radio.startTransmit(f, n);
    if (st != RADIOLIB_ERR_NONE) { Serial.printf("[radio] startTransmit errore %d\n", st); return false; }
    txBusy_ = true;
    if (boost_.txStarted(millis(), static_cast<uint32_t>(frameAirtimeS(rung_, static_cast<int>(n)) * 1e6)))
      Serial.printf("ATTENZIONE BOOST: ciclo di lavoro %.1f%% su %d s, oltre %.0f%% (rischio calore e danno alla radio). BOOST OFF per tornare a +%d dBm\n", boost_.duty(millis()), boost::DutyGuard::kBuckets, boost::kDutyMaxPct, boost_.base());
    return true;
  }
  // ----- BOOST (+20 dBm, estrema, docs/boost.md): sempre spento all'avvio, non si salva, non si spegne da solo -----
  const boost::State& boostState() const { return boost_; }
  // POWER <dBm>: potenza normale (da 2 a 17 dBm sull'SX1278, da -9 a 17 sull'SX1262). Per le prove con attenuatori: abbassa la potenza finche' il ricevitore non satura.
  // Il BOOST e l'IOF MODE restano a +20 e +22 dBm (a parte): con un livello estremo attivo POWER cambia la potenza di base ma non quella in uso. Ritorna false se la riga non e' POWER.
  bool powerCommand(const char* line) {
    int dbm = 0;
    const boost::PowerCmd c = boost::parsePower(line, &dbm);
    if (c == boost::PowerCmd::NotPower) return false;
    if (c == boost::PowerCmd::Invalid) { Serial.println("ERR POWER <dBm intero>, per esempio POWER 5"); return true; }
    if (c == boost::PowerCmd::Set) {
      if (!boost_.setBase(dbm)) { Serial.printf("ERR POWER da %d a %d dBm per questa radio (oltre +%d serve BOOST)\n", boost_.minDbm(), boost::kNormalDbm, boost::kNormalDbm); return true; }
      applyPower();
      onBasePower(dbm);
    }
    Serial.printf("potenza normale %d dBm%s, in uso %d dBm (%s)\n", boost_.base(), boost_.base() == boost::kNormalDbm ? " (di partenza)" : "", boost_.power(), boost_.iofOn() ? "IOF MODE" : boost_.boostOn() ? "BOOST" : "normale");
    return true;
  }
  int basePowerDbm() const { return boost_.base(); }
  bool setBasePowerDbm(int dbm) { if (!boost_.setBase(dbm)) return false; applyPower(); return true; }
  void (*onBasePower)(int) = [](int) {};            // chiamata quando POWER cambia la potenza (la scheda mobile la salva)

  // Un comando seriale "BOOST ..." o "IOF ...". Ritorna false se la riga non e' uno dei due.
  bool boostCommand(const char* line) {
    const boost::Cmd c = boost::parse(line), ci = boost::parseIof(line);
    if (c == boost::Cmd::Invalid && ci == boost::Cmd::Invalid) {
      if (!strncasecmp(line, "BOOST", 5)) { Serial.println("ERR BOOST ON RISCHIO | BOOST OFF | BOOST STATUS"); return true; }
      if (!strncasecmp(line, "IOF", 3)) { Serial.println("ERR IOF ON RISCHIO | IOF OFF | IOF STATUS (solo SX1262)"); return true; }
      return false;
    }
    if (c == boost::Cmd::NeedsAck) { Serial.println(boost::kWarning); Serial.println("ERR BOOST non attivato: scrivi BOOST ON RISCHIO"); return true; }
    if (c == boost::Cmd::On) { boost_.enable(); applyPower(); Serial.println(boost::kWarning); Serial.printf("BOOST ATTIVO (RISCHIO): +%d dBm\n", boost_.power()); return true; }
    if (ci == boost::Cmd::NeedsAck) {
      Serial.println(boost::kIofWarning);
      Serial.println(kBoardSx1262 ? "ERR IOF MODE non attivato: scrivi IOF ON RISCHIO" : "ERR IOF MODE esiste solo sull'SX1262: questa scheda ha l'SX1278 (massimo +20 dBm con BOOST)");
      return true;
    }
    if (ci == boost::Cmd::On) {
      if (!boost_.enableIof()) { Serial.println("ERR IOF MODE esiste solo sull'SX1262: questa scheda ha l'SX1278 (massimo +20 dBm con BOOST)"); return true; }
      applyPower(); Serial.println(boost::kIofWarning); Serial.printf("IOF MODE ATTIVO (RISCHIO): +%d dBm\n", boost_.power()); return true;
    }
    if (c == boost::Cmd::Off || ci == boost::Cmd::Off) { boost_.disable(); applyPower(); Serial.printf("potenza normale: %d dBm\n", boost_.power()); return true; }
    Serial.printf("%s, potenza %d dBm, ciclo di lavoro %.2f%% su %d s\n", boost_.iofOn() ? "IOF MODE ATTIVO (RISCHIO)" : boost_.boostOn() ? "BOOST ATTIVO (RISCHIO)" : "potenza normale", boost_.power(), boost_.duty(millis()), boost::DutyGuard::kBuckets);
    return true;
  }
  double random() override { return esp_random() / 4294967296.0; }
  int rung() const { return rung_; }
  // da chiamare spesso nel loop: gestisce l'interrupt della radio (fine trasmissione o pacchetto ricevuto)
  void service(Station& st, double now) {
    if (v2_ || !vl3Irq) return;                                     // in modo V2 se ne occupa serviceV2()
    vl3Irq = false;
    if (txBusy_) {
      txBusy_ = false;
      vl3Radio.finishTransmit();
      vl3Radio.startReceive();
      st.onTxDone(now);
      return;
    }
    const size_t n = vl3Radio.getPacketLength();
    uint8_t buf[256];
    if (n == 0 || n > sizeof(buf)) { vl3Radio.startReceive(); return; }
    const int s = vl3Radio.readData(buf, n);
    double rssi;
#if defined(RADIO_SX1262)
    rssi = vl3Radio.getRSSI();                                       // SX1262: RSSI del pacchetto dal chip, giusto sia in LoRa sia in FSK
#else
    // SX1278 (04/12/2026). In FSK il chip non ha un RSSI "del pacchetto": c'e' solo quello istantaneo. RadioLib, di base, per leggerlo rimette la radio in ascolto, legge e la
    // porta in standby: la radio resta sorda per qualche ms (si perde il frame dopo, in una raffica di PROBE a 150 kbit/s dura 3 ms) e il valore e' quello del fondo di rumore, a
    // pacchetto gia' finito (nei registri si leggevano da -45 a -100 dBm per lo stesso collegamento). Qui: in FSK si legge il registro com'e', senza toccare il modo, e come livello
    // si usa l'ultimo letto su un frame LoRa (il collegamento e' lo stesso: HELLO e STATUS ai gradini LoRa lo rinnovano); senza un LoRa recente si pone il minimo possibile.
    if (kRungs[rung_].lora) {
      rssi = vl3Radio.getRSSI();
      loraLevel_ = rssi; loraLevelAt_ = now; haveLoraLevel_ = true;
    } else {
      rssi = vl3Radio.getRSSI(true, true);
      const double floorDbm = noiseFloorDbm(rung_) + 12.0;           // un pacchetto con il CRC giusto ha almeno 12 dB di SNR sul fondo (sensibilita' FSK dello studio)
      if (haveLoraLevel_ && now - loraLevelAt_ < 180.0) rssi = loraLevel_;
      else if (rssi < floorDbm) rssi = floorDbm;
    }
#endif
    const double snr = kRungs[rung_].lora ? vl3Radio.getSNR() : rssi - noiseFloorDbm(rung_);
    vl3Radio.startReceive();
    if (s == RADIOLIB_ERR_NONE) st.onRx(buf, n, rssi, snr, now);
    else rxErrors_++;
  }
  // ----- Modo VOCE V2 del NODO (07/12/2026): la stessa radio, con i parametri della voce Standard della v2, per sentire e mandare i testi V2 (node_v2text.h) -----
  // Cambia solo la modulazione LoRa (banda, SF, CR, sync word, preambolo, intestazione esplicita, CRC); la frequenza e' quella del canale. setV3() riporta la radio sull'ultimo gradino dei dati.
  bool setV2(float bwKhz, uint8_t sf, uint8_t cr, uint16_t preamble, uint8_t sync) {
    v2_ = true;
    int st;
#if defined(RADIO_SX1262)
    st = vl3Radio.begin(freqMhz(), bwKhz, sf, cr, sync, boost_.power(), preamble, MISURA_TCXO_V);
#else
    st = vl3Radio.begin(freqMhz(), bwKhz, sf, cr, sync, boost_.power(), preamble);
#endif
    if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setCRC(true);
    if (st == RADIOLIB_ERR_NONE) st = vl3Radio.explicitHeader();
#if defined(RADIO_SX1262) && defined(VL3_DIO2_RF_SWITCH)
    if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setDio2AsRfSwitch(true);
#endif
    if (st != RADIOLIB_ERR_NONE) { Serial.printf("[radio] configurazione V2 errore %d\n", st); ok_ = false; return false; }
    limitCurrent();
    vl3Radio.setPacketSentAction(vl3OnIrq);
    vl3Radio.setPacketReceivedAction(vl3OnIrq);
    txBusy_ = false; vl3Irq = false;
    ok_ = vl3Radio.startReceive() == RADIOLIB_ERR_NONE;
    return ok_;
  }
  bool setV3() { v2_ = false; ok_ = setRungImpl(rung_); return ok_; }
  bool inV2() const { return v2_; }
  // CAD come la v2 (radio_lora.cpp, channelBusy): un pacchetto appena arrivato o un preambolo in corso = canale occupato. Lascia la radio in ascolto.
  bool channelBusyV2() {
    if (vl3Irq) return true;
    const int r = vl3Radio.scanChannel();
    const bool busy = (r == RADIOLIB_PREAMBLE_DETECTED) || (r == RADIOLIB_LORA_DETECTED);
    vl3Radio.startReceive();
    vl3Irq = false;                  // la fine del CAD fa scattare lo STESSO interrupt (DIO0) dei pacchetti: non e' un pacchetto. La v2 lo azzera in startReceive (radio_lora.cpp: rxFlag_ = false); qui restava alzato e
                                     // chiudeva subito la trasmissione che seguiva il CAD (nodo: ripetizione, flussi da Internet, identificativo, START piccolo della mobile)
    return busy;
  }
  // Giro in modo V2: fine trasmissione o frame ricevuto (rssi e snr del pacchetto). I due puntatori sono funzioni del guscio.
  void serviceV2(void (*onRx)(const uint8_t*, size_t, double, double), void (*onTxDone)()) {
    if (!vl3Irq) return;
    vl3Irq = false;
    if (txBusy_) { txBusy_ = false; vl3Radio.finishTransmit(); vl3Radio.startReceive(); onTxDone(); return; }
    const size_t n = vl3Radio.getPacketLength();
    uint8_t buf[256];
    if (n == 0 || n > sizeof(buf)) { vl3Radio.startReceive(); return; }
    const int s = vl3Radio.readData(buf, n);
    const double rssi = vl3Radio.getRSSI(), snr = vl3Radio.getSNR();
    vl3Radio.startReceive();
    if (s == RADIOLIB_ERR_NONE) onRx(buf, n, rssi, snr); else rxErrors_++;
  }
  // ----- Banco di prova della radio, senza protocollo (FSKRX / FSKTX, 04/12/2026) -----
  bool benchSetRung(int r) { rung_ = r; ok_ = setRungImpl(r); return ok_; }
  // un frame ricevuto, se c'e' (a polling); ritorna i byte, 0 se niente
  size_t benchPoll(uint8_t* buf, size_t cap) {
    if (!vl3Irq) return 0;
    vl3Irq = false;
    const size_t n = vl3Radio.getPacketLength();
    if (n == 0 || n > cap) { vl3Radio.startReceive(); return 0; }
    const int s = vl3Radio.readData(buf, n);
    vl3Radio.startReceive();
    return s == RADIOLIB_ERR_NONE ? n : 0;
  }
  // come benchPoll, con RSSI e SNR del pacchetto (gradini LoRa: voce diretta V3, 05/12/2026)
  size_t benchPollRx(uint8_t* buf, size_t cap, double* rssi, double* snr) {
    if (!vl3Irq) return 0;
    vl3Irq = false;
    const size_t n = vl3Radio.getPacketLength();
    if (n == 0 || n > cap) { vl3Radio.startReceive(); return 0; }
    const int s = vl3Radio.readData(buf, n);
    *rssi = vl3Radio.getRSSI();
    *snr = vl3Radio.getSNR();
    vl3Radio.startReceive();
    if (s != RADIOLIB_ERR_NONE) { rxErrors_++; return 0; }
    // Una rilettura dello stesso frame subito dopo una nostra trasmissione e' spuria (prima prova su scheda, 09/12/2026: il nodo contava un «doppio» per ogni pacchetto ripetuto):
    // un interrupt in piu' al ritorno in ricezione fa rileggere dal registro il pacchetto vecchio. Un vero doppione identico (stessi byte, compreso il bit RELAYED) non esiste.
    if (txSinceRx_ && n == lastRxLen_ && memcmp(buf, lastRx_, n) == 0) { txSinceRx_ = false; spuriousRx_++; return 0; }
    txSinceRx_ = false;
    if (n <= sizeof(lastRx_)) { memcpy(lastRx_, buf, n); lastRxLen_ = n; }
    return n;
  }
  uint32_t spuriousRx() const { return spuriousRx_; }
  // La trasmissione si puo' spezzare in tre tempi (benchSendBegin, benchSendDone, benchSendEnd) per fare altro mentre la radio e' in aria (i bip della sveglia, 16/12/2026); benchSend le fa di seguito e blocca.
  bool benchSendBegin(const uint8_t* f, size_t n) {
    if (vl3Irq) { txStale_++; vl3Irq = false; }                        // un segnale gia' alzato prima di partire non e' la fine di QUESTA trasmissione (la chiuderebbe subito): si azzera e si conta
    if (!transmit(f, n)) { txFail_++; if (txFail_ <= 3) Serial.printf("[radio] TRASMISSIONE NON PARTITA (%u byte): %s\n", static_cast<unsigned>(n), ok_ ? "startTransmit ha dato errore" : "radio non configurata (ok_ falso): ricezione forse viva, trasmissione no"); return false; }
    sendT0_ = millis();
    return true;
  }
  bool benchSendDone() const { return vl3Irq || millis() - sendT0_ >= 3000; }
  void benchSendEnd() {
    const uint32_t took = millis() - sendT0_;
    if (took >= 3000) txTimeout_++;                                    // la fine trasmissione non e' mai arrivata (radio ferma o interrupt perso)
    if (took > txMaxMs_) txMaxMs_ = took;
    vl3Irq = false; txBusy_ = false;
    vl3Radio.finishTransmit(); vl3Radio.startReceive();
    vl3Irq = false; txSinceRx_ = true;                      // un interrupt spurio al ritorno in ricezione non deve far rileggere il registro
  }
  bool benchSend(const uint8_t* f, size_t n) {
    if (!benchSendBegin(f, n)) return false;
    while (!benchSendDone()) delay(0);
    benchSendEnd();
    return true;
  }
  uint32_t rxErrors() const { return rxErrors_; }
  uint32_t txStale() const { return txStale_; }                // trasmissioni partite con il segnale di fine gia' alzato (chiuse subito)
  uint32_t txTimeouts() const { return txTimeout_; }           // trasmissioni la cui fine non e' mai arrivata (3 s)
  uint32_t txMaxMs() const { return txMaxMs_; }                // durata massima in aria misurata dall'interrupt (ms)
  uint32_t txFailures() const { return txFail_; }              // trasmissioni che non sono partite (benchSend): se cresce, il nodo conta pacchetti «trasmessi» che non sono mai usciti
  uint32_t txFail_ = 0, txStale_ = 0, txTimeout_ = 0, txMaxMs_ = 0, sendT0_ = 0;
  bool txSinceRx_ = false;
  uint8_t lastRx_[256]; size_t lastRxLen_ = 0; uint32_t spuriousRx_ = 0;
#if !defined(RADIO_SX1262)
  // Prove sul banco (04/12/2026): AGC/AFC dell'FSK. trigger: 0 nessuno, 1 interrupt RSSI (come RadioLib), 6 preambolo (di base), 7 tutti e due. Si riapplica il gradino attuale.
  bool setFskAgc(int trigger, bool afc) {
    if (trigger != 0 && trigger != 1 && trigger != 6 && trigger != 7) return false;
    fskTrig_ = static_cast<uint8_t>(trigger); fskAfc_ = afc;
    ok_ = setRungImpl(rung_);
    return ok_;
  }
  bool setFskTune(float bwKhz, int shape, int preBits) {
    if (bwKhz < 0 || bwKhz > 250 || (shape != 0 && shape != 3 && shape != 5 && shape != 10) || preBits < 0 || preBits > 512) return false;
    fskBwOverride_ = bwKhz; fskShape_ = shape; fskPreOverride_ = preBits;
    ok_ = setRungImpl(rung_);
    return ok_;
  }
  float fskBwNow() const { return fskBwOverride_; }
  int fskShapeNow() const { return fskShape_; }
  int fskPreNow() const { return fskPreOverride_ > 0 ? fskPreOverride_ : kFskPreambleBits; }
  int fskTrigger() const { return fskTrig_; }
  bool fskAfc() const { return fskAfc_; }
#endif
  uint32_t irqCount() const { return vl3IrqCount; }

 private:
  // potenza e limite di corrente (a +20 dBm servono circa 120 mA: il limite di base della radio e' piu' basso)
  void limitCurrent() { if (boost_.on()) vl3Radio.setCurrentLimit(boost::kOcpMa); }
  void applyPower() {
    if (!ok_) return;
    const int st = vl3Radio.setOutputPower(boost_.power());
    if (st != RADIOLIB_ERR_NONE) Serial.printf("[radio] potenza %d dBm errore %d\n", boost_.power(), st);
    limitCurrent();
  }
  // il filtro di ricezione FSK: il primo valore permesso dal chip che contiene la banda del segnale piu' l'errore di due quarzi da 10 ppm
  float fskRxBw(bool sx1262, double br, double dev) const {
    if (fskBwOverride_ > 0) { static const float tb[] = {2.6f, 3.1f, 3.9f, 5.2f, 6.3f, 7.8f, 10.4f, 12.5f, 15.6f, 20.8f, 25.0f, 31.3f, 41.7f, 50.0f, 62.5f, 83.3f, 100.0f, 125.0f, 166.7f, 200.0f, 250.0f};
      for (int i = 0; i < 21; i++) if (tb[i] >= fskBwOverride_ - 0.01f) return tb[i];
      return 250.0f; }                                              // prova sul banco: filtro scelto a mano (FSKTUNE)
    static const float ssb[] = {2.6f, 3.1f, 3.9f, 5.2f, 6.3f, 7.8f, 10.4f, 12.5f, 15.6f, 20.8f, 25.0f, 31.3f, 41.7f, 50.0f, 62.5f, 83.3f, 100.0f, 125.0f, 166.7f, 200.0f, 250.0f};      // SX1278: banda laterale singola
    static const float dsb[] = {4.8f, 5.8f, 7.3f, 9.7f, 11.7f, 14.6f, 19.5f, 23.4f, 29.3f, 39.0f, 46.9f, 58.6f, 78.2f, 93.8f, 117.3f, 156.2f, 187.2f, 234.3f, 312.0f, 373.6f, 467.0f};    // SX1262: doppia banda
    const double need = br + 2 * dev + 2 * (2 * 10e-6 * freqKhz_);
    const float* t = sx1262 ? dsb : ssb;
    const double want = sx1262 ? need : need / 2;
    for (int i = 0; i < 21; i++) if (t[i] >= want) return t[i];
    return t[20];
  }
  // Durata dell'ULTIMA riconfigurazione del modem (begin + CRC + ... + startReceive, bloccante), in microsecondi: la stampa il log [gradino] (22/12/2026, misura chiesta dall'autore).
  bool setRungImpl(int rung) {
    const uint32_t t0us = micros();
    const bool ok = setRungImpl2(rung);
    lastSwitchUs_ = micros() - t0us;
    return ok;
  }
  uint32_t lastSwitchUs_ = 0;
  bool setRungImpl2(int rung) {
    const Rung& r = kRungs[rung];
    int st;
    if (r.lora) {
#if defined(RADIO_SX1262)
      st = vl3Radio.begin(freqMhz(), static_cast<float>(r.a), static_cast<uint8_t>(r.b), 5, kSyncWord, boost_.power(), 8, MISURA_TCXO_V);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setCRC(true);
#if defined(VL3_DIO2_RF_SWITCH)
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setDio2AsRfSwitch(true);
#endif
#else
      if (r.b == 6) { Serial.println("[radio] R3 (SF6) non supportato sull'SX1278: serve l'intestazione implicita"); return false; }
      st = vl3Radio.begin(freqMhz(), static_cast<float>(r.a), static_cast<uint8_t>(r.b), 5, kSyncWord, boost_.power(), 8);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setCRC(true);
#endif
    } else {
#if defined(RADIO_SX1262)
      st = vl3Radio.beginFSK(freqMhz(), static_cast<float>(r.a), static_cast<float>(r.b), fskRxBw(true, r.a, r.b), boost_.power(), kFskPreambleBits, MISURA_TCXO_V);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.variablePacketLengthMode(255);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setCRC(2);
#if defined(VL3_DIO2_RF_SWITCH)
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setDio2AsRfSwitch(true);
#endif
#else
      st = vl3Radio.beginFSK(freqMhz(), static_cast<float>(r.a), static_cast<float>(r.b), fskRxBw(false, r.a, r.b), boost_.power(), fskPreOverride_ > 0 ? static_cast<uint16_t>(fskPreOverride_) : kFskPreambleBits, false);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.variablePacketLengthMode(64);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setCRC(true);
      // AGC e AFC: RadioLib li fa partire con l'«interrupt RSSI» e la soglia RSSI di base (-127 dBm): scattano sul rumore all'inizio dell'ascolto, il guadagno dell'LNA resta al massimo e un
      // segnale forte (schede vicine: da -20 a -50 dBm) lo satura. Con il rivelatore di preambolo la misura parte quando il segnale c'e' (impostazione consigliata dal datasheet per il pacchetto FSK).
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setAFCAGCTrigger(fskTrig_);
      if (st == RADIOLIB_ERR_NONE) st = vl3Radio.setAFC(fskAfc_);
      if (st == RADIOLIB_ERR_NONE && fskShape_ > 0) st = vl3Radio.setDataShaping(fskShape_ == 3 ? RADIOLIB_SHAPING_0_3 : fskShape_ == 5 ? RADIOLIB_SHAPING_0_5 : RADIOLIB_SHAPING_1_0);   // prova sul banco (FSKTUNE)
#endif
    }
    if (st != RADIOLIB_ERR_NONE) { Serial.printf("[radio] configurazione R%d errore %d\n", rung, st); return false; }
    limitCurrent();
    vl3Radio.setPacketSentAction(vl3OnIrq);
    vl3Radio.setPacketReceivedAction(vl3OnIrq);
    txBusy_ = false;
    vl3Irq = false;
    const int sr = vl3Radio.startReceive();
    if (sr != RADIOLIB_ERR_NONE) Serial.printf("[radio] startReceive errore %d dopo il cambio a R%d: la radio non trasmette finche' non si riconfigura\n", sr, rung);
    return sr == RADIOLIB_ERR_NONE;
  }
  float freqMhz() const { return static_cast<float>(freqKhz_ / 1000.0); }
  double freqKhz_ = kFreqMhz * 1000.0;
  int rung_ = kRendezvous;
  bool ok_ = false, txBusy_ = false, v2_ = false;
  uint32_t rxErrors_ = 0;
#if !defined(RADIO_SX1262)
  uint8_t fskTrig_ = RADIOLIB_SX127X_RX_TRIGGER_PREAMBLE_DETECT;   // SX1278: evento che fa partire AGC e AFC in FSK (FSKAGC)
  bool fskAfc_ = true;                                              // SX1278: correzione automatica dell'errore di frequenza in FSK (FSKAGC)
#endif
  float fskBwOverride_ = 0; int fskShape_ = 0, fskPreOverride_ = 0;   // prove sul banco (FSKTUNE, solo SX1278; il filtro lo legge fskRxBw() di tutti i chip): filtro di ricezione (0 = automatico), filtro gaussiano, preambolo in bit (0 = di base)
  double loraLevel_ = 0, loraLevelAt_ = 0; bool haveLoraLevel_ = false;     // ultimo livello letto su un frame LoRa (SX1278: serve ai frame FSK)
  boost::State boost_{kBoardSx1262};
};

}  // namespace img
}  // namespace v3
