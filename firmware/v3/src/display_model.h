// Cosa mostrare sull'OLED SSD1306 128x64 della scheda mobile V3: il MODELLO delle schermate, senza dipendenze dalla scheda, provato sul PC (tests/test_display.cpp).
// Fedele alla v2 (third_party/VoLoRa-v2/src/ui.cpp, docs/display.md): stessa struttura (riga 1 nominativo e frequenza, lettera del modo in alto a destra, linea a y=10,
// riga grande a y=16, righe piccole a y=38 e 47, ultima riga a y=56 con a destra la batteria "(Batt=4.12V)"), stesso testo grande (10 caratteri, oltre passa al piccolo),
// stesse barre di avanzamento, righe di al massimo 21 caratteri.  Cosa cambia per il V3: niente PTT e volume (si manda dal telefono), quindi l'ultima riga a sinistra dice
// gradino e potenza ("R10 17dBm") e al posto della lettera del profilo (S/R/M/D/T) c'e' la lettera del livello di potenza: V normale, B BOOST, I IOF MODE.
// STUDIO: mai visto su un OLED vero.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "battery_info.h"

namespace v3 {
namespace disp {

constexpr int kCols = 21;                                  // caratteri per riga a testo piccolo (6 px l'uno)
constexpr int kBigCols = 10;                               // a testo grande (12 px) ne entrano 10
constexpr uint32_t kLastShownMs = 20000;                   // "Ultimo ..." resta a schermo dopo una ricezione
constexpr uint32_t kNoticeMs = 4000;

enum class Power { Normal, Boost, Iof };

// Disposizione dello schermo (27/11/2026): l'autore ha scelto la B; la A e la C sono CONSERVATE per poterle riprendere o modificare (docs/display-v3.md, docs/images/display-v3-esempi.png).
//  A: lettera V (normale) / B / I in alto a destra; in basso a sinistra "R10 17dBm" al posto di "Vol"; riga libera a riposo: posizione o stato del GPS.
//  B: la v2 intatta: lettera S (B / I con BOOST / IOF MODE), "Vol 7/10" fisso; gradino, potenza e posizione sulla riga libera a riposo.   <- scelta, predefinita
//  C: nessuna lettera in condizioni normali (B / I con BOOST / IOF MODE), "R10 17dBm" in basso al posto di "Vol"; riga libera come la A.
enum class Layout { A, B, C };
enum class Kind { Normal, Pairing, Message, Menu, Info };
// Voce diretta fra due mobili (03/12/2026): fasi dello schermo durante la chiamata e la conversazione (docs/voce-diretta-portata.md)
enum class Voice : uint8_t { None, Calling, Found, Connected, NoReply, Idle };      // Idle: modo Voce V3 in attesa di una chiamata (05/12/2026)

struct Input {
  const char* call = "";
  double freqMhz = 433.475;
  int rung = 10;
  bool linkLost = false;
  Power power = Power::Normal;
  Layout layout = Layout::B;                              // disposizione dello schermo (vedi sopra)
  int powerDbm = 17;
  bool radioOk = true;
  bool noCall = false;                                    // nominativo non impostato: la scheda non trasmette
  // telefono
  bool bleConnected = false;                              // telefono collegato (Bluetooth o Wi-Fi della scheda)
  // schermata di collegamento (telefono non collegato): riga in alto, segreto in carattere doppio (codice Bluetooth a 6 cifre o password Wi-Fi a 8), riga in basso
  const char* pairTop = "Collega il telefono";
  const char* pairSecret = "";
  const char* pairBottom = "VoLoRa-V3";
  bool hasPos = false;
  char posText[8] = "";
  // GPS (T-Beam): acceso, fix, satelliti
  bool gpsEnabled = false, gpsFix = false;
  int gpsSats = 0;
  // distanza dal mittente dell'oggetto in arrivo e dall'ultimo ricevuto ("12.3km"), vuota se non nota
  char distText[12] = "";
  char lastDistText[12] = "";
  // invio dal telefono
  bool sending = false;
  int sendPct = 0;
  uint8_t sendKind = 0;                                    // 0 testo, 1 file, 2 immagine
  char sendL1[24] = "", sendL2[24] = "";                   // fase dell'invio (negoziazione, prova, trasferimento) e dettaglio, scritte dal guscio (04/12/2026); vuote: schermata di prima
  // ricezione dalla radio
  bool receiving = false;
  const char* rxCall = "";
  int rxPct = 0;
  double rssi = 0, snr = 0;
  // ultimo oggetto ricevuto
  bool haveLast = false;
  const char* lastCall = "";
  uint32_t lastBytes = 0;
  bool lastOk = true;
  uint32_t lastAgoMs = 0;
  // voce diretta: il tempo che scorre, il nominativo che appare, il modo dei due versi (modi 0 = 3200, 1 = 1200, 2 = 700C)
  Voice voice = Voice::None;
  const char* voicePeer = "";             // nominativo del corrispondente (chiamato; poi quello che ha risposto)
  char voiceLoc[8] = "";                  // locatore del corrispondente, noto dopo la risposta
  char voiceDist[12] = "";                // distanza ("2.1km")
  int voiceElapsedS = 0;                  // secondi dall'inizio della chiamata
  int voiceEstS = 13;                     // durata stimata della negoziazione con 3 PROBE (barra)
  int voicePhasePct = 0;                  // avanzamento della negoziazione 0-100: trovato 30, misura da 30 a 80 (un terzo per PROBE), scelta 90
  int voiceMarginDb = 0;                  // margine del collegamento sul modo in uso (per le barre)
  int voiceTxMode = 0, voiceRxMode = 0;
  int voiceLossPct = 0;
  int voiceSessionS = 0;                  // durata della conversazione
  int voiceSilenceS = 0;                  // secondi dall'ultimo pacchetto sentito
  uint8_t voiceTalk = 0;                  // in conversazione: 0 nessuno parla, 1 parlo io (TX), 2 parla l'altra (RX)
  bool voicePeerLeft = false;             // l'altra mobile ha chiuso (ESCI): resto dove sono finche' non esco io
  // voce V2 (firmware con voce, 03/12/2026): schermate della v2 (docs/display.md) con la lettera del profilo e il volume veri. voxOn = false: firmware senza voce, tutto come prima.
  bool voxOn = false;
  enum class Vox : uint8_t { Idle, Rx, Tx } vox = Vox::Idle;
  char voxProfile = 'S';                  // S: la voce V2 (Standard), l'unica modalita' della v2 rimasta
  int volume = -1;                        // 1-10; -1 = segnaposto fisso
  bool dataHold = false;                  // la radio e' sul canale dati V3 (in attesa): la voce V2 non e' in ascolto
  const char* voxCall = "";               // chi sta trasmettendo in voce (RX)
  int voxRssi = 0; double voxSnr = 0;
  int voxTxS = 0, voxMaxS = 30;           // secondi di trasmissione e limite del turno
  bool voxHaveLast = false, voxVia = false, voxBeacon = false;
  const char* voxLastCall = "";
  uint32_t voxLost = 0, voxRecovered = 0;
  char voxDist[12] = "";                  // distanza dall'altra stazione ("12.3km")
  const char* voxWarn = "";               // avviso della voce (STAI RICEVENDO, CANALE OCCUPATO...)
  // dialogo in voce prima dei dati V3 (data_request.h): 0 nessuno, 1 chiedo io (aspetto la risposta), 2 mi chiedono (PTT = SI, volume = NO), 3 avviso CQ ricevuto, 4 avviso CQ mandato (passo ai dati tra poco)
  uint8_t voxDlg = 0;
  char voxDlgPeer[14] = "", voxDlgWhat[16] = "";
  int voxDlgSecs = 0;
  uint8_t voxDlgKind = 0;                 // 0 dati V3, 1 diretta standard, 2 voce diretta V3
  uint8_t voxMsg = 0;                     // messaggio in casella: 1 vocale, 2 testo
  const char* voxText = "";               // testo del messaggio (profilo Messaggio, 2 righe da 21 caratteri)
  // avviso a tempo (CONSEGNATO, FALLITO...), vuoto = nessuno
  const char* notice = "";
  bool modeDati = false;                  // firmware con la voce V2 in modo Dati (voce spenta): la schermata a riposo lo dice
  float batteryV = -1.0f;
};

struct Screen {
  Kind kind = Kind::Normal;
  char head[24] = "";            // riga 1: nominativo e frequenza
  char badge = 'V';              // lettera in alto a destra
  char big[24] = "";             // riga grande (a y=16)
  bool bigFits = true;           // false: va a testo piccolo
  char l38[24] = "", l47[24] = "";
  int bar = -1;                  // barra di avanzamento sulla riga 47 (0-100), -1 nessuna
  char code[12] = "";            // schermata di collegamento: codice Bluetooth a 6 cifre o password Wi-Fi a 8
  char name[24] = "";            // nome Bluetooth
  char left[12] = "";            // ultima riga a sinistra
  char batt[20] = "";            // ultima riga a destra
  bool lowBatt = false;
  char footer[24] = "";          // schermata a messaggio: riga in basso (y=52); menu: istruzioni (y=57)
  char rows[5][24] = {"", "", "", "", ""};   // menu: righe di testo piccolo da y=12, una ogni 9 punti
  int rowSel = -1;               // menu: riga scelta (in negativo), -1 nessuna
  bool operator==(const Screen& o) const { return std::memcmp(this, &o, sizeof(Screen)) == 0; }
};

inline void put(char* dst, size_t cap, const char* s) { std::snprintf(dst, cap, "%.*s", kCols, s); }

inline const char* kindName(uint8_t k) { return k == 0 ? "testo" : k == 1 ? "file" : "immagine"; }

// Lettera in alto a destra, scelta B (27/11/2026): quella della v2 (S = Standard) in condizioni normali; con BOOST o IOF MODE la lettera cambia (B, I) per far vedere il livello a rischio,
// come la v2 cambia la lettera in T durante l'escursione MeshCom. Nel V3 mobile non ci sono profili: la S e' fissa.
inline char badgeFor(Power p, Layout l = Layout::B) { return p == Power::Iof ? 'I' : p == Power::Boost ? 'B' : l == Layout::A ? 'V' : l == Layout::C ? '\0' : 'S'; }
// modi 0 = 3200 a R5 (S, la V2), 1 = 1200, 2 = 700C, 3 e 4 = G.711 a 64 kbit/s (R1 e R0, alta qualita')
inline const char* voiceModeName(int m) { return m == 0 ? "3200" : m == 1 ? "1200" : m == 2 ? "700C" : "G711"; }
// Quattro barre dal margine in dB: meno di 3 dB una, meno di 6 due, meno di 10 tre, altrimenti quattro
inline void signalBars(int marginDb, char* out /* 5 byte */) {
  const int n = marginDb < 3 ? 1 : marginDb < 6 ? 2 : marginDb < 10 ? 3 : 4;
  for (int i = 0; i < 4; i++) out[i] = i < n ? '#' : '.';
  out[4] = 0;
}
constexpr int kVolumePlaceholder = 7;        // "Vol 7/10" come la v2: nel V3 non c'e' audio, il valore e' fisso (segnaposto fino alla voce)

// Glifi 10x9 della lettera in alto a destra (stile della v2: tratti da 2 punti)
inline const char* const* glyph(char b) {
  static const char* const kV[9] = {"XX......XX", "XX......XX", "XX......XX", "XXX....XXX", ".XX....XX.", ".XXX..XXX.", "..XX..XX..", "...XXXX...", "....XX...."};      // variante A
  static const char* const kS[9] = {".XXXXXXXX.", "XXXXXXXXXX", "XX........", "XXXXXXXX..", ".XXXXXXXX.", "..XXXXXXXX", "........XX", "XXXXXXXXXX", ".XXXXXXXX."};      // v2
  static const char* const kB[9] = {"XXXXXXXX..", "XXXXXXXXX.", "XX.....XXX", "XXXXXXXXX.", "XXXXXXXX..", "XX.....XXX", "XX.....XXX", "XXXXXXXXX.", "XXXXXXXX.."};
  static const char* const kD[9] = {"XXXXXXXX..", "XXXXXXXXX.", "XX.....XXX", "XX.....XXX", "XX.....XXX", "XX.....XXX", "XX.....XXX", "XXXXXXXXX.", "XXXXXXXX.."};      // D: voce diretta
  static const char* const kI[9] = {"XXXXXXXXXX", "XXXXXXXXXX", "....XX....", "....XX....", "....XX....", "....XX....", "....XX....", "XXXXXXXXXX", "XXXXXXXXXX"};
  static const char* const kN[9] = {"XX......XX", "XXX.....XX", "XXXX....XX", "XX.XX...XX", "XX..XX..XX", "XX...XX.XX", "XX....XXXX", "XX.....XXX", "XX......XX"};     // N = NODO (06/12/2026)
  return b == 'B' ? kB : b == 'I' ? kI : b == 'V' ? kV : b == 'D' ? kD : b == 'N' ? kN : kS;
}

inline void bottom(Screen* s, const Input& in) {
  if (in.layout == Layout::B) std::snprintf(s->left, sizeof(s->left), "Vol %d/10", in.volume >= 1 ? in.volume : kVolumePlaceholder);          // come la v2 (8 caratteri: la batteria occupa gli altri 12)
  else std::snprintf(s->left, sizeof(s->left), "R%d %ddBm", in.rung, in.powerDbm);                                  // A e C: gradino e potenza al posto di Vol (9 caratteri: la riga e' piena)
  formatBatteryText(s->batt, sizeof(s->batt), in.batteryV);
  s->lowBatt = isLowBattery(in.batteryV);
}

// Voce diretta (03/12/2026). Chiamata: "CERCO..." e il tempo che scorre con la barra; appena risponde appare il NOMINATIVO a caratteri grandi con locatore e distanza, e le barre del segnale;
// poi la conversazione: nominativo, modo dei due versi, perdita e livello, durata. In alto "VOCE DIRETTA" e, a conversazione stabilita, "V2 OFF": la V2 non e' in ascolto.
inline void buildVoice(const Input& in, Screen* s) {
  char b[40], bars[5];
  s->badge = 'D';
  signalBars(in.voiceMarginDb, bars);
  const char* peer = in.voicePeer[0] ? in.voicePeer : "-";
  if (in.voice == Voice::Calling) {
    put(s->head, sizeof(s->head), "VOCE DIRETTA");
    std::snprintf(s->big, sizeof(s->big), "CERCO...");
    std::snprintf(b, sizeof(b), "Chiamo %.12s", peer);
    put(s->l38, sizeof(s->l38), b);
    const int est = in.voiceEstS > 0 ? in.voiceEstS : 14;
    int p = 100 * in.voiceElapsedS / est;
    s->bar = p > 95 ? 95 : p;                                   // non arriva a 100 finche' non risponde
    std::snprintf(s->left, sizeof(s->left), "%d s", in.voiceElapsedS);
  } else if (in.voice == Voice::Found) {
    put(s->head, sizeof(s->head), "VOCE DIRETTA");
    std::snprintf(s->big, sizeof(s->big), "%.12s", peer);
    if (in.voiceLoc[0] && in.voiceDist[0]) std::snprintf(b, sizeof(b), "%.6s %.8s", in.voiceLoc, in.voiceDist);
    else if (in.voiceLoc[0]) std::snprintf(b, sizeof(b), "%.6s", in.voiceLoc);
    else std::snprintf(b, sizeof(b), "Trovato");
    put(s->l38, sizeof(s->l38), b);
    s->bar = in.voicePhasePct < 0 ? 0 : in.voicePhasePct > 100 ? 100 : in.voicePhasePct;
    std::snprintf(s->left, sizeof(s->left), "%ds %s", in.voiceElapsedS, bars);
  } else if (in.voice == Voice::Idle) {
    put(s->head, sizeof(s->head), "VOCE V3");
    std::snprintf(s->big, sizeof(s->big), "ASCOLTO");
    put(s->l38, sizeof(s->l38), "Attendo una chiamata");
    put(s->l47, sizeof(s->l47), in.voicePeer[0] ? "Menu: Chiama l'ultimo" : "Menu: Passa alla VOCE");
  } else if (in.voice == Voice::Connected) {
    put(s->head, sizeof(s->head), "VOCE DIRETTA V2 OFF");
    if (in.voiceTalk == 1) std::snprintf(s->big, sizeof(s->big), "TX %.9s", in.call[0] ? in.call : "-");
    else if (in.voiceTalk == 2) std::snprintf(s->big, sizeof(s->big), "RX %.9s", peer);
    else std::snprintf(s->big, sizeof(s->big), "%.12s", peer);
    std::snprintf(b, sizeof(b), "TX%s RX%s", voiceModeName(in.voiceTxMode), voiceModeName(in.voiceRxMode));
    put(s->l38, sizeof(s->l38), b);
    if (in.voicePeerLeft) std::snprintf(b, sizeof(b), "%.8s ha chiuso", peer);
    else if (in.voiceSilenceS >= 10) std::snprintf(b, sizeof(b), "Nessun segnale %ds", in.voiceSilenceS);
    else std::snprintf(b, sizeof(b), "Perd %d%%  Liv %s", in.voiceLossPct, bars);
    put(s->l47, sizeof(s->l47), b);
    std::snprintf(s->left, sizeof(s->left), "DIR %02d:%02d", in.voiceSessionS / 60 % 100, in.voiceSessionS % 60);
  } else {                                                       // nessuna risposta
    put(s->head, sizeof(s->head), "VOCE DIRETTA");
    std::snprintf(s->big, sizeof(s->big), "NESSUNA");
    std::snprintf(b, sizeof(b), "risposta da %.8s", peer);
    put(s->l38, sizeof(s->l38), b);
    put(s->l47, sizeof(s->l47), "Torno alla V2");
  }
}

// Voce V2 (03/12/2026), come ui.cpp della v2: ASCOLTO / RX nominativo / TX nominativo, "Ultimo ..." con frame persi e recuperati, avvisi. La riga libera a riposo porta il V3 (potenza e posizione).
inline void buildVox(const Input& in, Screen* s) {
  char b[48];
  if (in.power == Power::Normal) s->badge = in.voxProfile;                        // lettera del profilo; con BOOST o IOF MODE restano B e I (livello a rischio)
  if (in.vox == Input::Vox::Rx) {
    std::snprintf(s->big, sizeof(s->big), "RX %s", in.voxCall[0] ? in.voxCall : "...");
    std::snprintf(b, sizeof(b), "RSSI %d  SNR %.1f", in.voxRssi, in.voxSnr);
    put(s->l38, sizeof(s->l38), b);
    if (in.voxDist[0]) { std::snprintf(b, sizeof(b), "Distanza %s", in.voxDist); put(s->l47, sizeof(s->l47), b); }
  } else if (in.vox == Input::Vox::Tx) {
    std::snprintf(s->big, sizeof(s->big), "TX %s", in.call[0] ? in.call : "-");
    std::snprintf(b, sizeof(b), "Trasmissione %d/%d s", in.voxTxS, in.voxMaxS);
    put(s->l38, sizeof(s->l38), b);
  } else if (in.voxDlg != 0) {                                                         // dialogo in voce: richiesta di dati V3
    char peer[14]; std::snprintf(peer, sizeof(peer), "%.12s", in.voxDlgPeer[0] ? in.voxDlgPeer : "-");
    if (in.voxDlg == 2) { std::snprintf(s->big, sizeof(s->big), "%s", in.voxDlgKind == 1 ? "DIRETTA?" : in.voxDlgKind == 2 ? "VOCE V3?" : "DATI V3?"); std::snprintf(b, sizeof(b), "%s: %s", peer, in.voxDlgWhat); put(s->l38, sizeof(s->l38), b); std::snprintf(b, sizeof(b), "PTT=SI VOL=NO %2ds", in.voxDlgSecs); put(s->l47, sizeof(s->l47), b); }
    else if (in.voxDlg == 3) { std::snprintf(s->big, sizeof(s->big), "%s", in.voxDlgKind == 1 ? "CQ DIRETTA" : in.voxDlgKind == 2 ? "CQ VOCE V3" : "CQ DATI"); std::snprintf(b, sizeof(b), "%s: %s", peer, in.voxDlgWhat); put(s->l38, sizeof(s->l38), b); std::snprintf(b, sizeof(b), "PTT=SI VOL=NO %2ds", in.voxDlgSecs); put(s->l47, sizeof(s->l47), b); }
    else if (in.voxDlg == 4) { std::snprintf(s->big, sizeof(s->big), "AVVISO CQ"); if (in.voxDlgKind == 0) std::snprintf(b, sizeof(b), "%s: dati tra %ds", in.voxDlgWhat, in.voxDlgSecs); else std::snprintf(b, sizeof(b), "%s tra %ds", in.voxDlgWhat, in.voxDlgSecs); put(s->l38, sizeof(s->l38), b); put(s->l47, sizeof(s->l47), in.voxDlgKind == 0 ? "Resto in voce" : "Chi accetta passa"); }
    else { std::snprintf(s->big, sizeof(s->big), "CHIEDO"); std::snprintf(b, sizeof(b), "a %s: %s", peer, in.voxDlgWhat); put(s->l38, sizeof(s->l38), b); std::snprintf(b, sizeof(b), "Attendo risposta %ds", in.voxDlgSecs); put(s->l47, sizeof(s->l47), b); }
  } else if (in.voxMsg == 1) {                                                        // messaggio vocale in casella (profilo Messaggio)
    std::snprintf(s->big, sizeof(s->big), "MESSAGGIO");
    put(s->l38, sizeof(s->l38), "Premi PTT: ascolta");
  } else if (in.voxMsg == 2) {                                                        // testo in casella: le prime due righe
    std::snprintf(s->big, sizeof(s->big), "TESTO");
    std::snprintf(b, sizeof(b), "%.21s", in.voxText);
    put(s->l38, sizeof(s->l38), b);
    if (std::strlen(in.voxText) > 21) { std::snprintf(b, sizeof(b), "%.21s", in.voxText + 21); put(s->l47, sizeof(s->l47), b); }
  } else if (in.dataHold) {                                                          // radio sul canale dati V3, in attesa
    std::snprintf(s->big, sizeof(s->big), "DATI V3");
    put(s->l38, sizeof(s->l38), "V2 non in ascolto");
    std::snprintf(b, sizeof(b), "R%d  PTT = voce", in.rung);
    put(s->l47, sizeof(s->l47), b);
  } else {
    std::snprintf(s->big, sizeof(s->big), "ASCOLTO");
    if (in.voxHaveLast) {
      int n = std::snprintf(b, sizeof(b), "Ultimo %s%s", in.voxLastCall[0] ? in.voxLastCall : "-", in.voxBeacon ? " ID" : (in.voxVia ? " via RPT" : ""));
      if (in.voxDist[0] && n > 0 && n + 1 + static_cast<int>(std::strlen(in.voxDist)) <= kCols) std::snprintf(b + n, sizeof(b) - n, " %s", in.voxDist);
      put(s->l38, sizeof(s->l38), b);
      if (in.voxBeacon) std::snprintf(b, sizeof(b), "RSSI %d  SNR %.1f", in.voxRssi, in.voxSnr);
      else std::snprintf(b, sizeof(b), "persi %lu  recup. %lu", static_cast<unsigned long>(in.voxLost), static_cast<unsigned long>(in.voxRecovered));
      put(s->l47, sizeof(s->l47), b);
    } else {
      put(s->l38, sizeof(s->l38), "Premi PTT per parlare");
      char pos[16];
      if (in.gpsEnabled) { if (in.gpsFix) std::snprintf(pos, sizeof(pos), "GPS %dsat", in.gpsSats); else std::snprintf(pos, sizeof(pos), "GPS --"); }
      else if (in.hasPos) std::snprintf(pos, sizeof(pos), "Pos %s", in.posText);
      else std::snprintf(pos, sizeof(pos), "Pos --");
      std::snprintf(b, sizeof(b), "V2 %ddBm  %s", in.powerDbm, pos);                  // riga libera a riposo: il V3 si aggiunge dove c'e' posto (scelta B)
      put(s->l47, sizeof(s->l47), b);
    }
  }
  if (in.voxWarn[0]) put(s->l38, sizeof(s->l38), in.voxWarn);                       // come la v2: l'avviso prende la riga 38
}

// Schermata normale o di accoppiamento, secondo lo stato
inline void build(const Input& in, Screen* s) {
  *s = Screen();
  std::snprintf(s->head, sizeof(s->head), "%.8s %.3fMHz", in.call[0] ? in.call : "-", in.freqMhz);
  s->badge = badgeFor(in.power, in.layout);
  bottom(s, in);
  char b[40];
  if (!in.radioOk) {                                        // errore all'avvio: come la v2, "ERRORE" e il nome del blocco
    std::snprintf(s->big, sizeof(s->big), "ERRORE");
    put(s->l38, sizeof(s->l38), "radio");
    return;
  }
  if (in.noCall) {                                          // come la v2 con N0CALL: "SOLO RX" e "Imposta il nominativo"
    std::snprintf(s->big, sizeof(s->big), "SOLO RX");
    put(s->l38, sizeof(s->l38), "Imposta il nominativo");
    std::snprintf(b, sizeof(b), "Codice %.8s", in.pairSecret);
    put(s->l47, sizeof(s->l47), b);
  } else if (in.voice != Voice::None) {
    buildVoice(in, s);
  } else if (in.voxOn && !in.sending && !in.receiving) {   // voce V2: ha la precedenza sullo schermo di collegamento del telefono
    buildVox(in, s);
  } else if (in.sending) {
    std::snprintf(s->big, sizeof(s->big), "INVIO");
    if (in.linkLost) put(s->l38, sizeof(s->l38), "Cerco il collegamento");
    else if (in.sendL1[0]) { put(s->l38, sizeof(s->l38), in.sendL1); if (in.sendL2[0]) put(s->l47, sizeof(s->l47), in.sendL2); }     // fase e gradino: negoziazione e invio si vedono
    else if (in.sendPct <= 0) put(s->l38, sizeof(s->l38), "Trasmetto messaggio");
    else { std::snprintf(b, sizeof(b), "Invio %s %d%%", kindName(in.sendKind), in.sendPct); put(s->l38, sizeof(s->l38), b); }
    if (in.sendPct > 0 && !in.linkLost) s->bar = in.sendPct > 100 ? 100 : in.sendPct;
  } else if (in.receiving) {
    std::snprintf(s->big, sizeof(s->big), "RX %s", in.rxCall[0] ? in.rxCall : "...");
    if (in.rxPct > 0) std::snprintf(b, sizeof(b), "Ricevo messaggio %d%%", in.rxPct > 100 ? 100 : in.rxPct);
    else std::snprintf(b, sizeof(b), "Ricevo il messaggio");
    put(s->l38, sizeof(s->l38), b);
    if (in.distText[0]) std::snprintf(b, sizeof(b), "%s  RSSI %d", in.distText, static_cast<int>(std::lround(in.rssi)));   // come la v2 col messaggio: distanza e RSSI
    else std::snprintf(b, sizeof(b), "RSSI %d  SNR %.1f", static_cast<int>(std::lround(in.rssi)), in.snr);
    put(s->l47, sizeof(s->l47), b);
  } else if (!in.bleConnected) {                            // senza telefono la scheda non puo' mandare ne' accettare: serve il codice per collegarlo
    s->kind = Kind::Pairing;
    std::snprintf(s->code, sizeof(s->code), "%.8s", in.pairSecret);
    put(s->name, sizeof(s->name), in.pairBottom);
    put(s->l38, sizeof(s->l38), in.pairTop);
  } else {
    std::snprintf(s->big, sizeof(s->big), "ASCOLTO");
    if (in.haveLast && in.lastAgoMs < kLastShownMs) {
      int n = std::snprintf(b, sizeof(b), "Ultimo %s%s", in.lastCall[0] ? in.lastCall : "-", in.lastOk ? "" : " ERR");
      if (in.lastDistText[0] && n > 0 && n + 1 + static_cast<int>(std::strlen(in.lastDistText)) <= kCols) std::snprintf(b + n, sizeof(b) - n, " %s", in.lastDistText);   // la distanza solo se la riga resta nei 21 caratteri
      put(s->l38, sizeof(s->l38), b);
      std::snprintf(b, sizeof(b), "%lu byte CRC %s", static_cast<unsigned long>(in.lastBytes), in.lastOk ? "ok" : "NO");
      put(s->l47, sizeof(s->l47), b);
    } else {
      put(s->l38, sizeof(s->l38), in.modeDati ? "DATI - telefono ok" : "Telefono collegato");
      if (in.layout == Layout::B) {
        // riga libera a riposo (scelta B): gradino e potenza del V3, poi la posizione o lo stato del GPS (la v2 mostrava lo stato del GPS)
        char pos[16];
        if (in.gpsEnabled) { if (in.gpsFix) std::snprintf(pos, sizeof(pos), "GPS %dsat", in.gpsSats); else std::snprintf(pos, sizeof(pos), "GPS --"); }
        else if (in.hasPos) std::snprintf(pos, sizeof(pos), "Pos %s", in.posText);
        else std::snprintf(pos, sizeof(pos), "Pos --");
        std::snprintf(b, sizeof(b), "R%d %ddBm  %s", in.rung, in.powerDbm, pos);
        put(s->l47, sizeof(s->l47), b);
      } else {                                              // A e C: come la v2, stato del GPS o posizione sulla riga libera (il gradino sta in basso)
        if (in.gpsEnabled) {
          if (in.gpsFix) { std::snprintf(b, sizeof(b), "GPS fix, %d satelliti", in.gpsSats); put(s->l47, sizeof(s->l47), b); }
          else put(s->l47, sizeof(s->l47), "GPS cerco satelliti");
        } else if (in.hasPos) { std::snprintf(b, sizeof(b), "Pos %s", in.posText); put(s->l47, sizeof(s->l47), b); }
        else put(s->l47, sizeof(s->l47), "Manca la posizione");
      }
    }
  }
  s->bigFits = std::strlen(s->big) <= static_cast<size_t>(kBigCols);
  if (in.notice[0] && s->kind == Kind::Normal) put(s->l38, sizeof(s->l38), in.notice);
}

// Schermata di avvio come la v2: nominativo, "AVVIO" grande e "fw <versione>" in basso (se piu' lunga di 18 caratteri si mostra la coda, che ha il codice del commit)
inline void buildStartup(const char* call, const char* version, Screen* s) {
  *s = Screen();
  s->kind = Kind::Message;
  put(s->head, sizeof(s->head), call[0] ? call : "-");
  std::snprintf(s->big, sizeof(s->big), "AVVIO");
  const size_t vl = std::strlen(version);
  char b[40];
  std::snprintf(b, sizeof(b), "fw %s", vl > 18 ? version + (vl - 18) : version);
  put(s->footer, sizeof(s->footer), b);
}

// Menu a bordo, come drawMenu della v2: cinque righe da 9 punti sotto l'intestazione, "* voce" (l'asterisco segna la voce in uso), " (presto)" per le voci non disponibili, la voce scelta in negativo;
// con piu' voci la finestra scorre e la scelta resta visibile. In basso le istruzioni (v2: "PTT=avanti  VOL=ok").
inline void buildMenu(const Input& in, const char* const* labels, const bool* enabled, const uint8_t* ids, size_t count, size_t selected, uint8_t currentId, Screen* s) {
  *s = Screen();
  s->kind = Kind::Menu;
  std::snprintf(s->head, sizeof(s->head), "%.8s %.3fMHz", in.call[0] ? in.call : "-", in.freqMhz);
  s->badge = badgeFor(in.power, in.layout);
  constexpr size_t kRows = 5;
  const size_t first = selected >= kRows ? selected - (kRows - 1) : 0;
  for (size_t i = first; i < count && i < first + kRows; i++) {
    char b[48];
    std::snprintf(b, sizeof(b), "%c %s%s", ids[i] == currentId ? '*' : ' ', labels[i], enabled[i] ? "" : " (presto)");
    put(s->rows[i - first], sizeof(s->rows[0]), b);
    if (i == selected) s->rowSel = static_cast<int>(i - first);
  }
  put(s->footer, sizeof(s->footer), "PTT=avanti  VOL=ok");
}

// Schermata "Informazioni" (voce V3 del menu): cinque righe fisse da 21 caratteri
inline void buildInfo(const Input& in, const char* l1, const char* l2, const char* l3, const char* l4, const char* l5, Screen* s) {
  *s = Screen();
  s->kind = Kind::Info;
  std::snprintf(s->head, sizeof(s->head), "%.8s %.3fMHz", in.call[0] ? in.call : "-", in.freqMhz);
  s->badge = badgeFor(in.power, in.layout);
  const char* l[5] = {l1, l2, l3, l4, l5};
  for (int i = 0; i < 5; i++) put(s->rows[i], sizeof(s->rows[0]), l[i] ? l[i] : "");
}

}  // namespace disp
}  // namespace v3
