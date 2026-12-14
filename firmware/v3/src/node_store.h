// Archivio logico del NODO e aiuto al CQ (06/12/2026, Road10 e Road12 della roadmap del nodo, docs/roadmap-nodo-v3.md). Logica pura, senza SD ne' radio: il guscio del nodo (che non c'e' ancora) le passa gli eventi
// e le chiede che cosa fare. STUDIO: provata sul PC (tests/test_node_store.cpp), mai su una scheda.
//
//   Store    gli oggetti che il nodo ha ricevuto con un destinatario finale (opzione 10 dell'OFFER, invio «via nodo» dall'app):
//            - destinatario NOMINATO: si ritenta a scalare (subito, 6 volte ogni 10 minuti, poi 20, 40, 80, 160, 320, 640 minuti, poi una volta ogni 24 ore) fino alla scadenza di 7 giorni;
//              un tentativo subito sugli eventi (torna Internet; il destinatario si fa sentire, o lo segnala un altro nodo; il destinatario chiede al nodo), con limite; a consegna avvenuta si avvisa
//              il mittente («consegnato a ...») appena il nodo lo risente; alla scadenza avviso di scadenza.
//            - destinatario CQ: UNA sola trasmissione a chi e' in ascolto, entro 5 minuti dall'arrivo (se il nodo e' occupato oltre non si fa), poi l'oggetto si cancella: il CQ non si ripete in differita.
//   CqAlly   il nodo come ALLEATO in un CQ (decisioni del 06/12/2026): ripete nel suo turno i pezzi che ha e che mancano ai partecipanti che ancora non li hanno (quelli che li lasciavano mancare anche dopo
//            la finestra del mittente, o che non sentono il mittente), tace appena tutti i partecipanti hanno tutto o sono usciti (3 finestre senza risposta); non conserva nulla.
#pragma once
#include <bitset>
#include <cstdint>
#include <cstring>

#include "data_request.h"

namespace v3 {
namespace nodestore {

constexpr double kExpiryS = 7.0 * 86400.0;      // scadenza degli oggetti sulla SD
constexpr double kFirstGapS = 600.0;            // 10 minuti
constexpr int kFirstSeries = 6;                 // sei tentativi a distanza di 10 minuti
constexpr double kMaxGapS = 86400.0;            // poi al massimo uno al giorno
constexpr double kNetBackMinS = 60.0;           // il ritorno di Internet fa ritentare se l'ultimo tentativo e' piu' vecchio di un minuto
constexpr double kCqStartMaxS = 300.0;          // un CQ si trasmette entro 5 minuti dall'arrivo, altrimenti si lascia perdere (valore di partenza)

// Intervallo dopo il tentativo numero `k` (k = 0 e' il primo, fatto subito): 5 intervalli da 10 minuti, poi raddoppiati fino a un giorno (stessa regola di tools/sim_percorso.py).
inline double gapAfter(int k) {
  if (k < kFirstSeries - 1) return kFirstGapS;
  double g = kFirstGapS;
  for (int i = 0; i < k - (kFirstSeries - 1) + 1; i++) { g *= 2.0; if (g >= kMaxGapS) return kMaxGapS; }
  return g;
}

enum class Ev : uint8_t { NetBack, HeardRecipient, RecipientAsks, HeardSender };
enum class St : uint8_t { Free, Stored, Forwarded, Delivered, CqPending };      // Forwarded: l'altro nodo ha l'oggetto, si aspetta l'avviso di consegna
struct Action {
  enum Type : uint8_t { None, TryForward, SendCq, ConfirmToSender, ExpiredToSender } type = None;
  int idx = -1;
};

struct Entry {
  St st = St::Free;
  bool cq = false;
  char from[13] = "";
  char fin[13] = "";
  uint16_t id = 0;
  uint32_t size = 0;
  double arrived = 0, nextAt = 0, lastAttempt = -1e18, curGap = kFirstGapS;
  int attempts = 0;
  bool senderHeard = false;
  uint8_t kind = 2;                     // 0 testo, 1 file, 2 immagine (serve alla richiesta in voce)
  bool radioOnly = false;               // l'invio via nodo e' stato fatto con NET spento: solo radio, mai Internet
  bool inbound = false;                 // arrivato da un altro nodo (rete o radio): si consegna solo qui, mai piu' inoltrato
  bool issued = false;                  // l'azione (avviso, CQ) e' stata consegnata al guscio: non si ripropone finche' non la richiama con reissue()
};

class Store {
 public:
  static constexpr int kN = 16;
  // Un oggetto ricevuto dal nodo, con il destinatario finale. Ritorna l'indice, -1 se l'indice e' pieno.
  int add(const char* from, const char* fin, uint32_t size, uint16_t id, double now, bool inbound = false) {
    for (int i = 0; i < kN; i++) if (e_[i].st == St::Free) {
      Entry& e = e_[i];
      e = Entry();
      std::snprintf(e.from, sizeof(e.from), "%.12s", from);
      std::snprintf(e.fin, sizeof(e.fin), "%.12s", fin);
      for (char* p = e.fin; *p; p++) if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 32);
      e.cq = std::strcmp(e.fin, "CQ") == 0;
      e.id = id; e.size = size; e.arrived = now; e.nextAt = now; e.inbound = inbound;
      e.st = e.cq ? St::CqPending : St::Stored;
      return i;
    }
    return -1;
  }
  void setBusy(bool b) { busy_ = b; }                   // il nodo ha un'altra sessione o la voce: un CQ non parte adesso

