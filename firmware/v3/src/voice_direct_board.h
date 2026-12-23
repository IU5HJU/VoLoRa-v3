// Guscio della voce diretta V3 (05/12/2026): microfono, Codec2 (3200, 1200 e 700C), altoparlante e radio sui gradini della scala, attorno alla sessione di voice_direct.h.
// Dal 08/12/2026 questo e' L'UNICO guscio della voce del mobile: la voce STANDARD e' la stessa sessione bloccata (voice_direct.h, locked), con lo stesso audio, lo stesso Codec2 e lo stesso PTT. Fra voce
// standard e voce diretta si passa a caldo (setSub), senza riavvio e senza ricreare audio e Codec2: il Codec2 si ricrea solo se la sessione diretta ha scelto un modo diverso dal 3200.
// Solo per ESP32 (Arduino), solo nei firmware con la voce (VL3_VOICE_V2): compilato dalla CI, NON provato su una scheda. La voce V2 non c'e' piu'.
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <codec2.h>
#include <new>

#include "audio_io.h"
#include "radio_board.h"
#include "settings.h"                          // lcr::kDefaultVolume e lcr::kDefaultMicFloorDb (impostazioni dell'audio)
#include "frames.h"
#include "mesh_group.h"
#include "msg_engine.h"
#include "mobile_wake.h"
#include "voice_direct.h"
#include "voice_std.h"

namespace v3 {
namespace vdb {

// Codec2 nei tre modi della scala: ogni frame del microfono e' di 40 ms (320 campioni a 8 kHz); 3200 sono due blocchi da 20 ms da 8 byte (16 byte), 1200 un blocco da 6 byte, 700C un blocco da 4 byte (28 bit utili).
class DirectCodec {
 public:
  ~DirectCodec() { end(); }
  bool begin(int mode) {
    end();
    c2_ = codec2_create(mode == 0 ? CODEC2_MODE_3200 : mode == 1 ? CODEC2_MODE_1200 : CODEC2_MODE_700C);
    if (!c2_) return false;
    mode_ = mode;
    blockSamples_ = static_cast<size_t>(codec2_samples_per_frame(c2_));
    blockBytes_ = static_cast<size_t>(codec2_bytes_per_frame(c2_));
    if (blockSamples_ == 0 || 320 % blockSamples_ != 0) { end(); return false; }
    blocks_ = 320 / blockSamples_;
    return blocks_ * blockBytes_ <= sizeof(tmp_);
  }
  void end() { if (c2_) { codec2_destroy(c2_); c2_ = nullptr; } }
  int mode() const { return mode_; }
  size_t frameBytes() const { return blocks_ * blockBytes_; }
  void encode(const int16_t* pcm, uint8_t* out) {
    for (size_t b = 0; b < blocks_; b++) codec2_encode(c2_, out + b * blockBytes_, const_cast<int16_t*>(pcm) + b * blockSamples_);
  }
  void decode(const uint8_t* in, int16_t* pcm) {
    for (size_t b = 0; b < blocks_; b++) codec2_decode(c2_, pcm + b * blockSamples_, in + b * blockBytes_);
  }
 private:
  struct CODEC2* c2_ = nullptr;
  int mode_ = -1;
  size_t blockSamples_ = 160, blockBytes_ = 8, blocks_ = 2;
  uint8_t tmp_[32];
};

class Board {
 public:
  static constexpr int kSubStd = 1, kSubDirect = 2;                  // come i modi del menu: 1 voce standard (sessione bloccata), 2 voce diretta
  bool ok() const { return ok_; }
  const char* failReason() const { return why_; }
  vd::Session& session() { return sess_; }
  AudioIo* audio() { return audio_; }
  DirectCodec& codec() { return *codec_; }               // per gli strumenti di verifica (audio_tests.h)
  int sub() const { return sub_; }
  bool talking() const { return talking_ || lastPending_; }
  int talkSeconds(double now) const { return talking_ ? static_cast<int>(now - talkStartS_) : 0; }       // secondi di trasmissione (il turno massimo e' 30 s)
  bool playing() const { return playing_; }
  // il menu non si apre mentre si parla, si ascolta, si chiama o si aspetta la risposta
  bool busy() const { return talking() || playing_ || sess_.rxOver() || sess_.state() == vd::State::Calling; }
  uint32_t txPackets() const { return txPackets_; }
  uint32_t rxPackets() const { return rxPackets_; }
  uint32_t decodeMaxUs() const { return decMaxUs_; }
  uint32_t encodeMaxUs() const { return encMaxUs_; }

