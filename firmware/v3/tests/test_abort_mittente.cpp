// Il mittente riceve un ABORT (docs/hello-r10-nodo-v3.md 15.3): l'invio si ferma subito con motivo e riprova; un ABORT di un'altra sessione non lo tocca.
#include "sim_world.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static bool senderDone(World& w) { return w.st[0]->sendFinished(); }

struct Fix {
  World w; MemStore sa, sb; Station a, b; std::vector<uint8_t> obj; uint16_t ends[2];
  static const uint8_t* ca() { static const uint8_t c[] = {'I', 'U', '5', 'H', 'J', 'U'}; return c; }
  static const uint8_t* cb() { static const uint8_t c[] = {'I', 'K', '5', 'X', 'Y', 'Z'}; return c; }
  Fix() : w(1, ChannelParams{-35.0, 0, 0, 1, "fisso"}), a(ca(), 6, false, false, &w.radio[0], &sa), b(cb(), 6, false, false, &w.radio[1], &sb), obj(20000) {
    w.st[0] = &a; w.st[1] = &b; std::mt19937_64 o(5); for (auto& x : obj) x = static_cast<uint8_t>(o() & 255);
    const int np = (static_cast<int>(obj.size()) + kPiece - 1) / kPiece; ends[0] = static_cast<uint16_t>(np / 2); ends[1] = static_cast<uint16_t>(np);
  }
  void send(uint16_t sess) { a.startSend(obj.data(), obj.size(), ends, 2, 3600.0, sess); }
};

int main() {
  {   // il nodo rifiuta l'OFFER: OCCUPATO, riprova fra 20 s
    Fix f; f.b.receiver().setRejectReply(true); f.b.receiver().setAccepting(false); f.b.receiver().setRefusal(ABORT_BUSY, 20);
    f.send(0x0101); f.w.run(3600.0, senderDone);
    CHECK(f.a.sendFinished() && !f.a.sendOk() && f.a.sendFailure() == FAIL_ABORT, "rifiuto: l'invio finisce con FAIL_ABORT (fine %d, motivo %d)", f.a.sendFinished(), (int)f.a.sendFailure());
    CHECK(f.a.sendAbortReason() == ABORT_BUSY && f.a.sendAbortRetryS() == 20, "motivo OCCUPATO e riprova 20 s (letti %d e %d)", f.a.sendAbortReason(), f.a.sendAbortRetryS());
    CHECK(f.w.t < 120.0, "ci si ferma subito, senza aspettare i timeout (%.0f s)", f.w.t);
    CHECK(f.b.receiver().abortsSent() == 1, "un solo ABORT");
  }
  {   // PIENO: non riprovare
    Fix f; f.b.receiver().setRejectReply(true); f.b.receiver().setAccepting(false); f.b.receiver().setRefusal(ABORT_FULL, kRetryNever);
    f.send(0x0102); f.w.run(3600.0, senderDone);
    CHECK(f.a.sendFailure() == FAIL_ABORT && f.a.sendAbortReason() == ABORT_FULL && f.a.sendAbortRetryS() == 0, "PIENO: riprova 0 (mai)");
  }
  {   // ABORT a meta' trasferimento: «interrotto per voce, riprova fra 40 s»
    Fix f; bool injected = false; double tInj = 0, nextTry = 0; int sentAfter = 0;
    f.w.tickHook = [&](double t) {
      // il nodo manda l'ABORT appena puo' (durante una raffica del mittente il frame si perde): lo ripete una volta al secondo finche' il mittente non si ferma
      if (f.a.sendPhase() == 5 && f.a.piecesAcked() > 20 && !f.a.sendFinished() && t >= nextTry) {
        if (!injected) { injected = true; tInj = t; }
        nextTry = t + 1.0; uint8_t buf[16]; const size_t n = encAbortRetry(buf, sizeof buf, 0x0103, ABORT_VOICE, 40);
        f.w.radio[1].setRung(f.a.link().rung); f.w.radio[1].transmit(buf, n);
      }
    };
    f.send(0x0103); f.w.run(3600.0, senderDone);
    CHECK(injected, "l'ABORT e' stato mandato a trasferimento avviato");
    CHECK(f.a.sendFailure() == FAIL_ABORT && f.a.sendAbortReason() == ABORT_VOICE && f.a.sendAbortRetryS() == 40, "interrotto per voce, riprova 40 s (%d, motivo %d, riprova %d)", (int)f.a.sendFailure(), f.a.sendAbortReason(), f.a.sendAbortRetryS());
    CHECK(f.w.t - tInj < 15.0, "l'invio si ferma entro pochi secondi dall'ABORT (%.1f s)", f.w.t - tInj);
    CHECK(!f.b.receiver().hasDone(), "l'oggetto non risulta consegnato");
    (void)sentAfter;
  }
  {   // ABORT di un'altra sessione: non tocca l'invio
    Fix f; bool injected = false;
    f.w.tickHook = [&](double) {
      if (!injected && f.a.sendPhase() == 5 && f.a.piecesAcked() > 20) {
        injected = true; uint8_t buf[16]; const size_t n = encAbortRetry(buf, sizeof buf, 0x0999, ABORT_VOICE, 40);
        f.w.radio[1].setRung(f.a.link().rung); f.w.radio[1].transmit(buf, n);
      }
    };
    f.send(0x0104); f.w.run(3600.0, senderDone);
    CHECK(injected && f.a.sendOk() && f.b.receiver().hasDone() && f.b.receiver().doneOk(), "un ABORT di un'altra sessione non ferma l'invio: consegnato");
  }
  std::printf("%d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
