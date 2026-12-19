// Voce diretta V3 fra due mobili (05/12/2026, terzo modo del firmware: Voce V2, Dati V3, Voce V3): frame VOCE (14/13) e sessione VOCE_SESS (14/14), scala dei modi, scelta del modo, impacchettamento del 700C e
// la sessione (chiamata, risposta, conferma, conversazione a over, uscita). Logica pura, senza Arduino: si prova sul PC (tests/test_voice_direct.cpp, con i vettori del riferimento Python
// tools/voce_diretta.py e tools/frame_mesh.py in tests/vettori/vocediretta.txt). Il guscio (voice_direct_board.h) porta il microfono, il codec, l'altoparlante e la radio. STUDIO: mai provata su una scheda.
//
// VOCE STANDARD (08/12/2026): e' questa stessa sessione BLOCCATA (begin(..., locked = true)): sempre collegata, modo 0 (3200 a R5), nessuna chiamata, risposta, conferma o negoziazione; ascolta chiunque, scarta le
// copie doppie (diretta e ripetuta dal nodo, bit RELAYED), manda lo START ogni 10 pacchetti e chiude il turno a 62 pacchetti. Cosi' c'e' UNA sola voce nel firmware, non due parallele (docs/voce-standard-v3.md).
//
// SEMPLIFICAZIONE DELLA PRIMA VERSIONE (da confermare con l'autore, docs/voce-diretta-portata.md §7): UN SOLO MODO PER TUTTA LA SESSIONE, uguale nei due versi, scelto alla negoziazione dal piu' debole dei due
// collegamenti (come per «due o piu' stazioni»: group_mode). Niente modo per direzione e niente adattamento fra un over e l'altro: chi ascolta deve sapere su quale gradino ascoltare, e una proposta di
// modo persa farebbe perdere l'allineamento senza modo di accorgersene. Il rapporto di ricezione viaggia comunque nel primo pacchetto di ogni over (si vede sullo schermo).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "estimate.h"
#include "mesh_group.h"

