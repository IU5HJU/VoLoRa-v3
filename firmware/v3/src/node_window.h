// Finestra dati di un nodo, vista da una mobile (05/12/2026, Road9 della roadmap del nodo, docs/roadmap-nodo-v3.md): dal BEACON da 18 byte (mesh_group.h: winIn, winLen) la mobile sa quando il nodo ascolta i dati V3
// e non ritenta l'HELLO ogni 5 s. Decisioni dell'autore: finestra di 10 s ogni 60 s, annunciata nel beacon; se il beacon e' perso si fa il conto dall'ultimo, per al massimo tre cadenze; oltre si torna al
// comportamento di oggi (HELLO ogni 5 s). Logica pura, provata in tests/test_node_window.cpp. STUDIO: mai usata su una scheda.
#pragma once
#include <cmath>
#include <cstdint>

#include "mesh_group.h"

namespace v3 {
namespace nodewin {

constexpr double kCadenceS = 60.0;       // cadenza di partenza delle finestre
constexpr int kStaleCadences = 3;        // oltre tre cadenze senza un beacon l'annuncio non vale piu'
enum class State : uint8_t { Unknown, Waiting, Open };

class Tracker {
 public:
  // Un BEACON del nodo con l'annuncio, sentito a `now` (secondi): `airtimeS` e' la sua durata in aria (R10: 1,3 s), cosi' l'istante di partenza del conto e' quello vero.
  void note(double now, uint8_t winIn, uint8_t winLen, double airtimeS = 0.0, double cadenceS = kCadenceS) {
    heard_ = now; cadence_ = cadenceS > 1.0 ? cadenceS : kCadenceS; len_ = winLen; always_ = winIn == mesh::kWinAlwaysOpen;
    base_ = now - airtimeS + (always_ ? 0 : winIn);
    have_ = true;
  }
  void forget() { have_ = false; }
  bool known(double now) const { return have_ && now - heard_ <= kStaleCadences * cadence_; }
  State state(double now) const {
    if (!known(now)) return State::Unknown;
    if (always_) return State::Open;
    if (now < base_) return State::Waiting;
    const double phase = std::fmod(now - base_, cadence_);
    return phase < len_ ? State::Open : State::Waiting;
  }
  // secondi alla prossima apertura (0 se aperta adesso, -1 se non si sa)
  double secondsToOpen(double now) const {
    const State s = state(now);
    if (s == State::Unknown) return -1.0;
    if (s == State::Open) return 0.0;
    if (now < base_) return base_ - now;
    return cadence_ - std::fmod(now - base_, cadence_);
  }
  // secondi che restano alla finestra aperta (0 se chiusa, -1 se non si sa; molto grande se sempre aperta)
  double secondsOpenLeft(double now) const {
    const State s = state(now);
    if (s == State::Unknown) return -1.0;
    if (s != State::Open) return 0.0;
    if (always_) return 1e9;
    return len_ - std::fmod(now - base_, cadence_);
  }
  // Va bene mandare un HELLO adesso? Con l'annuncio valido solo a finestra aperta (e con almeno `needS` secondi per concludere l'incontro); senza, sempre (come oggi: ogni 5 s).
  bool mayCall(double now, double needS = 3.0) const {
    const State s = state(now);
    if (s == State::Unknown) return true;
    return s == State::Open && secondsOpenLeft(now) >= needS;
  }
  uint8_t windowLen() const { return len_; }
 private:
  bool have_ = false, always_ = false;
  double heard_ = 0, base_ = 0, cadence_ = kCadenceS;
  uint8_t len_ = 10;
};

// Lato NODO (14/12/2026): quando il nodo apre la finestra dati periodica (di base 10 s ogni 60 s). Logica pura: il guscio radio decide se puo' aprire (voce libera) e fa passare la radio ai dati.
class Scheduler {
 public:
  void configure(double everyS, double lenS) { every_ = everyS > 0 ? everyS : 0; len_ = lenS > 1 ? lenS : 1; next_ = -1; open_ = false; }
  bool enabled() const { return every_ > 0; }
  double everyS() const { return every_; }
  double lenS() const { return len_; }
  bool isOpen() const { return open_; }
  bool shouldOpen(double now) { if (!enabled() || open_) return false; if (next_ < 0) next_ = now + every_; return now >= next_; }      // la prima finestra una cadenza dopo l'avvio
  void open(double now) { open_ = true; openAt_ = now; next_ = now + every_; }          // la cadenza si conta dall'apertura vera (se la voce ha fatto aspettare, la finestra dopo e' piu' in la)
  double elapsed(double now) const { return open_ ? now - openAt_ : 0.0; }
  double left(double now) const { return open_ ? len_ - (now - openAt_) : 0.0; }
  bool shouldClose(double now) const { return open_ && now - openAt_ >= len_; }
  void close() { open_ = false; }
 private:
  double every_ = 0, len_ = 10, next_ = -1, openAt_ = 0; bool open_ = false;
};

}  // namespace nodewin
}  // namespace v3
