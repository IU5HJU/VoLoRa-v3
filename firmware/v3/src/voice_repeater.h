// Il RIPETITORE della voce standard V3 nel NODO (08/12/2026, docs/voce-standard-v3.md): ascolta i turni, li ritrasmette cosi' come sono (bit RELAYED) con l'elezione per ritardo di qualita', un ripetitore per turno,
// controllo dei conflitti di frequenza e identificazione col /N. **Non ha ne' Codec2 ne' audio ne' PTT**: la voce delle mobili e' la sessione bloccata di voice_direct.h; qui si fa solo il ripetitore.
// Senza Arduino e senza memoria dinamica: la radio e' una porta (RadioPort). Si prova sul PC (tests/test_voice_repeater.cpp, con un mezzo radio simulato). STUDIO: mai provato su una scheda.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "mesh_group.h"
#include "voice_std.h"
#include "rx_quality.h"

namespace v3 {
namespace vs {

constexpr double kRelayOwnerDelayS = 0.020;           // il ripetitore del turno ritrasmette subito dopo aver sentito il pacchetto
constexpr double kRelayCadRetryS = 0.100;             // oltre, se il canale e' ancora occupato il pacchetto non si ripete
constexpr int kMaxSeen = 16;

constexpr int kTime10Rung = 10;                       // il gradino di ascolto delle mobili in voce diretta a riposo
constexpr double kTime10TxWindowS = 0.1;   // dentro la finestra riservata ai nodi (vd::kNodeWindowS = 8 s): inizio da 8,1 a 8,4 s (dal nominativo); a quel punto si parte entro 0,1 s. Il frame dura 1,32 s: finisce entro i 10 s del ciclo

class RadioPort {
 public:
  virtual ~RadioPort() = default;
  virtual bool send(const uint8_t* f, size_t n) = 0;                                  // trasmette (di solito bloccante)
  virtual size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) = 0;       // un frame ricevuto, 0 se non ce ne sono
  virtual bool busy() = 0;                                                            // CAD: canale occupato
  // Un frame su un altro gradino (il BEACON con l'ora a R10 per le mobili in voce diretta a riposo, 11/12/2026): enterRung porta la radio al gradino e fa il CAD li';
  // -1 non supportato, 0 canale occupato (la radio e' gia' tornata al gradino della voce), 1 pronto: si trasmette con send() e si torna con leaveRung(). In quel tempo il nodo e' sordo alla voce.
  virtual int enterRung(int rung) { (void)rung; return -1; }
  virtual void leaveRung() {}
  virtual uint32_t crcErrors() { return 0; }                                          // errori CRC totali della radio (per il rapporto di qualita')
};

// L'ora UTC del nodo (NTP, GPS...) per il BEACON con l'ora: false se non ce n'e' una abbastanza buona (incertezza <= 1000 ms, <= 4 salti).
class TimeSource {
 public:
  virtual ~TimeSource() = default;
  virtual bool timeNow(uint64_t* utcMs, uint16_t* sigmaMs, uint8_t* hops) = 0;
};

// I frame V3 che non sono pacchetti della voce standard (per esempio i TESTO 14/12) vanno a chi li vuole.
class FrameSink {
 public:
  virtual ~FrameSink() = default;
  virtual void onOtherFrame(const uint8_t* f, size_t n, double rssi, double snr, double now) = 0;
};

class Repeater {
 public:
  void begin(const char* call, const uint8_t* pos7, RadioPort* radio, long freqHz) {
    radio_ = radio; freqHz_ = freqHz;
    snprintf(call_, sizeof call_, "%s", call); memcpy(pos_, pos7, 7);
  }
  void setPosition(const uint8_t* pos7) { memcpy(pos_, pos7, 7); }
  void setSink(FrameSink* s) { sink_ = s; }
  void setIdMinutes(int m) { idn_.setEveryMinutes(m); }
  // Ripetizione radio->radio (ripetitore isofrequenza): e' una funzione IN PIU', spenta o accesa. Spenta, il nodo ascolta sempre la voce V3, la manda in rete e trasmette in radio quello che arriva da Internet (09/12/2026).
  void setRelay(bool on) { relayOn_ = on; if (!on) pendingValid_ = false; }
  bool relay() const { return relayOn_; }
  void requestIdentify() { forceId_ = true; }                         // identificativo a mano (comando IDENTIFICA o pulsante nella pagina): esce appena il canale e' libero
  bool identifyPending() const { return forceId_; }
  int identifyWhy() const { return idWhy_; }                           // 0 libero, 1 senza posizione, 2 c'e' voce in corso, 3 canale occupato (CAD)
  void setIdentify(bool on) { idOn_ = on; }                          // l'identificazione dice anche la posizione: senza posizione del nodo non si fa
  // il nodo come riferimento d'ora (11/12/2026): un BEACON con l'ora ogni `everyS` secondi (di base 10 minuti, come deciso nello studio: con 20 ppm la deriva fra due beacon e' 12 ms), a canale libero.
  // everyS <= 0 lo spegne. Il primo esce pochi secondi dopo l'avvio (da 5 a 25 s, dal nominativo: due nodi non partono insieme).
  void setTimeSource(TimeSource* t, double everyS = 600.0) {
    time_ = t; timeEveryS_ = everyS;
    uint32_t h = 7; for (const char* p = call_; *p; p++) h = h * 31 + static_cast<uint8_t>(*p);
    timeDue_ = 5.0 + static_cast<double>(h % 20000u) / 1000.0;
  }
  // REGOLA AUTOMATICA (11/12/2026): in un nodo molto trafficato (in altura) le mobili si sincronizzano gia' con il BEACON a R5 che sentono di continuo, e il R10 toglie alla voce circa 1,3 s di
  // sordita'. Se nel periodo precedente (di base 10 minuti) il nodo ha sentito o trasmesso almeno `n` turni di voce, quello a R10 di questo periodo si salta. 0 = non saltare mai.
  void setTime10Skip(unsigned n) { t10SkipTurns_ = n; }
  unsigned time10Skip() const { return t10SkipTurns_; }
  uint32_t timeBeacons10Skipped() const { return time10Skipped_; }
  unsigned recentTurns(double now) const { unsigned k = 0; const double w = timeEveryS_ > 0 ? timeEveryS_ : 600.0; for (int i = 0; i < kTurnLog; i++) if (turnAt_[i] > 0 && now - turnAt_[i] <= w) k++; return k; }
  void setTime10(bool on) { time10On_ = on; }                              // il flag: il BEACON a R10 si manda (di base si')
  bool time10() const { return time10On_; }
  uint32_t timeSlotHash() const { return nodeHash(); }                     // l'hash del nominativo del nodo (non e' quello delle mobili)
  uint32_t timeBeacons10() const { return time10Sent_; }                    // quelli a R10
  uint32_t timeBeacons10Busy() const { return time10Busy_; }
  void setTimeEvery(double everyS) { timeEveryS_ = everyS; if (everyS > 0 && timeDue_ > everyS + 30.0) timeDue_ = everyS; }
  double timeEvery() const { return timeEveryS_; }
  uint32_t timeBeacons() const { return timeSent_; }
  bool timeBeaconDue(double now) const { return time_ && timeEveryS_ > 0 && now >= timeDue_; }        // il nodo a riposo a R10 esce a R5 solo quando il BEACON dell'ora e' da mandare
  void setUplink(VoiceUplink* u) { up_ = u; }                       // il ponte del reflector (09/12/2026): la voce sentita in aria va su, quella che arriva si trasmette

