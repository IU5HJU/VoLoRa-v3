// Firmware del NODO V3 (05/12/2026): scheletro e misure della T3. Firmware a PARTE rispetto alla mobile (docs/roadmap-nodo-v3.md): stesso nucleo C++ (radio_board.h, medium.h, ...), guscio proprio.
// Questo e' il passo zero della roadmap: compila in CI e MISURA se la T3 basta (memoria libera con radio, SD, Wi-Fi e Bluetooth; spazio per un secondo programma, cioe' per l'OTA; velocita' della SD).
// Non fa ancora il nodo (niente pappagallo, SD di archivio, OTA, APRS, Sysop): solo l'avvio e i comandi di misura. STUDIO: compilato dalla CI, MAI eseguito su una scheda.
//   MISURA  tutte le tappe di memoria      SDTEST  scrive e rilegge 64 kB sulla SD      OTAPREPARA  rifà a mano la preparazione della SD (di norma la fa da solo al primo avvio)      WIFI <ssid> <password>  si collega e misura      CALL <nominativo>      STATO      ?
#include <Arduino.h>
#include <NimBLEDevice.h>
#include "loop_stat.h"                       // misura del ciclo principale (17/12/2026)
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

// Il formato dei pacchetti V2 (codice della v2, NON modificato: third_party/VoLoRa-v2/lib/voicecore): bastano questi tre file per i testi V2, senza VoiceNode ne' audio (la voce completa costa circa 167 kB di heap).
#include "../lib/voicecore/packet.cpp"
#include "../lib/voicecore/position.cpp"
#include "../lib/voicecore/profile.cpp"
#include "../lib/voicecore/node_link.cpp"
#include "../lib/voicecore/sha256.cpp"
#include "display_oled.h"
#include "node_data.h"
#include "node_net.h"
#include "wifi_retry.h"
#include "node_radio.h"
#include "node_display.h"
#include "node_selftest.h"
#include "node_shell.h"
#include "freq.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "ota_fetch.h"                                       // aggiornamento da indirizzo: build.json e nodo.vl3f (docs/ota-nodo-v3.md §9)
#include "ota_esp.h"                                         // aggiornamento OTA: SD come appoggio, partizioni, registro d'avvio (docs/ota-nodo-v3.md)
#include "beacon_time.h"                                  // l'ora UTC del nodo (NTP) e il BEACON con l'ora per le mobili
#include "clock.h"
#include <sys/time.h>
#include "nodo_page.h"
#include "archivio_page.h"                  // la pagina dell'archivio delle foto, a parte (17/12/2026)
#include "photo_trim.h"                       // il nodo tiene solo le ultime 10 foto
#include "nodo_web.h"
#include "position_text.h"
#include "position.h"
#include "radio_board.h"
#include "sd_layout.h"

#ifndef LCR_VERSION
#define LCR_VERSION "dev"
#endif

// microSD della T3 V1.6.1 (SPI propria, separata dalla radio): pin della scheda, gli stessi che la v2 elenca come «slot microSD»
constexpr int kSdCs = 13, kSdMosi = 15, kSdMiso = 2, kSdSclk = 14;

static v3::img::BoardRadio radio;
static Preferences prefs;
static SPIClass sdSpi(HSPI);
static char call[13] = "";
static bool radioOk = false, sdOk = false, bleOn = false, wifiOn = false;
// Il guscio, la radio e il ripetitore nascono solo all'avvio (con il nominativo impostato): dopo CALL o RIPETITORE ON|OFF il nodo si riavvia da solo (09/12/2026: prima restava sordo finche' non lo si riavviava a mano)
static uint32_t restartAtMs = 0;
static bool autoRestart = true, restartWanted = false;                 // AUTORIAVVIO OFF (solo in RAM): la pagina di configurazione manda tutte le impostazioni e poi un solo RIAVVIA
static void restartNow() { restartAtMs = millis() + 800; if (!restartAtMs) restartAtMs = 1; }
static void otaLoadUrl();                                                    // definita piu' sotto (l'indirizzo da cui il nodo preleva il firmware)
static v3::otaesp::Ota otaMgr;                                               // aggiornamento OTA del nodo (ota_esp.h)
// ---- guardiani del nodo (17/12/2026, il nodo si e' piantato e la rete e' restata giu': riavvio a mano) ----
// 1) Watchdog sul ciclo principale: se un giro resta fermo per kLoopWdtS secondi il nodo si riavvia da solo con un PANICO (la seriale stampa dove era fermo). Le operazioni lunghe lo alimentano (wdtFeed).
// 2) Wi-Fi: se per kWifiDeadS secondi non c'e' un Wi-Fi VERO (collegato e con un indirizzo IP valido) il nodo si riavvia da solo (prima riprovava per sempre senza mai arrendersi).
// 3) Ogni riavvio voluto scrive il motivo e lo ricorda: al boot dopo si legge insieme alla causa dell'ESP32.
static constexpr uint32_t kLoopWdtS = 60;
static constexpr uint32_t kWifiDeadS = 600;
static void wdtFeed() { esp_task_wdt_reset(); }
[[noreturn]] static void rebootBecause(const char* why) {
  Serial.printf("[riavvio] %s: il nodo si riavvia da solo (heap libero %u, minimo %u, blocco massimo %u)\n", why, static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
  { Preferences pr; if (pr.begin("vl3nodo", false)) { pr.putString("rbwhy", why); pr.end(); } }
  Serial.flush(); delay(200); ESP.restart();
  for (;;) delay(1000);
}
static const char* resetReasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "accensione";
    case ESP_RST_EXT: return "tasto di reset";
    case ESP_RST_SW: return "riavvio da programma";
    case ESP_RST_PANIC: return "PANICO (errore o watchdog con traccia)";
    case ESP_RST_INT_WDT: return "watchdog delle interruzioni";
    case ESP_RST_TASK_WDT: return "watchdog di un task";
    case ESP_RST_WDT: return "altro watchdog";
    case ESP_RST_DEEPSLEEP: return "uscita dal sonno profondo";
    case ESP_RST_BROWNOUT: return "calo dell'alimentazione (brownout)";
    default: return "sconosciuta";
  }
}
static void restartSoon() { restartWanted = true; if (autoRestart) restartNow(); else Serial.println("[nodo] riavvio in attesa: scrivi RIAVVIA per applicare le impostazioni"); }

// OLED del nodo (node_display.h): schermate e regola che evita di disegnare nelle fasi critiche. `lastRadioMs` va aggiornato da chi riceve i frame radio (porte vere, ancora da scrivere): con 0 il nodo e' sempre «tranquillo».
static OledDisplay oled;
static v3::nodeui::Gate oledGate;
static uint32_t lastRadioMs = 0;
static char lastEventText[22] = "";
static uint32_t lastEventMs = 0;
static void noteEvent(const char* t) { snprintf(lastEventText, sizeof(lastEventText), "%.21s", t); lastEventMs = millis(); }

