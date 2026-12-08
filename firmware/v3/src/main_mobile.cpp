// Firmware V3, scheda MOBILE COMPLETA: telefono -> ponte -> mezzo -> radio vera, e radio -> ponte -> telefono. STUDIO: mai eseguito su una scheda.
// Il telefono si collega con il Bluetooth LE (sempre acceso), con l'app Android VoLoRa-V3.apk (app/, docs/app-android.md): protocollo di comandi ed eventi in docs/ble-telefono.md.
// Il Wi-Fi della scheda, la pagina per iPhone e il WebSocket sono stati TOLTI il 03/12/2026 (RAM e flash).
// Nucleo: src/live_bridge.h (ponte collegato al mezzo), src/medium.h (stazione), src/radio_board.h (driver RadioLib).
// Il buffer e' il telefono: la scheda tiene 8 blocchi da 1 kB e li chiede a richiesta (E_PULL); nessuna microSD. Gli oggetti dalla radio si accettano solo col telefono collegato.
// Seriale a 115200 baud: CALL, FREQ, GPS, TCXO, ORA, BOOST, IOF, DISPLAY, LOG, STATO.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <SPI.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "cmd_out.h"
#define Serial vl3Out                              // da qui in poi tutto quello che il progetto scrive passa da CmdOut: seriale e, per i comandi dal Bluetooth (C_CMD), anche il buffer che va all'app

#include "battery_board.h"
#include "clock.h"
#include "display_oled.h"
#include "freq.h"
#include "gps_board.h"
#include "position.h"
#include "texts.h"
#include "send_phase.h"
#include "live_bridge.h"
#include "menu.h"
#include "menu_v3.h"
#include "mode_handoff.h"
#include "pmu.h"
#include "radio_board.h"
#include "voice_direct_board.h"                   // voce diretta V3: terzo modo (solo con -DVL3_VOICE_V2)
#include "voice_std_board.h"                      // voce standard V3 (Codec2 3200 bloccato): guscio del mobile: quarto modo «Voce STD» (solo con -DVL3_VOICE_V2)
#include "testlog.h"
#include "voice_v2.h"                             // voce V2 (solo con -DVL3_VOICE_V2, ambienti mobile_voce_*)
#include "key_beep.h"                              // suono dei tasti nel modo Dati

using namespace v3;
using namespace v3::img;

#ifndef LCR_VERSION
#define LCR_VERSION "dev"
#endif
// Disposizione dello schermo: B (scelta dell'autore). La A e la C sono conservate in display_model.h: per riprenderle compilare con -DVL3_DISPLAY_LAYOUT=A (o C) (docs/display-v3.md)
#ifndef VL3_DISPLAY_LAYOUT
#define VL3_DISPLAY_LAYOUT B
#endif
static bool kTcxo = false;                    // il TCXO non si legge dalla scheda: lo dichiara chi sa di averlo (TCXO ON, salvato); senza, R12-R14 non si annunciano (docs/confronto-datasheet.md)
constexpr size_t kRxMax = 32768;              // oggetti dalla radio: fino a 32 kB (RAM della scheda)

static const char* kService = "c49a1433-9f1b-4af8-9826-951953e47edb";
static const char* kCmd = "c49a1434-9f1b-4af8-9826-951953e47edb";
static const char* kDataIn = "c49a1435-9f1b-4af8-9826-951953e47edb";
static const char* kEvt = "c49a1436-9f1b-4af8-9826-951953e47edb";
static const char* kDataOut = "c49a1437-9f1b-4af8-9826-951953e47edb";

// ---------------------------------------------------------------- coda fra i callback del BLE (altro task) e il ciclo principale
struct Frame { uint8_t kind; uint8_t len; uint8_t d[250]; };      // kind: 0 comando, 1 dati, 2 Bluetooth collegato, 3 Bluetooth scollegato, 4 WebSocket collegato, 5 WebSocket scollegato
// La coda sta sullo heap, grande secondo il modo (04/12/2026): 12 posti in modo Voce (la RAM e' al limite), 24 in modo Dati (le immagini arrivano a raffiche dal telefono: con 12 posti si perdevano pezzi
// e l'invio restava fermo). Si crea in setup() prima del Bluetooth.
static Frame* queue = nullptr;
static int kQueue = 24;
static volatile int qHead = 0, qTail = 0;
static volatile uint32_t qDropped = 0;
static portMUX_TYPE qMux = portMUX_INITIALIZER_UNLOCKED;

static void push(uint8_t kind, const uint8_t* d, size_t n) {
  if (!queue || n > sizeof(queue[0].d)) { qDropped++; return; }
  portENTER_CRITICAL(&qMux);
  const int next = (qHead + 1) % kQueue;
  if (next == qTail) { qDropped++; portEXIT_CRITICAL(&qMux); return; }
  queue[qHead].kind = kind;
  queue[qHead].len = static_cast<uint8_t>(n);
  if (n) memcpy(queue[qHead].d, d, n);
  qHead = next;
  portEXIT_CRITICAL(&qMux);
}
static bool pop(Frame* out) {
  bool ok = false;
  portENTER_CRITICAL(&qMux);
  if (queue && qTail != qHead) { *out = queue[qTail]; qTail = (qTail + 1) % kQueue; ok = true; }
  portEXIT_CRITICAL(&qMux);
  return ok;
}

// ---------------------------------------------------------------- collegamento col telefono: Bluetooth LE (Android, app VoLoRa-V3.apk)
static NimBLECharacteristic* chEvt = nullptr;
static NimBLECharacteristic* chDataOut = nullptr;
static uint32_t passkey = 0;
static bool bleLink = false;                             // un telefono e' collegato via Bluetooth
static bool bleConnected = false;                        // (nome storico) un telefono e' collegato, in uno dei due modi

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, ble_gap_conn_desc*) override { push(2, nullptr, 0); }
  void onDisconnect(NimBLEServer*) override { push(3, nullptr, 0); NimBLEDevice::startAdvertising(); }
  uint32_t onPassKeyRequest() override { return passkey; }
  void onAuthenticationComplete(ble_gap_conn_desc* desc) override { Serial.printf("[ble] accoppiamento %s\n", desc->sec_state.encrypted ? "completato (cifrato)" : "NON cifrato"); }
};
class CmdCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override { const std::string v = c->getValue(); push(0, reinterpret_cast<const uint8_t*>(v.data()), v.size()); }
};
class DataCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override { const std::string v = c->getValue(); push(1, reinterpret_cast<const uint8_t*>(v.data()), v.size()); }
};
static void bleEvt(const uint8_t* d, size_t n) { if (!chEvt) return; chEvt->setValue(d, n); chEvt->notify(); }
static void bleData(const uint8_t* d, size_t n) { if (!chDataOut) return; chDataOut->setValue(d, n); chDataOut->notify(); }


// verso il telefono: solo Bluetooth (il Wi-Fi e il WebSocket sono stati tolti)
static void linkEvt(const uint8_t* d, size_t n) { if (bleLink) bleEvt(d, n); }
static void linkData(const uint8_t* d, size_t n) { if (bleLink) bleData(d, n); }
static const char* linkWord() { return "Bluetooth"; }

static v3::TestLog tlog;
static double nowSec() { return esp_timer_get_time() / 1e6; }

// avviso a tempo sul display (riga 38), come gli avvisi della v2
static char noticeText[24] = "";
static uint32_t noticeUntilMs = 0;
static void setNotice(const char* t) { snprintf(noticeText, sizeof(noticeText), "%.21s", t); noticeUntilMs = millis() + v3::disp::kNoticeMs; }

struct PhoneSink : ble::LiveSink {
  void evt(const uint8_t* d, size_t n) override {
    if (n >= 4 && d[0] == ble::E_DONE) setNotice(d[3] == ble::DONE_DELIVERED ? "CONSEGNATO" : d[3] == ble::DONE_CANCELLED ? "ANNULLATO" : "INVIO FALLITO");
    else if (n >= 4 && d[0] == ble::E_ERR) setNotice(d[3] == ble::ERR_NO_POSITION ? "MANCA LA POSIZIONE" : d[3] == ble::ERR_NO_CALL ? "IMPOSTA NOMINATIVO" : d[3] == ble::ERR_BUSY ? "OCCUPATO" : d[3] == ble::ERR_ASKING ? "CHIEDO IN VOCE..." : d[3] == ble::ERR_ASK_NO ? "RIFIUTATO" : d[3] == ble::ERR_ASK_TIMEOUT ? "NESSUNA RISPOSTA" : "ERRORE DEL TELEFONO");
    if (!bleConnected) return;
    linkEvt(d, n);
  }
  void log(const char* line) override { tlog.add(nowSec(), line); Serial.printf("[prova] %s\n", line); }
  void rxChunk(uint16_t obj, uint32_t off, const uint8_t* d, size_t n) override {
    // dalla radio al telefono: obj(2) offset(3) byte, a pezzi piccoli (MTU minimo 64)
    if (!bleConnected || n > 100) return;
    uint8_t f[105];
    f[0] = obj >> 8; f[1] = obj & 255; f[2] = (off >> 16) & 255; f[3] = (off >> 8) & 255; f[4] = off & 255;
    memcpy(f + 5, d, n);
    linkData(f, 5 + n);
    delay(3);
  }
};
static PhoneSink phone;

// ---------------------------------------------------------------- RAM per gli oggetti che arrivano dalla radio
// I buffer (32 KB + 2 KB) stanno sullo HEAP e si allocano solo in modo Dati (04/12/2026): in modo Voce la RAM serve alla voce V2 (167 KB) e le immagini non ci sono.
static uint8_t* rxBuf = nullptr;
static uint8_t* rxLen = nullptr;
static size_t rxCap = 0;                       // byte del buffer di ricezione (0 = modo Voce: nessun oggetto dalla radio)
static uint16_t rxPieces = 0;
struct RamStore : Store {
  void reset(uint16_t n) override { const size_t cap = rxCap / kPiece; rxPieces = n > cap ? static_cast<uint16_t>(cap) : n; if (rxLen) memset(rxLen, 0, cap); }
  void put(uint16_t i, const uint8_t* d, size_t n) override { if (rxBuf && i < rxPieces && n <= kPiece) { memcpy(rxBuf + static_cast<size_t>(i) * kPiece, d, n); rxLen[i] = static_cast<uint8_t>(n); } }
  size_t get(uint16_t i, uint8_t* out) override { if (!rxBuf || i >= rxPieces) return 0; memcpy(out, rxBuf + static_cast<size_t>(i) * kPiece, rxLen[i]); return rxLen[i]; }
};
static RamStore store;

static BoardRadio radio;
static bool radioOk = false;
static Station* station = nullptr;
static ble::LiveBridge* bridge = nullptr;
static Preferences prefs;
static OledDisplay oled;
static BatteryReader battery;
static GpsBoard gps;
//                  // i cinque testi predeterminati (TEXT1...TEXT5): si impostano dalla seriale e dalle pagine, si salvano
static char fixedLoc[7] = {0};                        // locatore fisso del dispositivo (LOC JN53ml): posizione dei testi inviati senza telefono ne' GPS
// Gruppo di ripetitori e ping-pong (docs/allineamento-mesh.md): S manda l'oggetto con PPGROUP, i ripetitori si armano con PPRELAY, D con PPD. L'oggetto di prova e' generato qui (schema fisso);
// l'oggetto vero dal telefono non e' ancora collegato al ping-pong. Serve un orologio UTC valido su S e sui ripetitori (GPS, telefono o beacon).
static uint8_t* ppObj = nullptr;
static size_t ppObjSize = 0;
static uint16_t ppLayer = 0;
static char ppCalls[8][9];
static int lastPpState = -1;
static void ppFree() { delete[] ppObj; ppObj = nullptr; ppObjSize = 0; }
#if defined(VL3_VOICE_V2)
static v3::vv2::Host* voice = nullptr;                // voce V2 (VoiceNode della v2), radio condivisa con i dati V3
// Con la voce il setup() usa piu' stack (Codec2, I2S, impostazioni della v2): lo stack del loopTask passa da 8 KB (predefinito) a 12 KB, altrimenti "A stack overflow in task loopTask" e riavvio continuo con il nominativo impostato (04/12/2026)
// 20 KB dal 04/12/2026. Con 12 KB il primo PTT dava "Stack canary watchpoint triggered (loopTask)"; con 16 KB ancora (backtrace: tre frame da 4,1 KB uno dentro l'altro, la codifica Codec2, piu' il resto: oltre 16,2 KB di stack usati e non ancora finito).
// Con 20 KB e la coda a 12 posti / registro da 3 KB Codec2 parte (soglia misurata: con 57,6 KB liberi dopo il rilascio del blocco per Codec2 non parte, con 65,8 e 67,8 si')
size_t getArduinoLoopTaskStackSize(void) { return 20480; }
#endif
static bool askFromPhone = false;                  // la richiesta in voce e' partita da un invio del telefono (altrimenti dal menu): serve per dire al telefono come e' finita
static int curMode = 0;                               // modo in uso: 0 Dati, 1 Voce V2, 2 Voce V3 (05/12/2026); si cambia dal menu con un riavvio
static bool voiceV3Mode = false;                      // curMode == 2: voce diretta V3 (audio + Codec2 + radio V3, niente voce V2 ne' immagini)
static char lastPeer[10] = "";                        // l'ultima stazione con cui si e' fatta la voce diretta V3 (salvata: "vlast"), per «Chiama»
#if defined(VL3_VOICE_V2)
static v3::vdb::Board* vboard = nullptr;
static bool voiceStdMode = false;                      // curMode == 3: voce standard V3 (Codec2 3200 bloccato, turni a PTT, tutti in ascolto: docs/voce-standard-v3.md)
static v3::vsb::Board* sboard = nullptr;
static char stdPeer[10] = "";                         // l'ultima stazione sentita parlare in voce standard (per lo schermo)
static v3::KeyBeeper keyBeeper;                       // suono dei tasti nel modo Dati (key_beep.h)
#endif
static bool voiceMode = false;                       // modo Voce (voce V2 + Bluetooth) o Dati (immagini): si cambia dal menu con un riavvio, perche' la RAM del T3 non basta per tutti e due
static int forcedRung = -1;                         // GRADINO: gradino bloccato per gli invii di questa scheda (-1 = negoziazione normale); non si salva
static uint32_t gapMs = 0;                           // pausa fra i frame di una raffica (PROBE e dati), in ms; GAP <ms> la cambia. Di base 0 come prima (con 6 l'invio delle immagini si e' fermato a R10, 04/12/2026): e' un esperimento, non un'impostazione
static uint32_t loopMaxUs = 0;                       // durata massima di un giro del ciclo principale dall'ultimo STATO: se e' lunga, la radio non viene servita in tempo
static bool beaconOn = false;                         // BEACON periodico con l'ora (BEACON ON)
static v3::UtcClock utcClock;                       // ora UTC per i turni: GPS di bordo (T-Beam) o cellulare collegato (C_TIME); vince l'incertezza minore
static char call[13] = "";