  // Un giro del ciclo principale: legge la radio, ripete, si identifica.
  void loop(double now) {
    uint8_t buf[kMaxFrame]; double rssi = 0, snr = 0;
    for (int guard = 0; guard < 4; guard++) {
      const size_t n = radio_->poll(buf, sizeof buf, &rssi, &snr);
      if (!n) break;
      onFrame(buf, n, rssi, snr, now);
    }
    Event ev[2];
    handleEvents(ev, rx_.idle(now, ev, 2), now);                 // turno finito per silenzio (senza flag di fine): si chiude senza aspettare un altro pacchetto
    if (dlOpen_ && now - dlLastT_ > kGapS) { dlOpen_ = false; idn_.turnEnded(now); }          // il turno da Internet e' finito per silenzio (senza flag di fine)
    firePending(now);
    { rq::Report qr; uint8_t qb[rq::kBytes]; if (up_ && qual_.poll(now, &qr)) { const size_t qn = rq::encode(qr, qb, sizeof qb); if (qn) up_->qualityUp(qb, qn); } }       // a fine turno
    identify(now);
    sendNodeInfo(now);
    sendTimeBeacon(now);
    sendTimeBeacon10(now);
  }
  // c'e' un turno in corso (si e' sentito un pacchetto negli ultimi 1,5 s) o un pacchetto da ripetere: la voce ha la precedenza su tutto il resto
  bool rxOpen(double now) const { return rx_.open() && now - lastRxT_ <= kGapS; }
  bool voiceActive(double now) const { return rxOpen(now) || pendingValid_ || (dlOpen_ && now - dlLastT_ <= kGapS); }
  // Un frame che non e' voce (un MSG o un MSG_ACK dei messaggi di testo, 25/12/2026) sullo stesso canale della voce: solo a voce ferma e a canale libero, e il nodo resta a R5 (la tenuta della
  // voce non si rompe). Trasmissione bloccante come le altre del ripetitore. false = occupato: il motore riprova al giro dopo.
  bool sendOther(const uint8_t* f, size_t n, double now) { if (!radio_ || voiceActive(now) || radio_->busy()) return false; return radio_->send(f, n); }
  uint32_t uplinked() const { return uplinked_; }
  uint32_t downSent() const { return dlSent_; }
  uint32_t downDropped() const { return dlDrop_; }
  // Un frame VOCE arrivato dal reflector (gia' RELAYED): si trasmette cosi' com'e', solo se l'aria e' libera: la radio ha la precedenza, Internet non e' affidabile.
  void downlink(const uint8_t* f, size_t n, double now) {
    Frame fr;
    if (!radio_ || !dec(f, n, &fr) || !fr.relayed) return;
    const bool newTurn = now - netAt_ > kGapS;                                                       // primo pacchetto di un turno da Internet
    netAt_ = now;
    if (fr.v.start && fr.v.si.call[0]) snprintf(netCall_, sizeof netCall_, "%.9s", fr.v.si.call);   // chi parla, da Internet (il nominativo c'e' nei pacchetti START)
    else if (newTurn && !fr.v.start) netCall_[0] = 0;                                                // un turno nuovo senza START ancora sentito: nominativo ignoto
    netRx_++;
    if (rxOpen(now)) { dlDrop_++; dropWhy_ = 1; return; }                                            // si sta ascoltando un turno in aria: la radio ha la precedenza
    if (pendingValid_) { dlDrop_++; dropWhy_ = 2; return; }                                          // il nodo sta per ripetere un pacchetto
    if (radio_->busy()) { dlDrop_++; dropWhy_ = 3; return; }                                         // canale occupato
    dropWhy_ = 0;
    radio_->send(f, n);
    if (!dlOpen_) noteTurn(now);                                            // un turno da Internet che comincia
    dlSent_++; dlLastT_ = now; dlOpen_ = !fr.v.last;
    if (fr.v.last) idn_.turnEnded(now);
  }
  const char* rxCall() const { return rx_.call(); }
  // Per l'OLED del nodo (09/12/2026): da dove arriva la voce e che cosa sta ripetendo il nodo
  bool radioTurn(double now) const { return rxOpen(now); }                                       // un turno sentito in aria
  bool netTurn(double now) const { return now - netAt_ <= kGapS; }                                // un turno arrivato da Internet (anche se poi non si e' potuto trasmettere)
  bool netSending(double now) const { return dlOpen_ && now - dlLastT_ <= kGapS; }               // e il nodo lo sta trasmettendo in radio
  uint32_t netReceived() const { return netRx_; }                                                // pacchetti arrivati da Internet
  int dropWhy() const { return dropWhy_; }                                                       // perche' l'ultimo pacchetto da Internet non e' stato trasmesso: 1 si ascolta un turno in aria, 2 un pacchetto in coda, 3 canale occupato
  const char* netCall() const { return netCall_; }                                               // l'ultimo che ha parlato da Internet
  const char* txCall(double now) const { return owner_ ? rx_.call() : (netSending(now) ? netCall_ : ""); }   // il turno che il nodo sta trasmettendo (ripetuto dall'aria o da Internet)
  double lastRssi() const { return lastRssi_; }
  uint32_t rxPackets() const { return rxPackets_; }
  uint32_t dupPackets() const { return dupPackets_; }
  uint32_t lostPackets() const { return lostPackets_; }