namespace v3 {
namespace vd {

constexpr uint8_t kSubVoce = 13, kSubSess = 14;
constexpr uint8_t kFlagStart = 1, kFlagLast = 2;
constexpr uint8_t kFlagRadioOnly = 0x40;           // bit 6 (09/12/2026, solo voce standard): «solo radio», i nodi ripetono in aria e NON portano questa voce in rete (come NET spento per gli oggetti); la voce diretta lo scarta
constexpr uint8_t kFlagParity = 0x80;              // bit 7 (09/12/2026, solo voce standard): frame di PARITA' XOR (come la v2): dopo ogni 4 pacchetti dati ne esce uno che e' lo XOR dei 4 audio; chi ne perde UNO del gruppo lo rifa'
constexpr int kParityGroup = 4;                    // pacchetti dati per ogni pacchetto di parita' (costa il 25% di aria, come nella v2)
constexpr size_t kParityLen = 4 + 2 + 192;         // intestazione (byte2 = 0x80, byte3 = seq del primo del gruppo) + [quanti nel gruppo][1 se il gruppo contiene l'ultimo] + XOR di 192 byte
constexpr uint8_t kFlagRelayed = 0x20;             // bit 5: frame ritrasmesso da un ripetitore (solo voce standard: la sessione normale lo scarta)
constexpr int kStdStartEvery = 10;                 // voce standard: START (nominativo, posizione, rapporto) nei pacchetti 0, 10, 20... perche' chi entra a meta' turno sappia chi parla
constexpr double kOwnEchoS = 1.5;                  // voce standard: tanti secondi dopo la mia ultima trasmissione le copie ripetute del nodo sono la mia voce, non si riascoltano
constexpr double kStdLastGuardS = 0.36;            // voce standard: un pacchetto uscito da meno di cosi' ha ancora la copia del ripetitore in aria (0,156 + 0,02 + 0,156 s): l'ultimo pacchetto aspetta la cadenza
constexpr int kStdMaxPackets = 62;                 // voce standard: turno massimo 30 s (62 pacchetti da 0,48 s)
constexpr int kModeShift = 2;
constexpr int kModeCount = 3;                      // 0 = 3200 a R5 (la V2), 1 = 1200 a R7, 2 = 700C a R8. G.711 e 2,4 GHz: non ancora
constexpr int kNoMode = -1;
constexpr int kFramesPerPacket = 12;               // 12 frame da 40 ms = 0,48 s di voce per pacchetto
constexpr double kPacketS = 0.48;
constexpr double kMarginDb = 6.0, kMarginMinDb = 3.0;
constexpr int kCallRung = 10;                      // la sessione si fa a R10, come la negoziazione delle immagini
constexpr double kCallEveryS = 5.0, kCallTimeoutS = 25.0, kReplyEveryS = 4.0, kReplyTimeoutS = 14.0;
// HANDSHAKE A TURNI (19/12/2026, log dell'autore: nemmeno un QSO a 1 m): CALL -> REPLY -> CONFIRM -> ACK, ognuno parte SOLO dopo aver sentito il frame precedente (kTurnGapS dopo la sua fine),
// cosi' nessuno trasmette sopra l'altro (half-duplex). Il chiamante si considera collegato e passa al gradino del modo SOLO quando sente l'ACK; il rispondente passa dopo l'ultimo ACK (kAckCount,
// uno ogni kAckEveryS). Se l'handshake non si chiude entro kReplyTimeoutS il chiamante rinuncia e il rispondente torna in ascolto: tutte e due restano a R10.
constexpr double kTurnGapS = 0.3, kAckEveryS = 1.6;
constexpr int kAckCount = 3;
// RICERCA AUTOMATICA (11/12/2026, richiesta dell'autore): appena si e' in Voce diretta, a riposo, ogni mobile si annuncia a R10 («CQ diretto»: nominativo e posizione) e ascolta gli
// annunci degli altri; chi si sente va nell'elenco «stazioni trovate», da cui l'operatore sceglie con chi collegarsi. Con un'ora UTC valida l'annuncio esce in uno slot del
// ciclo (10 s, 4 slot da 2 s per le mobili e 2 s riservati ai nodi, lo slot viene dal nominativo): niente tentativi a caso; senza ora, CAD e ritardo casuale.
constexpr double kSearchCycleS = 10.0, kSearchSlotS = 2.0, kFoundTtlS = 35.0;
constexpr int kSearchSlots = 4, kMaxFound = 8;
// Nel ciclo da 10 s le mobili usano i primi 8 s (4 slot da 2 s, il CQ parte nei primi 0,3 s dello slot e dura al piu' 1,8 s); gli ultimi 2 s sono RISERVATI ai nodi (BEACON con l'ora a R10:
// voice_repeater.h), che hanno una regola di tempo a parte: un nodo «IU5HJU/N» e la mobile «IU5HJU» (o due nominativi con lo stesso slot) non finiscono mai uno sull'altra.
constexpr double kNodeWindowS = kSearchSlots * kSearchSlotS, kSearchStartS = 0.2;
constexpr double kEndShownS = 4.0;                 // quanto resta sullo schermo «nessuna risposta»
constexpr double kOverSilenceS = 1.5;              // senza pacchetti per tanto un over e' finito
constexpr int kMaxAudio = 192;
constexpr size_t kMaxFrame = 4 + 18 + kMaxAudio;

struct ModeInfo { int rung; int audioBytes; int bps; const char* name; };
inline const ModeInfo& modeInfo(int m) {
  static const ModeInfo t[kModeCount] = {{5, 192, 3200, "3200"}, {7, 72, 1200, "1200"}, {8, 42, 700, "700C"}};
  return t[m < 0 ? 0 : m >= kModeCount ? kModeCount - 1 : m];
}
inline size_t frameLen(int m, bool start) { return 4 + (start ? 18 : 0) + static_cast<size_t>(modeInfo(m).audioBytes); }
inline double airtimeS(int m, bool start) { return frameAirtimeS(modeInfo(m).rung, static_cast<int>(frameLen(m, start))); }
inline double occupancy(int m) { return airtimeS(m, false) / kPacketS; }

// il modo di qualita' migliore che regge con 6 dB di margine; altrimenti il piu' robusto se c'e' 3 dB; altrimenti nessuno
inline int bestMode(double levelDbm) {
  for (int m = 0; m < kModeCount; m++) if (levelDbm - sensitivityDbm(modeInfo(m).rung) >= kMarginDb) return m;
  return levelDbm - sensitivityDbm(modeInfo(kModeCount - 1).rung) >= kMarginMinDb ? kModeCount - 1 : kNoMode;
}
// un solo modo per tutti: decide il collegamento piu' debole
inline int groupMode(double levelA, double levelB) { return bestMode(levelA < levelB ? levelA : levelB); }
// margine in dB sul modo in uso, per le barre dello schermo
inline double marginDb(double levelDbm, int m) { return levelDbm - sensitivityDbm(modeInfo(m).rung); }

// ------------------------------------------------------------------------------------------------ 700C: 12 frame da 4 byte (28 bit alti) in 42 byte
inline void pack700c(const uint8_t* frames /* 12 x 4 */, uint8_t* out /* 42 */) {
  memset(out, 0, 42);
  for (int i = 0; i < 12; i++) {
    const uint32_t v = ((static_cast<uint32_t>(frames[4 * i]) << 24) | (static_cast<uint32_t>(frames[4 * i + 1]) << 16) | (static_cast<uint32_t>(frames[4 * i + 2]) << 8) | frames[4 * i + 3]) >> 4;
    for (int b = 0; b < 28; b++) {
      const int bit = (v >> (27 - b)) & 1, pos = i * 28 + b;
      if (bit) out[pos >> 3] = static_cast<uint8_t>(out[pos >> 3] | (0x80 >> (pos & 7)));
    }
  }
}
inline void unpack700c(const uint8_t* in /* 42 */, uint8_t* frames /* 12 x 4 */) {
  for (int i = 0; i < 12; i++) {
    uint32_t v = 0;
    for (int b = 0; b < 28; b++) { const int pos = i * 28 + b; v = (v << 1) | ((in[pos >> 3] >> (7 - (pos & 7))) & 1u); }
    v <<= 4;
    frames[4 * i] = static_cast<uint8_t>(v >> 24); frames[4 * i + 1] = static_cast<uint8_t>(v >> 16); frames[4 * i + 2] = static_cast<uint8_t>(v >> 8); frames[4 * i + 3] = static_cast<uint8_t>(v);
  }
}

// ------------------------------------------------------------------------------------------------ frame VOCE 14/13
struct StartInfo {
  char call[9] = "";
  uint8_t pos[7] = {0, 0, 0, 0, 0, 0, 0};
  int8_t rssi = 0, snr = 0;
  uint8_t lossPct = 0, proposed = 0, heard = 0;       // rapporto di ricezione dell'over precedente
};
inline int8_t clampS8(double v) { const long r = std::lround(v); return static_cast<int8_t>(r < -128 ? -128 : r > 127 ? 127 : r); }
inline size_t encVoce(uint8_t* out, size_t cap, int mode, uint8_t seq, bool start, bool last, const StartInfo* si, const uint8_t* audio, size_t n) {
  if (mode < 0 || mode > 7 || (start && !si) || cap < 4 + (start ? 18u : 0u) + n) return 0;
  size_t o = 0;
  out[o++] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[o++] = kSubVoce;
  out[o++] = static_cast<uint8_t>((start ? kFlagStart : 0) | (last ? kFlagLast : 0) | (mode << kModeShift));
  out[o++] = seq;
  if (start) {
    if (!mesh::packCall(si->call, out + o)) return 0;
    o += 6;
    memcpy(out + o, si->pos, 7); o += 7;
    out[o++] = static_cast<uint8_t>(si->rssi); out[o++] = static_cast<uint8_t>(si->snr);
    out[o++] = si->lossPct > 100 ? 100 : si->lossPct; out[o++] = si->proposed & 7; out[o++] = si->heard;
  }
  if (n) memcpy(out + o, audio, n);
  return o + n;
}
struct VoceFrame { bool start = false, last = false; int mode = 0; uint8_t seq = 0; StartInfo si; const uint8_t* audio = nullptr; size_t audioLen = 0; };
inline bool posValid(const uint8_t* p) {
  if (p[0] > 1) return false;
  if (p[0] == 0) for (int i = 1; i < 7; i++) if (p[i] > 0x7F) return false;
  return true;
}
// Come decVoce, ma di un pacchetto START con i campi illeggibili (nominativo, posizione o rapporto non validi) si tiene l'AUDIO e si butta solo l'intestazione: un pacchetto di voce non si perde per colpa del nominativo
// (prima prova su due schede, 09/12/2026: i pacchetti START, uno ogni 10, non arrivavano e lasciavano buchi nell'ascolto). false se non e' proprio un pacchetto di voce.
inline bool decVoceLoose(const uint8_t* b, size_t n, VoceFrame* v) {
  if (n < 4 + 18 || (b[0] >> 4) != mesh::kVersion || (b[0] & 15) != mesh::kTMesh || b[1] != kSubVoce || (b[2] & 0xE0) || !(b[2] & kFlagStart)) return false;
  v->start = true; v->last = b[2] & kFlagLast; v->mode = (b[2] >> kModeShift) & 7; v->seq = b[3];
  v->si = StartInfo(); v->audio = b + 22; v->audioLen = n - 22;
  return true;                                                         // si.call vuoto: nessun nominativo da questo pacchetto
}
// Perche' un pacchetto START non si legge: 1 nominativo, 2 posizione, 3 perdita, 4 modo proposto, 0 si legge (diagnostica, VSTD)
inline int startWhy(const uint8_t* b, size_t n) {
  if (n < 4 + 18) return 5;
  char c[9];
  if (!mesh::unpackCall(b + 4, c)) return 1;
  if (!posValid(b + 10)) return 2;
  if (b[19] > 100) return 3;
  if (b[20] > 7) return 4;
  return 0;
}
inline bool decVoce(const uint8_t* b, size_t n, VoceFrame* v) {
  if (n < 4 || (b[0] >> 4) != mesh::kVersion || (b[0] & 15) != mesh::kTMesh || b[1] != kSubVoce) return false;
  const uint8_t fl = b[2];
  if (fl & 0xE0) return false;
  v->start = fl & kFlagStart; v->last = fl & kFlagLast; v->mode = (fl >> kModeShift) & 7; v->seq = b[3];
  size_t o = 4;
  if (v->start) {
    if (n < 4 + 18) return false;
    if (!mesh::unpackCall(b + 4, v->si.call) || !posValid(b + 10)) return false;
    memcpy(v->si.pos, b + 10, 7);
    v->si.rssi = static_cast<int8_t>(b[17]); v->si.snr = static_cast<int8_t>(b[18]); v->si.lossPct = b[19]; v->si.proposed = b[20]; v->si.heard = b[21];
    if (v->si.lossPct > 100 || v->si.proposed > 7) return false;
    o = 22;
  }
  v->audio = b + o; v->audioLen = n - o;
  return true;
}

// ------------------------------------------------------------------------------------------------ frame VOCE_SESS 14/14 (23 byte di corpo)
enum SessKind : uint8_t { kSessCall = 1, kSessReply = 2, kSessConfirm = 3, kSessExit = 4, kSessCq = 5, kSessAck = 6 };
struct Sess { uint8_t kind = 0; char frm[9] = "", to[9] = ""; uint8_t pos[7] = {0, 0, 0, 0, 0, 0, 0}; int8_t rssi = 0, snr = 0; uint8_t mode = 0;
             bool hasTime = false; uint64_t utcMs = 0; uint16_t sigmaMs = 0; uint8_t hops = 0; };      // il CQ puo' portare un'ora di riferimento (11/12/2026)
constexpr size_t kSessLen = 2 + 23;
constexpr size_t kSessTimeLen = 9, kSessCqTimeLen = kSessLen + kSessTimeLen;       // CQ con l'ora: secondi Unix (4), millisecondi (2), incertezza in ms (2), salti (1): come nel BEACON con l'ora
inline size_t encSess(uint8_t* out, size_t cap, uint8_t kind, const char* frm, const char* to, const uint8_t* pos7, int8_t rssi, int8_t snr, uint8_t mode) {
  if (cap < kSessLen || kind < 1 || kind > 6 || mode > 7) return 0;
  out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubSess; out[2] = kind;
  if (!mesh::packCall(frm, out + 3) || !mesh::packCall(to, out + 9)) return 0;
  memcpy(out + 15, pos7, 7);
  out[22] = static_cast<uint8_t>(rssi); out[23] = static_cast<uint8_t>(snr); out[24] = mode;
  return kSessLen;
}
// L'annuncio CQ della ricerca, con l'ora UTC dell'inizio della trasmissione se chi lo manda ne ha una buona (stesse regole del BEACON con l'ora: incertezza al massimo 1000 ms, al massimo 4 salti).
inline size_t encSessCq(uint8_t* out, size_t cap, const char* frm, const uint8_t* pos7, bool hasTime, uint64_t utcMs, uint16_t sigmaMs, uint8_t hops) {
  if (hasTime && (cap < kSessCqTimeLen || sigmaMs == 0 || utcMs >= (1ull << 32) * 1000ull)) return 0;
  const size_t n = encSess(out, cap, kSessCq, frm, "CQ", pos7, 0, 0, 0);
  if (!n || !hasTime) return n;
  const uint32_t sec = static_cast<uint32_t>(utcMs / 1000); const uint16_t ms = static_cast<uint16_t>(utcMs % 1000);
  out[25] = static_cast<uint8_t>(sec >> 24); out[26] = static_cast<uint8_t>(sec >> 16); out[27] = static_cast<uint8_t>(sec >> 8); out[28] = static_cast<uint8_t>(sec);
  out[29] = static_cast<uint8_t>(ms >> 8); out[30] = static_cast<uint8_t>(ms); out[31] = static_cast<uint8_t>(sigmaMs >> 8); out[32] = static_cast<uint8_t>(sigmaMs); out[33] = hops;
  return kSessCqTimeLen;
}
inline bool decSess(const uint8_t* b, size_t n, Sess* s) {
  if (n < kSessLen || (n != kSessLen && !(n == kSessCqTimeLen && b[2] == kSessCq)) || (b[0] >> 4) != mesh::kVersion || (b[0] & 15) != mesh::kTMesh || b[1] != kSubSess) return false;
  if (b[2] < 1 || b[2] > 6 || b[24] > 7) return false;
  if (!mesh::unpackCall(b + 3, s->frm) || !mesh::unpackCall(b + 9, s->to) || !posValid(b + 15)) return false;
  s->kind = b[2]; memcpy(s->pos, b + 15, 7); s->rssi = static_cast<int8_t>(b[22]); s->snr = static_cast<int8_t>(b[23]); s->mode = b[24];
  s->hasTime = false;
  if (n == kSessCqTimeLen) {
    const uint32_t sec = (static_cast<uint32_t>(b[25]) << 24) | (static_cast<uint32_t>(b[26]) << 16) | (static_cast<uint32_t>(b[27]) << 8) | b[28];
    const uint16_t ms = static_cast<uint16_t>((b[29] << 8) | b[30]), sg = static_cast<uint16_t>((b[31] << 8) | b[32]);
    if (ms > 999 || sg == 0) return false;
    s->hasTime = true; s->utcMs = static_cast<uint64_t>(sec) * 1000u + ms; s->sigmaMs = sg; s->hops = b[33];
  }
  return true;
}

// ------------------------------------------------------------------------------------------------ la sessione
enum class State : uint8_t { Listening, Calling, Replying, Connected, NoAnswer, Failed };
inline bool isParity(const uint8_t* b, size_t n) {
  return n == kParityLen && (b[0] >> 4) == mesh::kVersion && (b[0] & 15) == mesh::kTMesh && b[1] == kSubVoce && (b[2] & kFlagParity) && !(b[2] & 0x1F) && b[4] >= 2 && b[4] <= kParityGroup;
}
struct TimeRef { uint64_t utcMs = 0; uint16_t sigmaMs = 0; uint8_t hops = 0; size_t len = 0; int rung = 0; };      // un riferimento d'ora sentito in un annuncio (inizio della trasmissione, come scritto dal mittente)
struct Found { char call[9] = ""; uint8_t pos[7] = {0}; int8_t rssi = 0, snr = 0; double level = -140, at = 0; };
struct Out { bool announce = false; bool tx = false; uint8_t frame[kMaxFrame]; size_t n = 0; int setRung = -1; };
struct RxAudio { uint8_t data[kMaxAudio]; size_t n = 0; int lostBefore = 0; bool first = false; bool last = false; };

inline bool sameCall(const char* a, const char* b) {
  for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32); if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 32); if (x != y) return false; }
  return *a == *b;
}