static void stage(const char* name) {
  Serial.printf("[misura] %-32s heap libero %7u  minimo %7u  blocco massimo %7u\n", name, static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
}

static bool startSd() {
  if (sdOk) return true;
  sdSpi.begin(kSdSclk, kSdMiso, kSdMosi, kSdCs);
  sdOk = SD.begin(kSdCs, sdSpi, 4000000);
  if (!sdOk) { Serial.println("[sd] NESSUNA scheda (o non risponde: inserita? FAT32?)"); return false; }
  const uint8_t t = SD.cardType();
  Serial.printf("[sd] scheda %s, %llu MB, usati %llu MB\n", t == CARD_MMC ? "MMC" : t == CARD_SD ? "SD" : t == CARD_SDHC ? "SDHC" : "?", SD.cardSize() / (1024ULL * 1024ULL), SD.usedBytes() / (1024ULL * 1024ULL));
  return true;
}
[[maybe_unused]] static void startBle() {
  if (bleOn) return;
  NimBLEDevice::init(call[0] ? (String("VoLoRa-nodo ") + call).c_str() : "VoLoRa-nodo");
  bleOn = true;
}

static void sdTest() {
  if (!startSd()) return;
  static uint8_t buf[1024];
  for (size_t i = 0; i < sizeof(buf); i++) buf[i] = static_cast<uint8_t>(i * 31 + 7);
  const char* path = "/prova-nodo.bin";
  uint32_t t0 = millis();
  File f = SD.open(path, FILE_WRITE);
  if (!f) { Serial.println("[sd] ERRORE: non riesco a creare il file"); return; }
  for (int i = 0; i < 64; i++) f.write(buf, sizeof(buf));
  f.close();
  const uint32_t tw = millis() - t0;
  t0 = millis();
  f = SD.open(path, FILE_READ);
  size_t n = 0; bool same = true;
  uint8_t rb[1024];
  while (f && f.available()) { const size_t k = f.read(rb, sizeof(rb)); if (k != sizeof(rb) || memcmp(rb, buf, k) != 0) same = false; n += k; }
  if (f) f.close();
  const uint32_t tr = millis() - t0;
  SD.remove(path);
  Serial.printf("[sd] scritti 64 kB in %u ms (%.0f kB/s), riletti %u byte in %u ms (%.0f kB/s), contenuto %s\n", static_cast<unsigned>(tw), tw ? 64000.0 / tw : 0.0, static_cast<unsigned>(n), static_cast<unsigned>(tr), tr ? n / 1000.0 / (tr / 1000.0) : 0.0, same && n == 65536 ? "identico" : "DIVERSO");
}

// Spazio dedicato all'OTA sulla SD (sd_layout.h): crea /ota/staging.bin della sua dimensione piena (una volta sola); scrive a blocchi da 4 kB e dice quanto ci mette.
static uint64_t otaFileBytes() {
  if (!sdOk || !SD.exists(v3::sdl::kOtaFile)) return 0;
  File f = SD.open(v3::sdl::kOtaFile, FILE_READ);
  if (!f) return 0;
  const uint64_t n = f.size(); f.close();
  return n;
}
static void otaPrepare() {
  if (!startSd()) return;
  if (!v3::sdl::cardUsable(SD.cardSize())) { Serial.printf("[ota] la SD (%llu MB) e' troppo piccola: servono almeno %llu MB\n", SD.cardSize() / (1024ULL * 1024ULL), v3::sdl::kMinCardBytes / (1024ULL * 1024ULL)); return; }
  SD.mkdir(v3::sdl::kOtaDir);
  SD.mkdir(v3::sdl::kObjectsDir);
  const uint64_t have = otaFileBytes();
  if (have >= v3::sdl::kOtaReserveBytes) { Serial.printf("[ota] area OTA gia' pronta: %s, %llu byte\n", v3::sdl::kOtaFile, have); return; }
  Serial.printf("[ota] creo %s da %llu MB (puo' richiedere diversi secondi)...\n", v3::sdl::kOtaFile, v3::sdl::kOtaReserveBytes / (1024ULL * 1024ULL));
  const uint32_t t0 = millis();
  SD.remove(v3::sdl::kOtaFile);
  File f = SD.open(v3::sdl::kOtaFile, FILE_WRITE);
  if (!f) { Serial.println("[ota] ERRORE: non riesco a creare il file"); return; }
  static uint8_t z[4096];
  memset(z, 0xFF, sizeof(z));                                           // 0xFF come la flash cancellata
  uint64_t done = 0;
  while (done < v3::sdl::kOtaReserveBytes) { if (f.write(z, sizeof(z)) != sizeof(z)) break; done += sizeof(z); if ((done & 0xFFFFF) == 0) wdtFeed(); }
  f.close();
  Serial.printf("[ota] %s: %llu byte in %u ms%s\n", v3::sdl::kOtaFile, done, static_cast<unsigned>(millis() - t0), done >= v3::sdl::kOtaReserveBytes ? ", area pronta" : " (INCOMPLETA: SD piena o in errore)");
}

// Al primo avvio con una SD valida (FAT32, almeno 12 MB) il nodo crea da solo /ota, /oggetti e il file riservato; la scheda non si formatta mai. Ai riavvii successivi l'area c'e' gia' e non si rifa nulla.
static void autoPrepareSd() {
  const bool present = startSd();
  const v3::sdl::Prep w = v3::sdl::prepNeeded(present, present ? SD.cardSize() : 0, otaFileBytes());
  switch (w) {
    case v3::sdl::Prep::NoCard: Serial.println("[sd] nessuna SD: il nodo lavora senza archivio (formattala FAT32 su un PC e riavvia)"); break;
    case v3::sdl::Prep::TooSmall: Serial.println("[sd] SD troppo piccola per l'archivio: il nodo lavora senza"); break;
    case v3::sdl::Prep::Ready: Serial.println("[sd] area OTA gia' pronta"); break;
    case v3::sdl::Prep::Create: Serial.println("[sd] primo avvio con questa SD: preparo le cartelle e l'area OTA"); otaPrepare(); break;
  }
}

// ---- Il guscio del nodo (node_shell.h) con le porte del BANCO ----
// Le porte che servono alla radio (testi V2 in voce, sessioni dati dalla SD, inoltro al reflector e all'altro nodo) NON sono ancora collegate alla radio vera: qui scrivono sulla seriale e aspettano
// l'esito dal comando ESITO. La SD e' vera (gli oggetti sono file /oggetti/<id>.bin). Cosi' la logica del nodo si prova sulla T3 con la sola SD, a mano, prima di collegare la radio.
//   TESTO <testo V2>   un testo V2 sentito      SENTITO <nominativo>   una mobile sentita      OGGETTO <da> <a> <byte> [rete]   un oggetto arriva (a = destinatario finale, CQ o un nominativo; rete = dall'altro nodo)
//   RETE ON|OFF  Internet raggiungibile      ESITO OK|FAIL   l'esito dell'operazione in corso (sessione dati o inoltro)      AVVISO <da> <a>   l'altro nodo dice «consegnato»      NODO   lo stato
static const char* nodeCall() { return call; }                         // il nominativo salvato e' gia' «<nominativo>/N» (makeNodeCall, decisione del 06/12/2026)
static uint64_t sdArchiveFree() { if (!sdOk) return 0; return v3::sdl::archiveFree(SD.cardSize(), SD.usedBytes(), SD.exists(v3::sdl::kOtaFile) ? v3::sdl::kOtaReserveBytes : 0); }
// Il collegamento a Internet e' ancora SIMULATO dal banco (RETE ON|OFF, ESITO OK|FAIL): il client del reflector non c'e' ancora.
struct BenchNet : v3::node::NetLink {
  bool netUp = false;
  v3::node::Res fwdRes = v3::node::Res::Fail;
  bool online() override { return netUp; }
  void forward(const char* from, const char* fin, uint16_t id, uint32_t size, uint8_t kind) override { (void)kind; fwdRes = v3::node::Res::Pending; Serial.printf("[nodo] INOLTRO %u (%u byte, da %s per %s) al reflector (client non scritto: ESITO OK|FAIL)\n", static_cast<unsigned>(id), static_cast<unsigned>(size), from, fin); }
  v3::node::Res forwardResult() override { return fwdRes; }
  void notifyDelivered(const char* from, const char* fin) override { Serial.printf("[nodo] AVVISO all'altro nodo: l'oggetto di %s e' stato consegnato a %s\n", from, fin); }
};
static BenchNet benchNet;

// Il collegamento al reflector: UDP del Wi-Fi. Il nome del reflector si risolve quando il Wi-Fi e' su (e di nuovo ogni 5 minuti); i pacchetti si perdono in silenzio se la rete non c'e': il client li rimanda.
struct WifiUdp : v3::node::Udp {
  WiFiUDP u; IPAddress ip; bool haveIp = false, begun = false; uint16_t port = 0; uint32_t lastTry = 0; char host[48] = "";
  void config(const char* h, uint16_t p) { snprintf(host, sizeof(host), "%s", h); port = p; haveIp = false; }
  void tick() {
    if (WiFi.status() != WL_CONNECTED || !host[0]) return;
    if (!begun) { u.begin(static_cast<uint16_t>(40000 + esp_random() % 20000)); begun = true; }
    const uint32_t ms = millis();
    if ((!haveIp && ms - lastTry > 5000) || (haveIp && ms - lastTry > 300000)) { lastTry = ms; IPAddress a; if (WiFi.hostByName(host, a)) { ip = a; haveIp = true; Serial.printf("[rete] reflector %s = %s\n", host, a.toString().c_str()); } }
  }
  void send(const uint8_t* d, size_t n) override { if (!haveIp || !begun || WiFi.status() != WL_CONNECTED) return; u.beginPacket(ip, port); u.write(d, n); u.endPacket(); }
  int recv(uint8_t* b, size_t cap) override { if (!begun) return 0; const int n = u.parsePacket(); if (n <= 0) return 0; const int k = u.read(b, cap); return k > 0 ? k : 0; }
};
static WifiUdp wifiUdp;
static v3::node::NodeNet* nodeNet = nullptr;
// La lista dei nodi sulla SD (/nodi/lista.txt, un file di testo): si riscrive intera a ogni lista completa, si rilegge all'avvio. Senza SD resta solo in RAM. STUDIO: compilato dalla CI, mai su scheda.
struct SdNodi : v3::nodes::Store {
  bool save(const char* text, size_t n) override {
    if (!sdOk) return false;
    SD.mkdir(v3::sdl::kNodiDir);
    SD.remove(v3::sdl::kNodiFile);
    File f = SD.open(v3::sdl::kNodiFile, FILE_WRITE);
    if (!f) return false;
    const size_t w = f.write(reinterpret_cast<const uint8_t*>(text), n);
    f.close();
    return w == n;
  }
  int load(char* out, size_t cap) override {
    if (!sdOk || !SD.exists(v3::sdl::kNodiFile)) return -1;
    File f = SD.open(v3::sdl::kNodiFile, FILE_READ);
    if (!f) return -1;
    const size_t sz = f.size();
    if (sz == 0 || sz > cap) { f.close(); return -1; }
    const int k = static_cast<int>(f.read(reinterpret_cast<uint8_t*>(out), sz));
    f.close();
    return k;
  }
};
static SdNodi sdNodi;
static uint32_t espRng() { return esp_random(); }
// 26/12/2026: build di PROVA dell'aggiornamento da pagina (OTA): stesso programma della 735, serve solo un numero di compilazione piu' nuovo
static char reflHost[48] = "", reflKey[33] = "";
static AsyncWebServer* webServer = nullptr;                 // la pagina di configurazione sulla rete di casa (vedi sotto, webStart)
static char webPass[12] = "";
static uint16_t reflPort = 0; static uint32_t reflNodeId = 0;

// I file dell'archivio sulla SD: /oggetti/<id>.bin. Il file in scrittura resta aperto durante una sessione (aprirlo e chiuderlo a ogni pezzo da 16 byte sarebbe lentissimo); in lettura si tiene aperto l'ultimo.
struct SdFs : v3::node::Fs {
  File w, r; bool wOpen = false, rOpen = false; uint16_t wId = 0, rId = 0;
  bool szOk = false; uint16_t szId = 0; size_t sz = 0;
  static void path(char* f, size_t n, uint16_t id) { snprintf(f, n, "%s/%u.bin", v3::sdl::kObjectsDir, static_cast<unsigned>(id)); }
  void closeAll() { if (wOpen) { w.close(); wOpen = false; } if (rOpen) { r.close(); rOpen = false; } }
  void flush() override { if (wOpen) w.flush(); }
  bool create(uint16_t id) override {
    if (!sdOk) return false;
    closeAll(); char f[32]; path(f, sizeof(f), id);
    File fl = SD.open(f, FILE_WRITE); if (!fl) return false;
    fl.close(); szOk = true; szId = id; sz = 0; return true;
  }
  bool write(uint16_t id, size_t off, const uint8_t* d, size_t n) override {
    if (!sdOk) return false;
    if (!wOpen || wId != id) { if (wOpen) w.close(); char f[32]; path(f, sizeof(f), id); w = SD.open(f, "r+"); wOpen = static_cast<bool>(w); wId = id; if (!wOpen) return false; }
    if (!w.seek(off)) return false;
    const size_t k = w.write(d, n);
    if (szOk && szId == id && off + n > sz) sz = off + n;
    return k == n;
  }
  bool read(uint16_t id, size_t off, size_t n, uint8_t* out) override {
    if (!sdOk) return false;
    if (wOpen && wId == id) w.flush();
    if (!rOpen || rId != id) { if (rOpen) r.close(); char f[32]; path(f, sizeof(f), id); r = SD.open(f, FILE_READ); rOpen = static_cast<bool>(r); rId = id; if (!rOpen) return false; }
    if (!r.seek(off)) return false;
    return r.read(out, n) == n;
  }
  size_t size(uint16_t id) override {
    if (szOk && szId == id) return sz;
    if (!sdOk) return 0;
    char f[32]; path(f, sizeof(f), id); File fl = SD.open(f, FILE_READ); if (!fl) return 0;
    const size_t n = fl.size(); fl.close(); szOk = true; szId = id; sz = n; return n;
  }
  void remove(uint16_t id) override { closeAll(); if (szId == id) szOk = false; char f[32]; path(f, sizeof(f), id); if (sdOk) { SD.remove(f); char m[40]; snprintf(m, sizeof(m), "%s/%u.txt", v3::sdl::kObjectsDir, static_cast<unsigned>(id)); SD.remove(m); } Serial.printf("[nodo] oggetto %u cancellato dalla SD\n", static_cast<unsigned>(id)); }
  bool exists(uint16_t id) override { if (!sdOk) return false; char f[32]; path(f, sizeof(f), id); return SD.exists(f); }
};
static SdFs sdFs;
static volatile bool photoTrimDue = false;                 // c'e' una foto nuova (o e' l'avvio): il ciclo controlla che non ce ne siano piu' di 10
struct SdEnv : v3::node::NodeEnv {
  uint64_t sdFree() override { return sdArchiveFree(); }
  uint64_t archiveTotal() override { return sdOk ? SD.cardSize() - v3::sdl::kOtaReserveBytes : 0; }
  void removeObject(uint16_t id) override { sdFs.remove(id); }
  // a fianco di /oggetti/<id>.bin un /oggetti/<id>.txt di una riga: «mittente destinatario tipo byte arrivato-da-altro-nodo solo-radio» («-» = non noto). Serve alla pagina di rete dopo un riavvio.
  void objectInfo(uint16_t id, const char* from, const char* fin, uint32_t size, uint8_t kind, bool inbound, bool radioOnly) override {
    if (!sdOk) return;
    char f[40]; snprintf(f, sizeof(f), "%s/%u.txt", v3::sdl::kObjectsDir, static_cast<unsigned>(id));
    SD.remove(f);
    File fl = SD.open(f, FILE_WRITE); if (!fl) return;
    uint32_t seq = 0;                                                            // numero di arrivo delle foto: serve a tenere solo le ultime 10 (photo_trim.h), si ricorda fra i riavvii
    if (kind == 2) { seq = prefs.getUInt("fseq", 0) + 1; prefs.putUInt("fseq", seq); photoTrimDue = true; }
    fl.printf("%s %s %u %u %d %d %u\n", from[0] ? from : "-", fin[0] ? fin : "-", static_cast<unsigned>(kind), static_cast<unsigned>(size), inbound ? 1 : 0, radioOnly ? 1 : 0, static_cast<unsigned>(seq));
    fl.close();
  }
};
static SdEnv sdEnv;

// La radio unica: voce V2 (testi) o dati V3 (node_radio.h). Il guscio decide quando passare; qui si riconfigura il chip.
static v3::img::Station* station = nullptr;
// RIPETITORE della voce standard V3 (08/12/2026, docs/voce-standard-v3.md): comando RIPETITORE ON, salvato; con la posizione impostata. «Voce» diventa R5 con la sync V3 (niente testi V2: i testi sono TESTO 14/12).
static bool repMode = false;                                              // la voce standard V3 e' attiva (c'e' il nominativo): il nodo ascolta sempre, manda in rete e trasmette cio' che arriva da Internet
static bool isoMode = false;                                              // in piu': il ripetitore isofrequenza (la spunta): ripete in aria la voce sentita in aria
static bool repVoiceNow = false;                                          // la radio e' sulla voce standard (R5) adesso
static bool repTxDonePending = false;
static v3::vs::Repeater* repStation = nullptr;
// L'ora UTC del nodo (11/12/2026): da NTP via Wi-Fi (SNTP), incertezza dichiarata 100 ms (prudente). E' il riferimento d'ora per le mobili: il ripetitore manda un BEACON con l'ora ogni minuto
// (voice_repeater.h, sendTimeBeacon) sul gradino della voce e le mobili lo adottano con le regole dei BEACON (beacon_time.h). Senza Wi-Fi o senza NTP il nodo non manda nessuna ora.
static v3::UtcClock utcClock;
struct NodeTimeSource : v3::vs::TimeSource {
  bool timeNow(uint64_t* u, uint16_t* sg, uint8_t* hp) override { return v3::beaconTimeToSend(utcClock, millis(), u, sg, hp); }
};
static NodeTimeSource nodeTime;
static uint32_t ntpLastSetMs = 0; static bool ntpStarted = false, ntpEverSet = false;
static void ntpWatch() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!ntpStarted) { ntpStarted = true; configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com"); Serial.println("[ora] NTP avviato (pool.ntp.org, time.google.com, time.cloudflare.com)"); }
  if (time(nullptr) < 1700000000) return;                                // non ancora sincronizzato
  if (ntpEverSet && millis() - ntpLastSetMs < 600000UL) return;          // l'ora si rinnova ogni 10 minuti (l'incertezza cresce di 12 ms in 10 minuti)
  struct timeval tv; gettimeofday(&tv, nullptr);
  const uint64_t u = static_cast<uint64_t>(tv.tv_sec) * 1000ULL + static_cast<uint64_t>(tv.tv_usec / 1000);
  ntpLastSetMs = millis();
  if (utcClock.set(u, v3::ClockSource::Ntp, v3::kClockSigmaNtpMs, millis())) {
    if (!ntpEverSet) Serial.printf("[ora] NTP sincronizzato: UTC %llu ms Unix, incertezza %u ms: il nodo manda l'ora alle mobili con un BEACON ogni %d minuti\n", static_cast<unsigned long long>(u), static_cast<unsigned>(v3::kClockSigmaNtpMs), repStation ? static_cast<int>(repStation->timeEvery() / 60.0) : 0);
    ntpEverSet = true;
  }
}
struct RepPort : v3::vs::RadioPort {
  bool send(const uint8_t* f, size_t n) override { return radio.benchSend(f, n); }
  size_t poll(uint8_t* buf, size_t cap, double* rssi, double* snr) override {
    const size_t n = radio.benchPollRx(buf, cap, rssi, snr);
    if (n) {                                                                     // diagnosi (12/12/2026): ogni TESTO V3 sentito in voce si vede sulla seriale, cosi' si sa se la richiesta e' arrivata
      v3::mesh::Testo t;
      if (v3::mesh::decodeTesto(buf, n, &t)) Serial.printf("[nodo] TESTO V3 sentito da %s: \"%s\" (%u byte, RSSI %.0f, SNR %.1f)\n", t.call, t.text, static_cast<unsigned>(n), *rssi, *snr);
      else {
        v3::vs::Frame vf;                                                        // non e' un TESTO: se non e' nemmeno voce standard si vede lo stesso (frame corrotto o di un altro tipo)
        if (!v3::vs::dec(buf, n, &vf) && !v3::vd::isParity(buf, n)) { Serial.printf("[nodo] frame sentito, ne' voce ne' testo: %u byte, primi byte", static_cast<unsigned>(n)); for (size_t i = 0; i < n && i < 8; i++) Serial.printf(" %02X", buf[i]); Serial.printf(" (RSSI %.0f, SNR %.1f)\n", *rssi, *snr); }
      }
    }
    return n;
  }
  bool busy() override { return radio.channelBusyV2(); }
  uint32_t crcErrors() override { return radio.rxErrors(); }
  // BEACON con l'ora a R10 (voice_repeater.h, sendTimeBeacon10): si cambia gradino, si fa il CAD a R10 e, se e' libero, si trasmette; leaveRung torna al gradino della voce (R5)
  int enterRung(int rung) override {
    if (!radio.benchSetRung(rung)) { radio.benchSetRung(5); return -1; }
    if (radio.channelBusyV2()) { radio.benchSetRung(5); return 0; }
    return 1;
  }
  void leaveRung() override { radio.benchSetRung(5); }
};
static RepPort repPort;
struct BoardMode : v3::node::RadioMode {
  void toVoice() override {
    if (repMode) { radio.setV3(); radio.benchSetRung(5); repVoiceNow = true; Serial.println("[radio] modo VOCE STANDARD V3 (R5): ripetitore"); return; }
    const v3::v2text::Params p = v3::v2text::standardParams(); radio.setV2(p.bwKhz, p.sf, p.cr, p.preamble, p.sync); Serial.println("[radio] modo VOCE (testi V2)");
  }
  void toData() override { repVoiceNow = false; if (station) station->toRendezvous(); radio.setV3(); Serial.printf("[radio] modo DATI V3 (gradino R%d, %.3f MHz)\n", radio.rung(), radio.frequencyKhz() / 1000.0); }
  bool voiceBusy() override { return (repVoiceNow || radio.inV2()) && radio.channelBusyV2(); }
};
static BoardMode boardMode;
static v3::node::NodeRadio* nodeRadio = nullptr;
struct BoardV2Tx : v3::node::V2Tx {
  bool transmit(const uint8_t* f, size_t n) override {
    v3::v2text::Rx rx;
    if (repVoiceNow) { const bool ok = radio.benchSend(f, n); if (ok) repTxDonePending = true; Serial.printf("[nodo] %s trasmesso (%u byte)\n", n >= 7 && (f[0] & 15) == 13 ? (n == 9 ? "BEACON «torno a R10»" : "BEACON") : "TESTO V3", static_cast<unsigned>(n)); return ok; }     // bloccante: la fine si segnala al giro dopo
    if (v3::v2text::decode(f, n, &rx)) Serial.printf("[nodo] TESTO V2 trasmesso (%u byte): %s\n", static_cast<unsigned>(n), rx.text);
    return radio.transmit(f, n);
  }
};
static BoardV2Tx boardV2Tx;
// ---- Autotest (comando PROVA): tutti i percorsi del guscio, a tempo virtuale, con la SD vera ----
static void objPath(char* f, size_t n, uint16_t id) { snprintf(f, n, "%s/%u.bin", v3::sdl::kObjectsDir, static_cast<unsigned>(id)); }
static void stMakeObj(uint16_t id, uint32_t bytes) {
  if (!sdOk) return;
  char f[32]; objPath(f, sizeof(f), id);
  File fl = SD.open(f, FILE_WRITE); if (!fl) return;
  uint8_t b[256]; for (size_t i = 0; i < sizeof(b); i++) b[i] = static_cast<uint8_t>(i);
  for (uint32_t w = 0; w < bytes; w += sizeof(b)) fl.write(b, bytes - w < sizeof(b) ? bytes - w : sizeof(b));
  fl.close();
}
static bool stObjExists(uint16_t id) { if (!sdOk) return false; char f[32]; objPath(f, sizeof(f), id); return SD.exists(f); }
static void stRemoveObj(uint16_t id) { if (!sdOk) return; char f[32]; objPath(f, sizeof(f), id); SD.remove(f); }
static uint64_t stSdTotal() { return sdOk ? SD.cardSize() - v3::sdl::kOtaReserveBytes : 0; }
static void stLog(bool ok, const char* m) { Serial.printf("[prova] %s: %s\n", ok ? "ok" : "FALLITO", m); }
static void runSelfTestCmd() {
  if (!startSd()) { Serial.println("[prova] serve la SD (FAT32): senza, l'autotest non ha senso"); return; }
  SD.mkdir(v3::sdl::kObjectsDir);
  const uint32_t free0 = ESP.getFreeHeap();
  v3::node::SelfTestEnv env{stMakeObj, stObjExists, stRemoveObj, sdArchiveFree, stSdTotal, stLog};
  int total = 0;
  const uint32_t t0 = millis();
  const int bad = v3::node::runSelfTest(env, &total);
  Serial.printf("[prova] %d controlli, %d falliti, %u ms. Guscio: %u byte, archivio logico %u byte. Heap libero prima %u, ora %u, minimo %u, blocco massimo %u\n", total, bad, static_cast<unsigned>(millis() - t0),
                static_cast<unsigned>(sizeof(v3::node::Shell)), static_cast<unsigned>(sizeof(v3::nodestore::Store)), static_cast<unsigned>(free0), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
  Serial.println(bad == 0 ? "[prova] TUTTO OK" : "[prova] CI SONO CONTROLLI FALLITI: mandare queste righe");
}
static v3::node::Shell* shell = nullptr;
static uint16_t nextObjId = 1;
static v3::node::FsStore* nodeFsStore = nullptr;
static v3::node::NodeData* nodeData = nullptr;
static uint8_t nodePos[7] = {0};
static bool nodeHasPos = false;
// La posizione del nodo: testo salvato (locatore «JN53kt» o coordinate «43.76930,11.25590», position_text.h) -> blocco da 7 byte usato da tutto il resto. false se il testo non e' valido.
static bool applyNodePos(const char* text) {
  v3::postext::Result r; const char* e = nullptr;
  if (!v3::postext::parse(text, &r, &e)) return false;
  memcpy(nodePos, r.block, sizeof(nodePos)); nodeHasPos = true;
  return true;
}
// Identificativo a mano: ritorna il messaggio per chi l'ha chiesto (la pagina web e la seriale dicono la stessa cosa)
static const char* identifyNow(bool* ok) {
  *ok = false;
  if (!repStation) return "La voce V3 e' ferma: manca il nominativo del nodo.";
  if (!nodeHasPos) return "L'identificativo dice anche la posizione: imposta prima il locatore del nodo.";
  repStation->requestIdentify(); *ok = true;
  return "Identificativo in coda: parte appena il canale e' libero, poi esce anche il frame NODO con la frequenza.";
}
// La presentazione del nodo al reflector (mappa, distanza, APRS): posizione da LOC, frequenza di lavoro, SSID APRS (di base 11, NODOSSID per cambiarlo) e un testo.
// Il testo del nodo su APRS (facoltativo, fino a 40 caratteri ASCII stampabili): di base «Nodo VoLoRa V3»
static const char* nodeText() { static char t[48]; const String s = prefs.getString("ntext", ""); snprintf(t, sizeof(t), "%s", s.length() ? s.c_str() : "Nodo VoLoRa V3"); return t; }
static void pushNodeInfo() {
  if (!nodeNet || !nodeHasPos) return;
  v3::Position p;
  if (!v3::positionFromBlock(nodePos, p) || !p.valid) return;
  nodeNet->setInfo(p.latE7, p.lonE7, static_cast<uint32_t>(radio.frequencyKhz() + 0.5), static_cast<uint8_t>(prefs.getUChar("nssid", 11)), nodeText()); 
}
static v3::node::Shell* ensureShell() {
  if (shell) return shell;
  nodeFsStore = new v3::node::FsStore(&sdFs);
  station = new v3::img::Station(reinterpret_cast<const uint8_t*>(nodeCall()), strlen(nodeCall()), kBoardSx1262, false, &radio, nodeFsStore, v3::img::kWindowFrames, true,
                                 kBoardSx1262 ? 0 : static_cast<uint16_t>(1u << 3), radio.frequencyKhz());          // R3 sull'SX1278 non c'e', come sulla mobile
  nodeData = new v3::node::NodeData(station, &sdFs, nodeFsStore);
  if (nodeHasPos) nodeData->setPosition(nodePos);
  nodeData->enableMessages(nodeCall());
  if (nodeData->messages()) nodeData->messages()->setLog([](const char* m) { Serial.printf("[msg] %s\n", m); });       // ogni MSG/ACK sentito dal nodo (26/12/2026: prova via nodo)                    // messaggi di testo: il nodo ripete quelli «via nodo» (25/12/2026, docs/messaggi-testo-v3.md §13): a riposo a R10 e in voce a R5
  v3::node::NetLink* netLink = &benchNet;                                // senza reflector configurato (REFLETTORE ...) la rete e' quella simulata dal banco
  if (reflHost[0] && reflPort && reflNodeId && strlen(reflKey) == 32) {
    v3::refl::ReflClient::Config rc; rc.nodeId = reflNodeId; rc.reflectorId = 1000;
    for (int i = 0; i < 16; i++) { char b[3] = {reflKey[2 * i], reflKey[2 * i + 1], 0}; rc.key[i] = static_cast<uint8_t>(strtoul(b, nullptr, 16)); }
    wifiUdp.config(reflHost, reflPort);
    nodeNet = new v3::node::NodeNet(nodeCall(), rc, esp_random(), espRng, &wifiUdp, &sdFs, &sdEnv);
    nodeNet->setLog([](const char* m) { Serial.printf("[rete] %s\n", m); });
    if (nodeData) nodeNet->setMessages(nodeData->messages());          // via nodo verso un destinatario che questo nodo non sente: al reflector (25/12/2026)
    nodeNet->setNodiStore(&sdNodi);                          // la lista dei nodi dal reflector: RAM e, con la SD, /nodi/lista.txt
    netLink = nodeNet;
    Serial.printf("[nodo] reflector %s:%u, id nodo %u: la rete e' VERA\n", reflHost, static_cast<unsigned>(reflPort), static_cast<unsigned>(reflNodeId));
  } else Serial.println("[nodo] nessun reflector configurato (REFLETTORE <host> <porta> <idnodo> <chiave>): la rete e' simulata dal banco (RETE ON|OFF)");
  nodeRadio = new v3::node::NodeRadio(nodeCall(), &boardMode, &boardV2Tx, nodeData, &sdFs, &sdEnv, netLink);
  nodeRadio->onEvent = noteEvent;
  if (repMode) {
    repStation = new v3::vs::Repeater();
    repStation->begin(nodeCall(), nodePos, &repPort, static_cast<long>(radio.frequencyKhz() * 1000.0 + 0.5));
    repStation->setIdMinutes(prefs.getUChar("idint", 10));
    repStation->setRelay(isoMode);
    repStation->setIdentify(nodeHasPos);
    repStation->setTimeSource(&nodeTime, prefs.getUChar("tbint", 10) * 60.0);
    repStation->setTime10(prefs.getBool("tb10", true)); repStation->setTime10Skip(prefs.getUChar("tb10n", 3));                                  // il BEACON con l'ora anche a R10 (flag: ORA R10 ON|OFF, pagine di configurazione)         // minuti fra due BEACON con l'ora (di base 10; 0 = spento): ORA <minuti>
    nodeRadio->setRepeater(repStation);
    if (nodeNet) nodeNet->setRepeater(repStation);                     // ponte della voce col reflector (CAP_VOICE)
    nodeRadio->setRepeaterPosition(nodePos);
    Serial.printf("[nodo] voce standard V3 attiva (%s, %.3f MHz, R5): ascolto sempre, rete %s, ripetitore isofrequenza %s; nessun Codec2 e nessun audio in RAM\n", nodeCall(), radio.frequencyKhz() / 1000.0, nodeNet ? "collegata" : "non collegata", isoMode ? "ACCESO" : "spento");
  }
  shell = new v3::node::Shell(nodeCall(), nodeRadio);
  shell->setColdCall(true);                                               // chiama la destinataria da solo: avviso a R5 e, se non risponde, a R10 (13/12/2026)
  nodeRadio->bind(shell);
  if (nodeNet) { nodeNet->bind(shell); pushNodeInfo(); }
  if (repMode && prefs.getBool("riposo", true)) {                          // nodo a due stati (docs/hello-r10-nodo-v3.md §17): a riposo a R10, la sveglia HELLO R10 «voce» lo porta a R5 per la tenuta (40 s, TENUTA <s>)
    nodeRadio->enableRest();
    nodeRadio->rest()->setHoldS(prefs.getUChar("tenuta", 40));
    nodeRadio->onRestLog = [](const char* l) { Serial.println(l); };
    Serial.printf("[nodo] A RIPOSO a R10; la voce lo sveglia con un HELLO R10 (tenuta %.0f s). RIPOSO OFF = come prima, sempre in voce a R5\n", nodeRadio->rest()->holdS());
  } else boardMode.toVoice();                                             // il nodo sta in voce: ascolta i testi V2
  Serial.printf("[nodo] guscio pronto: %s, radio in modo VOCE\n", nodeCall());
  return shell;
}
static double nowS() { return millis() / 1000.0; }
static void nodeStatus() {
  v3::node::Shell* sh = ensureShell();
  static const char* const acts[] = {"libero", "richiesta alla destinataria", "trasmissione alla destinataria", "inoltro", "avviso CQ", "CQ"};
  static const char* const sts[] = {"-", "in attesa", "inoltrato", "consegnato", "CQ da fare"};
  Serial.printf("[nodo] %s, attivita': %s, risponditore: fase %d, oggetti in archivio %d, rete %s\n", nodeCall(), acts[static_cast<int>(sh->act())], static_cast<int>(sh->responder().phase()), sh->store().count(), (nodeNet ? nodeNet->online() : benchNet.netUp) ? "su" : "giu'");
  for (int i = 0; i < v3::nodestore::Store::kN; i++) {
    const v3::nodestore::Entry& e = sh->store().entry(i);
    if (e.st == v3::nodestore::St::Free) continue;
    Serial.printf("  #%d id %u da %s per %s, %u byte, %s%s, tentativi %d\n", i, static_cast<unsigned>(e.id), e.from, e.fin, static_cast<unsigned>(e.size), sts[static_cast<int>(e.st)], e.inbound ? " (dalla rete)" : "", e.attempts);
  }
}
static bool nodeCommand(char* line) {
  for (size_t n = strlen(line); n && (line[n - 1] == ' ' || line[n - 1] == '\t'); ) line[--n] = 0;      // spazi in fondo alla riga (alcuni monitor li aggiungono)
  if (!strcasecmp(line, "CFG")) {                                        // una riga leggibile da una macchina (come il mobile): la pagina di configurazione la chiede al collegamento e dopo ogni comando
    const String loc = prefs.getString("loc", ""), ws = prefs.getString("wssid", "");
    Serial.printf("CFG ruolo=nodo freq=%.3f power=%d pmin=%d pmax=%d call=%s loc=%s wssid=%s wifi=%d rhost=%s rport=%u rid=%u rkey=%s rep=%d ora10=%d ora10n=%u riposo=%d tenuta=%u tbint=%u skey=%s nssid=%u idint=%u rete=%d v3=%d riavvio=%d web=%d ip=%s chip=%s fw=%s\n", radio.frequencyKhz() / 1000.0, radio.basePowerDbm(), radio.boostState().minDbm(), v3::boost::kNormalDbm, call[0] ? call : "-", loc.length() ? loc.c_str() : "-", ws.length() ? ws.c_str() : "-",
                  WiFi.status() == WL_CONNECTED ? 1 : 0, reflHost[0] ? reflHost : "-", static_cast<unsigned>(reflPort), static_cast<unsigned>(reflNodeId), strlen(reflKey) == 32 ? "impostata" : "-", repMode ? 1 : 0, prefs.getBool("tb10", true) ? 1 : 0, static_cast<unsigned>(prefs.getUChar("tb10n", 3)), prefs.getBool("riposo", true) ? 1 : 0, static_cast<unsigned>(prefs.getUChar("tenuta", 40)), static_cast<unsigned>(prefs.getUChar("tbint", 10)), prefs.getString("skey", "").length() == 32 ? "impostata" : "-",
                  static_cast<unsigned>(prefs.getUChar("nssid", 11)), static_cast<unsigned>(prefs.getUChar("idint", 10)), nodeNet && nodeNet->client().linkUp(millis()) ? 1 : 0, nodeNet && nodeNet->client().reflectorIsV3() ? 1 : 0, restartWanted ? 1 : 0, webServer ? 1 : 0, WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-", VL3_CHIP, LCR_VERSION);
    return true;
  }
  if (!strcasecmp(line, "CFG SEGRETI")) {                                // per il salvataggio delle impostazioni su file (pagina di configurazione): password del Wi-Fi e chiave del reflector
    Serial.printf("CFG SEGRETI wpass=%s rkey=%s skey=%s webpass=%s\n", prefs.getString("wpass", "").length() ? prefs.getString("wpass", "").c_str() : "-", strlen(reflKey) == 32 ? reflKey : "-", prefs.getString("skey", "").length() == 32 ? prefs.getString("skey", "").c_str() : "-", webPass[0] ? webPass : "-");
    return true;
  }
  if (const v3::FreqParse fp = v3::parseFreq(line, kBoardSx1262); fp.cmd != v3::FreqCmd::NotFreq) {                // FREQ [MHz]: la frequenza di lavoro (solo il campo del chip si controlla); si applica al riavvio
    if (fp.cmd == v3::FreqCmd::Show) Serial.printf("frequenza %.3f MHz (campo del chip %s)\n", radio.frequencyKhz() / 1000.0, kBoardSx1262 ? "150-960 MHz" : "137-175 e 410-525 MHz");
    else if (fp.cmd == v3::FreqCmd::Invalid) Serial.printf("ERR FREQ %s\n", fp.why);
    else { prefs.putUInt("khz", static_cast<uint32_t>(fp.khz + 0.5)); Serial.printf("OK frequenza %.3f MHz (salvata): riavvio per applicarla\n", fp.khz / 1000.0); restartSoon(); }
    return true;
  }
  if (!strncasecmp(line, "POWER", 5)) {                                // POWER [dBm]: la potenza normale (da pmin a +17 dBm); si applica subito e si salva
    const char* a = line + 5; while (*a == ' ') a++;
    if (!*a) { Serial.printf("potenza %d dBm (da %d a %d)\n", radio.basePowerDbm(), radio.boostState().minDbm(), v3::boost::kNormalDbm); return true; }
    const int v = atoi(a);
    if (!radio.setBasePowerDbm(v)) Serial.printf("ERR POWER da %d a %d dBm\n", radio.boostState().minDbm(), v3::boost::kNormalDbm);
    else { prefs.putInt("pwr", v); Serial.printf("OK potenza normale %d dBm (salvata)\n", v); }
    return true;
  }
  if (!strncasecmp(line, "AUTORIAVVIO", 11)) { autoRestart = strcasecmp(line + 11, " OFF") != 0; Serial.printf("OK riavvio automatico %s\n", autoRestart ? "acceso" : "spento fino al prossimo RIAVVIA"); return true; }
  if (!strcasecmp(line, "RIAVVIA")) { Serial.println("riavvio..."); restartNow(); return true; }
  if (!strncasecmp(line, "REFLETTORE", 10)) {                            // REFLETTORE <host> <porta> <idnodo> <chiave 32 cifre esadecimali>: il collegamento al reflector V3 (stesso file dei client della v2); poi riavviare
    char h[48] = "", k[40] = ""; unsigned pt = 0, id = 0;
    if (line[10] == 0 || !strcasecmp(line + 10, " STATO")) {                // REFLETTORE [STATO]: la configurazione e lo stato del collegamento
      Serial.printf("reflettore: %s", reflHost[0] ? reflHost : "(non configurato)");
      if (reflHost[0]) Serial.printf(":%u, id nodo %u, Wi-Fi %s", static_cast<unsigned>(reflPort), static_cast<unsigned>(reflNodeId), WiFi.status() == WL_CONNECTED ? "collegato" : "NON collegato");
      if (nodeNet) {
        const v3::refl::ReflClient& c = nodeNet->client();
        Serial.printf(" | collegamento %s, reflector %s (capacita' %u), datagrammi mandati %u, ricevuti %u, firme errate %u, ripetuti %u, scartati in uscita %u", c.linkUp(millis()) ? "ATTIVO" : "giu'", c.reflectorIsV3() ? "V3" : "non dichiarato (v2 o ancora nessun keepalive)", static_cast<unsigned>(c.reflectorCaps()),
                      static_cast<unsigned>(c.stats().sent), static_cast<unsigned>(c.stats().received), static_cast<unsigned>(c.stats().badSignature), static_cast<unsigned>(c.stats().replays), static_cast<unsigned>(c.dropped()));
      } else if (reflHost[0]) Serial.print(" | il guscio non e' partito (serve CALL)");
      Serial.println();
      return true;
    }
    if (sscanf(line + 10, "%47s %u %u %39s", h, &pt, &id, k) != 4 || pt == 0 || pt > 65535 || id == 0 || strlen(k) != 32) { Serial.println("ERR REFLETTORE <host> <porta> <idnodo> <chiave di 32 cifre esadecimali>"); return true; }
    prefs.putString("rhost", h); prefs.putUInt("rport", pt); prefs.putUInt("rnid", id); prefs.putString("rkey", k);
    Serial.println("OK reflector salvato: riavvio per attivarlo (il Wi-Fi si imposta con WIFI <ssid> <password>, una volta sola)");
    restartSoon();
    return true;
  }
  if (!strncasecmp(line, "LOC ", 4)) {                                    // la posizione del nodo (regola fissa del progetto: va in ogni OFFER): locatore a 6 caratteri (JN53ab) OPPURE latitudine e longitudine in gradi decimali (LOC 43.7693 11.2559)
    v3::postext::Result pr; const char* pe = nullptr;
    if (v3::postext::parse(line + 4, &pr, &pe)) {
      applyNodePos(pr.canon); prefs.putString("loc", pr.canon);
      if (nodeData) nodeData->setPosition(nodePos);
      pushNodeInfo();
      Serial.printf("OK posizione del nodo %s (%s, salvata)\n", pr.canon, pr.kind == v3::postext::Kind::Gps ? "coordinate" : "locatore");
    } else Serial.printf("ERR LOC: %s Esempi: LOC JN53kt  oppure  LOC 43.7693 11.2559\n", pe ? pe : "posizione non valida");
    return true;
  }
  if (!strncasecmp(line, "OTA ", 4) || !strcasecmp(line, "OTA")) {            // OTA: lo stato dell'aggiornamento del firmware; OTA ANNULLA svuota l'appoggio (docs/ota-nodo-v3.md)
    const char* a = line + (line[3] ? 4 : 3); while (*a == ' ') a++;
    if (!strcasecmp(a, "ANNULLA")) { if (otaMgr.applying) Serial.println("ERR installazione in corso"); else { if (otaMgr.stage) otaMgr.stage->reset(); prefs.remove("otameta"); Serial.println("OK appoggio dell'aggiornamento svuotato"); } return true; }
    Serial.printf("OTA: versione in funzione %u (%s), chiave del sysop %s, SD %s, area %s; prova: %s (avvii %u di %u, nuova %u, cattiva %u)\n", static_cast<unsigned>(v3::otaesp::kFwBuild), LCR_VERSION, otaMgr.haveKey ? "impostata" : "NON impostata",
                  sdOk ? "si'" : "no", otaMgr.areaReady(sdOk, otaFileBytes()) ? "pronta" : "NON pronta", otaMgr.rec.state == v3::ota::BootState::Pending ? "IN PROVA" : otaMgr.rec.state == v3::ota::BootState::RolledBack ? "tornato indietro" : "nessuna",
                  static_cast<unsigned>(otaMgr.rec.tries), static_cast<unsigned>(v3::ota::kMaxBootTries), static_cast<unsigned>(otaMgr.rec.newVersion), static_cast<unsigned>(otaMgr.rec.badVersion));
    if (otaMgr.stage) Serial.printf("OTA appoggio: %u pezzi su %u%s%s\n", otaMgr.stage->received(), otaMgr.stage->granules(), otaMgr.stage->stagedValid() ? ", immagine VALIDA versione " : "", otaMgr.stage->stagedValid() ? String(otaMgr.stage->stagedVersion()).c_str() : "");
    else Serial.println("OTA appoggio: vuoto");
    if (otaMgr.msg[0]) Serial.printf("OTA ultimo esito: %s\n", otaMgr.msg);
    return true;
  }
  if (!strncasecmp(line, "SYSOPKEY", 8)) {                              // SYSOPKEY <32 cifre esadecimali>: la chiave del sysop del nodo (firma comandi e firmware dell'aggiornamento OTA); salvata, non si rilegge mai
    const char* a = line + 8; while (*a == ' ') a++;
    if (!*a) { Serial.printf("chiave del sysop: %s\n", prefs.getString("skey", "").length() == 32 ? "impostata" : "NON impostata (senza, il nodo non accetta nessun aggiornamento OTA)"); return true; }
    if (strlen(a) != 32) { Serial.println("ERR SYSOPKEY <32 cifre esadecimali>"); return true; }
    for (const char* c = a; *c; c++) if (!isxdigit(static_cast<unsigned char>(*c))) { Serial.println("ERR SYSOPKEY <32 cifre esadecimali>"); return true; }
    String k = a; k.toLowerCase(); prefs.putString("skey", k); Serial.println("OK chiave del sysop salvata (non si puo' piu' rileggere dal nodo)");
    return true;
  }
  if (!strncasecmp(line, "RIPETITORE", 10)) {                            // RIPETITORE ON | OFF | STATO: il nodo ripete la voce standard V3 (serve CALL e LOC; si attiva al riavvio)
    const char* a = line + 10; while (*a == ' ') a++;
    if (!*a || !strcasecmp(a, "STATO")) {
      Serial.printf("[voce V3] %s | ripetitore isofrequenza %s", repMode ? "in ascolto" : "ferma (manca il nominativo)", isoMode ? "acceso" : "spento");
      if (repStation) {
        char names[4][10]; const int nc = repStation->conflicts(nowS(), names, 4);
        Serial.printf(" | pacchetti ripetuti %u, sentiti %u, doppi %u, persi %u, identificazioni %u, conflitti di frequenza %d", static_cast<unsigned>(repStation->relayedPackets()), static_cast<unsigned>(repStation->rxPackets()), static_cast<unsigned>(repStation->dupPackets()), static_cast<unsigned>(repStation->lostPackets()), static_cast<unsigned>(repStation->identifications()), nc);
        for (int i = 0; i < nc; i++) Serial.printf(" %s", names[i]);
        Serial.printf(" | letture spurie scartate %u, da Internet arrivati %u, trasmessi %u, scartati %u (ultimo motivo %d: 1 si ascolta un turno in aria, 2 pacchetto in coda, 3 canale occupato), mandati in rete %u", static_cast<unsigned>(radio.spuriousRx()), static_cast<unsigned>(repStation->netReceived()), static_cast<unsigned>(repStation->downSent()), static_cast<unsigned>(repStation->downDropped()), repStation->dropWhy(), static_cast<unsigned>(repStation->uplinked()));
      }
      Serial.println();
      return true;
    }
    const bool on = !strcasecmp(a, "ON");
    if (!on && strcasecmp(a, "OFF")) { Serial.println("ERR RIPETITORE ON | OFF | STATO"); return true; }
    if (on && (!call[0] || !nodeHasPos)) { Serial.println("ERR il ripetitore isofrequenza trasmette nominativo e posizione (sempre): imposta prima CALL <nominativo> e LOC <locatore o coordinate>"); return true; }
    prefs.putBool("rep", on);
    Serial.printf("OK ripetitore isofrequenza %s (salvato): riavvio per applicarlo; la voce V3 resta sempre in ascolto\n", on ? "ACCESO" : "SPENTO");
    restartSoon();
    return true;
  }
  if (!strncasecmp(line, "IDINT", 5)) {                                 // IDINT [1-10]: ogni quanti minuti di attivita' il ripetitore si identifica (di base 10); si applica al riavvio
    const char* a = line + 5; while (*a == ' ') a++;
    if (!*a) { Serial.printf("identificazione ogni %u minuti (IDINT 1-10)\n", static_cast<unsigned>(prefs.getUChar("idint", 10))); return true; }
    const int v = atoi(a);
    if (v < 1 || v > 10) { Serial.println("ERR IDINT <minuti da 1 a 10>"); return true; }
    prefs.putUChar("idint", static_cast<uint8_t>(v)); Serial.printf("OK identificazione ogni %d minuti (salvato): riavvio per applicarla\n", v); restartSoon();
    return true;
  }
  if (!strncasecmp(line, "NODOTESTO", 9)) {                             // NODOTESTO [testo]: il testo del nodo su APRS (fino a 40 caratteri; vuoto = quello di base)
    const char* a = line + 9; while (*a == ' ') a++;
    size_t n = strlen(a);
    bool ok = n <= 40; for (size_t i = 0; i < n; i++) if (static_cast<unsigned char>(a[i]) < 0x20 || static_cast<unsigned char>(a[i]) > 0x7E) ok = false;
    if (!ok) { Serial.println("ERR NODOTESTO: al massimo 40 caratteri, ASCII stampabile"); return true; }
    prefs.putString("ntext", a); pushNodeInfo(); Serial.printf("OK testo del nodo: \"%s\" (salvato)\n", nodeText());
    return true;
  }
  if (!strcasecmp(line, "CFG TESTO")) { Serial.printf("CFG TESTO %s\n", prefs.getString("ntext", "").c_str()); return true; }
  if (!strncasecmp(line, "NODOSSID", 8)) {                              // NODOSSID <1-15>: l'SSID APRS con cui il reflector pubblica il nodo (di base 11); si applica al riavvio della presentazione
    const int v = atoi(line + 8);
    if (v < 1 || v > 15) { Serial.println("ERR NODOSSID <1-15>"); return true; }
    prefs.putUChar("nssid", static_cast<uint8_t>(v)); pushNodeInfo();
    Serial.printf("OK SSID APRS del nodo %d (salvato)\n", v);
    return true;
  }
  if (!strncasecmp(line, "VOCETEST", 8)) {                              // VOCETEST [pacchetti]: manda al reflector un turno di voce finto (silenzio, nominativo e posizione del nodo), senza radio: prova il solo percorso nodo -> reflector -> altri nodi/v2
    unsigned pk = 8; if (line[8]) sscanf(line + 8, "%u", &pk); if (pk < 1) pk = 1; if (pk > 40) pk = 40;
    if (!nodeNet || !repStation || !nodeNet->client().linkUp(millis())) { Serial.println("ERR VOCETEST: serve il reflector collegato (REFLETTORE STATO) e il ripetitore acceso"); return true; }
    v3::vd::StartInfo si; snprintf(si.call, sizeof(si.call), "%.8s", call); memcpy(si.pos, nodePos, 7);
    uint8_t audio[192] = {0}, f[v3::vd::kMaxFrame];
    for (unsigned i = 0; i < pk; i++) {
      const size_t n = v3::vs::enc(f, sizeof(f), static_cast<uint8_t>(i), audio, sizeof(audio), &si, i + 1 == pk, false);
      if (n) nodeNet->voiceUp(f, n);
      const uint32_t t0 = millis();
      while (millis() - t0 < 480) { nodeNet->service(nowS()); delay(5); }      // un pacchetto ogni 0,48 s come la voce vera
    }
    Serial.printf("[ripetitore] VOCETEST: mandati %u pacchetti di voce finta al reflector (sul reflector deve comparire «parla (voce V3)» e «fine trasmissione»)\n", pk);
    return true;
  }
  if (!strncasecmp(line, "NODOVISTO ", 10)) {                            // NODOVISTO <nominativo/N> <kHz>: prova del controllo dei conflitti (finche' il frame NODO non arriva dalla radio)
    char c[11] = ""; unsigned long khz = 0;
    if (!repStation || sscanf(line + 10, "%10s %lu", c, &khz) != 2 || !khz) { Serial.println("ERR NODOVISTO <nominativo/N> <kHz> (con il ripetitore acceso)"); return true; }
    for (char* q = c; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q)));
    repStation->nodeSeen(c, static_cast<long>(khz) * 1000, nowS());
    Serial.printf("[ripetitore] nodo %s su %lu kHz annotato (conflitti: %d)\n", c, khz, repStation->conflicts(nowS()));
    return true;
  }
  if (!strncasecmp(line, "RIPOSO", 6)) {                                // RIPOSO ON|OFF: il nodo a due stati (riposo a R10, voce a R5 su sveglia); si salva e si applica al riavvio
    const char* a = line + 6; while (*a == ' ') a++;
    if (!*a) { Serial.printf("RIPOSO: %s (applicato %s); tenuta %u s\n", prefs.getBool("riposo", true) ? "ON" : "OFF", nodeRadio && nodeRadio->rest() ? "si'" : "no", static_cast<unsigned>(prefs.getUChar("tenuta", 40))); return true; }
    if (!strcasecmp(a, "ON") || !strcasecmp(a, "OFF")) { prefs.putBool("riposo", !strcasecmp(a, "ON")); Serial.printf("OK RIPOSO %s: vale dal riavvio\n", a); return true; }
    Serial.println("ERR RIPOSO ON|OFF"); return true;
  }
  if (!strncasecmp(line, "TENUTA", 6)) {                                // TENUTA <10-120>: quanti secondi resta sveglio dopo l'ultimo pacchetto di voce
    const char* a = line + 6; while (*a == ' ') a++;
    if (!*a) { Serial.printf("TENUTA: %u s\n", static_cast<unsigned>(prefs.getUChar("tenuta", 40))); return true; }
    const int v = atoi(a);
    if (v < 10 || v > 120) { Serial.println("ERR TENUTA 10-120 (secondi)"); return true; }
    prefs.putUChar("tenuta", static_cast<uint8_t>(v)); if (nodeRadio && nodeRadio->rest()) nodeRadio->rest()->setHoldS(v);
    Serial.printf("OK TENUTA %d s\n", v); return true;
  }
  if (!strncasecmp(line, "ORA R10", 7)) {                               // ORA R10 ON | OFF: il BEACON con l'ora anche a R10 (per le mobili in voce diretta a riposo); salvato
    const char* a = line + 7; while (*a == ' ') a++;
    if (!*a) { Serial.printf("BEACON con l'ora a R10: %s; regola automatica: si salta con almeno %u turni di voce nel periodo (0 = mai); saltati finora %u\n", prefs.getBool("tb10", true) ? "ACCESO" : "SPENTO", static_cast<unsigned>(prefs.getUChar("tb10n", 3)), repStation ? static_cast<unsigned>(repStation->timeBeacons10Skipped()) : 0u); return true; }
    if (!strncasecmp(a, "SALTA", 5)) {                                // ORA R10 SALTA <turni>: la regola automatica (0 = non saltare mai, 1-50)
      const char* n = a + 5; while (*n == ' ') n++;
      const int v = atoi(n);
      if (!*n || v < 0 || v > 50) { Serial.println("ERR ORA R10 SALTA <turni 0-50>: si salta il beacon a R10 se nel periodo ci sono almeno questi turni di voce (0 = non saltare mai)"); return true; }
      prefs.putUChar("tb10n", static_cast<uint8_t>(v)); if (repStation) repStation->setTime10Skip(static_cast<unsigned>(v));
      if (v) Serial.printf("OK beacon a R10 saltato con almeno %d turni di voce nel periodo (salvato)\n", v); else Serial.println("OK la regola automatica e' spenta: il beacon a R10 non si salta mai (salvato)");
      return true;
    }
    const bool on = !strcasecmp(a, "ON");
    if (!on && strcasecmp(a, "OFF")) { Serial.println("ERR ORA R10 ON | OFF"); return true; }
    prefs.putBool("tb10", on); if (repStation) repStation->setTime10(on);
    Serial.printf("OK BEACON con l'ora a R10 %s (salvato)\n", on ? "ACCESO" : "SPENTO");
    return true;
  }
  if (!strncasecmp(line, "ORA ", 4)) {                                  // ORA <minuti>: ogni quanti minuti il nodo manda il BEACON con l'ora (0 = mai, 1-120); si salva
    const int m = atoi(line + 4);
    if (m < 0 || m > 120 || !line[4]) { Serial.println("ERR ORA <minuti 0-120>: ogni quanti minuti il BEACON con l'ora (0 = spento)"); return true; }
    prefs.putUChar("tbint", static_cast<uint8_t>(m));
    if (repStation) repStation->setTimeEvery(m * 60.0);
    if (m) Serial.printf("OK BEACON con l'ora ogni %d minuti\n", m); else Serial.println("OK BEACON con l'ora spento");
    return true;
  }
  if (!strcasecmp(line, "ORA")) {                                       // ORA: la sorgente dell'ora UTC del nodo, l'incertezza e i BEACON con l'ora mandati
    const uint32_t nm = millis();
    if (!utcClock.valid()) Serial.printf("ora UTC: nessuna (%s); BEACON con l'ora mandati %u\n", WiFi.status() == WL_CONNECTED ? "NTP non ancora sincronizzato" : "serve il Wi-Fi per NTP", repStation ? static_cast<unsigned>(repStation->timeBeacons()) : 0u);
    else Serial.printf("ora UTC %llu ms Unix, sorgente NTP, incertezza %u ms, aggiornata %u s fa; BEACON con l'ora mandati a R5 %u e a R10 %u (R10 %s, saltati %u, turni nel periodo %u; uno di ciascuno ogni %.0f minuti)\n", static_cast<unsigned long long>(utcClock.utcMs(nm)), static_cast<unsigned>(utcClock.sigmaMs(nm)), static_cast<unsigned>(utcClock.ageMs(nm) / 1000), repStation ? static_cast<unsigned>(repStation->timeBeacons()) : 0u, repStation ? static_cast<unsigned>(repStation->timeBeacons10()) : 0u, prefs.getBool("tb10", true) ? "acceso" : "spento", repStation ? static_cast<unsigned>(repStation->timeBeacons10Skipped()) : 0u, repStation ? repStation->recentTurns(nowS()) : 0u, repStation ? repStation->timeEvery() / 60.0 : 0.0);
    return true;
  }
  if (!strcasecmp(line, "PROVA")) { runSelfTestCmd(); stage("dopo l'autotest"); return true; }
  if (!strncasecmp(line, "DISPLAY ", 8)) { const bool on = line[8] != '0'; oledGate.enable(on); oled.enable(on); Serial.printf("display %s\n", on ? "acceso" : "spento"); return true; }
  static const char* const kCmds[] = {"TESTO ", "SENTITO ", "RETE ", "ESITO ", "AVVISO ", "OGGETTO ", "NODO", "IDENTIFICA"};       // i comandi di questo gruppo: gli altri non passano da qui (IDENTIFICA mancava: la pagina riceveva l'elenco dei comandi)
  bool ours = false;
  for (const char* c : kCmds) if (!strncasecmp(line, c, strlen(c))) ours = true;
  if (!ours) return false;
  Serial.printf("[nodo] > %s\n", line);                                  // l'eco di ogni comando del banco: si vede sempre che cosa e' arrivato (un monitor che unisce due righe in una si nota subito)
  if (!call[0]) { Serial.println("ERR imposta prima il nominativo (pagina Installa e configura, o CALL <nominativo>)"); return true; }
  v3::node::Shell* sh = ensureShell();
  if (!strncasecmp(line, "TESTO ", 6)) { sh->onText(line + 6, nowS()); return true; }
  if (!strncasecmp(line, "SENTITO ", 8)) { char c[13]; snprintf(c, sizeof(c), "%.12s", line + 8); for (char* q = c; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q))); sh->onHeard(c, nowS()); Serial.printf("[nodo] sentito %s\n", c); return true; }
  if (!strncasecmp(line, "RETE ", 5)) {
    const bool isOn = !strcasecmp(line + 5, "ON"), isOff = !strcasecmp(line + 5, "OFF");
    if (!isOn && !isOff) { Serial.println("ERR RETE ON|OFF: un comando per riga (se hai incollato piu' righe, il monitor le ha unite: scrivile una alla volta)"); return true; }
    if (nodeNet) { Serial.println("[nodo] la rete e' vera (reflector configurato): RETE non cambia nulla"); return true; }
    const bool on = isOn; benchNet.netUp = on; if (on) sh->onNetBack(nowS()); Serial.printf("[nodo] rete %s\n", on ? "su" : "giu'"); return true; }
  if (!strncasecmp(line, "ESITO ", 6)) { const auto r = !strncasecmp(line + 6, "OK", 2) ? v3::node::Res::Ok : v3::node::Res::Fail; if (benchNet.fwdRes == v3::node::Res::Pending) benchNet.fwdRes = r; return true; }      // l'esito dell'inoltro al reflector (il client non c'e' ancora)
  if (!strncasecmp(line, "AVVISO ", 7)) { char a[13] = "", b[13] = ""; if (sscanf(line + 7, "%12s %12s", a, b) == 2) sh->onDeliveredNotice(a, b, nowS()); return true; }
  if (!strncasecmp(line, "OGGETTO ", 8)) {
    char from[13] = "", fin[13] = ""; unsigned bytes = 0; char rete[8] = "", rad[8] = "";
    if (sscanf(line + 8, "%12s %12s %u %7s %7s", from, fin, &bytes, rete, rad) < 3 || bytes == 0 || bytes > 65536) { Serial.println("ERR OGGETTO <da> <a> <byte> [rete] [radio]"); return true; }
    for (char* q = from; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q)));
    for (char* q = fin; *q; q++) *q = static_cast<char>(toupper(static_cast<unsigned char>(*q)));
    const uint16_t id = nextObjId++;
    if (sdOk) { char f[32]; snprintf(f, sizeof(f), "%s/%u.bin", v3::sdl::kObjectsDir, static_cast<unsigned>(id)); File fl = SD.open(f, FILE_WRITE); if (fl) { uint8_t b[256]; for (size_t i = 0; i < sizeof(b); i++) b[i] = static_cast<uint8_t>(i); for (unsigned w = 0; w < bytes; w += sizeof(b)) fl.write(b, bytes - w < sizeof(b) ? bytes - w : sizeof(b)); fl.close(); } }
    const bool ok = sh->onObjectReceived(from, fin, bytes, 2, id, nowS(), !strncasecmp(rete, "rete", 4) || !strncasecmp(rad, "rete", 4), !strncasecmp(rete, "radio", 5) || !strncasecmp(rad, "radio", 5));
    Serial.printf("[nodo] oggetto %u da %s per %s, %u byte: %s\n", static_cast<unsigned>(id), from, fin, bytes, ok ? "in archivio" : "non tenuto");
    return true;
  }
  if (!strcasecmp(line, "NODO")) { nodeStatus(); return true; }
  if (!strcasecmp(line, "IDENTIFICA")) { bool ok; const char* t = identifyNow(&ok); Serial.printf("%s %s\n", ok ? "OK" : "ERR", t); return true; }       // IDENTIFICA: il nodo trasmette adesso il suo identificativo (nominativo/N e frame NODO)
  return false;
}