  // Un frame NODO sentito sul canale di incontro: nominativo e frequenza di lavoro dell'altro nodo.
  void nodeSeen(const char* call, long freqHz, double now) {
    for (int i = 0; i < nSeen_; i++) if (strcmp(seen_[i].call, call) == 0) { seen_[i].freqHz = freqHz; seen_[i].t = now; return; }
    if (nSeen_ >= kMaxSeen) { for (int i = 1; i < nSeen_; i++) seen_[i - 1] = seen_[i]; nSeen_--; }
    snprintf(seen_[nSeen_].call, 10, "%s", call); seen_[nSeen_].freqHz = freqHz; seen_[nSeen_].t = now; nSeen_++;
  }
  // quanti nodi sentiti di recente stanno su un canale che si sovrappone al mio (se > 0 il nodo non ripete: lo si segnala al sysop)
  int conflicts(double now, char (*names)[10] = nullptr, int cap = 0) const {
    char tmp[kMaxSeen][10];
    return vs::conflicts(freqHz_, seen_, nSeen_, now, names ? names : tmp, names ? cap : kMaxSeen);
  }
  uint32_t relayedPackets() const { return relayed_; }
  uint32_t permitCopies() const { return permit_; }                        // START-only ripetuti come via libera con la ripetizione spenta
  uint32_t identifications() const { return idCount_; }
  bool relaySilent() const { return silent_; }
  bool relayOwner() const { return owner_; }