  // Prossima cosa da fare, una per chiamata (ritorna false se non c'e' niente). I tentativi si contano qui, quando l'azione viene consegnata.
  bool poll(double now, Action* a) {
    for (int i = 0; i < kN; i++) {
      Entry& e = e_[i];
      switch (e.st) {
        case St::Stored:
          if (now - e.arrived >= kExpiryS) { if (e.issued) break; e.issued = true; *a = Action{Action::ExpiredToSender, i}; return true; }
          if (now >= e.nextAt) {
            e.curGap = gapAfter(e.attempts);
            e.lastAttempt = now; e.nextAt = now + e.curGap; e.attempts++;
            *a = Action{Action::TryForward, i};
            return true;
          }
          break;
        case St::Forwarded:
          if (now - e.arrived >= kExpiryS) { if (e.issued) break; e.issued = true; *a = Action{Action::ExpiredToSender, i}; return true; }
          break;
        case St::Delivered:
          if (e.senderHeard && !e.issued) { e.issued = true; *a = Action{Action::ConfirmToSender, i}; return true; }
          if (now - e.arrived >= kExpiryS) { e.st = St::Free; }       // il mittente non si e' piu' fatto sentire: si lascia perdere
          break;
        case St::CqPending:
          if (now - e.arrived > kCqStartMaxS) { e.st = St::Free; break; }
          if (!busy_ && !e.issued) { e.issued = true; *a = Action{Action::SendCq, i}; return true; }
          break;
        default: break;
      }
    }
    return false;
  }
  // Esito di un tentativo di consegna a un nominativo.
  void attemptDone(int i, bool delivered) { if (valid(i) && e_[i].st == St::Stored && delivered) e_[i].st = St::Delivered; }
  // L'altro nodo ha preso l'oggetto: niente piu' tentativi, si aspetta l'avviso di consegna fino alla scadenza.
  void setRadioOnly(int i, bool r) { if (valid(i)) e_[i].radioOnly = r; }
  void setKind(int i, uint8_t k) { if (valid(i)) e_[i].kind = k; }
  void forwarded(int i) { if (valid(i) && e_[i].st == St::Stored) e_[i].st = St::Forwarded; }
  // Prossimo tentativo non prima di `t` (per esempio: la destinataria ha risposto NO, la si riavvisa fra 10 minuti).
  // Il CQ ridistribuito dal nodo ha lasciato qualcuno senza oggetto (14/12/2026): lo stesso oggetto diventa un invio a quella stazione, con i ritentativi a scalare di ogni consegna a un nominativo.
  bool retarget(int i, const char* fin, double now) {
    if (!valid(i)) return false;
    Entry& e = e_[i];
    std::snprintf(e.fin, sizeof(e.fin), "%.12s", fin);
    for (char* p = e.fin; *p; p++) if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 32);
    e.cq = false; e.st = St::Stored; e.attempts = 0; e.nextAt = now; e.lastAttempt = -1e18; e.curGap = kFirstGapS; e.arrived = now; e.issued = false; e.senderHeard = false;
    return true;
  }
  void deferTo(int i, double t) { if (valid(i) && e_[i].st == St::Stored) e_[i].nextAt = t; }
  // Arriva l'avviso «consegnato» dall'altro nodo: l'oggetto passa a consegnato, la conferma parte quando il mittente e' risentito.
  bool deliveredNotice(const char* from, const char* fin, double now) {
    (void)now;
    for (int i = 0; i < kN; i++) { Entry& e = e_[i]; if ((e.st == St::Forwarded || e.st == St::Stored) && !e.inbound && dr::sameCall(e.from, from) && dr::sameCall(e.fin, fin)) { e.st = St::Delivered; return true; } }
    return false;
  }
  // Il piu' vecchio che si puo' cancellare per fare posto: prima uno gia' consegnato, poi il piu' vecchio (decisione del 05/12/2026). -1 se vuoto.
  int evictCandidate() const {
    int best = -1;
    for (int pass = 0; pass < 2 && best < 0; pass++)
      for (int i = 0; i < kN; i++) if (e_[i].st != St::Free && (pass == 1 || e_[i].st == St::Delivered) && (best < 0 || e_[i].arrived < e_[best].arrived)) best = i;
    return best;
  }
  void drop(int i) { if (valid(i)) e_[i].st = St::Free; }
  // L'avviso o il CQ non e' partito (radio occupata): si riproponga alla prossima poll.
  void reissue(int i) { if (valid(i)) e_[i].issued = false; }
  // L'avviso di consegna o di scadenza e' partito: la voce si libera.
  void notified(int i) { if (valid(i) && (e_[i].st == St::Delivered || e_[i].st == St::Stored || e_[i].st == St::Forwarded)) e_[i].st = St::Free; }
  // Il CQ e' stato trasmesso (o e' fallito): una sola volta, poi si cancella.
  void cqDone(int i) { if (valid(i) && e_[i].cq) e_[i].st = St::Free; }
  // Un evento fa ritentare subito, entro i limiti. `call` e' il destinatario sentito o il mittente risentito.
  void event(Ev ev, const char* call, double now) {
    for (int i = 0; i < kN; i++) {
      Entry& e = e_[i];
      if (ev == Ev::HeardSender) { if (e.st == St::Delivered && dr::sameCall(e.from, call)) e.senderHeard = true; continue; }
      if (e.st != St::Stored) continue;
      const double since = now - e.lastAttempt;
      if (ev == Ev::NetBack) { if (since >= kNetBackMinS) e.nextAt = now; }
      else if (ev == Ev::RecipientAsks) { if (dr::sameCall(e.fin, call)) e.nextAt = now; }          // e' il destinatario che chiede: sempre
      else if (dr::sameCall(e.fin, call) && since >= (e.curGap / 2 > kFirstGapS ? e.curGap / 2 : kFirstGapS)) e.nextAt = now;
    }
  }
  const Entry& entry(int i) const { return e_[i]; }
  int count() const { int n = 0; for (int i = 0; i < kN; i++) if (e_[i].st != St::Free) n++; return n; }
  // Bytes ancora presi da questo mittente (per la quota dell'archivio e la cancellazione): somma degli oggetti non liberati.
  uint64_t bytesOf(const char* from) const { uint64_t n = 0; for (int i = 0; i < kN; i++) if (e_[i].st != St::Free && dr::sameCall(e_[i].from, from)) n += e_[i].size; return n; }

