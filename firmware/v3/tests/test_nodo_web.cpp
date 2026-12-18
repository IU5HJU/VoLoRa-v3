// Prove della pagina di configurazione del nodo sulla rete di casa (src/nodo_web.h): validazione del modulo, un solo piano per tutto, i segreti non escono, il JSON.
#include <cstring>
#include <string>

#include "../src/nodo_web.h"
#include "testing.h"

using namespace v3::nodoweb;

static Form F(const char* k1 = nullptr, const char* v1 = nullptr, const char* k2 = nullptr, const char* v2 = nullptr, const char* k3 = nullptr, const char* v3 = nullptr, const char* k4 = nullptr, const char* v4 = nullptr) {
  Form f;
  auto set = [&](const char* k, const char* v) {
    if (!k) return;
    if (!std::strcmp(k, "call")) std::snprintf(f.call, sizeof f.call, "%s", v); else if (!std::strcmp(k, "loc")) std::snprintf(f.loc, sizeof f.loc, "%s", v); else if (!std::strcmp(k, "wssid")) std::snprintf(f.wssid, sizeof f.wssid, "%s", v);
    else if (!std::strcmp(k, "wpass")) std::snprintf(f.wpass, sizeof f.wpass, "%s", v); else if (!std::strcmp(k, "rhost")) std::snprintf(f.rhost, sizeof f.rhost, "%s", v); else if (!std::strcmp(k, "rport")) std::snprintf(f.rport, sizeof f.rport, "%s", v);
    else if (!std::strcmp(k, "rid")) std::snprintf(f.rid, sizeof f.rid, "%s", v); else if (!std::strcmp(k, "rkey")) std::snprintf(f.rkey, sizeof f.rkey, "%s", v); else if (!std::strcmp(k, "rep")) std::snprintf(f.rep, sizeof f.rep, "%s", v);
    else if (!std::strcmp(k, "freq")) std::snprintf(f.freq, sizeof f.freq, "%s", v); else if (!std::strcmp(k, "pow")) std::snprintf(f.pow, sizeof f.pow, "%s", v);
    else if (!std::strcmp(k, "ntext")) { std::snprintf(f.ntext, sizeof f.ntext, "%s", v); f.ntextSet = true; } else if (!std::strcmp(k, "idint")) std::snprintf(f.idint, sizeof f.idint, "%s", v);
    else if (!std::strcmp(k, "nssid")) std::snprintf(f.nssid, sizeof f.nssid, "%s", v);
    else if (!std::strcmp(k, "ora10")) std::snprintf(f.ora10, sizeof f.ora10, "%s", v); else if (!std::strcmp(k, "ora10n")) std::snprintf(f.ora10n, sizeof f.ora10n, "%s", v); else if (!std::strcmp(k, "skey")) std::snprintf(f.skey, sizeof f.skey, "%s", v);
    else if (!std::strcmp(k, "riposo")) std::snprintf(f.riposo, sizeof f.riposo, "%s", v); else if (!std::strcmp(k, "tenuta")) std::snprintf(f.tenuta, sizeof f.tenuta, "%s", v);
  };
  set(k1, v1); set(k2, v2); set(k3, v3); set(k4, v4);
  return f;
}
static const char* KEY = "000102030405060708090A0B0C0D0E0F";