static void measureAll() {
  stage("adesso");
  {
    // L'OTA a doppia partizione c'e' solo se lo slot SUCCESSIVO e' un'altra partizione di quella in uso (con huge_app.csv c'e' un solo slot: il «successivo» e' lo stesso e la vecchia misura dava un falso BASTA).
    const esp_partition_t* run = esp_ota_get_running_partition();
    const esp_partition_t* nxt = esp_ota_get_next_update_partition(nullptr);
    const bool two = run && nxt && nxt->address != run->address;
    const unsigned prog = static_cast<unsigned>(ESP.getSketchSize());
    Serial.printf("[misura] programma %u byte; slot in uso %s: %u byte a 0x%X\n", prog, run ? run->label : "?", run ? static_cast<unsigned>(run->size) : 0u, run ? static_cast<unsigned>(run->address) : 0u);
    Serial.printf("[misura] slot per il nuovo programma (OTA): %s: %u byte a 0x%X -> %s\n", nxt ? nxt->label : "?", nxt ? static_cast<unsigned>(nxt->size) : 0u, nxt ? static_cast<unsigned>(nxt->address) : 0u,
                  !two ? "NON c'e' un secondo slot: l'OTA a doppia partizione non e' possibile (serve una tabella con ota_0 e ota_1)" : (nxt->size >= prog ? "BASTA per l'OTA a doppia partizione" : "NON basta: il programma e' piu' grande dello slot"));
  }
  if (!sdOk) { startSd(); stage("dopo la microSD"); }
  // Bluetooth del nodo: NON si accende (26/12/2026). Non c'e' nessun servizio BLE nel nodo (il Sysop via Bluetooth e' nella roadmap, Road8) e NimBLE::init costava ~19 kB di heap
  // inutili: con Wi-Fi, pagina web e reflector il libero scendeva a 10 kB e la pagina di configurazione non si caricava (log dell'autore). startBle() resta per quando servira'.
  if (!wifiOn) { WiFi.mode(WIFI_STA); wifiOn = true; stage("dopo l'avvio del Wi-Fi (STA)"); }
}

