// Mappe di copertura (tools/coverage_store.h): settori, cerchio di partenza, previsione, permanenza su file, ricostruzione all'avvio, rotazione di 6 mesi con riassunto, nomi controllati.
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "coverage_store.h"

static int g_fails = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; std::printf("FALLITO riga %d: %s\n", __LINE__, #c); } } while (0)

static bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
static int64_t T(int y, int mo, int d, int h = 12) { struct tm tm; std::memset(&tm, 0, sizeof tm); tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d; tm.tm_hour = h; return timegm(&tm); }
// un punto a `km` chilometri dal nodo, nella direzione `bearing` (gradi)
static void dest(double la, double lo, double km, double bearing, double* la2, double* lo2) {
  const double r = 6371.0088, d2r = M_PI / 180.0, a = km / r, b = bearing * d2r, p1 = la * d2r, l1 = lo * d2r;
  const double p2 = std::asin(std::sin(p1) * std::cos(a) + std::cos(p1) * std::sin(a) * std::cos(b));
  const double l2 = l1 + std::atan2(std::sin(b) * std::sin(a) * std::cos(p1), std::cos(a) - std::sin(p1) * std::sin(p2));
  *la2 = p2 / d2r; *lo2 = l2 / d2r;
}
static std::string cmd(const std::string& c) { return c; }

int main() {
  char tmpl[] = "/tmp/vlcovXXXXXX"; const std::string dir = mkdtemp(tmpl);
  const CoverageStore::Pos node{43.9, 10.9, true};
  const int64_t t0 = T(2026, 12, 18);
  {   // geometria
    CHECK(std::fabs(CoverageStore::distanceKm(43.9, 10.9, 43.9, 10.9)) < 1e-9);
    double la, lo; dest(43.9, 10.9, 4.5, 90.0, &la, &lo);
    CHECK(std::fabs(CoverageStore::distanceKm(43.9, 10.9, la, lo) - 4.5) < 0.01 && std::fabs(CoverageStore::bearingDeg(43.9, 10.9, la, lo) - 90.0) < 0.5);
    CHECK(CoverageStore::sectorOf(0.0) == 0 && CoverageStore::sectorOf(9.99) == 0 && CoverageStore::sectorOf(10.0) == 1 && CoverageStore::sectorOf(359.9) == 35);
    CHECK(CoverageStore::dirName("IU5hju/N") == "IU5HJU-N" && CoverageStore::dirName("../../etc") == "--ETC" && !CoverageStore::validDir("../x") && CoverageStore::validDir("IU5HJU-N") && !CoverageStore::validDir(""));
    CHECK(CoverageStore::validMonth("2026-12") && !CoverageStore::validMonth("2026-13") && !CoverageStore::validMonth("26-12") && !CoverageStore::validMonth("../../x"));
  }
  CoverageStore cs; CHECK(!cs.enabled());
  { double la, lo; dest(43.9, 10.9, 4.5, 90.0, &la, &lo); CHECK(!cs.add("IU5HJU/N", node, "IU5HJU", la, lo, 10, -100, 3.0, t0) && "spento: non registra"); }
  cs.setDir(dir); CHECK(cs.enabled());
  const std::string N = "IU5HJU/N", D = "IU5HJU-N";
  {   // il primo punto: cerchio di partenza = la sua distanza (esempio dell'autore: 4,5 km)
    double la, lo; dest(43.9, 10.9, 4.5, 90.0, &la, &lo);
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 10, -100, 3.0, t0));
    CHECK(std::fabs(cs.r0(D) - 4.5) < 0.01 && cs.points10(D) == 1);
    const std::string j = cs.coverageJson(D, "corrente", t0 + 10);
    CHECK(j.find("\"ok\":true") != std::string::npos && j.find("\"punti10\":1") != std::string::npos && j.find("\"settori\":36") != std::string::npos);
    CHECK(j.find("\"p10\":[4.500,4.500,4.500") != std::string::npos && "previsto: tutti i settori al cerchio di partenza");
    CHECK(j.find("\"r10\":[0.000,0.000,0.000") != std::string::npos && "misurato: solo il settore del punto (est = settore 9)");
    CHECK(j.find("\"k\":3.29") != std::string::npos && j.find("\"n\":3.0") != std::string::npos);
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 10, -100, 3.0, t0 + 30) == false && "stesso punto entro un minuto: non si ripete");
  }
  {   // un punto in un altro settore, piu' lontano: il previsto si deforma; il cerchio di partenza resta quello del primo
    double la, lo; dest(43.9, 10.9, 7.0, 200.0, &la, &lo);
    CHECK(cs.add(N, node, "IK5ABC", la, lo, 10, -120, -5.0, t0 + 120));
    const std::string j = cs.coverageJson(D, "corrente", t0 + 200);
    CHECK(j.find("\"r0\":4.500") != std::string::npos && j.find("7.0") != std::string::npos && cs.points10(D) == 2);
  }
  {   // R5: il R5 previsto e' il R10 diviso k (4,5 / 3,29 = 1,37)
    const std::string j = cs.coverageJson(D, "corrente", t0 + 200);
    CHECK(j.find("\"p5\":[1.369") != std::string::npos);
    double la, lo; dest(43.9, 10.9, 1.2, 10.0, &la, &lo);
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 5, 0, 0.0, t0 + 300) && cs.points5(D) == 1);
    CHECK(!cs.add(N, node, "IU5HJU", la, lo, 7, 0, 0.0, t0 + 400) && "gradino strano: scartato");
    CHECK(!cs.add(N, CoverageStore::Pos(), "IU5HJU", la, lo, 5, 0, 0.0, t0 + 500) && "senza posizione del nodo: scartato");
    CHECK(!cs.add(N, node, "IU5HJU", 95.0, lo, 5, 0, 0.0, t0 + 500) && !cs.add(N, node, "IU5HJU", 10.0, 10.9, 10, 0, 0.0, t0 + 600) && "posizione impossibile o oltre 3000 km: scartata");
  }
  {   // DISCO MECCANICO: i punti stanno in memoria, sul disco non e' ancora scritto niente
    const std::string f = dir + "/storico/" + D + "/2026-12.jsonl";
    CHECK(cs.pendingLines() == 3 && !exists(f) && !exists(dir + "/correnti/" + D + ".json") && "3 righe in attesa: nessun file e nessuna cartella del nodo ancora");
    CHECK(cs.coverageJson(D, "2026-12", t0 + 1000).find("\"punti10\":2") != std::string::npos && cs.coverageJson(D, "corrente", t0 + 1000).find("\"punti10\":2") != std::string::npos && "il mese in corso e la mappa corrente vedono anche le righe in attesa");
    CHECK(cs.flush() == 3 && cs.pendingLines() == 0 && "una sola scrittura per tutte");
    std::ifstream in(f); int lines = 0; std::string l; while (std::getline(in, l)) lines++;
    CHECK(lines == 3 && exists(dir + "/correnti/" + D + ".json"));
    CHECK(cs.flush() == 0 && "niente da scrivere: il disco non si tocca");
    CHECK(cs.nodesJson().find("\"mesi\":[\"2026-12\"]") != std::string::npos);
  }
  {   // l'elenco dei nodi e dei mesi sta in memoria: niente scansioni del disco (provato togliendo la cartella)
    const std::string bak = dir + "/bak"; CHECK(std::rename((dir + "/storico").c_str(), bak.c_str()) == 0);
    CHECK(cs.nodesJson().find("2026-12") != std::string::npos && cs.coverageJson(D, "corrente", t0 + 1000).find("\"punti10\":2") != std::string::npos && "elenco e mappa corrente senza toccare il disco");
    CHECK(cs.monthFilePath(D, "2026-12").empty() && "solo il file vero si cerca sul disco");
    CHECK(std::rename(bak.c_str(), (dir + "/storico").c_str()) == 0);
  }
  {   // ricostruzione all'avvio: stessa mappa dai file
    CoverageStore b; b.setDir(dir); b.load(t0 + 1000);
    CHECK(b.coverageJson(D, "corrente", t0 + 1000) == cs.coverageJson(D, "corrente", t0 + 1000));
    CHECK(b.nodeCount() == 1 && b.points10(D) == 2 && b.points5(D) == 1 && std::fabs(b.r0(D) - 4.5) < 0.01);
    CHECK(b.coverageJson(D, "corrente", t0 + 1000) == cs.coverageJson(D, "corrente", t0 + 1000));
    CHECK(b.nodesJson().find("\"dir\":\"IU5HJU-N\"") != std::string::npos && b.nodesJson().find("2026-12") != std::string::npos);
  }
  {   // invecchiamento: dopo 31 giorni il punto esce dalla finestra della mappa corrente
    const std::string j = cs.coverageJson(D, "corrente", t0 + 31LL * 86400);
    CHECK(j.find("\"r10\":[0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000,0.000") != std::string::npos && "tutto scaduto: misurato vuoto");
    CHECK(j.find("\"p10\":[4.500") != std::string::npos && "il previsto torna al cerchio di partenza");
  }
  {   // mese passato dal file
    const std::string j = cs.coverageJson(D, "2026-12", t0 + 1000);
    CHECK(j.find("\"periodo\":\"2026-12\"") != std::string::npos && j.find("\"riassunto\":false") != std::string::npos && j.find("\"punti10\":2") != std::string::npos);
    CHECK(cs.coverageJson(D, "2026-11", t0).empty() && cs.coverageJson(D, "../..", t0).empty() && cs.coverageJson("../x", "corrente", t0).empty() && cs.coverageJson("NESSUNO", "corrente", t0).empty() && "mese assente, nomi strani, nodo ignoto: vuoto");
    CHECK(!cs.monthFilePath(D, "2026-12").empty() && cs.monthFilePath(D, "2026-11").empty() && cs.monthFilePath("../x", "2026-12").empty());
  }
  {   // rotazione: file vecchi di 8, 3 e 1 mese
    double la, lo; dest(43.9, 10.9, 3.0, 45.0, &la, &lo);
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 10, -90, 1.0, T(2026, 4, 10)));       // 8 mesi prima di dicembre
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 10, -90, 1.0, T(2026, 9, 10)));       // 3 mesi prima
    CHECK(cs.add(N, node, "IU5HJU", la, lo, 5, 0, 0.0, T(2026, 11, 10)));         // 1 mese prima
    const int64_t now = T(2026, 12, 20);
    CHECK(cs.rotateDue(now) && "mai fatta: serve");
    CHECK(cs.rotate(now) == 1 && "cancellato un solo file: quello di aprile (oltre i 6 mesi)");
    CHECK(!exists(dir + "/storico/" + D + "/2026-04.jsonl") && exists(dir + "/storico/" + D + "/2026-09.jsonl") && exists(dir + "/storico/" + D + "/2026-11.jsonl") && exists(dir + "/storico/" + D + "/2026-12.jsonl"));
    std::ifstream sm(cs.summaryPath(D)); int lines = 0; std::string l, all; while (std::getline(sm, l)) { lines++; all += l; }
    CHECK(lines == 3 && all.find("\"mese\":\"2026-04\"") != std::string::npos && all.find("\"mese\":\"2026-09\"") != std::string::npos && all.find("\"mese\":\"2026-11\"") != std::string::npos && all.find("2026-12") == std::string::npos && "riassunto per ogni mese chiuso, mai per quello in corso");
    CHECK(cs.rotate(now) == 0);
    CHECK(!cs.rotateDue(now) && !cs.rotateDue(T(2026, 12, 31)) && cs.rotateDue(T(2027, 1, 1)) && "una volta al mese: serve solo al cambio di mese, senza guardare il disco");
    std::ifstream sm2(cs.summaryPath(D)); lines = 0; while (std::getline(sm2, l)) lines++; CHECK(lines == 3 && "idempotente: nessun riassunto doppio");
    const std::string j = cs.coverageJson(D, "2026-04", now);          // il file non c'e' piu': dal riassunto
    CHECK(j.find("\"riassunto\":true") != std::string::npos && j.find("\"punti10\":1") != std::string::npos && j.find("\"r10\":[0.000,0.000,0.000,0.000,3.000") != std::string::npos && "il riassunto riporta il raggio del settore 4 (45 gradi)");
    CHECK(cs.nodesJson().find("\"riassunti\":[\"2026-04\"") != std::string::npos);
  }
  {   // se si muore di colpo: si perdono solo le righe non ancora scritte
    CoverageStore c2; c2.setDir(dir); c2.load(t0 + 500);
    double la, lo; dest(43.9, 10.9, 2.0, 300.0, &la, &lo);
    CHECK(c2.add(N, node, "IW5DEF", la, lo, 10, -90, 2.0, t0 + 600) && c2.pendingLines() == 1);
    CoverageStore c3; c3.setDir(dir); c3.load(t0 + 700);                   // il programma e' morto prima del flush
    CHECK(c3.points10(D) == 2 && "la riga non scritta e' persa, quelle scritte restano");
    CHECK(c2.flush() == 1);
    CoverageStore c4; c4.setDir(dir); c4.load(t0 + 800);
    CHECK(c4.points10(D) == 3 && "dopo il flush c'e'");
    // il tetto: oltre 2000 righe in attesa si scrive da soli
    CoverageStore c5; const std::string d5 = dir + "-tetto"; c5.setDir(d5); c5.load(t0);
    int fatte = 0; for (int i = 0; i < 2100; i++) { double a, b; dest(43.9, 10.9, 1.0 + (i % 50) * 0.1, (i * 7) % 360, &a, &b); if (c5.add("TETTO/N", node, "M" + std::to_string(i % 40), a, b, 10, -80, 1.0, t0 + 100 + i * 61)) fatte++; }
    CHECK(fatte > 2000 && c5.pendingLines() < 2000 && exists(d5 + "/storico/TETTO-N") && "oltre 2000 righe in attesa si scrive da soli");
    CHECK(std::system(("rm -rf " + d5).c_str()) == 0);
  }
  {   // TETTO DI SPAZIO: oltre il tetto i punti non entrano nello storico ma la mappa corrente continua
    CoverageStore c6; const std::string d6 = dir + "-cap"; c6.setDir(d6); c6.load(t0); c6.setMaxBytes(6000);
    int ok = 0; for (int i = 0; i < 200; i++) { double a, b; dest(43.9, 10.9, 1.0 + (i % 40) * 0.1, (i * 11) % 360, &a, &b); if (c6.add("CAP/N", node, "M" + std::to_string(i % 20), a, b, 10, -80, 1.0, t0 + 100 + i * 61)) ok++; }
    c6.flush();
    CHECK(ok == 200 && c6.bytesUsed() <= 6000 && c6.dropped() > 0 && c6.full() && "oltre il tetto: lo storico si ferma, i punti scartati sono contati");
    CHECK(c6.points10("CAP-N") == 200 && "ma la mappa corrente li ha tutti");
    CHECK(c6.nodesJson().find("\"pieno\":true") != std::string::npos && c6.nodesJson().find("\"tettoKB\":5") != std::string::npos && "lo stato dello spazio e' nell'elenco dei nodi");
    uint64_t reale = 0; { std::ifstream f(d6 + "/storico/CAP-N/2026-12.jsonl", std::ios::binary | std::ios::ate); reale = f ? static_cast<uint64_t>(f.tellg()) : 0; }
    CHECK(reale > 0 && reale <= 6000 && std::llabs(static_cast<long long>(reale) - static_cast<long long>(c6.bytesUsed())) < 400 && "lo spazio contato e' quello vero (meta' e riassunti esclusi)");
    CoverageStore c7; c7.setDir(d6); c7.setMaxBytes(6000); c7.load(t0 + 99999);
    CHECK(c7.bytesUsed() >= reale && c7.bytesUsed() <= 6000 + 400 && "all'avvio lo spazio usato si ricalcola dai file");
    CHECK(std::system(("rm -rf " + d6).c_str()) == 0);
  }
  {   // n regolabile
    cs.setN(2.0); CHECK(std::fabs(cs.k() - 5.96) < 0.01); cs.setN(9.0); CHECK(cs.n() == 4.5); cs.setN(3.0);
  }
  { const std::string rm = "rm -rf " + dir; if (std::system(cmd(rm).c_str()) != 0) std::printf("avviso: pulizia\n"); }
  std::printf("tools/coverage_store.h: %d controlli, %d falliti\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