// Nome Bluetooth: "VoLoRa-V3 <NOMINATIVO>", cosi' si riconoscono piu' schede (senza nominativo: "VoLoRa-V3"). Cambia con CALL: la scheda si riavvia per annunciarlo.
static String bleName() { return call[0] ? String("VoLoRa-V3 ") + call : String("VoLoRa-V3"); }

static double nowS() { return esp_timer_get_time() / 1e6; }

static bool sendTextNow(const char* text, size_t len);
static void rebuild() {
  if (!call[0]) return;
  delete bridge;
  delete station;
  station = new Station(reinterpret_cast<const uint8_t*>(call), strlen(call), kBoardSx1262, kTcxo, &radio, &store, kWindowFrames, true,
                        kBoardSx1262 ? 0 : static_cast<uint16_t>(1u << 3), radio.frequencyKhz());     // R3 (LoRa 500/SF6) sull'SX1278 vuole l'intestazione implicita: il driver non lo fa
  bridge = new ble::LiveBridge(&phone, station, call, kBoardSx1262, rungMask(kBoardSx1262, kTcxo, radio.frequencyKhz()) & ~(kBoardSx1262 ? 0u : (1u << 3)), &store, rxCap);
  bridge->setObjectsEnabled(rxCap > 0);                                  // modo Voce: niente oggetti (ERR_MODE)
#if defined(VL3_VOICE_V2)
  bridge->setAskHook(+[](const char* dest, uint8_t kind, uint32_t size, void*) -> bool { if (!(voice && voice->ok() && voice->askForData(dest, kind, size, nowS()))) return false; askFromPhone = true; return true; }, nullptr);   // in modo Voce l'invio dal telefono diventa una richiesta in voce al destinatario
#endif
  bridge->setClock(&utcClock);
  bridge->setTextSender([](const char* t, size_t l, void*) { return sendTextNow(t, l); }, nullptr);       // i testi predeterminati stanno nell'app (03/12/2026)
  station->setClock(&utcClock, 0.0);
  station->setBurstGapS(gapMs / 1000.0);
  station->setForcedRung(forcedRung);
  if (beaconOn) station->startBeacon(call, 30.0, nowSec());
  if (bleConnected) bridge->onConnect(); else bridge->onDisconnect();
}

// menu a bordo (menu.h = porta fedele del menu della v2); le voci che nel V3 non esistono ancora non si mostrano
static v3::handoff::AutoReturn autoBack;          // modo Dati aperto da una richiesta in voce: torna alla voce dopo 5 minuti fermi (mode_handoff.h)
static v3::menu::MenuSystem menuSys;               // voci, sottomenu Voce diretta e conferma del cambio di modo (menu_v3.h, provato sul PC)
static v3::menu::ButtonGesture volumeButton(30, 2000);   // volume: breve = (non c'e' ancora la voce), lunga (2 s) = menu
static v3::menu::PttButton pttButton(30);
static uint32_t infoUntilMs = 0;                          // voce "Informazioni": fino a quando mostrarla
static bool volumeArmed = false, pttArmed = false;        // come la v2: un tasto gia' premuto all'accensione non vale
static const char* menuLabels[16];
static bool menuEnabled[16];
static uint8_t menuIds[16];

// ----- display: si costruisce lo stato e si ridisegna se cambia (display_model.h) -----
// distanza fra due blocchi di posizione da 7 byte (locatore o GPS); testo vuoto se una delle due non c'e' o non e' valida
static void distanceText(const uint8_t* mine, bool haveMine, const uint8_t* peer, bool havePeer, char* out, size_t cap) {
  out[0] = 0;
  v3::Position a, b;
  if (haveMine && havePeer && v3::positionFromBlock(mine, a) && v3::positionFromBlock(peer, b)) v3::formatDistance(out, cap, v3::distanceKm(a, b));
}

// il GPS della scheda (T-Beam) va al ponte: con un fix la posizione dell'OFFER e' il GPS, senza torna quella del telefono
// La posizione della scheda in 7 byte (GPS o telefono, altrimenti il locatore fisso): sempre trasmessa. false se nessuna e' nota (7 spazi: locatore vuoto).
static bool posBlock7(uint8_t out[7]) {
  if (bridge && bridge->hasPosition()) { memcpy(out, bridge->positionBlock(), 7); return true; }
  v3::Position p;
  if (fixedLoc[0] && v3::locatorToPosition(fixedLoc, p) && v3::encodePosition(p, out)) return true;
  out[0] = 0; for (int i = 1; i < 7; i++) out[i] = ' ';
  return false;
}
static void feedGps(uint32_t ms) {
  gps.loop(ms);
  { uint64_t u; uint32_t at; bool pps = false;
    if (gps.takeTime(&u, &at, &pps)) { const uint32_t sg = pps ? v3::kClockSigmaBoardGpsPpsMs : v3::kClockSigmaBoardGpsMs; if (utcClock.set(u, v3::ClockSource::BoardGps, sg, at)) tlog.addf(nowSec(), "orologio: GPS di bordo%s, incertezza %u ms", pps ? " con PPS" : "", static_cast<unsigned>(sg)); } }
  static uint32_t lastMs = 0;
  if (!bridge || ms - lastMs < 1000) return;
  lastMs = ms;
  if (gps.hasFix(ms)) {
    v3::Position p; p.valid = true; p.fromGps = true; p.latE7 = gps.latE7(); p.lonE7 = gps.lonE7();
    uint8_t blk[7];
    if (v3::encodePosition(p, blk)) { bridge->setGps(blk); return; }
  }
  bridge->setGps(nullptr);
}

// Fase dell'invio come testo (send_phase.h): la vista si prende dal mittente della Station
static void phaseTextsNow(char* l1, size_t n1, char* l2, size_t n2, int pct) {
  PhaseView v;
  v.sending = station && station->sending();
  if (v.sending) {
    v.phase = station->sendPhase(); v.cur = station->link().rung; v.target = station->sendPhaseTarget();
    v.probeFresh = station->probeFresh(); v.probeRung = station->probeRung(); v.probeRec = station->probeReceived(); v.probeExp = station->probeExpected();
    v.hasLevel = station->negHasLevel(); v.level = v.probeFresh ? station->probeLevel() : station->negLevel(); v.pct = pct;
  }
  v3::img::phaseTexts(v, l1, n1, l2, n2);
}

// I passi della negoziazione arrivano in una frazione di secondo e vanno mostrati con calma: due code distinte (04/12/2026).
//  - phQ: i passi da mostrare sull'OLED, ciascuno per un po' (se se ne accumulano molti si accorcia il tempo, non si buttano i piu' vecchi finche' c'e' posto);
//  - evQ: gli eventi per l'app, uno ogni 120 ms (non a raffica: il Bluetooth li perdeva) e anche a invio finito, cosi' l'elenco nell'app arriva fino in fondo.
struct PhaseShow { char l1[24], l2[24]; double hold; };
static PhaseShow phQ[16];
static int phQHead = 0, phQTail = 0;
static PhaseShow phCur; static double phCurUntil = 0; static bool phCurOn = false;
static uint8_t evQ[32][8];
static int evHead = 0, evTail = 0;
static double evLastAt = 0;
static void phasePush(const PhaseView& v, double now) {
  PhaseShow e; e.hold = v.probeFresh ? 1.6 : 0.9;
  v3::img::phaseTexts(v, e.l1, sizeof(e.l1), e.l2, sizeof(e.l2));
  if (!e.l1[0]) return;
  tlog.addf(now, "invio: %s%s%s", e.l1, e.l2[0] ? " - " : "", e.l2);
  Serial.printf("[invio] %s%s%s\n", e.l1, e.l2[0] ? " - " : "", e.l2);          // anche sulla seriale: il log che si incolla mostra i passi della negoziazione
  uint8_t* o = evQ[evHead];
  o[0] = ble::E_PHASE; o[1] = v.phase; o[2] = static_cast<uint8_t>(v.cur);
  o[3] = v.target < 0 ? 0xFF : static_cast<uint8_t>(v.target);
  o[4] = static_cast<uint8_t>(v.probeRec); o[5] = static_cast<uint8_t>(v.probeExp);
  o[6] = static_cast<uint8_t>(static_cast<int8_t>(v.hasLevel ? (v.level < -127 ? -127 : v.level > 0 ? 0 : v.level) : 0));
  o[7] = v.probeFresh ? 1 : 0;
  evHead = (evHead + 1) % 32; if (evHead == evTail) evTail = (evTail + 1) % 32;
  phQ[phQHead] = e; phQHead = (phQHead + 1) % 16; if (phQHead == phQTail) phQTail = (phQTail + 1) % 16;
}
// un evento per l'app ogni 120 ms, anche dopo la fine dell'invio
static void phaseFlush(double now) {
  if (evTail == evHead || now - evLastAt < 0.12) return;
  evLastAt = now;
  linkEvt(evQ[evTail], 8);
  evTail = (evTail + 1) % 32;
}
static void phaseShow(double now, char* l1, size_t n1, char* l2, size_t n2, int pct) {
  if (!station || !station->sending()) { phQHead = phQTail = 0; phCurOn = false; l1[0] = l2[0] = 0; return; }
  if ((!phCurOn || now >= phCurUntil) && phQTail != phQHead) {
    const int backlog = (phQHead - phQTail + 16) % 16;
    phCur = phQ[phQTail]; phQTail = (phQTail + 1) % 16; phCurOn = true;
    phCurUntil = now + (backlog > 3 ? 0.3 : phCur.hold);                    // in ritardo sulla radio: ogni passo resta meno
  }
  if (phCurOn && now < phCurUntil) { snprintf(l1, n1, "%s", phCur.l1); snprintf(l2, n2, "%s", phCur.l2); return; }
  phCurOn = false;
  phaseTextsNow(l1, n1, l2, n2, pct);
}