  // Dopo il Bluetooth e con il nominativo noto. sub: la voce con cui partire. pos7: posizione (locatore o GPS) da trasmettere sempre.
  bool begin(const char* call, const uint8_t* pos7, v3::img::BoardRadio* radio, int volumeStep, int micFloorDb, int sub) {
    radio_ = radio;
    snprintf(call_, sizeof(call_), "%.9s", call); memcpy(pos_, pos7, 7);
    Serial.printf("[voce] heap libero %u byte (blocco massimo %u)\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
    audio_ = new (std::nothrow) AudioIo();                        // prima l'audio (buffer DMA e stack del task del microfono in blocchi grandi), poi il codec
    codec_ = new (std::nothrow) DirectCodec();
    if (!audio_ || !codec_) { why_ = "memoria"; return false; }
    if (!audio_->begin()) { why_ = "audio I2S"; Serial.println("ERRORE: l'audio I2S non parte (microfono e amplificatore collegati? memoria?)"); return false; }
    audio_->setVolumeStep(volumeStep);
    audio_->setMicFloor(micFloorDb);
    Serial.printf("[voce] heap libero dopo l'audio: %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
    ok_ = true;
    sub_ = 0;
    return setSub(sub);
  }
  // Passa a caldo da una voce all'altra: se si stava parlando il microfono si ferma, la sessione riparte da capo (standard = bloccata a 3200 su R5, diretta = in ascolto a R10), la radio e il Codec2 si
  // riconfigurano al giro dopo (applyRung). Nessun riavvio, nessun audio o Codec2 nuovo.
  bool setSub(int sub) {
    if (!ok_ || (sub != kSubStd && sub != kSubDirect)) return false;
    if (sub == sub_) return true;
    if (talking_) audio_->mic().stop();
    rxHeard_ = false; talking_ = lastPending_ = pttPending_ = pttHeld_ = playing_ = haveRx_ = false; nFrames_ = 0; idx_ = 0; lostFrames_ = 0; pre_ = true; preAt_ = 0;
    sub_ = sub;
    sess_.begin(call_, pos_, sub == kSubStd);
    rung_ = -1;
    return true;
  }
  // Il nodo a due stati (docs/hello-r10-nodo-v3.md §17): «Locale / Via nodo solo radio / Via nodo + rete». Con «Via nodo» il primo PTT dopo un silenzio sveglia il nodo con un HELLO R10 «voce».
  void setVia(mobile::VoiceVia v) { wake_.setVia(v); }
  mobile::VoiceVia via() const { return wake_.via(); }
  const mobile::WakeTracker& wakeTracker() const { return wake_; }
  uint32_t wakesSent() const { return wakesSent_; }
  // Avviso all'operatore durante la sveglia (schermo): 0 = «sveglio il nodo» (prima del blocco della trasmissione, 1,3 s), 1 = «parla ora». Lo imposta chi ha il display.
  void (*onWake)(int fase) = nullptr;
  // I bip della sveglia (docs/tono-attesa-voce-v3.md, docs/talk-permit-dmr-v3.md O2): due bip crescenti riempiono l'attesa (HELLO in aria + assestamento del nodo, circa 1,5 s); poi lo START-only a R5 fa da
  // sonda: se il nodo ne ripete la copia suona il TERZO bip (il piu' acuto) = il nodo ti ha ricevuto, parla; se non risponde la sveglia si ripete una volta e poi suona un bip GRAVE (il nodo non ti ascolta).
  // Solo durante la sveglia, mai nelle trasmissioni normali a R5. Regolabili col comando VBIP (da banco, senza nodo).
  struct Tones { int hz[3] = {500, 700, 900}; int ms = 120, guardMs = 100, settleMs = 200, lowHz = 1000, lowMs = 400; };       // guardMs: quiete dopo l'ultimo bip prima di riaccendere il microfono; settleMs: dopo la fine dell'HELLO il nodo passa a R5
  Tones& tones() { return tones_; }
  // Prova da banco (VBIP): schermo e bip della sveglia come in aria, ma senza trasmettere niente. riceve = true: il nodo risponde (terzo bip); false: due sveglie senza risposta e bip grave.
  void wakeCue(bool riceve = true) {
    if (!ok_) return;
    const uint32_t air = static_cast<uint32_t>(frameAirtimeS(10, 19) * 1000.0 + 0.5);
    for (int tentativo = 0; tentativo < (riceve ? 1 : 2); tentativo++) {
      if (onWake) onWake(0);
      playWakeBeeps(air, false, 0);
      delay(riceve ? 120 : static_cast<uint32_t>(mobile::PermitProbe::kWaitS * 1000.0));            // la copia del nodo arriva dopo circa 0,12 s; senza nodo si aspetta 0,3 s
    }
    if (riceve) permitGranted(); else permitFailed(0.0);
  }
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); sess_.setPos(pos7); }
  void setVolume(int step) { if (audio_) audio_->setVolumeStep(step); }
  int volume() const { return audio_ ? audio_->volumeStep() : -1; }
  // l'ora UTC (secondi) letta subito prima di loop(); senza ora valida la ricerca annuncia a tempo con ritardo casuale
  void setUtc(bool valid, double utcSec) { setClock(valid, static_cast<uint64_t>(utcSec > 0 ? utcSec * 1000.0 : 0), 50, 0); }
  // l'orologio della scheda, se abbastanza buono da mandarlo (incertezza <= 1000 ms, <= 4 salti): serve agli slot e va nel CQ
  void setClock(bool valid, uint64_t utcMs, uint16_t sigmaMs, uint8_t hops) { utcValid_ = valid; utcMs_ = utcMs; clkSigma_ = sigmaMs; clkHops_ = hops; }
  // chi vuole le ore sentite in radio: un BEACON con l'ora (il nodo) o un CQ con l'ora (un'altra mobile)
  struct TimeSink {
    virtual ~TimeSink() = default;
    virtual bool onBeaconFrame(const uint8_t* f, size_t n, int rung) = 0;                     // true se il frame e' un BEACON (non va alla sessione)
    virtual void onTimeRef(const vd::TimeRef& t) = 0;
    virtual bool onTextFrame(const uint8_t* f, size_t n, int rung) { (void)f; (void)n; (void)rung; return false; }       // un TESTO V3 sentito (l'avviso del nodo): true se e' stato preso, la sessione non lo vede
  };
  void setTimeSink(TimeSink* t) { timeSink_ = t; }
  // Un TESTO V3 da mandare in voce (la risposta SI/NO all'avviso del nodo, 13/12/2026): due copie a un secondo, solo a canale libero e senza una voce in corso. false = ce n'e' gia' uno in coda.
  bool queueText(const uint8_t* f, size_t n) {
    if (txtLeft_ > 0 || n == 0 || n > sizeof(txtBuf_)) return false;
    memcpy(txtBuf_, f, n); txtLen_ = n; txtLeft_ = 2; txtDue_ = 0; return true;
  }
  bool textIdle() const { return txtLeft_ == 0; }
  // Posizione automatica in VOCE STANDARD (18/12/2026, docs/posizione-r10-v3.md §4-§5): breve uscita a R10 per il BEACON di posizione, poi di nuovo il gradino della voce. Il frame lo costruisce chi chiama
  // (mesh::encBeaconPosition), non la Board. Solo a PTT fermo, senza voce da sentire o da dire, senza START o parita' in attesa, con il canale R10 libero. Blocca per l'aria (1,2 s a 15 byte) e in quel
  // tempo la mobile e' sorda. Ritorna true se il frame e' uscito. STUDIO: mai su schede.
  bool positionExcursion(const uint8_t* f, size_t n, bool pttDown, double now) {
    if (!ok_ || sub_ != kSubStd || !f || n == 0 || pttDown || busy() || pttPending_ || pttHeld_ || wakeMicOff_ || txtLeft_ > 0 || (parDue_ > 0 && now < parDue_ + 1.0)) return false;
    const int back = sess_.rungNow();
    radio_->benchSetRung(10);
    if (radio_->channelBusyV2()) { radio_->benchSetRung(back); rung_ = back; return false; }       // R10 occupato: si riprova fra 2 s
    const bool ok = radio_->benchSend(f, n);
    radio_->benchSetRung(back); rung_ = back;
    Serial.printf("[posizione] uscita a R10 per il BEACON di posizione: %s, ritorno a R%d\n", ok ? "trasmesso" : "NON PARTITO", back);
    return ok;
  }
  // ----- messaggi di testo della chat in VOCE STANDARD (22/12/2026, docs/messaggi-testo-v3.md): solo sul PC non si puo' provare, MAI provato su una scheda -----
  // Il motore (msg_engine.h) usa la radio solo a voce ferma (niente PTT, ascolto, sveglia, testi in coda): per un gradino diverso da R5 la radio ESCE a quel gradino (R10, R11), aspetta kMsgSwitchMs
  // (misura dai log ~25-30 ms: qui 100 ms di sicurezza) e ci resta ad ascoltare l'ACK finche' il motore non chiama rest() o il PTT/la voce la riprendono. La trasmissione e' bloccante come quella del BEACON.
  msg::Air* msgAir() { return &msgAir_; }
  void attachMsg(msg::Engine* e) { msg_ = e; }
  // chi ha sentito: START di una voce standard con nominativo e posizione, e se e' la copia RELAYED di un nodo (mappa dell'app, 25/12/2026)
  using HeardFn = void (*)(const char* call, const uint8_t* pos7, bool relayed, int rssi, int snr, void* ctx);
  void setHeardHook(HeardFn f, void* ctx) { heardFn_ = f; heardCtx_ = ctx; }
  double relayedAgoS(double now) const { return wake_.relayedAgoS(now); }
  uint32_t announced() const { return announced_; }             // annunci di ricerca trasmessi
  uint32_t announceBusy() const { return announceBusy_; }       // annunci rimandati per canale occupato
  void setMicFloor(int db) { if (audio_) audio_->setMicFloor(db); }

