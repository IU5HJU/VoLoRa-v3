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
#include "data_dialog.h"                           // dialogo con il nodo prima dei dati (invio via nodo, in modo Dati)
#include "beacon_time.h"                         // ora dai BEACON e dai CQ della voce diretta (onTimeRef)
#include "display_oled.h"
#include "freq.h"
#include "gps_board.h"
#include "position.h"
#include "loop_stat.h"                          // misura del ciclo principale (17/12/2026)
#include "pos_beacon.h"                          // posizione GPS automatica a R10 (decisioni del 16-17/12/2026, docs/posizione-r10-v3.md)
#include "texts.h"
#include "send_phase.h"
#include "live_bridge.h"
#include "menu.h"
#include "menu_v3.h"
#include "pmu.h"
#include "radio_board.h"
#include "audio_tests.h"                           // MICMIS, TONI, PROVACODEC: configurazione e verifica dell'audio (solo con -DVL3_VOICE_V2)
#include "voice_direct_board.h"                   // la voce V3 del mobile (standard = sessione bloccata, e diretta): un solo audio, un solo Codec2, un solo PTT; solo con -DVL3_VOICE_V2
#include "testlog.h"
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
// Il riavvio chiesto da un comando (CALL cambiato, MODO da e verso i Dati, BTCODICE NUOVO) parte DOPO che la risposta e' uscita: prima la scheda si riavviava dentro il comando e l'app via Bluetooth non
// riceveva nessuna risposta («nessuna risposta dalla scheda»). Dalla seriale e' lo stesso: mezzo secondo dopo il messaggio.
static bool restartPending = false;
static uint32_t restartReqMs = 0;
static void requestRestart() { restartPending = true; restartReqMs = millis(); }
static bool bleLink = false;                             // un telefono e' collegato via Bluetooth
static bool bleConnected = false;                        // (nome storico) un telefono e' collegato, in uno dei due modi

static volatile uint16_t bleMtu = 23;                    // MTU negoziato col telefono (23/12/2026: serve a scegliere la dimensione dei pezzi verso il telefono)
class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, ble_gap_conn_desc*) override { bleMtu = 23; push(2, nullptr, 0); }
  void onDisconnect(NimBLEServer*) override { bleMtu = 23; push(3, nullptr, 0); NimBLEDevice::startAdvertising(); }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc*) override { bleMtu = mtu; }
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
static void bleData(const uint8_t* d, size_t n) { if (!chDataOut) return; chDataOut->setValue(d, n); chDataOut->notify(); }      // NimBLE 1.4.2: notify() non dice se e' partita


// verso il telefono: solo Bluetooth (il Wi-Fi e il WebSocket sono stati tolti)
static void linkEvt(const uint8_t* d, size_t n) { if (bleLink) bleEvt(d, n); }
static bool linkData(const uint8_t* d, size_t n) { if (!bleLink) return false; bleData(d, n); return true; }
static const char* linkWord() { return "Bluetooth"; }

static v3::TestLog tlog;
static double nowSec() { return esp_timer_get_time() / 1e6; }

// avviso a tempo sul display (riga 38), come gli avvisi della v2
static char noticeText[24] = "";
static uint32_t noticeUntilMs = 0;
static void setNotice(const char* t) { snprintf(noticeText, sizeof(noticeText), "%.21s", t); noticeUntilMs = millis() + v3::disp::kNoticeMs; }
// Stato della RICEZIONE di un oggetto (24/12/2026): avviso fisso sull'OLED e evento E_RXSTATE verso l'app. Fasi: 0 niente, 1 avviso (valore = secondi al SI automatico), 2 riavvio in Dati,
// 3 pronta e in attesa del mittente, 4 ricevo (valore = percento). Si manda al ponte appena esiste (rxPump) e di nuovo dopo il saluto del telefono.
static uint8_t rxPh = 0, rxVal = 0; static char rxFrom[13] = "", rxWhat[17] = "", phaseNotice[24] = ""; static bool rxDirty = false; static double rxPh3At = 0;
static void rxSet(uint8_t ph, uint8_t val, const char* from, const char* what, const char* notice) {
  char f[13], w[17]; snprintf(f, sizeof(f), "%.12s", from ? from : ""); snprintf(w, sizeof(w), "%.16s", what ? what : "");
  char n[24]; snprintf(n, sizeof(n), "%.21s", notice ? notice : "");
  if (ph == rxPh && val == rxVal && !strcmp(f, rxFrom) && !strcmp(w, rxWhat) && !strcmp(n, phaseNotice)) return;
  if (ph == 3 && rxPh != 3) rxPh3At = nowSec();
  rxPh = ph; rxVal = val; memcpy(rxFrom, f, sizeof(f)); memcpy(rxWhat, w, sizeof(w)); memcpy(phaseNotice, n, sizeof(n)); rxDirty = true;
}