static void updateDisplay(double now) {
  static int seenDone = 0;
  static char lastCall[16] = "";
  static uint32_t lastBytes = 0, lastAtMs = 0;
  static bool lastOk = true, haveLast = false;
  static char lastDist[12] = "";
  using namespace v3::disp;
  const uint32_t ms = millis();
  battery.update(ms);
  feedGps(ms);
  Input in;
  in.call = call;
  in.radioOk = radioOk;
  in.layout = v3::disp::Layout::VL3_DISPLAY_LAYOUT;
  in.noCall = !call[0];
  in.freqMhz = radio.frequencyKhz() / 1000.0;
  in.batteryV = battery.volts();
  in.bleConnected = bleConnected;
  static String top, bottom;
  static char code[12];
{                                                      // Bluetooth (Android, app VoLoRa-V3): codice di accoppiamento a 6 cifre
    snprintf(code, sizeof(code), "%06u", static_cast<unsigned>(passkey % 1000000u));
    top = String("Collega il telefono");
    bottom = bleName();
    in.pairTop = top.c_str();
    in.pairSecret = code;
    in.pairBottom = bottom.c_str();
  }
  in.powerDbm = radio.boostState().power();
  in.power = radio.boostState().iofOn() ? Power::Iof : radio.boostState().boostOn() ? Power::Boost : Power::Normal;
  in.notice = (noticeText[0] && ms < noticeUntilMs) ? noticeText : "";
#if defined(VL3_VOICE_V2)
  in.modeDati = curMode == 0;                                // firmware con la voce V2 in modo Dati: lo schermo lo dice
#endif
  if (station && bridge) {
    Receiver& rx = station->receiver();
    {                                                              // testo breve arrivato dalla radio (frame TESTO): anche senza telefono si legge sulla seriale, nel registro e sul display
      static uint32_t seenText = 0;
      if (station->textCount() < seenText) seenText = 0;           // stazione ricreata
      if (station->textCount() != seenText) {
        seenText = station->textCount();
        const v3::mesh::Testo& t = station->lastText();
        char loc[8] = "GPS";
        if (t.pos[0] == 0) { memcpy(loc, t.pos + 1, 6); loc[6] = 0; }
        Serial.printf("TESTO da %s (%s) RSSI %.0f SNR %.1f: %s\n", t.call, loc, station->lastTextRssi(), station->lastTextSnr(), t.text);
        tlog.addf(nowSec(), "testo da %s (%s) RSSI %.0f: %s", t.call, loc, station->lastTextRssi(), t.text);
        char nb[24]; snprintf(nb, sizeof(nb), "TESTO %.12s", t.call); setNotice(nb);
      }
    }
    { static bool wasRx = false;                                  // E_PEER: chi mi sta inviando e dove si trova (OFFER), per la mappa dell'app
      if (rx.receiving() && !wasRx && rx.offerHasPos()) {
        uint8_t o[2 + 12 + 7]; size_t cl = rx.peerCallLen() > 12 ? 12 : rx.peerCallLen();
        o[0] = ble::E_PEER; o[1] = 0; o[2] = static_cast<uint8_t>(cl); memcpy(o + 3, rx.peerCall(), cl); memcpy(o + 3 + cl, rx.offerPos(), 7);
        linkEvt(o, 3 + cl + 7);
      }
      wasRx = rx.receiving(); }
    if (rx.doneCount() < seenDone) seenDone = 0;                 // stazione ricreata (CALL o FREQ)
    if (rx.doneCount() != seenDone) {
      seenDone = rx.doneCount();
      snprintf(lastCall, sizeof(lastCall), "%.12s", reinterpret_cast<const char*>(rx.peerCall()));
      lastBytes = rx.doneBytes(); lastOk = rx.doneOk(); lastAtMs = ms; haveLast = true;
      distanceText(bridge->positionBlock(), bridge->hasPosition(), rx.offerPos(), rx.offerHasPos(), lastDist, sizeof(lastDist));
      Serial.printf("[ricevuto] da %s, %u byte, %s, distanza %s, RSSI %.0f SNR %.1f\n", lastCall, static_cast<unsigned>(lastBytes), lastOk ? "completo" : "incompleto", lastDist[0] ? lastDist : "non nota", station->lastRssi(), station->lastSnr());
    }
    in.rung = station->link().rung;
    in.linkLost = station->link().lost;
    in.sending = station->sending();
    in.sendPct = bridge->sendPct();
    in.sendKind = bridge->sendKind();
    phaseShow(now, in.sendL1, sizeof(in.sendL1), in.sendL2, sizeof(in.sendL2), in.sendPct);
    in.receiving = rx.receiving() && now - station->lastRxAt() < 30.0;
    in.rxCall = reinterpret_cast<const char*>(rx.peerCall());
    in.rxPct = rx.piecesOffered() > 0 ? 100 * rx.piecesHave() / rx.piecesOffered() : 0;
    in.rssi = station->lastRssi(); in.snr = station->lastSnr();
    in.hasPos = bridge->hasPosition();
    in.gpsEnabled = gps.active(); in.gpsFix = gps.hasFix(ms); in.gpsSats = gps.satellites();
    distanceText(bridge->positionBlock(), bridge->hasPosition(), rx.offerPos(), rx.offerHasPos(), in.distText, sizeof(in.distText));
    snprintf(in.lastDistText, sizeof(in.lastDistText), "%s", lastDist);
    bridge->positionText(in.posText);
    in.haveLast = haveLast; in.lastCall = lastCall; in.lastBytes = lastBytes; in.lastOk = lastOk; in.lastAgoMs = ms - lastAtMs;
  }
#if defined(VL3_VOICE_V2)
  if (voice && voice->ok()) {
    voice->fillDisplay(in, ms);
    if (!in.dataHold) { in.sending = false; in.receiving = false; }                  // radio sulla voce: gli schermi V3 di invio e ricezione non valgono
  }
#endif
#if defined(VL3_VOICE_V2)
  if (voiceV3Mode && vboard && vboard->ok()) {                     // voce diretta V3: lo stato della sessione sullo schermo (display_model.h, buildVoice)
    namespace vd = v3::vd;
    const vd::Session& se = vboard->session();
    const double nw = nowS();
    in.voicePeer = se.peer()[0] ? se.peer() : lastPeer;
    uint8_t mine[7]; const bool haveMine = posBlock7(mine);
    switch (se.state()) {
      case vd::State::Listening: in.voice = Voice::Idle; in.voicePeer = lastPeer; break;
      case vd::State::Calling: in.voice = Voice::Calling; in.voiceElapsedS = static_cast<int>(se.elapsed(nw)); in.voiceEstS = static_cast<int>(vd::kCallTimeoutS); break;
      case vd::State::Replying:
        in.voice = Voice::Found; in.voiceElapsedS = static_cast<int>(se.elapsed(nw)); in.voicePhasePct = 50;
        in.voiceMarginDb = static_cast<int>(vd::marginDb(se.peerLevelDbm(), vd::kModeCount - 1));
        break;
      case vd::State::Connected:
        in.voice = Voice::Connected;
        in.voiceTxMode = in.voiceRxMode = se.mode();
        in.voiceLossPct = se.lossPct() < 0 ? 0 : se.lossPct();
        in.voiceSessionS = static_cast<int>(nw - se.sessionStart());
        in.voiceSilenceS = se.lastRxAt() > 0 && !se.rxOver() && !vboard->talking() ? static_cast<int>(nw - se.lastRxAt()) : 0;
        in.voiceMarginDb = static_cast<int>(vd::marginDb(se.peerLevelDbm(), se.mode()));
        in.voiceTalk = vboard->talking() ? 1 : se.rxOver() ? 2 : 0;
        in.voicePeerLeft = se.peerLeft();
        break;
      default: in.voice = Voice::NoReply; break;
    }
    if (se.havePeerPos() && se.state() != vd::State::Listening) {
      const uint8_t* pp = se.peerPos();
      if (pp[0] == 0) { memcpy(in.voiceLoc, pp + 1, 6); in.voiceLoc[6] = 0; }
      distanceText(mine, haveMine, pp, true, in.voiceDist, sizeof(in.voiceDist));
    }
  }
#endif
#if defined(VL3_VOICE_V2)
  if (voiceStdMode && sboard && sboard->ok()) {                    // voce standard V3: chi parla (io o la stazione sentita) sullo schermo della voce
    v3::vs::Station& vst = sboard->station();
    const double nw = nowS();
    if (vst.rxCall()[0]) snprintf(stdPeer, sizeof(stdPeer), "%.9s", vst.rxCall());
    in.voicePeer = stdPeer;
    if (sboard->talking()) { in.voice = Voice::Connected; in.voiceTalk = 1; in.voicePeer = call; in.voiceTxMode = in.voiceRxMode = 0; }
    else if (vst.rxOpen(nw)) { in.voice = Voice::Connected; in.voiceTalk = 2; in.voiceTxMode = in.voiceRxMode = 0; in.voiceMarginDb = static_cast<int>(vst.lastRssi() - v3::sensitivityDbm(5)); }
    else in.voice = Voice::Idle;
  }
#endif
  Screen sc;
  const v3::menu::Menu* openM = menuSys.openMenu();
  if (openM) {
    for (size_t i = 0; i < openM->count(); i++) { menuLabels[i] = openM->item(i).label; menuEnabled[i] = openM->item(i).enabled; menuIds[i] = openM->item(i).id; }
    v3::disp::buildMenu(in, menuLabels, menuEnabled, menuIds, openM->count(), openM->selectedIndex(), menuSys.starId(), &sc);
  } else if (ms < infoUntilMs) {                           // voce "Informazioni"
    char l1[24], l2[24], l3[24], l4[24];
    const char* v = LCR_VERSION; const size_t vl = strlen(v);
    snprintf(l1, sizeof(l1), "fw %s", vl > 18 ? v + (vl - 18) : v);
    snprintf(l2, sizeof(l2), "BT %s", bleName().c_str());
    #if defined(VL3_VOICE_V2)
    snprintf(l3, sizeof(l3), "%s", voiceStdMode ? "Modo VOCE STD (3200)" : voiceV3Mode ? "Modo VOCE V3 (diretta)" : voiceMode ? "Modo VOCE (voce V2)" : "Modo DATI (immagini)");        // il modo in uso (la frequenza e' gia' nell'intestazione)
#else
    snprintf(l3, sizeof(l3), "Dati %.3f MHz", radio.frequencyKhz() / 1000.0);
#endif
    snprintf(l4, sizeof(l4), "Codice BT %06u", static_cast<unsigned>(passkey % 1000000u));
    v3::disp::buildInfo(in, l1, l2, l3, l4, "App VoLoRa-V3 (Android)", &sc);
  } else {
    build(in, &sc);
  }
  // Il ridisegno dell'OLED bloccava il ciclo principale per circa 25 ms: con l'FSK (frame ogni 4-6 ms, un solo frame nel FIFO dell'SX1278) se ne perdevano molti. In modo Dati il trasferimento I2C
  // gira ora in un task a parte (display_oled.h, 04/12/2026): qui resta solo il disegno nel buffer (2-3 ms).
  oled.show(sc, ms, in.sending || in.receiving);       // il disegno (buffer) costa 2-3 ms; i 25 ms di I2C girano nel task dell'OLED (display_oled.h)
}


// ---- tasti e menu a bordo, come la v2 (menu.h): PTT (T3 GPIO0, T-Beam GPIO38) e volume (GPIO15, esterno e facoltativo, verso massa): schemi dei collegamenti della v2 (docs/images/collegamenti-*.png).
//   volume lungo (2 s) a scheda ferma = apre il menu; nel menu: PTT breve = voce successiva, volume breve = conferma, volume lungo = esce, 10 s senza tasti = esce.
// Nel V3 non c'e' il PTT: fuori dal menu i tasti non fanno altro. Le voci della v2 che nel V3 non esistono ancora non si mostrano (restano nel codice: MenuItem::enabled).
// Voci V3 decise con l'autore (27/11/2026): Potenza, Informazioni, GPS (solo T-Beam); il Wi-Fi e' stato tolto (03/12/2026).
static v3::menu::MenuCaps menuCaps() {
  v3::menu::MenuCaps c;
#if defined(VL3_VOICE_V2)
  c.voiceBuild = true; c.mode = curMode;
  c.voiceOk = voiceStdMode ? (sboard && sboard->ok()) : voiceV3Mode ? (vboard && vboard->ok()) : (voice && voice->ok());
  c.directStandard = !voiceV3Mode && !voiceStdMode && c.voiceOk && voice->directStandard();
  snprintf(c.lastPeer, sizeof(c.lastPeer), "%.9s", lastPeer);
#endif
  c.gpsPresent = gps.present(); c.gpsOn = gps.active(); c.powerDbm = radio.basePowerDbm(); c.minPowerDbm = radio.boostState().minDbm();
  return c;
}
static void menuSetup() { menuSys.configure(menuCaps()); }

#if defined(VL3_VOICE_V2)
// Cambio fra i tre modi (04/12/2026 Voce/Dati, 05/12/2026 anche Voce V3): la RAM del T3 non basta per la voce V2, le immagini e la voce V3 insieme; si salva il modo e si riavvia (la v2 faceva lo stesso per la pagina di
// configurazione). Verso la Voce V3 da un accordo in voce (peer): chi ha chiesto (caller) chiama appena riparte, chi ha risposto aspetta la chiamata.
static void switchMode(int mode, bool viaRequest = false, const char* peer = nullptr, bool caller = false) {
  prefs.putUChar("vmode", static_cast<uint8_t>(mode));
  prefs.putBool("vmodo", mode == 1);                       // compatibile con le versioni precedenti
  prefs.putBool("vauto", mode == 0 && viaRequest);         // modo Dati aperto da una richiesta in voce: dopo 5 minuti fermi si torna alla voce; scelto a mano resta finche' non lo si cambia
  if (mode == 2) {
    if (peer && peer[0]) { prefs.putString("vpeer", peer); prefs.putString("vlast", peer); prefs.putBool("vcall", caller); }
    else prefs.putBool("vcall", false);
  }
  const char* nm = mode == 0 ? "DATI" : mode == 1 ? "VOCE" : mode == 2 ? "VOCE V3" : "VOCE STD";
  Serial.printf("[modo] passo al modo %s: riavvio%s\n", nm, viaRequest ? " (accordo in voce)" : "");
  tlog.addf(nowSec(), "passo al modo %s", nm);
  char nb[24]; snprintf(nb, sizeof(nb), "RIAVVIO: %s", nm); setNotice(nb);
  updateDisplay(nowS());                                  // l'avviso va sul display prima del riavvio (prima il riavvio lo precedeva e non si vedeva)
  Serial.flush();
  delay(900);
  ESP.restart();
}
#endif
#if defined(VL3_VOICE_V2)
// Si passa alla voce diretta dopo un accordo in voce (decisioni del 05/12/2026): la diretta standard e' a caldo (stessa voce V2 su FREQDIR, nessun riavvio); la voce diretta V3 avra' un suo modo con riavvio.
static void goVoice(uint8_t kind, bool caller) {
  if (kind == v3::dr::kKindDirect && voice && voice->ok()) {
    voice->setDirectStandard(true, voice->goFreqKhz());                  // sulla frequenza della richiesta; si torna a Standard a comando (menu)
    char nb[24]; snprintf(nb, sizeof(nb), "DIRETTA %.3f", voice->goFreqKhz() / 1000.0); setNotice(nb);
    Serial.printf("[voce] accordo in voce: passo alla diretta standard su %.3f MHz\n", voice->goFreqKhz() / 1000.0); tlog.addf(nowSec(), "passo alla diretta standard su %.3f MHz (accordo in voce)", voice->goFreqKhz() / 1000.0);
  } else if (kind == v3::dr::kKindVoiceV3 && voice && voice->ok()) {
    Serial.printf("[voce] accordo in voce: passo alla voce diretta V3 con %s (%s)\n", voice->goPeer(), caller ? "chiamo io" : "aspetto la chiamata");
    tlog.addf(nowSec(), "passo alla voce V3 con %s (accordo in voce)", voice->goPeer());
    switchMode(2, true, voice->goPeer(), caller);
  }
}
#endif
static void menuAct(v3::menu::Act act, int toMode, int power) {
  using v3::menu::Act;
  switch (act) {
#if defined(VL3_VOICE_V2)
    case Act::SwitchMode: switchMode(toMode); break;
    case Act::AskVoiceV3: {                                                // chiede in voce all'ultima stazione ascoltata di passare alla voce diretta V3 (con riavvio)
      if (!voice || !voice->ok()) break;
      const char* to = voice->lastHeardCall();
      if (!to[0]) { setNotice("NESSUNO ASCOLTATO"); break; }
      if (voice->askForData(to, v3::dr::kKindVoiceV3, 0, nowS())) { askFromPhone = false; setNotice("CHIEDO VOCE V3"); Serial.printf("[voce] chiedo la voce diretta V3 a %s\n", to); }
      else setNotice("RICHIESTA IN CORSO");
      break;
    }
    case Act::CallLast:
      if (vboard && vboard->ok() && lastPeer[0]) { if (vboard->session().call(lastPeer, nowS())) { setNotice("CHIAMO..."); Serial.printf("[voce V3] chiamo %s\n", lastPeer); } else setNotice("NON POSSO CHIAMARE"); }
      break;
    case Act::SetStandard:                                                 // "Modo Standard": la voce V2 con il suo shift (se torna dalla diretta standard)
      if (voice && voice->ok() && voice->directStandard()) { voice->setDirectStandard(false); setNotice("STANDARD"); }
      break;
    case Act::SetDirectStandard:
      if (voice && voice->ok()) { voice->setDirectStandard(true); setNotice("DIRETTA STANDARD"); }
      break;
    case Act::AskDirect:
    case Act::AskDirectAll: {                                              // chiede in voce di passare insieme alla diretta standard (nessun riavvio)
      if (!voice || !voice->ok()) break;
      const bool all = act == Act::AskDirectAll;
      const char* to = all ? "CQ" : voice->lastHeardCall();
      if (!to[0]) { setNotice("NESSUNO ASCOLTATO"); break; }
      if (voice->askDirect(to, nowS())) { askFromPhone = false; setNotice(all ? "CHIEDO A TUTTI" : "CHIEDO LA DIRETTA"); Serial.printf("[voce] chiedo la diretta standard a %s\n", to); }
      else setNotice("RICHIESTA IN CORSO");
      break;
    }
#endif
    case Act::SetPower: {
      if (radio.setBasePowerDbm(power)) { prefs.putInt("pwr", power); char b[24]; snprintf(b, sizeof(b), "POTENZA %d dBm", power); setNotice(b); tlog.addf(nowSec(), "potenza normale %d dBm (menu)", power); }
      else setNotice("POTENZA NON VALIDA");
      break;
    }
    case Act::ToggleGps: {
      const bool on = !gps.active();
      prefs.putBool("gps", on); gps.begin(on);
      if (!on && bridge) bridge->setGps(nullptr);
      setNotice(on ? "GPS ACCESO" : "GPS SPENTO");
      break;
    }
    case Act::ShowInfo: infoUntilMs = millis() + 8000; break;
    default: break;
  }
}