class Session {
 public:
  void begin(const char* myCall, const uint8_t* pos7, bool locked = false) {
    snprintf(me_, sizeof(me_), "%s", myCall);
    setPos(pos7);
    locked_ = false;
    toListening(0.0);
    locked_ = locked;
    if (locked_) { st_ = State::Connected; mode_ = 0; confirmLeft_ = 0; tConn_ = 0; }          // voce standard: sempre collegata, 3200 a R5
  }
  bool locked() const { return locked_; }
  void setPos(const uint8_t* pos7) { memcpy(pos_, pos7, 7); }

  // ----- comandi dell'operatore
  bool call(const char* peer, double now) {
    if (locked_) return false;
    if (st_ != State::Listening && st_ != State::NoAnswer && st_ != State::Failed) return false;
    uint8_t t[6];
    if (!mesh::packCall(peer, t) || sameCall(peer, me_)) return false;
    snprintf(peer_, sizeof(peer_), "%s", peer);
    st_ = State::Calling; t0_ = now; nextTx_ = now; calls_ = 0; gotReply_ = false; confirmDue_ = -1; havePeer_ = false; peerLeft_ = false;
    return true;
  }
  void listen(double now) { toListening(now); }
  // l'operatore esce: ESCI mandato tre volte a un secondo; poi lo stato resta com'e' (chi ha chiamato deve cambiare modo)
  void exitSession(double now) {
    if (locked_) return;
    if (st_ == State::Connected || st_ == State::Replying || st_ == State::Calling) { exitLeft_ = 3; nextTx_ = now; }
  }
  bool exiting() const { return exitLeft_ > 0; }

