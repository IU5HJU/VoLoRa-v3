// Pacchetti di zona (MBTiles) e rubriche serviti dal reflector sulla porta pubblica gia' in HTTPS (--zone-dir CARTELLA), 07/12/2026.
// Sola lettura: solo i file *.mbtiles e rubrica*.json della cartella, mai altro; GET e HEAD; ripresa del download (Range); CORS aperto perche'
// la pagina dell'app e il file hanno origini diverse. La funzione serve() e' bloccante: il reflector la lancia in un thread a parte,
// cosi' un download lungo non ferma mai il ciclo principale (voce e nodi). Nessuna dipendenza dal reflector: si prova da sola.
#pragma once
#include <dirent.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include "http_mini.h"

namespace zone {

inline bool nameOk(const std::string& n) {
  auto ext = [&](const char* e) { const size_t k = std::string(e).size(); return n.size() > k && n.compare(n.size() - k, k, e) == 0; };
  const bool tiles = ext(".mbtiles"), rub = n.compare(0, 7, "rubrica") == 0 && ext(".json");
  if (!tiles && !rub) return false;
  if (n.size() > 90 || !((n[0] >= '0' && n[0] <= '9') || (n[0] >= 'A' && n[0] <= 'Z') || (n[0] >= 'a' && n[0] <= 'z'))) return false;
  for (char c : n)
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '_' || c == '-')) return false;
  return n.find("..") == std::string::npos;
}

// «bytes=INIZIO-FINE», «bytes=INIZIO-», «bytes=-ULTIMI». 1 = ok, 0 = nessun Range (tutto il file), -1 = non soddisfacibile.
inline int parseRange(const std::string& h, long long size, long long& a, long long& b) {
  a = 0; b = size - 1;
  if (h.empty()) return 0;
  if (h.compare(0, 6, "bytes=") != 0 || h.find(',') != std::string::npos) return 0;   // forme non gestite: si manda tutto
  const std::string s = h.substr(6);
  const size_t d = s.find('-');
  if (d == std::string::npos) return 0;
  const std::string x = s.substr(0, d), y = s.substr(d + 1);
  auto num = [](const std::string& t, long long& v) { if (t.empty() || t.size() > 15) return false; for (char c : t) if (c < '0' || c > '9') return false; v = atoll(t.c_str()); return true; };
  long long v;
  if (x.empty()) { if (!num(y, v) || v == 0) return -1; a = v >= size ? 0 : size - v; return 1; }
  if (!num(x, a)) return 0;
  if (!y.empty()) { if (!num(y, b)) return 0; if (b >= size) b = size - 1; }
  return (a >= size || a > b) ? -1 : 1;
}

inline std::string head(int code, const char* text, const std::string& type, long long len, const std::string& extra = "") {
  return "HTTP/1.1 " + std::to_string(code) + " " + text + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(len) +
         "\r\nAccept-Ranges: bytes\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n" + extra + "\r\n";
}
inline std::string simple(int code, const char* text, const std::string& body, const std::string& extra = "") {
  return head(code, text, "text/plain; charset=utf-8", static_cast<long long>(body.size()), extra) + body;
}

inline std::string indexJson(const std::string& dir) {
  std::string out = "{\"formato\":\"vl-zone-1\",\"file\":[";
  std::vector<std::string> names;
  if (DIR* d = opendir(dir.c_str())) { while (dirent* e = readdir(d)) if (nameOk(e->d_name)) names.push_back(e->d_name); closedir(d); }
  bool first = true;
  for (const auto& n : names) {
    struct stat st;
    if (stat((dir + "/" + n).c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
    out += std::string(first ? "" : ",") + "{\"nome\":\"" + n + "\",\"byte\":" + std::to_string(static_cast<long long>(st.st_size)) + "}";
    first = false;
  }
  return out + "]}";
}

// Risponde a /zone/indice.json e /zone/NOME. write() manda dei byte e dice se e' andata bene (false = il client se n'e' andato: si smette).
inline void serve(const std::string& dir, const lcr::HttpRequest& req, const std::function<bool(const std::string&)>& write) {
  if (req.method != "GET" && req.method != "HEAD") { write(simple(405, "Method Not Allowed", "solo GET e HEAD", "Allow: GET, HEAD\r\n")); return; }
  if (req.path.compare(0, 6, "/zone/") != 0) { write(simple(404, "Not Found", "non trovato")); return; }
  const std::string name = req.path.substr(6);
  const bool headOnly = req.method == "HEAD";
  struct stat dst;
  if (stat(dir.c_str(), &dst) != 0 || !S_ISDIR(dst.st_mode)) { write(simple(503, "Service Unavailable", "cartella dei pacchetti non disponibile (disco scollegato?)", "Retry-After: 60\r\n")); return; }
  if (name == "indice.json") {
    const std::string j = indexJson(dir);
    write(head(200, "OK", "application/json", static_cast<long long>(j.size())) + (headOnly ? "" : j));
    return;
  }
  struct stat st;
  if (!nameOk(name) || stat((dir + "/" + name).c_str(), &st) != 0 || !S_ISREG(st.st_mode)) { write(simple(404, "Not Found", "non trovato")); return; }
  const long long size = st.st_size;
  const auto r = req.headers.find("range");
  long long a, b;
  const int rc = parseRange(r == req.headers.end() ? "" : r->second, size, a, b);
  if (rc < 0) { write(simple(416, "Range Not Satisfiable", "intervallo non valido", "Content-Range: bytes */" + std::to_string(size) + "\r\n")); return; }
  const std::string type = name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0 ? "application/json" : "application/octet-stream";
  const long long len = b - a + 1;
  const std::string extra = rc == 1 ? "Content-Range: bytes " + std::to_string(a) + "-" + std::to_string(b) + "/" + std::to_string(size) + "\r\n" : "";
  if (!write(rc == 1 ? head(206, "Partial Content", type, len, extra) : head(200, "OK", type, len))) return;
  if (headOnly) return;
  FILE* f = fopen((dir + "/" + name).c_str(), "rb");
  if (!f) return;
  fseek(f, static_cast<long>(a), SEEK_SET);
  std::string buf(65536, '\0');
  long long left = len;
  while (left > 0) {
    const size_t k = fread(&buf[0], 1, static_cast<size_t>(left < 65536 ? left : 65536), f);
    if (k == 0) break;
    if (!write(std::string(buf.data(), k))) break;
    left -= static_cast<long long>(k);
  }
  fclose(f);
}

}  // namespace zone