static void checkButtons(uint32_t ms) {
  const bool pttRaw = digitalRead(pins::kPtt) == LOW;
  if (!pttRaw) pttArmed = true;
  const auto pttEvent = pttButton.update(pttArmed && pttRaw, ms);
  const bool volRaw = digitalRead(pins::kVolume) == LOW;
  if (!volRaw) volumeArmed = true;
  const auto volEvent = volumeButton.update(volumeArmed && volRaw, ms);
  bool idle = true;
  if (station) idle = !station->sending() && !station->receiver().receiving();
#if defined(VL3_VOICE_V2)
  const bool voiceOn = voice && voice->ok();
  if (voiceOn) idle = idle && voice->nodeIdle();
  if (voiceStdMode && sboard) idle = idle && !sboard->talking() && !sboard->station().rxOpen(nowS());          // il menu non si apre mentre si parla o si ascolta un turno
  if (voiceV3Mode && vboard) idle = idle && !vboard->talking() && !vboard->playing() && !vboard->session().rxOver() && vboard->session().state() != v3::vd::State::Calling;      // il menu non si apre mentre si parla, si ascolta o si chiama
#endif
  menuSys.refresh(menuCaps());                            // le voci con un valore dicono lo stato attuale
  const v3::menu::Effect act = menuSys.update(pttEvent, volEvent, idle, ms);
#if defined(VL3_VOICE_V2)
  if (voiceOn) {                                                        // PTT e volume vanno alla voce V2 (con il menu chiuso)
    const double nw = nowS();
    const bool wants = station && station->wantsRadio(nw);
    const bool dbusy = station && (station->sending() || (station->receiver().receiving() && nw - station->lastRxAt() < 30.0));
    const bool dlg = voice->dialogActive();
    if (act.volumeUp && dlg) { voice->answerKey(false, nw); }                        // volume = NO alla richiesta di dati V3
    else if (act.pttToNode && pttEvent != v3::menu::PttButton::Event::None) { bool sw = false; voice->ptt(pttEvent == v3::menu::PttButton::Event::Pressed, ms, nw, wants, dbusy, &sw); }
    if (act.volumeUp && !dlg) voice->volumeUp();
  }
  {                                                                                 // i segnali acustici del menu (anche nei sottomenu) e, nel modo Dati, un tic a ogni pressione
    float hz = 0; uint32_t dur = 0;
    switch (act.beep) {
      case v3::menu::MenuBeep::Open: hz = 800; dur = 60; break;
      case v3::menu::MenuBeep::Next: hz = 600; dur = 30; break;
      case v3::menu::MenuBeep::Confirm: hz = 1000; dur = 60; break;
      case v3::menu::MenuBeep::Cancel: hz = 400; dur = 100; break;
      default: break;
    }
    if (dur == 0 && curMode == 0) {                                                 // nel modo Dati nessun'altra voce risponde ai tasti: un tic breve a ogni pressione fuori dal menu
      if (pttEvent == v3::menu::PttButton::Event::Pressed) { hz = 700; dur = 25; }
      else if (volEvent == v3::menu::ButtonGesture::Event::Short) { hz = 900; dur = 25; }
    }
    if (dur) {
      if (voiceOn) voice->beep(hz, dur);
      else if (voiceStdMode && sboard && sboard->audio()) sboard->audio()->beep(hz, dur);
      else if (voiceV3Mode && vboard && vboard->audio()) vboard->audio()->beep(hz, dur);
      else if (curMode == 0) keyBeeper.beep(hz, dur);
    }
  }
#endif
  if (act.act != v3::menu::Act::None) menuAct(act.act, act.toMode, act.power);
}

// registro delle prove: cambi di gradino, ricerca del collegamento, oggetti ricevuti
// Registro della scheda al telefono (C_LOG, 03/12/2026: al posto della pagina /log del Wi-Fi): E_LOG [seq, flag (bit 0 = ultimo pezzo), byte]; un pezzo da 100 byte ogni 40 ms
static bool logActive = false;
static size_t logLen = 0, logPos = 0;
static uint8_t logSeq = 0;
static uint32_t logLastMs = 0;
// Il registro si manda a pezzi leggendo direttamente dall'anello (nessun buffer da 3 kB: in modo Voce l'heap utile e' di pochi kB e `new` fallito abortisce, 04/12/2026)
static void startLogSend() {
  logLen = tlog.size(); logPos = 0; logSeq = 0; logLastMs = 0; logActive = true;
}
static void pumpLogSend(uint32_t ms) {
  if (!logActive || ms - logLastMs < 40) return;
  logLastMs = ms;
  uint8_t o[3 + 100];
  const size_t want = logLen - logPos < 100 ? logLen - logPos : 100;
  const size_t n = tlog.copy(logPos, reinterpret_cast<char*>(o + 3), want);
  o[0] = ble::E_LOG; o[1] = logSeq++; o[2] = (n < want || logPos + n >= logLen) ? 1 : 0;
  logPos += n;
  linkEvt(o, 3 + n);
  if (o[2] & 1) logActive = false;
}

static void logChanges(double now) {
  static int rung = -1, seenDone = 0;
  static bool lost = false;
  if (!station) return;
  if (station->link().rung != rung) {
    rung = station->link().rung;
    if (station->sending() && station->negPeerKnown()) tlog.addf(now, "gradino R%d (%s), livello stimato %s%.0f dBm", rung, kRungs[rung].lora ? "LoRa" : "FSK", station->negHasLevel() ? "" : "non ancora ", station->negHasLevel() ? station->negLevel() : 0.0);
    else tlog.addf(now, "gradino R%d (%s)", rung, kRungs[rung].lora ? "LoRa" : "FSK");
    Serial.printf("[gradino] R%d (%s)%s\n", rung, kRungs[rung].lora ? "LoRa" : "FSK", station->sending() ? ", invio in corso" : "");          // anche sulla seriale: si vede quando un invio scende di gradino durante il trasferimento
  }
  { static bool seenNeg = false;                                // all'inizio di ogni invio: i gradini che le due schede hanno in comune e il piu' veloce che il livello permette (docs/negoziazione-fsk.md)
    if (!station->sending()) seenNeg = false;
    else if (!seenNeg && station->negPeerKnown() && station->negHasLevel()) {
      seenNeg = true;
      const uint16_t m = station->negCommonMask(); char b[64] = ""; size_t n = 0;
      for (int r = 0; r < kRungCount && n + 5 < sizeof(b); r++) if (m >> r & 1) n += snprintf(b + n, sizeof(b) - n, "R%d ", r);
      int best = -1; for (int r = 0; r < kRungCount; r++) if ((m >> r & 1) && station->negLevel() - sensitivityDbm(r) >= kMarginUpDb) { best = r; break; }
      tlog.addf(now, "negoziazione: livello stimato %.0f dBm, gradini comuni: %s, il piu' veloce con 6 dB di margine: %s", station->negLevel(), b, best >= 0 ? (String("R") + best).c_str() : "nessuno (livello basso)");
    }
  }
  { static uint32_t lastPos = 0;                                // la mia posizione nelle risposte all'HELLO (la usa anche la mappa di chi mi invia)
    if (millis() - lastPos >= 1000) { lastPos = millis(); uint8_t p7[7]; if (posBlock7(p7)) station->setPosition(p7); } }
  { static bool peerSent = false;                               // E_PEER: chi ha risposto all'HELLO (destinatario, o nodo se l'invio passa da un nodo) e dove si trova
    if (!station->sending()) peerSent = false;
    else if (!peerSent && station->negPeerKnown() && station->negPeerHasPos()) {
      peerSent = true;
      uint8_t o[3 + 12 + 7]; size_t cl = station->negPeerCallLen() > 12 ? 12 : station->negPeerCallLen();
      o[0] = ble::E_PEER; o[1] = station->sendingVia() ? 2 : 1; o[2] = static_cast<uint8_t>(cl); memcpy(o + 3, station->negPeerCall(), cl); memcpy(o + 3 + cl, station->negPeerPos(), 7);
      linkEvt(o, 3 + cl + 7);
    }
  }
  { PhaseView pv; while (station->popPhaseEvent(&pv)) phasePush(pv, now); phaseFlush(now); }
  if (station->forcedMissed()) { Serial.printf("[invio] gradino bloccato R%d non in comune con l'altra scheda: negoziazione normale\n", forcedRung); tlog.addf(now, "invio: gradino bloccato R%d non in comune: negoziazione normale", forcedRung); station->clearForcedMiss(); }          // un passo per riga di registro, per evento all'app e per schermata dell'OLED
  if (station->setupState() != lastPpState) {               // avvio del gruppo: si vede sul registro e sulla seriale
    lastPpState = station->setupState();
    if (station->setupFailed()) tlog.add(now, "avvio del gruppo FALLITO (nessun ripetitore ha risposto?)");
    else if (station->setupDone() && station->pingPongActive()) tlog.addf(now, "gruppo avviato: %d ripetitori, ping-pong in corso", station->setupMembers());
  }
  if (station->link().lost != lost) { lost = station->link().lost; tlog.add(now, lost ? "collegamento perso: ricerca" : "collegamento ritrovato"); }
  const Receiver& rx = station->receiver();
  if (rx.doneCount() < seenDone) seenDone = 0;
  if (rx.doneCount() != seenDone) {
    seenDone = rx.doneCount();
    tlog.addf(now, "ricevuto da %s: %u byte, %u livelli, CRC %s, RSSI %.0f SNR %.1f", reinterpret_cast<const char*>(rx.peerCall()), static_cast<unsigned>(rx.doneBytes()), rx.doneLayers(), rx.doneOk() ? "giusto" : "SBAGLIATO", station->lastRssi(), station->lastSnr());
  }
}

// Invia il testo predeterminato n come frame TESTO (due copie a un secondo). La posizione e' sempre presente: quella del telefono o del GPS, altrimenti il locatore fisso (LOC).
// Manda un testo libero (dall'app o dalla seriale) come frame TESTO con la posizione della scheda, due copie.
static bool sendTextNow(const char* t, size_t tl) {
  if (!station || !call[0]) { Serial.println("ERR imposta prima il nominativo (CALL)"); return false; }
  uint8_t pos7[7];
  if (bridge && bridge->hasPosition()) memcpy(pos7, bridge->positionBlock(), 7);
  else if (fixedLoc[0]) { pos7[0] = 0; memcpy(pos7 + 1, fixedLoc, 6); }
  else { Serial.println("ERR manca la posizione: LOC <locatore> (o telefono/GPS)"); return false; }
  static uint8_t ident = 0;
  uint8_t fr[200];
  const size_t len = v3::mesh::encTesto(fr, sizeof(fr), call, pos7, ident++, t, tl);
  if (len && station->sendText(fr, len, nowSec())) { tlog.addf(nowSec(), "testo inviato (%u byte, due copie)", static_cast<unsigned>(len)); setNotice("TESTO INVIATO"); return true; }
  Serial.println("ERR invio testo non partito (gia' in corso?)");
  return false;
}

