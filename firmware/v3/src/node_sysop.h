// Comandi Sysop NUOVI del nodo V3, codici 8-11 (06/12/2026, Road8 della roadmap del nodo, docs/roadmap-nodo-v3.md). Il pacchetto e' quello della v2 (modo 5, firmato con HMAC-SHA256, contatore, parametro a 2 byte,
// risposta [0x80|codice, esito, contatore, dati 4 byte]): la firma, il nominativo e il contatore li controlla SysopAuth della v2 con la stessa chiave per tutti i comandi, compresi questi (decisione dell'autore);
// i codici 1-7 restano quelli della v2 (RepeaterControl) e un nodo v2 vedrebbe 8-11 come «codice sconosciuto». Qui c'e' solo la logica dei quattro codici nuovi, senza radio ne' SD: provata in tests/test_node_sysop.cpp.
//   8   AGGIORNA   parametro = versione da installare: attiva l'immagine che sta nell'APPOGGIO OTA della SD (/ota/staging.bin) se e' valida e della versione chiesta; l'immagine ci arriva come oggetto V3 (CRC e ripresa)
//   9   RUOLO      parametro 0 = pappagallo, 1 = gateway
//   10  APRS       parametro = minuti fra due posizioni del nodo (0 = APRS spento, massimo 1440)
//   11  STATO SD   nessun parametro: risponde con SD presente, area OTA pronta, immagine nell'appoggio e spazio dell'archivio
// Esiti e dati della risposta (come la v2: esito 0 ok, 1 parametro fuori limiti, 2 codice sconosciuto, 3 non consentito):
//   8   dati = versione in funzione (16 bit alti) | versione nell'appoggio (16 bit bassi, 0 = nessuna)
//   9   dati = ruolo in funzione (0/1)
//   10  dati = minuti in funzione
//   11  dati = flag (byte alto: bit 0 SD presente, bit 1 area OTA pronta, bit 2 immagine valida nell'appoggio) | MB liberi dell'archivio (24 bit)
#pragma once
#include <cstdint>

namespace v3 {
namespace nodesys {

constexpr uint8_t kOta = 8, kRole = 9, kAprs = 10, kSdStatus = 11;
constexpr uint8_t kFirstNew = 8, kLastNew = 11;
constexpr uint16_t kMaxAprsMinutes = 1440;
enum Result : uint8_t { kOk = 0, kBadParam = 1, kUnknown = 2, kNotAllowed = 3 };   // gli stessi valori di SysopResult della v2
enum class Role : uint8_t { Parrot = 0, Gateway = 1 };
constexpr uint8_t kFlagSd = 1, kFlagOtaArea = 2, kFlagStaged = 4;

struct State {
  Role role = Role::Gateway;
  uint16_t aprsMinutes = 15;               // decisione dell'autore: posizione del nodo ogni 15 minuti
  uint16_t fwVersion = 0;                  // versione in funzione
  bool sdPresent = false, otaAreaReady = false, stagedValid = false;
  uint16_t stagedVersion = 0;              // versione dell'immagine nell'appoggio (valida solo con stagedValid)
  uint64_t archiveFreeBytes = 0;
};

struct Effects {
  bool activateOta = false;                // riavviare nell'immagine dell'appoggio (dopo aver mandato la risposta)
  bool roleChanged = false; Role role = Role::Gateway;
  bool aprsChanged = false; uint16_t aprsMinutes = 0;
};

inline bool isNodeCode(uint8_t code) { return code >= kFirstNew && code <= kLastNew; }

class NodeControl {
 public:
  State& state() { return st_; }
  const State& state() const { return st_; }
  // Esegue un comando gia' verificato dalla v2 (firma, nominativo, contatore). Ritorna l'esito; `data` e' il carico della risposta.
  Result apply(uint8_t code, uint16_t param, Effects& fx, uint32_t& data) {
    fx = Effects();
    data = 0;
    switch (code) {
      case kOta:
        data = (static_cast<uint32_t>(st_.fwVersion) << 16) | (st_.stagedValid ? st_.stagedVersion : 0);
        if (!st_.sdPresent || !st_.otaAreaReady || !st_.stagedValid) return kNotAllowed;       // niente SD, niente area OTA o niente immagine valida nell'appoggio
        if (param != st_.stagedVersion || param == st_.fwVersion) return kBadParam;            // non e' la versione che c'e' nell'appoggio, o e' gia' quella in funzione
        fx.activateOta = true;
        return kOk;
      case kRole:
        if (param > 1) { data = static_cast<uint32_t>(st_.role); return kBadParam; }
        fx.roleChanged = param != static_cast<uint16_t>(st_.role); fx.role = static_cast<Role>(param);
        st_.role = fx.role;
        data = param;
        return kOk;
      case kAprs:
        if (param > kMaxAprsMinutes) { data = st_.aprsMinutes; return kBadParam; }
        fx.aprsChanged = param != st_.aprsMinutes; fx.aprsMinutes = param;
        st_.aprsMinutes = param;
        data = param;
        return kOk;
      case kSdStatus: {
        const uint64_t mb = st_.archiveFreeBytes / (1024ull * 1024ull);
        const uint32_t flags = (st_.sdPresent ? kFlagSd : 0) | (st_.otaAreaReady ? kFlagOtaArea : 0) | (st_.stagedValid ? kFlagStaged : 0);
        data = (flags << 24) | static_cast<uint32_t>(mb > 0xFFFFFFull ? 0xFFFFFFull : mb);
        return kOk;
      }
      default:
        return kUnknown;
    }
  }
 private:
  State st_;
};

}  // namespace nodesys
}  // namespace v3