  // ----- stato
  State state() const { return st_; }
  const char* peer() const { return peer_; }
  bool havePeerPos() const { return havePeer_; }
  const uint8_t* peerPos() const { return peerPos_; }
  int mode() const { return mode_; }
  double peerLevelDbm() const { return level_; }          // ultimo livello misurato dell'altra mobile (dBm)
  bool peerLeft() const { return peerLeft_; }
  double elapsed(double now) const { return now - t0_; }
  double sessionStart() const { return tConn_; }
  int lossPct() const { return lastLoss_; }           // perdita dell'ultimo over ascoltato
  int peerLossPct() const { return peerLoss_; }       // quello che l'altra mobile ha sentito del mio ultimo over
  bool peerReport() const { return havePeerReport_; }
  // il gradino su cui ascoltare: R10 finche' la sessione non e' avviata e le conferme non sono uscite; poi quello del modo. Il guscio lo applica DOPO aver trasmesso quello che poll() ha dato.
  int rungNow() const { return locked_ ? modeInfo(0).rung : st_ == State::Connected && confirmLeft_ == 0 ? modeInfo(mode_).rung : kCallRung; }
  double lastRxAt() const { return lastRx_; }
  bool rxOver() const { return rxOver_; }
  bool txOver() const { return txOver_; }
  // voce standard: statistiche e limite del turno
  bool turnLimit() const { return limitHit_; }
  uint32_t rxPackets() const { return rxN_; }
  uint32_t dupPackets() const { return dupN_; }
  uint32_t startBad() const { return startBadN_; }          // pacchetti START con l'intestazione illeggibile (l'audio si e' ascoltato)
  int startBadWhy() const { return badWhy_; }                  // motivo dell'ultimo START illeggibile (startWhy)
  const uint8_t* startBadHeader() const { return badHdr_; }    // i suoi primi 22 byte
  uint32_t rejected() const { return rejectedN_; }          // frame di voce scartati del tutto
  size_t audioQueued() const { return static_cast<size_t>(qn_); }
  uint32_t lostPackets() const { return lostTot_; }
  uint32_t relayedHeard() const { return relayedN_; }
  double rxRssi() const { return rxRssi_; }
  double rxSnr() const { return rxSnr_; }

  // ----- un frame dalla radio. rung = il gradino su cui la radio ascoltava.
  void onFrame(const uint8_t* b, size_t n, double rssi, double snr, int rung, double now) {
    if (locked_) { onFrameLocked(b, n, rssi, snr, now); return; }
    Sess s;
    if (decSess(b, n, &s)) { onSess(s, rssi, snr, rung, now); return; }
    VoceFrame v;
    if (decVoce(b, n, &v)) onVoice(v, b, n, rssi, snr, rung, now);
  }

  // ----- quello che c'e' da trasmettere ora (chiamate, risposte, conferme, uscita)
  bool poll(double now, Out* out) {
    out->tx = false; out->setRung = -1; out->announce = false;
    if (exitLeft_ > 0) {
      if (now < nextTx_) return false;
      exitLeft_--; nextTx_ = now + 1.0;
      out->n = encSess(out->frame, sizeof(out->frame), kSessExit, me_, peer_[0] ? peer_ : "CQ", pos_, 0, 0, static_cast<uint8_t>(mode_));
      out->tx = out->n > 0;
      return out->tx;
    }
    switch (st_) {
      case State::Listening:
        if (search_ && !locked_ && !rxOver_ && now >= holdUntil_) {
          bool go = false;
          if (utcValid_) {                                                   // slot dall'orologio: ciclo da 10 s, lo slot dal nominativo
            const double u = now + utcOff_; const long cyc = static_cast<long>(u / kSearchCycleS); const double ph = u - static_cast<double>(cyc) * kSearchCycleS;
            const double s0 = static_cast<double>(searchSlot()) * kSearchSlotS;
            if (cyc != lastCycle_ && ph >= s0 && ph < s0 + kSearchStartS) { lastCycle_ = cyc; go = true; }
          } else if (now >= nextAnn_) { annN_++; nextAnn_ = now + kSearchCycleS + static_cast<double>((callHash() + annN_ * 7919u) % 3000u) / 1000.0; go = true; }      // senza ora: ogni 10 s piu' 0-3 s casuali
          if (go) { out->n = encSessCq(out->frame, sizeof(out->frame), me_, pos_, utcValid_, static_cast<uint64_t>((now + utcOff_) * 1000.0), clkSigma_ < 1 ? 1 : clkSigma_, clkHops_); out->tx = out->announce = out->n > 0; return out->tx; }
        }
        break;
      case State::Calling:
        if (gotReply_) {                                                 // risposta sentita: si conferma (una volta per ogni REPLY sentita), si aspetta l'ACK
          if (now - tReply_ >= kReplyTimeoutS) { gotReply_ = false; st_ = State::NoAnswer; tEnd_ = now; return false; }
          if (confirmDue_ >= 0 && now >= confirmDue_) {
            confirmDue_ = -1;
            out->n = encSess(out->frame, sizeof(out->frame), kSessConfirm, me_, peer_, pos_, 0, 0, static_cast<uint8_t>(mode_));
            out->tx = out->n > 0; return out->tx;
          }
          return false;
        }
        if (now - t0_ >= kCallTimeoutS) { st_ = State::NoAnswer; tEnd_ = now; return false; }
        if (now >= nextTx_) {
          calls_++; nextTx_ = now + kCallEveryS;
          out->n = encSess(out->frame, sizeof(out->frame), kSessCall, me_, peer_, pos_, 0, 0, 0);
          out->tx = out->n > 0; return out->tx;
        }
        break;
      case State::Replying:
        if (now - t0_ >= kReplyTimeoutS) { toListening(now); return false; }
        if (now >= nextTx_) {
          nextTx_ = now + kReplyEveryS;
          out->n = encSess(out->frame, sizeof(out->frame), kSessReply, me_, peer_, pos_, clampS8(rssiHeard_), clampS8(snrHeard_), static_cast<uint8_t>(proposal_));
          out->tx = out->n > 0; return out->tx;
        }
        break;
      case State::Connected:
        if (confirmLeft_ > 0 && now >= nextTx_) {                       // il rispondente: gli ACK escono a R10; poi si passa al gradino del modo
          confirmLeft_--; nextTx_ = now + kAckEveryS;
          out->n = encSess(out->frame, sizeof(out->frame), kSessAck, me_, peer_, pos_, 0, 0, static_cast<uint8_t>(mode_));
          out->tx = out->n > 0;
          if (confirmLeft_ == 0) out->setRung = modeInfo(mode_).rung;   // dopo l'ultima conferma (il guscio la trasmette e poi cambia gradino)
          return out->tx;
        }
        break;
      default: break;
    }
    return false;
  }
  // ----- ricerca automatica delle stazioni (R10)
  void setSearch(bool on) { search_ = on; }
  // per lo schermo: la scheda ha appena trasmesso un annuncio di ricerca (TX) o ne ha appena sentito uno (RX): «CERCO...TX» / «CERCO...RX», perche' ogni 10 s trasmette da sola
  void announceSent(double now) { lastCqTx_ = now; }                   // il guscio lo chiama quando l'annuncio e' DAVVERO uscito (non rimandato per canale occupato)
  bool searchTxRecent(double now, double secs = 2.5) const { return lastCqTx_ >= 0 && now - lastCqTx_ <= secs; }
  bool searchRxRecent(double now, double secs = 2.0) const { return lastCqRx_ >= 0 && now - lastCqRx_ <= secs; }
  bool searching() const { return search_ && !locked_ && st_ == State::Listening; }
  // l'ora UTC (secondi) in questo istante `now`; senza ora valida gli annunci escono a tempo con ritardo casuale
  void setUtc(bool valid, double utcSec, double now) { setClock(valid, static_cast<uint64_t>(utcSec > 0 ? utcSec * 1000.0 : 0), 50, 0, now); }
  // l'orologio della scheda in questo istante (`valid` solo se abbastanza buono per mandarlo: incertezza <= 1000 ms, salti <= 4): serve agli slot e va nel CQ
  void setClock(bool valid, uint64_t utcMs, uint16_t sigmaMs, uint8_t hops, double now) { utcValid_ = valid; utcOff_ = static_cast<double>(utcMs) / 1000.0 - now; clkSigma_ = sigmaMs; clkHops_ = hops; }
  // un riferimento d'ora arrivato in un CQ: una sola volta
  bool takeTime(TimeRef* t) { if (!rxTimeValid_) return false; *t = rxTime_; rxTimeValid_ = false; return true; }
  bool utcValid() const { return utcValid_; }
  // il guscio trova il canale occupato (CAD): l'annuncio non e' uscito, si riprova fra poco (ritardo casuale)
  void deferAnnounce(double now) { holdUntil_ = now + 0.4 + static_cast<double>((callHash() + ++annN_ * 31u) % 1500u) / 1000.0; lastCycle_ = -1; nextAnn_ = now; }
  int searchSlot() const { return static_cast<int>(callHash() % static_cast<uint32_t>(kSearchSlots)); }
  // le stazioni sentite negli ultimi kFoundTtlS secondi, dalla piu' forte; ritorna quante (al massimo cap)
  int found(Found* outArr, int cap, double now) const {
    int n = 0;
    for (int i = 0; i < kMaxFound; i++) {
      const Found& f = found_[i];
      if (!f.call[0] || now - f.at > kFoundTtlS) continue;
      int k = n < cap ? n++ : -1;
      if (k < 0) break;
      outArr[k] = f;
      while (k > 0 && outArr[k].level > outArr[k - 1].level) { const Found t = outArr[k]; outArr[k] = outArr[k - 1]; outArr[k - 1] = t; k--; }
    }
    return n;
  }
  // fine di un over ascoltato per silenzio
  void tick(double now) {
    if (rxOver_ && locked_) drain(now);
    if (rxOver_ && now - lastRx_ > kOverSilenceS) { if (locked_) drain(now, true); if (rxOver_) endRxOver(); }
    if ((st_ == State::NoAnswer || st_ == State::Failed) && now - tEnd_ > kEndShownS) toListening(now);       // dopo qualche secondo si torna ad ascoltare (nessun timer verso la V2: si esce a comando)
  }