// ---------------------------------------------------------------- banco di prova della radio (FSKRX / FSKTX), senza protocollo
// Frame di prova da 32 byte: [0] 0xB7, [1-2] numero, [3-4] totale, [5-29] byte pseudocasuali del numero, [30-31] CRC16. Chi riceve conta quali numeri arrivano interi.
static uint16_t benchCrc(const uint8_t* d, size_t n) { uint16_t c = 0xFFFF; for (size_t i = 0; i < n; i++) { c ^= static_cast<uint16_t>(d[i]) << 8; for (int b = 0; b < 8; b++) c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1); } return c; }
static void benchFill(uint8_t* f, uint16_t seq, uint16_t tot) {
  f[0] = 0xB7; f[1] = seq >> 8; f[2] = seq & 255; f[3] = tot >> 8; f[4] = tot & 255;
  uint32_t x = 0x9E3779B1u * (seq + 1u);
  for (int i = 5; i < 30; i++) { x = x * 1664525u + 1013904223u; f[i] = static_cast<uint8_t>(x >> 24); }
  const uint16_t c = benchCrc(f, 30); f[30] = c >> 8; f[31] = c & 255;
}
static void benchBack() { radio.benchSetRung(station ? station->link().rung : kRendezvous); }
static void benchRx(const char* args) {
  int r = -1, sec = 20; sscanf(args, "%d %d", &r, &sec);
  if (r < 0 || r >= kRungCount) { Serial.println("ERR FSKRX <gradino 0-14> <secondi 1-120>"); return; }
  if (sec < 1) sec = 1; if (sec > 120) sec = 120;
  if (!radio.benchSetRung(r)) { Serial.printf("ERR gradino R%d non disponibile su questo chip\n", r); benchBack(); return; }
  static uint8_t got[1024 / 8]; memset(got, 0, sizeof(got));
  uint32_t ok = 0, bad = 0, dup = 0, tot = 0, maxSeq = 0, first = 0; bool any = false;
  Serial.printf("[banco] ascolto a R%d (%s) per %d s...\n", r, kRungs[r].lora ? "LoRa" : "FSK", sec);
  const uint32_t t0 = millis();
  while (millis() - t0 < static_cast<uint32_t>(sec) * 1000u) {
    uint8_t b[64]; const size_t n = radio.benchPoll(b, sizeof(b));
    if (n) {
      if (n != 32 || b[0] != 0xB7 || benchCrc(b, 30) != static_cast<uint16_t>((b[30] << 8) | b[31])) { bad++; continue; }
      const uint32_t seq = (b[1] << 8) | b[2]; tot = (b[3] << 8) | b[4];
      if (seq >= 1024) { bad++; continue; }
      if (!any) { any = true; first = millis() - t0; }
      if (got[seq >> 3] >> (seq & 7) & 1) dup++; else { got[seq >> 3] |= static_cast<uint8_t>(1u << (seq & 7)); ok++; }
      if (seq > maxSeq) maxSeq = seq;
    }
    delay(0);
  }
  Serial.printf("[banco] R%d: ricevuti %u interi su %u attesi (%.0f%%), corrotti %u, doppi %u, primo dopo %u ms\n", r, static_cast<unsigned>(ok), static_cast<unsigned>(tot ? tot : maxSeq + 1), tot ? 100.0 * ok / tot : 0.0, static_cast<unsigned>(bad), static_cast<unsigned>(dup), static_cast<unsigned>(first));
  if (tot) {
    Serial.print("[banco] persi:");
    int shown = 0;
    for (uint32_t i = 0; i < tot && i < 1024; i++) if (!(got[i >> 3] >> (i & 7) & 1)) { if (shown < 60) Serial.printf(" %u", static_cast<unsigned>(i)); shown++; }
    Serial.printf("%s (%d)\n", shown > 60 ? " ..." : "", shown);
  }
  benchBack();
}
static void benchTx(const char* args) {
  int r = -1, n = 100, gap = 0; sscanf(args, "%d %d %d", &r, &n, &gap);
  if (r < 0 || r >= kRungCount || n < 1 || n > 1000 || gap < 0 || gap > 1000) { Serial.println("ERR FSKTX <gradino 0-14> <quanti 1-1000> <pausa ms 0-1000>"); return; }
  if (!radio.benchSetRung(r)) { Serial.printf("ERR gradino R%d non disponibile su questo chip\n", r); benchBack(); return; }
  delay(300);                                                                  // l'altra scheda deve avere finito di configurarsi
  Serial.printf("[banco] mando %d frame da 32 byte a R%d (%s), pausa %d ms...\n", n, r, kRungs[r].lora ? "LoRa" : "FSK", gap);
  const uint32_t t0 = millis();
  int sent = 0;
  for (int i = 0; i < n; i++) {
    uint8_t f[32]; benchFill(f, static_cast<uint16_t>(i), static_cast<uint16_t>(n));
    if (!radio.benchSend(f, sizeof(f))) break;
    sent++;
    if (gap) delay(gap);
  }
  Serial.printf("[banco] inviati %d frame in %u ms\n", sent, static_cast<unsigned>(millis() - t0));
  benchBack();
}