  // Un giro del ciclo principale. pttDown: il tasto PTT e' premuto.
  void loop(uint32_t ms, double now, bool pttDown) {
    if (!ok_) return;
    msgNow_ = now; msgPtt_ = pttDown;
    if (msgHold_ && (pttDown || pttPending_ || busy())) msgRest();      // la voce vince: la radio torna subito al gradino della voce
    audio_->loop(ms);
    // 1) quello che la sessione ha da trasmettere (chiamata, risposta, conferma, uscita); il gradino cambia DOPO la trasmissione
    vd::Out o;
    sess_.setClock(utcValid_, utcMs_, clkSigma_, clkHops_, now);                  // l'ora UTC per gli slot della ricerca e per il CQ
    if (sess_.poll(now, &o) && o.tx) {
      if (o.announce && radio_->channelBusyV2()) { sess_.deferAnnounce(now); announceBusy_++; }   // annuncio di ricerca: canale occupato, si riprova fra poco
      else {
        radio_->benchSend(o.frame, o.n);
        if (o.announce) { announced_++; sess_.announceSent(now); }
        else {
          Serial.printf("[voce diretta] sessione: frame %u byte a R%d\n", static_cast<unsigned>(o.n), rung_);
          if (sub_ == kSubDirect && o.n >= 3 && o.frame[2] == vd::kSessCall) audio_->beep(1000, 50);       // CALL partita: il «roger» di fine trasmissione (stesso tono di sempre)
        }
      }
    }
    applyRung();
    // 2) la radio
    uint8_t buf[vd::kMaxFrame + 8]; double rssi = 0, snr = 0;
    const size_t n = radio_->benchPollRx(buf, sizeof(buf), &rssi, &snr);
    if (n) {
      rxPackets_++;
      {                                                                              // il nodo a due stati: il BEACON «torno a R10» (il nodo dorme) e i frame RELAYED (il nodo e' sveglio)
        char bc[9]; uint8_t bh = 0;
        if (mesh::decodeBeaconLeaving(buf, n, bc, &bh)) { wake_.onLeaving(now, bh); Serial.printf("[voce] il nodo %s torna a R10 (tenuta %u s): al prossimo PTT serve la sveglia\n", bc, static_cast<unsigned>(bh)); }
        else if (sub_ == kSubStd) { vs::Frame fr; if (vs::dec(buf, n, &fr) && fr.v.start && heardFn_ && fr.v.si.call[0] && strncmp(fr.v.si.call, call_, 8) != 0) heardFn_(fr.v.si.call, fr.v.si.pos, fr.relayed, static_cast<int>(rssi), static_cast<int>(snr), heardCtx_);       // stazione sentita (START con posizione): diretta o solo via nodo (25/12/2026)
          if (vs::dec(buf, n, &fr) && fr.relayed) { if (!wake_.awake(now)) Serial.println("[voce] il nodo e' SVEGLIO: sentita la copia RELAYED"); wake_.onRelayed(now); if (probe_.waiting() && fr.v.start && fr.v.seq == 0 && strncmp(fr.v.si.call, call_, 8) == 0) probe_.onOwnStartRelayed(); } }
      }
      if (msg_ && sub_ == kSubStd && n >= 2 && (buf[0] >> 4) == mesh::kVersion && (buf[0] & 15) == mesh::kTMesh && (buf[1] == mesh::kSubMsg || buf[1] == mesh::kSubMsgAck)) {
        const int code = rung_ == 5 ? 0 : rung_ == 10 ? 1 : rung_ == 11 ? 2 : -1;               // un messaggio di testo o il suo ACK: non e' voce
        if (code >= 0) msg_->onFrame(buf, n, static_cast<uint8_t>(code), static_cast<int>(rssi), static_cast<int>(snr), now);
      }
      else if (timeSink_ && timeSink_->onBeaconFrame(buf, n, rung_)) {}                // un BEACON del nodo con l'ora: non e' voce, la sessione non lo vede
      else if (timeSink_ && timeSink_->onTextFrame(buf, n, rung_)) {}              // un TESTO V3 (l'avviso del nodo): non e' voce
      else {
        sess_.onFrame(buf, n, rssi, snr, rung_, now);
        vd::TimeRef tr; if (timeSink_ && sess_.takeTime(&tr)) timeSink_->onTimeRef(tr);        // l'ora portata da un CQ
      }
    }
    sess_.tick(now);
    applyRung();
    sessionCues(now);
    pumpText(now);
    // 3) l'ultimo pacchetto di un turno in voce standard, atteso fino alla cadenza (la copia del ripetitore del pacchetto prima lo coprirebbe)
    sendParityIfDue(now);
    if (lastPending_ && now >= lastDue_) { lastPending_ = false; sendPacket(true, now); }
    // 4) il PTT
    pollPermit(now);
    handlePtt(pttDown, now);
    // 5) la voce ricevuta
    playback(now);
    if (msg_ && sub_ == kSubStd) msg_->tick(now);                                  // 6) i messaggi di testo (usano la radio solo a voce ferma)
  }

