// GPS della T-Beam V1.2 (u-blox, 9600 baud, frasi NMEA una al secondo): porta di src/gps.{h,cpp} della v2. L'interprete NMEA e' in nmea.h (provato sul PC);
// qui ci sono la seriale e l'alimentazione (ALDO3 del PMU). Sulla T3 non c'e' il GPS e tutto e' neutro. Dal 20/12/2026 ACCESO di base sul T-Beam (la posizione automatica non deve dipendere dal telefono); `GPS OFF` lo spegne e si ricorda.
// STUDIO: mai provato su una scheda.
#pragma once
#include <Arduino.h>

#include "board.h"
#include "nmea.h"
#include "pps.h"
#include "gps_probe.h"
#include "pmu.h"

// Impulso al secondo: l'interrupt annota solo il millis() del fronte; l'abbinamento con la frase RMC lo fa il loop (pps.h).
#if defined(BOARD_TBEAM_V12)
static volatile uint32_t gpsPpsAtMs = 0;
static volatile uint32_t gpsPpsEdges = 0;
static void IRAM_ATTR gpsOnPps() { gpsPpsAtMs = millis(); gpsPpsEdges = gpsPpsEdges + 1; }
#endif

class GpsBoard {
 public:
  // Accende il GPS (solo se la scheda lo ha) e apre la seriale. Con enabled=false lo spegne.
  // startBaud: l'ultima velocita' con cui il GPS ha parlato (salvata dal chiamante); 9600 se non si sa. Se non e' piu' quella giusta la ricerca (probeStep) la ritrova.
  void begin(bool enabled, uint32_t startBaud = 9600) {
#if defined(BOARD_TBEAM_V12)
    if (!enabled) { if (active_) { if (ppsAttached_ && pins::kGpsPps >= 0) detachInterrupt(digitalPinToInterrupt(pins::kGpsPps)); pmuGpsPower(false); Serial1.end(); } active_ = false; return; }
    if (active_) return;
    pmuGpsPower(true);
    Serial1.setRxBufferSize(2048);                              // come la v2: durante un invio il loop non legge e il GPS manda circa 500 byte al secondo
    Serial1.begin(v3::GpsProbe::baud(baudIdx_), SERIAL_8N1, pins::kGpsRx, pins::kGpsTx);  // il TX va indicato (il predefinito della UART1 e' la memoria flash)
    active_ = true;
    lastLogMs_ = millis();
    baudIdx_ = v3::GpsProbe::indexOf(startBaud); baudFound_ = false; ubxTried_ = false; probe_.reset(); probeSinceMs_ = millis(); charsRead_ = 0;
    ppsAttached_ = false;                                       // l'interrupt del PPS si aggancia solo dopo la prima frase NMEA valida (vedi loop): la v2 non lo aveva e li' il GPS andava
    Serial.printf("[gps] acceso: seriale a %lu baud su GPIO%d, in attesa dei satelliti\n", static_cast<unsigned long>(v3::GpsProbe::baud(baudIdx_)), pins::kGpsRx);
#else
    (void)enabled;
#endif
  }
  // Da chiamare spesso: legge i caratteri e scrive lo stato sulla seriale ogni 10 s (come la v2)
  void loop(uint32_t nowMs) {
#if defined(BOARD_TBEAM_V12)
    if (!active_) return;
    { const uint32_t e = gpsPpsEdges; if (e != seenEdges_) { seenEdges_ = e; pps_.edge(gpsPpsAtMs); } }          // nuovo impulso dall'interrupt
    while (Serial1.available() > 0) {
      const char c = static_cast<char>(Serial1.read());
      charsRead_++;
      probe_.feed(static_cast<uint8_t>(c));
      if (parser_.feed(c)) {
        if (parser_.fix().valid) { lastFixMs_ = nowMs; everFixed_ = true; }
        if (parser_.fix().timeValid && parser_.fix().utcMs != lastUtcMs_) {                                       // nuova ora dalla RMC
          lastUtcMs_ = parser_.fix().utcMs; newTime_ = true;
          uint32_t pat = 0;
          if (pps_.pair(nowMs, &pat)) { utcAtMs_ = pat; utcPps_ = true; }                                         // con il PPS: l'ora e' quella dell'impulso
          else { utcAtMs_ = nowMs; utcPps_ = false; }
        }
      }
    }
    probeStep(nowMs);
    // PPS (solo V3, GPIO37 «da confermare sullo schema»): agganciato SOLO quando la seriale funziona. Un ingresso che non e' collegato, con un interrupt sul fronte, puo' scattare di continuo e rubare tempo
    // alla CPU: nella v2, dove il PPS non c'era, il GPS del T-Beam con NEO-6M andava (20-21/12/2026).
    if (!ppsAttached_ && parser_.sentences() > 0 && pins::kGpsPps >= 0) { pinMode(pins::kGpsPps, INPUT); attachInterrupt(digitalPinToInterrupt(pins::kGpsPps), gpsOnPps, RISING); ppsAttached_ = true; Serial.println("[gps] frasi valide: aggancio il PPS"); }
    const bool fix = hasFix(nowMs);
    if (fix != lastHadFix_) {
      lastHadFix_ = fix;
      if (fix) Serial.printf("[gps] FIX: %.5f, %.5f, %u satelliti\n", parser_.fix().latE7 / 1e7, parser_.fix().lonE7 / 1e7, static_cast<unsigned>(parser_.fix().sats));
      else Serial.println("[gps] fix perso: si usa la posizione del telefono");
      lastLogMs_ = nowMs;
    }
    if (nowMs - lastLogMs_ >= 10000) {
      lastLogMs_ = nowMs;
      // con il fix non si scrive piu' niente ogni 10 s (21/12/2026: riempiva il registro senza dire nulla di nuovo): restano la riga di FIX preso e quella di fix perso; il fix si vede sull'OLED e con `GPS`
      if (fix) {}
      else if (charsRead_ == 0) Serial.println("[gps] nessun dato dalla seriale: controlla l'alimentazione del GPS (ALDO3) e il cavo");
      else { Serial.printf("[gps] nessun fix (satelliti %u, frasi lette %u, errori %u, caratteri %u a %u baud; primi byte: %s): serve il cielo aperto, il primo fix puo' richiedere alcuni minuti\n",
                         static_cast<unsigned>(parser_.fix().sats), static_cast<unsigned>(parser_.sentences()), static_cast<unsigned>(parser_.checksumErrors()), static_cast<unsigned>(charsRead_), static_cast<unsigned>(baud()), probe_.firstBytesHex()); }
    }
#else
    (void)nowMs;
#endif
  }
  // Ogni 6 s (porta della v2, 25/11/2026): se arrivano byte ma nessuna frase NMEA valida, si dice cosa arriva e si prova a rimediare: se il modulo parla in UBX gli si chiede (solo in RAM) di
  // mandare anche NMEA, altrimenti si prova un'altra velocita'. Con una frase valida si smette.
  void probeStep(uint32_t nowMs) {
#if defined(BOARD_TBEAM_V12)
    if (baudFound_) return;
    if (parser_.sentences() > 0) { baudFound_ = true; Serial.printf("[gps] frasi NMEA valide a %lu baud\n", static_cast<unsigned long>(v3::GpsProbe::baud(baudIdx_))); return; }
    if (nowMs - probeSinceMs_ < 6000) return;
    probeSinceMs_ = nowMs;
    if (probe_.bytes() == 0) return;                           // niente byte: lo dice gia' il registro dello stato (alimentazione o cavo)
    Serial.printf("[gps] arrivano byte (%lu, '$' %lu, UBX %s) ma nessuna frase valida a %lu baud; primi byte: %s\n", static_cast<unsigned long>(probe_.bytes()), static_cast<unsigned long>(probe_.dollars()),
                  probe_.sawUbx() ? "si" : "no", static_cast<unsigned long>(v3::GpsProbe::baud(baudIdx_)), probe_.firstBytesHex());
    const v3::GpsProbe::Action a = probe_.decide(parser_.sentences(), parser_.checksumErrors(), ubxTried_);
    if (a == v3::GpsProbe::Action::SendUbxEnableNmea) {
      ubxTried_ = true;
      uint8_t cmd[32]; const size_t n = v3::buildUbxCfgPrt(v3::GpsProbe::baud(baudIdx_), cmd);
      Serial1.write(cmd, n);
      Serial.println("[gps] il modulo parla in UBX: gli chiedo di mandare anche le frasi NMEA (solo in RAM, non si salva)");
      probe_.reset();
    } else if (a == v3::GpsProbe::Action::NextBaud) {
      baudIdx_ = (baudIdx_ + 1) % v3::GpsProbe::kBauds; ubxTried_ = false;
      Serial1.updateBaudRate(v3::GpsProbe::baud(baudIdx_));
      Serial.printf("[gps] provo %lu baud\n", static_cast<unsigned long>(v3::GpsProbe::baud(baudIdx_)));
      probe_.reset();
    }
#else
    (void)nowMs;
#endif
  }
  bool present() const {
#if defined(BOARD_TBEAM_V12)
    return true;
#else
    return false;
#endif
  }
  // Ora UTC della frase RMC piu' recente, una sola volta per frase: utcMs (Unix, ms) e il millis() della scheda al momento in cui e' stata letta. false se non c'e' niente di nuovo.
  // *pps: true se l'ora e' agganciata a un impulso al secondo regolare (incertezza di pochi ms), false se e' solo l'ora NMEA (qualche centinaio di ms).
  bool takeTime(uint64_t* utcMs, uint32_t* atMs, bool* pps) {
    if (!newTime_) return false;
    newTime_ = false;
    *utcMs = lastUtcMs_; *atMs = utcAtMs_; *pps = utcPps_;
    return true;
  }
  bool ppsRegular() const { return pps_.regular(); }
  uint32_t ppsCount() const { return pps_.count(); }
  bool active() const { return active_; }
  bool hasFix(uint32_t nowMs) const { return active_ && everFixed_ && parser_.fix().valid && static_cast<int32_t>(nowMs - lastFixMs_) <= static_cast<int32_t>(v3::kGpsMaxAgeMs); }
  uint8_t satellites() const { return parser_.fix().sats; }
  uint32_t baud() const { return v3::GpsProbe::baud(baudIdx_); }
  bool baudConfirmed() const { return baudFound_; }                  // almeno una frase NMEA valida a questa velocita': si puo' ricordare
  const char* firstBytesHex() const { return probe_.firstBytesHex(); }       // i primi byte ricevuti a questa velocita' («24 47 4E ...» = NMEA, B5 62 = UBX, altro = velocita' sbagliata)
  bool ubxSeen() const { return probe_.sawUbx(); }
  uint32_t charsRead() const { return charsRead_; }                  // caratteri arrivati dal GPS (0 = nessun dato dalla seriale)
  uint32_t sentencesRead() const { return parser_.sentences(); }
  int32_t latE7() const { return parser_.fix().latE7; }
  int32_t lonE7() const { return parser_.fix().lonE7; }

 private:
  bool active_ = false, everFixed_ = false, lastHadFix_ = false;
  v3::NmeaParser parser_;
  bool ppsAttached_ = false;
  v3::GpsProbe probe_; size_t baudIdx_ = 0; bool baudFound_ = false, ubxTried_ = false; uint32_t probeSinceMs_ = 0;
  uint32_t lastFixMs_ = 0, lastLogMs_ = 0, charsRead_ = 0, utcAtMs_ = 0;
  uint64_t lastUtcMs_ = 0;
  bool newTime_ = false, utcPps_ = false;
  v3::PpsTracker pps_;
  uint32_t seenEdges_ = 0;
};