static void handleLine(char* line) {
  if (!strcasecmp(line, "MISURA")) measureAll();
  else if (!strcasecmp(line, "SDTEST")) { sdTest(); stage("dopo la prova della microSD"); }
  else if (!strncasecmp(line, "WIFI ", 5)) {
    char ssid[40] = "", pass[70] = "";
    if (sscanf(line + 5, "%39s %69s", ssid, pass) < 1) { Serial.println("ERR WIFI <ssid> <password>"); return; }
    prefs.putString("wssid", ssid); prefs.putString("wpass", pass);           // salvate: al prossimo avvio il nodo si collega da solo
    WiFi.mode(WIFI_STA); wifiOn = true;
    WiFi.begin(ssid, pass);
    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(200);
    if (WiFi.status() == WL_CONNECTED) Serial.printf("[wifi] collegato a %s, IP %s, RSSI %d dBm\n", ssid, WiFi.localIP().toString().c_str(), static_cast<int>(WiFi.RSSI()));
    else Serial.println("[wifi] NON collegato in 15 s");
    stage("dopo il collegamento Wi-Fi");
  } else if (!strncasecmp(line, "CALL ", 5)) {
    char nc[13];
    if (!v3::node::makeNodeCall(line + 5, nc, sizeof(nc))) Serial.println("ERR nominativo non valido: servono 3-6 lettere o cifre (il nodo diventa <nominativo>/N, al massimo 8 caratteri)");
    else {
      snprintf(call, sizeof(call), "%s", nc);
      prefs.putString("call", call);
      if (shell) { delete shell; shell = nullptr; }                   // il guscio riparte con il nuovo nominativo
      Serial.printf("OK nominativo del nodo %s (il /N si aggiunge da solo; salvato): riavvio per far partire la radio e il guscio\n", call);
      restartSoon();
    }
  } else if (!strcasecmp(line, "OTAPREPARA")) { otaPrepare();
  } else if (!strcasecmp(line, "STATO")) {
    Serial.printf("[wifi] %s%s, pagina http://%s/ (o http://vl3-%s.local/)\n", WiFi.status() == WL_CONNECTED ? "collegato, IP " : "NON collegato", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-", call[0] ? call : "nodo");
    Serial.printf("nodo V3 (scheletro) %s, firmware %s, nominativo %s, radio %s, SD %s, %.3f MHz\n", VL3_CHIP, LCR_VERSION, call[0] ? call : "(non impostato)", radioOk ? "ok" : "ERRORE", sdOk ? "ok" : "no", radio.frequencyKhz() / 1000.0);
    if (sdOk) { const uint64_t ota = otaFileBytes(), total = SD.cardSize(), used = SD.usedBytes(); Serial.printf("[sd] area OTA %s (%llu di %llu byte), spazio per l'archivio degli oggetti %llu MB\n", ota >= v3::sdl::kOtaReserveBytes ? "PRONTA" : "da creare (OTAPREPARA)", ota, v3::sdl::kOtaReserveBytes, v3::sdl::archiveFree(total, used, ota) / (1024ULL * 1024ULL)); }
    stage("adesso");
  } else if (nodeCommand(line)) {
  } else if (line[0]) Serial.println("comandi: IDENTIFICA | ORA | OTA | SYSOPKEY <chiave> | REFLETTORE <host> <porta> <idnodo> <chiave> | LOC <locatore> | DISPLAY 0|1 | MISURA | SDTEST | OTAPREPARA | WIFI <ssid> <password> | CALL <nominativo> | STATO | PROVA | NODO | TESTO <testo V2> | SENTITO <nominativo> | OGGETTO <da> <a> <byte> [rete] [radio] | RETE ON|OFF | ESITO OK|FAIL | AVVISO <da> <a>");
}

// OLED: si costruisce la schermata a ogni giro (costa microsecondi) e la si disegna solo se la regola (node_display.h) lo permette: una volta sola all'ingresso in una fase critica, poi niente fino a 0,6 s dopo l'ultimo frame.
static void updateOled() {
  if (!oled.present()) return;
  static uint32_t lastCheck = 0, lastSdMs = 0, sdMb = 0;
  static bool sdMbOk = false;
  const uint32_t ms = millis();
  if (ms - lastCheck < 100) return;
  lastCheck = ms;
  if (repStation) {                                                    // identificativo: dice quando e' uscito, e se aspetta perche'
    static uint32_t lastIds = 0, waitSince = 0, lastWaitMsg = 0;
    const uint32_t ids = repStation->identifications();
    if (ids != lastIds) { lastIds = ids; waitSince = 0; Serial.printf("[nodo] identificativo TRASMESSO (%u): TESTO con il nominativo, poi il frame NODO con la frequenza | trasmissioni partite senza errori, durata massima %u ms\n", static_cast<unsigned>(ids), static_cast<unsigned>(radio.txMaxMs())); }
    if (repStation->identifyPending()) {
      if (!waitSince) waitSince = ms;
      if (ms - waitSince >= 3000 && ms - lastWaitMsg >= 5000) {
        lastWaitMsg = ms;
        const int w = repStation->identifyWhy();
        Serial.printf("[nodo] identificativo IN ATTESA da %u s: %s | radio in modo %s\n", static_cast<unsigned>((ms - waitSince) / 1000), w == 1 ? "manca il locatore" : w == 2 ? "c'e' voce in corso" : w == 3 ? "il canale risulta OCCUPATO (rilevatore di preambolo): disturbo sul canale?" : "nessun ostacolo noto: il ciclo della radio non gira?", (nodeRadio && nodeRadio->inDataMode()) ? "DATI (il ripetitore e' sordo e muto)" : "VOCE");
      }
    } else waitSince = 0;
  }
  if (repStation) {                                                    // traccia del flusso da Internet verso la radio: una riga al massimo ogni secondo, solo se qualcosa e' cambiato
    static uint32_t lRx = 0, lTx = 0, lDr = 0, lUp = 0, lAt = 0;
    const uint32_t rx = repStation->netReceived(), tx = repStation->downSent(), dr = repStation->downDropped(), up = repStation->uplinked();
    if ((rx != lRx || tx != lTx || dr != lDr || up != lUp) && ms - lAt >= 5000) {            // al massimo una riga ogni 5 s: con un flusso lungo era una riga al secondo
      Serial.printf("[voce] da Internet: arrivati %u, trasmessi in radio %u, scartati %u (ultimo motivo %d: 1 turno in aria, 2 coda, 3 canale occupato) | mandati in rete %u (accettati dal collegamento %u) | sentiti in aria %u | ripetuti in aria %u | trasmissioni NON partite %u, con segnale di fine gia' alzato %u, senza fine %u, durata massima %u ms | potenza %d dBm, %.3f MHz\n", static_cast<unsigned>(rx), static_cast<unsigned>(tx), static_cast<unsigned>(dr), repStation->dropWhy(), static_cast<unsigned>(up), static_cast<unsigned>(nodeNet ? nodeNet->uplinkAccepted() : 0), static_cast<unsigned>(repStation->rxPackets()), static_cast<unsigned>(repStation->relayedPackets()), static_cast<unsigned>(radio.txFailures()), static_cast<unsigned>(radio.txStale()), static_cast<unsigned>(radio.txTimeouts()), static_cast<unsigned>(radio.txMaxMs()), radio.basePowerDbm(), radio.frequencyKhz() / 1000.0);
      lRx = rx; lTx = tx; lDr = dr; lUp = up; lAt = ms;
    }
  }
  v3::nodeui::Info in;
  snprintf(in.call, sizeof(in.call), "%s", call);
  in.freqMhz = radio.frequencyKhz() / 1000.0; in.radioOk = radioOk; in.sdOk = sdOk; in.net = nodeNet ? nodeNet->online() : benchNet.netUp;
  if (shell) {
    in.act = shell->act(); in.phase = shell->responder().phase();
    snprintf(in.peer, sizeof(in.peer), "%s", shell->responder().peer());
    snprintf(in.fin, sizeof(in.fin), "%s", shell->currentFin());
    in.objects = shell->store().count();
  }
  in.repState = repMode ? 2 : 0; in.iso = isoMode;
  if (repStation) {
    const double nw = nowS();
    in.radioTurn = repStation->radioTurn(nw); in.netTurn = repStation->netTurn(nw); in.netDropWhy = repStation->dropWhy();
    snprintf(in.rxCall, sizeof(in.rxCall), "%s", repStation->rxCall()); snprintf(in.netCall, sizeof(in.netCall), "%s", repStation->netCall()); snprintf(in.txCall, sizeof(in.txCall), "%s", repStation->txCall(nw));
  }
  const bool crit = v3::nodeui::critical(in);
  if (!crit && sdOk && (!sdMbOk || ms - lastSdMs > 10000)) { sdMb = static_cast<uint32_t>(sdArchiveFree() / (1024ULL * 1024ULL)); sdMbOk = true; lastSdMs = ms; }     // mai I/O sulla SD nelle fasi critiche
  in.sdFreeMb = sdMb;
  if (WiFi.status() == WL_CONNECTED) snprintf(in.ip, sizeof(in.ip), "%s", WiFi.localIP().toString().c_str());      // l'indirizzo della pagina sull'OLED (18/12/2026)
  snprintf(in.lastEvent, sizeof(in.lastEvent), "%s", lastEventText);
  in.lastEventAgoMs = lastEventText[0] ? ms - lastEventMs : (1u << 30);
  v3::disp::Screen sc; v3::nodeui::build(in, &sc);
  if (oledGate.shouldDraw(sc, crit, ms, lastRadioMs)) oled.show(sc, ms, false);
}

static void otaModeRun(bool searchOnly);
static uint32_t otaAvailBuild = 0;           // versione trovata dall'ultima ricerca fatta in modalita' aggiornamento (sopravvive al riavvio)
static void otaTick();
static void wifiWatch();
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\nVoLoRa V3 NODO (scheletro e misure, STUDIO) %s, firmware %s\n", VL3_CHIP, LCR_VERSION);
  stage("avvio");
  Serial.printf("[avvio] causa dell'ultimo riavvio: %s\n", resetReasonText(esp_reset_reason()));
  prefs.begin("vl3nodo", false);
  { const String w = prefs.getString("rbwhy", ""); if (w.length()) { Serial.printf("[avvio] il riavvio precedente era voluto dal nodo: %s\n", w.c_str()); prefs.remove("rbwhy"); } }
  otaMgr.prefs = &prefs; otaMgr.boot(); otaLoadUrl();
  if (otaMgr.rec.state == v3::ota::BootState::Pending) {                                 // firmware in prova: si segna la CAUSA di ogni avvio (la pagina la mostra), per capire perche' non si conferma
    String w = otaMgr.rec.tries <= 1 ? String("") : prefs.getString("otawhy", "");
    if (w.length() < 150) { w += String(otaMgr.rec.tries) + ":" + resetReasonText(esp_reset_reason()) + "; "; prefs.putString("otawhy", w); }
  }
                                    // OTA: se il firmware in prova non si e' mai confermato qui si torna indietro (e il nodo riparte)
  Serial.printf("[ota] versione in funzione %u (numero di compilazione); aggiornamento da indirizzo (solo Wi-Fi), non serve nessuna chiave; chiave del sysop (solo per i comandi via radio) %s\n", static_cast<unsigned>(v3::otaesp::kFwBuild), otaMgr.haveKey ? "impostata" : "non impostata");
  { const String c = prefs.getString("call", ""); if (!v3::node::makeNodeCall(c.c_str(), call, sizeof(call))) call[0] = 0; }      // anche un valore salvato da una versione precedente diventa «<nominativo>/N»
  SPI.begin(pins::kRadioSclk, pins::kRadioMiso, pins::kRadioMosi, pins::kRadioCs);
  Serial.printf("[avvio] pila del ciclo principale: libera ora %u byte (la riserva minima vista; se scende sotto 1500 si rischia il crash)\n", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
  radioOk = radio.begin();
  Serial.println(radioOk ? "radio pronta a R10" : "ERRORE: la radio non parte");
  { const uint32_t k = prefs.getUInt("khz", 0); if (k && !radio.setFrequencyKhz(k)) Serial.printf("frequenza salvata %u kHz non valida: resta %.3f MHz\n", static_cast<unsigned>(k), radio.frequencyKhz() / 1000.0); }     // frequenza e potenza salvate (pagina di configurazione)
  { const int pw = prefs.getInt("pwr", v3::boost::kNormalDbm); if (pw != v3::boost::kNormalDbm && !radio.setBasePowerDbm(pw)) Serial.printf("potenza salvata %d dBm non valida: resta %d\n", pw, radio.basePowerDbm()); }
  stage("dopo la radio");
  if (oled.begin()) { oled.startAsync(); v3::disp::Screen st; v3::disp::buildStartup(call, LCR_VERSION, &st); oled.showNow(st); stage("dopo l'OLED"); }      // l'I2C dell'OLED gira in un task a parte (3 kB): il ciclo principale non lo aspetta
  Serial.printf("nominativo: %s\n", call[0] ? call : "(non impostato: pagina Installa e configura, o CALL <nominativo>; il /N si aggiunge da solo)");
  const uint8_t otaModeFlag = prefs.getUChar("otamode", 0);
  if (otaModeFlag) {                  // aggiornamento autonomo: un solo tentativo (flag subito azzerato), con la memoria libera
    prefs.remove("otamode");
    autoPrepareSd();
    { const String ss = prefs.getString("wssid", ""); if (ss.length()) { WiFi.mode(WIFI_STA); wifiOn = true; WiFi.begin(ss.c_str(), prefs.getString("wpass", "").c_str()); } }
    otaModeRun(otaModeFlag == 2);                          // 1 = scarica e installa, 2 = solo ricerca; non ritorna
  }
  otaAvailBuild = prefs.getUInt("otaavail", 0);
  { const String r = prefs.getString("otares", ""); if (r.length()) { snprintf(otaMgr.msg, sizeof(otaMgr.msg), "%s", r.c_str()); prefs.remove("otares"); } }
  measureAll();
  autoPrepareSd();
  { const String h = prefs.getString("rhost", ""); snprintf(reflHost, sizeof(reflHost), "%s", h.c_str()); reflPort = static_cast<uint16_t>(prefs.getUInt("rport", 0)); reflNodeId = prefs.getUInt("rnid", 0); const String k = prefs.getString("rkey", ""); snprintf(reflKey, sizeof(reflKey), "%s", k.c_str()); }
  { const String ss = prefs.getString("wssid", ""); if (ss.length()) { WiFi.mode(WIFI_STA); wifiOn = true; WiFi.begin(ss.c_str(), prefs.getString("wpass", "").c_str()); Serial.printf("[rete] mi collego al Wi-Fi %s\n", ss.c_str()); } }
  { const String l = prefs.getString("loc", ""); if (l.length()) applyNodePos(l.c_str()); }
  repMode = call[0] != 0;
  isoMode = prefs.getBool("rep", false) && call[0] && nodeHasPos;
  if (!nodeHasPos) Serial.println("[nodo] posizione non impostata: LOC <locatore> oppure LOC <latitudine> <longitudine> (va in ogni offerta di dati)");
  if (call[0]) { ensureShell(); stage("dopo il guscio e la radio in voce"); }
  else Serial.println("[nodo] ATTENZIONE: nominativo non impostato, la radio NON ascolta (il guscio parte solo con il nominativo): scrivi CALL <nominativo>, il nodo si riavvia da solo");
  Serial.println("pronto: scrivi MISURA, SDTEST, WIFI <ssid> <password>, STATO, RIPETITORE ON|OFF|STATO");
  photoTrimDue = true;                                                    // all'avvio si controlla che non ci siano piu' di 10 foto (anche quelle di prima del riavvio)
  esp_task_wdt_init(kLoopWdtS, true);                                   // panico (con la traccia sulla seriale) se un giro del ciclo resta fermo per kLoopWdtS secondi
  esp_task_wdt_add(nullptr);
  Serial.printf("[avvio] watchdog del ciclo: %u s; Wi-Fi senza indirizzo valido per %u s = riavvio\n", static_cast<unsigned>(kLoopWdtS), static_cast<unsigned>(kWifiDeadS));
}

// Gli eventi della radio e il giro del nodo: in modo VOCE i frame sono testi V2, in modo DATI vanno alla Station (il guscio decide quando passare da uno all'altro).
static void onV2Rx(const uint8_t* f, size_t n, double rssi, double snr) {
  v3::v2text::Rx rx;
  if (v3::v2text::decode(f, n, &rx)) Serial.printf("[nodo] sentito testo V2 da %s (RSSI %d dBm, SNR %.1f): %s\n", rx.from, static_cast<int>(rssi), snr, rx.text);
  if (nodeRadio) nodeRadio->onV2Frame(f, n, nowS());
}
static void onV2TxDone() { if (nodeRadio) nodeRadio->txDone(nowS()); }
static void nodeDataLog(double now);        // il diario della negoziazione, definito piu' sotto (prima del loop)
static void radioLoop() {
  if (nodeNet) { wifiUdp.tick(); nodeNet->service(nowS()); }
  if (!nodeRadio || !station) return;
  const double now = nowS();
  if (repTxDonePending) { repTxDonePending = false; nodeRadio->txDone(now); }
  if (repStation && !nodeRadio->inDataMode()) { /* sulla voce standard la radio la legge la stazione ripetitore (dentro nodeRadio->service) */ }
  else if (radio.inV2()) radio.serviceV2(onV2Rx, onV2TxDone);
  else {
    radio.service(*station, now); station->poll(now);
    if (nodeRadio->inDataMode()) nodeDataLog(now);
    static uint32_t dataDiagMs = 0;                                                          // diagnosi (12/12/2026): in modo DATI una riga ogni 5 s, per vedere se il nodo sente l'HELLO della mobile
    if (nodeRadio->inDataMode() && millis() - dataDiagMs >= 5000) {
      dataDiagMs = millis();
      Serial.printf("[nodo] DATI: radio a R%d, %.3f MHz, frame sentiti dalla stazione %u, errori di lettura %u, interrupt %u, in invio %d\n", radio.rung(), radio.frequencyKhz() / 1000.0, static_cast<unsigned>(station->rxFrames()), static_cast<unsigned>(radio.rxErrors()), static_cast<unsigned>(radio.irqCount()), station->sending() ? 1 : 0);
    }
  }
  nodeRadio->service(now);
  static uint32_t lastIrq = 0;
  if (radio.irqCount() != lastIrq) { lastIrq = radio.irqCount(); lastRadioMs = millis(); }      // ogni interrupt della radio (frame sentito o trasmesso): serve all'OLED per non disegnare nelle fasi critiche
}

// ---------------------------------------------------------------------------------------------------------------- la pagina di configurazione sulla rete di casa (09/12/2026, come il VoLoRa v2)
// Con il Wi-Fi collegato il nodo serve http://<indirizzo>/ (e http://vl3-<nominativo>.local/): utente «volora», password di 8 cifre casuali generate la prima volta e salvate (CFG SEGRETI, o la riga
// «[web]» all'avvio). Stesse impostazioni della pagina USB, un solo riavvio. Il server gira nel task di rete (ESPAsyncWebServer, come la v2): qui si valida, e il salvataggio lo fa il ciclo principale.
static void otaProgress(uint32_t done, uint32_t total) { wdtFeed(); otaMgr.applyPct = total ? static_cast<uint32_t>((static_cast<uint64_t>(done) * 100) / total) : 0; yield(); }
// Il lavoro lungo dell'OTA (verifica dell'appoggio, applicazione) si fa qui, nel ciclo principale, non nei gestori web: leggere oltre 1 MB dalla SD dura secondi e il gestore web ha un cane da guardia.
// L'aggiornamento da indirizzo (docs/ota-nodo-v3.md §9): «Cerca aggiornamento» legge build.json, «Scarica e installa» porta nodo.vl3f sull'appoggio della SD a pezzi da 256 byte
// (un po' per giro, mai con la voce in corso) e poi lo installa. Il certificato HTTPS non si verifica (decisione dell'autore): i controlli veri sono quelli sulla busta (otafetch).
static const char kOtaDefaultUrl[] = "https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/";
static char otaUrl[v3::otafetch::kUrlMax] = "";
class EspHttp : public v3::otafetch::HttpGet {
 public:
  bool open(const char* url) override {
    close();
    const bool tls = strncmp(url, "https://", 8) == 0;
    if (tls) { tls_.setInsecure(); open_ = http_.begin(tls_, url); } else open_ = http_.begin(plain_, url);
    if (!open_) { std::snprintf(err_, sizeof err_, "begin non riuscita (indirizzo?)"); return false; }
    http_.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS); http_.setTimeout(8000);
    code_ = http_.GET(); size_ = http_.getSize(); got_ = 0; lastData_ = millis();
    if (code_ <= 0) {                                                    // collegamento fallito: si dice perche' (codice, errore TLS, memoria) nella pagina e nel diario
      char te[40] = ""; if (tls) tls_.lastError(te, sizeof te);
      std::snprintf(err_, sizeof err_, "%s (%d)%s%s, heap libero %u, blocco %u", HTTPClient::errorToString(code_).c_str(), code_, te[0] ? ", TLS: " : "", te, static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
      Serial.printf("[ota] collegamento fallito: %s\n", err_); close(); return false;
    }
    err_[0] = 0;
    stream_ = http_.getStreamPtr();
    return true;
  }
  int status() const override { return code_; }
  const char* errorText() const override { return err_; }
  int read(uint8_t* buf, size_t n) override {
    if (!stream_) return -1;
    if (size_ >= 0 && got_ >= size_) return -1;                          // tutto il corpo e' arrivato
    const int a = stream_->available();
    if (a <= 0) {
      if (millis() - lastData_ > 10000 || !(http_.connected() || stream_->connected())) return -1;
      return 0;
    }
    const int k = stream_->readBytes(buf, n < static_cast<size_t>(a) ? n : static_cast<size_t>(a));
    if (k <= 0) return 0;
    got_ += k; lastData_ = millis(); return k;
  }
  void close() override { if (open_) { http_.end(); open_ = false; } stream_ = nullptr; code_ = 0; }
 private:
  HTTPClient http_; WiFiClientSecure tls_; WiFiClient plain_; WiFiClient* stream_ = nullptr; bool open_ = false; int code_ = 0, size_ = -1, got_ = 0; uint32_t lastData_ = 0; char err_[120] = "";
};
static EspHttp otaHttp; static v3::otafetch::BuildInfo otaInfo; static v3::otafetch::Download otaDl;
static bool otaSearchReq = false, otaInstallReq = false, otaFetching = false;
static void otaLoadUrl() { const String u = prefs.getString("otaurl", ""); snprintf(otaUrl, sizeof(otaUrl), "%s", u.length() ? u.c_str() : kOtaDefaultUrl); }
// ---- modalita' aggiornamento (decisione dell'autore 16/12/2026: il nodo si aggiorna in autonomia, liberando risorse). Con il Bluetooth, il guscio, il ripetitore, il server web e il reflector accesi restano ~44 kB liberi e un blocco da 22 kB:
// il TLS (GitHub) chiede oltre 50 kB. Allora «Scarica e installa» salva il flag «otamode» e riavvia; setup() ne vede il flag, NON avvia nulla di tutto cio', scarica, verifica, installa e riavvia (esito in «otares», mostrato dalla pagina).
static bool otaModeStart(char* why, size_t n, bool searchOnly) {
  if (otaMgr.rec.state == v3::ota::BootState::Pending) { snprintf(why, n, "Il firmware nuovo e' in prova: aspetta che si confermi (3 minuti sani), poi riprova. Un riavvio adesso lo farebbe tornare indietro."); return false; }
  if (!searchOnly && (!sdOk || otaFileBytes() < v3::sdl::kOtaReserveBytes)) { snprintf(why, n, "Manca l'area OTA sulla SD (comando OTAPREPARA)."); return false; }
  if (WiFi.status() != WL_CONNECTED) { snprintf(why, n, "Manca il Wi-Fi: l'aggiornamento si fa solo da Wi-Fi."); return false; }
  if ((repStation && repStation->voiceActive(nowS())) || otaMgr.applying || otaMgr.verifying) { snprintf(why, n, "C'e' una voce in corso o un lavoro in corso: riprova fra poco."); return false; }
  snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Riavvio in modalita' aggiornamento..."); prefs.putUChar("otamode", searchOnly ? 2 : 1); restartNow(); return true;
}
static void otaModeScreen(const char* big, int bar, const char* foot) {
  v3::disp::Screen s; s.kind = v3::disp::Kind::Message;
  snprintf(s.head, sizeof(s.head), "%s", call[0] ? call : "-"); snprintf(s.big, sizeof(s.big), "%s", big); snprintf(s.footer, sizeof(s.footer), "%s", foot); s.bar = bar;
  s.bigFits = strlen(s.big) <= 10; oled.showNow(s);
}
static void otaModeRun(bool searchOnly) {
  Serial.printf("[ota] MODALITA' AGGIORNAMENTO: niente Bluetooth, guscio, ripetitore, web e reflector. Heap libero %u, blocco %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
  otaModeScreen("AGGIORNO", -1, "collego il Wi-Fi");
  const uint32_t t0 = millis(); uint32_t lastS = 0; bool started = false; int lastBar = -2;
  for (;;) {
    wifiWatch();
    if (!started && WiFi.status() == WL_CONNECTED) { started = true; if (searchOnly) otaSearchReq = true; else otaInstallReq = true; otaModeScreen(searchOnly ? "CERCO" : "AGGIORNO", -1, "cerco il firmware"); }
    if (!started && millis() - t0 > 40000) { snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Aggiornamento non riuscito: il Wi-Fi non si collega."); break; }
    if (millis() - t0 > 600000) { snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Aggiornamento non riuscito: tempo scaduto (10 minuti)."); break; }
    wdtFeed();
    otaTick();
    if (restartAtMs && static_cast<int32_t>(millis() - restartAtMs) >= 0) { prefs.putString("otares", otaMgr.msg); Serial.flush(); ESP.restart(); }
    if (started && !otaSearchReq && !otaInstallReq && !otaFetching && !otaMgr.applyReq && !otaMgr.applying && !otaMgr.verifyReq && !restartAtMs) break;      // finito senza installare: l'esito e' in msg
    int bar = -1; const char* foot = "cerco il firmware";
    if (otaMgr.applying) { bar = static_cast<int>(otaMgr.applyPct); foot = "installo"; }
    else if (otaFetching && otaMgr.stage && otaMgr.stage->granules()) { bar = static_cast<int>((static_cast<uint64_t>(otaMgr.stage->received()) * 100) / otaMgr.stage->granules()); foot = "scarico"; }
    if (bar != lastBar && started) { lastBar = bar; otaModeScreen("AGGIORNO", bar, foot); }
    if (millis() - lastS > 5000) { lastS = millis(); Serial.printf("[ota] %s | heap libero %u, blocco %u\n", otaMgr.msg, static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap())); }
    delay(2);
  }
  Serial.printf("[ota] fine della modalita' aggiornamento: %s\n", otaMgr.msg);
  if (searchOnly && otaInfo.ok) prefs.putUInt("otaavail", otaInfo.build);
  prefs.putString("otares", otaMgr.msg); otaModeScreen("FINITO", -1, "riavvio"); delay(1500); Serial.flush(); ESP.restart();
}
static void otaTick() {
  otaMgr.confirmIfHealthy(radioOk);
  if (otaSearchReq) {
    otaSearchReq = false;
    if (WiFi.status() != WL_CONNECTED) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Manca il Wi-Fi: l'aggiornamento si fa solo da Wi-Fi.");
    else { otaInfo = v3::otafetch::search(otaHttp, otaUrl, v3::otaesp::kFwBuild, otaMgr.msg, sizeof(otaMgr.msg)); Serial.printf("[ota] cerca aggiornamento: %s\n", otaMgr.msg); }
  }
  if (otaInstallReq) {
    otaInstallReq = false;
    const bool voice = repStation && repStation->voiceActive(nowS());
    if (WiFi.status() != WL_CONNECTED) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Manca il Wi-Fi: l'aggiornamento si fa solo da Wi-Fi.");
    else if (!sdOk || otaFileBytes() < v3::sdl::kOtaReserveBytes) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Manca l'area OTA sulla SD (comando OTAPREPARA).");
    else if (voice || otaMgr.applying || otaMgr.verifying) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "C'e' una voce in corso o un lavoro in corso: riprova fra poco.");
    else {
      if (!otaInfo.ok) otaInfo = v3::otafetch::search(otaHttp, otaUrl, v3::otaesp::kFwBuild, otaMgr.msg, sizeof(otaMgr.msg));
      if (otaInfo.ok && otaInfo.build <= v3::otaesp::kFwBuild) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Il nodo e' aggiornato (versione %u).", static_cast<unsigned>(v3::otaesp::kFwBuild));
      else if (otaInfo.ok) {
        otaFetching = otaDl.begin(otaHttp, otaUrl, otaInfo, otaMgr.st(), otaMgr.msg, sizeof(otaMgr.msg));
        Serial.printf("[ota] scarico la versione %u: %s\n", static_cast<unsigned>(otaInfo.build), otaMgr.msg);
      }
    }
  }
  if (otaFetching) {
    if (repStation && repStation->voiceActive(nowS())) {}                // con la voce in corso il flusso aspetta (il server tiene la connessione)
    else {
      const v3::otafetch::Download::State ds = otaDl.tick(4096);
      if (ds == v3::otafetch::Download::State::Done) { otaFetching = false; otaMgr.saveMeta(); Serial.printf("[ota] %s\n", otaMgr.msg); otaMgr.applyReq = true; }
      else if (ds == v3::otafetch::Download::State::Failed) { otaFetching = false; Serial.printf("[ota] scaricamento fallito: %s\n", otaMgr.msg); }
    }
  }
  if (otaMgr.verifyReq) {
    otaMgr.verifyReq = false; otaMgr.verifying = true;
    const v3::ota::Verdict v = otaMgr.st().finish(); otaMgr.saveMeta();
    if (v == v3::ota::Verdict::Ok) snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Immagine valida: versione %u, pronta da installare.", static_cast<unsigned>(otaMgr.st().stagedVersion()));
    else snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Immagine non valida: %s.", v3::ota::verdictText(v));
    Serial.printf("[ota] verifica dell'appoggio: %s\n", otaMgr.msg);
    otaMgr.verifying = false;
  }
  if (otaMgr.applyReq) {
    otaMgr.applyReq = false;
    const bool voice = repStation && repStation->voiceActive(nowS());
    if (!v3::ota::canApplyNow(voice, otaMgr.applying)) { snprintf(otaMgr.msg, sizeof(otaMgr.msg), "C'e' una voce in corso: riprova fra poco."); return; }
    if (!otaMgr.st().stagedValid()) { snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Non c'e' nessuna immagine valida nell'appoggio."); return; }
    otaMgr.applying = true; otaMgr.applyPct = 0; otaMgr.applyDone = false;
    Serial.println("[ota] applico l'immagine: copia nella partizione libera, rilettura, impostazione dell'avvio...");
    v3::ota::StorageSource src(otaMgr.store);
    otaMgr.applyResult = v3::ota::apply(src, otaMgr.part, otaMgr.policy(), &otaMgr.rec, &otaMgr.applyWhy, otaProgress);
    otaMgr.applying = false; otaMgr.applyDone = true;
    if (otaMgr.applyResult == v3::ota::Apply::Ok) {
      otaMgr.saveRecord(); otaMgr.st().invalidate(); prefs.remove("otameta");
      snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Installato: il nodo si riavvia nel firmware %u (in prova).", static_cast<unsigned>(otaMgr.rec.newVersion));
      Serial.printf("[ota] %s\n", otaMgr.msg);
      restartNow();
    } else {
      snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Non installato: %s (%s).", v3::ota::applyText(otaMgr.applyResult), v3::ota::verdictText(otaMgr.applyWhy));
      Serial.printf("[ota] %s\n", otaMgr.msg);
    }
  }
}
static v3::nodoweb::Plan webPending; static volatile bool webPendingFlag = false;
static volatile bool webDeliverReq = false; static volatile uint16_t webDeliverId = 0; static char webDeliverMsg[120] = "";      // consegna a mano chiesta dalla pagina (si esegue nel ciclo principale)
static volatile bool idNowFlag = false;                                   // identificativo a mano richiesto dalla pagina web (si esegue nel ciclo principale)
static v3::nodoweb::Current webCurrent(String& locS, String& wsS) {
  v3::nodoweb::Current c;
  locS = prefs.getString("loc", ""); wsS = prefs.getString("wssid", "");
  c.call = call; c.loc = locS.c_str(); c.wssid = wsS.c_str(); c.rhost = reflHost; c.rport = reflPort; c.rid = reflNodeId;
  c.freqMhz = radio.frequencyKhz() / 1000.0; c.power = radio.basePowerDbm(); c.pmin = radio.boostState().minDbm(); c.pmax = v3::boost::kNormalDbm; c.sx1262 = kBoardSx1262;
  static String nt; nt = prefs.getString("ntext", ""); c.ntext = nt.c_str(); c.idint = prefs.getUChar("idint", 10);
  c.rkeySet = strlen(reflKey) == 32; c.rep = prefs.getBool("rep", false); c.ora10 = prefs.getBool("tb10", true); c.ora10n = prefs.getUChar("tb10n", 3); c.riposo = prefs.getBool("riposo", true); c.tenuta = prefs.getUChar("tenuta", 40); c.skeySet = prefs.getString("skey", "").length() == 32; c.hasLoc = nodeHasPos; c.nssid = prefs.getUChar("nssid", 11);
  return c;
}
static char webLastUrl[56] = ""; static uint32_t webLastMs = 0;     // l'ultima richiesta web (per capire cosa ha mangiato la RAM)
static bool webAuth(AsyncWebServerRequest* r) {
  if (!r->authenticate("volora", webPass)) { r->requestAuthentication(); return false; }
  snprintf(webLastUrl, sizeof(webLastUrl), "%s %s", r->methodToString(), r->url().c_str()); webLastMs = millis();
  Serial.printf("[web] %s %s (heap libero %u, blocco %u, minimo %u)\n", r->methodToString(), r->url().c_str(), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()));      // l'ultima richiesta prima di un blocco
  return true;
}
static void webApply() {                                               // dal ciclo principale: salva quello che la pagina ha chiesto e riavvia una volta sola
  if (!webPendingFlag) return;
  const v3::nodoweb::Plan p = webPending; webPendingFlag = false;
  if (p.ntext) { prefs.putString("ntext", p.ntextOut); Serial.printf("[web] testo del nodo \"%s\"\n", p.ntextOut); }
  if (p.idint) { prefs.putUChar("idint", static_cast<uint8_t>(p.idintOut)); Serial.printf("[web] identificazione ogni %u minuti\n", p.idintOut); }
  if (p.freq) { prefs.putUInt("khz", p.khz); Serial.printf("[web] frequenza %.3f MHz\n", p.khz / 1000.0); }
  if (p.pow) { prefs.putInt("pwr", p.powOut); Serial.printf("[web] potenza %d dBm\n", p.powOut); }
  if (p.call) { prefs.putString("call", p.callOut); Serial.printf("[web] nominativo %s\n", p.callOut); }
  if (p.loc) { prefs.putString("loc", p.locOut); applyNodePos(p.locOut); Serial.printf("[web] posizione %s\n", p.locOut); }
  if (p.wifi) { prefs.putString("wssid", p.wssid); if (p.wpass[0]) prefs.putString("wpass", p.wpass); Serial.printf("[web] Wi-Fi %s\n", p.wssid); }
  if (p.refl) { prefs.putString("rhost", p.rhost); prefs.putUInt("rport", p.rport); prefs.putUInt("rnid", p.rid); if (p.rkey[0]) prefs.putString("rkey", p.rkey); Serial.printf("[web] reflector %s:%u id %u\n", p.rhost, p.rport, p.rid); }
  if (p.rep) { prefs.putBool("rep", p.repOn); Serial.printf("[web] ripetitore %s\n", p.repOn ? "ACCESO" : "SPENTO"); }
  if (p.skey) { prefs.putString("skey", p.skeyOut); Serial.println("[web] chiave del sysop salvata"); }
  if (p.ora10n) { prefs.putUChar("tb10n", static_cast<uint8_t>(p.ora10nOut)); Serial.printf("[web] BEACON R10: si salta con almeno %u turni di voce nel periodo\n", p.ora10nOut); }
  if (p.ora10) { prefs.putBool("tb10", p.ora10On); Serial.printf("[web] BEACON con l'ora a R10 %s\n", p.ora10On ? "ACCESO" : "SPENTO"); }
  if (p.nssid) { prefs.putUChar("nssid", static_cast<uint8_t>(p.nssidOut)); Serial.printf("[web] SSID APRS %u\n", p.nssidOut); }
  if (p.riposo) { prefs.putBool("riposo", p.riposoOn); Serial.printf("[web] nodo a riposo a R10 %s (vale dal riavvio)\n", p.riposoOn ? "ACCESO" : "SPENTO: sempre in voce a R5"); }
  if (p.tenuta) { prefs.putUChar("tenuta", static_cast<uint8_t>(p.tenutaOut)); Serial.printf("[web] tenuta %u s\n", p.tenutaOut); }
  Serial.println("[web] impostazioni salvate dalla pagina: riavvio");
  restartNow();
}
// ---- l'archivio della SD dalla pagina di rete (13/12/2026): vedere, scaricare e caricare (trascina e rilascia) foto, testi e file.
// Gli oggetti arrivati dalla radio stanno in /oggetti/<id>.bin (non si toccano da qui: li gestisce l'archivio del nodo); i file caricati dalla pagina stanno in /caricati/ (restano sulla SD, non vanno in radio).
// Il tipo si riconosce dai primi byte, mai dall'estensione: la pagina non serve mai HTML o SVG (un oggetto arrivato dalla radio non puo' eseguire niente nella pagina del nodo).
static const char* kUploadDir = "/caricati";
static constexpr uint32_t kUploadMax = 8u * 1024u * 1024u;     // al massimo 8 MB per file
static constexpr int kSdListMax = 60;                         // voci per elenco (la memoria del nodo e' poca con Wi-Fi e Bluetooth accesi)
static const char* sdSniff(const uint8_t* b, size_t n, const char** ext) {
  if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) { *ext = "jpg"; return "image/jpeg"; }
  if (n >= 8 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) { *ext = "png"; return "image/png"; }
  if (n >= 6 && (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6))) { *ext = "gif"; return "image/gif"; }
  if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) { *ext = "webp"; return "image/webp"; }
  if (n >= 5 && !memcmp(b, "%PDF-", 5)) { *ext = "pdf"; return "application/pdf"; }
  bool text = n > 0;
  for (size_t i = 0; i < n && text; i++) { const uint8_t c = b[i]; if (c < 9 || (c > 13 && c < 32) || c == 127) text = false; }
  if (text) { *ext = "txt"; return "text/plain; charset=utf-8"; }
  *ext = "bin"; return "application/octet-stream";
}
static bool sdSafeName(const char* n) {                       // nome di un file caricato: lettere, cifre, punto, trattino, sottolineato; non comincia per punto
  const size_t l = strlen(n); if (l == 0 || l > 60 || n[0] == '.') return false;
  for (size_t i = 0; i < l; i++) { const char c = n[i]; if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')) return false; }
  return true;
}
static void sdCleanName(const char* in, char* out, size_t cap) {  // dal nome scelto dall'utente a un nome sicuro (tolto il percorso, caratteri strani a «_»)
  const char* b = in; for (const char* p = in; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
  size_t k = 0; for (const char* p = b; *p && k + 1 < cap && k < 60; p++) { const char c = *p; out[k++] = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') ? c : '_'; }
  out[k] = 0; while (out[0] == '.') memmove(out, out + 1, strlen(out)); if (!out[0]) snprintf(out, cap, "file");
}
static void sdSniffFile(const char* path, const char** mime, const char** ext, uint32_t* size) {
  *mime = "application/octet-stream"; *ext = "bin"; *size = 0;
  File f = SD.open(path, FILE_READ); if (!f) return;
  uint8_t h[32]; const size_t n = f.read(h, sizeof(h)); *size = static_cast<uint32_t>(f.size()); f.close();
  *mime = sdSniff(h, n, ext);
}
// mittente, destinatario finale e tipo di un oggetto: dalla memoria dell'archivio se c'e' ancora, altrimenti dal file di accompagnamento sulla SD (sopravvive al riavvio)
static void sdMeta(unsigned long id, char* from, size_t fc, char* fin, size_t nc, int* kind) {
  if (shell) { const v3::nodestore::Store& st = shell->store(); for (int i = 0; i < v3::nodestore::Store::kN; i++) { const v3::nodestore::Entry& e = st.entry(i); if (e.st != v3::nodestore::St::Free && e.id == id) { snprintf(from, fc, "%s", e.from); snprintf(fin, nc, "%s", e.fin); *kind = e.kind; return; } } }
  char mf[40]; snprintf(mf, sizeof(mf), "%s/%lu.txt", v3::sdl::kObjectsDir, id);
  File f = SD.open(mf, FILE_READ); if (!f) return;
  char line[96]; const size_t k = f.readBytes(line, sizeof(line) - 1); line[k] = 0; f.close();
  char a[16], b[16]; unsigned kd = 0;
  if (sscanf(line, "%15s %15s %u", a, b, &kd) == 3) { if (strcmp(a, "-")) snprintf(from, fc, "%s", a); if (strcmp(b, "-")) snprintf(fin, nc, "%s", b); *kind = static_cast<int>(kd); }
}
static uint32_t sdSeq(unsigned long id) {
  char mf[40]; snprintf(mf, sizeof(mf), "%s/%lu.txt", v3::sdl::kObjectsDir, id);
  File f = SD.open(mf, FILE_READ); if (!f) return 0;
  char line[96]; const size_t k = f.readBytes(line, sizeof(line) - 1); line[k] = 0; f.close();
  char x[16], y[16]; unsigned a = 0, b = 0, c = 0, d = 0, q = 0;
  return sscanf(line, "%15s %15s %u %u %u %u %u", x, y, &a, &b, &c, &d, &q) == 7 ? q : 0;
}
static uint32_t photoTrimRetryAt = 0;
// Il nodo tiene soltanto le ultime kKeep foto (17/12/2026): le altre si cancellano (SD, archivio e quota). Un oggetto che il nodo sta consegnando adesso non si tocca: si riprova fra 30 s.
static void trimPhotos() {
  if (!sdOk || !shell) return;
  v3::photo::Item items[128]; size_t n = 0;
  {
    File dir = SD.open(v3::sdl::kObjectsDir);
    if (dir && dir.isDirectory()) {
      for (File f = dir.openNextFile(); f && n < 128; f = dir.openNextFile()) {
        if (f.isDirectory()) continue;
        const char* nm = f.name(); char* end = nullptr; const unsigned long id = strtoul(nm, &end, 10);
        if (end == nm || strcmp(end, ".bin") != 0 || id == 0 || id > 65535) continue;
        char from[16] = "", fin[16] = ""; int kind = -1;
        sdMeta(id, from, sizeof(from), fin, sizeof(fin), &kind);
        bool photo = kind == 2;
        if (kind < 0) { uint8_t h[32]; const size_t k = f.read(h, sizeof(h)); const char* ext; const char* mime = sdSniff(h, k, &ext); photo = strncmp(mime, "image/", 6) == 0; }
        if (photo) { items[n].id = static_cast<uint16_t>(id); items[n].seq = sdSeq(id); n++; }
      }
    }
  }
  uint16_t del[32]; const size_t k = v3::photo::pickToDelete(items, n, v3::photo::kKeep, del, 32);
  if (!k) return;
  size_t done = 0; bool busy = false;
  for (size_t i = 0; i < k; i++) {
    const v3::node::Shell::DropResult r = shell->dropObject(del[i]);
    if (r == v3::node::Shell::DropResult::Busy) busy = true; else done++;
  }
  Serial.printf("[archivio] tengo le ultime %u foto: ne avevo %u, eliminate %u%s\n", static_cast<unsigned>(v3::photo::kKeep), static_cast<unsigned>(n), static_cast<unsigned>(done), busy ? " (una e' in uso, riprovo fra 30 s)" : "");
  if (busy) photoTrimRetryAt = millis() + 30000;
}
// «Elimina» dalla pagina dell'archivio: il lavoro lo fa il ciclo (l'archivio del nodo non e' fatto per due task). Esito: 0 nessuno, 1 eliminato, 2 in uso, 3 il file non era nell'archivio (tolto lo stesso)
static volatile bool webDropReq = false; static volatile uint16_t webDropId = 0; static volatile int webDropRes = 0;
static void sdListJson(AsyncWebServerRequest* r) {
  const uint32_t t0 = millis();
  AsyncResponseStream* o = r->beginResponseStream("application/json");
  o->addHeader("Cache-Control", "no-store");
  if (!sdOk) { o->print("{\"sd\":false,\"oggetti\":[],\"caricati\":[]}"); r->send(o); return; }
  const uint64_t tot = SD.cardSize();                                    // niente SD.usedBytes() (17/12/2026): legge tutta la tabella FAT dentro il task della rete; 'usati' e' la somma degli oggetti elencati
  o->printf("{\"sd\":true,\"nodo\":\"%s\",\"totale\":%llu,\"oggetti\":[", call, static_cast<unsigned long long>(tot));
  int n = 0; bool cut = false; uint64_t sumB = 0;
  { File dir = SD.open(v3::sdl::kObjectsDir);
    if (dir && dir.isDirectory()) {
      for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        if (f.isDirectory()) continue;
        const char* nm = f.name(); char* end = nullptr; const unsigned long id = strtoul(nm, &end, 10);
        if (end == nm || strcmp(end, ".bin") != 0 || id == 0 || id > 65535) continue;
        if (n >= kSdListMax) { cut = true; break; }
        uint8_t h[32]; const size_t k = f.read(h, sizeof(h)); const uint32_t sz = static_cast<uint32_t>(f.size());
        const char* ext; const char* mime = sdSniff(h, k, &ext);
        char from[16] = "", fin[16] = ""; int kind = -1;
        sdMeta(id, from, sizeof(from), fin, sizeof(fin), &kind);
        sumB += sz;
        o->printf("%s{\"id\":%lu,\"dim\":%lu,\"mime\":\"%s\",\"ext\":\"%s\",\"da\":\"%s\",\"a\":\"%s\",\"tipo\":%d}", n ? "," : "", id, static_cast<unsigned long>(sz), mime, ext, from, fin, kind);
        n++;
      }
    } }
  o->print("],\"caricati\":[");
  int m = 0;
  { File dir = SD.open(kUploadDir);
    if (dir && dir.isDirectory()) {
      for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        if (f.isDirectory() || !sdSafeName(f.name())) continue;
        if (m >= kSdListMax) { cut = true; break; }
        uint8_t h[32]; const size_t k = f.read(h, sizeof(h)); const uint32_t sz = static_cast<uint32_t>(f.size());
        const char* ext; const char* mime = sdSniff(h, k, &ext);
        sumB += sz;
        o->printf("%s{\"nome\":\"%s\",\"dim\":%lu,\"mime\":\"%s\",\"ext\":\"%s\"}", m ? "," : "", f.name(), static_cast<unsigned long>(sz), mime, ext);
        m++;
      }
    } }
  o->printf("],\"usati\":%llu,\"troncato\":%s}", static_cast<unsigned long long>(sumB), cut ? "true" : "false");
  r->send(o);
  Serial.printf("[web] elenco SD: %d oggetti, %d caricati, %u ms in tutto\n", n, m, static_cast<unsigned>(millis() - t0));
}
// un file dell'archivio (?o=<id>) o caricato (?c=<nome>), in linea o da scaricare (&scarica=1)
static void sdServe(AsyncWebServerRequest* r) {
  if (!sdOk) { r->send(404, "text/plain", "SD non pronta"); return; }
  char path[96], name[96]; bool object = false;
  if (r->hasParam("o")) {
    const unsigned long id = strtoul(r->getParam("o")->value().c_str(), nullptr, 10);
    if (id == 0 || id > 65535) { r->send(400, "text/plain", "id non valido"); return; }
    snprintf(path, sizeof(path), "%s/%lu.bin", v3::sdl::kObjectsDir, id); object = true;
  } else if (r->hasParam("c")) {
    const String c = r->getParam("c")->value();
    if (!sdSafeName(c.c_str())) { r->send(400, "text/plain", "nome non valido"); return; }
    snprintf(path, sizeof(path), "%s/%s", kUploadDir, c.c_str()); snprintf(name, sizeof(name), "%s", c.c_str());
  } else { r->send(400, "text/plain", "manca o oppure c"); return; }
  if (!SD.exists(path)) { r->send(404, "text/plain", "non trovato"); return; }
  const char* mime; const char* ext; uint32_t sz; sdSniffFile(path, &mime, &ext, &sz);
  if (object) {                                                                   // nome del file scaricato: mittente_id.estensione
    char from[16] = "oggetto"; const unsigned long id = strtoul(r->getParam("o")->value().c_str(), nullptr, 10);
    { char fr[16] = "", fi[16] = ""; int kd = -1; sdMeta(id, fr, sizeof(fr), fi, sizeof(fi), &kd); if (fr[0]) sdCleanName(fr, from, sizeof(from)); }
    snprintf(name, sizeof(name), "%s_%lu.%s", from, id, ext);
  }
  const bool dl = r->hasParam("scarica");
  AsyncWebServerResponse* resp = r->beginResponse(SD, path, mime);
  resp->addHeader("X-Content-Type-Options", "nosniff");
  resp->addHeader("Content-Security-Policy", "default-src 'none'; img-src 'self'; style-src 'unsafe-inline'; sandbox");
  String cd = String(dl ? "attachment" : "inline") + "; filename=\"" + name + "\""; resp->addHeader("Content-Disposition", cd);
  r->send(resp);
}
static File sdUpFile; static bool sdUpOk = false; static char sdUpPath[96] = ""; static int sdUpSaved = 0, sdUpFailed = 0; static char sdUpMsg[96] = "";
static void sdUploadChunk(AsyncWebServerRequest* r, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
  if (!r->authenticate("volora", webPass)) return;
  if (index == 0) {
    if (sdUpFile) sdUpFile.close();
    sdUpOk = false; sdUpPath[0] = 0;
    if (!sdOk) { snprintf(sdUpMsg, sizeof(sdUpMsg), "SD non pronta"); }
    else if (r->contentLength() > kUploadMax + 4096u) { snprintf(sdUpMsg, sizeof(sdUpMsg), "troppo grande (massimo %u MB)", static_cast<unsigned>(kUploadMax >> 20)); }
    else if (sdArchiveFree() < static_cast<uint64_t>(r->contentLength()) + 1024ull * 1024ull) { snprintf(sdUpMsg, sizeof(sdUpMsg), "spazio sulla SD insufficiente"); }
    else {
      if (!SD.exists(kUploadDir)) SD.mkdir(kUploadDir);
      char clean[64]; sdCleanName(filename.c_str(), clean, sizeof(clean));
      snprintf(sdUpPath, sizeof(sdUpPath), "%s/%s", kUploadDir, clean);
      for (int k = 1; SD.exists(sdUpPath) && k < 100; k++) snprintf(sdUpPath, sizeof(sdUpPath), "%s/%d_%s", kUploadDir, k, clean);       // nome gia' preso: non si sovrascrive
      sdUpFile = SD.open(sdUpPath, FILE_WRITE); sdUpOk = static_cast<bool>(sdUpFile);
      if (!sdUpOk) snprintf(sdUpMsg, sizeof(sdUpMsg), "non riesco a scrivere sulla SD");
    }
  }
  if (sdUpOk && len) { if (sdUpFile.write(data, len) != len) { sdUpOk = false; snprintf(sdUpMsg, sizeof(sdUpMsg), "scrittura sulla SD fallita (piena?)"); } }
  if (final) {
    if (sdUpFile) sdUpFile.close();
    if (sdUpOk) { sdUpSaved++; Serial.printf("[web] file caricato sulla SD: %s\n", sdUpPath); }
    else { sdUpFailed++; if (sdUpPath[0] && sdOk) SD.remove(sdUpPath); }
  }
}
static void webStart() {
  if (webServer) return;
  { const String w = prefs.getString("webpass", ""); if (w.length() == 8) snprintf(webPass, sizeof(webPass), "%s", w.c_str()); else { snprintf(webPass, sizeof(webPass), "%08lu", static_cast<unsigned long>(esp_random() % 100000000UL)); prefs.putString("webpass", webPass); } }
  webServer = new AsyncWebServer(80);
  webServer->on("/", HTTP_GET, [](AsyncWebServerRequest* r) { if (!webAuth(r)) return; r->send(r->beginResponse(200, "text/html", reinterpret_cast<const uint8_t*>(kNodoPage), sizeof(kNodoPage) - 1)); });
  webServer->on("/api/cfg", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    String ls, ws; const v3::nodoweb::Current c = webCurrent(ls, ws);
    v3::nodoweb::Status s; s.chip = VL3_CHIP; s.fw = LCR_VERSION; const String ip = WiFi.localIP().toString(); s.ip = ip.c_str(); s.wifi = WiFi.status() == WL_CONNECTED;
    s.link = nodeNet && nodeNet->client().linkUp(millis()); s.v3 = nodeNet && nodeNet->client().reflectorIsV3();
    char j[700]; v3::nodoweb::cfgJson(j, sizeof(j), c, s, prefs.getString("wpass", "").length() > 0);
    r->send(200, "application/json", j);
  });
  // ---- archivio della SD (13/12/2026): elenco, lettura, caricamento (trascina e rilascia) e cancellazione dei soli file caricati
  // ATTENZIONE: ESPAsyncWebServer fa rispondere un percorso anche a tutto cio' che comincia con «percorso/»: l'elenco NON puo' stare su /api/sd (prenderebbe /api/sd/file). Per questo e' /api/sd/elenco.
  webServer->on("/archivio", HTTP_GET, [](AsyncWebServerRequest* r) { if (!webAuth(r)) return; r->send(r->beginResponse(200, "text/html", reinterpret_cast<const uint8_t*>(kArchivioPage), sizeof(kArchivioPage) - 1)); });
  webServer->on("/api/sd/elimina", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (!r->hasParam("o")) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Manca l'oggetto.\"}"); return; }
    const unsigned long id = strtoul(r->getParam("o")->value().c_str(), nullptr, 10);
    if (id == 0 || id > 65535) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Oggetto non valido.\"}"); return; }
    if (webDropReq) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Una eliminazione e' gia' in corso: riprova fra poco.\"}"); return; }
    webDropRes = 0; webDropId = static_cast<uint16_t>(id); webDropReq = true;
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"In coda.\"}");
  });
  webServer->on("/api/sd/elimina", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    char j[64]; snprintf(j, sizeof(j), "{\"attesa\":%s,\"esito\":%d}", webDropReq ? "true" : "false", static_cast<int>(webDropRes));
    r->send(200, "application/json", j);
  });
  webServer->on("/api/sd/elenco", HTTP_GET, [](AsyncWebServerRequest* r) { if (!webAuth(r)) return; sdListJson(r); });
  webServer->on("/api/sd/file", HTTP_GET, [](AsyncWebServerRequest* r) { if (!webAuth(r)) return; sdServe(r); });
  webServer->on("/api/sd/carica", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    char m[128], j[260]; v3::nodoweb::jsonEsc(m, sizeof(m), sdUpMsg);
    snprintf(j, sizeof(j), "{\"ok\":%s,\"salvati\":%d,\"scartati\":%d,\"msg\":\"%s\"}", sdUpSaved > 0 && sdUpFailed == 0 ? "true" : "false", sdUpSaved, sdUpFailed, sdUpFailed ? m : "");
    sdUpSaved = 0; sdUpFailed = 0; sdUpMsg[0] = 0;
    r->send(200, "application/json", j);
  }, sdUploadChunk);
  // consegna a mano di un oggetto alla sua destinataria (che e' in modo Dati): POST ?o=<id> la chiede, GET dice a che punto e'
  webServer->on("/api/sd/consegna", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    const unsigned long id = r->hasParam("o") ? strtoul(r->getParam("o")->value().c_str(), nullptr, 10) : 0;
    if (id == 0 || id > 65535) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Oggetto non valido.\"}"); return; }
    if (webDeliverReq) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Una richiesta e' gia' in coda.\"}"); return; }
    webDeliverMsg[0] = 0; webDeliverId = static_cast<uint16_t>(id); webDeliverReq = true;
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"In coda: il nodo prova entro un secondo.\"}");
  });
  webServer->on("/api/sd/consegna", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    const v3::node::Shell::Manual m = shell ? shell->manualState() : v3::node::Shell::Manual::None;
    const char* st = webDeliverReq ? "attesa" : webDeliverMsg[0] ? "errore" : m == v3::node::Shell::Manual::Working ? "inCorso" : m == v3::node::Shell::Manual::Delivered ? "consegnato" : m == v3::node::Shell::Manual::NoAnswer ? "nessunaRisposta" : m == v3::node::Shell::Manual::Denied ? "rifiutata" : m == v3::node::Shell::Manual::Failed ? "fallita" : "nessuna";
    const v3::node::Shell::Stage sg = shell ? shell->manualStage() : v3::node::Shell::Stage::R5;
    char e[140], j[360]; v3::nodoweb::jsonEsc(e, sizeof(e), webDeliverMsg);
    snprintf(j, sizeof(j), "{\"stato\":\"%s\",\"fase\":\"%s\",\"a\":\"%s\",\"msg\":\"%s\"}", st, sg == v3::node::Shell::Stage::R5 ? "R5" : sg == v3::node::Shell::Stage::R10 ? "R10" : "invio", shell ? shell->manualFin() : "", e);
    r->send(200, "application/json", j);
  });
  webServer->on("/api/sd/togli", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    const String c = r->hasParam("c") ? r->getParam("c")->value() : String("");
    if (!sdOk || !sdSafeName(c.c_str())) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Nome non valido o SD non pronta.\"}"); return; }
    char path[96]; snprintf(path, sizeof(path), "%s/%s", kUploadDir, c.c_str());
    const bool ok = SD.exists(path) && SD.remove(path);
    r->send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false,\"msg\":\"File non trovato.\"}");
  });
  webServer->on("/api/identifica", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (!repStation) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"La voce V3 e' ferma: manca il nominativo del nodo.\"}"); return; }
    if (!nodeHasPos) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"L'identificativo dice anche la posizione: imposta prima il locatore del nodo.\"}"); return; }
    idNowFlag = true;
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Identificativo in coda: parte appena il canale e' libero.\"}");
  });
  webServer->on("/api/salva", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    v3::nodoweb::Form f;
    auto get = [&](const char* k, char* dst, size_t cap) { if (r->hasParam(k, true)) snprintf(dst, cap, "%s", r->getParam(k, true)->value().c_str()); };
    f.ntextSet = r->hasParam("ntext", true); get("ntext", f.ntext, sizeof(f.ntext)); get("idint", f.idint, sizeof(f.idint)); get("freq", f.freq, sizeof(f.freq)); get("pow", f.pow, sizeof(f.pow)); get("call", f.call, sizeof(f.call)); get("loc", f.loc, sizeof(f.loc)); get("wssid", f.wssid, sizeof(f.wssid)); get("wpass", f.wpass, sizeof(f.wpass)); get("rhost", f.rhost, sizeof(f.rhost));
    get("rport", f.rport, sizeof(f.rport)); get("rid", f.rid, sizeof(f.rid)); get("rkey", f.rkey, sizeof(f.rkey)); get("rep", f.rep, sizeof(f.rep)); get("ora10", f.ora10, sizeof(f.ora10)); get("ora10n", f.ora10n, sizeof(f.ora10n)); get("riposo", f.riposo, sizeof(f.riposo)); get("tenuta", f.tenuta, sizeof(f.tenuta));  get("skey", f.skey, sizeof(f.skey)); get("nssid", f.nssid, sizeof(f.nssid));
    String ls, ws; const v3::nodoweb::Current c = webCurrent(ls, ws);
    v3::nodoweb::Plan p; char err[160];
    if (webPendingFlag) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Un salvataggio e' gia' in corso.\"}"); return; }
    if (!v3::nodoweb::plan(f, c, &p, err, sizeof(err))) { char j[260], e[200]; v3::nodoweb::jsonEsc(e, sizeof(e), err); snprintf(j, sizeof(j), "{\"ok\":false,\"msg\":\"%s\"}", e); r->send(200, "application/json", j); return; }
    if (!p.any()) { r->send(200, "application/json", "{\"ok\":true,\"riavvio\":false,\"msg\":\"Niente da salvare: le impostazioni sono gia' quelle del nodo.\"}"); return; }
    webPending = p; webPendingFlag = true;
    r->send(200, "application/json", "{\"ok\":true,\"riavvio\":true,\"msg\":\"Salvato.\"}");
  });
  // ---- aggiornamento del firmware dalla pagina (OTA via Wi-Fi, docs/ota-nodo-v3.md): stato, pezzi, verifica, applicazione. I lavori lunghi li fa otaTick() nel ciclo principale.
  webServer->on("/api/ota", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    const uint64_t otaBytes = otaFileBytes(); const bool area = otaMgr.areaReady(sdOk, otaBytes);
    char j[1200]; unsigned got = 0, tot = 0; bool valid = false; unsigned ver = 0;
    if (otaMgr.stage) { got = otaMgr.stage->received(); tot = otaMgr.stage->granules(); valid = otaMgr.stage->stagedValid(); ver = otaMgr.stage->stagedVersion(); }
    char why[200]; { const String w = prefs.getString("otawhy", ""); v3::nodoweb::jsonEsc(why, sizeof(why), w.c_str()); }
    char m[220], u[v3::otafetch::kUrlMax * 2]; v3::nodoweb::jsonEsc(m, sizeof(m), otaMgr.msg); v3::nodoweb::jsonEsc(u, sizeof(u), otaUrl);
    snprintf(j, sizeof(j), "{\"build\":%u,\"tag\":\"%s\",\"sd\":%s,\"area\":%s,\"url\":\"%s\",\"disponibile\":%u,\"ricevuti\":%u,\"pezzi\":%u,\"valida\":%s,\"versione\":%u,\"cerco\":%s,\"scarico\":%s,\"applico\":%s,\"pct\":%u,\"prova\":%u,\"avvii\":%u,\"nuova\":%u,\"cattiva\":%u,\"causa\":\"%s\",\"msg\":\"%s\"}",
             static_cast<unsigned>(v3::otaesp::kFwBuild), LCR_VERSION, sdOk ? "true" : "false", area ? "true" : "false", u, otaInfo.ok ? static_cast<unsigned>(otaInfo.build) : static_cast<unsigned>(otaAvailBuild), got, tot, valid ? "true" : "false", ver,
             otaSearchReq ? "true" : "false", otaFetching || otaInstallReq ? "true" : "false", otaMgr.applying || otaMgr.applyReq ? "true" : "false", static_cast<unsigned>(otaMgr.applyPct), static_cast<unsigned>(otaMgr.rec.state), static_cast<unsigned>(otaMgr.rec.tries),
             static_cast<unsigned>(otaMgr.rec.newVersion), static_cast<unsigned>(otaMgr.rec.badVersion), why, m);
    r->send(200, "application/json", j);
  });
  // «Cerca aggiornamento»: il lavoro lo fa otaTick(); la pagina chiede /api/ota fino alla risposta.
  webServer->on("/api/ota/cerca", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (otaFetching || otaMgr.applying) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Un aggiornamento e' gia' in corso.\"}"); return; }
    char why[160];                                              // a nodo normale il TLS non ha memoria: la ricerca si fa riavviando in modalita' aggiornamento (docs/ota-nodo-v3.md §12)
    if (!otaModeStart(why, sizeof(why), true)) { char e[200]; v3::nodoweb::jsonEsc(e, sizeof(e), why); char j[260]; snprintf(j, sizeof(j), "{\"ok\":false,\"msg\":\"%s\"}", e); r->send(200, "application/json", j); return; }
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Il nodo si riavvia per cercare l'aggiornamento (circa un minuto, la voce e' ferma).\"}");
  });
  webServer->on("/api/ota/scarica", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (otaFetching || otaMgr.applying) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Un aggiornamento e' gia' in corso.\"}"); return; }
    // Il nodo si aggiorna da solo, ma a runtime la memoria non basta per il TLS (blocco libero ~22 kB, ne servono >50): si riavvia in «modalita' aggiornamento» (solo radio ferma, OLED, SD, Wi-Fi) e scarica li'.
    char why[160];
    if (!otaModeStart(why, sizeof(why), false)) { char e[200]; v3::nodoweb::jsonEsc(e, sizeof(e), why); char j[260]; snprintf(j, sizeof(j), "{\"ok\":false,\"msg\":\"%s\"}", e); r->send(200, "application/json", j); return; }
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Il nodo si riavvia in modalita' aggiornamento: libera la memoria, scarica da solo e installa. Ci vogliono alcuni minuti; la voce e' ferma.\"}");
  });
  // l'indirizzo da cui prelevare il firmware (campo libero della pagina); vuoto = quello di base
  webServer->on("/api/ota/indirizzo", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    const String u = r->hasParam("url", true) ? r->getParam("url", true)->value() : String("");
    char t[v3::otafetch::kUrlMax], chk[v3::otafetch::kUrlMax + 16];
    snprintf(t, sizeof(t), "%s", u.c_str());
    if (t[0] && (u.length() >= sizeof(t) || !v3::otafetch::joinUrl(t, "build.json", chk, sizeof(chk)))) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Indirizzo non valido: deve cominciare con https:// o http://\"}"); return; }
    if (t[0]) prefs.putString("otaurl", t); else prefs.remove("otaurl");
    otaLoadUrl(); otaInfo = v3::otafetch::BuildInfo();
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Indirizzo salvato.\"}");
  });
  webServer->on("/api/ota/applica", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (!otaMgr.stage || !otaMgr.stage->stagedValid()) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Non c'e' nessuna immagine valida da installare.\"}"); return; }
    otaMgr.applyReq = true; snprintf(otaMgr.msg, sizeof(otaMgr.msg), "Installazione in corso...");
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Installazione in corso: il nodo si riavvia da solo.\"}");
  });
  webServer->on("/api/ota/annulla", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!webAuth(r)) return;
    if (otaMgr.applying) { r->send(200, "application/json", "{\"ok\":false,\"msg\":\"Installazione in corso: non si puo' annullare.\"}"); return; }
    if (otaFetching) { otaDl.abort(); otaFetching = false; }
    if (otaMgr.stage) otaMgr.stage->reset();
    prefs.remove("otameta"); otaMgr.msg[0] = 0;
    r->send(200, "application/json", "{\"ok\":true,\"msg\":\"Annullato: appoggio svuotato.\"}");
  });
  webServer->onNotFound([](AsyncWebServerRequest* r) { r->send(404, "text/plain; charset=utf-8", "non trovato"); });
  webServer->begin();
  String host = String("vl3-") + call; host.replace("/N", ""); host.toLowerCase(); if (host == "vl3-") host = "vl3-nodo";
  if (MDNS.begin(host.c_str())) MDNS.addService("http", "tcp", 80);
  Serial.printf("[web] pagina di configurazione sulla rete di casa: http://%s/ (o http://%s.local/), utente volora, password %s\n", WiFi.localIP().toString().c_str(), host.c_str(), webPass);
}
// Autocontrollo del server web (18/12/2026: la pagina non rispondeva piu' mentre il Wi-Fi, il DNS e il ciclo andavano bene; la RAM era scesa a 9,8 kB di minimo). Ogni 60 s il nodo prova a collegarsi al proprio
// indirizzo, porta 80. Se non lo accetta: al 2° tentativo di fila riavvia il server web; al 4° (circa 4 minuti) si riavvia da solo, con il motivo.
static void webSelfCheck() {
  static uint32_t lastMs = 0; static uint8_t fails = 0;
  if (!webServer || WiFi.status() != WL_CONNECTED || WiFi.localIP() == IPAddress(0, 0, 0, 0)) { fails = 0; return; }
  if (millis() - lastMs < 60000) return;
  lastMs = millis();
  WiFiClient c;
  const bool ok = c.connect(WiFi.localIP(), 80, 2000);
  c.stop();
  if (ok) { if (fails) Serial.printf("[web] autocontrollo: il server accetta di nuovo le connessioni (dopo %u tentativi)\n", static_cast<unsigned>(fails)); fails = 0; return; }
  fails++;
  Serial.printf("[web] autocontrollo: il server NON accetta connessioni (%u di 4), heap libero %u, blocco %u, minimo %u; ultima richiesta: \"%s\" %u s fa\n", static_cast<unsigned>(fails), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), webLastUrl, static_cast<unsigned>((millis() - webLastMs) / 1000));
  if (fails == 2) { webServer->end(); delay(50); webServer->begin(); Serial.println("[web] server web riavviato"); }
  if (fails >= 4) rebootBecause("il server web non accetta connessioni da 4 minuti");
}
// Quando il minimo della RAM scende di almeno 2 kB si scrive cosa stava succedendo (ultima richiesta web, gradino radio, invio): trova chi mangia la memoria.
static void ramWatch() {
  static uint32_t lastMs = 0, lastMin = 0xFFFFFFFFu;
  if (millis() - lastMs < 500) return;
  lastMs = millis();
  const uint32_t mn = ESP.getMinFreeHeap();
  if (lastMin == 0xFFFFFFFFu) { lastMin = mn; return; }
  if (mn + 2000 <= lastMin) {
    Serial.printf("[RAM] il minimo e' sceso a %u byte (prima %u): heap libero %u, blocco %u; ultima richiesta web \"%s\" %u s fa; radio a R%d%s\n", static_cast<unsigned>(mn), static_cast<unsigned>(lastMin), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()),
                  webLastUrl, static_cast<unsigned>((millis() - webLastMs) / 1000), radio.rung(), (station && station->sending()) ? ", in invio" : "");
    lastMin = mn;
  }
}
static void webTick() {
  static uint32_t last = 0;
  if (!webServer && WiFi.status() == WL_CONNECTED && millis() - last > 3000) { last = millis(); webStart(); }
  webApply();
  webSelfCheck();
  ramWatch();
  if (webDeliverReq) {
    webDeliverReq = false;
    const v3::node::Shell::DeliverStart d = shell ? shell->deliverNow(webDeliverId, nowS()) : v3::node::Shell::DeliverStart::Busy;
    if (d == v3::node::Shell::DeliverStart::Started) { webDeliverMsg[0] = 0; Serial.printf("[web] invio a mano dell'oggetto %u a %s: avviso a R5, poi a R10\n", static_cast<unsigned>(webDeliverId), shell->manualFin()); }
    else { snprintf(webDeliverMsg, sizeof(webDeliverMsg), "%s", d == v3::node::Shell::DeliverStart::NoObject ? "L'oggetto non e' nell'archivio del nodo (dopo un riavvio il nodo non sa piu' a chi era destinato)." : d == v3::node::Shell::DeliverStart::NoRecipient ? "L'oggetto non ha una destinataria." : "Il nodo sta facendo altro (voce, ricezione o un'altra consegna): riprova fra poco."); Serial.printf("[web] consegna a mano rifiutata: %s\n", webDeliverMsg); }
  }
  if (webDropReq) {
    const v3::node::Shell::DropResult d = shell ? shell->dropObject(webDropId) : v3::node::Shell::DropResult::Busy;
    webDropRes = d == v3::node::Shell::DropResult::Dropped ? 1 : d == v3::node::Shell::DropResult::Busy ? 2 : 3;
    Serial.printf("[archivio] eliminazione a mano dell'oggetto %u: %s\n", static_cast<unsigned>(webDropId), webDropRes == 1 ? "fatta" : webDropRes == 2 ? "in uso, non toccato" : "non era nell'archivio, file tolto");
    webDropReq = false;
  }
  if ((photoTrimDue || (photoTrimRetryAt && static_cast<int32_t>(millis() - photoTrimRetryAt) >= 0)) && shell) { photoTrimDue = false; photoTrimRetryAt = 0; trimPhotos(); }
  if (idNowFlag) { idNowFlag = false; bool ok; Serial.printf("[web] identificativo a mano: %s\n", identifyNow(&ok)); }
}