#if defined(VL3_VOICE_V2)
static void soundArrival();                              // il segnale di un oggetto che arriva dalla radio (definito piu' sotto)
#endif
// Il «SI» del nodo (ERR_ASK_GO) e' una tappa NORMALE dell'invio via richiesta in voce, non un errore: prima cadeva nel ramo generico e l'OLED scriveva «ERRORE DEL TELEFONO» anche se l'invio poi partiva (log dell'autore, 22/12/2026).
// Gli altri codici sconosciuti ora dicono il numero, per capire di che errore si tratta.
static const char* errNoticeText(uint8_t code) { static char b[24]; snprintf(b, sizeof(b), "ERRORE TEL. %u", static_cast<unsigned>(code)); return b; }
struct PhoneSink : ble::LiveSink {
  void evt(const uint8_t* d, size_t n) override {
#if defined(VL3_VOICE_V2)
    if (n >= 1 && d[0] == ble::E_RX) soundArrival();                                  // un oggetto sta arrivando dalla radio: lo si sente (anche con il telefono in tasca)
#endif
    if (n >= 4 && d[0] == ble::E_DONE) setNotice(d[3] == ble::DONE_DELIVERED ? "CONSEGNATO" : d[3] == ble::DONE_CANCELLED ? "ANNULLATO" : "INVIO FALLITO");
    else if (n >= 4 && d[0] == ble::E_ERR) setNotice(d[3] == ble::ERR_NO_POSITION ? "MANCA LA POSIZIONE" : d[3] == ble::ERR_NO_CALL ? "IMPOSTA NOMINATIVO" : d[3] == ble::ERR_BUSY ? "OCCUPATO" : d[3] == ble::ERR_ASKING ? "CHIEDO IN VOCE..." : d[3] == ble::ERR_ASK_NO ? "RIFIUTATO" : d[3] == ble::ERR_ASK_TIMEOUT ? "NESSUNA RISPOSTA" : d[3] == ble::ERR_ASK_GO ? "NODO: SI, INVIO..." : d[3] == ble::ERR_MODE ? "SCHEDA IN VOCE" : errNoticeText(d[3]));
    if (!bleConnected) return;
    linkEvt(d, n);
  }
  void log(const char* line) override { tlog.add(nowSec(), line); Serial.printf("[prova] %s\n", line); }
  size_t chunkMax() override { const uint16_t m = bleMtu; return m >= 100 ? (m - 8 > 172 ? 172 : m - 8) : 48; }          // MTU negoziato: fino a 172 byte per notifica; MTU piccolo: 48 come prima
  bool rxChunk(uint16_t obj, uint32_t off, const uint8_t* d, size_t n) override {
    // dalla radio al telefono: obj(2) offset(3) byte, a pezzi piccoli (MTU minimo 64)
    if (!bleConnected || n > 176) return false;
    uint8_t f[181];
    f[0] = obj >> 8; f[1] = obj & 255; f[2] = (off >> 16) & 255; f[3] = (off >> 8) & 255; f[4] = off & 255;
    memcpy(f + 5, d, n);
    return linkData(f, 5 + n);                                   // il ritmo lo da' il ponte (un pezzo ogni 15 ms): NimBLE 1.4.2 perde le notifiche a raffica quando i buffer sono pochi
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
static bool soloNodoProva = false;      // PROVA A BANCO (27/12/2026): ignora i messaggi via nodo arrivati in diretto; in RAM, spento a ogni accensione; lo accende e lo rimanda l'app (comando SOLONODO)
static v3::msg::Engine* msgEngine = nullptr;      // messaggi di testo della chat (22/12/2026): solo modo Dati; mai provato su una scheda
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
// Con la voce il setup() usa piu' stack (Codec2, I2S, impostazioni della v2): lo stack del loopTask passa da 8 KB (predefinito) a 12 KB, altrimenti "A stack overflow in task loopTask" e riavvio continuo con il nominativo impostato (04/12/2026)
// 20 KB dal 04/12/2026. Con 12 KB il primo PTT dava "Stack canary watchpoint triggered (loopTask)"; con 16 KB ancora (backtrace: tre frame da 4,1 KB uno dentro l'altro, la codifica Codec2, piu' il resto: oltre 16,2 KB di stack usati e non ancora finito).
// Con 20 KB e la coda a 12 posti / registro da 3 KB Codec2 parte (soglia misurata: con 57,6 KB liberi dopo il rilascio del blocco per Codec2 non parte, con 65,8 e 67,8 si')
size_t getArduinoLoopTaskStackSize(void) { return 20480; }
#endif
constexpr int kVoiceStd = 1, kVoiceDirect = 2;       // i due modi con la voce (curMode)
static int curMode = 0;                               // modo in uso (08/12/2026): 0 Dati, 1 Voce standard (V3 bloccata a Codec2 3200), 2 Voce diretta (Codec2 da 3200 a 700C); fra 1 e 2 si passa a caldo, da/verso 0 con il riavvio
// Ricerca automatica della voce diretta (11/12/2026): le stazioni trovate a R10 e quella scelta per «Chiama»
#if defined(VL3_VOICE_V2)
static v3::vd::Found foundList[v3::vd::kMaxFound];
static int foundN = 0, foundIdx = 0;
static char foundTarget[10] = "";                    // la stazione scelta: la piu' forte finche' l'operatore non ne sceglie un'altra («Prossima»)
static bool foundPicked = false;
static void refreshFound();
static void foundInfo(const v3::vd::Found& f, char* out, size_t cap);
#endif
static char lastPeer[10] = "";                        // l'ultima stazione sentita in voce standard o con cui si e' fatta la voce diretta V3 (salvata: "vlast"), per «Chiama l'ultimo» (docs/voce-v2-nel-v3.md 6l: la chiamata va «all'ultima stazione ascoltata»)
#if defined(VL3_VOICE_V2)
static v3::vdb::Board* hub = nullptr;                  // la voce V3 del mobile: standard (sessione bloccata a 3200 su R5) e diretta, con un solo audio e un solo Codec2 (voice_direct_board.h)
static char stdPeer[10] = "";                         // l'ultima stazione sentita parlare in voce standard (per lo schermo)
static v3::KeyBeeper keyBeeper;                       // suono dei tasti nel modo Dati (key_beep.h)
static int audioVolume() { return curMode != 0 && hub && hub->ok() ? hub->volume() : keyBeeper.volume(); }     // il livello dell'audio in uso: altoparlante nei modi Voce, suono dei tasti nel modo Dati
#endif
static int forcedRung = -1;                         // GRADINO: gradino bloccato per gli invii di questa scheda (-1 = negoziazione normale); non si salva
static uint32_t gapMs = 0;                           // pausa fra i frame di una raffica (PROBE e dati), in ms; GAP <ms> la cambia. Di base 0 come prima (con 6 l'invio delle immagini si e' fermato a R10, 04/12/2026): e' un esperimento, non un'impostazione
static v3::LoopStat loopStat;                        // giri del loop: massimo, medio, lenti (stampato ogni 60 s e a ogni fine invio)
static void loopStatPrint() {
  Serial.printf("[misura] ciclo: massimo %u ms, medio %u us, giri oltre 50 ms %u su %u; heap libero %u, minimo %u, blocco massimo %u\n", static_cast<unsigned>(loopStat.maxUs() / 1000), static_cast<unsigned>(loopStat.avgUs()),
                static_cast<unsigned>(loopStat.slow()), static_cast<unsigned>(loopStat.count()), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
  loopStat.reset();
}
static uint32_t loopMaxUs = 0;                       // durata massima di un giro del ciclo principale dall'ultimo STATO: se e' lunga, la radio non viene servita in tempo
static bool beaconOn = false;                         // BEACON periodico con l'ora (BEACON ON)
static v3::UtcClock utcClock;                       // ora UTC per i turni: GPS di bordo (T-Beam) o cellulare collegato (C_TIME); vince l'incertezza minore
static char call[13] = "";

// ---- L'AVVISO DEL NODO (13/12/2026, logica dell'autore): il nodo che ha un oggetto per me mi chiama con lo stesso testo con cui una mobile chiama il nodo, «V3 N>B IMG 9KB A», prima a R5 (se sono in voce)
// e poi a R10 (se sono gia' in modo Dati). Rispondo SI con il PTT o dal telefono (AVVISO SI): in voce la risposta esce a R5 e la scheda passa al modo Dati (riavvio); in Dati resto cosi'. Poi il nodo comincia
// la negoziazione a R10 e l'immagine arriva come da qualunque mittente (con il telefono collegato). NO dal telefono (AVVISO NO) o ignorando l'avviso per 20 s. Logica del testo: data_request.h (Responder).
static v3::dr::Responder askIn;
static bool askShown = false, askYesToDati = false;
static double askIgnoreUntil = 0;                           // dopo una risposta le ripetizioni dello stesso avviso non riaprono il dialogo
static uint32_t askSeenText = 0;
#if defined(VL3_VOICE_V2)
// Suoni dell'avviso e dell'arrivo (14/12/2026): una breve sequenza di toni, un tono ogni 240 ms; in voce suona l'altoparlante della voce, in Dati quello dei tasti.
static uint32_t askSeqMs = 0;                                                       // l'ultimo segnale dell'avviso (si ripete ogni 8 s)
static uint16_t sndHz[6]; static uint8_t sndN = 0, sndI = 0; static uint32_t sndAt = 0;
static void playSeq(const uint16_t* hz, uint8_t n) { if (n > 6) n = 6; for (uint8_t i = 0; i < n; i++) sndHz[i] = hz[i]; sndN = n; sndI = 0; sndAt = millis(); }
static void soundPump() {
  if (sndI >= sndN || millis() < sndAt) return;
  const uint16_t hz = sndHz[sndI++]; sndAt = millis() + 240;
  if (curMode != 0 && hub && hub->ok() && hub->audio()) hub->audio()->beep(hz, 140); else keyBeeper.beep(hz, 140);
}
static void soundNotice() { static const uint16_t q[3] = {880, 1100, 1320}; playSeq(q, 3); }       // un avviso per me: tre toni che salgono (si ripete finche' non si risponde)
static void soundArrival() { static const uint16_t q[2] = {660, 990}; playSeq(q, 2); }             // un oggetto in arrivo: due toni
#endif
static void askFeed(const char* text) {
  v3::dr::Msg m;
  if (!call[0] || !v3::dr::parse(text, &m) || m.type != v3::dr::Type::Request || v3::dr::isVoiceKind(m.kind)) return;
  const double now = nowSec();
  if (now < askIgnoreUntil || askIn.state() == v3::dr::Responder::St::Reply) return;
  if (askIn.onMsg(m, call, now) && !askShown) {
    askShown = true;
#if defined(VL3_VOICE_V2)
    soundNotice(); askSeqMs = millis();
#endif
    Serial.printf("[avviso] %s vuole mandarmi %s%s%s: %s\n", askIn.from(), askIn.what(), askIn.orig()[0] ? " da " : "", askIn.orig(), curMode != 0 ? "fra 5 s accetto da solo e passo ai Dati (PTT = NO, oppure dal telefono AVVISO SI / AVVISO NO)" : "PTT = SI, oppure dal telefono (AVVISO SI / AVVISO NO)");
    tlog.addf(now, "avviso da %s: %s%s%s", askIn.from(), askIn.what(), askIn.orig()[0] ? " da " : "", askIn.orig());
  }
}
static void askAnswer(bool yes) {
  const bool toDati = yes && curMode != 0;                  // SI in voce: la risposta e' «SI RIAVVIO» (23/12/2026) e dopo la risposta si passa ai dati
  if (!askIn.answer(yes, nowSec(), toDati)) return;
  askYesToDati = toDati;
  if (toDati) prefs.putString("rdy", askIn.from());         // dopo il riavvio la scheda manda il PRONTO a chi aspetta
  askIgnoreUntil = nowSec() + 40.0;
  Serial.printf("[avviso] rispondo %s a %s\n", yes ? "SI" : "NO", askIn.from());
  tlog.addf(nowSec(), "avviso: risposto %s a %s", yes ? "SI" : "NO", askIn.from());
}
#if defined(VL3_VOICE_V2)
// L'ora sentita in radio nei modi Voce (11/12/2026): un BEACON con l'ora del nodo (o di un'altra stazione) e il CQ della voce diretta con l'ora di chi si annuncia. Come nei Dati:
// vince l'incertezza minore, +10 ms per salto, al massimo 4 salti (beacon_time.h). Fuori dai Dati nessuna Station ascolta i BEACON: senza questo l'ora arrivava solo dal GPS o dal telefono.
static uint32_t timeLogMs = 0;                                              // l'adozione si scrive la prima volta e poi al massimo ogni 10 minuti: i BEACON arrivano di continuo
static bool timeLogDue(bool had) { if (!had || timeLogMs == 0 || millis() - timeLogMs >= 600000UL) { timeLogMs = millis() ? millis() : 1; return true; } return false; }
struct MobTimeSink : v3::vdb::Board::TimeSink {
  bool onBeaconFrame(const uint8_t* f, size_t n, int rung) override {
    v3::mesh::BeaconTime bt;
    if (n < 1 || (f[0] >> 4) != v3::mesh::kVersion || (f[0] & 15) != v3::mesh::kTBeacon) return false;
    if (v3::mesh::decodeBeaconTime(f, n, &bt) && bt.hasTime) {
      const bool had = utcClock.valid();
      if (v3::onBeaconTime(utcClock, bt, v3::frameAirtimeS(rung, static_cast<int>(n)) * 1000.0, millis()) && timeLogDue(had)) { Serial.printf("[ora] BEACON di %s: ora adottata, %u salti, incertezza %u ms%s\n", bt.call, static_cast<unsigned>(utcClock.hops()), static_cast<unsigned>(utcClock.sigmaMs(millis())), had ? "" : " (prima non avevo l'ora)"); }
    }
    return true;
  }
  bool onTextFrame(const uint8_t* f, size_t n, int rung) override {                    // un TESTO V3 sentito in voce a R5 (o R10): se e' un avviso per me si apre il dialogo
    (void)rung; v3::mesh::Testo t;
    if (!v3::mesh::decodeTesto(f, n, &t)) return false;
    askFeed(t.text);
    return true;
  }
  void onTimeRef(const v3::vd::TimeRef& t) override {
    const bool had = utcClock.valid();
    if (v3::onTimeRef(utcClock, t.utcMs, t.sigmaMs, t.hops, v3::frameAirtimeS(t.rung, static_cast<int>(t.len)) * 1000.0, millis()) && timeLogDue(had)) Serial.printf("[ora] CQ sentito: ora adottata, %u salti, incertezza %u ms%s\n", static_cast<unsigned>(utcClock.hops()), static_cast<unsigned>(utcClock.sigmaMs(millis())), had ? "" : " (prima non avevo l'ora)");
  }
};
static MobTimeSink mobTimeSink;
#endif

// Nome Bluetooth: "VoLoRa-V3 <NOMINATIVO>", cosi' si riconoscono piu' schede (senza nominativo: "VoLoRa-V3"). Cambia con CALL: la scheda si riavvia per annunciarlo.
static String bleName() { return call[0] ? String("VoLoRa-V3 ") + call : String("VoLoRa-V3"); }

static double nowS() { return esp_timer_get_time() / 1e6; }

static bool sendTextNow(const char* text, size_t len);
static bool viaAskNode(const char* node, uint8_t kind, uint32_t size, void* ctx);
static bool directAsk(const char* to, uint8_t kind, uint32_t size, void* ctx);
static bool directSkip(const char* to, void* ctx);
static void benchBack();
static void rebuild() {
  if (!call[0]) return;
  delete bridge;
  delete msgEngine; msgEngine = nullptr;
  delete station;
  station = new Station(reinterpret_cast<const uint8_t*>(call), strlen(call), kBoardSx1262, kTcxo, &radio, &store, kWindowFrames, true,
                        kBoardSx1262 ? 0 : static_cast<uint16_t>(1u << 3), radio.frequencyKhz());     // R3 (LoRa 500/SF6) sull'SX1278 vuole l'intestazione implicita: il driver non lo fa
  bridge = new ble::LiveBridge(&phone, station, call, kBoardSx1262, rungMask(kBoardSx1262, kTcxo, radio.frequencyKhz()) & ~(kBoardSx1262 ? 0u : (1u << 3)), &store, rxCap);
  bridge->setObjectsEnabled(rxCap > 0);                                  // modo Voce: niente oggetti (ERR_MODE)
  msgEngine = new v3::msg::Engine(call, station->msgAir());
  if (msgEngine) msgEngine->setFirstIdent(static_cast<uint8_t>(esp_random() & 0xFF));
  if (msgEngine) msgEngine->setOnlyViaNode(soloNodoProva);
  if (msgEngine) msgEngine->setLog([](const char* m) { Serial.printf("[msg] %s\n", m); });       // ogni MSG/ACK sentito o trasmesso (28/12/2026: prove a banco)
  station->attachMsg(msgEngine);
  bridge->setMsgEngine(msgEngine);
  Serial.printf("[avvio] heap libero dopo il motore dei messaggi (%u byte): %u byte\n", static_cast<unsigned>(sizeof(v3::msg::Engine)), static_cast<unsigned>(ESP.getFreeHeap()));
#if defined(VL3_VOICE_V2)
  if (hub && hub->ok() && curMode == kVoiceStd) { msgEngine->setAir(hub->msgAir()); hub->attachMsg(msgEngine); }      // rebuild() dopo l'avvio della voce: il motore torna sull'hub
#endif
  bridge->setMsgEnabled(curMode == 0 || curMode == kVoiceStd);                    // dati e voce standard; la voce diretta no (errore 10)
  bridge->setClock(&utcClock);
  if (rxCap > 0) bridge->setDirectSkipHook(directSkip, nullptr);
  if (rxCap > 0) bridge->setDirectAskHook(directAsk, nullptr);          // modo Dati: invio diretto (CQ o nominativo): avviso a R5 per chi e' in voce
  if (rxCap > 0) bridge->setViaAskHook(viaAskNode, nullptr);            // modo Dati: con VIA si chiede al nodo di aprire i dati (TESTO V3 a R5, senza riavvio)
  bridge->setTextSender([](const char* t, size_t l, void*) { return sendTextNow(t, l); }, nullptr);       // i testi predeterminati stanno nell'app (03/12/2026)
  station->setClock(&utcClock, 0.0);
  station->setBurstGapS(gapMs / 1000.0);
  station->setForcedRung(forcedRung);
  if (beaconOn) station->startBeacon(call, 30.0, nowSec());
  if (bleConnected) bridge->onConnect(); else bridge->onDisconnect();
}

// menu a bordo (menu.h = porta fedele del menu della v2); le voci che nel V3 non esistono ancora non si mostrano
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
  if (haveMine && havePeer && !v3::isNoPositionBlock(peer) && v3::positionFromBlock(mine, a) && v3::positionFromBlock(peer, b)) v3::formatDistance(out, cap, v3::distanceKm(a, b));
}

// il GPS della scheda (T-Beam) va al ponte: con un fix la posizione dell'OFFER e' il GPS, senza torna quella del telefono
// La posizione della scheda in 7 byte (GPS o telefono, altrimenti il locatore fisso): sempre trasmessa. false se nessuna e' nota (7 spazi: locatore vuoto).
static bool posBlock7(uint8_t out[7]) {
  if (bridge && bridge->hasPosition()) { memcpy(out, bridge->positionBlock(), 7); return true; }
  v3::Position p;
  if (fixedLoc[0] && v3::locatorBlock(fixedLoc, out)) return true;                 // tipo 0: le 6 lettere del locatore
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
  bridge->tick(ms);                                                        // scadenza della posizione del telefono scollegato (20/12/2026)
  if (gps.active() && gps.baudConfirmed() && gps.baud() != prefs.getUInt("gpsbaud", 9600)) {          // il GPS di questa scheda parla a una velocita' diversa da 9600: si ricorda (log del 21/12/2026: 38400)
    prefs.putUInt("gpsbaud", gps.baud()); tlog.addf(nowSec(), "GPS di bordo: velocita' %u baud (salvata)", static_cast<unsigned>(gps.baud())); Serial.printf("[gps] velocita' %u baud salvata: al prossimo avvio si parte da li'\n", static_cast<unsigned>(gps.baud()));
  }
  // Il registro della scheda (si legge dall'app, senza seriale) dice che cosa fa il GPS di bordo: acceso, fix preso o perso, o ancora senza fix (ogni minuto)
  if (gps.present() && gps.active()) {
    static bool wasFix = false, announced = false; static uint32_t lastNoFixLog = 0;
    const bool fx = gps.hasFix(ms);
    if (!announced) { announced = true; tlog.addf(nowSec(), "GPS di bordo acceso: aspetto i satelliti"); }
    if (fx != wasFix) { wasFix = fx; if (fx) tlog.addf(nowSec(), "GPS di bordo: FIX %.5f, %.5f, %u satelliti", gps.latE7() / 1e7, gps.lonE7() / 1e7, static_cast<unsigned>(gps.satellites())); else tlog.addf(nowSec(), "GPS di bordo: fix perso"); lastNoFixLog = ms; }
    else if (!fx && ms - lastNoFixLog >= 60000) { lastNoFixLog = ms; if (gps.charsRead() == 0) tlog.addf(nowSec(), "GPS di bordo: nessun dato dalla seriale (controlla l'alimentazione ALDO3)"); else tlog.addf(nowSec(), "GPS di bordo: nessun fix, %u satelliti, %u frasi valide, %u caratteri a %u baud%s, primi byte: %s", static_cast<unsigned>(gps.satellites()), static_cast<unsigned>(gps.sentencesRead()), static_cast<unsigned>(gps.charsRead()), static_cast<unsigned>(gps.baud()), gps.ubxSeen() ? " (UBX visto)" : "", gps.firstBytesHex()); }
  }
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

static void updateDisplay(double now);
#if defined(VL3_VOICE_V2)
static void wakeNotice(int fase) { setNotice(fase == 0 ? "SVEGLIO IL NODO..." : fase == 1 ? "PARLA ORA" : "NODO NON RISPONDE"); updateDisplay(nowS()); }      // prima della trasmissione bloccante: lo schermo si aggiorna subito
#endif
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
#if defined(VL3_VOICE_V2)
  in.volume = audioVolume();                                // il livello vero dell'audio (non il segnaposto 7)
#endif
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
  in.notice = (noticeText[0] && ms < noticeUntilMs) ? noticeText : phaseNotice;
#if defined(VL3_VOICE_V2)
  in.modeDati = curMode == 0;                                // firmware con la voce V2 in modo Dati: lo schermo lo dice
#endif
  in.voiceDirect = curMode == kVoiceDirect;                  // la sigla in alto: DAT, S o DIR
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
    in.rxKind = rx.objType();
    if (in.receiving) { rxSet(4, static_cast<uint8_t>(in.rxPct > 100 ? 100 : in.rxPct), in.rxCall, rxWhat, ""); }                                                // ricevo: l'OLED mostra gia' RX e percento
    else if (rxPh == 4 || (rxPh == 3 && nowSec() - rxPh3At > 60.0)) rxSet(0, 0, "", "", "");                                                       // finita (arrivata o persa) o nessuno e' venuto
    in.rssi = station->lastRssi(); in.snr = station->lastSnr();
    in.hasPos = bridge->hasPosition();
    in.gpsEnabled = gps.active(); in.gpsFix = gps.hasFix(ms); in.gpsSats = gps.satellites(); in.gpsBlink = ((ms / 500) & 1) == 0;
    distanceText(bridge->positionBlock(), bridge->hasPosition(), rx.offerPos(), rx.offerHasPos(), in.distText, sizeof(in.distText));
    snprintf(in.lastDistText, sizeof(in.lastDistText), "%s", lastDist);
    bridge->positionText(in.posText);
    in.haveLast = haveLast; in.lastCall = lastCall; in.lastBytes = lastBytes; in.lastOk = lastOk; in.lastAgoMs = ms - lastAtMs;
  }
#if defined(VL3_VOICE_V2)
  if (curMode == kVoiceDirect && hub && hub->ok()) {                // voce diretta: lo stato della sessione sullo schermo (display_model.h, buildVoice)
    namespace vd = v3::vd;
    v3::vdb::Board* vboard = hub;
    const vd::Session& se = vboard->session();
    const double nw = nowS();
    in.voicePeer = se.peer()[0] ? se.peer() : lastPeer;
    uint8_t mine[7]; const bool haveMine = posBlock7(mine);
    switch (se.state()) {
      case vd::State::Listening: {
        in.voice = Voice::Idle; in.voicePeer = lastPeer;
        refreshFound();
        static char tInfo[40];
        in.voiceFoundN = foundN; in.voiceFoundIdx = foundIdx; in.voiceTarget = foundTarget;
        in.voiceSearchTx = se.searchTxRecent(nw); in.voiceSearchRx = !in.voiceSearchTx && se.searchRxRecent(nw);
        if (foundN) { foundInfo(foundList[foundIdx], tInfo, sizeof(tInfo)); in.voiceTargetInfo = tInfo; }
        break; }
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
      if (pp[0] == 0 && !v3::isNoPositionBlock(pp)) { memcpy(in.voiceLoc, pp + 1, 6); in.voiceLoc[6] = 0; }
      distanceText(mine, haveMine, pp, true, in.voiceDist, sizeof(in.voiceDist));
    }
  }
#endif
#if defined(VL3_VOICE_V2)
  if (curMode == kVoiceStd && hub && hub->ok()) {                  // voce standard V3: chi parla (io o la stazione sentita) sullo schermo della voce
    const v3::vd::Session& vst = hub->session();
    in.voiceStd = true;
    const double nw = nowS();
    (void)nw;
    if (vst.peer()[0]) snprintf(stdPeer, sizeof(stdPeer), "%.9s", vst.peer());
    in.voicePeer = stdPeer;
    if (hub->talking()) { in.voice = Voice::Connected; in.voiceTalk = 1; in.voicePeer = call; in.voiceTxMode = in.voiceRxMode = 0; }
    else if (vst.rxOver()) { in.voice = Voice::Connected; in.voiceTalk = 2; in.voiceTxMode = in.voiceRxMode = 0; in.voiceMarginDb = static_cast<int>(vst.rxRssi() - v3::sensitivityDbm(5)); }
    else in.voice = Voice::Idle;
    in.voiceTxS = hub->talkSeconds(nw); in.voiceTxMaxS = static_cast<int>(v3::vd::kStdMaxPackets * v3::vd::kPacketS + 0.5);
    in.voiceRssi = vst.rxRssi(); in.voiceSnr = vst.rxSnr();
    in.voiceHaveLast = vst.peer()[0] && !vst.rxOver();
    in.voiceLost = vst.lastOverLost(); in.voiceRecovered = vst.lastOverRecovered();
    if (vst.havePeerPos()) { uint8_t mine7[7]; const bool hm = posBlock7(mine7); distanceText(mine7, hm, vst.peerPos(), true, in.voiceDist, sizeof(in.voiceDist)); }
  }
#endif
  Screen sc;
  const v3::menu::Menu* openM = menuSys.openMenu();
  if (menuSys.boostWarnOpen()) {                            // avviso del BOOST con conferma
    v3::disp::buildBoostWarn(in, menuSys.boostWarnLabel(0), menuSys.boostWarnLabel(1), menuSys.boostWarnSelected(), &sc);
  } else if (openM) {
    for (size_t i = 0; i < openM->count(); i++) { menuLabels[i] = openM->item(i).label; menuEnabled[i] = openM->item(i).enabled; menuIds[i] = openM->item(i).id; }
    v3::disp::buildMenu(in, menuLabels, menuEnabled, menuIds, openM->count(), openM->selectedIndex(), menuSys.starId(), &sc);
  } else if (ms < infoUntilMs) {                           // voce "Informazioni"
    char l1[24], l2[24], l3[24], l4[24];
    const char* v = LCR_VERSION; const size_t vl = strlen(v);
    snprintf(l1, sizeof(l1), "fw %s", vl > 18 ? v + (vl - 18) : v);
    snprintf(l2, sizeof(l2), "BT %s", bleName().c_str());
    #if defined(VL3_VOICE_V2)
    snprintf(l3, sizeof(l3), "%s", curMode == kVoiceStd ? "Modo VOCE STD (3200)" : curMode == kVoiceDirect ? "Modo VOCE DIRETTA" : "Modo DATI (immagini)");        // il modo in uso (la frequenza e' gia' nell'intestazione)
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
#if defined(VL3_VOICE_V2)
// rilegge l'elenco della ricerca e tiene valida la scelta: scelta a mano (Prossima) finche' la stazione c'e'; altrimenti la piu' forte
static void refreshFound() {
  foundN = 0;
  if (curMode != kVoiceDirect || !hub || !hub->ok()) { foundTarget[0] = 0; foundIdx = 0; foundPicked = false; return; }
  foundN = hub->session().found(foundList, v3::vd::kMaxFound, nowS());
  int at = -1;
  if (foundPicked) for (int i = 0; i < foundN; i++) if (strcasecmp(foundList[i].call, foundTarget) == 0) { at = i; break; }
  if (at < 0) { foundPicked = false; at = 0; }
  foundIdx = foundN ? at : 0;
  snprintf(foundTarget, sizeof(foundTarget), "%s", foundN ? foundList[foundIdx].call : "");
}
// chi chiama «Chiama»: la stazione scelta fra le trovate, altrimenti l'ultima con cui si e' parlato
static const char* callTarget() { return foundTarget[0] ? foundTarget : lastPeer; }
static void foundInfo(const v3::vd::Found& f, char* out, size_t cap) {
  uint8_t mine[7]; const bool hm = posBlock7(mine); char dist[16] = "", loc[8] = "";
  if (f.pos[0] == 0 && !v3::isNoPositionBlock(f.pos)) { memcpy(loc, f.pos + 1, 6); loc[6] = 0; }
  distanceText(mine, hm, f.pos, true, dist, sizeof(dist));
  snprintf(out, cap, "%s%s%s%s%.0fdBm", loc, loc[0] ? " " : "", dist, dist[0] ? " " : "", f.level);
}
#endif
static v3::menu::MenuCaps menuCaps() {
  v3::menu::MenuCaps c;
#if defined(VL3_VOICE_V2)
  c.voiceBuild = true; c.mode = curMode;
  c.voiceOk = hub && hub->ok();
  refreshFound();
  snprintf(c.lastPeer, sizeof(c.lastPeer), "%.9s", callTarget());
  c.foundN = foundN; c.foundIdx = foundIdx;
#endif
  c.boostOn = radio.boostState().boostOn();
  c.gpsPresent = gps.present(); c.gpsOn = gps.active(); c.powerDbm = radio.basePowerDbm(); c.minPowerDbm = radio.boostState().minDbm();
  return c;
}
static void menuSetup() { menuSys.configure(menuCaps()); }

#if defined(VL3_VOICE_V2)
// Cambio di modo con riavvio: SOLO da e verso i Dati (le immagini vogliono la RAM della voce). Fra le due voci si passa a caldo (switchVoice), senza riavvio.
// Si salva il modo e la voce con cui tornare ("vsub"); la scheda riparte.
static void switchMode(int mode) {
  prefs.putUChar("vmode", static_cast<uint8_t>(mode));
  if (mode != 0) prefs.putUChar("vsub", static_cast<uint8_t>(mode));
  const char* nm = mode == 0 ? "DATI" : mode == kVoiceStd ? "VOCE STD" : "VOCE DIR";
  Serial.printf("[modo] passo al modo %s: riavvio\n", nm);
  tlog.addf(nowSec(), "passo al modo %s", nm);
  char nb[24]; snprintf(nb, sizeof(nb), "RIAVVIO: %s", nm); setNotice(nb);
  updateDisplay(nowS());                                  // l'avviso va sul display prima del riavvio (prima il riavvio lo precedeva e non si vedeva)
  Serial.flush();
  requestRestart();                                       // la risposta al comando esce prima; il riavvio parte dal ciclo principale (loop)
}
#endif
#if defined(VL3_VOICE_V2)
static void menuSetup();
// Passa a caldo dalla voce standard alla voce diretta o viceversa: nessun riavvio, l'audio e il Codec2 restano; la vecchia voce si ferma e la nuova riparte da capo.
static void switchVoice(int sub) {
  if (curMode == 0 || !hub || !hub->ok() || sub == curMode) return;
  if (!hub->setSub(sub)) { setNotice("VOCE NON PARTE"); Serial.printf("ERRORE: la voce non parte (%s)\n", hub->failReason()); tlog.addf(nowSec(), "passaggio di voce fallito: %s", hub->failReason()); return; }
  curMode = sub;
  prefs.putUChar("vmode", static_cast<uint8_t>(sub)); prefs.putUChar("vsub", static_cast<uint8_t>(sub));
  menuSetup();                                            // le voci del menu cambiano con la voce in uso
  setNotice(sub == kVoiceStd ? "VOCE STANDARD" : "VOCE DIRETTA");
  Serial.printf("[voce] passo a caldo alla voce %s (nessun riavvio), heap libero %u byte\n", sub == kVoiceStd ? "STANDARD" : "DIRETTA", static_cast<unsigned>(ESP.getFreeHeap()));
  tlog.addf(nowSec(), "voce: passo a %s (a caldo)", sub == kVoiceStd ? "standard" : "diretta");
}
#endif
static void menuAct(v3::menu::Act act, int toMode, int power) {
  using v3::menu::Act;
  switch (act) {
#if defined(VL3_VOICE_V2)
    case Act::SwitchMode: switchMode(toMode); break;                       // da e verso i Dati: riavvio
    case Act::SwitchVoice: switchVoice(toMode); break;                     // fra le due voci: a caldo
    case Act::CallLast:
      refreshFound();
      if (hub && hub->ok() && curMode == kVoiceDirect && callTarget()[0]) {
        char who[10]; snprintf(who, sizeof(who), "%s", callTarget());
        if (hub->session().call(who, nowS())) { snprintf(lastPeer, sizeof(lastPeer), "%s", who); setNotice("CHIAMO..."); Serial.printf("[voce diretta] chiamo %s\n", who); } else setNotice("NON POSSO CHIAMARE"); }
      break;
    case Act::NextStation:                                                   // un'altra fra le stazioni trovate dalla ricerca
      refreshFound();
      if (foundN >= 2) { foundIdx = (foundIdx + 1) % foundN; snprintf(foundTarget, sizeof(foundTarget), "%s", foundList[foundIdx].call); foundPicked = true; Serial.printf("[ricerca] scelta %s (%d/%d)\n", foundTarget, foundIdx + 1, foundN); setNotice(foundTarget); }
      break;
#endif
    case Act::BoostOn: {
      radio.boostCommand("BOOST ON RISCHIO");                         // l'avviso e la conferma sono gia' passati dal menu; la scheda stampa anche l'avviso completo sulla seriale
      setNotice(radio.boostState().boostOn() ? "BOOST +20 dBm ATTIVO" : "BOOST NON ATTIVATO");
      tlog.addf(nowSec(), "BOOST +20 dBm dal menu (con conferma)");
      break;
    }
    case Act::SetPower: {
      if (radio.boostState().boostOn()) radio.boostCommand("BOOST OFF");        // una potenza normale spegne il BOOST
      if (radio.setBasePowerDbm(power)) { prefs.putInt("pwr", power); char b[24]; snprintf(b, sizeof(b), "POTENZA %d dBm", power); setNotice(b); tlog.addf(nowSec(), "potenza normale %d dBm (menu)", power); }
      else setNotice("POTENZA NON VALIDA");
      break;
    }
    case Act::ToggleGps: {
      const bool on = !gps.active();
      prefs.putBool("gps", on); gps.begin(on, prefs.getUInt("gpsbaud", 9600));
      if (!on && bridge) bridge->setGps(nullptr);
      setNotice(on ? "GPS ACCESO" : "GPS SPENTO");
      break;
    }
    case Act::ShowInfo: infoUntilMs = millis() + 8000; break;
    default: break;
  }
}

#if defined(VL3_VOICE_V2)
// Tasto volume, pressione breve a menu chiuso (come la v2): un livello in piu' da 1 a 10, poi si riparte da 1; si salva e si sente un tono. Nei modi Voce e' il volume dell'altoparlante, nel modo Dati
// quello del suono dei tasti. (Dal 08/12/2026 non andava: il gestore stava nella voce V2 che e' stata tolta.)
static void volumeStepUp() {
  const int next = audioVolume() >= 10 || audioVolume() < 1 ? 1 : audioVolume() + 1;
  prefs.putInt("vvol", next);
  if (curMode != 0 && hub && hub->ok()) { hub->setVolume(next); if (hub->audio()) hub->audio()->beep(600, 40); }
  else { keyBeeper.setVolume(next); keyBeeper.beep(600, 40); }
  Serial.printf("[audio] volume %d/10\n", next);
}
#endif
static uint8_t askIdent = 0;
// PRONTO dopo il riavvio (23/12/2026): chi ha accettato in Voce («SI RIAVVIO») e' ripartito in Dati; appena il telefono si e' ricollegato (o dopo 25 s) manda al mittente «V3 B>A PRONTO» a R10 e il
// mittente, che lo aspettava (fino a 40 s), comincia. Il nominativo del mittente sta nelle impostazioni («rdy»), scritto prima del riavvio. STUDIO: mai provato su schede.
static bool readyPending = false; static char readyTo[13] = ""; static double readyBootAt = 0;
static void readyInit() {
  if (curMode != 0) { prefs.remove("rdy"); return; }
  const String s = prefs.getString("rdy", "");
  if (s.length() == 0) return;
  snprintf(readyTo, sizeof(readyTo), "%.12s", s.c_str()); prefs.remove("rdy"); readyPending = true; readyBootAt = nowSec();
  { char pn[24]; snprintf(pn, sizeof(pn), "ASPETTO %.12s", readyTo); rxSet(3, 0, readyTo, "", pn); }       // «PRONTO: ASPETTO IZ5FSN» (22 caratteri) veniva tagliato a «IZ5FS» (foto dell'autore): ora «ASPETTO <nominativo>», al massimo 20
  Serial.printf("[avviso] riavviata per ricevere da %s: gli mando il PRONTO appena il telefono e' collegato\n", readyTo);
}
static bool readyWindowSet = false;
static void readyTick(double now) {
  if (readyPending && !readyWindowSet && bridge) { bridge->setNoPhoneWindow(readyBootAt, 30.0); readyWindowSet = true; }       // il ponte nasce DOPO readyInit(): la finestra senza telefono si imposta qui (prove del 23/12 17:13: prima non veniva mai impostata)
  if (!readyPending || !station || !call[0]) return;
  if (now - readyBootAt < 0.5) return;                               // la radio e' pronta subito: il PRONTO non aspetta il Bluetooth (torna dopo circa 10 s, la sessione radio dura di piu': 23/12/2026)
  char t[40]; v3::dr::encodeReady(t, sizeof t, call, readyTo);
  uint8_t pos7[7] = {0, 'A', 'A', '0', '0', 'a', 'a'}; posBlock7(pos7);
  uint8_t fr[120]; const size_t len = v3::mesh::encTesto(fr, sizeof(fr), call, pos7, static_cast<uint8_t>(0x80 | (esp_random() & 0x7F)), t, strlen(t));        // identificativo diverso da quello della risposta («SI RIAVVIO»): dopo il riavvio il contatore riparte e coincideva
  if (len && station->sendText(fr, len, now)) { readyPending = false; Serial.printf("[avviso] PRONTO mandato a %s a R10 (telefono %s)\n", readyTo, bleLink ? "collegato" : "non collegato"); tlog.addf(now, "PRONTO mandato a %s", readyTo); }
}
// Un giro dell'avviso: i testi sentiti in Dati (la Station), la risposta da mandare, il display e il passaggio ai dati dopo il SI in voce.
static void askPump() {
  const double now = nowSec();
  if (station) {                                            // modo Dati: i testi li sente la Station
    if (station->textCount() < askSeenText) askSeenText = 0;
    if (station->textCount() != askSeenText) { askSeenText = station->textCount(); askFeed(station->lastText().text); }
  }
  askIn.setAuto(curMode != 0 ? v3::dr::kAutoAcceptS : 0.0, true);        // in Voce una richiesta diretta si accetta da sola dopo 5 s (PTT, volume o «AVVISO NO» la annullano)
  askIn.poll(now);
  if (askIn.takeAuto()) {
    askYesToDati = curMode != 0; askIgnoreUntil = now + 40.0;
    if (askYesToDati) prefs.putString("rdy", askIn.from());
    Serial.printf("[avviso] nessuna risposta in %.0f s: accetto da solo e passo al modo Dati (SI RIAVVIO a %s)\n", v3::dr::kAutoAcceptS, askIn.from());
    tlog.addf(now, "avviso: accettato da solo (conto alla rovescia) da %s", askIn.from());
  }
#if defined(VL3_VOICE_V2)
  soundPump();
  if (askIn.dialog() && askShown && millis() - askSeqMs >= 8000) { askSeqMs = millis(); soundNotice(); }       // il segnale si ripete ogni 8 s finche' non si risponde
#endif
  if (askIn.dialog()) {                                     // l'avviso resta sul display finche' si decide (due righe che si alternano)
    static uint32_t lastN = 0;
    if (millis() - lastN >= 1000) { lastN = millis(); char b[24]; if ((millis() / 2000) % 2) snprintf(b, sizeof(b), "%.9s %.10s", askIn.from(), askIn.what()); else { const int al = askIn.autoLeft(now); if (al >= 0) snprintf(b, sizeof(b), "DATI TRA %ds PTT=NO", al); else snprintf(b, sizeof(b), "AVVISO: PTT = SI"); } setNotice(b); }
    { const int al = askIn.autoLeft(now); char pn[24]; snprintf(pn, sizeof(pn), "%.9s %.10s", askIn.from(), askIn.what()); rxSet(1, static_cast<uint8_t>(al > 0 ? (al > 99 ? 99 : al) : 0), askIn.from(), askIn.what(), pn); }
  } else if (askIn.state() == v3::dr::Responder::St::Idle) { askShown = false; if (rxPh == 1 && !askYesToDati) rxSet(0, 0, "", "", ""); }
  if (const char* t = askIn.textToSend()) {                 // la risposta: due copie a un secondo (come ogni testo)
    uint8_t pos7[7] = {0, 'A', 'A', '0', '0', 'a', 'a'}; posBlock7(pos7);
    uint8_t fr[120]; const size_t len = v3::mesh::encTesto(fr, sizeof(fr), call, pos7, static_cast<uint8_t>(++askIdent), t, strlen(t));
    bool ok = false;
#if defined(VL3_VOICE_V2)
    if (curMode != 0) ok = hub && hub->ok() && hub->queueText(fr, len);
    else
#endif
      ok = station && station->sendText(fr, len, now);
    if (ok) askIn.textSent();
  }
#if defined(VL3_VOICE_V2)
  if (askYesToDati && curMode != 0 && askIn.state() == v3::dr::Responder::St::Idle && hub && hub->textIdle()) { askYesToDati = false; Serial.println("[avviso] risposta uscita: passo al modo Dati per ricevere l'immagine"); rxSet(2, 0, rxFrom, rxWhat, "RIAVVIO IN DATI"); setNotice("RIAVVIO IN DATI"); updateDisplay(nowS()); switchMode(0); }
#endif
}
static void checkButtons(uint32_t ms) {
  const bool pttRaw = digitalRead(pins::kPtt) == LOW;
  if (!pttRaw) pttArmed = true;
  auto pttEvent = pttButton.update(pttArmed && pttRaw, ms);
  if (askIn.dialog() && pttEvent == v3::menu::PttButton::Event::Pressed) { askAnswer(curMode == 0); pttEvent = v3::menu::PttButton::Event::None; pttArmed = false; }       // PTT = SI all'avviso del nodo (e il PTT non parla finche' non si rilascia)
  const bool volRaw = digitalRead(pins::kVolume) == LOW;
  if (!volRaw) volumeArmed = true;
  const auto volEvent = volumeButton.update(volumeArmed && volRaw, ms);
  bool idle = true;
  if (station) idle = !station->sending() && !station->receiver().receiving();
#if defined(VL3_VOICE_V2)
  if (curMode != 0 && hub && hub->ok()) idle = idle && !hub->busy();      // il menu non si apre mentre si parla, si ascolta un turno o si chiama
#endif
  menuSys.refresh(menuCaps());                            // le voci con un valore dicono lo stato attuale
  const v3::menu::Effect act = menuSys.update(pttEvent, volEvent, idle, ms);
#if defined(VL3_VOICE_V2)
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
      if (curMode != 0 && hub && hub->audio()) hub->audio()->beep(hz, dur);
      else if (curMode == 0) keyBeeper.beep(hz, dur);
    }
  }
#endif
#if defined(VL3_VOICE_V2)
  if (act.volumeUp) volumeStepUp();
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
    Serial.printf("[gradino] R%d (%s)%s, modem riconfigurato in %lu ms\n", rung, kRungs[rung].lora ? "LoRa" : "FSK", station->sending() ? ", invio in corso" : "", static_cast<unsigned long>(radio.lastSwitchUs() / 1000));          // anche sulla seriale: si vede quando un invio scende di gradino durante il trasferimento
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

// ---------------------------------------------------------------- dialogo con il nodo prima dei dati (12/12/2026, invio via nodo in modo Dati)
// Il nodo sta in voce a R5 e passa ai dati solo su richiesta: chi manda via nodo prima gli manda un TESTO V3 a R5 («V3 IU5HJU>IU5HJU/N IMG 38KB»), il nodo risponde SI o NO (data_dialog.h, node_responder.h).
// La scheda resta in modo Dati: per pochi secondi la radio va a R5 e la Station sta ferma (non c'e' un invio in corso: il BEGIN non e' ancora partito), poi torna al gradino dei dati.
struct DlgCarrier : v3::dd::Carrier {
  bool on = false; uint8_t wire[200] = {0}; size_t wlen = 0; int copies = 0; uint32_t copyAtMs = 0; uint8_t ident = 0; v3::dd::TextCopy copy;
  bool enter() override {
    if (!station || station->sending() || station->receiver().receiving()) return false;
    on = true; copies = 0; copy.reset();
    radio.benchSetRung(5);
    Serial.println("[dialogo] radio a R5: chiedo al nodo di aprire i dati");
    return true;
  }
  void leave() override { on = false; copies = 0; benchBack(); Serial.println("[dialogo] radio di nuovo sui dati"); }
  bool sendText(const char* t) override {
    if (copies > 0 || radio.channelBusyV2()) return false;                   // la seconda copia della richiesta deve ancora uscire, oppure canale occupato
    uint8_t pos7[7];
    if (bridge && bridge->hasPosition()) memcpy(pos7, bridge->positionBlock(), 7);
    else if (fixedLoc[0]) { pos7[0] = 0; memcpy(pos7 + 1, fixedLoc, 6); }
    else return false;
    wlen = v3::mesh::encTesto(wire, sizeof(wire), call, pos7, ident++, t, strlen(t));
    if (!wlen || !radio.benchSend(wire, wlen)) return false;
    copies = 1; copyAtMs = millis() + 1000;                                  // la seconda copia a un secondo, come per i testi
    Serial.printf("[dialogo] mandato: %s | %u byte a %.3f MHz R5, in aria %u ms (massimo), fine chiusa subito %u, fine mai arrivata %u, non partite %u\n", t, static_cast<unsigned>(wlen), radio.frequencyKhz() / 1000.0,
                  static_cast<unsigned>(radio.txMaxMs()), static_cast<unsigned>(radio.txStale()), static_cast<unsigned>(radio.txTimeouts()), static_cast<unsigned>(radio.txFailures()));
    return true;
  }
  void service() {                                                           // la seconda copia (il dialogo la chiama a ogni giro)
    if (on && copies > 0 && static_cast<int32_t>(millis() - copyAtMs) >= 0) { radio.benchSend(wire, wlen); copies = 0; }
  }
  // SONDA a R10 (17/12/2026, docs/hello-r10-nodo-v3.md §22): prima del testo a R5 un HELLO «dati per il nodo» a R10. Un nodo a riposo risponde con l'ACK e apre i dati da solo; un nodo in voce non lo sente
  // e dopo 4 s il dialogo passa al testo a R5 come prima. STUDIO: provato sul PC, mai su schede.
  bool probeOn = false; uint16_t probeSess = 0;
  bool probeBegin() override {
    if (!station || station->sending() || station->receiver().receiving()) return false;
    probeOn = true; copy.reset();
    radio.benchSetRung(kRendezvous);
    Serial.println("[dialogo] radio a R10: HELLO «dati per il nodo» (se il nodo riposa risponde e apre i dati da solo)");
    return true;
  }
  bool probeSend(const char* node) override {
    if (radio.channelBusyV2()) return false;
    uint8_t fr[48]; probeSess = static_cast<uint16_t>(esp_random());
    const size_t n = station->dataProbeFrame(fr, sizeof fr, probeSess, node);
    if (!n || !radio.benchSend(fr, n)) return false;
    Serial.printf("[dialogo] HELLO dati a %s mandato (%u byte, sessione %u)\n", node, static_cast<unsigned>(n), static_cast<unsigned>(probeSess));
    return true;
  }
  bool probeReply(const char* node) override {
    uint8_t b[200]; double rssi = 0, snr = 0;
    const size_t n = radio.benchPollRx(b, sizeof(b), &rssi, &snr);
    if (!n) return false;
    v3::img::Msg m;
    if (!v3::img::decode(b, n, &m) || m.type != v3::img::HELLO || !m.reply || m.sess != probeSess || strncasecmp(reinterpret_cast<const char*>(m.call), node, m.callLen) != 0) return false;
    Serial.printf("[dialogo] ACK dal nodo %s (RSSI %.0f, SNR %.1f): i dati si aprono senza testo\n", node, rssi, snr);
    return true;
  }
  void probeEnd() override { if (!probeOn) return; probeOn = false; benchBack(); Serial.println("[dialogo] radio di nuovo sui dati (fine della sonda)"); }
  bool takeText(char* out, size_t cap) override {
    uint8_t b[200]; double rssi = 0, snr = 0;
    const size_t n = radio.benchPollRx(b, sizeof(b), &rssi, &snr);
    if (!n) return false;
    v3::mesh::Testo t;
    if (!v3::mesh::decodeTesto(b, n, &t)) return false;
    if (copy.isCopy(t.call, t.ident, t.text)) return false;                                   // la seconda copia (stesso mittente, identificativo e testo)
    snprintf(out, cap, "%s", t.text);
    Serial.printf("[dialogo] sentito da %s: %s (RSSI %.0f)\n", t.call, t.text, rssi);
    return true;
  }
};
static DlgCarrier dlgCarrier;
static v3::dd::Dialog dlg(&dlgCarrier);
static bool viaAskNode(const char* node, uint8_t kind, uint32_t size, void*) {
  if (!call[0]) return false;
  const bool ok = dlg.begin(call, node, kind, size, nowSec());
  if (ok) { setNotice("CHIEDO AL NODO"); tlog.addf(nowSec(), "dialogo: chiamo %s a R10 (HELLO dati), poi eventualmente il testo a R5 (%u byte)", node, static_cast<unsigned>(size)); }
  return ok;
}
static bool directSkip(const char* to, void*) {                       // il destinatario ascolta a R10 (ACK dei messaggi): niente avviso a R5 (23/12/2026)
  return msgEngine && msgEngine->peerListens(to, nowSec()) == v3::mesh::kHeardR10;
}
static bool directAsk(const char* to, uint8_t kind, uint32_t size, void*) {
  if (!call[0]) return false;
  const bool ok = dlg.beginDirect(call, to, kind, size, nowSec());
  if (ok) { setNotice("AVVISO A R5"); tlog.addf(nowSec(), "avviso diretto a %s (%u byte)", to, static_cast<unsigned>(size)); }
  return ok;
}
// L'HELLO a R10 non parte subito dopo il SI (13/12/2026, prove su schede vere con il log del nodo): il nodo manda ancora la seconda copia del SI (un secondo dopo la prima) e passa ai dati (R10) mezzo
// secondo dopo; un HELLO partito prima si perde (il nodo restava a «frame sentiti 0») e l'HELLO si ripete dopo 5 s: 12-13 s buttati su 23. Si aspetta il tempo della copia e del cambio di gradino.
static constexpr double kGoDelayS = 2.5;
static double dlgGoAt = 0;
static void dialogTick(double now) { if (dlgGoAt > 0 && now >= dlgGoAt) { dlgGoAt = 0; bridge->askGo(); } }
static void dialogLoop(double now) {
  if (!dlg.active()) return;
  dlgCarrier.service();
  const bool direct = dlg.direct();
  const v3::dd::Result r = dlg.poll(now);
  if (direct && (r == v3::dd::Result::Go || r == v3::dd::Result::NoAnswer)) {          // avviso diretto finito (CQ dopo 20 s, SI, o nessuna risposta): l'HELLO parte. Chi e' in Dati lo sente a R10
    Serial.printf("[avviso] %s: parte l'HELLO a R10\n", r == v3::dd::Result::Go ? "fatto" : "nessuna risposta (il destinatario puo' essere in Dati)");
    tlog.addf(now, "avviso diretto: HELLO");
    dlgGoAt = now + (r == v3::dd::Result::Go ? kGoDelayS : 0.0) + 0.001;           // anche dopo un PRONTO si aspetta kGoDelayS: la ricevente manda due copie (la seconda finisce ~2 s dopo la prima); un HELLO partito prima cadeva sulla sua trasmissione e si perdeva (prove del 23/12 17:13 e 17:14: ricerca di 12 s invece di 3-4)
    if (dlg.readyHeard()) { Serial.println("[avviso] il destinatario si e' riavviato in Dati e ha detto PRONTO: l'HELLO parte subito"); tlog.addf(now, "avviso: PRONTO dal destinatario"); }
  }
  else if (r == v3::dd::Result::Go && dlg.probed()) { Serial.println("[dialogo] il nodo ha risposto all'HELLO dati a R10: invio subito"); tlog.addf(now, "dialogo: ACK all'HELLO dati a R10, niente testo"); dlgGoAt = now + 0.3; }
  else if (r == v3::dd::Result::Go) { Serial.printf("[dialogo] il nodo ha detto SI: invio fra %.1f s (il nodo manda la seconda copia e passa ai dati)\n", kGoDelayS); tlog.addf(now, "dialogo: il nodo ha detto SI"); dlgGoAt = now + kGoDelayS; }
  else if (r == v3::dd::Result::Denied) { Serial.printf("[dialogo] il nodo ha detto NO (%s)\n", dlg.reason()); tlog.addf(now, "dialogo: il nodo ha detto NO (%s)", dlg.reason()); bridge->askResult(v3::ble::ERR_ASK_NO); }
  else if (r == v3::dd::Result::NoAnswer) { Serial.println("[dialogo] il nodo non ha risposto"); tlog.addf(now, "dialogo: nessuna risposta del nodo"); bridge->askResult(v3::ble::ERR_ASK_TIMEOUT); }
}


// ---------------------------------------------------------------- posizione GPS automatica a R10 (17/12/2026, docs/posizione-r10-v3.md; decisione in pos_beacon.h)
// Il BEACON di posizione (15 byte, nessun ACK) parte a R10 con le regole approvate: fermo ogni 10 minuti, in movimento 20 m e 60 s, SEMPRE (anche senza aver sentito un nodo: R10 e' piu' sensibile di R5, 18/12/2026), la voce vince.
// MODO DATI: la mobile sta gia' a R10. VOCE STANDARD (18/12/2026): breve uscita a R10 (Board::positionExcursion), poi di nuovo R5; voce diretta non collegata. Il frame lo costruisce mesh::encBeaconPosition. STUDIO: mai su schede.
static v3::posb::PosBeacon posBeacon;
static uint8_t posLastBlock[7] = {0, 0, 0, 0, 0, 0, 0};
static constexpr double kBeaconQuietBootS = 45.0;
static double posNextCheckAt = 0;
// Da dove viene la posizione che parte nel BEACON (per il log): GPS di bordo con fix, telefono, locatore fisso. Spiega perche' in mappa si vede il solo locatore (20/12/2026).
static const char* posSourceText(char* buf, size_t cap) {
  if (bridge && bridge->hasPosition()) {
    if (bridge->positionFromBoardGps()) return "GPS di bordo";
    snprintf(buf, cap, "telefono (ultima posizione ricevuta; GPS di bordo %s)", !gps.present() ? "assente" : !gps.active() ? "SPENTO: GPS ON" : "acceso, senza fix");
    return buf;
  }
  if (fixedLoc[0]) { snprintf(buf, cap, "locatore fisso %s (GPS di bordo %s)", fixedLoc, !gps.present() ? "assente" : !gps.active() ? "SPENTO: GPS ON" : "acceso, senza fix"); return buf; }
  return "nessuna";
}
// posizione realmente trasmessa -> telefono (E_POSTX): kind 0 beacon a R10, 1 voce a R5 (25/12/2026)
static void posTxEvent(uint8_t kind, const uint8_t* blk) {
  v3::Position p; if (!bridge || !v3::positionFromBlock(blk, p) || !p.valid) return;
  bridge->posTx(kind, p.fromGps, p.latE7, p.lonE7);
}
// stazione sentita direttamente -> telefono (E_HEARD): kind 0 beacon R10, 1 voce R5; viaNode = solo la copia ripetuta da un nodo (25/12/2026)
static void heardEvent(uint8_t kind, bool viaNode, const uint8_t* blk, int rssi, int snr, int rung, const char* who) {
  v3::Position p; if (!bridge || !who || !who[0] || !v3::positionFromBlock(blk, p) || !p.valid || (call[0] && strncmp(who, call, 8) == 0)) return;
  bridge->heard(kind, viaNode, p.fromGps, p.latE7, p.lonE7, rssi, snr, rung, who);
}
#if defined(VL3_VOICE_V2)
static void heardVoiceHook(const char* who, const uint8_t* pos7, bool relayed, int rssi, int snr, void*) { heardEvent(1, relayed, pos7, rssi, snr, 5, who); }
#endif
static void posBeaconTick(double now, bool voice = false) {
  uint8_t b[7]; v3::Position p;
  if (posBlock7(b) && memcmp(b, posLastBlock, 7) != 0) { memcpy(posLastBlock, b, 7); if (v3::positionFromBlock(b, p)) posBeacon.onPosition(p, now); }
  if (now < kBeaconQuietBootS) return;                                                       // nessun beacon nei primi 45 s dall'accensione (23/12/2026): cadeva sull'HELLO dopo il riavvio per ricevere una foto (1,3 s di sordita', HELLO perso = ~5 s). La posizione parte lo stesso, 45 s dopo.
  if (now < posNextCheckAt) return;
  posNextCheckAt = now + 2.0;                                                                // un controllo ogni 2 s
  if (!call[0]) return;
  v3::posb::Inputs in; in.now = now; in.voiceMode = voice;
#if defined(VL3_VOICE_V2)
  if (voice) {                                                                               // VOCE STANDARD (18/12/2026): breve uscita a R10; PTT, voce e «nodo sveglio» vengono dalla Board
    if (!hub || !hub->ok() || curMode != kVoiceStd) return;
    in.ptt = pttButton.pressed(); in.voiceRx = hub->busy(); in.nodeAwakeAgoS = hub->relayedAgoS(now); in.dataSession = false;
  } else
#endif
  {
    if (!station) return;
    in.dataSession = station->sending() || station->receiver().receiving() || dlg.active() || dlgGoAt > 0;
  }
  const v3::posb::Decision d = posBeacon.poll(in);
  static v3::posb::Why lastWhy = v3::posb::Why::Send;
  if (!d.send) {
    if (d.why != lastWhy && d.why != v3::posb::Why::NotDue) { lastWhy = d.why; Serial.printf("[posizione] niente invio%s: %s\n", voice ? " (in voce)" : "", v3::posb::PosBeacon::text(d.why)); }
    return;
  }
  uint8_t fr[24]; const size_t n = v3::mesh::encBeaconPosition(fr, sizeof fr, call, b);
  if (!n) return;
  bool okTx = false;
#if defined(VL3_VOICE_V2)
  if (voice) okTx = hub->positionExcursion(fr, n, pttButton.pressed(), now);                 // controlla il canale R10, trasmette, torna a R5 (la Board lo scrive nel log)
  else
#endif
  {
    if (radio.channelBusyV2()) return;                                                       // canale occupato: si riprova fra 2 s (gli intervalli non ripartono)
    radio.benchSetRung(kRendezvous);                                                         // a R10, qualunque sia il gradino dei dati
    okTx = radio.benchSend(fr, n);
    benchBack();
  }
  if (okTx) { posTxEvent(0, b); posBeacon.sent(now); lastWhy = v3::posb::Why::Send; char srcBuf[120]; Serial.printf("[posizione] BEACON di posizione inviato a R10 (%u byte, %s%s%s) posizione da: %s\n", static_cast<unsigned>(n), posBeacon.moving() ? "in movimento" : "fermo", voice ? ", in voce standard" : "", d.boost ? ", intervallo da +20 dBm (la potenza resta quella normale)" : "", posSourceText(srcBuf, sizeof srcBuf)); tlog.addf(now, "posizione automatica inviata a R10%s", voice ? " (uscita dalla voce)" : ""); }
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
  double rssiSum = 0, snrSum = 0, rssiMin = 0, snrMin = 0; uint32_t qn = 0;                      // rapporto di qualita' di ricezione (come quello del nodo verso il reflector, rx_quality.h)
  Serial.printf("[banco] ascolto a R%d (%s) per %d s...\n", r, kRungs[r].lora ? "LoRa" : "FSK", sec);
  const uint32_t t0 = millis();
  while (millis() - t0 < static_cast<uint32_t>(sec) * 1000u) {
    uint8_t b[64]; double rssi = 0, snr = 0; const size_t n = radio.benchPollRx(b, sizeof(b), &rssi, &snr);
    if (n) {
      if (n == 32 && b[0] == 0xB7 && benchCrc(b, 30) == static_cast<uint16_t>((b[30] << 8) | b[31])) {       // RSSI e SNR dei soli frame interi
        if (qn == 0 || rssi < rssiMin) rssiMin = rssi;
        if (qn == 0 || snr < snrMin) snrMin = snr;
        rssiSum += rssi; snrSum += snr; qn++;
      }
      if (n != 32 || b[0] != 0xB7 || benchCrc(b, 30) != static_cast<uint16_t>((b[30] << 8) | b[31])) { bad++; continue; }
      const uint32_t seq = (b[1] << 8) | b[2]; tot = (b[3] << 8) | b[4];
      if (seq >= 1024) { bad++; continue; }
      if (!any) { any = true; first = millis() - t0; }
      if (got[seq >> 3] >> (seq & 7) & 1) dup++; else { got[seq >> 3] |= static_cast<uint8_t>(1u << (seq & 7)); ok++; }
      if (seq > maxSeq) maxSeq = seq;
    }
    delay(0);
  }
  if (qn) {
    if (kRungs[r].lora) Serial.printf("[banco] qualita' R%d: rssi_medio %.0f rssi_min %.0f snr_medio %.1f snr_min %.1f (su %u frame interi)\n", r, rssiSum / qn, rssiMin, snrSum / qn, snrMin, static_cast<unsigned>(qn));
    else Serial.printf("[banco] qualita' R%d: rssi_medio %.0f rssi_min %.0f snr_medio - snr_min - (su %u frame interi)\n", r, rssiSum / qn, rssiMin, static_cast<unsigned>(qn));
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
    snprintf(vf, sizeof(vf), "vvol=%d vmic=%d vrete=%d ", static_cast<int>(prefs.getInt("vvol", lcr::kDefaultVolume)), static_cast<int>(prefs.getInt("vmic", lcr::kDefaultMicFloorDb)), prefs.getBool("vnet", true) ? 1 : 0);      // la voce V2 (vfreq, vfreqd, vshift) non c'e' piu'; la frequenza della voce e' quella dei dati (FREQ)
#endif
    Serial.printf("CFG call=%s freq=%.3f power=%d pmin=%d pmax=%d mode=%d gps=%d gpsok=%d loc=%s beacon=%d tcxo=%d gap=%u %schip=%s fw=%s\n", call[0] ? call : "-", radio.frequencyKhz() / 1000.0, radio.basePowerDbm(), radio.boostState().minDbm(), boost::kNormalDbm,
                  curMode, gps.active() ? 1 : 0, gps.present() ? 1 : 0, fixedLoc[0] ? fixedLoc : "-", beaconOn ? 1 : 0, kTcxo ? 1 : 0, static_cast<unsigned>(gapMs), vf, VL3_CHIP, LCR_VERSION);
  } else if (!strncasecmp(line, "SOLONODO", 8)) {                   // SOLONODO ON | OFF | STATO: prova a banco, la scheda ignora la copia DIRETTA dei messaggi via nodo (passa solo quella ripetuta da un nodo)
    const char* a = line + 8; while (*a == ' ') a++;
    if (!strcasecmp(a, "ON")) soloNodoProva = true;
    else if (!strcasecmp(a, "OFF")) soloNodoProva = false;
    if (msgEngine) msgEngine->setOnlyViaNode(soloNodoProva);
    Serial.printf("SOLO VIA NODO %s (prova a banco: i messaggi via nodo arrivati in diretto %s)\n", soloNodoProva ? "ACCESO" : "spento", soloNodoProva ? "vengono IGNORATI" : "sono accettati");
  } else if (!strncasecmp(line, "SENDTEXT ", 9)) {                    // prova dalla seriale: manda un testo libero (i testi predeterminati stanno nell'app)
    const char* t = line + 9;
    if (!v3::mesh::isValidText(t, strlen(t))) Serial.println("ERR testo non valido (1-150 caratteri ASCII stampabili, senza { e })");
    else if (sendTextNow(t, strlen(t))) Serial.println("OK invio del testo");
#if defined(VL3_VOICE_V2)
  } else if (!strncasecmp(line, "MODO", 4)) {                   // MODO DATI | VSTD | VDIR | VOCE: cambia il modo (fra le due voci a caldo, da e verso i Dati con il riavvio); MODO mostra quello in uso
    const char* a = line + 4; while (*a == ' ') a++;
    int to = -1;
    if (!strcasecmp(a, "DATI")) to = 0;
    else if (!strcasecmp(a, "VSTD") || !strcasecmp(a, "STD")) to = kVoiceStd;
    else if (!strcasecmp(a, "VDIR") || !strcasecmp(a, "DIR") || !strcasecmp(a, "VOCE3")) to = kVoiceDirect;
    else if (!strcasecmp(a, "VOCE")) { const int sv = prefs.getUChar("vsub", kVoiceStd); to = sv == kVoiceDirect ? kVoiceDirect : kVoiceStd; }
    if (to < 0) Serial.printf("modo %s (MODO DATI | MODO VSTD | MODO VDIR | MODO VOCE: fra le due voci a caldo, da e verso i Dati con il riavvio)\n", curMode == kVoiceStd ? "VOCE STANDARD" : curMode == kVoiceDirect ? "VOCE DIRETTA" : "DATI");
    else if (to == curMode) Serial.println("OK sei gia' in questo modo");
    else if (to != 0 && curMode != 0) switchVoice(to);
    else switchMode(to);
  } else if (!strcasecmp(line, "VSTD")) {                          // voce standard V3: statistiche del modo
    if (curMode != kVoiceStd || !hub || !hub->ok()) Serial.println("ERR VSTD: serve il modo Voce standard (MODO VSTD) con l'audio partito");
    else {
      const v3::vd::Session& se = hub->session();
      Serial.printf("[voce std] firmware %s | 3200 a R5 | trasmessi %u pacchetti | sentiti %u, doppi %u, persi %u, rifatti con la parità %u, ripetuti dal nodo %u | START illeggibili %u, scartati %u | ultimo: %s (RSSI %.0f dBm, SNR %.1f) | codifica max %u us, decodifica max %u us | heap libero %u byte\n",
                    LCR_VERSION, static_cast<unsigned>(hub->txPackets()), static_cast<unsigned>(se.rxPackets()), static_cast<unsigned>(se.dupPackets()), static_cast<unsigned>(se.lostPackets()), static_cast<unsigned>(se.recovered()), static_cast<unsigned>(se.relayedHeard()), static_cast<unsigned>(se.startBad()), static_cast<unsigned>(se.rejected()), se.peer()[0] ? se.peer() : "-", se.rxRssi(), se.rxSnr(),
                    static_cast<unsigned>(hub->encodeMaxUs()), static_cast<unsigned>(hub->decodeMaxUs()), static_cast<unsigned>(ESP.getFreeHeap()));
      { char map[66]; se.overMap(map, sizeof map); Serial.printf("[voce std] ultimo over: %s  (. sentito, R rifatto con la parita', X perso; il pacchetto 0, ogni 10 e l'ultimo portano il nominativo)\n", map[0] ? map : "-"); }
      if (se.startBad()) {                                         // diagnostica: perche' il START non si legge (1 nominativo, 2 posizione, 3 perdita, 4 modo) e i suoi byte
        Serial.printf("[voce std] ultimo START illeggibile, motivo %d, byte:", se.startBadWhy());
        for (int i = 0; i < 22; i++) Serial.printf(" %02X", se.startBadHeader()[i]);
        Serial.println();
      }
    }
  } else if (!strncasecmp(line, "VCALL", 5)) {                     // VCALL <nominativo>: chiama (modo Voce diretta)
    if (curMode != kVoiceDirect || !hub || !hub->ok()) Serial.println("ERR VCALL: serve il modo Voce diretta (MODO VDIR) con l'audio partito");
    else {
      const char* a = line + 5; while (*a == ' ') a++;
      refreshFound(); char who[10] = ""; snprintf(who, sizeof(who), "%.9s", a[0] ? a : callTarget());
      for (char* q = who; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q)));
      if (!who[0]) Serial.println("ERR VCALL <nominativo>");
      else if (hub->session().call(who, nowS())) { snprintf(lastPeer, sizeof(lastPeer), "%s", who); Serial.printf("OK chiamo %s (25 s)\n", who); }
      else Serial.println("ERR VCALL: nominativo non valido o chiamata gia' in corso");
    }
  } else if (!strncasecmp(line, "AVVISO", 6) && (line[6] == 0 || line[6] == ' ')) {             // l'avviso del nodo: AVVISO (stato), AVVISO SI, AVVISO NO
    const char* a = line + 6; while (*a == ' ') a++;
    if (!strcasecmp(a, "SI") || !strcasecmp(a, "NO")) {
      if (askIn.dialog()) { askAnswer(!strcasecmp(a, "SI")); Serial.printf("OK risposta %s al nodo %s\n", !strcasecmp(a, "SI") ? "SI" : "NO", askIn.from()); }
      else Serial.println("ERR AVVISO: nessun avviso in attesa");
    } else if (askIn.dialog()) Serial.printf("AVVISO DA %s %s%s%s %d s\n", askIn.from(), askIn.what(), askIn.orig()[0] ? " MITTENTE " : "", askIn.orig(), askIn.secsLeft(nowSec()));
    else Serial.println("AVVISO NESSUNO");
  } else if (!strcasecmp(line, "VTROVATE") || !strcasecmp(line, "VRICERCA")) {       // le stazioni trovate dalla ricerca automatica (voce diretta, R10): una riga ciascuna, la prima e' quella scelta per «Chiama»
    if (curMode != kVoiceDirect || !hub || !hub->ok()) Serial.println("ERR VTROVATE: serve il modo Voce diretta (MODO VDIR) con l'audio partito");
    else {
      refreshFound();
      const v3::vd::Session& se = hub->session();
      Serial.printf("RICERCA %s: annunci miei %u (rimandati per canale occupato %u), ora UTC %s, slot %d di %d, trovate %d\n", se.searching() ? "attiva" : "ferma (sessione in corso)", static_cast<unsigned>(hub->announced()), static_cast<unsigned>(hub->announceBusy()), se.utcValid() ? "valida (slot dall'orologio)" : "assente (a tempo)", se.searchSlot() + 1, v3::vd::kSearchSlots, foundN);
      for (int i = 0; i < foundN; i++) {
        char info[40]; foundInfo(foundList[i], info, sizeof(info));
        Serial.printf("TROVATA %s %s%s %.0f s fa\n", foundList[i].call, info, i == foundIdx ? " *" : "", nowS() - foundList[i].at);
      }
    }
  } else if (!strncasecmp(line, "VEXIT", 5)) {                     // VEXIT: avvisa l'altra mobile ed esce dalla sessione (la voce diretta torna in ascolto)
    if (curMode == kVoiceDirect && hub && hub->ok()) { hub->session().exitSession(nowS()); Serial.println("OK uscita: ESCI mandato tre volte"); }
    else Serial.println("ERR VEXIT: serve il modo Voce diretta");
  } else if (!strcasecmp(line, "MICMIS") || !strncasecmp(line, "TONI", 4) || !strcasecmp(line, "PROVACODEC")) {      // strumenti dell'audio (audio_tests.h): bloccano per qualche secondo
    if (curMode == 0 || !hub || !hub->ok()) Serial.println("ERR serve un modo Voce con l'audio partito (MODO VSTD)");
    else if (hub->busy()) Serial.println("ERR occupato: si sta parlando, ascoltando o chiamando");
    else if (!strcasecmp(line, "MICMIS")) v3::atest::micMeasure(*hub->audio());
    else if (!strcasecmp(line, "PROVACODEC")) v3::atest::codecTest(*hub->audio(), hub->codec());
    else {
      const char* a = line + 4; while (*a == ' ') a++;
      if (*a && strcasecmp(a, "RF")) Serial.println("ERR TONI | TONI RF");
      else v3::atest::toneTest(*hub->audio(), radio, *a != 0, call[0] != 0);
    }
  } else if (!strncasecmp(line, "VBIP", 4)) {                            // VBIP | VBIP PROVA | VBIP GRAVE: suona la sequenza della sveglia (nodo che riceve: 3 bip; nodo che non riceve: due sveglie e bip grave) senza trasmettere; VBIP <f1> <f2> <f3> [durata] [guardia] [assestamento] [grave Hz] [grave ms]: regola e salva
#if defined(VL3_VOICE_V2)
    const char* a = line + 4; while (*a == ' ') a++;
    if (!hub || !hub->ok()) Serial.println("ERR la voce non e' attiva");
    else {
      auto& t = hub->tones();
      if (!strncasecmp(a, "GRAVE", 5)) { hub->wakeCue(false); }
      else if (*a && strncasecmp(a, "PROVA", 5)) {
        int v[8] = {t.hz[0], t.hz[1], t.hz[2], t.ms, t.guardMs, t.settleMs, t.lowHz, t.lowMs}; const int n = sscanf(a, "%d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
        if (n < 3 || v[0] < 200 || v[0] > 3000 || v[1] < 200 || v[1] > 3000 || v[2] < 200 || v[2] > 3000 || v[3] < 30 || v[3] > 400 || v[4] < 0 || v[4] > 1000 || v[5] < 0 || v[5] > 1000 || v[6] < 100 || v[6] > 3000 || v[7] < 50 || v[7] > 1000) Serial.println("ERR VBIP f1 f2 f3 (200-3000 Hz) [durata 30-400 ms] [guardia 0-1000 ms] [assestamento 0-1000 ms] [fallimento 100-3000 Hz] [durata grave 50-1000 ms]");
        else { t.hz[0] = v[0]; t.hz[1] = v[1]; t.hz[2] = v[2]; t.ms = v[3]; t.guardMs = v[4]; t.settleMs = v[5]; t.lowHz = v[6]; t.lowMs = v[7]; char b[64]; snprintf(b, sizeof(b), "%d %d %d %d %d %d %d %d", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]); prefs.putString("vbip3", b); Serial.printf("OK bip della sveglia: %s (salvato)\n", b); hub->wakeCue(true); }
      } else { Serial.printf("bip della sveglia: %d %d %d Hz, %d ms ciascuno, guardia %d ms, assestamento del nodo %d ms, bip di fallimento %d Hz %d ms. Due bip riempiono l'attesa, il terzo suona quando il nodo ripete il mio START (via libera); senza risposta: sveglia ripetuta e bip grave\n", t.hz[0], t.hz[1], t.hz[2], t.ms, t.guardMs, t.settleMs, t.lowHz, t.lowMs); hub->wakeCue(true); }
    }
#else
    Serial.println("ERR serve il firmware con la voce");
#endif
  } else if (!strncasecmp(line, "POSAUTO", 7)) {                          // POSAUTO ON|OFF|STATO|MOVE <secondi>: posizione automatica a R10 (modo Dati; docs/posizione-r10-v3.md)
    const char* a = line + 7; while (*a == ' ') a++;
    if (!*a || !strcasecmp(a, "STATO")) {
      Serial.printf("POSAUTO: %s, in movimento ogni >= %.0f s e 20 m, fermo ogni 10 min; inviati %u; %s\n", posBeacon.enabled() ? "ON" : "OFF", posBeacon.movingMinS(), static_cast<unsigned>(posBeacon.sentCount()),
                    posBeacon.moving() ? "in movimento" : "fermo");
    } else if (!strcasecmp(a, "ON") || !strcasecmp(a, "OFF")) { posBeacon.setEnabled(!strcasecmp(a, "ON")); prefs.putBool("posauto", posBeacon.enabled()); Serial.printf("OK posizione automatica: %s (salvato)\n", posBeacon.enabled() ? "ON" : "OFF"); }
    else if (!strncasecmp(a, "MOVE ", 5)) { const double v = atof(a + 5); posBeacon.setMovingMinS(v); prefs.putUInt("posmove", static_cast<uint32_t>(posBeacon.movingMinS())); Serial.printf("OK in movimento ogni almeno %.0f s (salvato, minimo 30)\n", posBeacon.movingMinS()); }
    else Serial.println("ERR POSAUTO ON|OFF|STATO|MOVE <secondi>");
  } else if (!strncasecmp(line, "VVIA", 4)) {                            // VVIA LOCALE|RADIO|RETE: «Locale» non sveglia mai il nodo; «Via nodo solo radio» e «Via nodo + rete» lo svegliano al primo PTT dopo un silenzio (docs/hello-r10-nodo-v3.md §17)
    const char* a = line + 4; while (*a == ' ') a++;
    const uint8_t cur = prefs.getUChar("vvia", 2);
    if (!*a) { Serial.printf("VVIA: %s\n", cur == 0 ? "LOCALE" : cur == 1 ? "RADIO (via nodo, solo radio)" : "RETE (via nodo + rete, di partenza)"); }
    else {
      uint8_t v = 255; if (!strcasecmp(a, "LOCALE")) v = 0; else if (!strcasecmp(a, "RADIO")) v = 1; else if (!strcasecmp(a, "RETE")) v = 2;
      if (v == 255) Serial.println("ERR VVIA LOCALE|RADIO|RETE");
      else {
        prefs.putUChar("vvia", v);
        if (v != 0) prefs.putBool("vnet", v == 2);
#if defined(VL3_VOICE_V2)
        if (hub && hub->ok()) { hub->setVia(v == 0 ? v3::mobile::VoiceVia::Local : v == 1 ? v3::mobile::VoiceVia::RadioOnly : v3::mobile::VoiceVia::Net); if (v != 0) hub->session().setRadioOnly(v == 1); }
#endif
        Serial.printf("OK voce: %s (salvato)\n", v == 0 ? "LOCALE, il nodo non si sveglia mai" : v == 1 ? "VIA NODO, solo radio" : "VIA NODO + rete");
      }
    }
  } else if (!strncasecmp(line, "VRETE ", 6)) {                         // VRETE ON|OFF: la voce standard va anche in rete attraverso il nodo (ON, di partenza) o solo in radio (OFF): come NET per gli oggetti
    const char* a = line + 6; while (*a == ' ') a++;
    if (!strcasecmp(a, "ON") || !strcasecmp(a, "OFF")) {
      const bool on = !strcasecmp(a, "ON");
      prefs.putBool("vnet", on);
#if defined(VL3_VOICE_V2)
      if (hub && hub->ok()) hub->session().setRadioOnly(!on);
#endif
      Serial.printf("OK voce via rete %s (salvato)\n", on ? "ACCESA: il nodo porta la mia voce anche in rete" : "SPENTA: solo radio, il nodo ripete in aria e basta");
    } else Serial.println("ERR VRETE ON|OFF");
  } else if (!strncasecmp(line, "VOL ", 4) || !strncasecmp(line, "VMIC ", 5)) {      // VOL <passo> | VMIC <dB>: volume dell'altoparlante e fondo del microfono (salvati)
    const bool vol = !strncasecmp(line, "VOL ", 4);
    const int val = atoi(line + (vol ? 4 : 5));
    if (curMode == 0 || !hub || !hub->ok()) Serial.println("ERR VOL/VMIC: servono i modi Voce con l'audio partito");
    else if (vol) { prefs.putInt("vvol", val); hub->setVolume(val); Serial.printf("OK volume %d (salvato)\n", val); }
    else if (val < -80 || val > -36) Serial.println("ERR VMIC <dBFS> da -80 a -36 (il fondo si misura con MICMIS)");
    else { prefs.putInt("vmic", val); hub->setMicFloor(val); Serial.printf("OK fondo del microfono %d dB (salvato)\n", val); }
#endif
  } else if (!strncasecmp(line, "LOC ", 4)) {
    v3::Position lp;
    char lc[7] = {0};
    for (int k = 0; k < 6 && line[4 + k]; k++) lc[k] = static_cast<char>(k < 2 || k > 3 ? (k < 2 ? toupper(line[4 + k]) : tolower(line[4 + k])) : line[4 + k]);
    if (strlen(lc) == 6 && v3::locatorToPosition(lc, lp)) { memcpy(fixedLoc, lc, 7); prefs.putString("loc", lc); Serial.printf("OK locatore %s (salvato): e' la posizione dei testi senza telefono ne' GPS\n", lc); }
    else Serial.println("ERR LOC: servono 6 caratteri, per esempio AA00aa");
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
  } else if (!strncasecmp(line, "BTCODICE", 8)) {                  // BTCODICE: mostra il codice di abbinamento; BTCODICE NUOVO: ne crea un altro, cancella gli abbinamenti e riavvia
    const char* a = line + 8; while (*a == ' ') a++;
    if (!*a) {
      Serial.printf("codice di abbinamento Bluetooth: %06u (fisso: resta lo stesso a ogni avvio; BTCODICE NUOVO lo cambia e cancella gli abbinamenti)\n", static_cast<unsigned>(passkey));
      Serial.printf("CFG BT codice=%06u nome=%s\n", static_cast<unsigned>(passkey), bleName().c_str());           // la riga per le pagine di configurazione (scheda.html)
    }
    else if (!strcasecmp(a, "NUOVO")) {
      const uint32_t nk = 100000 + (esp_random() % 900000);
      prefs.putUInt("btkey", nk);
      NimBLEDevice::deleteAllBonds();
      Serial.printf("OK nuovo codice di abbinamento %06u, abbinamenti cancellati: rimuovi la scheda dal Bluetooth del telefono e riabbinala. Riavvio...\n", static_cast<unsigned>(nk));
      requestRestart();
    } else Serial.println("ERR BTCODICE | BTCODICE NUOVO");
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
    if (changed) { Serial.printf("riavvio per annunciare il nome Bluetooth \"%s\"...\n", bleName().c_str()); requestRestart(); }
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
    else if (line[4] == 'O' || line[4] == 'o') {                       // GPS ON / GPS OFF (salvato; dal 20/12/2026 ACCESO di base sul T-Beam, la v2 lo teneva spento)
      const bool on = (line[5] == 'N' || line[5] == 'n');
      prefs.putBool("gps", on);
      gps.begin(on, prefs.getUInt("gpsbaud", 9600));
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
#endif
  } else if (line[0]) Serial.println("comandi: CALL <nominativo> | BTCODICE [NUOVO] | GRADINO <0-14|AUTO> | FSKRX <gr> <s> | FSKTX <gr> <n> <ms> | FSKTUNE <bw> <gauss> <pre> | GAP <ms> | FSKAGC <trigger> <afc> | SENDTEXT <testo> | LOC <locatore> | BEACON ON|OFF | PPGROUP dest rip1,rip2 byte [R] [ms] | PPRELAY | PPD | PPSTOP | PPSTATO | FREQ <MHz> (canale dati) | VOL n | VMIC dB | MICMIS | TONI [RF] | PROVACODEC | MODO [DATI|VSTD|VDIR|VOCE] | VSTD (voce standard: statistiche) | VCALL <nominativo> | VEXIT (voce V3) | DISPLAY 0|1 | GPS ON|OFF | TCXO ON|OFF | ORA | LOG | WIFI | STATO | POWER <dBm> | BOOST|IOF ON RISCHIO|OFF|STATUS");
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
  const bool poll = !strcasecmp(l, "AVVISO") || !strcasecmp(l, "VTROVATE");       // interrogazioni a intervalli: non si scrivono sulla seriale (riempirebbero il registro)
  if (!poll) Serial.printf("[app] comando: %s\n", l);
  Serial.capture(true);
  Serial.quiet(poll);
  handleLine(l);
  Serial.quiet(false);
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
  Serial.printf("\nVoLoRa V3 mobile con radio vera (STUDIO) %s, firmware %s, %.3f MHz, %d dBm\n", VL3_CHIP, LCR_VERSION, radio.frequencyKhz() / 1000.0, kPowerDbm);
  pmuBegin();
  SPI.begin(pins::kRadioSclk, pins::kRadioMiso, pins::kRadioMosi, pins::kRadioCs);
  radioOk = radio.begin();
  Serial.println(radioOk ? "radio pronta a R10" : "ERRORE: la radio non parte");
  battery.begin();
  oled.begin();
  prefs.begin("vl3", false);
  posBeacon.setEnabled(prefs.getBool("posauto", true)); posBeacon.setMovingMinS(static_cast<double>(prefs.getUInt("posmove", 60)));      // posizione automatica a R10 (modo Dati)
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
  { int m = prefs.getUChar("vmode", 255);                 // tre modi (08/12/2026): 0 Dati, 1 Voce standard (di base dal 09/12/2026), 2 Voce diretta. I valori delle versioni con la voce V2 (1 = voce V2, 3 = voce standard
    if (m == 255) m = kVoiceStd;                          // provvisoria) diventano la voce standard. Mai scelto un modo (scheda nuova o cancellata): si parte in VOCE STANDARD (decisione del 09/12/2026), non nei Dati
    if (m == 3) m = kVoiceStd;
    if (m < 0 || m > 2) m = 0;
    // Accensione, tasto di reset, caduta di tensione, blocco: SEMPRE in Voce standard, mai in Voce diretta (12/12/2026, richiesta dell'autore). La voce diretta si annuncia da sola a R10 (ricerca delle stazioni):
    // una scheda che si accende da sola in Diretta senza antenna trasmetterebbe da sola. Dopo un riavvio fatto dal firmware (cambio di modo, impostazioni) si resta dov'era.
    if (m == kVoiceDirect && esp_reset_reason() != ESP_RST_SW) {
      m = kVoiceStd; prefs.putUChar("vmode", static_cast<uint8_t>(kVoiceStd)); prefs.putUChar("vsub", static_cast<uint8_t>(kVoiceStd));
      Serial.println("[avvio] accesa in Voce diretta: riparte in VOCE STANDARD (la diretta si sceglie dal menu)");
    }
    curMode = m;
    snprintf(lastPeer, sizeof(lastPeer), "%.9s", prefs.getString("vlast", "").c_str()); }
#endif
  if (curMode == 0) oled.startAsync();                      // modo Dati: il trasferimento dei 1024 byte all'OLED va in un task, il ciclo principale non si ferma 25 ms
  readyInit();                                              // dopo un riavvio fatto per ricevere un'immagine: il PRONTO al mittente (23/12/2026)
  kQueue = curMode != 0 ? 12 : 24;
  queue = new (std::nothrow) Frame[kQueue];
  if (!queue) Serial.println("ERRORE: memoria insufficiente per la coda del Bluetooth");
  if (curMode == 0) {                                     // modo Dati: i buffer di ricezione delle immagini (34 KB); in modo Voce restano liberi per la voce V2
    rxBuf = new (std::nothrow) uint8_t[kRxMax];
    rxLen = new (std::nothrow) uint8_t[kRxMax / kPiece];
    rxCap = rxBuf && rxLen ? kRxMax : 0;
    if (!rxCap) Serial.println("ERRORE: memoria insufficiente per il buffer di ricezione delle immagini");
  }
  Serial.printf("[avvio] modo %s, buffer di ricezione %u byte, heap libero %u byte\n", curMode == kVoiceStd ? "VOCE STANDARD (V3 bloccata a Codec2 3200, niente immagini)" : curMode == kVoiceDirect ? "VOCE DIRETTA (Codec2 da 3200 a 700C, niente immagini)" : "DATI (immagini, voce spenta)", static_cast<unsigned>(rxCap), static_cast<unsigned>(ESP.getFreeHeap()));
  rebuild();
  gps.begin(prefs.getBool("gps", true), prefs.getUInt("gpsbaud", 9600));                // T-Beam: GPS di bordo ACCESO di base (20/12/2026): la posizione automatica non deve dipendere dal telefono; GPS OFF lo spegne (salvato). Sulla T3 non c'e' GPS: neutro
  Serial.printf("[avvio] heap libero dopo la Station: %u byte\n", static_cast<unsigned>(ESP.getFreeHeap()));
  Serial.printf("nominativo: %s\n", call[0] ? call : "(non impostato: pagina Installa e configura, o CALL <nominativo>)");

  // Il codice di abbinamento e' SALVATO (si crea la prima volta e resta): con il bonding il telefono si ricollega con le chiavi dell'abbinamento gia' fatto e non rimette il codice, quindi un codice nuovo a ogni
  // avvio (com'era) veniva proposto sullo schermo ma non valeva per il telefono gia' abbinato. BTCODICE NUOVO ne crea un altro e cancella gli abbinamenti (il telefono va rimosso e riabbinato).
  passkey = prefs.getUInt("btkey", 0);
  if (passkey < 100000 || passkey > 999999) { passkey = 100000 + (esp_random() % 900000); prefs.putUInt("btkey", passkey); }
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
  radio.onBasePower = [](int d) { prefs.putInt("pwr", d); };
  if (curMode != 0) {                                      // modi Voce: audio, Codec2 e radio (niente immagini); le due voci (standard e diretta) si scambiano a caldo
    if (call[0] && radioOk) {
      hub = new (std::nothrow) v3::vdb::Board();
      if (hub) hub->setTimeSink(&mobTimeSink);
      uint8_t p7[7]; posBlock7(p7);
      const bool ok = hub && hub->begin(call, p7, &radio, prefs.getInt("vvol", lcr::kDefaultVolume), prefs.getInt("vmic", lcr::kDefaultMicFloorDb), curMode);
      if (hub) hub->setHeardHook(&heardVoiceHook, nullptr);
      if (ok) hub->onWake = wakeNotice;
      if (ok && msgEngine && curMode == kVoiceStd) { msgEngine->setAir(hub->msgAir()); hub->attachMsg(msgEngine); }      // i messaggi di testo in voce standard (22/12/2026, mai provati su schede)
      if (ok) { const String vb = prefs.getString("vbip3", ""); int v[8]; if (vb.length() && sscanf(vb.c_str(), "%d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) { auto& t = hub->tones(); t.hz[0] = v[0]; t.hz[1] = v[1]; t.hz[2] = v[2]; t.ms = v[3]; t.guardMs = v[4]; t.settleMs = v[5]; t.lowHz = v[6]; t.lowMs = v[7]; } }
      if (ok) { const uint8_t via = prefs.getUChar("vvia", 2); hub->setVia(via == 0 ? v3::mobile::VoiceVia::Local : via == 1 ? v3::mobile::VoiceVia::RadioOnly : v3::mobile::VoiceVia::Net); }
      if (ok) hub->session().setRadioOnly(!prefs.getBool("vnet", true));          // «voce via rete» (VRETE): spento = i nodi ripetono solo in aria
      if (ok) tlog.addf(nowSec(), "voce %s pronta (heap libero %u byte)", curMode == kVoiceStd ? "standard" : "diretta", static_cast<unsigned>(ESP.getFreeHeap()));
      else { Serial.printf("ERRORE: la voce non parte (%s)\n", hub ? hub->failReason() : "memoria"); setNotice("VOCE ERRORE"); tlog.addf(nowSec(), "voce NON partita: %s", hub ? hub->failReason() : "memoria"); }
    } else Serial.println("[avvio] modo Voce: serve il nominativo (CALL) e la radio pronta");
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
  const uint32_t loopT0 = micros();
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
      uint8_t esito = 0xFE;                                                              // 0xFE = questo firmware non ha la voce V2 (tolta l'08/12/2026: il Sysop dell'app non puo' piu' trasmettere dalla mobile)
      const uint8_t o[2] = {ble::E_SYSOP, esito};
      linkEvt(o, 2);
      tlog.addf(nowSec(), "comando Sysop dal telefono: %s", esito == 1 ? "trasmesso" : esito == 0xFE ? "senza voce V2" : "rifiutato");
    }
    else if (bridge) { if (f.kind == 0) bridge->onCommand(f.d, f.len); else if (f.kind == 1) bridge->onData(f.d, f.len); }
  }
  handleSerial();
  pumpLogSend(millis());
  pumpCmdSend(millis());
  if (restartPending && cmdActive) restartReqMs = millis();                                                       // la risposta e' ancora in invio: il conto riparte
  if (restartPending && !cmdActive && millis() - restartReqMs >= 600) { Serial.flush(); delay(200); ESP.restart(); }       // risposta uscita (o comando da seriale): ora si riavvia
  checkButtons(millis());
  askPump();
#if defined(VL3_VOICE_V2)
  if (curMode != 0) {                                         // modi Voce (standard e diretta): l'audio, i turni e la sessione; niente Station ne' immagini
    const double nw = nowS();
    if (hub && hub->ok()) {
      static uint32_t lastPosMs3 = 0;
      if (millis() - lastPosMs3 >= 1000) { lastPosMs3 = millis(); uint8_t p7[7]; posBlock7(p7); hub->setPosition(p7); }
      { uint64_t cu = 0; uint16_t cs = 1; uint8_t ch = 0; const bool cok = v3::beaconTimeToSend(utcClock, millis(), &cu, &cs, &ch);       // l'ora per gli slot della ricerca e per il CQ: solo se abbastanza buona (<= 1000 ms, <= 4 salti)
        hub->setClock(cok, cok ? cu : 0, cs, ch); }
      hub->loop(millis(), nw, pttButton.pressed() && pttArmed && !menuSys.anyOpen());
      posBeaconTick(nw, true);                                          // posizione automatica in voce standard: breve uscita a R10 a PTT fermo (18/12/2026)
      if (curMode == kVoiceDirect) {                                    // ricerca: si scrive nel registro quando l'elenco cambia
        static char lastSet[80] = ""; static uint32_t lastChk = 0;
        if (millis() - lastChk >= 1000) {
          lastChk = millis(); refreshFound();
          char now_[80] = ""; for (int i = 0; i < foundN && strlen(now_) < 60; i++) { strncat(now_, foundList[i].call, 9); strncat(now_, " ", 2); }
          if (strcmp(now_, lastSet) != 0) { snprintf(lastSet, sizeof(lastSet), "%s", now_); Serial.printf("[ricerca] stazioni trovate: %d %s\n", foundN, now_); tlog.addf(nowSec(), "ricerca: trovate %d: %s", foundN, now_); }
        }
      }
      if (curMode == kVoiceDirect) {                                     // voce diretta: il PTT parla solo a sessione collegata. Se non lo e', lo schermo dice perche' (prima restava muto)
        static bool pttWas = false;
        const bool pd = pttButton.pressed() && pttArmed && !menuSys.anyOpen();
        if (pd && !pttWas && hub->session().state() != v3::vd::State::Connected) setNotice(lastPeer[0] ? "NON COLLEGATO: CHIAMA" : "PRIMA CHIAMA: TELEFONO");
        pttWas = pd;
      }
      if (curMode == kVoiceStd) {
        { static bool wasTalk = false; const bool tk = hub->talking(); if (tk && !wasTalk) { uint8_t pb[7]; if (posBlock7(pb)) posTxEvent(1, pb); } wasTalk = tk; }       // inizio di una trasmissione di voce: la posizione parte nel pacchetto START
        static char lastHeardCall[10] = "";
        const char* rc = hub->session().peer();
        if (rc[0] && strcmp(rc, lastHeardCall) != 0) { snprintf(lastHeardCall, sizeof(lastHeardCall), "%.9s", rc); snprintf(lastPeer, sizeof(lastPeer), "%.9s", rc); prefs.putString("vlast", lastPeer); Serial.printf("[voce std] sento %s (RSSI %.0f dBm): e' l'ultimo da chiamare in voce diretta\n", rc, hub->session().rxRssi()); tlog.addf(nowSec(), "voce std: sento %s", rc); }
      } else {
        v3::vdb::Board& vb = *hub;
        static v3::vd::State lastSt = v3::vd::State::Listening;
        const v3::vd::State st = vb.session().state();
        if (st != lastSt) {
          static const char* const nm[] = {"in ascolto", "chiamo", "ho risposto", "COLLEGATI", "nessuna risposta", "collegamento troppo debole"};
          Serial.printf("[voce diretta] %s%s%s\n", nm[static_cast<int>(st)], vb.session().peer()[0] ? " con " : "", vb.session().peer());
          tlog.addf(nowSec(), "voce diretta: %s %s", nm[static_cast<int>(st)], vb.session().peer());
          if (st == v3::vd::State::Connected) { snprintf(lastPeer, sizeof(lastPeer), "%.9s", vb.session().peer()); prefs.putString("vlast", lastPeer); Serial.printf("[voce diretta] modo %s a R%d, livello %.0f dBm\n", v3::vd::modeInfo(vb.session().mode()).name, v3::vd::modeInfo(vb.session().mode()).rung, vb.session().peerLevelDbm()); }
          lastSt = st;
        }
      }
    }
    if (rxDirty && bridge) { bridge->setRxState(rxPh, rxVal, rxFrom, rxWhat); rxDirty = false; }
    if (bridge) bridge->poll(nw);
    updateDisplay(nw);
    delay(1);
    return;
  }
#endif
  if (!station) { updateDisplay(nowS()); delay(5); return; }
  const double now = nowS();
  bool dataMode = true;
#if defined(VL3_VOICE_V2)
  if (curMode == 0 && bridge) bridge->setRadio(3, 0, 0);         // modo Dati: la voce e' spenta (E_RADIO modo 3)
#endif
  dialogTick(now);                                               // il via al BEGIN dopo il SI, con l'attesa di kGoDelayS
  if (dlg.active()) dialogLoop(now);                             // dialogo con il nodo: la radio e' a R5 e la Station sta ferma
  else if (dataMode) { radio.service(*station, now); station->poll(now); posBeaconTick(now); readyTick(now); { PosHeard ph; while (station->takePosition(&ph)) heardEvent(0, false, ph.pos, static_cast<int>(ph.rssi), static_cast<int>(ph.snr), ph.rung, ph.call); } }       // i beacon di posizione sentiti a R10 vanno all'app (prima la coda non veniva mai letta)
  if (rxDirty && bridge) { bridge->setRxState(rxPh, rxVal, rxFrom, rxWhat); rxDirty = false; }
  bridge->poll(now);
  { static bool wasSending = false; const bool sNow = station->sending(); if (wasSending && !sNow) { station->returnToRendezvous(now); loopStatPrint(); } wasSending = sNow; }      // fine invio: a R10 subito (la mobile in Dati ascolta R10), dopo il riepilogo del ponte
  logChanges(now);
  updateDisplay(now);
  loopStat.add(micros() - loopT0);                                                  // durata del giro senza la pausa
  { static uint32_t lastStatMs = 0; if (millis() - lastStatMs >= 60000) { lastStatMs = millis(); loopStatPrint(); } }
  delay(1);
}
