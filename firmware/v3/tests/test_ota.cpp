// L'aggiornamento OTA del nodo (docs/ota-nodo-v3.md): SHA-256 e CRC a blocchi, la busta del firmware (ota_image.h) contro i vettori del riferimento Python (tests/vettori/ota.txt),
// l'appoggio con la ripresa (ota_stage.h), l'applicazione sulla partizione con tutti i guasti possibili e il ritorno indietro (ota_boot.h).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../lib/voicecore/sha256.cpp"
#include "../src/ota_boot.h"
#include "../src/ota_stage.h"

using namespace v3::ota;
static int g_fails = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
typedef std::vector<uint8_t> Bytes;

static Bytes unhex(const std::string& h) { Bytes v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(static_cast<uint8_t>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16))); return v; }
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; for (size_t i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; } return s; }
static const uint8_t KEY[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

// Una busta di prova costruita dal C++ (come farebbe tools/ota_image.py)
static Bytes makeImage(size_t payloadLen, uint16_t version, bool sign = true, uint8_t board = kBoardT3V161, uint8_t role = kRoleNode, uint16_t minFrom = 0, const char* tag = "b7ff633", unsigned seed = 1) {
  Bytes p(payloadLen); uint32_t x = seed * 2654435761u + 1; for (auto& b : p) { x = x * 1664525u + 1013904223u; b = static_cast<uint8_t>(x >> 24); }
  p[0] = kEspImageMagic;
  Header h; h.board = board; h.role = role; h.version = version; h.minFrom = minFrom; h.length = static_cast<uint32_t>(p.size()); h.crc = crc32Update(0, p.data(), p.size());
  std::snprintf(h.tag, sizeof h.tag, "%s", tag);
  Sha256Stream s; s.update(p.data(), p.size()); s.final(h.sha);
  uint8_t hb[kHeaderBytes]; buildHeader(hb, h, sign ? KEY : nullptr, sizeof KEY);
  Bytes out(hb, hb + kHeaderBytes); out.insert(out.end(), p.begin(), p.end());
  return out;
}
static Policy policy(uint16_t running = 100) { Policy p; p.board = kBoardT3V161; p.role = kRoleNode; p.running = running; p.key = KEY; p.keyLen = sizeof KEY; return p; }

struct RamStorage : Storage {
  Bytes m; uint64_t cap; bool failWrite = false; int writes = 0;
  explicit RamStorage(uint64_t c = 4ull * 1024 * 1024) : m(0), cap(c) {}
  bool write(uint64_t off, const uint8_t* d, size_t n) override { if (failWrite) return false; if (off + n > cap) return false; if (m.size() < off + n) m.resize(off + n); std::memcpy(m.data() + off, d, n); writes++; return true; }
  size_t read(uint64_t off, uint8_t* buf, size_t n) override { if (off >= m.size()) return 0; const size_t k = std::min<size_t>(n, m.size() - off); std::memcpy(buf, m.data() + off, k); return k; }
  uint64_t capacity() const override { return cap; }
};

struct FakePart : PartitionOps {
  Bytes data; bool failBegin = false, failWrite = false, failEnd = false, failBoot = false, corrupt = false, began = false, booted = false, prev = false, aborted = false; uint32_t size = 0;
  bool begin(uint32_t s) override { if (failBegin) return false; size = s; data.clear(); began = true; return true; }
  bool write(const uint8_t* d, size_t n) override { if (failWrite && data.size() > 600) return false; data.insert(data.end(), d, d + n); return true; }
  bool end() override { return !failEnd; }
  size_t readBack(uint32_t off, uint8_t* buf, size_t n) override { if (off >= data.size()) return 0; const size_t k = std::min<size_t>(n, data.size() - off); std::memcpy(buf, data.data() + off, k); if (corrupt) buf[0] ^= 1; return k; }
  bool setBoot() override { if (failBoot) return false; booted = true; return true; }
  bool bootPrevious() override { prev = true; return true; }
  void abort() override { aborted = true; }
  uint8_t newSlot() const override { return 1; }
  uint8_t runningSlot() const override { return 0; }
};

static void testPrimitives() {
  Sha256Stream s; uint8_t d[32];
  s.update(reinterpret_cast<const uint8_t*>("abc"), 3); s.final(d);
  CHECK(hex(d, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 di abc");
  for (size_t n : {0u, 1u, 55u, 56u, 63u, 64u, 65u, 119u, 120u, 1000u, 4097u}) {                      // a blocchi qualunque, uguale alla versione di un colpo solo della v2
    Bytes m(n); for (size_t i = 0; i < n; i++) m[i] = static_cast<uint8_t>(i * 31 + 7);
    uint8_t a[32], b[32]; lcr::sha256(m.data(), n, a);
    Sha256Stream t; for (size_t i = 0; i < n; i += 37) t.update(m.data() + i, std::min<size_t>(37, n - i)); t.final(b);
    CHECK(std::memcmp(a, b, 32) == 0, "SHA-256 a blocchi di %zu byte", n);
  }
  CHECK(crc32Update(0, reinterpret_cast<const uint8_t*>("123456789"), 9) == 0xCBF43926u, "CRC-32 di 123456789");
  const uint8_t x[] = {1, 2, 3, 4, 5, 6}; CHECK(crc32Update(crc32Update(0, x, 2), x + 2, 4) == crc32Update(0, x, 6), "CRC-32 a blocchi");
}

static void testImage() {
  const Bytes img = makeImage(5000, 120);
  MemSource src(img.data(), img.size());
  Header h; CHECK(verify(src, policy(), &h) == Verdict::Ok && h.version == 120 && h.length == 5000 && !std::strcmp(h.tag, "b7ff633") && h.isSigned(), "busta valida: firmata, versione 120");
  auto vd = [&](const Bytes& b, const Policy& p) { MemSource s(b.data(), b.size()); return verify(s, p); };
  { Policy p = policy(); p.board = kBoardTBeam1262; CHECK(vd(img, p) == Verdict::WrongBoard, "altra scheda: rifiutata"); }
  { Policy p = policy(); p.role = kRoleMobile; CHECK(vd(img, p) == Verdict::WrongRole, "altro ruolo: rifiutata"); }
  CHECK(vd(img, policy(120)) == Verdict::NotNewer && vd(img, policy(130)) == Verdict::NotNewer, "versione uguale o piu' vecchia: rifiutata");
  { Policy p = policy(130); p.allowDowngrade = true; CHECK(vd(img, p) == Verdict::Ok, "con allowDowngrade si puo' tornare indietro a mano"); }
  { Policy p = policy(100); p.badVersion = 120; CHECK(vd(img, p) == Verdict::NotNewer, "una versione tornata indietro non si reinstalla da sola"); }
  CHECK(vd(makeImage(500, 120, true, kBoardT3V161, kRoleNode, 110), policy(100)) == Verdict::TooOld, "serve prima una versione piu' recente (minFrom)");
  CHECK(vd(makeImage(500, 120, true, kBoardT3V161, kRoleNode, 100), policy(100)) == Verdict::Ok, "minFrom uguale alla versione in funzione: va bene");
  CHECK(vd(makeImage(500, 120, false), policy()) == Verdict::Unsigned, "non firmata: un nodo con la regola di base la rifiuta");
  { Policy p = policy(); p.requireSigned = false; CHECK(vd(makeImage(500, 120, false), p) == Verdict::Ok, "non firmata, ma la regola e' tolta (prove)"); }
  { Policy p = policy(); p.key = nullptr; CHECK(vd(img, p) == Verdict::BadSignature, "firmata ma senza chiave per controllarla: no"); }
  { const uint8_t other[16] = {9}; Policy p = policy(); p.key = other; CHECK(vd(img, p) == Verdict::BadSignature, "chiave di un altro nodo: firma sbagliata"); }
  Bytes b = img; b[kHeaderBytes + 100] ^= 4; CHECK(vd(b, policy()) == Verdict::BadCrc, "un bit nel programma: CRC");
  b = img; b[70] ^= 1; CHECK(vd(b, policy()) == Verdict::BadSignature, "un bit nella firma");
  b = img; b[9] ^= 1; CHECK(vd(b, policy()) == Verdict::BadSignature, "un bit nella versione (coperta dalla firma)");
  b = img; b[0] = 'X'; CHECK(vd(b, policy()) == Verdict::BadMagic, "magic");
  b = img; b[4] = 2; CHECK(vd(b, policy()) == Verdict::BadFormat, "formato");
  b = img; b[29] = 1; CHECK(vd(b, policy()) == Verdict::BadReserved, "riservati");
  b = img; b.resize(b.size() - 1); CHECK(vd(b, policy()) == Verdict::TooShort, "troncata");
  b = img; b.resize(50); CHECK(vd(b, policy()) == Verdict::TooShort, "meno dell'intestazione");
  // il programma con il CRC giusto ma contenuto cambiato (si falsifica con 4 byte): lo SHA-256 lo prende. Qui: payload diverso, CRC ricalcolato, intestazione NON rifirmata
  { Bytes forged = img; forged[kHeaderBytes + 10] ^= 0xFF; uint32_t crc = crc32Update(0, forged.data() + kHeaderBytes, 5000); put32(forged.data() + 16, crc);
    CHECK(vd(forged, policy()) == Verdict::BadSignature || vd(forged, policy()) == Verdict::BadHash, "CRC ricalcolato non basta: firma o SHA-256 lo smascherano"); }
  { Bytes p2 = makeImage(500, 120); p2[kHeaderBytes] = 0x00; CHECK(vd(p2, policy()) == Verdict::NotAnApp, "il primo byte non e' quello di un'immagine ESP32"); }
  { Bytes big = img; put32(big.data() + 12, kMaxPayload + 1); CHECK(vd(big, policy()) == Verdict::TooBig, "piu' grande della partizione"); }
  { Bytes z = img; put32(z.data() + 12, 0); CHECK(vd(z, policy()) == Verdict::BadLength, "lunghezza zero"); }
}

static void testVectors(const std::string& dir) {
  std::ifstream f(dir + "/ota.txt");
  if (!f) { std::printf("manca ota.txt\\n"); g_fails++; return; }
  std::string line; int nimg = 0, nv = 0;
  while (std::getline(f, line)) {
    std::istringstream is(line); std::string kind, id; is >> kind >> id;
    if (kind == "OTAIMG") {
      int board, role, version, minFrom, sgn; std::string tag, shaHex, eq, h; is >> board >> role >> version >> minFrom >> tag >> sgn >> shaHex >> eq >> h;
      const Bytes b = unhex(h);
      Header hd; CHECK(parseHeader(b.data(), b.size(), &hd) == Verdict::Ok && hd.board == board && hd.role == role && hd.version == version && hd.minFrom == minFrom && hd.isSigned() == (sgn != 0) && hex(hd.sha, 32) == shaHex && (tag == "-" ? hd.tag[0] == 0 : tag == hd.tag), "OTAIMG %s: intestazione", id.c_str());
      nimg++;
    } else if (kind == "OTAV") {
      std::string h, eq, msg; int ok; is >> h >> ok >> eq >> msg;
      // la busta vale se il riferimento Python la da' per valida; qui la policy accetta qualunque scheda, ruolo e versione (il riferimento Python non li controlla) e vuole la chiave solo se firmata
      const Bytes b = unhex(h); MemSource s(b.data(), b.size());
      Header hd; Policy p = policy(65535); p.requireSigned = false; p.allowDowngrade = true;
      if (b.size() >= kHeaderBytes && !std::memcmp(b.data(), "VL3F", 4)) { p.board = b[5]; p.role = b[6]; }
      const Verdict v = verify(s, p, &hd);
      CHECK((v == Verdict::Ok) == (ok != 0), "OTAV %s: C++ %s, Python %s", id.c_str(), verdictText(v), msg.c_str());
      if (!ok) {
        const bool match = (msg == "CRC_sbagliato" && v == Verdict::BadCrc) || (msg == "firma_sbagliata" && v == Verdict::BadSignature) || (msg == "troppo_corta" && v == Verdict::TooShort)
                           || (msg == "non_e'_un_firmware_VoLoRa" && v == Verdict::BadMagic) || (msg == "non_e'_un'immagine_ESP32" && v == Verdict::NotAnApp) || (msg == "SHA-256_sbagliato" && v == Verdict::BadHash);
        CHECK(match, "OTAV %s: stesso motivo (C++ '%s', Python '%s')", id.c_str(), verdictText(v), msg.c_str());
      }
      nv++;
    }
  }
  CHECK(nimg == 30 && nv == 180, "vettori letti: %d buste, %d verifiche", nimg, nv);
}

static void feed(Stage& st, const Bytes& img, const std::vector<uint32_t>& order, Put* last = nullptr) {
  for (uint32_t g : order) {
    const size_t off = static_cast<size_t>(g) * kGranule, n = std::min<size_t>(kGranule, img.size() - off);
    const Put r = st.put(off, img.data() + off, n); if (last) *last = r;
  }
}
static std::vector<uint32_t> seq(uint32_t from, uint32_t to) { std::vector<uint32_t> v; for (uint32_t i = from; i < to; i++) v.push_back(i); return v; }

static void testStage() {
  const Bytes img = makeImage(20000, 130); const uint32_t gr = static_cast<uint32_t>((img.size() + kGranule - 1) / kGranule);
  { RamStorage ram; Stage st(ram, policy()); Put last = Put::Ok;                                         // in ordine
    feed(st, img, seq(0, gr), &last);
    CHECK(last == Put::Complete && st.complete() && st.received() == gr && st.nextMissing() == -1, "in ordine: completa (%u pezzi)", gr);
    CHECK(!st.stagedValid() && st.finish() == Verdict::Ok && st.stagedValid() && st.stagedVersion() == 130, "finish: l'immagine e' pronta, versione 130"); }
  { RamStorage ram; Stage st(ram, policy()); std::vector<uint32_t> o = seq(1, gr); std::swap(o[3], o[40]); std::swap(o[10], o[70]); std::swap(o[0], o[77]);       // fuori ordine, con lo 0 per primo
    o.insert(o.begin(), 0); Put last; feed(st, img, o, &last);
    CHECK(last == Put::Complete && st.finish() == Verdict::Ok, "fuori ordine: completa e verifica"); }
  { RamStorage ram; Stage st(ram, policy()); Put r = st.put(256, img.data() + 256, 256);
    CHECK(r == Put::NeedHeader && !st.haveHeader(), "senza intestazione si accetta solo il pezzo 0"); }
  { RamStorage ram; Stage st(ram, policy()); feed(st, img, seq(0, 20)); const int before = ram.writes; feed(st, img, seq(0, 20));
    CHECK(ram.writes == before && st.received() == 20, "pezzi duplicati: non si riscrivono e non si contano due volte"); }
  { RamStorage ram; Stage st(ram, policy()); feed(st, img, seq(0, gr)); Bytes bad = img; bad[kHeaderBytes + 9000] ^= 2;                    // un pezzo rovinato in volo
    RamStorage ram2; Stage st2(ram2, policy()); feed(st2, bad, seq(0, gr));
    CHECK(st2.complete() && st2.finish() == Verdict::BadCrc && !st2.stagedValid(), "un pezzo rovinato: completo ma la verifica lo scarta"); }
  { RamStorage ram; Stage st(ram, policy()); const Bytes other = makeImage(300, 130, true, kBoardTBeam1262);
    CHECK(st.put(0, other.data(), kGranule) == Put::Rejected && st.rejectedWhy() == Verdict::WrongBoard && !st.haveHeader() && ram.writes == 0, "altra scheda: rifiutata al primo pezzo, niente scritto");
    const Bytes uns = makeImage(300, 130, false); CHECK(st.put(0, uns.data(), kGranule) == Put::Rejected && st.rejectedWhy() == Verdict::Unsigned, "non firmata: rifiutata al primo pezzo");
    const Bytes old = makeImage(300, 90); CHECK(st.put(0, old.data(), kGranule) == Put::Rejected && st.rejectedWhy() == Verdict::NotNewer, "versione vecchia: rifiutata al primo pezzo"); }
  { RamStorage ram(1000); Stage st(ram, policy()); CHECK(st.put(0, img.data(), kGranule) == Put::Rejected && st.rejectedWhy() == Verdict::TooBig, "non sta nell'appoggio: rifiutata"); }
  { RamStorage ram; Stage st(ram, policy()); st.put(0, img.data(), kGranule);
    CHECK(st.put(128, img.data(), kGranule) == Put::BadSize, "offset non multiplo di 256") ;
    CHECK(st.put(256, img.data() + 256, 100) == Put::BadSize, "pezzo corto che non e' l'ultimo");
    CHECK(st.put(static_cast<uint64_t>(gr) * kGranule, img.data(), 10) == Put::BadOffset, "oltre la fine"); }
  { RamStorage ram; ram.failWrite = true; Stage st(ram, policy()); CHECK(st.put(0, img.data(), kGranule) == Put::StorageError && st.received() == 0, "scrittura fallita: errore, il pezzo non conta"); }
  // ripresa dopo un riavvio: mappa salvata, la ricezione continua dal primo pezzo che manca
  { RamStorage ram; Stage st(ram, policy()); feed(st, img, seq(0, 30)); Bytes meta(kMetaMax); const size_t mn = st.saveMeta(meta.data(), meta.size());
    CHECK(mn > 0 && st.nextMissing() == 30, "ripresa: dopo 30 pezzi manca il 30");
    Stage st2(ram, policy()); CHECK(st2.loadMeta(meta.data(), mn) && st2.received() == 30 && st2.nextMissing() == 30 && st2.haveHeader(), "dopo il riavvio la mappa si ricarica");
    feed(st2, img, seq(30, gr)); CHECK(st2.complete() && st2.finish() == Verdict::Ok, "e si finisce da dove si era");
    Bytes bad = meta; bad[20] ^= 1; Stage st3(ram, policy()); CHECK(!st3.loadMeta(bad.data(), mn), "mappa rovinata: rifiutata");
    Policy newer = policy(131); Stage st4(ram, newer); CHECK(!st4.loadMeta(meta.data(), mn), "con una versione in funzione piu' nuova l'appoggio non e' piu' valido");
    RamStorage empty; Stage st5(empty, policy()); CHECK(!st5.loadMeta(meta.data(), mn), "appoggio vuoto o cambiato: mappa rifiutata"); }
}

static void testApply() {
  const Bytes img = makeImage(30000, 140);
  { MemSource s(img.data(), img.size()); FakePart part; BootRecord rec; Verdict why;
    CHECK(apply(s, part, policy(100), &rec, &why) == Apply::Ok && part.booted && part.data.size() == 30000 && rec.state == BootState::Pending && rec.tries == 0 && rec.prevVersion == 100 && rec.newVersion == 140 && rec.newSlot == 1, "applicazione riuscita: scritto, riletto, prossimo avvio impostato, registro in prova");
    CHECK(std::memcmp(part.data.data(), img.data() + kHeaderBytes, 30000) == 0, "la partizione contiene il programma, senza l'intestazione"); }
  { Bytes bad = img; bad[kHeaderBytes + 5] ^= 1; MemSource s(bad.data(), bad.size()); FakePart part; BootRecord rec; Verdict why;
    CHECK(apply(s, part, policy(100), &rec, &why) == Apply::VerifyFailed && why == Verdict::BadCrc && !part.began && !part.booted && rec.state == BootState::Normal, "immagine rovinata: non si tocca nemmeno la partizione"); }
  struct Case { const char* name; void (*set)(FakePart&); Apply want; };
  const Case cases[] = {
    {"nessuna partizione libera", [](FakePart& p) { p.failBegin = true; }, Apply::NoSlot},
    {"scrittura fallita a meta'", [](FakePart& p) { p.failWrite = true; }, Apply::WriteFailed},
    {"controllo del sistema fallito", [](FakePart& p) { p.failEnd = true; }, Apply::EndFailed},
    {"partizione riletta diversa", [](FakePart& p) { p.corrupt = true; }, Apply::ReadBackFailed},
    {"impostazione dell'avvio fallita", [](FakePart& p) { p.failBoot = true; }, Apply::BootFailed},
  };
  for (const Case& c : cases) {
    MemSource s(img.data(), img.size()); FakePart part; c.set(part); BootRecord rec;
    CHECK(apply(s, part, policy(100), &rec, nullptr) == c.want && !part.booted && rec.state == BootState::Normal && rec.newVersion == 0, "guasto «%s»: l'avvio resta quello di prima e il registro non cambia", c.name);
  }
  CHECK(canApplyNow(false, false) && !canApplyNow(true, false) && !canApplyNow(false, true), "mai con una voce in corso, ne' due volte insieme");
}

static void testBoot() {
  BootRecord r; CHECK(onBoot(&r) == BootAction::Run && r.state == BootState::Normal, "avvio normale: niente da fare");
  r.state = BootState::Pending; r.tries = 0; r.prevVersion = 100; r.newVersion = 140;
  CHECK(onBoot(&r) == BootAction::Run && r.tries == 1, "primo avvio del firmware nuovo: in prova (1)");
  CHECK(onBoot(&r) == BootAction::Run && r.tries == 2 && onBoot(&r) == BootAction::Run && r.tries == 3, "se si pianta e si riavvia: 2, 3");
  CHECK(onBoot(&r) == BootAction::Rollback && r.state == BootState::RolledBack && r.badVersion == 140, "al quarto avvio senza conferma si torna indietro e la 140 e' segnata come cattiva");
  CHECK(onBoot(&r) == BootAction::Run && r.state == BootState::RolledBack, "dopo il ritorno indietro si va avanti col vecchio");
  // conferma
  BootRecord c; c.state = BootState::Pending; c.tries = 2; c.newVersion = 140;
  Health h; h.radioOk = true; h.uptimeS = 60; CHECK(!healthy(h), "troppo presto per confermare");
  h.uptimeS = 200; h.radioOk = false; CHECK(!healthy(h), "radio non viva: non si conferma");
  h.radioOk = true; h.loopAlive = false; CHECK(!healthy(h), "anello principale fermo: non si conferma");
  h.loopAlive = true; CHECK(healthy(h) && confirm(&c) && c.state == BootState::Normal && c.tries == 0 && !confirm(&c), "sano e abbastanza a lungo: confermato (una volta sola)");
  CHECK(onBoot(&c) == BootAction::Run && c.tries == 0, "dopo la conferma gli avvii non contano piu'");
  // registro: byte e CRC
  uint8_t b[kBootRecordBytes]; BootRecord w; w.state = BootState::Pending; w.tries = 2; w.prevVersion = 100; w.newVersion = 140; w.badVersion = 99; w.prevSlot = 0; w.newSlot = 1; packRecord(w, b);
  BootRecord x; CHECK(unpackRecord(b, sizeof b, &x) && x.state == BootState::Pending && x.tries == 2 && x.prevVersion == 100 && x.newVersion == 140 && x.badVersion == 99 && x.newSlot == 1, "il registro si salva e si rilegge");
  b[5] ^= 1; CHECK(!unpackRecord(b, sizeof b, &x), "registro rovinato: scartato (si parte come se niente fosse)");
  // il ciclo completo: applica, riavvia piu' volte senza conferma, ritorno indietro, e la versione cattiva non si reinstalla
  { const Bytes img = makeImage(5000, 150); MemSource s(img.data(), img.size()); FakePart part; BootRecord rec;
    CHECK(apply(s, part, policy(140), &rec, nullptr) == Apply::Ok, "applica la 150 sopra la 140");
    BootAction a = BootAction::Run; for (int i = 0; i < 4; i++) a = onBoot(&rec);
    CHECK(a == BootAction::Rollback && rollback(part) && part.prev && rec.badVersion == 150, "il 150 non si conferma mai: quarto avvio, ritorno al 140");
    Policy p = policy(140); p.badVersion = rec.badVersion; MemSource s2(img.data(), img.size()); FakePart part2; BootRecord rec2;
    CHECK(apply(s2, part2, p, &rec2, nullptr) == Apply::VerifyFailed && !part2.began, "la 150, segnata cattiva, non si reinstalla da sola"); }
}

int main(int argc, char** argv) {
  testPrimitives(); testImage(); testVectors(argc > 1 ? argv[1] : "tests/vettori"); testStage(); testApply(); testBoot();
  std::printf("tests/test_ota.cpp: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