// Wi-Fi: la logica della v2, copiata (lib/voicecore/wifi_retry.h, repeater_node.cpp; docs/prove.md della v2, 23/11/2026): un solo WiFi.begin() all'avvio e setAutoReconnect non bastano quando una rete
// manca all'avvio o sparisce e torna (hotspot del telefono: canale diverso, stato bloccato). Dopo 20 s dalla perdita (o dall'avvio, se non si e' mai collegato) e poi ogni 20 s si richiama begin() con le
// stesse credenziali; ogni 4 tentativi si spegne e riaccende anche la radio Wi-Fi. Non si smette mai. (11/12/2026: il nodo restava senza rete e senza dirlo.)
static volatile uint8_t gWifiLastReason = 0;
static void wifiWatchReasons() {
  WiFi.onEvent([](WiFiEvent_t ev, WiFiEventInfo_t info) { if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) gWifiLastReason = info.wifi_sta_disconnected.reason; });
}
static void wifiRetryNow(bool hard) {
  if (hard) { WiFi.disconnect(true, false); WiFi.mode(WIFI_OFF); delay(100); WiFi.mode(WIFI_STA); WiFi.setSleep(true); WiFi.setAutoReconnect(true); }       // con il Bluetooth acceso il modem sleep deve restare attivo (setSleep(false) fa abort: la v2 non ha il Bluetooth)
  else WiFi.disconnect(false, false);
  const String ss = prefs.getString("wssid", ""), pw = prefs.getString("wpass", "");
  WiFi.begin(ss.c_str(), pw.length() ? pw.c_str() : nullptr);          // come la v2: rete aperta = senza password
}
static const char* wifiReasonText(uint8_t r) {
  switch (r) {
    case 201: return "rete NON TROVATA (nome sbagliato, fuori portata, hotspot spento, o solo 5 GHz)";
    case 202: case 15: case 204: case 2: return "password RIFIUTATA";
    case 205: return "collegamento non riuscito";
    case 8: case 3: return "scollegato dal punto di accesso";
    default: return "";
  }
}
static void wifiWatch() {
  if (!wifiOn) return;
  static lcr::WifiRetrySchedule sched;
  static bool wasUp = false, hooked = false;
  if (!hooked) { hooked = true; wifiWatchReasons(); WiFi.setSleep(true); WiFi.setAutoReconnect(true); }
  const bool up = WiFi.status() == WL_CONNECTED;
  if (!up && !prefs.getString("wssid", "").length()) return;
  {                                                                      // guardiano (17/12/2026): un Wi-Fi VERO e' collegato E ha un indirizzo IP; da kWifiDeadS secondi senza, il nodo si riavvia da solo
    static uint32_t goodMs = 0; static bool inited = false; static bool warned = false;
    const bool real = up && WiFi.localIP() != IPAddress(0, 0, 0, 0);
    if (!inited) { inited = true; goodMs = millis(); }
    if (real) { goodMs = millis(); warned = false; }
    else {
      const uint32_t dead = millis() - goodMs;
      if (!warned && dead >= 120000) { warned = true; Serial.printf("[wifi] nessun Wi-Fi valido da %u s (%s): se dura fino a %u s il nodo si riavvia\n", static_cast<unsigned>(dead / 1000), up ? "collegato ma senza indirizzo IP" : "non collegato", static_cast<unsigned>(kWifiDeadS)); }
      if (dead >= kWifiDeadS * 1000UL && !otaFetching) { char w[96]; snprintf(w, sizeof w, "nessun Wi-Fi valido da %u s (%s)", static_cast<unsigned>(dead / 1000), up ? "collegato senza indirizzo IP" : "non collegato"); rebootBecause(w); }
    }
  }           // nessuna rete impostata: il Wi-Fi e' acceso solo per le misure
  if (up && !wasUp) Serial.printf("[wifi] collegato a %s, IP %s, RSSI %d dBm\n", prefs.getString("wssid", "").c_str(), WiFi.localIP().toString().c_str(), static_cast<int>(WiFi.RSSI()));
  if (!up && wasUp) Serial.printf("[wifi] PERSO (motivo %u): riprovo fra 20 s\n", static_cast<unsigned>(gWifiLastReason));
  wasUp = up;
  const lcr::WifiRetryAction wa = sched.tick(millis(), up);
  if (wa != lcr::WifiRetryAction::None) {
    Serial.printf("[wifi] ancora giu' da %u tentativi (ultimo motivo %u: %s): riprovo%s\n", sched.attempts(), static_cast<unsigned>(gWifiLastReason), wifiReasonText(gWifiLastReason)[0] ? wifiReasonText(gWifiLastReason) : "vedi il codice",
                  wa == lcr::WifiRetryAction::HardReset ? " dopo aver riavviato la radio Wi-Fi" : "");
    wifiRetryNow(wa == lcr::WifiRetryAction::HardReset);
  }
}

