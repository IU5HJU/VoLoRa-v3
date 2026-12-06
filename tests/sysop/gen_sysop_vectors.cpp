// Genera i vettori di prova del Sysop dell'app (site/sysop.js) con il codice DELLA v2 (third_party/VoLoRa-v2, non modificato): comando firmato, risposta firmata e risposte alterate.
// Uso: g++ ... gen_sysop_vectors.cpp packet.cpp sysop.cpp sha256.cpp position.cpp  ->  stampa le righe di tests/sysop/vettori.txt
#include <cstdio>
#include <cstring>
#include <string>

#include "packet.h"
#include "sysop.h"

using namespace lcr;

static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }
static void keyFrom(int seed, uint8_t* k) { for (int i = 0; i < 16; i++) k[i] = static_cast<uint8_t>((seed * 37 + i * 11 + 5) & 255); }

int main() {
  const char* calls[] = {"IU5HJU", "IZ0SOP", "IK5XYZ/P", "N0CALL", "A1B"};
  const uint8_t codes[] = {kSysopStatus, kSysopOff, kSysopOn, kSysopOffMinutes, kSysopRestart, kSysopIdentify, kSysopPower, 8, 9, 10, 11};      // 8-11: comandi del nodo V3 (06/12/2026): stesso pacchetto, la v2 non controlla il campo
  const uint16_t params[] = {0, 15, 60, 1440, 17, 10, 65535};
  const uint32_t counters[] = {1, 7, 255, 65536, 123456789u, 4294967295u};
  int n = 0;
  for (int i = 0; i < 40; i++) {
    uint8_t key[16]; keyFrom(i, key);
    const char* call = calls[i % 5];
    const uint8_t code = codes[i % 11];
    const uint16_t param = params[(i * 3) % 7];
    const uint32_t counter = counters[i % 6];
    const uint16_t session = static_cast<uint16_t>(i == 0 ? 1 : (i * 2654435761u) & 0xFFFF ? (i * 2654435761u) & 0xFFFF : 1);
    uint8_t wire[64];
    const Packet c = makeSysopCommand(session, call, key, {code, param, counter});
    const size_t wl = encodePacket(c, wire, sizeof wire);
    std::printf("CMD %s %s %u %u %u %u = %s\n", call, hex(key, 16).c_str(), session, code, param, static_cast<unsigned>(counter), hex(wire, wl).c_str());
    // risposta del ripetitore (nominativo diverso), con l'esito e i dati
    const uint8_t result = static_cast<uint8_t>(i % 5);
    const uint32_t data = (static_cast<uint32_t>(i & 1) << 24) | (static_cast<uint32_t>(10 + i % 8) << 16) | (i % 3 == 0 ? 0xFFFF : static_cast<uint32_t>(i * 7));
    const Packet r = makeSysopReply(session, "IZ0RPT", key, {code, result, counter, data});
    const size_t rl = encodePacket(r, wire, sizeof wire);
    Packet dec;
    SysopReply out;
    const bool ok = decodePacket(wire, rl, dec) && parseSysopReply(dec, key, out);
    std::printf("RPL IZ0RPT %s %u %u %u %u %u = %s %d\n", hex(key, 16).c_str(), session, code, result, static_cast<unsigned>(counter), static_cast<unsigned>(data), hex(wire, rl).c_str(), ok ? 1 : 0);
    // risposta alterata (un bit): la v2 la rifiuta
    uint8_t bad[64]; std::memcpy(bad, wire, rl); bad[rl - 3] ^= 0x01;
    const bool okBad = decodePacket(bad, rl, dec) && parseSysopReply(dec, key, out);
    std::printf("RPLBAD %s = %s %d\n", hex(key, 16).c_str(), hex(bad, rl).c_str(), okBad ? 1 : 0);
    // chiave sbagliata
    uint8_t other[16]; keyFrom(i + 1000, other);
    const bool okOther = decodePacket(wire, rl, dec) && parseSysopReply(dec, other, out);
    std::printf("RPLKEY %s = %s %d\n", hex(other, 16).c_str(), hex(wire, rl).c_str(), okOther ? 1 : 0);
    n++;
  }
  return n == 40 ? 0 : 1;
}