 private:
  bool valid(int i) const { return i >= 0 && i < kN; }
  Entry e_[kN];
  bool busy_ = false;
};

// Il nodo alleato in un CQ.
class CqAlly {
 public:
  static constexpr int kMaxP = 8;
  static constexpr int kMaxPieces = 4096;
  static constexpr int kSilentWindows = 3;
  using Bits = std::bitset<kMaxPieces>;
  void begin(uint16_t nPieces, int nParticipants) {
    n_ = nPieces > kMaxPieces ? kMaxPieces : nPieces; np_ = nParticipants > kMaxP ? kMaxP : nParticipants;
    have_.reset();
    for (int p = 0; p < kMaxP; p++) { lack_[p].reset(); persist_[p].reset(); reported_[p] = false; silent_[p] = 0; out_[p] = false; done_[p] = false; hidden_[p] = false; }
  }
  void nodeGot(uint16_t piece) { if (piece < n_) have_.set(piece); }
  void setHidden(int p, bool h) { if (p >= 0 && p < np_) hidden_[p] = h; }       // non sente il mittente: lo serve solo il nodo
  // STATUS del partecipante p con i pezzi che gli mancano.
  void report(int p, const Bits& missing) {
    if (p < 0 || p >= np_ || out_[p]) return;
    persist_[p] = reported_[p] ? (lack_[p] & missing) : Bits();       // manca anche dopo la finestra del mittente
    lack_[p] = missing; reported_[p] = true; silent_[p] = 0;
    done_[p] = missing.none();
  }
  void silent(int p) { if (p >= 0 && p < np_ && !out_[p] && !done_[p] && ++silent_[p] >= kSilentWindows) out_[p] = true; }
  bool active(int p) const { return p >= 0 && p < np_ && !out_[p] && !done_[p]; }
  bool out(int p) const { return p >= 0 && p < np_ && out_[p]; }
  bool finished() const { for (int p = 0; p < np_; p++) if (active(p)) return false; return true; }
  // I pezzi che il nodo ripete nel suo turno (al massimo `maxN`, in ordine): quelli che ha e che a un partecipante attivo mancano ancora dopo la finestra del mittente, o che mancano a chi non sente il mittente.
  int plan(uint16_t* outp, int maxN) const {
    if (finished()) return 0;
    int k = 0;
    for (int i = 0; i < n_ && k < maxN; i++) {
      if (!have_.test(i)) continue;
      bool need = false;
      for (int p = 0; p < np_ && !need; p++) if (active(p) && lack_[p].test(i) && (hidden_[p] || persist_[p].test(i))) need = true;
      if (need) outp[k++] = static_cast<uint16_t>(i);
    }
    return k;
  }

 private:
  int n_ = 0, np_ = 0;
  Bits have_, lack_[kMaxP], persist_[kMaxP];
  bool reported_[kMaxP] = {}, out_[kMaxP] = {}, done_[kMaxP] = {}, hidden_[kMaxP] = {};
  int silent_[kMaxP] = {};
};

}  // namespace nodestore
}  // namespace v3
