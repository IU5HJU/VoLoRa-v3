// I testi V2 del nodo senza la voce (src/node_v2text.h) contro il codice VERO della v2 (lib/voicecore).
#include <cstdio>
#include <string>

#include "../lib/voicecore/packet.cpp"
#include "../lib/voicecore/position.cpp"
#include "../lib/voicecore/profile.cpp"
#include "../src/data_request.h"
#include "../src/node_v2text.h"
#include "testing.h"

using namespace v3;

int main() {
  uint8_t f[256]; v2text::Rx rx;
  // parametri radio: quelli della voce Standard della v2
  const v2text::Params p = v2text::standardParams();
  CHECK(p.sf == 7 && p.bwKhz == 250.0f && p.cr == 5 && p.preamble == 12 && p.sync == 0x4C && "parametri radio dei testi: SF7, BW 250, CR 4/5, preambolo 12, sync 0x4C");
  // un testo del dialogo dei dati
  char t[80]; dr::encodeRequest(t, sizeof t, "IU5HJU", "IU5HJU/N", 2, 38000);
  const size_t n = v2text::encode("IU5HJU", t, 0x1234, f, sizeof f);
  CHECK(n > 0 && n < 100 && "il testo della richiesta entra in un frame");
  CHECK(v2text::decode(f, n, &rx) && std::string(rx.from) == "IU5HJU" && std::string(rx.text) == t && rx.session == 0x1234 && !rx.beacon && "il frame si decodifica: nominativo, testo, sessione");
  dr::Msg m; CHECK(dr::parse(rx.text, &m) && m.type == dr::Type::Request && std::string(m.to) == "IU5HJU/N" && "e il testo si interpreta come richiesta dei dati");
  // dal nodo: nominativo con /N
  dr::encodeReply(t, sizeof t, "IU5HJU/N", "IU5HJU", true);
  const size_t n2 = v2text::encode("IU5HJU/N", t, 7, f, sizeof f);
  CHECK(n2 > 0 && v2text::decode(f, n2, &rx) && std::string(rx.from) == "IU5HJU/N" && std::string(rx.text) == "V3 IU5HJU/N>IU5HJU SI" && "la risposta del nodo con il nominativo /N");
  // l'identificativo del nodo e il testo di consegna
  dr::encodeNodeId(t, sizeof t, "IU5HJU/N");
  CHECK(v2text::encode("IU5HJU/N", t, 8, f, sizeof f) > 0 && "il testo di ID del nodo");
  CHECK(v2text::encode("IU5HJU/N", "IU5HJU: consegnato a IK5PWR", 9, f, sizeof f) > 0 && "il testo «consegnato a …»");
  // rifiuti
  CHECK(v2text::encode("IU5HJU", "ciao {x}", 1, f, sizeof f) == 0 && "testo con graffe: rifiutato (regola della v2)");
  CHECK(v2text::encode("N0CALL", "ciao", 1, f, sizeof f) == 0 && "nominativo segnaposto: non si trasmette");
  CHECK(v2text::encode("IU5HJU-ND", "ciao", 1, f, sizeof f) == 0 && "nominativo non valido: rifiutato");
  CHECK(!v2text::decode(f, 3, &rx) && "frame troppo corto");
  uint8_t junk[40]; for (int i = 0; i < 40; i++) junk[i] = static_cast<uint8_t>(i * 37 + 5);
  CHECK(!v2text::decode(junk, sizeof junk, &rx) && "rumore: non e' un testo");
  // un frame V3 dei dati non e' un testo V2
  uint8_t v3f[64] = {3, 0, 1, 2, 3, 4, 5, 6, 7, 8};
  CHECK(!v2text::decode(v3f, sizeof v3f, &rx) && "un frame dei dati V3 non e' un testo V2");
  // seconda copia
  v2text::Dedupe d;
  CHECK(d.isNew("IU5HJU", 0x1234) && !d.isNew("IU5HJU", 0x1234) && d.isNew("IU5HJU", 0x1235) && d.isNew("IK5PWR", 0x1234) && "la seconda copia si scarta");
  bool wrap = true; for (uint16_t i = 100; i < 120; i++) wrap = wrap && d.isNew("IU5HJU", i);
  CHECK(wrap && d.isNew("IU5HJU", 0x1234) && "dopo molti testi le sessioni vecchie escono dalla memoria");
  TEST_MAIN_END();
}
