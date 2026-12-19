// I punti di posizione verso il reflector (src/pos_uplink.h, refl_client.h REFL_POSIZIONE 83): frame, arrotondamenti, coda che aspetta il reflector, punti senza posizione.
#include <cstdio>
#include <cstring>
#include <deque>

#include "../src/pos_uplink.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)

using namespace v3;
using namespace v3::node;

struct Pt { char call[9]; uint8_t pos7[7]; bool valid; int rung; float rssi, snr; double at; };
struct FakeSrc {
  typedef Pt MobilePos;
  std::deque<Pt> q;
  bool peekMobilePos(Pt* o) const { if (q.empty()) return false; *o = q.front(); return true; }
  void dropMobilePos() { if (!q.empty()) q.pop_front(); }
};
struct FakeSink : PosSink {
  bool up = true; int accept = 1000; std::deque<refl::Posizione> got;
  bool online() override { return up; }
  bool sendPosition(const refl::Posizione& p) override { if (accept <= 0) return false; accept--; got.push_back(p); return true; }
};
static Pt pt(const char* c, double at, float rssi = -62.0f, float snr = 5.0f, bool valid = true, int rung = 10) {
  Pt p; std::memset(&p, 0, sizeof p); std::snprintf(p.call, sizeof p.call, "%s", c);
  p.pos7[0] = 1; p.pos7[1] = 0x80; p.pos7[4] = 0x80; p.valid = valid; p.rung = rung; p.rssi = rssi; p.snr = snr; p.at = at; return p;
}

struct Lk { char a[9], b[9]; float rssi; double at; };
struct FakeLinkSrc {
  typedef Lk MobileLink;
  std::deque<Lk> q;
  bool peekMobileLink(Lk* o) const { if (q.empty()) return false; *o = q.front(); return true; }
  void dropMobileLink() { if (!q.empty()) q.pop_front(); }
};
struct FakeLinkSink : LinkSink {
  bool up = true; std::deque<refl::Collegamento> got;
  bool online() override { return up; }
  bool sendLink(const refl::Collegamento& c) override { got.push_back(c); return true; }
};