  // ----- la voce: il guscio chiama startOver quando si preme il PTT (falso se l'altra mobile sta parlando), txPacket per ogni 0,48 s di voce, endOver al rilascio
  // channelBusy (CAD): in voce standard il PTT si rifiuta a canale occupato; la voce diretta non lo guarda.
  bool startOver(double now, bool channelBusy = false) {
    if (st_ != State::Connected || confirmLeft_ > 0 || rxOver_ || (locked_ && channelBusy)) return false;
    txOver_ = true; txSeq_ = 0; pCount_ = 0; pReady_ = false; pLast_ = false; limitHit_ = false; (void)now;
    return true;
  }
  // audio = i byte del modo in uso (192 / 72 / 42); l'ultimo pacchetto porta last. Ritorna la lunghezza del frame da trasmettere (0 se non si puo')
  size_t txPacket(const uint8_t* audio, size_t n, bool last, uint8_t* out, size_t cap, double now = -1) {
    if (!txOver_ || n != static_cast<size_t>(modeInfo(mode_).audioBytes)) return 0;
    if (locked_ && txSeq_ + 1 >= kStdMaxPackets) { last = true; limitHit_ = true; }           // turno massimo (30 s): l'ultimo pacchetto esce da solo con il flag di fine
    const bool start = locked_ ? (txSeq_ % kStdStartEvery == 0 || txSeq_ == 1 || last) : txSeq_ == 0;      // voce standard: nominativo, posizione e rapporto nel pacchetto 0 (START piccolo), nel 1 (il primo di audio: sulle schede il primo pacchetto dopo il silenzio non veniva usato, il nominativo compariva dopo 5 s), ogni 10 e SEMPRE nell'ultimo (come la v2: il END porta il nominativo), cosi' anche un turno di 1 s lo mostra se il primo si perde
    StartInfo si;
    snprintf(si.call, sizeof(si.call), "%s", me_);
    memcpy(si.pos, pos_, 7);
    si.rssi = clampS8(rxRssi_); si.snr = clampS8(rxSnr_); si.lossPct = static_cast<uint8_t>(lastLoss_ < 0 ? 0 : lastLoss_); si.proposed = static_cast<uint8_t>(mode_); si.heard = static_cast<uint8_t>(lastHeard_);
    const size_t len = encVoce(out, cap, mode_, txSeq_, start, last, &si, audio, n);
    if (len && locked_ && radioOnly_) out[2] = static_cast<uint8_t>(out[2] | kFlagRadioOnly);
    if (len) {
      if (locked_ && parityOn_ && n == static_cast<size_t>(kMaxAudio)) {                    // parita' del gruppo: XOR degli audio, il frame esce dopo il pacchetto che chiude il gruppo (o l'ultimo del turno)
        if (pCount_ == 0) memset(pAcc_, 0, sizeof pAcc_);
        for (size_t i = 0; i < n; i++) pAcc_[i] = static_cast<uint8_t>(pAcc_[i] ^ audio[i]);
        pCount_++;
        if (last) pLast_ = true;
        if (pCount_ == kParityGroup || last) { if (pCount_ >= 2) { pReady_ = true; pSeq_ = static_cast<uint8_t>(txSeq_ + 1 - pCount_); } else { pCount_ = 0; pLast_ = false; } }
      }
      txSeq_++; if (now >= 0) lastTxAt_ = now;
    }
    if (last) txOver_ = false;
    return len;
  }
  // Voce standard, come la v2 (09/12/2026): il pacchetto 0 e' un START PICCOLO, senza audio (nominativo, posizione, rapporto: 22 byte), che esce subito; l'audio parte dal pacchetto 1.
  // Nel gruppo della parita' il START conta come audio tutto a zero.
  size_t txStartOnly(uint8_t* out, size_t cap, double now = -1) {
    if (!locked_ || !txOver_ || txSeq_ != 0) return 0;
    StartInfo si;
    snprintf(si.call, sizeof(si.call), "%s", me_);
    memcpy(si.pos, pos_, 7);
    si.rssi = clampS8(rxRssi_); si.snr = clampS8(rxSnr_); si.lossPct = static_cast<uint8_t>(lastLoss_ < 0 ? 0 : lastLoss_); si.proposed = static_cast<uint8_t>(mode_); si.heard = static_cast<uint8_t>(lastHeard_);
    const size_t len = encVoce(out, cap, mode_, 0, true, false, &si, nullptr, 0);
    if (!len) return 0;
    if (radioOnly_) out[2] = static_cast<uint8_t>(out[2] | kFlagRadioOnly);
    if (parityOn_) { memset(pAcc_, 0, sizeof pAcc_); pCount_ = 1; pLast_ = false; }
    txSeq_ = 1; if (now >= 0) lastTxAt_ = now;
    return len;
  }
  void endOver() { txOver_ = false; }
  // parita' XOR (voce standard): dopo txPacket, se parityPending() il guscio trasmette anche questo frame
  bool parityPending() const { return pReady_; }
  size_t parityFrame(uint8_t* out, size_t cap) {
    if (!pReady_ || cap < kParityLen) return 0;
    out[0] = static_cast<uint8_t>((mesh::kVersion << 4) | mesh::kTMesh); out[1] = kSubVoce;
    out[2] = static_cast<uint8_t>(kFlagParity | (radioOnly_ ? kFlagRadioOnly : 0)); out[3] = pSeq_;
    out[4] = static_cast<uint8_t>(pCount_); out[5] = pLast_ ? 1 : 0;
    memcpy(out + 6, pAcc_, kMaxAudio);
    pReady_ = false; pCount_ = 0; pLast_ = false;
    return kParityLen;
  }
  void setParity(bool on) { parityOn_ = on; }
  // mappa dell'ultimo over ascoltato, un carattere per pacchetto: '.' sentito, 'R' rifatto con la parita', 'X' perso (diagnostica di VSTD; i START sono il 0, ogni 10 e l'ultimo)
  void overMap(char* out, size_t cap) const {
    size_t k = 0;
    for (int i = 0; i <= maxSeq_ && i < 64 && k + 1 < cap; i++) out[k++] = !seen_[i] ? 'X' : (recMask_ & (1ULL << i)) ? 'R' : '.';
    out[k] = 0;
  }
  uint32_t recovered() const { return recoveredN_; }
  int lastOverLost() const { return lostN_; }                         // persi nell'ultimo over ascoltato (dopo la parita')
  int lastOverRecovered() const { return overRecN_; }                 // rifatti con la parita' nell'ultimo over                  // pacchetti rifatti con la parita'
  void setRadioOnly(bool on) { radioOnly_ = on; }                     // voce standard: i frame escono col bit «solo radio» (i nodi non li portano in rete)
  bool radioOnly() const { return radioOnly_; }
  // quando puo' uscire l'ultimo pacchetto (voce standard): subito, oppure alla cadenza di 0,48 s se l'ultimo e' uscito da meno di kStdLastGuardS (la copia del ripetitore lo coprirebbe)
  double lastReadyAt(double now) const { return locked_ && now - lastTxAt_ < kStdLastGuardS ? lastTxAt_ + kPacketS : now; }
  // audio ricevuto da decodificare (una volta per pacchetto)
  bool popAudio(RxAudio* a) {
    if (qn_ == 0) return false;
    *a = q_[qh_]; qh_ = (qh_ + 1) % kQ; qn_--;
    return true;
  }

