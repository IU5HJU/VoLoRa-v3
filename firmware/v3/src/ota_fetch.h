// Aggiornamento del nodo da un indirizzo (docs/ota-nodo-v3.md §9): «Cerca aggiornamento» legge build.json, «Scarica e installa» porta nodo.vl3f sull'appoggio della SD.
// Solo logica, senza Arduino: la rete e' dietro `HttpGet` (sull'ESP32 e' HTTPClient, sul PC un finto). Niente firma (decisione dell'autore): il nodo controlla scheda, ruolo, versione piu' nuova,
// lunghezza, CRC e SHA-256 della busta, e che lo SHA-256 sia quello dichiarato da build.json preso dallo stesso indirizzo. Il certificato HTTPS non si verifica (rischio accettato).
// STUDIO: provato sul PC con un server finto, mai su una scheda.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ota_stage.h"

namespace v3 {
namespace otafetch {

// Una richiesta GET in lettura a pezzi. read(): >0 byte letti, 0 = niente per ora (riprova al prossimo giro), -1 = fine o errore.
class HttpGet {
 public:
  virtual ~HttpGet() = default;
  virtual bool open(const char* url) = 0;               // false = non si connette
  virtual int status() const = 0;                       // codice HTTP (200...)
  virtual int read(uint8_t* buf, size_t n) = 0;
  virtual void close() = 0;
  virtual const char* errorText() const { return ""; }   // perche' open() non e' riuscita (codice, memoria libera...), per il messaggio e il diario
};

struct BuildInfo { bool ok = false; uint32_t build = 0; char tag[12] = ""; char sha[65] = ""; uint32_t size = 0; };

constexpr size_t kUrlMax = 160;

// base + nome: la base deve cominciare con http:// o https:// ; si aggiunge la barra finale se manca.
inline bool joinUrl(const char* base, const char* name, char* out, size_t cap) {
  if (!base || (std::strncmp(base, "https://", 8) != 0 && std::strncmp(base, "http://", 7) != 0)) return false;
  const size_t bl = std::strlen(base); if (bl < 9) return false;
  for (size_t i = 0; i < bl; i++) if (static_cast<unsigned char>(base[i]) <= 0x20 || base[i] == '"' || base[i] == '\\') return false;
  const bool slash = base[bl - 1] == '/';
  const int n = std::snprintf(out, cap, "%s%s%s", base, slash ? "" : "/", name);
  return n > 0 && static_cast<size_t>(n) < cap;
}

inline const char* findKey(const char* j, const char* key) {   // "key": dopo i due punti e gli spazi
  char pat[24]; std::snprintf(pat, sizeof pat, "\"%s\"", key);
  const char* p = std::strstr(j, pat); if (!p) return nullptr;
  p += std::strlen(pat); while (*p == ' ' || *p == ':') p++;
  return p;
}
inline BuildInfo parseBuildJson(const char* j) {
  BuildInfo b;
  const char* p = findKey(j, "build"); if (!p || *p < '0' || *p > '9') return b;
  const unsigned long v = std::strtoul(p, nullptr, 10); if (v == 0 || v > 65535) return b;   // la versione nella busta e' a 16 bit
  b.build = static_cast<uint32_t>(v);
  if ((p = findKey(j, "tag")) && *p == '"') { size_t i = 0; for (p++; *p && *p != '"' && i + 1 < sizeof b.tag; p++) b.tag[i++] = *p; b.tag[i] = 0; }
  if ((p = findKey(j, "size")) && *p >= '0' && *p <= '9') b.size = static_cast<uint32_t>(std::strtoul(p, nullptr, 10));
  p = findKey(j, "sha256"); if (!p || *p != '"') return b;
  p++; size_t i = 0;
  for (; i < 64 && ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')); i++, p++) b.sha[i] = static_cast<char>(*p >= 'A' && *p <= 'F' ? *p + 32 : *p);
  if (i != 64 || *p != '"') return b;
  b.sha[64] = 0; b.ok = true;
  return b;
}
inline bool shaMatches(const uint8_t sha[32], const char* hex) {
  static const char* d = "0123456789abcdef";
  for (int i = 0; i < 32; i++) if (hex[2 * i] != d[sha[i] >> 4] || hex[2 * i + 1] != d[sha[i] & 15]) return false;
  return true;
}

// «Cerca aggiornamento»: una lettura piccola e subito. Scrive in `msg` l'esito in chiaro.
inline BuildInfo search(HttpGet& http, const char* base, uint32_t running, char* msg, size_t cap) {
  BuildInfo none; char url[kUrlMax];
  if (!joinUrl(base, "build.json", url, sizeof url)) { std::snprintf(msg, cap, "Indirizzo non valido: deve cominciare con https://"); return none; }
  if (!http.open(url)) { std::snprintf(msg, cap, "Non riesco a collegarmi all'indirizzo%s%s.", http.errorText()[0] ? ": " : "", http.errorText()); return none; }
  if (http.status() != 200) { std::snprintf(msg, cap, "L'indirizzo risponde %d (build.json non trovato).", http.status()); http.close(); return none; }
  char buf[400]; size_t n = 0;
  for (int idle = 0; n + 1 < sizeof buf && idle < 200;) { const int r = http.read(reinterpret_cast<uint8_t*>(buf) + n, sizeof buf - 1 - n); if (r < 0) break; if (r == 0) { idle++; continue; } n += static_cast<size_t>(r); }
  buf[n] = 0; http.close();
  const BuildInfo b = parseBuildJson(buf);
  if (!b.ok) { std::snprintf(msg, cap, "build.json non e' valido."); return none; }
  if (b.build > running) std::snprintf(msg, cap, "Disponibile la versione %u (installata %u).", static_cast<unsigned>(b.build), static_cast<unsigned>(running));
  else std::snprintf(msg, cap, "Il nodo e' aggiornato (versione %u).", static_cast<unsigned>(running));
  return b;
}

// «Scarica e installa»: porta nodo.vl3f sull'appoggio a pezzi da 256 byte, un po' per giro. Si riparte sempre da capo (nessuna ripresa).
class Download {
 public:
  enum class State : uint8_t { Idle, Running, Done, Failed };
  bool begin(HttpGet& http, const char* base, const BuildInfo& info, ota::Stage& st, char* msg, size_t cap) {
    http_ = &http; st_ = &st; info_ = info; msg_ = msg; cap_ = cap; fill_ = 0; off_ = 0; got_ = 0; state_ = State::Failed;
    char url[kUrlMax];
    if (!info.ok) { say("Prima cerca l'aggiornamento."); return false; }
    if (!joinUrl(base, "nodo.vl3f", url, sizeof url)) { say("Indirizzo non valido."); return false; }
    st.reset();
    if (!http.open(url)) { std::snprintf(msg, cap, "Non riesco a collegarmi all'indirizzo%s%s.", http.errorText()[0] ? ": " : "", http.errorText()); return false; }
    if (http.status() != 200) { std::snprintf(msg, cap, "L'indirizzo risponde %d (nodo.vl3f non trovato).", http.status()); http.close(); return false; }
    state_ = State::Running; say("Scarico il firmware...");
    return true;
  }
  // Un giro: legge al massimo `budget` byte. Running = continua, Done = busta verificata e pronta da installare, Failed = vedi msg.
  State tick(size_t budget = 4096) {
    if (state_ != State::Running) return state_;
    uint8_t tmp[256];
    while (budget > 0) {
      const size_t want = ota::kGranule - fill_ < budget ? ota::kGranule - fill_ : budget;
      const int r = http_->read(tmp, want);
      if (r == 0) return state_;
      if (r < 0) return finishStream();
      std::memcpy(buf_ + fill_, tmp, static_cast<size_t>(r)); fill_ += static_cast<size_t>(r); got_ += static_cast<uint32_t>(r); budget -= static_cast<size_t>(r);
      if (fill_ == ota::kGranule && !flushPiece()) return state_;
    }
    return state_;
  }
  State state() const { return state_; }
  uint32_t got() const { return got_; }
  uint32_t total() const { return st_ && st_->haveHeader() ? static_cast<uint32_t>(st_->total()) : 0; }
  void abort() { if (state_ == State::Running) { http_->close(); state_ = State::Failed; say("Scaricamento annullato."); } }

 private:
  void say(const char* s) { std::snprintf(msg_, cap_, "%s", s); }
  bool fail(const char* s) { http_->close(); say(s); state_ = State::Failed; return false; }
  bool flushPiece() {
    const ota::Put p = st_->put(off_, buf_, fill_);
    if (p == ota::Put::Rejected) { std::snprintf(msg_, cap_, "Firmware rifiutato: %s.", ota::verdictText(st_->rejectedWhy())); http_->close(); state_ = State::Failed; return false; }
    if (p != ota::Put::Ok && p != ota::Put::Complete) return fail("Errore nello scrivere sulla SD.");
    off_ += fill_; fill_ = 0;
    if (p == ota::Put::Complete) { http_->close(); return verifyAll(); }
    return true;
  }
  bool verifyAll() {
    const ota::Verdict v = st_->finish();
    if (v != ota::Verdict::Ok) { std::snprintf(msg_, cap_, "Firmware non valido: %s.", ota::verdictText(v)); state_ = State::Failed; return false; }
    if (!shaMatches(st_->header().sha, info_.sha)) { say("Il firmware non corrisponde a build.json: non lo installo."); st_->invalidate(); state_ = State::Failed; return false; }
    std::snprintf(msg_, cap_, "Firmware %u scaricato e verificato.", static_cast<unsigned>(st_->stagedVersion())); state_ = State::Done;
    return true;
  }
  State finishStream() {                                  // il flusso e' finito: o l'ultimo pezzo corto, o il file e' troppo corto
    if (fill_ > 0 && st_->haveHeader() && off_ + fill_ != st_->total()) { fail("Scaricamento interrotto: il file e' incompleto."); return state_; }
    if (fill_ > 0 && !flushPiece()) return state_;
    if (state_ == State::Running) { if (st_->complete()) verifyAll(); else fail("Scaricamento interrotto: il file e' incompleto."); }
    return state_;
  }
  HttpGet* http_ = nullptr; ota::Stage* st_ = nullptr; BuildInfo info_; char* msg_ = nullptr; size_t cap_ = 0;
  uint8_t buf_[ota::kGranule]; size_t fill_ = 0; uint64_t off_ = 0; uint32_t got_ = 0; State state_ = State::Idle;
};

}  // namespace otafetch
}  // namespace v3