 private:
  struct Pending { uint8_t b[kMaxFrame]; size_t n = 0; double due = 0, firstTry = 0; bool election = false, permit = false; };

  void onFrame(const uint8_t* b, size_t n, double rssi, double snr, double now) {
    Frame fr;
    if (!dec(b, n, &fr)) {
      if (vd::isParity(b, n)) return;                                     // la parita' XOR (09/12/2026): il nodo NON la ripete e non la porta in rete (l'aria dei ripetitori non basta: 5 pacchetti + 5 copie ogni 1,92 s); la usa chi sente chi parla direttamente
      mesh::NodeInfoFrame ni;
      if (mesh::decodeNodeInfo(b, n, &ni)) { if (strcmp(ni.call, call_) != 0) nodeSeen(ni.call, static_cast<long>(ni.serviceKhz) * 1000L, now); return; }     // un altro nodo si presenta (NODO 14/8): nominativo e frequenza per il controllo dei conflitti
      if (sink_) sink_->onOtherFrame(b, n, rssi, snr, now); return; }      // non e' voce standard (per esempio un TESTO): a chi lo vuole
    lastRssi_ = rssi;
    Event ev[4];
    const int k = rx_.feed(b, n, now, ev, 4);
    const bool dup = handleEvents(ev, k, now);
    if (!dup && !fr.relayed && !fr.radioOnly && up_) {
      bool turn = false; for (int i = 0; i < k; i++) if (ev[i].type == EvType::Turn) turn = true;
      qual_.onPacket(fr.v.seq, fr.v.last, turn, rssi, true, snr, radio_->crcErrors(), now);       // il rapporto di ricezione per il reflector (come la v2)
      up_->voiceUp(b, n); uplinked_++; }       // l'originale sentito in aria va al ponte (salvo «solo radio»); le copie RELAYED no (le ha gia' mandate chi ha sentito l'originale)
    if (!relayOn_ && !fr.relayed && !dup && fr.v.start && fr.v.seq == 0 && fr.v.audioLen == 0) permitCopy(b, n, now);       // via libera della sveglia (docs/talk-permit-dmr-v3.md): anche senza ripetizione radio, lo START-only si ripete una volta
    if (relayOn_ && (!dup || fr.relayed)) nodeRelay(fr, b, n, rssi, now);        // anche la copia ripetuta di un pacchetto gia' sentito dice «un altro nodo ripete questo turno»: chi non e' il ripetitore tace (con i pacchetti brevi la copia finisce prima che scada l'attesa)
    lastRxT_ = now;
  }
  // gli eventi del ricevitore di turni; ritorna true se il pacchetto era una copia doppia
  bool handleEvents(const Event* ev, int k, double now) {
    bool dup = false;
    for (int i = 0; i < k; i++) {
      switch (ev[i].type) {
        case EvType::Turn: noteTurn(now); silent_ = false; owner_ = false; pendingValid_ = false; relayedAtTurnStart_ = relayed_; break;
        case EvType::Audio: rxPackets_++; break;
        case EvType::Dup: dup = true; dupPackets_++; break;
        case EvType::End:
          lostPackets_ += static_cast<uint32_t>(ev[i].lost);
          if (owner_ || relayed_ > relayedAtTurnStart_) idn_.turnEnded(now);
          owner_ = false; silent_ = false; pendingValid_ = false;
          break;
      }
    }
    return dup;
  }
  // Elezione per ritardo di qualita' al primo pacchetto sentito, poi tutto il turno; un RELAYED sentito durante l'attesa (o prima) fa tacere per il resto del turno.
  void nodeRelay(const Frame& fr, const uint8_t* b, size_t n, double rssi, double now) {
    if (fr.relayed) {                                              // un altro nodo ripete questo turno
      if (!owner_) { silent_ = true; pendingValid_ = false; }
      return;
    }
    if (silent_ || conflicts(now) > 0) return;
    if (pendingValid_) return;                                     // un pacchetto alla volta
    const double margin = rssi - sensitivityDbm(5);
    pending_.n = relayCopy(b, n, pending_.b, sizeof pending_.b);
    if (!pending_.n) return;
    pending_.election = !owner_; pending_.permit = false;
    pending_.due = now + (owner_ ? kRelayOwnerDelayS : electionDelayS(margin));
    pending_.firstTry = pending_.due;
    pendingValid_ = true;
  }
  // Con la ripetizione radio -> radio SPENTA il nodo non manda copie in aria; ma la mobile che lo ha appena svegliato ha bisogno di sapere che e' stata ricevuta. Lo START-only (22 byte, nessun audio, seq 0) si
  // ripete quindi UNA volta con RELAYED (circa 0,03 s di aria): e' il «via libera». L'audio no. Non conta come turno ripetuto (niente identificazione, niente proprieta' del turno).
  void permitCopy(const uint8_t* b, size_t n, double now) {
    if (pendingValid_) return;
    pending_.n = relayCopy(b, n, pending_.b, sizeof pending_.b);
    if (!pending_.n) return;
    pending_.election = false; pending_.permit = true; pending_.due = now + kRelayOwnerDelayS; pending_.firstTry = pending_.due; pendingValid_ = true;
  }
  void firePending(double now) {
    if (!pendingValid_ || now < pending_.due) return;
    if (radio_->busy()) {                                          // qualcuno sta trasmettendo: chi aspettava l'elezione rinuncia, chi e' il ripetitore riprova per poco
      if (pending_.election) { silent_ = true; pendingValid_ = false; }
      else if (now - pending_.firstTry > kRelayCadRetryS) pendingValid_ = false;
      else pending_.due = now + 0.01;
      return;
    }
    radio_->send(pending_.b, pending_.n);
    if (pending_.permit) { permit_++; pendingValid_ = false; return; }       // via libera: non e' una ripetizione del turno
    relayed_++; owner_ = true; pendingValid_ = false;
  }
  void sendNodeInfo(double now) {
    if (niDue_ < 0 || now < niDue_ || voiceActive(now) || radio_->busy()) return;
    niDue_ = -1;
    uint8_t ni[16];
    uint8_t h = 0; for (const char* p = call_; *p; p++) h = static_cast<uint8_t>(h * 31 + static_cast<uint8_t>(*p));
    const size_t nl = mesh::encNodeInfo(ni, sizeof ni, call_, h, static_cast<uint32_t>(freqHz_ / 1000), 0);
    if (nl) radio_->send(ni, nl);
  }
  // BEACON con l'ora (mesh_group.h, 16 byte): l'UTC dell'inizio della trasmissione, l'incertezza e i salti dalla sorgente. Le mobili in ascolto sul gradino della voce lo adottano
  // con le regole dei BEACON (beacon_time.h). Non esce con un turno aperto o un pacchetto da ripetere, ne' a canale occupato; si ritenta al giro dopo.
  void sendTimeBeacon(double now) {
    if (!time_ || timeEveryS_ <= 0 || now < timeDue_ || voiceActive(now) || radio_->busy()) return;
    uint64_t u = 0; uint16_t sg = 0; uint8_t hp = 0;
    timeDue_ = now + 1.0;                                                // se non c'e' un'ora si riguarda fra poco
    if (!time_->timeNow(&u, &sg, &hp)) return;
    uint8_t f[18];
    const size_t n = mesh::encBeaconTime(f, sizeof f, call_, u, sg, hp);
    if (!n) return;
    radio_->send(f, n);
    timeSent_++; timeDue_ = now + timeEveryS_;
  }
  // Il BEACON con l'ora a R10 (flag time10): una volta per periodo (come quello a R5, di base 10 minuti), a canale libero, mai con la voce in corso. Le mobili in voce diretta a riposo
  // ascoltano a R10 e non sentono il R5. REGOLA DI TEMPO DEI NODI, diversa da quella delle mobili (la ricerca delle mobili usa gli slot 0-8 s del ciclo da 10 s, vedi vd::kNodeWindowS):
  // il nodo parte solo negli ULTIMI 2 s di un ciclo da 10 s, nel ciclo del periodo scelto dall'hash del SUO nominativo (con «/N» e un sale) e a un istante della finestra anch'esso
  // dal nominativo. Cosi' «IU5HJU/N» e la mobile «IU5HJU» non si sovrappongono mai, anche se i loro slot vengono dallo stesso nominativo; due nodi si sovrappongono solo con lo stesso hash.
  // Serve un'ora valida (il BEACON la porta). Canale a R10 occupato: ritenta nella finestra del ciclo dopo, al massimo 4 volte.
  void noteTurn(double now) { turnAt_[turnN_++ % kTurnLog] = now > 0 ? now : 1e-3; }          // gli ultimi kTurnLog inizi di turno (radio o Internet)
  void sendTimeBeacon10(double now) {
    if (!time_ || !time10On_ || timeEveryS_ <= 0 || voiceActive(now)) return;      // NIENTE CAD qui: questa funzione gira a ogni giro e il CAD interrompe la ricezione (12/12/2026: il nodo era sordo, «sentiti in aria 0»)
    uint64_t u = 0; uint16_t sg = 0; uint8_t hp = 0;
    if (!time_->timeNow(&u, &sg, &hp)) return;
    const uint64_t cyc = u / 10000u; const double ph = static_cast<double>(u % 10000u) / 1000.0;
    const uint32_t cycles = timeEveryS_ >= 10.0 ? static_cast<uint32_t>(timeEveryS_ / 10.0) : 1u;
    const uint32_t h = nodeHash();
    if (cyc % cycles == h % cycles && cyc != t10Armed_) {                                                         // e' il ciclo di questo nodo: da qui si prova
      t10Armed_ = cyc; t10Want_ = true; t10Tries_ = 0;
      if (t10SkipTurns_ > 0 && recentTurns(now) >= t10SkipTurns_) { t10Want_ = false; time10Skipped_++; }     // molta voce nel periodo: le mobili sentono gia' il R5, il R10 si salta
    }
    const double off = vd::kNodeWindowS + 0.1 + static_cast<double>((h >> 8) % 4u) * 0.1;                        // 8,1-8,4 s dentro il ciclo
    if (!t10Want_ || cyc == t10Last_ || ph < off || ph >= off + kTime10TxWindowS) return;
    if (radio_->busy()) return;                                           // il CAD a R5 solo dentro la finestra (0,1 s): se c'e' un pacchetto in arrivo si riprova al giro dopo, nella stessa finestra
    t10Last_ = cyc;
    const int e = radio_->enterRung(kTime10Rung);
    if (e < 0) { t10Want_ = false; return; }                             // la radio non cambia gradino: niente beacon a R10
    if (e == 0) { time10Busy_++; if (++t10Tries_ >= 4) t10Want_ = false; return; }
    if (time_->timeNow(&u, &sg, &hp)) { uint8_t f[18]; const size_t n = mesh::encBeaconTime(f, sizeof f, call_, u, sg, hp); if (n) { radio_->send(f, n); time10Sent_++; } }       // l'ora si legge dopo il CAD: e' quella dell'inizio della trasmissione
    radio_->leaveRung();
    t10Want_ = false;
  }
  // Il BEACON con l'ora a R10 del nodo A RIPOSO (17/12/2026): il nodo e' gia' a R10 e il ciclo dei nodi (`loop`) non gira, quindi il BEACON non usciva e gli altri nodi a R10 (che segnalano la doppia copertura)
  // e le mobili in Dati non lo sentivano. Stessa regola di tempo di sendTimeBeacon10 (ultimi 2 s di un ciclo da 10 s, nel ciclo del periodo scelto dall'hash del nominativo, istante dentro la finestra), ma SENZA
  // uscita di gradino: se e' il momento ritorna il frame da trasmettere subito (0 = non ora). `channelBusy`: canale occupato (si riprova nella finestra del ciclo dopo, al massimo 4 volte).
 public:
  size_t timeBeacon10AtRest(double now, bool channelBusy, uint8_t* out, size_t cap) {
    (void)now;
    if (!time_ || !time10On_ || timeEveryS_ <= 0) return 0;
    uint64_t u = 0; uint16_t sg = 0; uint8_t hp = 0;
    if (!time_->timeNow(&u, &sg, &hp)) return 0;
    const uint64_t cyc = u / 10000u; const double ph = static_cast<double>(u % 10000u) / 1000.0;
    const uint32_t cycles = timeEveryS_ >= 10.0 ? static_cast<uint32_t>(timeEveryS_ / 10.0) : 1u;
    const uint32_t h = nodeHash();
    if (cyc % cycles == h % cycles && cyc != t10Armed_) { t10Armed_ = cyc; t10Want_ = true; t10Tries_ = 0; }
    const double off = vd::kNodeWindowS + 0.1 + static_cast<double>((h >> 8) % 4u) * 0.1;
    if (!t10Want_ || cyc == t10Last_ || ph < off || ph >= off + kTime10TxWindowS) return 0;
    if (channelBusy) { time10Busy_++; if (++t10Tries_ >= 4) t10Want_ = false; return 0; }
    t10Last_ = cyc; t10Want_ = false;
    const size_t n = mesh::encBeaconTime(out, cap, call_, u, sg, hp);
    if (n) time10Sent_++;
    return n;
  }
 private:
  // l'hash del nominativo del NODO (con l'eventuale /N e un sale): non e' quello delle mobili (vd::Session::callHash)
  uint32_t nodeHash() const { uint32_t h = 2166136261u ^ 0x4E4F4445u; for (const char* c = call_; *c; c++) { char x = *c; if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32); h = (h ^ static_cast<uint8_t>(x)) * 16777619u; } return h ^ (h >> 15); }
  // identificazione col nominativo /N: a fine conversazione (30 s) e ogni 10 minuti di attivita', solo a canale libero
  void identify(double now) {
    if (forceId_) idWhy_ = !idOn_ ? 1 : voiceActive(now) ? 2 : radio_->busy() ? 3 : 0;         // perche' l'identificativo a mano non esce (per il log del nodo)
    if (!idOn_ || (!forceId_ && !idn_.due(now)) || voiceActive(now) || radio_->busy()) return;
    uint8_t f[200];
    const size_t len = mesh::encTesto(f, sizeof f, call_, pos_, static_cast<uint8_t>(idCount_ & 0xFF), "NODO", 4);
    if (!len) return;
    radio_->send(f, len);
    niDue_ = now + 0.5;                                            // poco dopo, il frame NODO (14/8) con la frequenza: gli altri nodi controllano se si sovrappone alla loro
    idn_.done(now); idCount_++; forceId_ = false;
  }