// Diario della negoziazione e delle sessioni dati del nodo (14/12/2026, dal log del CQ: il nodo stampava solo «radio a Rn» ogni 5 s e non si vedeva dove si fermava una sessione): gli stessi passi che la
// mobile scrive nel suo registro («invio: Provo R4 ...», «gradino Rn», «collegamento perso»), con l'ora in secondi. Solo in modo DATI, dopo station->poll().
static void nodeDataLog(double now) {
  static int rung = -1, seenDone = 0; static bool lost = false, seenNeg = false, rxOn = false;
  if (!station) return;
  const v3::img::Link& lk = station->link();
  if (lk.rung != rung) {
    rung = lk.rung;
    Serial.printf("[nodo %.1f] gradino R%d (%s)%s\n", now, rung, v3::kRungs[rung].lora ? "LoRa" : "FSK", station->sending() ? ", invio in corso" : "");
  }
  if (!station->sending()) seenNeg = false;
  else if (!seenNeg && station->negPeerKnown() && station->negHasLevel()) {
    seenNeg = true;
    const uint16_t m = station->negCommonMask(); char b[64] = ""; size_t n = 0;
    for (int r = 0; r < v3::kRungCount && n + 5 < sizeof(b); r++) if (m >> r & 1) n += snprintf(b + n, sizeof(b) - n, "R%d ", r);
    int best = -1; for (int r = 0; r < v3::kRungCount; r++) if ((m >> r & 1) && station->negLevel() - v3::sensitivityDbm(r) >= v3::img::kMarginUpDb) { best = r; break; }
    Serial.printf("[nodo %.1f] negoziazione: livello stimato %.0f dBm, gradini comuni: %s, il piu' veloce con 6 dB di margine: R%d\n", now, station->negLevel(), b, best);
  }
  { v3::img::PhaseView pv; char l1[40], l2[40]; while (station->popPhaseEvent(&pv)) { v3::img::phaseTexts(pv, l1, sizeof(l1), l2, sizeof(l2)); if (l1[0]) Serial.printf("[nodo %.1f] invio: %s%s%s\n", now, l1, l2[0] ? " - " : "", l2); } }
  if (lk.lost != lost) { lost = lk.lost; Serial.printf("[nodo %.1f] collegamento %s\n", now, lost ? "perso: ricerca" : "ritrovato"); }
  const v3::img::Receiver& rx = station->receiver();
  if (rx.receiving() != rxOn) { rxOn = rx.receiving(); Serial.printf("[nodo %.1f] ricezione %s (da %.*s, pezzi %d/%d)\n", now, rxOn ? "iniziata" : "ferma", static_cast<int>(rx.peerCallLen()), reinterpret_cast<const char*>(rx.peerCall()), rx.piecesHave(), rx.piecesOffered()); }
  if (rx.doneCount() < seenDone) seenDone = 0;
  if (rx.doneCount() != seenDone) { seenDone = rx.doneCount(); Serial.printf("[nodo %.1f] ricezione finita: %s, %u byte\n", now, rx.doneOk() ? "ok" : "NON riuscita", static_cast<unsigned>(rx.doneBytes())); }
}

