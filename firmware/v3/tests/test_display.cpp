// Prova del MODELLO del display (src/display_model.h, src/battery_info.h) sul PC: ogni schermata sta nelle regole dell'OLED della v2 (righe da 21 caratteri,
// testo grande da 10, niente ritorni a capo) e dice quello che deve dire. Stampa le schermate come testo (un mockup per chi non ha la scheda).
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/display_model.h"

using namespace v3;
using namespace v3::disp;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void dump(const char* title, const Screen& s) {
  std::printf("--- %s\n", title);
  if (s.kind == Kind::Message) { std::printf("| %-21s |\n| %-21s | (grande)\n| %-21s |\n", s.head, s.big, s.footer); return; }
  std::printf("| %-21s |%c %s\n", s.head, s.badge, s.tag);
  if (s.kind == Kind::Pairing) { std::printf("| %-21s |\n| [%s] (doppio)      |\n| %-21s |\n| %-9s %12s |\n", s.l38, s.code, s.name, s.left, s.batt); return; }
  std::printf("| %-21s |%s\n| %-21s |\n| %-21s |", s.big, s.bigFits ? " (grande)" : " (piccolo)", s.l38, s.bar >= 0 ? "[barra]" : s.l47);
  if (s.bar >= 0) std::printf(" %d%%", s.bar);
  std::printf("\n| %-9s %12s |%s\n", s.left, s.batt, s.lowBatt ? " (batteria in negativo)" : "");
}
// una schermata e' valida se nessuna riga supera i limiti dello schermo
static bool fits(const Screen& s) {
  const size_t c = kCols;
  if (std::strlen(s.head) > c - 2 && s.kind != Kind::Message) return false;            // la lettera parte a x=118: 19 caratteri da 6 punti (114)
  if (std::strlen(s.l38) > c || std::strlen(s.l47) > c || std::strlen(s.footer) > c || std::strlen(s.name) > c) return false;
  if (std::strlen(s.big) > (s.bigFits ? static_cast<size_t>(kBigCols) : c)) return false;
  if (std::strlen(s.left) > 9) return false;                                           // 128 - 72 (batteria) = 56 punti = 9 caratteri
  if (std::strlen(s.batt) > 12) return false;
  return true;
}

