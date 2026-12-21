// Diagnosi della seriale del GPS quando arrivano byte ma nessuna frase NMEA valida. PORTA di lib/voicecore/gps_probe.{h,cpp} della v2 (25/11/2026, T-Beam di IK5PWR con NEO-M8N: «satelliti 0,
// frasi lette 0, errori 0»: i byte arrivano, non c'e' nemmeno un '$' = velocita' non 9600 oppure modulo configurato per parlare solo in UBX (binario)). Header-only (il V3 compila il solo file principale).
// Qui solo logica, senza seriale ne' orologio (tests/test_gps_probe.cpp, copia di quella della v2). Nessuna scrittura nel modulo e' permanente: UBX-CFG-PRT va solo nella RAM del modulo.
// Il V3 aveva portato il gps.cpp della v2 PRIMA di questa correzione: per questo non c'era (20-21/12/2026, log dell'autore sul suo T-Beam 1278: stesso sintomo).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace v3 {

class GpsProbe {
 public:
  static constexpr size_t kBauds = 6;
  static size_t indexOf(uint32_t b) { for (size_t i = 0; i < kBauds; i++) if (baud(i) == b) return i; return 0; }      // velocita' non nell'elenco: si parte da 9600
  static uint32_t baud(size_t i) { static const uint32_t k[kBauds] = {9600, 38400, 115200, 57600, 19200, 4800}; return k[i % kBauds]; }      // 9600 per primo

  void reset() { bytes_ = dollars_ = 0; ubx_ = false; prev_ = 0; hex_[0] = 0; hexLen_ = 0; }          // si riparte (dopo un cambio di velocita')
  // Un byte ricevuto dalla seriale alla velocita' corrente.
  void feed(uint8_t b) {
    bytes_++;
    if (b == '$') dollars_++;
    if (prev_ == 0xB5 && b == 0x62) ubx_ = true;
    prev_ = b;
    if (hexLen_ + 3 < sizeof(hex_)) {
      std::snprintf(hex_ + hexLen_, sizeof(hex_) - hexLen_, "%s%02X", hexLen_ ? " " : "", b);
      hexLen_ = 0;
      while (hex_[hexLen_]) hexLen_++;
    }
  }
  uint32_t bytes() const { return bytes_; }
  uint32_t dollars() const { return dollars_; }        // quanti '$' (inizio di una frase NMEA)
  bool sawUbx() const { return ubx_; }                 // visto 0xB5 0x62 (l'inizio di un messaggio UBX): il modulo parla in binario
  const char* firstBytesHex() const { return hex_; }   // i primi byte ricevuti in esadecimale («B5 62 01 07 ...»), per il registro

  // Cosa fare quando sono passati alcuni secondi con byte che arrivano ma nessuna frase valida.
  enum class Action { Wait, SendUbxEnableNmea, NextBaud };
  Action decide(uint32_t sentences, uint32_t checksumErrors, bool ubxAlreadyTried) const {
    if (sentences > 0) return Action::Wait;            // funziona
    if (bytes_ < 50) return Action::Wait;              // troppo pochi per giudicare
    if (ubx_ && !ubxAlreadyTried) return Action::SendUbxEnableNmea;
    (void)checksumErrors;                              // senza '$' (velocita' sbagliata o binario) oppure con '$' ma tutti i checksum errati: si cambia velocita'
    return Action::NextBaud;
  }

 private:
  uint32_t bytes_ = 0, dollars_ = 0;
  bool ubx_ = false;
  uint8_t prev_ = 0;
  char hex_[3 * 12 + 1] = {0};
  size_t hexLen_ = 0;
};

// UBX-CFG-PRT per la porta UART1: 8N1, velocita' 'baud', ingresso UBX+NMEA+RTCM3, uscita UBX+NMEA. Solo nella RAM del modulo (non si salva). out almeno 28 byte; ritorna 28.
inline size_t buildUbxCfgPrt(uint32_t baud, uint8_t* out) {
  static const uint8_t head[] = {0xB5, 0x62, 0x06, 0x00, 0x14, 0x00};
  size_t n = 0;
  for (uint8_t h : head) out[n++] = h;
  out[n++] = 1; out[n++] = 0;                          // portID: UART1
  out[n++] = 0; out[n++] = 0;                          // txReady
  out[n++] = 0xD0; out[n++] = 0x08; out[n++] = 0; out[n++] = 0;      // mode: 8N1 (0x000008D0)
  for (int i = 0; i < 4; i++) out[n++] = static_cast<uint8_t>(baud >> (8 * i));
  out[n++] = 0x07; out[n++] = 0x00;                    // inProtoMask: UBX + NMEA + RTCM3
  out[n++] = 0x03; out[n++] = 0x00;                    // outProtoMask: UBX + NMEA
  for (int i = 0; i < 4; i++) out[n++] = 0;            // flags, reserved
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < n; i++) { a = static_cast<uint8_t>(a + out[i]); b = static_cast<uint8_t>(b + a); }
  out[n++] = a; out[n++] = b;
  return n;
}

}  // namespace v3
