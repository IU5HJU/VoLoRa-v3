// Mappa dei pin per la Heltec WiFi LoRa 32 V3 (ESP32-S3, SX1262, OLED 128x64), firmware V3 con la voce V2. MAI PROVATA SU UNA SCHEDA: servono volontari (docs/voce-v2-nel-v3.md).
// Radio, OLED e batteria: gli stessi di firmware/v3/src/board.h (repository Heltec: SS 8, SCK 9, MOSI 10, MISO 11, RST 12, BUSY 13, DIO1 14, OLED 17/18/21, Vext 36).
// Audio: SCELTI DA NOI fra i piedini liberi del connettore (GPIO3-7), da verificare sul cablaggio vero: GPIO0 e' il tasto PRG (PTT), GPIO1 e GPIO37 la batteria, GPIO2 il volume.
// Controllato contro i conflitti da tests/sim/test_heltec_v2src.py.
#pragma once

namespace pins_heltec_v3 {

constexpr int kRadioSclk = 9;
constexpr int kRadioMiso = 11;
constexpr int kRadioMosi = 10;
constexpr int kRadioCs = 8;
constexpr int kRadioDio0 = -1;       // nessun SX1278 su questa scheda
constexpr int kRadioRst = 12;
constexpr int kRadioDio1 = 14;       // SX1262: interrupt
constexpr int kRadioDio2 = -1;
constexpr int kRadioBusy = 13;

constexpr int kOledSda = 17;
constexpr int kOledScl = 18;
constexpr int kLed = 35;
constexpr int kBatteryAdc = 1;

// --- Audio: I2S in full duplex, BCLK e WS condivisi fra microfono INMP441 e amplificatore MAX98357A ---
constexpr int kI2sBclk = 4;          // INMP441 SCK + MAX98357A BCLK
constexpr int kI2sWs = 5;            // INMP441 WS + MAX98357A LRC
constexpr int kMicData = 6;          // INMP441 SD -> ESP32
constexpr int kAmpData = 7;          // ESP32 -> MAX98357A DIN
constexpr int kAmpShutdown = 3;      // MAX98357A SD (alto = acceso)

// --- Ripetitore: non supportato (serve per far compilare il codice della v2) ---
constexpr int kLinkTx = kI2sBclk;
constexpr int kLinkRx = kI2sWs;

constexpr int kPtt = 0;              // tasto PRG
constexpr bool kPttHasInternalPullup = true;
constexpr int kVolume = 2;           // pulsante esterno facoltativo verso massa

}  // namespace pins_heltec_v3