// ---- comandi: una riga di testo, dalla seriale o dal Bluetooth (C_CMD, 05/12/2026: l'app imposta e legge tutto quello che prima si faceva solo da seriale, con le stesse risposte) ----
static void handleLine(char* line) {
  if (!strcasecmp(line, "CFG")) {                              // una riga leggibile da una macchina: tutte le impostazioni (l'app la chiede al collegamento e dopo ogni comando)
    char vf[64] = "";
#if defined(VL3_VOICE_V2)
    const uint32_t vfreq = prefs.getUInt("vfreq", 433475);
    snprintf(vf, sizeof(vf), "vfreq=%.3f vfreqd=%.3f vshift=%d vvol=%d vmic=%d ", vfreq / 1000.0, prefs.getUInt("vfreqd", vfreq) / 1000.0, static_cast<int>(prefs.getInt("vshift", 0)), static_cast<int>(prefs.getInt("vvol", lcr::kDefaultVolume)), static_cast<int>(prefs.getInt("vmic", lcr::kDefaultMicFloorDb)));
#endif
    Serial.printf("CFG call=%s freq=%.3f power=%d pmin=%d pmax=%d mode=%d gps=%d gpsok=%d loc=%s beacon=%d tcxo=%d gap=%u %schip=%s fw=%s\n", call[0] ? call : "-", radio.frequencyKhz() / 1000.0, radio.basePowerDbm(), radio.boostState().minDbm(), boost::kNormalDbm,
                  curMode, gps.active() ? 1 : 0, gps.present() ? 1 : 0, fixedLoc[0] ? fixedLoc : "-", beaconOn ? 1 : 0, kTcxo ? 1 : 0, static_cast<unsigned>(gapMs), vf, VL3_CHIP, LCR_VERSION);
  } else if (!strncasecmp(line, "SENDTEXT ", 9)) {                    // prova dalla seriale: manda un testo libero (i testi predeterminati stanno nell'app)
    const char* t = line + 9;
    if (!v3::mesh::isValidText(t, strlen(t))) Serial.println("ERR testo non valido (1-150 caratteri ASCII stampabili, senza { e })");
    else if (sendTextNow(t, strlen(t))) Serial.println("OK invio del testo");
#if defined(VL3_VOICE_V2)
  } else if (!strncasecmp(line, "MODO", 4)) {                   // MODO VOCE | MODO DATI: cambia il modo e riavvia; MODO mostra quello in uso
    if (!strncasecmp(line + 4, " VSTD", 5) || !strncasecmp(line + 4, " STD", 4)) switchMode(3);
    else if (!strncasecmp(line + 4, " VOCE3", 6) || !strncasecmp(line + 4, " V3", 3)) switchMode(2);
    else if (!strncasecmp(line + 4, " VOCE", 5)) switchMode(1);
    else if (!strncasecmp(line + 4, " DATI", 5)) switchMode(0);
    else Serial.printf("modo %s (MODO VOCE | MODO DATI | MODO VOCE3 | MODO VSTD: cambia e riavvia)\n", voiceStdMode ? "VOCE STD" : voiceV3Mode ? "VOCE V3" : voiceMode ? "VOCE" : "DATI");
  } else if (!strcasecmp(line, "VSTD")) {                          // voce standard V3: statistiche del modo
    if (!voiceStdMode || !sboard || !sboard->ok()) Serial.println("ERR VSTD: serve il modo Voce STD (MODO VSTD) con l'audio partito");
    else {
      v3::vs::Station& vst = sboard->station();
      Serial.printf("[voce std] 3200 a R5 | trasmessi %u pacchetti | sentiti %u, doppi %u, persi %u | ultimo: %s (RSSI %.0f dBm, SNR %.1f) | codifica max %u us, decodifica max %u us | heap libero %u byte\n",
                    static_cast<unsigned>(vst.txPackets()), static_cast<unsigned>(vst.rxPackets()), static_cast<unsigned>(vst.dupPackets()), static_cast<unsigned>(vst.lostPackets()), vst.rxCall()[0] ? vst.rxCall() : "-", vst.lastRssi(), vst.lastSnr(),
                    static_cast<unsigned>(sboard->encodeMaxUs()), static_cast<unsigned>(sboard->decodeMaxUs()), static_cast<unsigned>(ESP.getFreeHeap()));
    }
  } else if (!strncasecmp(line, "VCALL", 5)) {                     // VCALL <nominativo>: chiama (modo Voce V3)
    if (!voiceV3Mode || !vboard || !vboard->ok()) Serial.println("ERR VCALL: serve il modo Voce V3 (MODO VOCE3) con l'audio partito");
    else {
      const char* a = line + 5; while (*a == ' ') a++;
      char who[10] = ""; snprintf(who, sizeof(who), "%.9s", a[0] ? a : lastPeer);
      for (char* q = who; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q)));
      if (!who[0]) Serial.println("ERR VCALL <nominativo>");
      else if (vboard->session().call(who, nowS())) { snprintf(lastPeer, sizeof(lastPeer), "%s", who); Serial.printf("OK chiamo %s (25 s)\n", who); }
      else Serial.println("ERR VCALL: nominativo non valido o chiamata gia' in corso");
    }
  } else if (!strncasecmp(line, "VEXIT", 5)) {                     // VEXIT: avvisa l'altra mobile ed esce (MODO VOCE per tornare alla voce V2)
    if (voiceV3Mode && vboard && vboard->ok()) { vboard->session().exitSession(nowS()); Serial.println("OK uscita: ESCI mandato tre volte; poi MODO VOCE per tornare alla voce V2"); }
    else Serial.println("ERR VEXIT: serve il modo Voce V3");
#endif
  } else if (!strncasecmp(line, "LOC ", 4)) {
    v3::Position lp;
    char lc[7] = {0};
    for (int k = 0; k < 6 && line[4 + k]; k++) lc[k] = static_cast<char>(k < 2 || k > 3 ? (k < 2 ? toupper(line[4 + k]) : tolower(line[4 + k])) : line[4 + k]);
    if (strlen(lc) == 6 && v3::locatorToPosition(lc, lp)) { memcpy(fixedLoc, lc, 7); prefs.putString("loc", lc); Serial.printf("OK locatore %s (salvato): e' la posizione dei testi senza telefono ne' GPS\n", lc); }
    else Serial.println("ERR LOC: servono 6 caratteri, per esempio JN53ml");
  } else if (!strncasecmp(line, "PPGROUP ", 8) || !strncasecmp(line, "PPRELAY", 7) || !strncasecmp(line, "PPD", 3) || !strncasecmp(line, "PPSTOP", 6) || !strncasecmp(line, "PPSTATO", 7)) {
    if (!station) { Serial.println("ERR scheda non pronta"); return; }
    if (!strncasecmp(line, "PPSTATO", 7)) {
      Serial.printf("PP: attivo %s, avvio %d (fermo/ripetitore armato/D armato/...), ora UTC %s, membri %d, avvio fallito %s\n", station->pingPongActive() ? "si" : "no", station->setupState(), utcClock.valid() ? "valida" : "NON valida", station->setupMembers(), station->setupFailed() ? "si" : "no");
    } else if (!strncasecmp(line, "PPSTOP", 6)) {
      station->stopPingPong(); ppFree(); Serial.println("OK ping-pong fermato");
    } else if (station->sending() || station->pingPongActive()) {
      Serial.println("ERR invio o ping-pong in corso (PPSTOP per fermare)");
    } else if (!strncasecmp(line, "PPRELAY", 7)) {
      station->armRelay(); Serial.println("OK ripetitore armato: aspetto l'OFFER di S (il mio nominativo deve stare nell'elenco)");
    } else if (!strncasecmp(line, "PPD", 3)) {
      station->armD(); Serial.println("OK destinatario D armato: imparo ripetitori e parametri dall'OFFER dei ripetitori");
    } else {
      // PPGROUP <destinatario> <rip1,rip2,...> <byte> [gradino] [guardia_ms]
      char* sp = nullptr;
      char tmp[160]; strncpy(tmp, line + 8, sizeof(tmp) - 1); tmp[sizeof(tmp) - 1] = 0;
      const char* dest = strtok_r(tmp, " ", &sp); const char* rl = strtok_r(nullptr, " ", &sp); const char* sz = strtok_r(nullptr, " ", &sp);
      const char* rg = strtok_r(nullptr, " ", &sp); const char* gd = strtok_r(nullptr, " ", &sp);
      const long size = sz ? atol(sz) : 0;
      int nr = 0;
      if (rl) { char rb[100]; strncpy(rb, rl, sizeof(rb) - 1); rb[sizeof(rb) - 1] = 0; char* sp2 = nullptr; for (char* t = strtok_r(rb, ",", &sp2); t && nr < 8; t = strtok_r(nullptr, ",", &sp2)) { strncpy(ppCalls[nr], t, 8); ppCalls[nr][8] = 0; for (char* c = ppCalls[nr]; *c; c++) *c = static_cast<char>(toupper(*c)); nr++; } }
      if (!dest || nr < 1 || size < 16 || size > 24000) { Serial.println("ERR uso: PPGROUP <destinatario> <rip1,rip2,...> <byte 16-24000> [gradino 3-12] [guardia ms]"); return; }
      if (!utcClock.valid()) { Serial.println("ERR serve un'ora UTC valida (GPS, telefono o beacon): vedi ORA"); return; }
      ppFree(); ppObjSize = static_cast<size_t>(size); ppObj = new (std::nothrow) uint8_t[ppObjSize];
      if (!ppObj) { Serial.println("ERR memoria insufficiente"); return; }
      for (size_t i = 0; i < ppObjSize; i++) ppObj[i] = static_cast<uint8_t>((i * 7 + 3) & 255);
      ppLayer = static_cast<uint16_t>((ppObjSize + kPiece - 1) / kPiece);
      Station::PpGroupParams gp;
      gp.dest = dest; gp.nRelays = nr; for (int i = 0; i < nr; i++) gp.relays[i] = ppCalls[i];
      gp.rung = rg ? atoi(rg) : 9; gp.guardS = gd ? atoi(gd) / 1000.0 : 0.15;
      gp.obj = ppObj; gp.size = ppObjSize; gp.layerEnds = &ppLayer; gp.nl = 1; gp.crc = v3::mesh::crc32(ppObj, ppObjSize);
      if (station->startPingPongGroup(gp, nowSec())) Serial.printf("OK avvio del gruppo: %d ripetitori, %u byte, R%d, guardia %.0f ms (circa 10 s per ripetitore prima dei dati)\n", nr, static_cast<unsigned>(ppObjSize), gp.rung, gp.guardS * 1000);
      else { ppFree(); Serial.println("ERR avvio rifiutato (ora non valida o parametri)"); }
    }
  } else if (!strncasecmp(line, "BEACON ", 7)) {
    beaconOn = !strncasecmp(line + 7, "ON", 2);
    prefs.putBool("beacon", beaconOn);
    if (station) { if (beaconOn) station->startBeacon(call, 30.0, nowSec()); else station->stopBeacon(); }
    Serial.printf("OK BEACON %s (uno ogni 30 s, con l'ora se l'orologio e' buono)\n", beaconOn ? "acceso" : "spento");
  } else if (!strncasecmp(line, "CALL ", 5)) {
    char c2[13];
    int k = 0;
    for (const char* p = line + 5; *p && k < 8; p++) if (*p != ' ') c2[k++] = static_cast<char>(toupper(*p));
    c2[k] = 0;
    if (station && station->sending()) { Serial.println("ERR invio in corso"); return; }
    const bool changed = strcmp(call, c2) != 0;
    prefs.putString("call", c2);
    strncpy(call, c2, sizeof(call) - 1);
    rebuild();
    Serial.printf("OK nominativo %s\n", call);
    if (changed) { Serial.printf("riavvio per annunciare il nome Bluetooth \"%s\"...\n", bleName().c_str()); Serial.flush(); delay(300); ESP.restart(); }
  } else if (const FreqParse fp = parseFreq(line, kBoardSx1262); fp.cmd != FreqCmd::NotFreq) {
    if (fp.cmd == FreqCmd::Show) Serial.printf("frequenza %.3f MHz (campo del chip %s)\n", radio.frequencyKhz() / 1000.0, kBoardSx1262 ? "150-960 MHz" : "137-175 e 410-525 MHz");
    else if (fp.cmd == FreqCmd::Invalid) Serial.printf("ERR FREQ %s\n", fp.why);
    else if (station && station->sending()) Serial.println("ERR invio in corso");
    else if (!radio.setFrequencyKhz(fp.khz)) Serial.println("ERR la radio non accetta questa frequenza");
    else { prefs.putUInt("khz", static_cast<uint32_t>(fp.khz + 0.5)); rebuild(); Serial.printf("OK frequenza %.3f MHz (salvata): impostala uguale sull'altra scheda\n", fp.khz / 1000.0); }
  } else if (!strncasecmp(line, "LOG", 3)) {                          // registro delle prove: LOG stampa, LOG CLEAR lo svuota
    if (!strncasecmp(line + 3, " CLEAR", 6)) { tlog.clear(); Serial.println("registro svuotato"); }
    else { Serial.print("--- registro delle prove ---\n"); char b[65]; const size_t tot = tlog.size(); for (size_t off = 0; off < tot;) { const size_t n = tlog.copy(off, b, 64); if (!n) break; b[n] = 0; Serial.print(b); off += n; } Serial.print("--- fine ---\n"); }
  } else if (!strncasecmp(line, "TCXO", 4)) {                         // TCXO ON/OFF (salvato): dichiara che la scheda ha un TCXO, cosi' annuncia anche R12-R14; TCXO mostra lo stato
    const char* a = line + 4;
    while (*a == ' ') a++;
    if (!strncasecmp(a, "ON", 2) || !strncasecmp(a, "OFF", 3)) {
      kTcxo = !strncasecmp(a, "ON", 2);
      prefs.putBool("tcxo", kTcxo);
      rebuild();
      Serial.printf("TCXO %s (salvato): %s\n", kTcxo ? "ON" : "OFF", kTcxo ? "annuncio anche R12-R14 (31,25 / 15,6 / 7,8 kHz): dichiaralo solo se la scheda ha davvero un TCXO, e l'altra stazione deve averlo per usarli" : "R12-R14 non si annunciano");
    } else Serial.printf("TCXO %s (TCXO ON | TCXO OFF); gradini annunciati: maschera 0x%04X\n", kTcxo ? "ON" : "OFF", static_cast<unsigned>(rungMask(kBoardSx1262, kTcxo, radio.frequencyKhz())));
  } else if (!strncasecmp(line, "GPS", 3)) {
    if (!gps.present()) Serial.println("questa scheda non ha il GPS (solo il T-Beam)");
    else if (line[4] == 'O' || line[4] == 'o') {                       // GPS ON / GPS OFF (salvato; spento di base come la v2)
      const bool on = (line[5] == 'N' || line[5] == 'n');
      prefs.putBool("gps", on);
      gps.begin(on);
      if (!on && bridge) bridge->setGps(nullptr);
      Serial.printf("GPS %s\n", on ? "acceso: serve il cielo aperto, il primo fix puo' richiedere alcuni minuti" : "spento");
    } else Serial.printf("GPS %s, %s, %u satelliti (GPS ON | GPS OFF)\n", gps.active() ? "acceso" : "spento", gps.hasFix(millis()) ? "fix" : "nessun fix", static_cast<unsigned>(gps.satellites()));
  } else if (!strncasecmp(line, "DISPLAY", 7)) {
    if (!oled.present()) Serial.println("display OLED non trovato");
    else { oled.enable(line[8] != '0'); Serial.printf("display %s\n", oled.enabled() ? "acceso" : "spento"); }
  } else if (radio.powerCommand(line) || radio.boostCommand(line)) {
    // gestito dal driver radio (BOOST ON RISCHIO | OFF | STATUS)
  } else if (!strncasecmp(line, "ORA", 3)) {                             // ORA mostra la sorgente dell'ora UTC (per i turni), l'incertezza e la guardia dei turni
    const uint32_t nowMs = millis();
    if (!utcClock.valid()) Serial.println("ora UTC: nessuna (serve il GPS di bordo o il cellulare collegato)");
    else {
      const uint64_t u = utcClock.utcMs(nowMs);
      char srcBeacon[48];
      snprintf(srcBeacon, sizeof(srcBeacon), "BEACON di un'altra stazione (%u salti)", static_cast<unsigned>(utcClock.hops()));
      const char* src = utcClock.source() == v3::ClockSource::Beacon ? srcBeacon : utcClock.source() == v3::ClockSource::BoardGps ? (gps.ppsRegular() ? "GPS di bordo con PPS" : "GPS di bordo") : utcClock.source() == v3::ClockSource::PhoneGps ? "GPS del cellulare" : "ora di sistema del cellulare (NTP o GPS)";
      Serial.printf("ora UTC %llu ms Unix (secondo %llu), sorgente %s, incertezza %u ms, guardia dei turni %u ms, aggiornata %u s fa\n", static_cast<unsigned long long>(u), static_cast<unsigned long long>(u / 1000), src,
                    static_cast<unsigned>(utcClock.sigmaMs(nowMs)), static_cast<unsigned>(utcClock.guardMs(nowMs)), static_cast<unsigned>(utcClock.ageMs(nowMs) / 1000));
    }
  } else if (!strncasecmp(line, "FSKRX", 5)) {                                    // FSKRX <gradino> <secondi>: conta i frame di prova mandati da FSKTX sull'altra scheda (banco, senza protocollo)
    benchRx(line + 5);
  } else if (!strncasecmp(line, "FSKTX", 5)) {                                    // FSKTX <gradino> <quanti> <pausa ms>: manda frame di prova numerati
    benchTx(line + 5);
#if !defined(RADIO_SX1262)
  } else if (!strncasecmp(line, "FSKTUNE", 7)) {                                  // FSKTUNE <filtro kHz|0> <gaussiano 0|3|5|10> <preambolo bit|0>: prove sul banco (SX1278); non salvato
    float bw = radio.fskBwNow(); int sh = radio.fskShapeNow(), pre = 0; 
    const int got = sscanf(line + 7, "%f %d %d", &bw, &sh, &pre);
    if (got >= 1) {
      if (got < 3) pre = radio.fskPreNow() == kFskPreambleBits ? 0 : radio.fskPreNow();
      if (radio.setFskTune(bw, sh, pre)) Serial.printf("OK FSK: filtro di ricezione %.1f kHz (0 = automatico), gaussiano %d (0 nessuno, 3/5/10 = BT 0,3/0,5/1,0), preambolo %d bit (non salvato)\n", static_cast<double>(bw), sh, radio.fskPreNow());
      else Serial.println("ERR FSKTUNE <filtro 0-250 kHz> <gaussiano 0|3|5|10> <preambolo 0-512 bit>");
    } else Serial.printf("FSK: filtro %.1f kHz (0 automatico), gaussiano %d, preambolo %d bit. FSKTUNE <filtro> <gaussiano> <preambolo> per cambiare; FSKTUNE 0 0 0 ripristina\n", static_cast<double>(radio.fskBwNow()), radio.fskShapeNow(), radio.fskPreNow());
#endif
#if !defined(RADIO_SX1262)
  } else if (!strncasecmp(line, "FSKAGC", 6)) {                                  // FSKAGC <trigger 0|1|6|7> <afc 0|1>: prove sul banco dell'AGC/AFC in FSK (SX1278); senza argomenti mostra lo stato
    int tr = radio.fskTrigger(), af = radio.fskAfc() ? 1 : 0;
    if (sscanf(line + 6, "%d %d", &tr, &af) >= 1) {
      if (radio.setFskAgc(tr, af != 0)) Serial.printf("OK FSK: trigger AGC/AFC %d, AFC %s (non salvato)\n", tr, af ? "acceso" : "spento");
      else Serial.println("ERR FSKAGC <0 nessuno | 1 interrupt RSSI | 6 preambolo | 7 entrambi> <AFC 0|1>");
    } else Serial.printf("FSK: trigger AGC/AFC %d (0 nessuno, 1 interrupt RSSI, 6 preambolo, 7 entrambi), AFC %s. FSKAGC <trigger> <afc 0|1> per cambiare\n", radio.fskTrigger(), radio.fskAfc() ? "acceso" : "spento");
#endif
  } else if (!strncasecmp(line, "GRADINO", 7)) {                                // GRADINO <0-14> | GRADINO R4 | GRADINO AUTO: blocca la scheda che INVIA a un solo gradino (prove sul campo)
    const char* a = line + 7; while (*a == ' ') a++;
    if (!*a) Serial.printf("gradino: %s. GRADINO <0-14> per bloccarlo (R0-R2 FSK, R3-R14 LoRa), GRADINO AUTO per la negoziazione normale\n", forcedRung < 0 ? "libero (negoziazione normale)" : (String("BLOCCATO a R") + forcedRung).c_str());
    else if (!strncasecmp(a, "AUTO", 4) || !strncasecmp(a, "LIBERO", 6) || !strncasecmp(a, "OFF", 3)) { forcedRung = -1; if (station) station->setForcedRung(-1); Serial.println("OK gradino libero: negoziazione normale"); }
    else {
      if (*a == 'R' || *a == 'r') a++;
      char* e = nullptr; const long r = strtol(a, &e, 10);
      if (e == a || r < 0 || r >= kRungCount) Serial.println("ERR GRADINO <0-14> (R0-R2 FSK, R3-R14 LoRa) oppure GRADINO AUTO");
      else if (!kRungs[r].lora && kBoardSx1262 && r == 0) Serial.println("ERR R0 non esiste sull'SX1262 (150 kbit/s oltre il limite del chip a questa frequenza): scegli R1-R14");
      else {
        forcedRung = static_cast<int>(r); if (station) station->setForcedRung(forcedRung);
        Serial.printf("OK gradino BLOCCATO a R%ld (%s): gli invii di questa scheda vanno a quel gradino, senza salire ne' scendere (non salvato). Servono i due chip con il gradino in comune\n", r, kRungs[r].lora ? "LoRa" : "FSK");
      }
    }
  } else if (!strncasecmp(line, "GAP", 3)) {                                   // GAP <ms>: pausa fra i frame di una raffica (di base 0)
    const long v = atol(line + 3);
    if (line[3] && v >= 0 && v <= 50) { gapMs = static_cast<uint32_t>(v); prefs.putUInt("gap", gapMs); if (station) station->setBurstGapS(gapMs / 1000.0); Serial.printf("OK pausa fra i frame di una raffica: %u ms (salvata)\n", static_cast<unsigned>(gapMs)); }
    else Serial.printf("pausa fra i frame di una raffica: %u ms. GAP <0-50> per cambiarla\n", static_cast<unsigned>(gapMs));
  } else if (!strncasecmp(line, "STATO", 5)) {
    if (!station) { Serial.println("nessun nominativo (CALL xxx)"); return; }
    const ble::LiveBridge::Stats& s = bridge->stats();
    Serial.printf("%s BLE %s, %.3f MHz, gradino R%d%s, invio %s, in RAM %u byte, richieste %u (ripetute %u), scartati %u, oggetti ricevuti %u, errori radio %u, coda persa %u\n", call, bleConnected ? "collegato" : "scollegato",
                  radio.frequencyKhz() / 1000.0, station->link().rung, station->link().lost ? " (in ricerca)" : "", station->sending() ? "in corso" : "fermo", static_cast<unsigned>(bridge->held()), s.pulls, s.repulls, s.dropped, s.rxObjects,
                  static_cast<unsigned>(radio.rxErrors()), static_cast<unsigned>(qDropped));
    Serial.printf("gradino: %s\n", forcedRung < 0 ? "libero" : (String("BLOCCATO a R") + forcedRung).c_str());
    Serial.printf("ciclo massimo %u ms dall'ultimo STATO, pausa fra i frame di una raffica %u ms, interrupt della radio %u\n", static_cast<unsigned>(loopMaxUs / 1000), static_cast<unsigned>(gapMs), static_cast<unsigned>(radio.irqCount())); loopMaxUs = 0;
#if defined(VL3_VOICE_V2)
  } else if (voice && voice->command(line)) {
    // comando della voce V2 (VFREQ, VSHIFT, VPROF, VOL, VMIC, VSTATO): gia' eseguito
#endif
  } else if (line[0]) Serial.println("comandi: CALL <nominativo> | GRADINO <0-14|AUTO> | FSKRX <gr> <s> | FSKTX <gr> <n> <ms> | FSKTUNE <bw> <gauss> <pre> | GAP <ms> | FSKAGC <trigger> <afc> | SENDTEXT <testo> | LOC <locatore> | BEACON ON|OFF | PPGROUP dest rip1,rip2 byte [R] [ms] | PPRELAY | PPD | PPSTOP | PPSTATO | FREQ <MHz> (canale dati) | VFREQ MHz | VSHIFT kHz | VOL n | VMIC dB | VSTATO (voce V2) | MODO [VOCE|DATI|VOCE3|VSTD] | VSTD (voce standard: statistiche) | VCALL <nominativo> | VEXIT (voce V3) | DISPLAY 0|1 | GPS ON|OFF | TCXO ON|OFF | ORA | LOG | WIFI | STATO | POWER <dBm> | BOOST|IOF ON RISCHIO|OFF|STATUS");
}

