// Richiesta di dati V3 che viaggia in VOCE V2 (decisione del 03/12/2026): prima di passare ai dati V3 la scheda manda, sul canale della voce Standard, un TESTO V2 che dice al nominativo indicato
// che il mittente vuole inviargli qualcosa; il destinatario risponde SI o NO con i tasti (PTT = SI, volume = NO) e la risposta torna come testo V2. Cosi' si resta in voce e si passa ai dati
// solo se il destinatario e' d'accordo, senza toccare la V2: il testo e' un normale messaggio V2 (le schede V2 lo mostrano come testo e lo ignorano).
//   richiesta   "V3 IU5HJU>IK5XYZ IMG 38KB"        (mittente > destinatario, tipo TXT|FILE|IMG, dimensione in B o KB)
//   risposta    "V3 IK5XYZ>IU5HJU SI"  oppure  "NO"
//   CQ          "V3 IU5HJU>CQ IMG 38KB 20S"         (nessun dialogo: avviso, poi si passa ai dati dopo 20 s)
//   Voce diretta (05/12/2026), stesso dialogo: "V3 IU5HJU>IK5XYZ DIR 433.600" (diretta standard: stessa voce V2 sulla frequenza indicata, senza riavvio) e "V3 IU5HJU>IK5XYZ VOX" (voce diretta V3 a scalini, con riavvio),
//   anche a tutti: "V3 IU5HJU>CQ DIR 433.600 20S". La frequenza (decisione dell'autore) la porta la richiesta: chi accetta passa a quella, anche se la sua VFREQD e' diversa; 400-480 MHz come VFREQD. Sono testi V2 normali: attraverso nodi e reflector viaggiano a TUTTI (il testo v2 non ha destinatario); chi non e' nominato li ignora (docs/reflector-v3.md, punto 11).
// Logica pura (nessuna dipendenza dalla scheda), provata in tests/test_data_request.cpp. STUDIO: mai eseguita su una scheda.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace v3 {
namespace dr {

constexpr double kAskWaitS = 20.0;          // il mittente aspetta la risposta
constexpr double kTextTryS = 10.0;          // il mittente prova a mandare la richiesta (canale occupato...) per questo tempo
constexpr double kPendingS = 20.0;          // il destinatario puo' rispondere per questo tempo
constexpr double kCqAnnounceS = 20.0;       // CQ: avviso, poi si passa ai dati
constexpr double kRetryS = 8.0;             // richiesta a un nominativo senza risposta: si ripete UNA volta dopo tanti secondi (05/12/2026: con il 10 % di testi persi il dialogo riusciva 86 volte su 100)
constexpr double kReadyWaitS = 40.0;       // dopo un «SI RIAVVIO» il mittente aspetta il PRONTO per questo tempo, poi prova comunque
constexpr double kAutoAcceptS = 5.0;        // il destinatario in Voce accetta da solo dopo tanti secondi (conto alla rovescia, annullabile)
constexpr size_t kMaxText = 64;

enum class Type : uint8_t { None, Request, Reply, Cq, NodeId, Ready };
struct Msg {
  Type type = Type::None;
  char from[13] = "", to[13] = "";
  uint8_t kind = 0;                          // 0 testo, 1 file, 2 immagine (come kKindText/File/Image del V3)
  uint32_t size = 0;                         // byte (arrotondati ai KB dal testo)
  bool yes = false;
  bool restart = false;                      // risposta «SI RIAVVIO» (23/12/2026): chi ha risposto era in voce e passa ai dati RIAVVIANDOSI: il mittente aspetta il suo «PRONTO" prima di cominciare
  char reason[12] = "";                      // risposta NO: motivo breve (PIENO, OCCUPATO, GRANDE, TIPO), vuoto se non c'e'
  uint8_t secs = 0;                          // CQ: fra quanti secondi si passa ai dati
  char orig[13] = "";                         // richiesta iniziata da un NODO a nome di un mittente (06/12/2026): «V3 IU5HJU/N>IK5PWR IMG 38KB IU5HJU», il mittente originale; vuoto se la richiesta e' diretta
};

constexpr uint8_t kKindDirect = 3, kKindVoiceV3 = 4;            // oltre ai tipi di oggetto (0 testo, 1 file, 2 immagine): le richieste di voce diretta
inline bool isVoiceKind(uint8_t k) { return k >= kKindDirect; }
inline const char* kindName(uint8_t k) { return k == 0 ? "TXT" : k == 1 ? "FILE" : k == 2 ? "IMG" : k == kKindDirect ? "DIR" : "VOX"; }
inline bool validCall(const char* c) {
  const size_t n = std::strlen(c);
  if (n < 3 || n > 12) return false;
  for (size_t i = 0; i < n; i++) { const char ch = c[i]; if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '/' || ch == '-')) return false; }
  return true;
}
inline bool sameCall(const char* a, const char* b) {
  for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32); if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 32); if (x != y) return false; }
  return *a == *b;
}
// "38KB" (da 1000 byte in su, arrotondato per eccesso) oppure "900B"
inline void formatSize(char* out, size_t cap, uint32_t size) { if (size < 1000) std::snprintf(out, cap, "%uB", static_cast<unsigned>(size)); else std::snprintf(out, cap, "%uKB", static_cast<unsigned>((size + 999) / 1000)); }
inline void formatWhat(char* out, size_t cap, uint8_t kind, uint32_t size) {
  if (isVoiceKind(kind)) { if (kind == kKindDirect) std::snprintf(out, cap, "DIR %u.%03u", static_cast<unsigned>(size / 1000), static_cast<unsigned>(size % 1000)); else std::snprintf(out, cap, "VOCE V3"); return; }
  char s[16]; formatSize(s, sizeof(s), size); std::snprintf(out, cap, "%.4s %.10s", kindName(kind), s); }

