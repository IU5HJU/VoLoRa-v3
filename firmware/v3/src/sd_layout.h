// Organizzazione della microSD del nodo (05/12/2026, Road1 e Road2 della roadmap del nodo, docs/roadmap-nodo-v3.md): una parte della SD e' DEDICATA all'aggiornamento OTA e non si usa mai per gli oggetti.
//   /ota/staging.bin   file riservato, creato una volta (comando OTAPREPARA) con la sua dimensione piena: l'appoggio del firmware ricevuto via radio, Bluetooth o Wi-Fi prima della verifica della firma e dell'attivazione
//   /ota/stato         (piu' avanti) versione, lunghezza e CRC di quello che c'e' nell'appoggio
//   /oggetti/          l'archivio degli oggetti da ritrasmettere (immagini, testi, dati)
// Le decisioni sull'accettazione (node_responder.h) usano lo spazio dell'ARCHIVIO, cioe' quello che resta tolta la parte riservata all'OTA: un oggetto non puo' mai prendere lo spazio del firmware.
// Logica pura (senza Arduino), provata in tests/test_node_responder.cpp. STUDIO: mai usata su una scheda.
#pragma once
#include <cstdint>

namespace v3 {
namespace sdl {

constexpr uint64_t kOtaReserveBytes = 4ull * 1024 * 1024;     // spazio dedicato all'OTA: di partenza 4 MB (due programmi da circa 1,5 MB e un margine: il programma si misura con MISURA, ESP.getSketchSize())
constexpr const char* kOtaDir = "/ota";
constexpr const char* kOtaFile = "/ota/staging.bin";
constexpr const char* kObjectsDir = "/oggetti";
constexpr const char* kNodiDir = "/nodi";                    // la lista dei nodi collegati al reflector (25/12/2026, docs/lista-nodi-v3.md)
constexpr const char* kNodiFile = "/nodi/lista.txt";
constexpr uint64_t kMinCardBytes = kOtaReserveBytes + 8ull * 1024 * 1024;     // sotto questa dimensione la SD non serve a un archivio utile: il nodo lo dice e lavora senza

// Spazio che l'archivio puo' usare. `total` e `used` sono quelli della SD (usati compreso il file OTA, se c'e'); `otaAllocated` e' la dimensione gia' occupata dal file di appoggio (0 se non e' ancora stato creato):
// la parte non ancora creata conta come gia' presa.
inline uint64_t archiveFree(uint64_t total, uint64_t used, uint64_t otaAllocated) {
  const uint64_t pending = otaAllocated >= kOtaReserveBytes ? 0 : kOtaReserveBytes - otaAllocated;
  const uint64_t taken = used + pending;
  return total > taken ? total - taken : 0;
}
inline bool cardUsable(uint64_t total) { return total >= kMinCardBytes; }

// Che cosa fa il nodo all'avvio con la SD (06/12/2026: la prepara da solo, ma NON la formatta mai: la scheda arriva gia' FAT32).
enum class Prep : uint8_t { NoCard, TooSmall, Ready, Create };
inline Prep prepNeeded(bool cardPresent, uint64_t total, uint64_t otaBytes) {
  if (!cardPresent) return Prep::NoCard;
  if (!cardUsable(total)) return Prep::TooSmall;
  return otaBytes >= kOtaReserveBytes ? Prep::Ready : Prep::Create;
}

}  // namespace sdl
}  // namespace v3
