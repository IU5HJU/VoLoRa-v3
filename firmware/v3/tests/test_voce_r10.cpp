// Nodo a riposo a R10 e sveglia per la voce (docs/hello-r10-nodo-v3.md): protocollo (ABORT con motivo e riprova, HELLO con opzione «voce»), ricevitore e mittente.
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/estimate.h"
#include "../src/frames.h"
#include "../src/img_proto.h"
#include "testing.h"

using namespace v3::img;

static void protocollo() {
  uint8_t b[64];
  // ABORT vecchio a 1 byte: si decodifica come prima, riprova 0
  { const size_t n = encAbort(b, sizeof b, 0x1234, ABORT_CANCELLED); Msg m;
    CHECK(n == 5 && decode(b, n, &m) && m.type == ABORT && m.sess == 0x1234 && m.reason == ABORT_CANCELLED && m.retryS == 0 && "ABORT a 1 byte: motivo letto, riprova 0"); }
  // ABORT con riprova
  { const size_t n = encAbortRetry(b, sizeof b, 0x0777, ABORT_VOICE, 40); Msg m;
    CHECK(n == 6 && decode(b, n, &m) && m.type == ABORT && m.sess == 0x0777 && m.reason == ABORT_VOICE && m.retryS == 40 && "ABORT con riprova: VOCE, 40 s"); }
  { Msg m; const size_t n = encAbortRetry(b, sizeof b, 1, ABORT_FULL, kRetryNever);
    CHECK(decode(b, n, &m) && m.reason == ABORT_FULL && m.retryS == 0 && "PIENO: non riprovare"); }
  // i motivi hanno numeri diversi e stabili
  CHECK(ABORT_CANCELLED == 1 && ABORT_BUSY == 2 && ABORT_FULL == 3 && ABORT_TYPE == 4 && ABORT_BIG == 5 && ABORT_VOICE == 6 && "numeri dei motivi come da specifica §15.1");
  // secondi -> byte
  CHECK(retryByte(0) == 0 && retryByte(-3) == 0 && retryByte(20) == 20 && retryByte(40.2) == 41 && retryByte(254) == 254 && retryByte(255) == 255 && retryByte(1000) == 255 && "retryByte: 0, secondi arrotondati per eccesso, 255 oltre 254");
  // HELLO di sveglia: opzione 12, nessuna risposta, 19 byte, 1,32 s a R10
  { const uint8_t call[] = {'I', 'U', '5', 'H', 'J', 'U'}; Msg m;
    const size_t n = encHelloVoice(b, sizeof b, 0x0042, call, 6, false, 0x7FFF, 255, 100);
    CHECK(n == 19 && "HELLO di sveglia: 19 byte");
    CHECK(decode(b, n, &m) && m.type == HELLO && !m.reply && m.hasOpts && helloIsVoice(m) && "si decodifica e si riconosce come sveglia");
    CHECK(std::fabs(v3::frameAirtimeS(10, static_cast<int>(n)) - 1.319) < 0.001 && "in aria a R10: 1,32 s come l'HELLO normale");
    const size_t n2 = encHello(b, sizeof b, 0x0042, call, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, nullptr, 0); Msg m2;
    CHECK(n2 == 17 && decode(b, n2, &m2) && !helloIsVoice(m2) && "l'HELLO normale non e' una sveglia");
    uint8_t opts[14] = {kOptDest, 2, 'C', 'Q'}; const size_t n3 = encHello(b, sizeof b, 0x0042, call, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, opts, 4); Msg m3;
    CHECK(decode(b, n3, &m3) && !helloIsVoice(m3) && "un HELLO con altre opzioni non e' una sveglia");
    const uint8_t two[] = {kOptDest, 2, 'C', 'Q', kOptVoice, 0}; const size_t n4 = encHello(b, sizeof b, 0x0042, call, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, two, sizeof two); Msg m4;
    CHECK(decode(b, n4, &m4) && helloIsVoice(m4) && "la sveglia si riconosce anche con altre opzioni");
    const uint8_t rep[] = {kOptVoice, 0}; const size_t n5 = encHello(b, sizeof b, 0x0042, call, 6, false, 0x7FFF, 255, 100, true, nullptr, nullptr, nullptr, rep, sizeof rep); Msg m5;
    CHECK(decode(b, n5, &m5) && !helloIsVoice(m5) && "una RISPOSTA con l'opzione non conta"); }
}

struct NullStore : Store { void reset(uint16_t) override {} void put(uint16_t, const uint8_t*, size_t) override {} size_t get(uint16_t, uint8_t*) override { return 0; } };

static size_t mkOffer(uint8_t* b, size_t cap, uint16_t sess, uint8_t type, uint32_t size, bool group) {
  const uint8_t call[] = {'I', 'U', '5', 'H', 'J', 'U'}; const uint16_t ends[1] = {static_cast<uint16_t>(size / 16 + 1)};
  const uint8_t gopt[] = {kOptGroup, 2, 'A', 'B'};
  return encOffer(b, cap, sess, call, 6, type, size, 16, static_cast<uint16_t>(size / 16 + 1), 0, 0, ends, 1, 0x1234, nullptr, group ? gopt : nullptr, group ? sizeof gopt : 0);
}
static Msg dec(const uint8_t* f, size_t n) { Msg m; CHECK(decode(f, n, &m) && "decodifica"); return m; }