 private:
  struct MsgAir : msg::Air {
    explicit MsgAir(Board* b) : bd(b) {}
    Board* bd;
    bool send(const uint8_t* f, size_t n, uint8_t rung) override { return bd->msgSend(f, n, rung); }
    void listen(uint8_t rung) override { bd->msgListen(rung); }
    void rest() override { bd->msgRest(); }
  };
  static constexpr uint32_t kMsgSwitchMs = 100;                                   // tempo di sicurezza dopo ogni cambio di gradino (misurati ~25-30 ms)
  bool msgFree() const { return ok_ && sub_ == kSubStd && !(msgPtt_ || busy() || pttPending_ || pttHeld_ || wakeMicOff_ || txtLeft_ > 0 || lastPending_ || (parDue_ > 0 && msgNow_ < parDue_ + 1.0)); }
  void msgSwitch(int target) { if (rung_ != target) { radio_->benchSetRung(target); rung_ = target; msgHold_ = true; msgReadyMs_ = millis() + kMsgSwitchMs; } }
  bool msgSend(const uint8_t* f, size_t n, uint8_t rung) {
    if (rung > mesh::kMsgRungR11 || !msgFree()) return false;
    msgSwitch(msg::kRungId[rung]);
    if (static_cast<int32_t>(millis() - msgReadyMs_) < 0) return false;            // il modem si sta riconfigurando: il motore riprova al giro dopo
    if (radio_->channelBusyV2()) return false;
    return radio_->benchSend(f, n);
  }
  void msgListen(uint8_t rung) { if (rung <= mesh::kMsgRungR11 && msgFree()) msgSwitch(msg::kRungId[rung]); }
  void msgRest() { if (!msgHold_) return; msgHold_ = false; const int back = sess_.rungNow(); radio_->benchSetRung(back); rung_ = back; }
  msg::Engine* msg_ = nullptr;
  HeardFn heardFn_ = nullptr; void* heardCtx_ = nullptr;
  MsgAir msgAir_{this};
  bool msgHold_ = false, msgPtt_ = false; uint32_t msgReadyMs_ = 0; double msgNow_ = 0;
  void pumpText(double now) {
    if (txtLeft_ <= 0 || now < txtDue_ || busy() || radio_->channelBusyV2()) return;
    radio_->benchSend(txtBuf_, txtLen_); txtLeft_--; txtDue_ = now + 1.0;
  }
  // SUONI DELLA SESSIONE DIRETTA (19/12/2026, allineati a quelli che ci sono): CALL partita = «roger» 1000 Hz 50 ms (in loop); mi chiamano = i primi due bip della sveglia (500, 700 Hz); collegato e pronto a
  // parlare (sul gradino del modo) = i tre bip crescenti della sveglia; nessuna risposta o handshake non chiuso = il bip grave di fallimento della sveglia (1000 Hz, 400 ms); l'altra esce = due bip discendenti (700, 500).
  void sessionCues(double now) {
    if (sub_ != kSubDirect) return;
    const vd::State st = sess_.state();
    if (st != cueSt_) {
      const vd::State was = cueSt_; cueSt_ = st;
      if (st == vd::State::Replying) { cueReplyAt_ = now; audio_->beep(tones_.hz[0], tones_.ms); delay(60); audio_->beep(tones_.hz[1], tones_.ms); }
      else if (st == vd::State::Connected) cueReady_ = true;
      else if (st == vd::State::NoAnswer || st == vd::State::Failed) audio_->beep(tones_.lowHz, tones_.lowMs);
      else if (st == vd::State::Listening && was == vd::State::Replying && now - cueReplyAt_ >= vd::kReplyTimeoutS - 1.0) audio_->beep(tones_.lowHz, tones_.lowMs);
      if (st != vd::State::Connected) { cueReady_ = false; cuePeerLeft_ = false; }
    }
    if (cueReady_ && st == vd::State::Connected && sess_.rungNow() == vd::modeInfo(sess_.mode()).rung && rung_ == sess_.rungNow()) {      // pronta: la radio e' gia' sul gradino del modo
      cueReady_ = false;
      for (int i = 0; i < 3; i++) { audio_->beep(tones_.hz[i], tones_.ms); if (i < 2) delay(60); }
    }
    if (st == vd::State::Connected && sess_.peerLeft() && !cuePeerLeft_) { cuePeerLeft_ = true; audio_->beep(tones_.hz[1], 80); delay(60); audio_->beep(tones_.hz[0], 80); }
  }
  void applyRung() {
    if (msgHold_) return;                                                          // la radio e' fuori dal gradino della voce per un messaggio
    const int r = sess_.rungNow();
    if (r != rung_) {
      const bool ok = radio_->benchSetRung(r);
      Serial.printf("[voce] gradino R%d%s\n", r, ok ? "" : " (ERRORE della radio)");
      rung_ = r;
    }
    const int m = sess_.state() == vd::State::Connected ? sess_.mode() : -1;
    if (m >= 0 && codec_->mode() != m) {
      if (!codec_->begin(m)) Serial.printf("[voce] ERRORE: Codec2 non parte nel modo %s\n", vd::modeInfo(m).name);
      else Serial.printf("[voce] modo %s (R%d), heap libero %u byte\n", vd::modeInfo(m).name, vd::modeInfo(m).rung, static_cast<unsigned>(ESP.getFreeHeap()));
    }
  }
  void sendPacket(bool last, double now) {
    const int m = sess_.mode();
    uint8_t audio[vd::kMaxAudio];
    if (m == 2) vd::pack700c(frames_, audio); else memcpy(audio, frames_, static_cast<size_t>(vd::modeInfo(m).audioBytes));
    uint8_t f[vd::kMaxFrame];
    sendParityIfDue(1e18);                                                 // una parita' ancora in attesa esce prima del pacchetto seguente
    const size_t len = sess_.txPacket(audio, static_cast<size_t>(vd::modeInfo(m).audioBytes), last, f, sizeof(f), now);
    if (len) { radio_->benchSend(f, len); txPackets_++; wake_.onOwnVoice(now); }
    if (len && !sess_.txOver()) audio_->beep(1000, 50);                    // «roger» come la v2 (ui.cpp, txEnded): 1000 Hz, 50 ms a fine trasmissione; qui l'ultimo pacchetto e' appena uscito (anche per il limite del turno)
    if (len && sess_.parityPending()) {                                    // voce standard: dopo ogni 4 pacchetti (e dopo l'ultimo) esce la parita' XOR, come nella v2; dopo la copia del ripetitore (0,36 s), per non coprirla
      sess_.parityFrame(parBuf_, sizeof parBuf_); parDue_ = now + vd::kStdLastGuardS;
    }
  }
  // La sveglia del nodo: HELLO R10 «voce» (senza risposta, 1,3 s), poi si torna a R5. La trasmissione parte senza aspettare la fine: mentre e' in aria suonano i primi bip, l'ultimo finisce quando il nodo
  // e' pronto e l'operatore puo' parlare. Il microfono sta fermo fino alla fine (nessun bip nel microfono). Blocca per tutta l'attesa (circa 1,7 s).
  void sendWakeHello() {
    uint8_t f[40]; wakeSess_ = static_cast<uint16_t>(wakeSess_ * 25173u + 13849u); if (!wakeSess_) wakeSess_ = 1;
    const size_t n = img::encHelloVoice(f, sizeof f, wakeSess_, reinterpret_cast<const uint8_t*>(call_), strlen(call_), kBoardSx1262, 0x7FFF, 255, 100);
    audio_->mic().stop(); wakeMicOff_ = true;
    if (onWake) onWake(0);                                                   // lo schermo dice «sveglio il nodo» prima del blocco
    radio_->benchSetRung(10);
    const bool ok = n && radio_->benchSendBegin(f, n);
    const int back = sess_.rungNow();
    const uint32_t airMs = static_cast<uint32_t>(frameAirtimeS(10, static_cast<int>(n)) * 1000.0 + 0.5);
    playWakeBeeps(airMs, ok, back);
    wakesSent_++;
    Serial.printf("[voce] SVEGLIA del nodo: HELLO R10 «voce» %u byte %s (%u ms in aria), poi R%d; due bip, ora lo START a R5 come sonda\n", static_cast<unsigned>(n), ok ? "trasmesso" : "NON PARTITO", static_cast<unsigned>(airMs), back);
  }
  // I DUE primi bip distribuiti sull'attesa W = aria + assestamento: il primo a 0, il secondo a meta'; poi si aspetta la fine di W (e a quel punto parte lo START-only). Con `real` controlla la fine della
  // trasmissione e riporta la radio a R5 appena e' finita; senza e' solo la prova da banco.
  void playWakeBeeps(uint32_t airMs, bool real, int back) {
    const uint32_t W = airMs + static_cast<uint32_t>(tones_.settleMs), len = static_cast<uint32_t>(tones_.ms);
    const uint32_t t0 = millis();
    bool ended = !real;
    auto poll = [&]() { if (!ended && radio_->benchSendDone()) { radio_->benchSendEnd(); radio_->benchSetRung(back); rung_ = back; ended = true; } };
    for (int i = 0; i < 2; i++) {
      const uint32_t at = i == 0 ? 0 : (W > len ? (W - len) / 2 : 0);
      while (millis() - t0 < at) { poll(); delay(1); }
      audio_->beep(tones_.hz[i], tones_.ms);
    }
    while (millis() - t0 < W || !ended) { poll(); delay(1); }                // fino a W: a quel punto il nodo e' passato a R5 e lo START-only puo' partire
  }
  // Via libera: la copia RELAYED del mio START e' arrivata. Terzo bip (il piu' acuto), schermo «parla ora», un po' di quiete e il microfono riparte.
  void permitGranted() {
    if (onWake) onWake(1);
    audio_->beep(tones_.hz[2], tones_.ms);
    delay(static_cast<uint32_t>(tones_.guardMs));
    if (wakeMicOff_) { audio_->mic().start(); wakeMicOff_ = false; }
  }
  // Il nodo non ha risposto nemmeno alla sveglia ripetuta: bip di fallimento (1000 Hz, 400 ms: la stessa nota del «roger» di fine trasmissione, ma lungo; a 200 Hz non si sentiva in auto), schermo «nodo non risponde», e il turno prosegue in diretta (senza ripetizione). Per 30 s non si sveglia piu' a ogni PTT.
  void permitFailed(double now) {
    if (onWake) onWake(2);
    audio_->beep(tones_.lowHz, tones_.lowMs);
    delay(static_cast<uint32_t>(tones_.guardMs));
    wake_.onWakeFailed(now);
    if (wakeMicOff_) { audio_->mic().start(); wakeMicOff_ = false; }
  }
  // Un giro della sonda: copia sentita = via libera; niente in 0,3 s = si ripete la sveglia (al massimo una volta) oppure si rinuncia.
  void pollPermit(double now) {
    const mobile::PermitProbe::Ev e = probe_.poll(now);
    if (e == mobile::PermitProbe::Ev::None) return;
    if (e == mobile::PermitProbe::Ev::Granted) { Serial.printf("[voce] VIA LIBERA: il nodo ha ripetuto il mio START (tentativo %d)\n", probe_.tries()); permitGranted(); return; }
    if (e == mobile::PermitProbe::Ev::Retry) {
      Serial.printf("[voce] nessuna copia del mio START dal nodo (tentativo %d): ripeto la sveglia\n", probe_.tries());
      sess_.endOver(); talking_ = false; pttPending_ = true; pressAt_ = now - kPttHoldS; wakeSeq_.cancel();     // si ricomincia dal PTT: sveglia, START, ascolto
      return;
    }
    Serial.printf("[voce] IL NODO NON MI ASCOLTA: nessuna copia dopo %d sveglie; parlo in diretta\n", probe_.tries());
    permitFailed(now);
  }
  void sendStartOnly(double now) {
    uint8_t f[vd::kMaxFrame];
    const size_t len = sess_.txStartOnly(f, sizeof(f), now);
    if (len) { radio_->benchSend(f, len); txPackets_++; }
  }
  void sendParityIfDue(double now) {
    if (parDue_ > 0 && now >= parDue_) { radio_->benchSend(parBuf_, vd::kParityLen); parDue_ = 0; }
  }
  void handlePtt(bool pttDown, double now) {
    if (!talking_ && !lastPending_ && pttDown && !pttHeld_) {
      pttHeld_ = true; probe_.reset();
      if (sess_.state() == vd::State::Connected && codec_->mode() == sess_.mode()) { pttPending_ = true; pressAt_ = now; audio_->mic().start(); }       // come la v2: il microfono si bufferizza subito, la trasmissione parte solo se il PTT resta premuto 300 ms
      else { Serial.println("[voce] PTT ignorato (non collegato)"); audio_->beep(300, 150); }       // come la v2 (ui.cpp, pttDenied): bip grave, 300 Hz 150 ms, quando il PTT e' rifiutato
    }
    if (pttPending_) {
      if (!pttDown) { pttPending_ = false; wakeSeq_.cancel(); wakeMicOff_ = false; audio_->mic().stop(); Serial.println("[voce] clic breve sul PTT: non trasmetto"); }          // sotto i 300 ms e' un clic (o il rumore del tasto), non una trasmissione; o PTT rilasciato durante la sveglia
      else if (now - pressAt_ >= kPttHoldS) {
        mobile::WakeSequencer::Act act = mobile::WakeSequencer::Act::StartTurn;
        if (sub_ == kSubStd && sess_.locked()) act = wakeSeq_.step(now, wake_);           // voce standard: prima la sveglia del nodo, se serve
        if (act == mobile::WakeSequencer::Act::SendWake) { sendWakeHello(); wakeSeq_.wakeSent(now, 0.0); }       // l'assestamento del nodo e' gia' nell'attesa dei bip
        else if (act == mobile::WakeSequencer::Act::StartTurn) {
        pttPending_ = false;
        if (sess_.startOver(now, sess_.locked() && radio_->channelBusyV2())) {
          talking_ = true; talkStartS_ = now; nFrames_ = 0; playing_ = false; haveRx_ = false; pre_ = true; preAt_ = 0;     // il microfono e' gia' in registrazione dalla pressione
          if (sess_.locked()) sendStartOnly(now);                                                                         // come la v2: il pacchetto 0 e' un START piccolo (nominativo, posizione, rapporto), senza audio, subito
          if (wakeMicOff_) { probe_.startAttempt(now); Serial.println("[voce] START mandato a R5: ascolto la copia del nodo (via libera)"); }        // solo dopo una sveglia: il microfono resta fermo fino al via libera
          else Serial.println("[voce] PTT: parlo");
        } else { audio_->mic().stop(); wakeMicOff_ = false; probe_.reset(); audio_->beep(300, 150); Serial.println("[voce] PTT ignorato (canale occupato o l'altra mobile sta parlando)"); }
        }
      }
    }
    if (!pttDown) { pttHeld_ = false; if (probe_.waiting() || wakeMicOff_) { probe_.reset(); wakeMicOff_ = false; } }       // PTT rilasciato durante la sveglia: niente piu' attesa
    if (!talking_) return;
    const size_t fb = codec_->frameBytes();
    int16_t pcm[320];
    bool release = !pttDown;
    while (audio_->mic().readFrame(pcm)) {
      const uint32_t t0 = micros();
      codec_->encode(pcm, frames_ + static_cast<size_t>(nFrames_) * fb);
      const uint32_t dt = micros() - t0; if (dt > encMaxUs_) encMaxUs_ = dt;
      if (++nFrames_ == vd::kFramesPerPacket) {
        sendPacket(false, now); nFrames_ = 0;
        if (!sess_.txOver()) { release = true; break; }                // turno massimo (voce standard, 30 s): l'ultimo pacchetto e' uscito da solo con il flag di fine
      }
      if (!pttDown) break;
    }
    if (release) {                                                    // rilascio: si svuota quello che il microfono ha ancora, si completa il pacchetto con silenzio e si manda con «ultimo»
      int16_t zero[320] = {0};
      while (sess_.txOver() && audio_->mic().readFrame(pcm)) {
        codec_->encode(pcm, frames_ + static_cast<size_t>(nFrames_) * fb);
        if (++nFrames_ == vd::kFramesPerPacket) { sendPacket(false, now); nFrames_ = 0; }
      }
      audio_->mic().stop();
      if (sess_.txOver()) {
        if (nFrames_ > 0) {
          while (nFrames_ < vd::kFramesPerPacket) { codec_->encode(zero, frames_ + static_cast<size_t>(nFrames_) * fb); nFrames_++; }
          nFrames_ = 0;
          const double at = sess_.lastReadyAt(now);
          if (at > now) { lastPending_ = true; lastDue_ = at; }      // voce standard: l'ultimo pacchetto aspetta la cadenza
          else sendPacket(true, now);
        } else { sess_.endOver(); audio_->beep(1000, 50); }               // niente da mandare (pacchetto gia' uscito): comunque il «roger» di fine trasmissione                                       // niente da mandare (pacchetto gia' uscito): l'over finisce senza il flag; chi ascolta chiude per silenzio
      }
      talking_ = false;
      Serial.printf("[voce] PTT rilasciato: %u pacchetti trasmessi\n", static_cast<unsigned>(txPackets_));
    }
  }
  // Nell'ascolto si parte con un po' di scorta (come la v2, che aspettava 25 frame): a inizio turno si aspettano 2 pacchetti, o al massimo 0,9 s dal primo, poi si va a cadenza. Senza scorta ogni piccolo ritardo
  // di un pacchetto lasciava un buco (prima prova su due schede, 09/12/2026).
  void playback(double now) {
    if (talking_) return;
    if (rxHeard_ && !playing_ && !sess_.rxOver() && sess_.audioQueued() == 0) { rxHeard_ = false; audio_->beep(800, 40); return; }      // fine della trasmissione ricevuta (OVER), come la v2 (ui.cpp, rxEnded): 800 Hz, 40 ms, dopo l'ultimo audio
    if (!playing_) {
      if (pre_) {
        const size_t q = sess_.audioQueued();
        if (q == 0) { preAt_ = 0; return; }
        if (preAt_ == 0) preAt_ = now;
        if (q < kPreBuffer && now - preAt_ < kPreBufferMaxS) return;
        pre_ = false; preAt_ = 0;
      }
      vd::RxAudio ra;
      if (!sess_.popAudio(&ra)) return;
      rxHeard_ = true;
      if (ra.last) pre_ = true;                                            // fine del turno: il prossimo riparte con la sua scorta
      if (codec_->mode() != sess_.mode()) return;
      const int m = sess_.mode();
      if (m == 2) vd::unpack700c(ra.data, rx_); else memcpy(rx_, ra.data, ra.n);
      lostFrames_ = ra.lostBefore * vd::kFramesPerPacket;
      idx_ = 0; playing_ = true;
      if (ra.first) audio_->resetPlayStats();
    }
    // un frame da 40 ms per giro: fra l'uno e l'altro si torna a sentire la radio
    if (lostFrames_ > 0) { audio_->speaker().playLost(); lostFrames_--; return; }
    int16_t pcm[320];
    const uint32_t t0 = micros();
    codec_->decode(rx_ + static_cast<size_t>(idx_) * codec_->frameBytes(), pcm);
    const uint32_t dt = micros() - t0; if (dt > decMaxUs_) decMaxUs_ = dt;
    audio_->speaker().playFrame(pcm);
    if (++idx_ >= vd::kFramesPerPacket) playing_ = false;
  }