 private:
  static constexpr int kQ = 8;
  uint32_t callHash() const { uint32_t h = 2166136261u; for (const char* c = me_; *c; c++) { char x = *c; if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32); h = (h ^ static_cast<uint8_t>(x)) * 16777619u; } return h; }
  void addFound(const Sess& s, double rssi, double snr, double lvl, double now) {
    int k = -1, oldest = 0;
    for (int i = 0; i < kMaxFound; i++) {
      if (found_[i].call[0] && sameCall(found_[i].call, s.frm)) { k = i; break; }
      if (!found_[i].call[0] || now - found_[i].at > kFoundTtlS) { if (k < 0 || found_[k].call[0]) k = i; }
      if (found_[i].at < found_[oldest].at) oldest = i;
    }
    if (k < 0) k = oldest;
    Found& f = found_[k];
    snprintf(f.call, sizeof(f.call), "%s", s.frm); memcpy(f.pos, s.pos, 7); f.rssi = clampS8(rssi); f.snr = clampS8(snr); f.level = lvl; f.at = now;
  }
  bool gotReply_ = false; double tReply_ = 0, confirmDue_ = -1;
  void toListening(double now) {
    gotReply_ = false; confirmDue_ = -1;
    st_ = State::Listening; peer_[0] = 0; t0_ = now; confirmLeft_ = 0; exitLeft_ = 0; txOver_ = false; rxOver_ = false; mode_ = 0; havePeer_ = false; peerLeft_ = false; qh_ = qn_ = 0;
    lastLoss_ = -1; peerLoss_ = 0; havePeerReport_ = false; lastHeard_ = 0;
    nextAnn_ = now + 1.0; holdUntil_ = 0; lastCycle_ = -1;                // ricerca: il primo annuncio esce subito (senza ora) o nel prossimo slot
  }
  void onSess(const Sess& s, double rssi, double snr, int rung, double now) {
    if (!sameCall(s.to, me_) && !((s.kind == kSessExit || s.kind == kSessCq) && sameCall(s.to, "CQ"))) return;           // non e' per me
    if (sameCall(s.frm, me_)) return;
    const double lvl = v3::levelDbm(rssi, snr, rung);
    switch (s.kind) {
      case kSessCq:
        if (rung == kCallRung && sameCall(s.to, "CQ")) {
          addFound(s, rssi, snr, lvl, now); lastCqRx_ = now;
          if (s.hasTime) { rxTime_.utcMs = s.utcMs; rxTime_.sigmaMs = s.sigmaMs; rxTime_.hops = s.hops; rxTime_.len = kSessCqTimeLen; rxTime_.rung = rung; rxTimeValid_ = true; }
        }
        break;
      case kSessCall:
        if (st_ != State::Listening && st_ != State::NoAnswer && st_ != State::Failed) { if (st_ == State::Replying && sameCall(s.frm, peer_)) { /* ritentativo del chiamante: si risponde al prossimo giro */ } return; }
        if (rung != kCallRung) return;
        {
          const int m = bestMode(lvl);
          if (m == kNoMode) return;                                      // troppo debole per qualunque modo: non si risponde (il chiamante scade)
          snprintf(peer_, sizeof(peer_), "%s", s.frm); memcpy(peerPos_, s.pos, 7); havePeer_ = true; peerLeft_ = false;
          rssiHeard_ = rssi; snrHeard_ = snr; level_ = lvl; proposal_ = m;
          st_ = State::Replying; t0_ = now; nextTx_ = now + kTurnGapS;
        }
        break;
      case kSessReply:
        if (st_ != State::Calling || !sameCall(s.frm, peer_) || rung != kCallRung) return;
        {
          const double theirs = v3::levelDbm(s.rssi, s.snr, kCallRung);     // come mi ha sentito lui
          int m = groupMode(lvl, theirs);
          if (m == kNoMode) { st_ = State::Failed; tEnd_ = now; return; }
          if (s.mode > static_cast<uint8_t>(m) && s.mode < kModeCount) m = s.mode;     // la proposta piu' robusta vince
          memcpy(peerPos_, s.pos, 7); havePeer_ = true; level_ = lvl;
          mode_ = m; lastRx_ = now;
          if (!gotReply_) { gotReply_ = true; tReply_ = now; }
          confirmDue_ = now + kTurnGapS;                                  // si conferma dopo la fine della sua REPLY (anche se la REPLY si ripete: la mia CONFIRM era andata persa)
        }
        break;
      case kSessConfirm:
        if (st_ != State::Replying || !sameCall(s.frm, peer_) || rung != kCallRung || s.mode >= kModeCount) return;
        mode_ = s.mode; st_ = State::Connected; tConn_ = now; lastRx_ = now;
        confirmLeft_ = kAckCount; nextTx_ = now + kTurnGapS;            // ACK a R10, poi il gradino del modo
        break;
      case kSessAck:
        if (st_ != State::Calling || !gotReply_ || !sameCall(s.frm, peer_) || rung != kCallRung || s.mode >= kModeCount) return;
        mode_ = s.mode; gotReply_ = false; st_ = State::Connected; tConn_ = now; lastRx_ = now; confirmLeft_ = 0;     // chiuso: si passa subito al gradino del modo
        break;
      case kSessExit:
        if (!sameCall(s.frm, peer_)) return;
        peerLeft_ = true;
        break;
      default: break;
    }
  }
  void onVoice(const VoceFrame& v, const uint8_t*, size_t, double rssi, double snr, int rung, double now) {
    if (st_ != State::Connected || confirmLeft_ > 0 || txOver_ || rung != modeInfo(mode_).rung || v.mode != mode_) return;
    if (v.audioLen != static_cast<size_t>(modeInfo(mode_).audioBytes)) return;
    if (v.start) {
      if (!sameCall(v.si.call, peer_)) return;                           // un'altra stazione sullo stesso gradino
      if (rxOver_) endRxOver();
      rxOver_ = true; expect_ = 0; heardN_ = 0; lostN_ = 0; overRssi_ = 0; overSnr_ = 0; overN_ = 0;
      memcpy(peerPos_, v.si.pos, 7); havePeer_ = true;
      peerLoss_ = v.si.lossPct; havePeerReport_ = true;                  // quello che lui ha sentito del mio over precedente
    } else if (!rxOver_) return;
    const int gap = static_cast<uint8_t>(v.seq - expect_);               // pacchetti persi fra il precedente e questo (aritmetica a 8 bit)
    if (gap > 0 && gap < 64) lostN_ += gap;
    expect_ = static_cast<uint8_t>(v.seq + 1);
    heardN_++; overRssi_ += rssi; overSnr_ += snr; overN_++;
    rxRssi_ = overRssi_ / overN_; rxSnr_ = overSnr_ / overN_; level_ = v3::levelDbm(rxRssi_, rxSnr_, rung);
    lastRx_ = now;
    if (qn_ < kQ) {
      RxAudio& a = q_[(qh_ + qn_) % kQ]; memcpy(a.data, v.audio, v.audioLen); a.n = v.audioLen; a.lostBefore = gap > 0 && gap < 64 ? gap : 0; a.first = v.start; a.last = v.last; qn_++;
    }
    if (v.last) endRxOver();
  }
  // ---- voce standard: ascolta chiunque; un turno comincia con un pacchetto 0 (o con il primo che si sente: chi entra a meta' turno sente l'audio subito e il nominativo al prossimo START)
  void onFrameLocked(const uint8_t* b, size_t n, double rssi, double snr, double now) {
    if (n < 4 || n > kMaxFrame || txOver_) return;                       // mentre si parla non si ascolta
    if (isParity(b, n)) { onParity(b, rssi, now); return; }
    uint8_t t[kMaxFrame];
    memcpy(t, b, n);
    const bool relayed = (t[2] & kFlagRelayed) != 0;
    // Le copie che il nodo ripete dei MIEI pacchetti non vanno riascoltate: l'ultima copia arriva dopo il rilascio del PTT, quando non si sta piu' trasmettendo, e sembrava un turno nuovo («mi riascolto per un attimo»,
    // prima prova col nodo, 16/12/2026). Si scarta una copia ripetuta nei kOwnEchoS secondi dopo la mia ultima trasmissione se non si sta gia' ascoltando qualcuno, e ogni frame col mio nominativo nello START.
    if (relayed && !rxOver_ && now - lastTxAt_ < kOwnEchoS) return;
    t[2] = static_cast<uint8_t>(t[2] & ~(kFlagRelayed | kFlagRadioOnly));
    VoceFrame v;
    if (!decVoce(t, n, &v)) { if (!decVoceLoose(t, n, &v)) { rejectedN_++; return; } startBadN_++; badWhy_ = startWhy(t, n); memcpy(badHdr_, t, n < 22 ? n : 22); }       // START illeggibile: si ascolta lo stesso
    if (v.mode != 0 || v.audioLen > static_cast<size_t>(kMaxAudio) || v.audioLen % 16 != 0) { rejectedN_++; return; }
    if (v.start && v.si.call[0] && sameCall(v.si.call, me_)) return;           // il mio nominativo: sono io (copia del nodo), non un altro
    const bool dupOfTurnStart = v.start && v.seq == 0 && seen_[0] && now - lastRx_ < 0.3;      // la copia ripetuta del pacchetto 0, non un turno nuovo
    const bool newOver = !rxOver_ || (v.start && v.seq == 0 && seen_[0] && !dupOfTurnStart) || (v.start && v.si.call[0] && peer_[0] && !sameCall(v.si.call, peer_));
    if (newOver) {
      if (rxOver_) { drain(now, true); if (rxOver_) endRxOver(); }
      rxOver_ = true; resetHold(); memset(seen_, 0, sizeof(seen_)); maxSeq_ = -1; lastSeq_ = -1; heardN_ = 0; lostN_ = 0; overRssi_ = 0; overSnr_ = 0; overN_ = 0; peer_[0] = 0; havePeer_ = false;
    }
    if (relayed) relayedN_++;
    if (seen_[v.seq]) { dupN_++; return; }
    seen_[v.seq] = true; if (v.seq > maxSeq_) maxSeq_ = v.seq;
    heardN_++; rxN_++;
    overRssi_ += rssi; overSnr_ += snr; overN_++;
    rxRssi_ = overRssi_ / overN_; rxSnr_ = overSnr_ / overN_; level_ = v3::levelDbm(rxRssi_, rxSnr_, modeInfo(0).rung);
    lastRx_ = now;
    if (v.start && v.si.call[0]) {
      snprintf(peer_, sizeof(peer_), "%s", v.si.call); memcpy(peerPos_, v.si.pos, 7); havePeer_ = true;
      peerLoss_ = v.si.lossPct; havePeerReport_ = true;
    }
    // il pacchetto va in un posto per numero d'ordine: si ascolta in ordine, subito se non manca niente; se manca un pacchetto si aspetta la parita' del gruppo (poi si rinuncia)
    if (relNext_ < 0) relNext_ = joinSeq_ = v.seq < kParityGroup ? 0 : v.seq;   // nel primo gruppo si parte da 0: se e' il pacchetto START ad essere perso, la parita' lo rifa'
    if (v.seq < relNext_) return;                                          // una copia arrivata dopo il pacchetto seguente e' troppo tardi per ascoltarla
    putSlot(v.seq, v.audio, v.audioLen, v.start, v.last);
    tryGroup(v.seq & ~3);
    drain(now);
  }
  // ---- parita': posti per numero d'ordine, recupero di un solo pacchetto per gruppo, ascolto in ordine
  struct Slot { bool have = false; int seq = -1; bool start = false, last = false; size_t n = 0; uint8_t data[kMaxAudio]; };
  struct Par { bool have = false; int g0 = -1, count = 0; bool last = false; uint8_t x[kMaxAudio]; };
  static constexpr int kSlots = 16;
  Slot& slotOf(int seq) { return slots_[seq & (kSlots - 1)]; }
  bool slotHas(int seq) { const Slot& s = slots_[seq & (kSlots - 1)]; return s.have && s.seq == seq; }
  void resetHold() {
    for (auto& s : slots_) s.have = false;
    for (auto& p : par_) p.have = false;
    recMask_ = 0; overRecN_ = 0; relNext_ = -1; joinSeq_ = 0; lostRun_ = 0; emitted_ = false; parityHeard_ = false;
  }
  void putSlot(int seq, const uint8_t* a, size_t n, bool start, bool last) {
    Slot& s = slotOf(seq);
    memcpy(s.data, a, n); s.n = n; s.seq = seq; s.have = true; s.start = start; s.last = last;
  }
  void onParity(const uint8_t* b, double rssi, double now) {
    (void)rssi;
    if (!locked_ || !rxOver_) return;
    const int g0 = b[3], count = b[4];
    Par& p = par_[(g0 / kParityGroup) & 3];
    p.have = true; p.g0 = g0; p.count = count; p.last = b[5] != 0; memcpy(p.x, b + 6, kMaxAudio);
    parityHeard_ = true; lastRx_ = now;
    tryGroup(g0);
    drain(now);
  }
  // se del gruppo manca UN solo pacchetto e la parita' c'e', lo si rifa': XOR della parita' e degli altri
  void tryGroup(int g0) {
    const Par& p = par_[(g0 / kParityGroup) & 3];
    if (!p.have || p.g0 != g0) return;
    int miss = -1, nm = 0;
    for (int k = 0; k < p.count; k++) if (!slotHas(g0 + k)) { miss = g0 + k; nm++; }
    if (nm != 1 || miss < relNext_) return;
    uint8_t x[kMaxAudio]; memcpy(x, p.x, kMaxAudio);
    for (int k = 0; k < p.count; k++) {
      if (g0 + k == miss) continue;
      const Slot& o = slotOf(g0 + k);
      if (o.n != static_cast<size_t>(kMaxAudio) && o.n != 0) return;
      if (o.n == 0) continue;                                              // un START senza audio vale zero nello XOR
      for (int i = 0; i < kMaxAudio; i++) x[i] = static_cast<uint8_t>(x[i] ^ o.data[i]);
    }
    bool allZero = true; for (int i = 0; i < kMaxAudio; i++) if (x[i]) { allZero = false; break; }
    putSlot(miss, x, allZero ? 0 : kMaxAudio, false, p.last && miss == g0 + p.count - 1);       // tutto zero: era il START senza audio (nominativo non recuperabile, ma il posto e' a posto)
    seen_[miss] = true; if (miss > maxSeq_) maxSeq_ = miss; if (miss < 64) recMask_ |= (1ULL << miss);
    heardN_++; rxN_++; recoveredN_++; overRecN_++;
  }
  void emit(const Slot& s) {
    if (s.n == 0) return;                                                  // il START dedicato (senza audio): porta il nominativo, non c'e' niente da riprodurre
    RxAudio& a = q_[(qh_ + qn_) % kQ];
    memcpy(a.data, s.data, s.n); a.n = s.n; a.first = !emitted_; a.last = s.last; a.lostBefore = emitted_ ? lostRun_ : 0; qn_++;
    emitted_ = true; lostRun_ = 0; lastSeq_ = s.seq;
  }
  // si rinuncia al pacchetto mancante r? con la parita' del suo gruppo che non lo ha rifatto si e' perso; senza parita' si aspetta quella (esce dopo il quarto del gruppo)
  bool giveUp(int r, double now, bool force) {
    if (force) return true;
    const int g0 = r & ~3;
    const Par& p = par_[(g0 / kParityGroup) & 3];
    if (p.have && p.g0 == g0) return true;
    if (!parityHeard_ && maxSeq_ >= joinSeq_ + kParityGroup) return true;   // questo over non ha parita' (voce dal ponte, firmware senza): niente attese
    if (maxSeq_ >= g0 + kParityGroup) return true;                         // la parita' doveva essere gia' arrivata
    return now - lastRx_ > 0.5;                                            // il turno e' fermo: la parita' non arrivera'
  }
  void drain(double now, bool force = false) {
    while (rxOver_ && relNext_ >= 0 && qn_ < kQ) {
      if (slotHas(relNext_)) {
        const Slot s = slotOf(relNext_);
        emit(s); relNext_++;
        if (s.last) { endRxOver(); return; }
        continue;
      }
      if (relNext_ > maxSeq_) break;                                       // niente sentito dopo: non e' ancora un buco
      if (!giveUp(relNext_, now, force)) break;
      lostRun_++; relNext_++;
    }
  }
  void endRxOver() {
    rxOver_ = false;
    if (locked_) { lostN_ = maxSeq_ + 1 - heardN_; if (lostN_ < 0) lostN_ = 0; lostTot_ += static_cast<uint32_t>(lostN_); }
    const int tot = heardN_ + lostN_;
    lastLoss_ = tot > 0 ? (100 * lostN_ + tot / 2) / tot : 0;
    lastHeard_ = heardN_ > 255 ? 255 : heardN_;
  }

  bool search_ = true, utcValid_ = false, rxTimeValid_ = false; uint16_t clkSigma_ = 50; uint8_t clkHops_ = 0; TimeRef rxTime_;
  double lastCqTx_ = -1, lastCqRx_ = -1;
  double utcOff_ = 0, nextAnn_ = 0, holdUntil_ = 0; long lastCycle_ = -1; uint32_t annN_ = 0;
  Found found_[kMaxFound];
  char me_[9] = "", peer_[9] = "";
  uint8_t pos_[7] = {0}, peerPos_[7] = {0};
  bool radioOnly_ = false;
  uint32_t startBadN_ = 0, rejectedN_ = 0;
  int badWhy_ = 0; uint8_t badHdr_[22] = {0};
  State st_ = State::Listening;
  double t0_ = 0, nextTx_ = 0, tEnd_ = 0, tConn_ = 0, lastRx_ = 0, level_ = -140, rssiHeard_ = 0, snrHeard_ = 0, rxRssi_ = 0, rxSnr_ = 0, overRssi_ = 0, overSnr_ = 0;
  int calls_ = 0, mode_ = 0, proposal_ = 0, confirmLeft_ = 0, exitLeft_ = 0, lastLoss_ = -1, peerLoss_ = 0, lastHeard_ = 0, heardN_ = 0, lostN_ = 0, overN_ = 0;
  uint8_t txSeq_ = 0, expect_ = 0;
  double lastTxAt_ = -1e9;
  bool locked_ = false, limitHit_ = false, seen_[256] = {};
  int maxSeq_ = -1, lastSeq_ = -1;
  Slot slots_[kSlots];
  Par par_[4];
  int relNext_ = -1, joinSeq_ = 0, lostRun_ = 0, overRecN_ = 0;
  bool emitted_ = false, parityHeard_ = false, parityOn_ = true, pReady_ = false, pLast_ = false;
  int pCount_ = 0; uint8_t pSeq_ = 0, pAcc_[kMaxAudio] = {0};
  uint32_t recoveredN_ = 0;
  uint64_t recMask_ = 0;
  uint32_t rxN_ = 0, dupN_ = 0, lostTot_ = 0, relayedN_ = 0;
  bool havePeer_ = false, peerLeft_ = false, havePeerReport_ = false, txOver_ = false, rxOver_ = false;
  RxAudio q_[kQ];
  int qh_ = 0, qn_ = 0;
};

}  // namespace vd
}  // namespace v3