static void handleSerial() {
  static char line[200];
  static int n = 0;
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      line[n] = 0;
      n = 0;
      handleLine(line);
    } else if (n < static_cast<int>(sizeof(line)) - 1) line[n++] = c;
  }
}

// La risposta di un comando dal Bluetooth: E_CMD [seq, flag (bit 0 = ultimo pezzo), byte], pezzi da 100 byte ogni 40 ms (come il registro)
static char* cmdReply = nullptr;                      // allocata per ogni risposta e liberata a invio finito (prima: 1,4 kB fissi)
static size_t cmdLen = 0, cmdPos = 0;
static uint8_t cmdSeq = 0;
static uint32_t cmdLastMs = 0;
static bool cmdActive = false;
static void runBleCommand(const uint8_t* d, size_t n) {
  char l[200];
  size_t k = n >= 2 ? d[1] : 0;
  if (k > n - 2) k = n >= 2 ? n - 2 : 0;
  if (k > sizeof(l) - 1) k = sizeof(l) - 1;
  memcpy(l, d + 2, k); l[k] = 0;
  while (k && (l[k - 1] == '\r' || l[k - 1] == '\n')) l[--k] = 0;
  Serial.printf("[app] comando: %s\n", l);
  Serial.capture(true);
  handleLine(l);
  Serial.capture(false);
  cmdLen = Serial.capturedLen();
  free(cmdReply); cmdReply = static_cast<char*>(malloc((cmdLen > 3 ? cmdLen : 3) + 4));
  if (!cmdReply) { Serial.release(); cmdActive = false; return; }                // senza memoria l'app non riceve la risposta (il comando e' stato eseguito)
  memcpy(cmdReply, Serial.captured(), cmdLen);
  const bool tr = Serial.truncated();
  Serial.release();
  if (tr && cmdLen > 3) { cmdReply[cmdLen - 3] = '.'; cmdReply[cmdLen - 2] = '.'; cmdReply[cmdLen - 1] = '.'; }
  if (cmdLen == 0) { memcpy(cmdReply, "OK\n", 3); cmdLen = 3; }
  cmdPos = 0; cmdSeq = 0; cmdLastMs = 0; cmdActive = true;
}
static void pumpCmdSend(uint32_t ms) {
  if (!cmdActive || ms - cmdLastMs < 40) return;
  cmdLastMs = ms;
  uint8_t o[3 + 100];
  const size_t want = cmdLen - cmdPos < 100 ? cmdLen - cmdPos : 100;
  o[0] = ble::E_CMD; o[1] = cmdSeq++; o[2] = cmdPos + want >= cmdLen ? 1 : 0;
  memcpy(o + 3, cmdReply + cmdPos, want);
  cmdPos += want;
  linkEvt(o, 3 + want);
  if (o[2] & 1) { cmdActive = false; free(cmdReply); cmdReply = nullptr; }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\nVoLoRa V3 mobile con radio vera (STUDIO) %s, %.3f MHz, %d dBm\n", VL3_CHIP, radio.frequencyKhz() / 1000.0, kPowerDbm);
  pmuBegin();
  SPI.begin(pins::kRadioSclk, pins::kRadioMiso, pins::kRadioMosi, pins::kRadioCs);
  radioOk = radio.begin();
  Serial.println(radioOk ? "radio pronta a R10" : "ERRORE: la radio non parte");
  battery.begin();
  oled.begin();
  prefs.begin("vl3", false);
  { const int pw = prefs.getInt("pwr", boost::kNormalDbm); if (pw != boost::kNormalDbm && !radio.setBasePowerDbm(pw)) Serial.printf("potenza salvata %d dBm non valida: resta %d\n", pw, radio.basePowerDbm()); radio.onBasePower = [](int d) { prefs.putInt("pwr", d); }; if (radio.basePowerDbm() != boost::kNormalDbm) Serial.printf("ATTENZIONE potenza ridotta a %d dBm (salvata): POWER 17 per tornare alla normale\n", radio.basePowerDbm()); }
  { const uint32_t k = prefs.getUInt("khz", 0); if (k && !radio.setFrequencyKhz(k)) Serial.printf("frequenza salvata %u kHz non valida: resta %.3f MHz\n", static_cast<unsigned>(k), radio.frequencyKhz() / 1000.0); }
  kTcxo = prefs.getBool("tcxo", false);
  if (kTcxo) Serial.println("TCXO dichiarato (salvato): annuncio anche R12-R14. TCXO OFF per toglierlo");
  { const String l = prefs.getString("loc", ""); if (l.length() == 6) { memcpy(fixedLoc, l.c_str(), 6); fixedLoc[6] = 0; } }
  beaconOn = prefs.getBool("beacon", false);
  gapMs = prefs.getUInt("gap", 0);
  const String saved = prefs.getString("call", "");
  strncpy(call, saved.c_str(), sizeof(call) - 1);
#if defined(VL3_VOICE_V2)
  { int m = prefs.getUChar("vmode", 255);                 // tre modi (05/12/2026): 0 Dati (di base, come il firmware senza voce), 1 Voce V2, 2 Voce V3; "vmodo" e' il valore delle versioni precedenti
    if (m == 255) m = prefs.getBool("vmodo", false) ? 1 : 0;
    if (m < 0 || m > 3) m = 0;
    curMode = m; voiceMode = m == 1; voiceV3Mode = m == 2; voiceStdMode = m == 3;
    snprintf(lastPeer, sizeof(lastPeer), "%.9s", prefs.getString("vlast", "").c_str()); }
#endif
  if (curMode == 0) oled.startAsync();                      // modo Dati: il trasferimento dei 1024 byte all'OLED va in un task, il ciclo principale non si ferma 25 ms
  kQueue = curMode != 0 ? 12 : 24;
  queue = new (std::nothrow) Frame[kQueue];
  if (!queue) Serial.println("ERRORE: memoria insufficiente per la coda del Bluetooth");
  if (curMode == 0) {                                     // modo Dati: i buffer di ricezione delle immagini (34 KB); in modo Voce restano liberi per la voce V2
    rxBuf = new (std::nothrow) uint8_t[kRxMax];
    rxLen = new (std::nothrow) uint8_t[kRxMax / kPiece];
    rxCap = rxBuf && rxLen ? kRxMax : 0;
    if (!rxCap) Serial.println("ERRORE: memoria insufficiente per il buffer di ricezione delle immagini");
  }
  autoBack.arm(curMode == 0 && prefs.getBool("vauto", false), millis());
  if (autoBack.armed()) Serial.println("[avvio] modo Dati aperto da una richiesta in voce: torno alla voce dopo 5 minuti senza dati (menu: Passa alla VOCE per tornare subito)");
  Serial.printf("[avvio] modo %s, buffer di ricezione %u byte, heap libero %u byte\n", voiceStdMode ? "VOCE STD (voce standard V3, Codec2 3200, niente immagini)" : voiceV3Mode ? "VOCE V3 (voce diretta a scalini, niente immagini)" : voiceMode ? "VOCE (voce V2, niente immagini)" : "DATI (immagini, voce spenta)", static_cast<unsigned>(rxCap), static_cast<unsigned>(ESP.getFreeHeap()));
  rebuild();
  gps.begin(prefs.getBool("gps", false));
  Serial.printf("[avvio] heap libero dopo la Station: %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
  Serial.printf("nominativo: %s\n", call[0] ? call : "(non impostato: scrivi CALL IU5HJU)");

  passkey = 100000 + (esp_random() % 900000);           // codice a 6 cifre per l'accoppiamento (sulla seriale; lo schermo OLED dopo)
  NimBLEDevice::init(bleName().c_str());
  Serial.printf("nome Bluetooth: %s\n", bleName().c_str());
  { v3::disp::Screen st; v3::disp::buildStartup(call, LCR_VERSION, &st); oled.showNow(st); delay(1800); }      // la versione del firmware all'accensione, come la v2
  NimBLEDevice::setMTU(185);
  NimBLEDevice::setSecurityAuth(true, true, true);       // bonding, MITM, connessioni sicure LE: niente "Just Works"
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityPasskey(passkey);
  NimBLEServer* server = NimBLEDevice::createServer();
  static ServerCb serverCb;
  server->setCallbacks(&serverCb);
  NimBLEService* svc = server->createService(kService);
  static CmdCb cmdCb;
  static DataCb dataCb;
  NimBLECharacteristic* cmd = svc->createCharacteristic(kCmd, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  cmd->setCallbacks(&cmdCb);
  NimBLECharacteristic* dataIn = svc->createCharacteristic(kDataIn, NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  dataIn->setCallbacks(&dataCb);
  chEvt = svc->createCharacteristic(kEvt, NIMBLE_PROPERTY::NOTIFY);
  chDataOut = svc->createCharacteristic(kDataOut, NIMBLE_PROPERTY::NOTIFY);
  svc->start();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(kService);
  adv->setScanResponse(true);
  adv->start();
  Serial.printf("BLE acceso. Codice di accoppiamento: %06u\n", static_cast<unsigned>(passkey));
  pinMode(pins::kPtt, pins::kPttHasInternalPullup ? INPUT_PULLUP : INPUT);   // PTT: come la v2
  pinMode(pins::kVolume, INPUT_PULLUP);                  // volume (facoltativo): se manca resta alto e non fa nulla
  Serial.printf("[avvio] heap libero dopo il Bluetooth: %u byte (blocco massimo %u)\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
#if defined(VL3_VOICE_V2)
  if (voiceMode && call[0] && radioOk) {                   // la voce V2 parte solo in modo Voce, dopo la radio del V3 (la riprende per se': i dati V3 la riavranno a comando)
    v3::vv2::voiceLogHook = [](const char* l) { tlog.addf(nowSec(), "voce: %s", l); };     // gli eventi della voce vanno nel registro (LOG e C_LOG)
    voice = new v3::vv2::Host();
    voice->toDataHook = []() { radio.setRung(radio.rung()); };
    const bool voiceOk = voice->begin(call, radio.basePowerDbm(), prefs);
    if (voiceOk) tlog.addf(nowSec(), "voce V2 pronta (heap libero %u byte)", static_cast<unsigned>(ESP.getFreeHeap()));
    else tlog.addf(nowSec(), "voce V2 NON partita: %s", voice->failReason());
    if (!voiceOk) { Serial.printf("ERRORE: la voce V2 non parte (%s): la scheda resta senza voce (solo dati V3)\n", voice->failReason()); setNotice("VOCE V2 ERRORE"); }
    Serial.printf("[avvio] heap libero dopo la voce V2: %u byte, stack libero minimo del loopTask %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  }
  radio.onBasePower = [](int d) { prefs.putInt("pwr", d); if (voice) voice->setPower(d); };
  if (voiceV3Mode) {                                       // modo Voce V3: audio, Codec2 e radio V3 (niente voce V2, niente immagini); chi ha chiesto la voce V3 in voce chiama appena riparte
    if (call[0] && radioOk) {
      vboard = new (std::nothrow) v3::vdb::Board();
      uint8_t p7[7]; posBlock7(p7);
      const bool ok = vboard && vboard->begin(call, p7, &radio, prefs.getInt("vvol", lcr::kDefaultVolume), prefs.getInt("vmic", lcr::kDefaultMicFloorDb));
      if (ok) {
        tlog.addf(nowSec(), "voce V3 pronta (heap libero %u byte)", static_cast<unsigned>(ESP.getFreeHeap()));
        const String peer = prefs.getString("vpeer", "");
        if (prefs.getBool("vcall", false) && peer.length()) {
          prefs.putBool("vcall", false);                   // una volta sola: un riavvio normale non richiama
          if (vboard->session().call(peer.c_str(), nowS())) { snprintf(lastPeer, sizeof(lastPeer), "%.9s", peer.c_str()); Serial.printf("[voce V3] chiamo %s (accordo in voce)\n", peer.c_str()); }
        } else if (peer.length()) Serial.printf("[voce V3] aspetto la chiamata di %s (o di chiunque mi chiami)\n", peer.c_str());
      } else { Serial.printf("ERRORE: la voce V3 non parte (%s)\n", vboard ? vboard->failReason() : "memoria"); setNotice("VOCE V3 ERRORE"); tlog.addf(nowSec(), "voce V3 NON partita: %s", vboard ? vboard->failReason() : "memoria"); }
    } else Serial.println("[avvio] modo Voce V3: serve il nominativo (CALL) e la radio pronta");
  }
  if (voiceStdMode) {                                      // modo Voce standard V3: audio, Codec2 3200 e radio a R5 (niente voce V2, niente immagini, niente sessione): si parla a turni con il PTT
    if (call[0] && radioOk) {
      sboard = new (std::nothrow) v3::vsb::Board();
      uint8_t p7[7]; posBlock7(p7);
      const bool ok = sboard && sboard->begin(call, p7, &radio, static_cast<long>(radio.frequencyKhz() * 1000.0 + 0.5), prefs.getInt("vvol", lcr::kDefaultVolume), prefs.getInt("vmic", lcr::kDefaultMicFloorDb));
      if (ok) tlog.addf(nowSec(), "voce standard pronta (heap libero %u byte)", static_cast<unsigned>(ESP.getFreeHeap()));
      else { Serial.printf("ERRORE: la voce standard non parte (%s)\n", sboard ? sboard->failReason() : "memoria"); setNotice("VOCE STD ERRORE"); tlog.addf(nowSec(), "voce standard NON partita: %s", sboard ? sboard->failReason() : "memoria"); }
    } else Serial.println("[avvio] modo Voce STD: serve il nominativo (CALL) e la radio pronta");
  }
#endif
  menuSetup();
#if defined(VL3_VOICE_V2)
  if (curMode == 0) {                                      // modo Dati: il suono dei tasti (un'uscita audio piccola, solo trasmissione); se non parte si va avanti senza
    const uint32_t h0 = ESP.getFreeHeap();
    const bool kb = keyBeeper.begin(prefs.getInt("vvol", lcr::kDefaultVolume));
    Serial.printf("[avvio] suono dei tasti %s (heap usato %u byte, libero %u)\n", kb ? "pronto" : "NON disponibile", static_cast<unsigned>(h0 - ESP.getFreeHeap()), static_cast<unsigned>(ESP.getFreeHeap()));
  }
#endif
  {                                                      // perche' la scheda si e' riavviata: un blocco o un calo di tensione in trasmissione fa cadere il Bluetooth e sembra "telefono sparito"
    const esp_reset_reason_t rr = esp_reset_reason();
    const char* why = rr == ESP_RST_POWERON ? "accensione" : rr == ESP_RST_SW ? "riavvio da programma" : rr == ESP_RST_PANIC ? "ERRORE DEL PROGRAMMA (panic)" : rr == ESP_RST_INT_WDT ? "BLOCCO (watchdog di interrupt)" :
                      rr == ESP_RST_TASK_WDT ? "BLOCCO (watchdog di task)" : rr == ESP_RST_WDT ? "BLOCCO (watchdog)" : rr == ESP_RST_BROWNOUT ? "CALO DI TENSIONE (brownout)" : rr == ESP_RST_EXT ? "reset esterno" : rr == ESP_RST_DEEPSLEEP ? "uscita dal sonno" : "altro";
    Serial.printf("ultimo riavvio: %s\n", why);
    tlog.addf(nowSec(), "ultimo riavvio: %s", why);
  }
  tlog.addf(nowSec(), "avvio: %s, firmware %s, %s, %.3f MHz, Bluetooth acceso", VL3_CHIP, LCR_VERSION, call[0] ? call : "(senza nominativo)", radio.frequencyKhz() / 1000.0);
}

void loop() {
  static uint32_t lastUs = 0; { const uint32_t u = micros(); if (lastUs && u - lastUs > loopMaxUs) loopMaxUs = u - lastUs; lastUs = u; }
  Frame f;
  while (pop(&f)) {
    if (f.kind == 2 || f.kind == 3) {                    // un telefono si collega (2) o si scollega (3) via Bluetooth
      const bool up = f.kind == 2;
      bleLink = up;
      const bool any = bleLink;
      if (any != bleConnected) { bleConnected = any; if (bridge) { if (any) bridge->onConnect(); else bridge->onDisconnect(); } }
      Serial.printf("[Bluetooth] telefono %s\n", up ? "collegato" : "scollegato");
      tlog.addf(nowSec(), "telefono %s (Bluetooth)", up ? "collegato" : "scollegato");
    }
    else if (f.kind == 0 && f.len >= 1 && f.d[0] == ble::C_LOG) startLogSend();
    else if (f.kind == 0 && f.len >= 2 && f.d[0] == ble::C_CMD) runBleCommand(f.d, f.len);
    else if (f.kind == 0 && f.len >= 1 && f.d[0] == ble::C_SYSOP_TX) {                   // comando del Sysop gia' firmato dall'app (V2, modo 5): la scheda lo trasmette tale e quale in voce V2
      uint8_t esito = 0xFE;                                                              // 0xFE = questo firmware non ha la voce V2
#if defined(VL3_VOICE_V2)
      if (voice && voice->ok()) esito = voice->sysopTx(f.d + 1, f.len - 1, millis());
#endif
      const uint8_t o[2] = {ble::E_SYSOP, esito};
      linkEvt(o, 2);
      tlog.addf(nowSec(), "comando Sysop dal telefono: %s", esito == 1 ? "trasmesso" : esito == 0xFE ? "senza voce V2" : "rifiutato");
    }
    else if (bridge) { if (f.kind == 0) bridge->onCommand(f.d, f.len); else if (f.kind == 1) bridge->onData(f.d, f.len); }
  }
  handleSerial();
#if defined(VL3_VOICE_V2)
  if (voice && voice->ok()) {                                                            // risposta di un ripetitore a un comando del Sysop: al telefono, che la verifica con la chiave
    uint8_t w[64]; int8_t rs, sn;
    const size_t wn = voice->takeSysopRx(w, sizeof(w), &rs, &sn);
    if (wn) { uint8_t o[3 + 64]; o[0] = ble::E_SYSOP_RX; o[1] = static_cast<uint8_t>(rs); o[2] = static_cast<uint8_t>(sn); memcpy(o + 3, w, wn); linkEvt(o, 3 + wn); }
  }
#endif
  pumpLogSend(millis());
  pumpCmdSend(millis());
  checkButtons(millis());
#if defined(VL3_VOICE_V2)
  if (voiceStdMode) {                                         // voce standard V3: i turni a PTT e l'audio; niente Station, sessione ne' voce V2
    const double nw = nowS();
    if (sboard && sboard->ok()) {
      static uint32_t lastPosMsS = 0;
      if (millis() - lastPosMsS >= 1000) { lastPosMsS = millis(); uint8_t p7[7]; posBlock7(p7); sboard->setPosition(p7); }
      sboard->loop(millis(), nw, pttButton.pressed() && pttArmed && !menuSys.anyOpen());
      static char lastHeardCall[10] = "";
      const char* rc = sboard->station().rxCall();
      if (rc[0] && strcmp(rc, lastHeardCall) != 0) { snprintf(lastHeardCall, sizeof(lastHeardCall), "%.9s", rc); Serial.printf("[voce std] sento %s (RSSI %.0f dBm)\n", rc, sboard->station().lastRssi()); tlog.addf(nowSec(), "voce std: sento %s", rc); }
    }
    if (bridge) bridge->poll(nw);
    updateDisplay(nw);
    delay(1);
    return;
  }
  if (voiceV3Mode) {                                          // voce diretta V3: la sessione e l'audio; niente Station ne' voce V2
    const double nw = nowS();
    if (vboard && vboard->ok()) {
      static uint32_t lastPosMs3 = 0;
      if (millis() - lastPosMs3 >= 1000) { lastPosMs3 = millis(); uint8_t p7[7]; posBlock7(p7); vboard->setPosition(p7); }
      vboard->loop(millis(), nw, pttButton.pressed() && pttArmed && !menuSys.anyOpen());
      static v3::vd::State lastSt = v3::vd::State::Listening;
      const v3::vd::State st = vboard->session().state();
      if (st != lastSt) {
        static const char* const nm[] = {"in ascolto", "chiamo", "ho risposto", "COLLEGATI", "nessuna risposta", "collegamento troppo debole"};
        Serial.printf("[voce V3] %s%s%s\n", nm[static_cast<int>(st)], vboard->session().peer()[0] ? " con " : "", vboard->session().peer());
        tlog.addf(nowSec(), "voce V3: %s %s", nm[static_cast<int>(st)], vboard->session().peer());
        if (st == v3::vd::State::Connected) { snprintf(lastPeer, sizeof(lastPeer), "%.9s", vboard->session().peer()); prefs.putString("vlast", lastPeer); Serial.printf("[voce V3] modo %s a R%d, livello %.0f dBm\n", v3::vd::modeInfo(vboard->session().mode()).name, v3::vd::modeInfo(vboard->session().mode()).rung, vboard->session().peerLevelDbm()); }
        lastSt = st;
      }
    }
    if (bridge) bridge->poll(nw);
    updateDisplay(nw);
    delay(1);
    return;
  }
  if (voiceMode && voice && voice->ok()) {                    // richiesta di dati in voce (05/12/2026): come e' finita decide il riavvio in modo Dati
    if (voice->askOpen()) {
      switch (voice->askPoll(nowS())) {
        case v3::vv2::Host::AskEnd::Go:
          if (v3::dr::isVoiceKind(voice->askKind())) { goVoice(voice->askKind(), true); }
          else { Serial.println("[dati] il destinatario ha accettato: passo ai dati"); tlog.addf(nowSec(), "richiesta accettata: passo ai dati"); switchMode(0, true); }
          break;
        case v3::vv2::Host::AskEnd::Denied: Serial.println("[voce] il destinatario ha rifiutato"); if (bridge && askFromPhone) bridge->askResult(ble::ERR_ASK_NO); break;
        case v3::vv2::Host::AskEnd::NoAnswer: Serial.println("[voce] nessuna risposta alla richiesta"); if (bridge && askFromPhone) bridge->askResult(ble::ERR_ASK_TIMEOUT); break;
        default: break;
      }
    }
    { const int g = voice->takeGoKind();                                   // ho accettato io (tasto SI): dati = riavvio in modo Dati, diretta = a caldo
      if (g >= 0) {
        if (v3::dr::isVoiceKind(static_cast<uint8_t>(g))) goVoice(static_cast<uint8_t>(g), false);
        else { Serial.println("[dati] ho accettato: passo ai dati"); tlog.addf(nowSec(), "ho accettato: passo ai dati"); setNotice("RIAVVIO IN DATI..."); switchMode(0, true); }
      } }
  }
  if (curMode == 0 && autoBack.armed()) {                       // modo Dati aperto da una richiesta: torna alla voce dopo 5 minuti senza trasmettere ne' ricevere
    const bool busy = station && (station->sending() || station->receiver().receiving());
    if (autoBack.due(millis(), busy)) { Serial.println("[modo] 5 minuti senza dati: torno alla voce"); tlog.addf(nowSec(), "torno alla voce (5 minuti senza dati)"); setNotice("TORNO ALLA VOCE..."); switchMode(1); }
  }
#endif
  if (!station) { updateDisplay(nowS()); delay(5); return; }
  const double now = nowS();
  bool dataMode = true;
#if defined(VL3_VOICE_V2)
  if (curMode == 0 && bridge) bridge->setRadio(3, 0, 0);         // modo Dati: la voce e' spenta (E_RADIO modo 3)
  if (voice && voice->ok()) {                              // radio unica: voce V2 di base, dati V3 a comando (radio_arb.h)
    bool wants = station->wantsRadio(now);
    const bool dbusy = station->sending() || (station->receiver().receiving() && now - station->lastRxAt() < 30.0);
    {                                                      // dialogo in voce prima dei dati V3: chiedo al destinatario, aspetto SI o NO (data_request.h)
      int why = 0;
      const bool go = voice->gateSend(now, station->sending(), bridge ? bridge->sendDest() : "", bridge ? bridge->sendKind() : 0, bridge ? bridge->sendSize() : 0, &why);
      if (why && bridge) { bridge->abortSend(static_cast<uint8_t>(why)); tlog.addf(now, "invio non partito: %s", why == 102 ? "il destinatario ha risposto NO" : "nessuna risposta alla richiesta in voce"); }
      if (!go) wants = false;
    }
    dataMode = voice->loop(millis(), now, wants, dbusy);
    if (bridge) bridge->setRadio(dataMode ? 2 : 1, voice->directStandard() ? 1 : 0, voice->voiceBusy() ? 1 : 0);      // lo stato voce/dati arriva al telefono (E_RADIO)
    static uint32_t lastPosMs = 0;                         // la posizione per la voce: GPS, telefono o locatore fisso (sempre trasmessa)
    if (millis() - lastPosMs >= 1000) {
      lastPosMs = millis();
      v3::Position vp;
      const bool have = (bridge && bridge->hasPosition() && v3::positionFromBlock(bridge->positionBlock(), vp)) || (fixedLoc[0] && v3::locatorToPosition(fixedLoc, vp));
      lcr::Position lp; lp.valid = have && vp.valid; lp.fromGps = vp.fromGps; lp.latE7 = vp.latE7; lp.lonE7 = vp.lonE7;
      voice->setPosition(lp, have ? vp : v3::Position());
    }
  }
#endif
  if (dataMode) { radio.service(*station, now); station->poll(now); }
  bridge->poll(now);
  logChanges(now);
  updateDisplay(now);
  delay(1);
}