int main() {
  {   // REFL_COLLEGAMENTO 84 (19/12/2026): 18 byte, andata e ritorno, coda che aspetta il reflector
    refl::Collegamento c; std::memset(&c, 0, sizeof c); std::snprintf(c.a, sizeof c.a, "IZ5FSN"); std::snprintf(c.b, sizeof c.b, "IU5HJU"); c.rssi = -38; c.ageS = 7;
    uint8_t f[32]; const size_t n = refl::encCollegamento(f, sizeof f, c);
    refl::Collegamento d; std::memset(&d, 0, sizeof d);
    CHECK(n == 18 && f[1] == 84 && refl::decCollegamento(f, n, &d) && !std::strcmp(d.a, "IZ5FSN") && !std::strcmp(d.b, "IU5HJU") && d.rssi == -38 && d.ageS == 7);
    CHECK(!refl::decCollegamento(f, n - 1, &d) && !refl::encCollegamento(f, 17, c));
    FakeLinkSrc src; Lk l; std::memset(&l, 0, sizeof l); std::snprintf(l.a, sizeof l.a, "IZ5FSN"); std::snprintf(l.b, sizeof l.b, "IU5HJU"); l.rssi = -38.4f; l.at = 90.0; src.q.push_back(l);
    FakeLinkSink sk; sk.up = false;
    CHECK(pumpLinks(src, sk, 100.0) == 0 && src.q.size() == 1 && "reflector giu': resta in coda");
    sk.up = true;
    CHECK(pumpLinks(src, sk, 100.0) == 1 && src.q.empty() && sk.got.size() == 1 && sk.got[0].rssi == -38 && sk.got[0].ageS == 10 && "partito con RSSI arrotondato e eta'");
  }

  {   // il frame: 21 byte, andata e ritorno
    refl::Posizione p; std::memset(&p, 0, sizeof p); std::snprintf(p.mobile, sizeof p.mobile, "IU5HJU"); p.pos[0] = 1; p.pos[3] = 0x55; p.rung = 10; p.rssi = -137; p.snr2 = -15; p.ageS = 300;
    uint8_t f[32]; const size_t n = refl::encPosizione(f, sizeof f, p); refl::Posizione q;
    CHECK(n == 21 && f[0] == 0x3E && f[1] == 83 && "21 byte, tipo 14, sottotipo 83");
    CHECK(refl::decPosizione(f, n, &q) && !std::strcmp(q.mobile, "IU5HJU") && q.pos[3] == 0x55 && q.rung == 10 && q.rssi == -137 && q.snr2 == -15 && q.ageS == 300 && "andata e ritorno: RSSI -137 dBm (oltre i 128 di un byte), SNR -7,5 dB, eta'");
    CHECK(refl::encPosizione(f, 20, p) == 0 && "buffer troppo piccolo: 0");
    CHECK(!refl::decPosizione(f, 20, &q) && "frame corto scartato");
    f[1] = 82; CHECK(!refl::decPosizione(f, n, &q) && "un altro sottotipo non e' una posizione");
  }
  {   // arrotondamenti e limiti
    const Pt a = pt("IK5ABC", 100.0, -62.4f, 5.26f); const refl::Posizione p = makePosizione(a, 130.0);
    CHECK(p.rssi == -62 && p.snr2 == 11 && p.ageS == 30 && p.rung == 10 && !std::strcmp(p.mobile, "IK5ABC") && "RSSI al dB, SNR al mezzo dB, eta' 30 s");
    const refl::Posizione q = makePosizione(pt("IK5ABC", 100.0, -62.6f, -40.0f), 90.0);
    CHECK(q.rssi == -63 && q.snr2 == -80 && q.ageS == 0 && "RSSI -62,6 -> -63; eta' mai negativa");
    CHECK(makePosizione(pt("IK5ABC", 0.0, -62.0f, 90.0f), 1e9).snr2 == 127 && makePosizione(pt("IK5ABC", 0.0), 1e9).ageS == 65535 && "SNR e eta' limitati");
  }
  {   // i punti partono in ordine; senza reflector restano; al ritorno partono con la loro eta'
    FakeSrc src; FakeSink sk; src.q.push_back(pt("IU5HJU", 10.0)); src.q.push_back(pt("IK5ABC", 20.0, -90.0f, -3.0f));
    sk.up = false;
    CHECK(pumpPositions(src, sk, 100.0) == 0 && src.q.size() == 2 && sk.got.empty() && "reflector giu': i punti restano in coda");
    sk.up = true;
    CHECK(pumpPositions(src, sk, 100.0) == 2 && src.q.empty() && sk.got.size() == 2 && "reflector su: partono tutti e due");
    CHECK(!std::strcmp(sk.got[0].mobile, "IU5HJU") && sk.got[0].ageS == 90 && !std::strcmp(sk.got[1].mobile, "IK5ABC") && sk.got[1].ageS == 80 && sk.got[1].rssi == -90 && "in ordine, con l'eta' vera (90 s e 80 s)");
  }
  {   // coda del collegamento piena: il punto resta e si riprova
    FakeSrc src; FakeSink sk; sk.accept = 1; src.q.push_back(pt("IU5HJU", 0.0)); src.q.push_back(pt("IK5ABC", 0.0)); src.q.push_back(pt("IZ5XYZ", 0.0));
    CHECK(pumpPositions(src, sk, 1.0) == 1 && src.q.size() == 2 && "uno accettato, gli altri restano");
    sk.accept = 5; CHECK(pumpPositions(src, sk, 2.0) == 2 && src.q.empty() && "al giro dopo partono");
  }
  {   // un punto senza posizione valida si scarta, gli altri passano
    FakeSrc src; FakeSink sk; src.q.push_back(pt("IU5HJU", 0.0, -60.0f, 1.0f, false)); src.q.push_back(pt("IK5ABC", 0.0));
    CHECK(pumpPositions(src, sk, 1.0) == 1 && src.q.empty() && sk.got.size() == 1 && !std::strcmp(sk.got[0].mobile, "IK5ABC") && "senza posizione valida: scartato");
  }
  std::printf("%s: %d controlli, %d falliti\n", "tests/test_pos_uplink.cpp", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