static v3::LoopStat loopStat;                       // giri del loop: massimo, medio, lenti (stampato ogni 60 s)
static void loopStatPrint() {
  const bool wf = WiFi.status() == WL_CONNECTED;
  Serial.printf("[misura] ciclo: massimo %u ms, medio %u us, giri oltre 50 ms %u su %u; heap libero %u, minimo %u, blocco massimo %u; Wi-Fi %s%s (RSSI %d dBm), pagina http://%s/\n", static_cast<unsigned>(loopStat.maxUs() / 1000), static_cast<unsigned>(loopStat.avgUs()),
                static_cast<unsigned>(loopStat.slow()), static_cast<unsigned>(loopStat.count()), static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()),
                wf ? "collegato, IP " : "NON collegato", wf ? WiFi.localIP().toString().c_str() : "", wf ? static_cast<int>(WiFi.RSSI()) : 0, wf ? WiFi.localIP().toString().c_str() : "-");
  loopStat.reset();
}
void loop() {
  const uint32_t loopT0 = micros();
  wdtFeed();
  { static bool pilaDetta = false; if (!pilaDetta && millis() > 60000) { pilaDetta = true; Serial.printf("[misura] pila del ciclo principale: minimo libero visto %u byte\n", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t))); } }
  static char line[256];
  static int n = 0;
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') { line[n] = 0; n = 0; handleLine(line); }
    else if (n < static_cast<int>(sizeof(line)) - 1) line[n++] = c;
  }
  if (restartAtMs && static_cast<int32_t>(millis() - restartAtMs) >= 0) { Serial.flush(); ESP.restart(); }
  radioLoop();
  wifiWatch();
  ntpWatch();
  otaTick();
  webTick();
  if (shell && call[0]) shell->step(nowS());                           // il guscio gira solo con il nominativo impostato
  updateOled();
  loopStat.add(micros() - loopT0);                                                  // durata del giro senza la pausa
  { static uint32_t lastRamMs = 0; if (millis() - lastRamMs >= 10000) { lastRamMs = millis(); if (ESP.getMaxAllocHeap() < 16384 || ESP.getFreeHeap() < 30000) Serial.printf("[RAM] ATTENZIONE: heap libero %u, blocco massimo %u, minimo %u\n", static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()), static_cast<unsigned>(ESP.getMinFreeHeap())); } }
  { static uint32_t lastStatMs = 0; if (millis() - lastStatMs >= 60000) { lastStatMs = millis(); loopStatPrint(); } }
  delay(2);
}