int main() {
  Plan p; char err[160];
  Current nuovo;                                                         // nodo appena caricato
  CHECK(plan(F(), nuovo, &p, err, sizeof err) && !p.any() && "modulo vuoto: niente da salvare");
  CHECK(plan(F("call", "iu5hju", "loc", "jn53KT"), nuovo, &p, err, sizeof err) && p.call && std::string(p.callOut) == "IU5HJU/N" && p.loc && std::string(p.locOut) == "JN53kt" && "nominativo con /N e locatore normalizzato");
  CHECK(!plan(F("call", "IU"), nuovo, &p, err, sizeof err) && std::string(err).find("3 a 6") != std::string::npos && "nominativo troppo corto");
  CHECK(!plan(F("loc", "XX53kt"), nuovo, &p, err, sizeof err) && std::string(err).find("locatore") != std::string::npos && "locatore sbagliato");
  CHECK(plan(F("loc", "43.7693, 11.2559"), nuovo, &p, err, sizeof err) && p.loc && std::string(p.locOut) == "43.76930,11.25590" && "posizione in coordinate decimali: salvata in forma canonica");
  CHECK(plan(F("loc", "43,7693 11,2559"), nuovo, &p, err, sizeof err) && p.loc && std::string(p.locOut) == "43.76930,11.25590" && "con la virgola decimale all'italiana");
  CHECK(!plan(F("loc", "95, 11"), nuovo, &p, err, sizeof err) && std::string(err).find("Latitudine") != std::string::npos && "latitudine fuori campo: errore");
  CHECK(!plan(F("loc", "43.7693"), nuovo, &p, err, sizeof err) && std::string(err).find("locatore") != std::string::npos && std::string(err).find("coordinate") == std::string::npos && std::string(err).find("gradi decimali") != std::string::npos && "un numero solo: errore che spiega i due modi");
  { Current cg; cg.call = "IU5HJU/N"; cg.loc = "43.76930,11.25590"; cg.hasLoc = true; cg.nssid = 11;
    CHECK(plan(F("loc", "43.7693, 11.2559"), cg, &p, err, sizeof err) && !p.loc && "le stesse coordinate scritte in un altro modo: niente da salvare");
    CHECK(plan(F("loc", "JN53kt"), cg, &p, err, sizeof err) && p.loc && std::string(p.locOut) == "JN53kt" && "dal GPS si puo' tornare al locatore"); }
  CHECK(!plan(F("wssid", "Casa mia"), nuovo, &p, err, sizeof err) && std::string(err).find("spazi") != std::string::npos && "Wi-Fi con spazi");
  CHECK(plan(F("wssid", "IU5HJU_mobile", "wpass", "segreta"), nuovo, &p, err, sizeof err) && p.wifi && std::string(p.wssid) == "IU5HJU_mobile" && std::string(p.wpass) == "segreta" && "Wi-Fi nuovo");
  // reflector
  CHECK(!plan(F("rhost", "r.example.org", "rport", "5400", "rid", "7"), nuovo, &p, err, sizeof err) && std::string(err).find("chiave") != std::string::npos && "reflector senza chiave e senza chiave salvata: errore");
  CHECK(plan(F("rhost", "iu5hju.ddns.net", "rport", "5400"), nuovo, &p, err, sizeof err) && !p.refl && !p.any() && "solo l'indirizzo proposto (niente id e chiave): il reflector non si tocca e non e' un errore");
  Form fr = F("rhost", "r.example.org", "rport", "5400", "rid", "7"); std::snprintf(fr.rkey, sizeof fr.rkey, "%s", KEY);
  CHECK(plan(fr, nuovo, &p, err, sizeof err) && p.refl && p.rport == 5400 && p.rid == 7 && std::string(p.rkey) == "000102030405060708090a0b0c0d0e0f" && "reflector completo: chiave in minuscolo");
  std::snprintf(fr.rkey, sizeof fr.rkey, "%s", "zz");
  CHECK(!plan(fr, nuovo, &p, err, sizeof err) && std::string(err).find("32 cifre") != std::string::npos && "chiave non valida");
  Form fr2 = F("rport", "5401"); Current c2; c2.rhost = "r.example.org"; c2.rport = 5400; c2.rid = 7; c2.rkeySet = true;
  CHECK(plan(fr2, c2, &p, err, sizeof err) && p.refl && p.rport == 5401 && p.rkey[0] == 0 && std::string(p.rhost) == "r.example.org" && "cambiare solo la porta: resta la chiave salvata");
  CHECK(!plan(F("rport", "70000"), c2, &p, err, sizeof err) && "porta fuori campo");
  // ripetitore
  CHECK(!plan(F("rep", "1"), nuovo, &p, err, sizeof err) && std::string(err).find("nominativo e posizione") != std::string::npos && "ripetitore senza nominativo e locatore: errore");
  CHECK(plan(F("rep", "1", "call", "IU5HJU", "loc", "JN53kt"), nuovo, &p, err, sizeof err) && p.rep && p.repOn && p.call && p.loc && "ripetitore insieme a nominativo e locatore nello stesso salvataggio");
  Current c3; c3.call = "IU5HJU/N"; c3.loc = "JN53kt"; c3.hasLoc = true; c3.rep = true; c3.nssid = 11;
  CHECK(plan(F("call", "iu5hju", "loc", "JN53kt", "rep", "1", "nssid", "11"), c3, &p, err, sizeof err) && !p.any() && "tutto uguale a quello che c'e': niente da salvare (niente riavvio)");
  CHECK(plan(F("rep", "0", "nssid", "12"), c3, &p, err, sizeof err) && p.rep && !p.repOn && p.nssid && p.nssidOut == 12 && "ripetitore spento e SSID nuovo");
  CHECK(!plan(F("nssid", "16"), c3, &p, err, sizeof err) && "SSID APRS fuori campo");
  // frequenza e potenza
  CHECK(plan(F("freq", "433.475", "pow", "17"), nuovo, &p, err, sizeof err) && !p.any() && "frequenza e potenza uguali a quelle di adesso: niente da salvare");
  CHECK(plan(F("freq", "433,600", "pow", "10"), nuovo, &p, err, sizeof err) && p.freq && p.khz == 433600 && p.pow && p.powOut == 10 && "frequenza nuova (la virgola vale come punto) e potenza nuova");
  CHECK(!plan(F("freq", "999"), nuovo, &p, err, sizeof err) && std::string(err).find("Frequenza") != std::string::npos && "frequenza fuori dal campo del chip");
  CHECK(!plan(F("pow", "25"), nuovo, &p, err, sizeof err) && std::string(err).find("da 2 a 17") != std::string::npos && "potenza fuori campo");
  // testo del nodo e identificazione
  CHECK(plan(F("ntext", "Nodo ARI Vinci", "idint", "5"), nuovo, &p, err, sizeof err) && p.ntext && std::string(p.ntextOut) == "Nodo ARI Vinci" && p.idint && p.idintOut == 5 && "testo del nodo e identificazione ogni 5 minuti");
  Current ct; ct.ntext = "Vecchio"; 
  CHECK(plan(F("ntext", ""), ct, &p, err, sizeof err) && p.ntext && std::string(p.ntextOut).empty() && "testo svuotato: torna quello di base");
  CHECK(plan(F("ntext", "Vecchio", "idint", "10"), ct, &p, err, sizeof err) && !p.any() && "testo e identificazione uguali: niente da salvare");
  // BEACON con l'ora a R10: di base acceso; la pagina lo spegne e lo riaccende
  { Current c; CHECK(c.ora10 && "di base il BEACON a R10 e' acceso");
    CHECK(plan(F("ora10", "0"), c, &p, err, sizeof err) && p.ora10 && !p.ora10On && p.any() && "spento dalla pagina");
    CHECK(plan(F("ora10", "1"), c, &p, err, sizeof err) && !p.ora10 && !p.any() && "acceso e gia' acceso: niente da salvare");
    c.ora10 = false; CHECK(plan(F("ora10", "1"), c, &p, err, sizeof err) && p.ora10 && p.ora10On && "riacceso");
    CHECK(plan(F(), c, &p, err, sizeof err) && !p.ora10 && "campo assente: nessun cambiamento");
    CHECK(c.ora10n == 3 && "di base si salta con 3 turni");
    CHECK(plan(F("ora10n", "8"), c, &p, err, sizeof err) && p.ora10n && p.ora10nOut == 8 && p.any() && "regola automatica a 8");
    CHECK(plan(F("ora10n", "0"), c, &p, err, sizeof err) && p.ora10n && p.ora10nOut == 0 && "0 = non saltare mai");
    CHECK(plan(F("ora10n", "3"), c, &p, err, sizeof err) && !p.ora10n && !p.any() && "uguale: niente da salvare");
    // nodo a due stati: riposo (di base acceso) e tenuta (di base 40 s, da 10 a 120)
    CHECK(c.riposo && c.tenuta == 40 && "di base riposo acceso e tenuta 40 s");
    CHECK(plan(F("riposo", "0"), c, &p, err, sizeof err) && p.riposo && !p.riposoOn && p.any() && "riposo spento dalla pagina");
    CHECK(plan(F("riposo", "1"), c, &p, err, sizeof err) && !p.riposo && !p.any() && "riposo acceso e gia' acceso: niente da salvare");
    CHECK(plan(F("tenuta", "90"), c, &p, err, sizeof err) && p.tenuta && p.tenutaOut == 90 && p.any() && "tenuta 90 s");
    CHECK(plan(F("tenuta", "40"), c, &p, err, sizeof err) && !p.tenuta && !p.any() && "tenuta uguale: niente da salvare");
    CHECK(plan(F("tenuta", "10"), c, &p, err, sizeof err) && p.tenutaOut == 10 && plan(F("tenuta", "120"), c, &p, err, sizeof err) && p.tenutaOut == 120 && "tenuta ai limiti (10 e 120)");
    CHECK(!plan(F("tenuta", "9"), c, &p, err, sizeof err) && std::string(err).find("10 a 120") != std::string::npos && "sotto 10: errore");
    CHECK(!plan(F("tenuta", "121"), c, &p, err, sizeof err) && "sopra 120: errore");
    CHECK(!plan(F("ora10n", "51"), c, &p, err, sizeof err) && std::string(err).find("0 a 50") != std::string::npos && "oltre 50: errore");
    // chiave del sysop (firma comandi e aggiornamenti): 32 cifre esadecimali, minuscole in memoria; vuota = si lascia quella salvata
    CHECK(plan(F("skey", "000102030405060708090A0B0C0D0E0F"), c, &p, err, sizeof err) && p.skey && std::string(p.skeyOut) == "000102030405060708090a0b0c0d0e0f" && p.any() && "chiave valida (e portata in minuscolo)");
    CHECK(!plan(F("skey", "0001"), c, &p, err, sizeof err) && std::string(err).find("32 cifre") != std::string::npos && "chiave troppo corta");
    CHECK(!plan(F("skey", "000102030405060708090a0b0c0d0eZZ"), c, &p, err, sizeof err) && "cifre non esadecimali");
    CHECK(plan(F("skey", ""), c, &p, err, sizeof err) && !p.skey && !p.any() && "chiave vuota: resta quella salvata");
    { Current d; d.skeySet = true; char j2[1400]; Status st2; cfgJson(j2, sizeof j2, d, st2, false); CHECK(std::string(j2).find("\"skey\":true") != std::string::npos && std::string(j2).find("0001") == std::string::npos && "il JSON dice solo se la chiave c'e', mai la chiave"); }
    { Current g; g.loc = "43.79944,10.88067"; g.hasLoc = true; char jg[1400]; Status sg; cfgJson(jg, sizeof jg, g, sg, false);
      CHECK(std::string(jg).find("\"loc\":\"43.79944,10.88067\"") != std::string::npos && "le coordinate (17 caratteri) arrivano intere alla pagina, non tagliate a «43.79944,» (18/12/2026)");
      Current g2; g2.loc = "JN53kt"; char jg2[1400]; cfgJson(jg2, sizeof jg2, g2, sg, false); CHECK(std::string(jg2).find("\"loc\":\"JN53kt\"") != std::string::npos && "il locatore resta com'era"); }
    char js[1200]; Status st; cfgJson(js, sizeof js, c, st, false); CHECK(std::string(js).find("\"ora10\":false") != std::string::npos && "il JSON dice com'e' il flag"); }
  CHECK(!plan(F("ntext", "Caff\xc3\xa8"), nuovo, &p, err, sizeof err) && std::string(err).find("ASCII") != std::string::npos && "accenti nel testo: errore");
  CHECK(!plan(F("idint", "11"), nuovo, &p, err, sizeof err) && std::string(err).find("1-10") != std::string::npos && "identificazione fuori campo");
  // JSON: senza segreti
  Current c4; c4.call = "IU5HJU/N"; c4.loc = "JN53kt"; c4.hasLoc = true; c4.wssid = "Casa\"X"; c4.rhost = "r.example.org"; c4.rport = 5400; c4.rid = 7; c4.rkeySet = true; c4.rep = true;
  Status s; s.chip = "SX1278"; s.fw = "abc123"; s.ip = "192.168.1.50"; s.wifi = true; s.link = true; s.v3 = true;
  char j[600]; cfgJson(j, sizeof j, c4, s, true);
  const std::string js = j;
  CHECK(js.find("\"call\":\"IU5HJU/N\"") != std::string::npos && js.find("\"freq\":433.475") != std::string::npos && js.find("\"power\":17") != std::string::npos && js.find("\"wssid\":\"Casa\\\"X\"") != std::string::npos && js.find("\"rkey\":true") != std::string::npos && js.find("\"wpass\":true") != std::string::npos && js.find("\"link\":true") != std::string::npos && "JSON con le impostazioni e lo stato");
  CHECK(js.find("0001") == std::string::npos && js.find("segreta") == std::string::npos && "il JSON non contiene chiavi ne' password");
  TEST_MAIN_END();
}