inline size_t encodeRequest(char* out, size_t cap, const char* from, const char* to, uint8_t kind, uint32_t size) {
  if (kind == kKindDirect) return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s DIR %u.%03u", from, to, static_cast<unsigned>(size / 1000), static_cast<unsigned>(size % 1000)));
  if (isVoiceKind(kind)) return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s %s", from, to, kindName(kind)));
  char s[16]; formatSize(s, sizeof(s), size); return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s %s %s", from, to, kindName(kind), s)); }
// Richiesta iniziata dal nodo a nome del mittente originale (decisione del 06/12/2026): in coda il nominativo di chi ha mandato l'oggetto.
inline size_t encodeRequestFrom(char* out, size_t cap, const char* node, const char* to, uint8_t kind, uint32_t size, const char* orig) {
  char s[16]; formatSize(s, sizeof(s), size); return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s %s %s %s", node, to, kindName(kind), s, orig)); }
inline size_t encodeReply(char* out, size_t cap, const char* from, const char* to, bool yes) { return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s %s", from, to, yes ? "SI" : "NO")); }
// Decisione del 23/12/2026 (immagine verso una mobile in Voce standard, che deve riavviarsi in Dati): «V3 IK5XYZ>IU5HJU SI RIAVVIO» = accetto, mi riavvio; appena riavviata e pronta a ricevere manda
// «V3 IK5XYZ>IU5HJU PRONTO» a R10 e il mittente comincia. STUDIO: provato sul PC, mai su schede.
inline size_t encodeReplyRestart(char* out, size_t cap, const char* from, const char* to) { return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s SI RIAVVIO", from, to)); }
inline size_t encodeReady(char* out, size_t cap, const char* from, const char* to) { return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s PRONTO", from, to)); }
// Risposta con motivo (nodo, 05/12/2026): "V3 IU5NODO>IK5XYZ NO PIENO". Il motivo e' una parola maiuscola di al massimo 10 lettere.
inline size_t encodeReplyReason(char* out, size_t cap, const char* from, const char* to, const char* reason) { return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>%s NO %.10s", from, to, reason)); }
// Il nodo in modo voce stabile si segnala nel suo testo di ID V2 (roadmap del nodo, Road11): "V3 IU5NODO>NODO RICH" = «su richiesta in voce».
inline size_t encodeNodeId(char* out, size_t cap, const char* from) { return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>NODO RICH", from)); }
inline size_t encodeCq(char* out, size_t cap, const char* from, uint8_t kind, uint32_t size, uint8_t secs) {
  if (kind == kKindDirect) return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>CQ DIR %u.%03u %uS", from, static_cast<unsigned>(size / 1000), static_cast<unsigned>(size % 1000), static_cast<unsigned>(secs)));
  if (isVoiceKind(kind)) return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>CQ %s %uS", from, kindName(kind), static_cast<unsigned>(secs)));
  char s[16]; formatSize(s, sizeof(s), size); return static_cast<size_t>(std::snprintf(out, cap, "V3 %s>CQ %s %s %uS", from, kindName(kind), s, static_cast<unsigned>(secs))); }

// Il testo e' uno dei nostri? Solo il prefisso "V3 ": se non e' ben formato ritorna false e il testo resta un normale messaggio V2.
inline bool isOurs(const char* t) { return t[0] == 'V' && t[1] == '3' && t[2] == ' '; }
inline bool parse(const char* t, Msg* m) {
  *m = Msg();
  if (!isOurs(t)) return false;
  char buf[kMaxText + 1];
  std::snprintf(buf, sizeof(buf), "%s", t + 3);
  char* tok[6]; int n = 0;
  for (char* p = buf; *p && n < 6;) { while (*p == ' ') p++; if (!*p) break; tok[n++] = p; while (*p && *p != ' ') p++; if (*p) *p++ = 0; }
  if (n < 2) return false;
  char* gt = std::strchr(tok[0], '>');
  if (!gt) return false;
  *gt = 0;
  std::snprintf(m->from, sizeof(m->from), "%s", tok[0]);
  std::snprintf(m->to, sizeof(m->to), "%s", gt + 1);
  if (!validCall(m->from) || (!validCall(m->to) && std::strcmp(m->to, "CQ") != 0)) return false;
  auto kindOf = [](const char* s, uint8_t* k) { if (!std::strcmp(s, "TXT")) *k = 0; else if (!std::strcmp(s, "FILE")) *k = 1; else if (!std::strcmp(s, "IMG")) *k = 2; else if (!std::strcmp(s, "DIR")) *k = kKindDirect; else if (!std::strcmp(s, "VOX")) *k = kKindVoiceV3; else return false; return true; };
  auto sizeOf = [](const char* s, uint32_t* v) {
    unsigned x = 0; size_t i = 0;
    for (; s[i] >= '0' && s[i] <= '9' && i < 8; i++) x = x * 10 + static_cast<unsigned>(s[i] - '0');
    if (i == 0) return false;
    if (!std::strcmp(s + i, "KB")) { *v = x * 1000u; return true; }
    if (!std::strcmp(s + i, "B")) { *v = x; return true; }
    return false;
  };
  if (n == 2 && !std::strcmp(m->to, "NODO") && !std::strcmp(tok[1], "RICH")) { m->type = Type::NodeId; return true; }
  if (n == 3 && !std::strcmp(tok[1], "SI") && !std::strcmp(tok[2], "RIAVVIO")) { m->type = Type::Reply; m->yes = true; m->restart = true; return std::strcmp(m->to, "CQ") != 0; }
  if (n == 2 && !std::strcmp(tok[1], "PRONTO")) { m->type = Type::Ready; return std::strcmp(m->to, "CQ") != 0; }
  if (n == 3 && !std::strcmp(tok[1], "NO") && std::strlen(tok[2]) >= 1 && std::strlen(tok[2]) <= 10) {
    for (const char* c = tok[2]; *c; c++) if (*c < 'A' || *c > 'Z') return false;
    std::snprintf(m->reason, sizeof(m->reason), "%s", tok[2]); m->type = Type::Reply; m->yes = false; return std::strcmp(m->to, "CQ") != 0;
  }
  if (n == 2 && (!std::strcmp(tok[1], "SI") || !std::strcmp(tok[1], "NO"))) { m->type = Type::Reply; m->yes = tok[1][0] == 'S'; return std::strcmp(m->to, "CQ") != 0; }
  auto freqOf = [](const char* f, uint32_t* khz) {                     // "433.600" o "433.6": 400-480 MHz
    unsigned mhz = 0, frac = 0, nf = 0; size_t i = 0;
    for (; f[i] >= '0' && f[i] <= '9' && i < 3; i++) mhz = mhz * 10 + static_cast<unsigned>(f[i] - '0');
    if (i != 3 || f[i] != '.') return false;
    for (i++; f[i] >= '0' && f[i] <= '9' && nf < 3; i++, nf++) frac = frac * 10 + static_cast<unsigned>(f[i] - '0');
    if (nf == 0 || f[i] != 0) return false;
    while (nf < 3) { frac *= 10; nf++; }
    *khz = mhz * 1000u + frac;
    return *khz >= 400000u && *khz <= 480000u;
  };
  auto secsOf = [](const char* t, uint8_t* out) {
    unsigned s = 0; size_t i = 0;
    for (; t[i] >= '0' && t[i] <= '9' && i < 3; i++) s = s * 10 + static_cast<unsigned>(t[i] - '0');
    if (i == 0 || std::strcmp(t + i, "S") != 0 || s > 120) return false;
    *out = static_cast<uint8_t>(s); return true;
  };
  if (n == 2 && kindOf(tok[1], &m->kind) && m->kind == kKindVoiceV3) { m->type = Type::Request; return std::strcmp(m->to, "CQ") != 0; }                    // voce diretta V3: nessun parametro
  if (n == 3 && std::strcmp(m->to, "CQ") != 0 && kindOf(tok[1], &m->kind) && m->kind == kKindDirect && freqOf(tok[2], &m->size)) { m->type = Type::Request; return true; }   // diretta standard: DIR <MHz>
  if (n == 3 && std::strcmp(m->to, "CQ") == 0 && kindOf(tok[1], &m->kind) && m->kind == kKindVoiceV3 && secsOf(tok[2], &m->secs)) { m->type = Type::Cq; return true; }       // VOX a tutti
  if (n == 4 && std::strcmp(m->to, "CQ") == 0 && kindOf(tok[1], &m->kind) && m->kind == kKindDirect && freqOf(tok[2], &m->size) && secsOf(tok[3], &m->secs)) { m->type = Type::Cq; return true; }   // DIR <MHz> <s>S a tutti
  if (n == 3 && kindOf(tok[1], &m->kind) && !isVoiceKind(m->kind) && sizeOf(tok[2], &m->size)) { m->type = Type::Request; return std::strcmp(m->to, "CQ") != 0; }
  if (n == 4 && std::strcmp(m->to, "CQ") != 0 && kindOf(tok[1], &m->kind) && !isVoiceKind(m->kind) && sizeOf(tok[2], &m->size) && validCall(tok[3])) {      // con il mittente originale (richiesta del nodo)
    std::snprintf(m->orig, sizeof(m->orig), "%s", tok[3]); m->type = Type::Request; return true;
  }
  if (n == 4 && std::strcmp(m->to, "CQ") == 0 && kindOf(tok[1], &m->kind) && !isVoiceKind(m->kind) && sizeOf(tok[2], &m->size)) {
    unsigned s = 0; size_t i = 0;
    for (; tok[3][i] >= '0' && tok[3][i] <= '9' && i < 3; i++) s = s * 10 + static_cast<unsigned>(tok[3][i] - '0');
    if (i == 0 || std::strcmp(tok[3] + i, "S") != 0 || s > 120) return false;
    m->type = Type::Cq; m->secs = static_cast<uint8_t>(s); return true;
  }
  *m = Msg();
  return false;
}

// Il mittente: chiede, aspetta, poi via libera ai dati (SI, o CQ dopo l'avviso) oppure rinuncia (NO, nessuna risposta).
class Asker {
 public:
  enum class St : uint8_t { Idle, Ask, Wait, Go, Denied, NoAnswer, WaitReady };
  St state() const { return st_; }
  bool cq() const { return cq_; }
  uint8_t kind() const { return kind_; }
  uint32_t size() const { return size_; }
  const char* reason() const { return reason_; }      // motivo del NO (vuoto se non detto)
  const char* peer() const { return to_; }
  const char* what() const { return what_; }
  // to vuoto = CQ
  void begin(const char* own, const char* to, uint8_t kind, uint32_t size, double now, const char* orig = nullptr) {
    st_ = St::Ask; began_ = now; retried_ = false; sentAt_ = 0; until_ = 0; gotReady_ = false; readySince_ = -1; std::snprintf(own_, sizeof(own_), "%s", own); std::snprintf(to_, sizeof(to_), "%s", to);
    cq_ = to[0] == 0; kind_ = kind; size_ = size; formatWhat(what_, sizeof(what_), kind, size);
    if (cq_) encodeCq(text_, sizeof(text_), own, kind, size, static_cast<uint8_t>(kCqAnnounceS));
    else if (orig && orig[0]) encodeRequestFrom(text_, sizeof(text_), own, to, kind, size, orig);
    else encodeRequest(text_, sizeof(text_), own, to, kind, size);
  }
  void reset() { st_ = St::Idle; }
  // I tempi (di base quelli di R5, dove un testo dura meno di mezzo secondo). A R10 un testo dura circa 3 s e la destinataria decide con calma: si aspetta di piu' e si ripete piu' tardi,
  // altrimenti la ripetizione cade sulla sua risposta (13/12/2026).
  void timing(double waitS, double retryS, double tryS) { waitS_ = waitS; retryS_ = retryS; tryS_ = tryS; }
  void goNow() { st_ = St::Go; }                                     // i dati partono senza dialogo (radio gia' sui dati)
  const char* textToSend() const { return st_ == St::Ask ? text_ : nullptr; }
  void textSent(double now) { if (st_ == St::Ask) { st_ = St::Wait; sentAt_ = now; until_ = now + (cq_ ? kCqAnnounceS : waitS_); } }
  bool retried() const { return retried_; }
  bool gotReady() const { return gotReady_; }                         // il via e' venuto da un PRONTO (non dallo scadere dell'attesa)
  bool restarting() const { return st_ == St::WaitReady; }            // il destinatario ha detto SI RIAVVIO: si aspetta il suo PRONTO
  void onReply(const Msg& m) {
    if (st_ == St::WaitReady && m.type == Type::Ready && sameCall(m.from, to_) && sameCall(m.to, own_)) { st_ = St::Go; gotReady_ = true; return; }
    if (st_ != St::Wait || cq_ || m.type != Type::Reply || !sameCall(m.from, to_) || !sameCall(m.to, own_)) return;
    if (m.yes && m.restart) { st_ = St::WaitReady; readySince_ = -1; return; }
    st_ = m.yes ? St::Go : St::Denied;
    std::snprintf(reason_, sizeof(reason_), "%s", m.reason);
  }
  St poll(double now) {
    if (st_ == St::WaitReady) { if (readySince_ < 0) readySince_ = now; else if (now - readySince_ >= kReadyWaitS) st_ = St::Go; return st_; }      // niente PRONTO entro l'attesa: si prova comunque
    if (st_ == St::Ask && retried_) {                                // la ripetizione non e' riuscita a partire (canale occupato): si resta in attesa della risposta alla prima
      if (now >= until_) st_ = St::NoAnswer;
      else if (now - began_ >= tryS_) st_ = St::Wait;
    } else if (st_ == St::Ask && now - began_ >= tryS_) st_ = St::NoAnswer;
    else if (st_ == St::Wait && !cq_ && !retried_ && now - sentAt_ >= retryS_ && now < until_) { retried_ = true; st_ = St::Ask; began_ = now; }   // nessuna risposta: la richiesta si rimanda una volta
    else if (st_ == St::Wait && now >= until_) st_ = cq_ ? St::Go : St::NoAnswer;
    return st_;
  }
  int secsLeft(double now) const { return st_ == St::Wait ? static_cast<int>(until_ - now + 0.999) : 0; }
 private:
  St st_ = St::Idle;
  double began_ = 0, until_ = 0, sentAt_ = 0, waitS_ = kAskWaitS, retryS_ = kRetryS, tryS_ = kTextTryS;
  bool cq_ = false, retried_ = false, gotReady_ = false;
  double readySince_ = -1;
  uint8_t kind_ = 0;
  uint32_t size_ = 0;
  char reason_[12] = "";
  char own_[13] = "", to_[13] = "", what_[16] = "", text_[kMaxText + 1] = "";
};

// Il destinatario: una richiesta per me (o un CQ) resta aperta 20 s; i tasti rispondono; la risposta e' un testo da mandare (si riprova finche' il canale e' libero).
class Responder {
 public:
  enum class St : uint8_t { Idle, Asked, AskedCq, Reply };
  St state() const { return st_; }
  bool dialog() const { return st_ == St::Asked || st_ == St::AskedCq; }
  const char* from() const { return from_; }
  const char* orig() const { return orig_; }       // il mittente originale (la richiesta del nodo: «V3 N>B IMG 9KB A»), vuoto se non c'e'
  const char* what() const { return what_; }
  uint8_t kind() const { return kind_; }
  uint32_t size() const { return size_; }          // diretta standard: frequenza in kHz
  // ritorna true se la richiesta e' per questa scheda (o un CQ) ed e' stata aperta
  bool onMsg(const Msg& m, const char* own, double now) {
    if (st_ != St::Idle && st_ != St::Asked && st_ != St::AskedCq) return false;
    const bool wasIdle = st_ == St::Idle;
    if (m.type == Type::Request && sameCall(m.to, own)) st_ = St::Asked;
    else if (m.type == Type::Cq && !sameCall(m.from, own)) st_ = St::AskedCq;
    else return false;
    std::snprintf(own_, sizeof(own_), "%s", own); std::snprintf(from_, sizeof(from_), "%s", m.from); std::snprintf(orig_, sizeof(orig_), "%s", m.orig); kind_ = m.kind; size_ = m.size; formatWhat(what_, sizeof(what_), m.kind, m.size);
    until_ = now + (st_ == St::AskedCq && m.secs ? static_cast<double>(m.secs) : kPendingS);
    if (wasIdle) { askedAt_ = now; autoDone_ = false; }
    return true;
  }
  // SI/NO dai tasti. Ritorna true se c'era un dialogo. yes()/cq() dicono cosa e' successo
  // Accettazione automatica con conto alla rovescia (23/12/2026): dopo `secs` secondi senza risposta una richiesta DIRETTA (non un CQ) si accetta da sola; con `restart` la risposta e' «SI RIAVVIO».
  // secs = 0 la spegne. Un NO (tasto o telefono) prima dello scadere la annulla.
  void setAuto(double secs, bool restart) { autoS_ = secs; autoRestart_ = restart; }
  int autoLeft(double now) const { return (st_ == St::Asked && autoS_ > 0 && !autoDone_) ? static_cast<int>(askedAt_ + autoS_ - now + 0.999) : -1; }
  bool takeAuto() { if (autoTaken_) return false; if (!autoDone_) return false; autoTaken_ = true; return true; }      // true UNA volta quando si e' accettato da soli
  const char* fromCall() const { return from_; }
  bool answer(bool yes, double now, bool restart = false) {
    if (!dialog()) return false;
    answeredYes_ = yes; wasCq_ = st_ == St::AskedCq;
    if (wasCq_) { st_ = St::Idle; return true; }                      // CQ: nessuna risposta in aria
    if (yes && restart) encodeReplyRestart(text_, sizeof(text_), own_, from_); else encodeReply(text_, sizeof(text_), own_, from_, yes);
    st_ = St::Reply; until_ = now + kPendingS;
    return true;
  }
  bool answeredYes() const { return answeredYes_; }
  bool wasCq() const { return wasCq_; }
  const char* textToSend() const { return st_ == St::Reply ? text_ : nullptr; }
  void textSent() { if (st_ == St::Reply) st_ = St::Idle; }
  void poll(double now) {
    if (st_ == St::Asked && autoS_ > 0 && !autoDone_ && now - askedAt_ >= autoS_) { autoDone_ = true; autoTaken_ = false; answer(true, now, autoRestart_); return; }
    if (st_ != St::Idle && now >= until_) st_ = St::Idle;
  }
  int secsLeft(double now) const { return dialog() ? static_cast<int>(until_ - now + 0.999) : 0; }
 private:
  St st_ = St::Idle;
  double until_ = 0, askedAt_ = 0, autoS_ = 0;
  bool answeredYes_ = false, wasCq_ = false, autoDone_ = false, autoTaken_ = true, autoRestart_ = false;
  uint8_t kind_ = 0;
  uint32_t size_ = 0;
  char own_[13] = "", from_[13] = "", orig_[13] = "", what_[16] = "", text_[kMaxText + 1] = "";
};

}  // namespace dr
}  // namespace v3