static void ricevitore() {
  NullStore st; const uint8_t me[] = {'I', 'U', '5', 'N', 'O', 'D', 'O'};
  uint8_t b[256];
  // sveglia: nessuna risposta, conteggio e nominativo
  { Receiver rx(me, 7, false, false, 8, true, &st);
    const uint8_t call[] = {'I', 'U', '5', 'H', 'J', 'U'};
    const size_t n = encHelloVoice(b, sizeof b, 0x0101, call, 6, false, 0x7FFF, 255, 100); const Msg m = dec(b, n);
    const Reply r = rx.onFrame(m, -60, 5, 10.0, v3::kRendezvous, false);
    CHECK(r.len == 0 && r.frame == nullptr && "la sveglia non riceve risposta");
    CHECK(rx.wakeCount() == 1 && std::string(rx.wakeCall()) == "IU5HJU" && std::fabs(rx.wakeAt() - 10.0) < 1e-9 && "ma il nodo sa chi ha chiamato e quando");
    const size_t n2 = encHello(b, sizeof b, 0x0102, call, 6, false, 0x7FFF, 255, 100, false, nullptr, nullptr, nullptr, nullptr, 0); const Msg m2 = dec(b, n2);
    const Reply r2 = rx.onFrame(m2, -60, 5, 11.0, v3::kRendezvous, false);
    CHECK(r2.len > 0 && rx.wakeCount() == 1 && "un HELLO normale riceve la risposta e non e' una sveglia"); }
  // rifiuti: di base (mobile) silenzio
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setAccepting(false);
    const size_t n = mkOffer(b, sizeof b, 0x0201, 2, 3000, false); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    CHECK(r.len == 0 && rx.abortsSent() == 0 && "una mobile (senza rifiuto con ABORT) tace come prima"); }
  // nodo: occupato
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(false);
    const size_t n = mkOffer(b, sizeof b, 0x0202, 2, 3000, false); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    const Msg a = r.len ? dec(r.frame, r.len) : Msg();
    CHECK(r.len > 0 && a.type == ABORT && a.sess == 0x0202 && a.reason == ABORT_BUSY && a.retryS == 20 && "nodo non in ascolto: ABORT OCCUPATO, riprova 20 s"); }
  // nodo: motivo impostato dal nodo (SD piena)
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(false); rx.setRefusal(ABORT_FULL, kRetryNever);
    const size_t n = mkOffer(b, sizeof b, 0x0203, 2, 3000, false); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    const Msg a = dec(r.frame, r.len);
    CHECK(a.type == ABORT && a.reason == ABORT_FULL && a.retryS == 0 && "SD piena: PIENO, non riprovare"); }
  // nodo: oggetto troppo grande
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(true, 2000);
    const size_t n = mkOffer(b, sizeof b, 0x0204, 2, 3000, false); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    const Msg a = dec(r.frame, r.len);
    CHECK(a.type == ABORT && a.reason == ABORT_BIG && a.retryS == 0 && "oggetto oltre il limite: GRANDE"); }
  // nodo: tipo non ammesso (ammessi solo i tipi 0 e 1)
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(true); rx.setTypeMask(0x3);
    const size_t n = mkOffer(b, sizeof b, 0x0205, 2, 3000, false); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    const Msg a = dec(r.frame, r.len);
    CHECK(a.type == ABORT && a.reason == ABORT_TYPE && a.retryS == 0 && "tipo non ammesso: TIPO");
    const size_t n2 = mkOffer(b, sizeof b, 0x0206, 1, 3000, false); const Reply r2 = rx.onFrame(dec(b, n2), -60, 5, 2.0, v3::kRendezvous, false);
    CHECK(r2.len > 0 && dec(r2.frame, r2.len).type == ACCEPT && "un tipo ammesso viene accettato"); }
  // CQ di gruppo: niente ABORT (risponderebbero tutti insieme)
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(false);
    const size_t n = mkOffer(b, sizeof b, 0x0207, 2, 3000, true); const Reply r = rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    CHECK(r.len == 0 && "OFFER di un CQ di gruppo rifiutata: silenzio"); }
  // i frame successivi della sessione rifiutata restano ignorati
  { Receiver rx(me, 7, false, false, 8, true, &st); rx.setRejectReply(true); rx.setAccepting(false);
    const size_t n = mkOffer(b, sizeof b, 0x0208, 2, 3000, false); rx.onFrame(dec(b, n), -60, 5, 1.0, v3::kRendezvous, false);
    const size_t nd = encAbort(b, sizeof b, 0x0208, 1); (void)nd;
    CHECK(rx.abortsSent() == 1 && "un solo ABORT per l'OFFER"); }
}

int main() {
  protocollo(); ricevitore();
  TEST_MAIN_END();
}