  bool ok_ = false;
  const char* why_ = "";
  v3::img::BoardRadio* radio_ = nullptr;
  AudioIo* audio_ = nullptr;
  DirectCodec* codec_ = nullptr;
  char call_[10] = "";
  uint8_t pos_[7] = {0};
  vd::Session sess_;
  int sub_ = 0;
  int rung_ = -1;
  uint8_t parBuf_[vd::kParityLen]; double parDue_ = 0, talkStartS_ = 0;
  static constexpr double kPttHoldS = 0.300;      // come la v2 (kPttClickMaxMs): una pressione piu' breve e' un clic e non trasmette
  uint8_t txtBuf_[120] = {0}; size_t txtLen_ = 0; int txtLeft_ = 0; double txtDue_ = 0;
  bool utcValid_ = false; uint64_t utcMs_ = 0; uint16_t clkSigma_ = 50; uint8_t clkHops_ = 0; TimeSink* timeSink_ = nullptr; uint32_t announced_ = 0, announceBusy_ = 0;
  bool pttPending_ = false, rxHeard_ = false; double pressAt_ = 0;
  vd::State cueSt_ = vd::State::Listening; bool cueReady_ = false, cuePeerLeft_ = false; double cueReplyAt_ = 0;
  Tones tones_; mobile::WakeTracker wake_; mobile::WakeSequencer wakeSeq_; mobile::PermitProbe probe_; bool wakeMicOff_ = false; uint16_t wakeSess_ = 0x2B41; uint32_t wakesSent_ = 0;
  static constexpr size_t kPreBuffer = 2;
  static constexpr double kPreBufferMaxS = 0.9;
  bool pre_ = true;
  double preAt_ = 0;
  bool talking_ = false, pttHeld_ = false, playing_ = false, haveRx_ = false, lastPending_ = false;
  double lastDue_ = 0;
  int nFrames_ = 0, idx_ = 0, lostFrames_ = 0;
  uint8_t frames_[vd::kFramesPerPacket * 16];       // 12 frame codificati (al massimo 16 byte l'uno)
  uint8_t rx_[vd::kFramesPerPacket * 16];
  uint32_t txPackets_ = 0, rxPackets_ = 0, decMaxUs_ = 0, encMaxUs_ = 0;
};

}  // namespace vdb
}  // namespace v3
#endif