  static constexpr int kTurnLog = 64;
  double turnAt_[kTurnLog] = {0}; uint32_t turnN_ = 0, time10Skipped_ = 0; unsigned t10SkipTurns_ = 3;
  TimeSource* time_ = nullptr; double timeEveryS_ = 600.0, timeDue_ = 0; uint32_t timeSent_ = 0, time10Sent_ = 0, time10Busy_ = 0, t10Tries_ = 0; uint64_t t10Armed_ = 0, t10Last_ = 0; bool t10Want_ = false, time10On_ = true;
  RadioPort* radio_ = nullptr;
  FrameSink* sink_ = nullptr;
  VoiceUplink* up_ = nullptr;
  rq::Tracker qual_;
  uint32_t uplinked_ = 0, dlSent_ = 0, dlDrop_ = 0;
  double dlLastT_ = -1e9, niDue_ = -1;
  bool dlOpen_ = false, relayOn_ = true, idOn_ = true, forceId_ = false;
  int idWhy_ = 0;
  double netAt_ = -1e9; uint32_t netRx_ = 0; int dropWhy_ = 0;
  char netCall_[10] = "";
  long freqHz_ = 0;
  char call_[10] = "";
  uint8_t pos_[7] = {0};
  TurnRx rx_;
  double lastRxT_ = -1e9, lastRssi_ = 0;
  uint32_t rxPackets_ = 0, dupPackets_ = 0, lostPackets_ = 0;
  Pending pending_;
  bool pendingValid_ = false, silent_ = false, owner_ = false;
  uint32_t relayed_ = 0, permit_ = 0, relayedAtTurnStart_ = 0, idCount_ = 0;
  NodoSeen seen_[kMaxSeen];
  int nSeen_ = 0;
  Identification idn_;
};

}  // namespace vs
}  // namespace v3