int main() {
  Input in;
  in.call = "IU5HJU";
  in.bleConnected = true;
  in.batteryV = 4.12f;
  in.hasPos = true;
  std::snprintf(in.posText, sizeof(in.posText), "JN53ab");
  Screen s;
  // a riposo
  build(in, &s); dump("a riposo, telefono collegato", s);
  CHECK(std::strcmp(s.head, "IU5HJU 433.475") == 0 && s.badge == 'D' && std::strcmp(s.big, "ASCOLTO") == 0 && s.bigFits, "a riposo (modo Dati): intestazione CALL freq, lettera D e ASCOLTO");
  CHECK(std::strcmp(s.l38, "Telefono collegato") == 0 && std::strcmp(s.l47, "R10 17dBm  Pos JN53ab") == 0, "a riposo: telefono, gradino, potenza e posizione");
  { Input d = in; d.modeDati = true; Screen sd; build(d, &sd);                 // firmware con la voce V2 in modo Dati (05/12/2026): lo schermo a riposo lo dice
    CHECK(std::strcmp(sd.l38, "DATI - telefono ok") == 0 && std::strcmp(sd.l47, "R10 17dBm  Pos JN53ab") == 0, "modo Dati: la riga di riposo dice DATI"); }
  { const char* lab[2] = {"No, resto in VOCE", "Si, riavvia: DATI"}; const bool en[2] = {true, true}; const uint8_t ids[2] = {131, 130};   // conferma del cambio di modo
    Screen sm; buildMenu(in, lab, en, ids, 2, 0, 131, &sm);
    CHECK(std::strcmp(sm.rows[0], "* No, resto in VOCE") == 0 && std::strcmp(sm.rows[1], "  Si, riavvia: DATI") == 0 && sm.rowSel == 0, "conferma cambio di modo: entra nelle 21 colonne, parte da No"); }
  { Screen sb; buildBoostWarn(in, "No, resto a 17 dBm", "SI, attiva BOOST", 1, &sb);                    // avviso del BOOST con conferma
    CHECK(sb.kind == Kind::Menu && sb.badge == 'B' && std::strcmp(sb.head, "IU5HJU 433.475") == 0, "avviso BOOST: intestazione e lettera B");
    CHECK(std::strstr(sb.rows[0], "BOOST") && std::strcmp(sb.rows[3], "  No, resto a 17 dBm") == 0 && std::strcmp(sb.rows[4], "> SI, attiva BOOST") == 0 && sb.rowSel == 4, "avviso BOOST: due scelte, > sulla selezionata");
    CHECK(fits(sb), "avviso BOOST: sta nello schermo"); }
  { Screen t; Input d = in; build(d, &t); CHECK(std::strcmp(t.tag, "DAT") == 0, "riga in alto, Dati: sigla DAT");
    d.voiceStd = true; Screen u; buildVoice(d, &u); CHECK(std::strcmp(u.tag, "S") == 0, "riga in alto, voce standard: sigla S");
    { Input n; n.call = "IK5XYZ"; n.freqMhz = 433.475; n.voice = Voice::Idle; n.voiceStd = true; n.notice = "DATI TRA 3s PTT=NO"; Screen ns; buildVoice(n, &ns); CHECK(std::strcmp(ns.l38, "DATI TRA 3s PTT=NO") == 0, "voce standard a riposo: l'avviso si vede sul display");
      Input q = n; q.notice = ""; Screen qs; buildVoice(q, &qs); CHECK(std::strcmp(qs.l38, "DATI TRA 3s PTT=NO") != 0, "senza avviso la riga resta quella di prima"); }
    d.voiceStd = false; d.voiceDirect = true; buildVoice(d, &u); CHECK(std::strcmp(u.tag, "DIR") == 0, "riga in alto, voce diretta: sigla DIR");
    build(d, &t); CHECK(std::strcmp(t.tag, "DIR") == 0 && std::strlen(t.head) + std::strlen(t.tag) <= 21, "sigla DIR anche a riposo/menu, entra nella riga"); }
  CHECK(std::strcmp(s.left, "Vol 7/10") == 0 && std::strcmp(s.batt, "(Batt=4.12V)") == 0 && !s.lowBatt, "ultima riga come la v2: Vol 7/10 e batteria nel formato di Guzman");
  CHECK(std::strcmp(s.l47, "R10 17dBm  Pos JN53ab") == 0 && fits(s), "riga libera a riposo: gradino, potenza e posizione (scelta B)");
  CHECK(fits(s), "a riposo sta nello schermo");
  in.hasPos = false; build(in, &s);
  CHECK(std::strcmp(s.l47, "R10 17dBm  Pos --") == 0, "senza posizione: Pos --");
  in.hasPos = true;
  // senza telefono: schermata di accoppiamento
  in.bleConnected = false; in.pairSecret = "917558"; in.pairBottom = "VoLoRa-V3 IU5HJU";
  build(in, &s); dump("senza telefono: accoppiamento", s);
  CHECK(s.kind == Kind::Pairing && std::strcmp(s.code, "917558") == 0 && std::strcmp(s.name, "VoLoRa-V3 IU5HJU") == 0 && fits(s), "accoppiamento: codice a 6 cifre e nome Bluetooth");
  // Wi-Fi della scheda: la password a 8 cifre in carattere doppio, la rete in alto e l'indirizzo in basso
  in.pairTop = "WiFi VoLoRa-IU5HJU"; in.pairSecret = "48291637"; in.pairBottom = "http://192.168.4.1"; build(in, &s); dump("senza telefono: Wi-Fi della scheda", s);
  CHECK(s.kind == Kind::Pairing && std::strcmp(s.l38, "WiFi VoLoRa-IU5HJU") == 0 && std::strcmp(s.code, "48291637") == 0 && std::strcmp(s.name, "http://192.168.4.1") == 0 && fits(s), "Wi-Fi: rete, password a 8 cifre e indirizzo");
  in.pairTop = "Collega il telefono"; in.pairSecret = "000042"; in.pairBottom = "VoLoRa-V3 IU5HJU"; build(in, &s);
  CHECK(std::strcmp(s.code, "000042") == 0, "il codice si mostra com'e'");
  in.bleConnected = true;
  // senza nominativo
  in.call = ""; in.noCall = true; in.bleConnected = false; build(in, &s); dump("senza nominativo", s);
  CHECK(std::strcmp(s.big, "SOLO RX") == 0 && std::strcmp(s.l38, "Imposta il nominativo") == 0 && std::strstr(s.l47, "000042") && fits(s), "senza nominativo: SOLO RX e il codice Bluetooth");
  in.call = "IU5HJU"; in.noCall = false; in.bleConnected = true;
  // invio
  in.sending = true; in.sendPct = 0; in.sendKind = 0; build(in, &s);
  CHECK(std::strcmp(s.big, "INVIO") == 0 && std::strcmp(s.l38, "Trasmetto messaggio") == 0 && s.bar < 0, "invio appena partito");
  in.sendPct = 40; in.sendKind = 2; in.rung = 7; build(in, &s); dump("invio immagine 40%", s);
  CHECK(std::strcmp(s.l38, "Invio immagine 40%") == 0 && s.bar == 40 && std::strcmp(s.left, "Vol 7/10") == 0 && fits(s), "invio con barra al 40%%");
  in.sendPct = 100; in.sendKind = 1; build(in, &s);
  CHECK(std::strcmp(s.l38, "Invio file 100%") == 0 && s.bar == 100, "100%%");
  in.sendPct = 20; in.linkLost = true; build(in, &s);
  CHECK(std::strcmp(s.l38, "Cerco il collegamento") == 0 && s.bar < 0 && fits(s), "collegamento perso: cerco");
  in.linkLost = false; in.sendPct = 0; std::snprintf(in.sendL1, sizeof(in.sendL1), "R0 FSK: 8 su 8"); std::snprintf(in.sendL2, sizeof(in.sendL2), "livello -42 dBm"); build(in, &s); dump("negoziazione: risultato della prova", s);
  CHECK(std::strcmp(s.big, "INVIO") == 0 && std::strcmp(s.l38, "R0 FSK: 8 su 8") == 0 && std::strcmp(s.l47, "livello -42 dBm") == 0 && s.bar < 0 && fits(s), "fase dell'invio: negoziazione su due righe");
  in.sendPct = 45; std::snprintf(in.sendL1, sizeof(in.sendL1), "R0 FSK 45%%"); in.sendL2[0] = 0; build(in, &s);
  CHECK(std::strcmp(s.l38, "R0 FSK 45%") == 0 && s.bar == 45 && fits(s), "trasferimento: gradino e percentuale con la barra");
  in.sendL1[0] = in.sendL2[0] = 0; in.sendPct = 20;
  in.linkLost = false; in.sending = false;
  // ricezione
  in.receiving = true; in.rxCall = "IZ5FSN"; in.rxPct = 0; in.rssi = -97.4; in.snr = 7.5; build(in, &s);
  CHECK(std::strcmp(s.big, "RX IZ5FSN") == 0 && s.bigFits && std::strcmp(s.l38, "Ricevo il messaggio") == 0 && std::strcmp(s.l47, "RSSI -97  SNR 7.5") == 0, "ricezione all'inizio");
  in.rxPct = 63; in.rssi = -120.2; in.snr = -15.0; build(in, &s); dump("ricezione 63%, caso peggiore", s);
  CHECK(std::strcmp(s.l38, "Ricevo messaggio 63%") == 0 && std::strcmp(s.l47, "RSSI -120  SNR -15.0") == 0 && fits(s), "ricezione al 63%%, riga peggiore da 20 caratteri");
  { auto q = in; q.rxKind = 2; build(q, &s); CHECK(std::strcmp(s.l38, "Ricevo immagine 63%") == 0, "l'OLED dice «immagine» quando l'oggetto in arrivo e' un'immagine"); }
  in.rxCall = "IU5HJU/P"; build(in, &s);
  CHECK(!s.bigFits && std::strcmp(s.big, "RX IU5HJU/P") == 0 && fits(s), "nominativo di 8 caratteri: la riga grande passa al testo piccolo (come la v2)");
  in.receiving = false;
  // ultimo ricevuto
  in.haveLast = true; in.lastCall = "IZ5FSN"; in.lastBytes = 5000; in.lastOk = true; in.lastAgoMs = 1000; build(in, &s); dump("ultimo ricevuto", s);
  CHECK(std::strcmp(s.l38, "Ultimo IZ5FSN") == 0 && std::strcmp(s.l47, "5000 byte CRC ok") == 0, "ultimo ricevuto");
  in.lastOk = false; build(in, &s);
  CHECK(std::strcmp(s.l38, "Ultimo IZ5FSN ERR") == 0 && std::strcmp(s.l47, "5000 byte CRC NO") == 0, "ultimo ricevuto con CRC sbagliato");
  in.lastAgoMs = kLastShownMs + 1; build(in, &s);
  CHECK(std::strcmp(s.l38, "Telefono collegato") == 0, "dopo 20 s torna lo stato di riposo");
  in.haveLast = false;
  // GPS e distanza (come la v2)
  in.gpsEnabled = true; in.gpsFix = false; build(in, &s);
  CHECK(std::strcmp(s.l47, "R7 17dBm  GPS --") == 0, "GPS acceso senza fix");
  in.gpsFix = true; in.gpsSats = 8; build(in, &s);
  CHECK(std::strcmp(s.l47, "R7 17dBm  GPS 8sat") == 0 && fits(s), "GPS con fix e satelliti");
  in.gpsEnabled = false;
  in.receiving = true; in.rxCall = "IZ5FSN"; in.rxPct = 10; in.rssi = -97; std::snprintf(in.distText, sizeof(in.distText), "125.8km"); build(in, &s);
  CHECK(std::strcmp(s.l47, "125.8km  RSSI -97") == 0, "ricezione con distanza: distanza e RSSI");
  in.receiving = false; in.haveLast = true; in.lastOk = true; in.lastCall = "IZ5FSN"; in.lastAgoMs = 100; std::snprintf(in.lastDistText, sizeof(in.lastDistText), "12.3km"); build(in, &s);
  CHECK(std::strcmp(s.l38, "Ultimo IZ5FSN 12.3km") == 0 && fits(s), "ultimo con distanza (20 caratteri)");
  in.lastCall = "IU5HJU/P"; in.lastOk = false; build(in, &s);
  CHECK(std::strcmp(s.l38, "Ultimo IU5HJU/P ERR") == 0, "la distanza non si aggiunge se la riga supera i 21 caratteri");
  in.haveLast = false; in.distText[0] = 0; in.lastDistText[0] = 0; in.lastOk = true;
  // livelli di potenza
  in.rung = 10; in.power = Power::Boost; in.powerDbm = 20; build(in, &s);
  CHECK(s.badge == 'B' && std::strcmp(s.l47, "R10 20dBm  Pos JN53ab") == 0 && std::strcmp(s.left, "Vol 7/10") == 0, "BOOST: lettera B (al posto della S) e +20 dBm");
  in.power = Power::Iof; in.powerDbm = 22; in.rung = 14; build(in, &s); dump("IOF MODE, R14", s);
  CHECK(s.badge == 'I' && std::strcmp(s.l47, "R14 22dBm  Pos JN53ab") == 0 && fits(s), "IOF MODE: lettera I e +22 dBm, anche a R14");
  CHECK(std::strcmp(glyph('B')[0], "XXXXXXXX..") == 0 && std::strcmp(glyph('I')[0], "XXXXXXXXXX") == 0 && std::strcmp(glyph('S')[0], ".XXXXXXXX.") == 0, "i tre glifi (S della v2, B, I) sono diversi e di 10x9 punti");
  for (char c : {'S', 'B', 'I'}) for (int y = 0; y < 9; y++) CHECK(std::strlen(glyph(c)[y]) == 10, "glifo %c riga %d larga 10", c, y);
  in.power = Power::Normal; in.powerDbm = 17; in.rung = 10;
  // avvisi
  in.notice = "CONSEGNATO"; build(in, &s); dump("avviso", s);
  CHECK(std::strcmp(s.l38, "CONSEGNATO") == 0, "l'avviso sostituisce la riga 38");
  in.bleConnected = false; build(in, &s);
  CHECK(s.kind == Kind::Pairing && std::strcmp(s.l38, "Collega il telefono") == 0, "senza telefono l'accoppiamento non e' coperto dagli avvisi");
  in.bleConnected = true; in.notice = "";
  // batteria
  in.batteryV = 3.30f; build(in, &s); dump("batteria scarica", s);
  CHECK(s.lowBatt && std::strcmp(s.batt, "(Batt=3.30V)") == 0, "sotto 3,40 V: in negativo");
  in.batteryV = 3.40f; build(in, &s);
  CHECK(!s.lowBatt, "3,40 V non e' ancora scarica");
  in.batteryV = -1.0f; build(in, &s);
  CHECK(!s.lowBatt && std::strcmp(s.batt, "(Batt=--)") == 0, "batteria assente: (Batt=--)");
  CHECK(std::strlen(s.batt) <= 12, "la batteria sta nei 12 caratteri");
  in.batteryV = 4.12f;
  // errore radio
  in.radioOk = false; build(in, &s); dump("errore radio", s);
  CHECK(std::strcmp(s.big, "ERRORE") == 0 && std::strcmp(s.l38, "radio") == 0, "errore all'avvio");
  in.radioOk = true;
  // nominativo lungo e frequenza alta: l'intestazione sta nei 19 caratteri
  in.call = "IU5HJU/P"; in.freqMhz = 868.0; build(in, &s);
  CHECK(fits(s) && std::strlen(s.head) <= 19, "intestazione con 8 caratteri e 868 MHz: %zu caratteri", std::strlen(s.head));
  // avvio
  buildStartup("IU5HJU", "v0.1.0-rc.1", &s); dump("avvio", s);
  CHECK(std::strcmp(s.big, "AVVIO") == 0 && std::strcmp(s.footer, "fw v0.1.0-rc.1") == 0, "avvio: AVVIO e la versione");
  buildStartup("IU5HJU", "v0.1.0-rc.1-12-g833fcd5-dirty", &s);
  CHECK(std::strlen(s.footer) <= static_cast<size_t>(kCols) && std::strstr(s.footer, "833fcd5-dirty"), "versione lunga: si mostra la coda col codice del commit (%s)", s.footer);
  // menu (come la v2)
  {
    const char* lab[8] = {"Modo Standard", "Modo Range", "Modo Messaggio", "Modo Diretta", "Invia testo", "MeshCom", "MeshCom ascolto", "Wi-Fi"};
    const uint8_t ids[8] = {2, 0, 1, 3, 101, 102, 104, 100};
    bool en[8] = {true, true, true, true, true, true, true, true};
    Input mi; mi.call = "IU5HJU";
    buildMenu(mi, lab, en, ids, 8, 1, 0, &s);
    CHECK(s.kind == Kind::Menu && s.rowSel == 1 && std::strcmp(s.rows[0], "  Modo Standard") == 0 && std::strcmp(s.rows[1], "* Modo Range") == 0, "menu: l'asterisco segna la voce in uso, la scelta e' la seconda");
    CHECK(std::strcmp(s.footer, "PTT=avanti  VOL=ok") == 0, "menu: istruzioni come la v2");
    buildMenu(mi, lab, en, ids, 8, 7, 0, &s);
    CHECK(s.rowSel == 4 && std::strcmp(s.rows[4], "  Wi-Fi") == 0 && std::strcmp(s.rows[0], "  Modo Diretta") == 0, "menu: con otto voci la finestra scorre e la scelta resta visibile");
    en[7] = false;
    buildMenu(mi, lab, en, ids, 8, 0, 255, &s);
    CHECK(s.rowSel == 0 && std::strcmp(s.rows[0], "  Modo Standard") == 0 && std::strcmp(s.rows[4], "  Invia testo") == 0, "menu: all'inizio si vedono le prime cinque");
    buildMenu(mi, lab, en, ids, 8, 7, 255, &s);
    CHECK(std::strncmp(s.rows[4], "  Wi-Fi (presto)", 16) == 0, "menu: le voci non disponibili hanno (presto)");
    for (int i = 0; i < 5; i++) CHECK(std::strlen(s.rows[i]) <= 21, "menu: riga %d entro i 21 caratteri", i);
  }
  {
    Input mi; mi.call = "IU5HJU";
    buildInfo(mi, "fw v0.1.0-rc.1", "BT VoLoRa-V3 IU5HJU", "WiFi VoLoRa-IU5HJU", "Pass 48291637", "http://192.168.4.1", &s);
    CHECK(s.kind == Kind::Info && s.rowSel == -1 && std::strcmp(s.rows[3], "Pass 48291637") == 0 && std::strlen(s.rows[1]) <= 21, "informazioni: cinque righe fisse");
    buildInfo(mi, "una riga molto molto lunga che supera lo schermo", nullptr, "", "", "", &s);
    CHECK(std::strlen(s.rows[0]) == 21 && s.rows[1][0] == 0, "informazioni: righe lunghe tagliate a 21 caratteri");
  }
  // varianti A e C conservate (la scelta dell'autore e' la B, predefinita): si possono riprendere cambiando Input::layout
  for (Layout lay : {Layout::A, Layout::C}) {
    const bool isA = lay == Layout::A;
    Input v; v.call = "IU5HJU"; v.bleConnected = true; v.hasPos = true; v.batteryV = 4.12f; v.layout = lay;
    std::snprintf(v.posText, sizeof(v.posText), "JN53ab");
    build(v, &s);
    CHECK(s.badge == (isA ? 'V' : '\0') && std::strcmp(s.left, "R10 17dBm") == 0 && std::strcmp(s.l47, "Pos JN53ab") == 0 && fits(s), "%s: a riposo, lettera, gradino e potenza in basso, posizione sulla riga libera", isA ? "A" : "C");
    v.hasPos = false; build(v, &s);
    CHECK(std::strcmp(s.l47, "Manca la posizione") == 0, "%s: senza posizione lo dice per esteso", isA ? "A" : "C");
    v.hasPos = true; v.gpsEnabled = true; v.gpsFix = true; v.gpsSats = 8; build(v, &s);
    CHECK(std::strcmp(s.l47, "GPS fix, 8 satelliti") == 0, "%s: GPS con fix come la v2", isA ? "A" : "C");
    v.gpsFix = false; build(v, &s);
    CHECK(std::strcmp(s.l47, "GPS cerco satelliti") == 0, "%s: GPS senza fix come la v2", isA ? "A" : "C");
    v.gpsEnabled = false;
    v.power = Power::Boost; v.powerDbm = 20; build(v, &s);
    CHECK(s.badge == 'B' && std::strcmp(s.left, "R10 20dBm") == 0, "%s: BOOST, lettera B e 20 dBm", isA ? "A" : "C");
    v.power = Power::Iof; v.powerDbm = 22; v.rung = 14; build(v, &s);
    CHECK(s.badge == 'I' && std::strcmp(s.left, "R14 22dBm") == 0 && fits(s), "%s: IOF MODE, lettera I e 22 dBm", isA ? "A" : "C");
    v.power = Power::Normal; v.powerDbm = 17; v.rung = 7; v.sending = true; v.sendPct = 40; v.sendKind = 2; build(v, &s);
    CHECK(s.bar == 40 && std::strcmp(s.left, "R7 17dBm") == 0, "%s: durante l'invio la barra e il gradino in basso", isA ? "A" : "C");
  }
  CHECK(glyph('V')[0][0] == 'X' && std::strcmp(glyph('V')[8], "....XX....") == 0, "glifo V della variante A conservato");
  // batteria: formato e medie come la v2
  char b[20];
  formatBatteryText(b, sizeof(b), 4.123f); CHECK(std::strcmp(b, "(Batt=4.12V)") == 0, "formato batteria");
  BatterySmoother sm(0.02f); float v = 0; for (int i = 0; i < 200; i++) v = sm.update(i < 1 ? 4.0f : 4.4f);
  CHECK(v > 4.3f && v < 4.4f, "la media lenta segue il salto di tensione (%.3f)", v);
  AverageFilter af; for (int i = 0; i < 40; i++) af.add(i < 24 ? 0.0f : 100.0f);
  CHECK(af.average() == 100.0f, "la media mobile tiene solo le ultime 16 letture");
  // voce diretta (03/12/2026): l'attesa della negoziazione e la conversazione
  {
    Input v;
    v.call = "IU5HJU"; v.bleConnected = true; v.batteryV = 4.12f;
    v.voice = Voice::Calling; v.voicePeer = "IK5XYZ"; v.voiceElapsedS = 7; v.voiceEstS = 14;
    Screen sc; build(v, &sc); dump("voce diretta: chiamo", sc);
    CHECK(sc.badge == 'D' && std::string(sc.big) == "CERCO..." && std::string(sc.l38) == "Chiamo IK5XYZ" && sc.bar == 50 && std::string(sc.left) == "7 s" && fits(sc), "chiamata: CERCO..., chi chiamo, il tempo che scorre e la barra a meta'");
    v.voiceElapsedS = 40; build(v, &sc); CHECK(sc.bar == 95, "la barra non arriva a 100 finche' non risponde");
    v.voice = Voice::Found; v.voiceElapsedS = 9; std::snprintf(v.voiceLoc, sizeof(v.voiceLoc), "JN53nm"); std::snprintf(v.voiceDist, sizeof(v.voiceDist), "2.1km"); v.voicePhasePct = 70; v.voiceMarginDb = 8;
    build(v, &sc); dump("voce diretta: trovato", sc);
    CHECK(std::string(sc.big) == "IK5XYZ" && sc.bigFits && std::string(sc.l38) == "JN53nm 2.1km" && sc.bar == 70 && std::string(sc.left) == "9s ###." && fits(sc), "risposta: il nominativo appare a caratteri grandi con locatore, distanza, barre e tempo");
    v.voice = Voice::Connected; v.voiceTxMode = 2; v.voiceRxMode = 1; v.voiceLossPct = 4; v.voiceSessionS = 205; v.voiceMarginDb = 12;
    build(v, &sc); dump("voce diretta: in conversazione", sc);
    CHECK(std::string(sc.head) == "IU5HJU 433.475" && std::string(sc.big) == "IK5XYZ" && std::string(sc.l38) == "TX700C RX1200" && std::string(sc.l47) == "Perd 4%  Liv ####" && std::string(sc.left) == "DIR 03:25" && fits(sc), "conversazione diretta: modo dei due versi, perdita e livello, durata");
    v.voiceTxMode = 4; v.voiceRxMode = 3; build(v, &sc);
    CHECK(std::string(sc.l38) == "TXG711 RXG711" && fits(sc), "alta qualita': G.711 nei due versi");
    v.voiceTxMode = 2; v.voiceRxMode = 1;
    v.voiceSilenceS = 12; build(v, &sc);
    CHECK(std::string(sc.l47) == "Nessun segnale 12s", "dopo 10 s senza pacchetti lo schermo lo dice");
    { Input w = v; w.voice = Voice::Idle; w.voicePeer = "IK5PWR"; build(w, &sc); dump("voce V3: in ascolto", sc);
      CHECK(std::strcmp(sc.head, "IU5HJU 433.475") == 0 && std::strcmp(sc.big, "CERCO...") == 0 && std::strcmp(sc.l38, "Nessuno trovato (R10)") == 0 && std::strcmp(sc.l47, "Menu: Chiama l'ultimo") == 0 && sc.badge == 'D' && fits(sc), "voce diretta in ricerca, nessuno trovato: CERCO, e suggerisce l'ultimo");
      w.voicePeer = ""; build(w, &sc); CHECK(std::strcmp(sc.l47, "o chiama dal telefono") == 0 && fits(sc), "ricerca senza nessuno trovato e senza ultimo: si puo' anche chiamare dal telefono");
      w.voiceSearchTx = true; build(w, &sc); CHECK(std::strcmp(sc.big, "CERCO...TX") == 0 && fits(sc), "ricerca, appena trasmesso un annuncio: CERCO...TX");
      w.voiceSearchTx = false; w.voiceSearchRx = true; build(w, &sc); CHECK(std::strcmp(sc.big, "CERCO...RX") == 0 && fits(sc), "ricerca, appena sentito un annuncio: CERCO...RX");
      w.voiceSearchRx = false;
      w.voiceFoundN = 1; w.voiceFoundIdx = 0; w.voiceTarget = "IK5PWR"; w.voiceTargetInfo = "JN53ml 4,6km -95dBm"; build(w, &sc); dump("voce V3: ricerca, una stazione trovata", sc);
      CHECK(std::strcmp(sc.big, "IK5PWR") == 0 && std::strcmp(sc.l38, "JN53ml 4,6km -95dBm") == 0 && std::strcmp(sc.l47, "Menu: Chiama") == 0 && fits(sc), "ricerca: la stazione trovata col nominativo grande, locatore, distanza e livello");
      w.voiceSearchTx = true; build(w, &sc); CHECK(std::strcmp(sc.big, "IK5PWR TX") == 0 && fits(sc), "con una stazione trovata: il nominativo e TX in fondo");
      w.voiceSearchTx = false; w.voiceSearchRx = true; build(w, &sc); CHECK(std::strcmp(sc.big, "IK5PWR RX") == 0, "... e RX"); w.voiceSearchRx = false;
      w.voiceFoundN = 3; w.voiceFoundIdx = 1; w.voiceTarget = "IZ5FSN"; build(w, &sc);
      CHECK(std::strcmp(sc.big, "IZ5FSN") == 0 && std::strcmp(sc.l47, "2/3 Menu: Chiama") == 0 && fits(sc), "ricerca: con piu' stazioni dice quale e' la scelta (2/3)");
      w = v; w.voice = Voice::Connected; w.voicePeer = "IK5PWR"; w.voiceTxMode = w.voiceRxMode = 2; w.voiceTalk = 1; build(w, &sc);
      CHECK(std::strcmp(sc.big, "TX IU5HJU") == 0 && std::strcmp(sc.l38, "TX700C RX700C") == 0, "voce V3 in conversazione: parlo io (TX con il mio nominativo)");
      w.voiceTalk = 2; build(w, &sc); CHECK(std::strcmp(sc.big, "RX IK5PWR") == 0, "voce V3 in conversazione: parla l'altra (RX con il suo nominativo)");
      w.voiceTalk = 0; w.voicePeerLeft = true; build(w, &sc); CHECK(std::strcmp(sc.l47, "IK5PWR ha chiuso") == 0, "voce V3: l'altra ha chiuso, resto dove sono"); }
    v.voice = Voice::NoReply; build(v, &sc); dump("voce diretta: nessuna risposta", sc);
    CHECK(std::string(sc.big) == "NESSUNA" && std::string(sc.l38) == "risposta da IK5XYZ" && std::string(sc.l47) == "Torno in ascolto" && fits(sc), "nessuna risposta: avviso e ritorno in ascolto");
    v.voice = Voice::Found; v.voicePeer = "IW5ABC/QRP"; build(v, &sc);
    CHECK(fits(sc), "un nominativo lungo resta nelle righe dello schermo");
    char bb[5]; signalBars(2, bb); CHECK(std::string(bb) == "#...", "barre: meno di 3 dB una"); signalBars(7, bb); CHECK(std::string(bb) == "###.", "barre: 7 dB tre"); signalBars(15, bb); CHECK(std::string(bb) == "####", "barre: oltre 10 dB quattro");
  }
  // voce STANDARD (08/12/2026): niente chiamata ne' durata di sessione, lettera S
  {
    Input v; v.call = "IU5HJU"; v.freqMhz = 433.475; v.batteryV = 4.12f; v.voice = Voice::Idle; v.voiceStd = true;
    Screen sc; build(v, &sc); dump("voce standard: ascolto", sc);
    CHECK(std::string(sc.head) == "IU5HJU 433.475" && std::string(sc.big) == "ASCOLTO" && std::string(sc.l38) == "Premi PTT per parlare" && std::string(sc.l47) == "Menu: Voce diretta" && sc.badge == 'S' && fits(sc), "voce standard in ascolto: CALL freq, PTT, menu e lettera S");
    v.voicePeer = "IK5PWR"; build(v, &sc); CHECK(std::string(sc.l47) == "Ultimo IK5PWR", "voce standard: l'ultima stazione sentita");
    v.voice = Voice::Connected; v.voiceTalk = 1; v.voiceMarginDb = 12; build(v, &sc); dump("voce standard: parlo", sc);
    CHECK(std::string(sc.head) == "IU5HJU 433.475" && std::string(sc.big) == "TX IU5HJU" && std::string(sc.l38) == "Trasmissione 0/30 s" && std::string(sc.left) == "STD" && sc.badge == 'S' && fits(sc), "voce standard in trasmissione: CALL freq con la S, nominativo, tempo di trasmissione (non TX3200) e STD");
    v.voiceTxS = 12; build(v, &sc); CHECK(std::string(sc.l38) == "Trasmissione 12/30 s", "il tempo di trasmissione scorre come nella v2");
    v.voiceTalk = 2; v.voicePeer = "IZ5ABC"; v.voiceRssi = -97; v.voiceSnr = 7.5; build(v, &sc);
    CHECK(std::string(sc.big) == "RX IZ5ABC" && std::string(sc.l38) == "Ricevo da IZ5ABC" && std::string(sc.l47) == "RSSI -97  SNR 7.5" && fits(sc), "voce standard in ricezione: chi parla e, nella 4a riga, RSSI e SNR");
    std::snprintf(v.voiceDist, sizeof(v.voiceDist), "12.3km"); build(v, &sc); CHECK(std::string(sc.l38) == "Distanza 12.3km", "con la posizione dell'altra: la distanza");
    v.voice = Voice::Idle; v.voiceHaveLast = true; v.voiceLost = 2; v.voiceRecovered = 1; v.voicePeer = "IZ5ABC"; build(v, &sc);
    CHECK(std::string(sc.l38) == "Ultimo IZ5ABC 12.3km" && std::string(sc.l47) == "persi 2  recup. 1" && fits(sc), "a fine turno: ultimo, distanza, persi e rifatti (come la v2)");
  }
  // volume: senza voce il segnaposto fisso
  {
    Screen sc;
    Input w; w.call = "IU5HJU"; build(w, &sc); CHECK(std::string(sc.left) == "Vol 7/10", "senza voce il volume e' ancora il segnaposto");
    w.volume = 3; build(w, &sc); CHECK(std::string(sc.left) == "Vol 3/10", "il livello vero dell'audio");
    w.volume = 0; build(w, &sc); CHECK(std::string(sc.left) == "Vol 0/10", "muto: Vol 0/10 (non il segnaposto)");
  }
  {   // pallino del fix GPS (21/12/2026): niente se il GPS e' spento o assente; vuoto e lampeggiante se cerca; pieno se ha il fix; mai sulle schermate non normali
    Screen sc; Input g; g.call = "IU5HJU"; g.voice = Voice::Idle; g.voiceStd = true; g.batteryV = 4.12f;
    g.gpsEnabled = false; build(g, &sc); CHECK(sc.gpsDot == 0, "GPS spento o T3: nessun pallino");
    g.gpsEnabled = true; g.gpsFix = false; g.gpsBlink = true; build(g, &sc); CHECK(sc.gpsDot == 1, "GPS acceso senza fix, fase accesa: pallino vuoto");
    g.gpsBlink = false; build(g, &sc); CHECK(sc.gpsDot == 0, "senza fix, fase spenta del lampeggio: niente");
    g.gpsFix = true; g.gpsBlink = false; build(g, &sc); CHECK(sc.gpsDot == 2, "fix preso: pallino pieno, fisso (anche con la fase spenta)");
    Input d = g; d.voice = Voice::None; d.voiceStd = false; d.modeDati = true; build(d, &sc); CHECK(sc.gpsDot == 2, "anche nei Dati");
    Input r = g; r.radioOk = false; build(r, &sc); CHECK(sc.gpsDot == 0, "radio in errore: schermata di errore senza pallino");
    Input n = g; n.call = "IU5HJU/N1"; build(n, &sc); CHECK(std::strlen(sc.head) * 6 <= 103, "con il nominativo piu' lungo (9 caratteri) la riga non arriva al pallino (102 px)");
    Screen m; Input mi = g; const char* lab[1] = {"X"}; const bool en[1] = {true}; const uint8_t ids[1] = {1}; buildMenu(mi, lab, en, ids, 1, 0, 1, &m); CHECK(m.gpsDot == 0, "menu: nessun pallino");
  }
  std::printf("firmware/v3 display: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
