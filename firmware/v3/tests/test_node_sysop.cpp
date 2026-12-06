// Comandi Sysop 8-11 del nodo (src/node_sysop.h): aggiornamento OTA, ruolo, cadenza APRS, stato della SD.
#include <cstdio>

#include "../src/node_sysop.h"
#include "testing.h"

using namespace v3::nodesys;

int main() {
  const uint64_t MB = 1024ull * 1024ull;
  CHECK(kOta == 8 && kRole == 9 && kAprs == 10 && kSdStatus == 11 && isNodeCode(8) && isNodeCode(11) && !isNodeCode(7) && !isNodeCode(12));
  CHECK(kOk == 0 && kBadParam == 1 && kUnknown == 2 && kNotAllowed == 3);        // come la v2
  Effects fx; uint32_t data;
  // 8: aggiornamento
  { NodeControl n; State& s = n.state(); s.fwVersion = 100;
    CHECK(n.apply(kOta, 101, fx, data) == kNotAllowed && !fx.activateOta);       // niente SD
    s.sdPresent = true; CHECK(n.apply(kOta, 101, fx, data) == kNotAllowed);       // niente area OTA
    s.otaAreaReady = true; CHECK(n.apply(kOta, 101, fx, data) == kNotAllowed && data == (100u << 16));   // niente immagine nell'appoggio
    s.stagedValid = true; s.stagedVersion = 101;
    CHECK(n.apply(kOta, 102, fx, data) == kBadParam && !fx.activateOta && data == ((100u << 16) | 101u));   // versione diversa da quella nell'appoggio
    CHECK(n.apply(kOta, 100, fx, data) == kBadParam && !fx.activateOta);          // gia' in funzione
    CHECK(n.apply(kOta, 101, fx, data) == kOk && fx.activateOta && data == ((100u << 16) | 101u)); }
  // 9: ruolo
  { NodeControl n; State& s = n.state();
    CHECK(s.role == Role::Gateway);
    CHECK(n.apply(kRole, 0, fx, data) == kOk && fx.roleChanged && fx.role == Role::Parrot && data == 0 && s.role == Role::Parrot);
    CHECK(n.apply(kRole, 0, fx, data) == kOk && !fx.roleChanged);                // gia' pappagallo: nessun cambio
    CHECK(n.apply(kRole, 1, fx, data) == kOk && fx.roleChanged && fx.role == Role::Gateway && data == 1);
    CHECK(n.apply(kRole, 2, fx, data) == kBadParam && !fx.roleChanged && data == 1 && s.role == Role::Gateway); }
  // 10: cadenza APRS
  { NodeControl n; State& s = n.state();
    CHECK(s.aprsMinutes == 15);
    CHECK(n.apply(kAprs, 30, fx, data) == kOk && fx.aprsChanged && fx.aprsMinutes == 30 && data == 30 && s.aprsMinutes == 30);
    CHECK(n.apply(kAprs, 30, fx, data) == kOk && !fx.aprsChanged);
    CHECK(n.apply(kAprs, 0, fx, data) == kOk && fx.aprsChanged && s.aprsMinutes == 0);                  // 0 = APRS spento
    CHECK(n.apply(kAprs, 1440, fx, data) == kOk && s.aprsMinutes == 1440);
    CHECK(n.apply(kAprs, 1441, fx, data) == kBadParam && data == 1440 && s.aprsMinutes == 1440); }
  // 11: stato della SD
  { NodeControl n; State& s = n.state();
    CHECK(n.apply(kSdStatus, 0, fx, data) == kOk && data == 0);                                         // niente SD
    s.sdPresent = true; s.archiveFreeBytes = 100 * MB + 1234;
    CHECK(n.apply(kSdStatus, 0, fx, data) == kOk && data == ((1u << 24) | 100u));
    s.otaAreaReady = true; CHECK(n.apply(kSdStatus, 0, fx, data) == kOk && (data >> 24) == 3);
    s.stagedValid = true; CHECK(n.apply(kSdStatus, 0, fx, data) == kOk && (data >> 24) == 7);
    s.archiveFreeBytes = 100000000ull * MB; CHECK(n.apply(kSdStatus, 7, fx, data) == kOk && (data & 0xFFFFFF) == 0xFFFFFF && "il parametro si ignora; lo spazio si ferma a 24 bit"); }
  // codici che non sono del nodo
  { NodeControl n; CHECK(n.apply(7, 17, fx, data) == kUnknown && n.apply(12, 0, fx, data) == kUnknown && n.apply(0, 0, fx, data) == kUnknown && "i codici 1-7 sono della v2, i sopra l'11 sconosciuti"); }
  TEST_MAIN_END();
}
