// L'applicazione dell'aggiornamento e il RITORNO INDIETRO (docs/ota-nodo-v3.md): dall'appoggio verificato (ota_stage.h) alla partizione ota_0/ota_1 libera, con la verifica prima, durante
// e dopo la scrittura, e un registro d'avvio che rimette il firmware di prima se il nuovo non si conferma. Il nodo e' in altura e nessuno ci mette le mani: un aggiornamento che non parte
// non deve lasciare la rete senza ripetitore. La scheda e' dietro l'interfaccia PartitionOps (in fondo c'e' dove va il codice con esp_ota_*); qui solo logica, provata in tests/test_ota.cpp
// con una partizione finta. Il ritorno indietro e' a SOFTWARE (registro in NVS + contatore dei tentativi) perche' il bootloader precompilato di Arduino-ESP32 non ha il rollback
// automatico: il vecchio programma resta intatto nell'altra partizione finche' il nuovo non e' confermato. STUDIO: mai usato su una scheda.
#pragma once
#include <cstdint>
#include <cstring>

#include "ota_image.h"

namespace v3 {
namespace ota {

// ---- il registro d'avvio (16 byte in NVS, con CRC)
enum class BootState : uint8_t { Normal = 0, Pending = 1, RolledBack = 2 };
constexpr uint8_t kMaxBootTries = 3;                   // avvii del firmware nuovo senza conferma, poi si torna indietro
constexpr double kConfirmAfterS = 180.0;               // il firmware nuovo si conferma dopo tanti secondi di funzionamento sano

struct BootRecord {
  BootState state = BootState::Normal; uint8_t tries = 0;
  uint16_t prevVersion = 0, newVersion = 0;            // quella di prima e quella appena installata
  uint16_t badVersion = 0;                             // una versione tornata indietro: non si reinstalla da sola (Policy::badVersion)
  uint8_t prevSlot = 0, newSlot = 0;
};
constexpr size_t kBootRecordBytes = 16;
inline void packRecord(const BootRecord& r, uint8_t out[kBootRecordBytes]) {
  out[0] = 'B'; out[1] = static_cast<uint8_t>(r.state); out[2] = r.tries; out[3] = r.prevSlot; put16(out + 4, r.prevVersion); put16(out + 6, r.newVersion); put16(out + 8, r.badVersion); out[10] = r.newSlot; out[11] = 0;
  put32(out + 12, crc32Update(0, out, 12));
}
inline bool unpackRecord(const uint8_t* d, size_t n, BootRecord* r) {
  if (n != kBootRecordBytes || d[0] != 'B' || get32(d + 12) != crc32Update(0, d, 12) || d[1] > 2) return false;
  r->state = static_cast<BootState>(d[1]); r->tries = d[2]; r->prevSlot = d[3]; r->prevVersion = get16(d + 4); r->newVersion = get16(d + 6); r->badVersion = get16(d + 8); r->newSlot = d[10];
  return true;
}

enum class BootAction : uint8_t { Run, Rollback };
// All'inizio di OGNI avvio, prima di tutto il resto. Un firmware nuovo non confermato conta i suoi avvii: al quarto si torna indietro. Ritorna cosa fare; il registro va risalvato.
inline BootAction onBoot(BootRecord* r) {
  if (r->state != BootState::Pending) return BootAction::Run;
  if (r->tries >= kMaxBootTries) { r->state = BootState::RolledBack; r->badVersion = r->newVersion; return BootAction::Rollback; }
  r->tries++;
  return BootAction::Run;
}
// Il firmware nuovo sta bene: radio viva, anello principale che gira, abbastanza tempo passato (un firmware che si pianta dopo un minuto non si conferma).
struct Health { double uptimeS = 0; bool radioOk = false, loopAlive = true; };
inline bool healthy(const Health& h) { return h.radioOk && h.loopAlive && h.uptimeS >= kConfirmAfterS; }
inline bool confirm(BootRecord* r) { if (r->state != BootState::Pending) return false; r->state = BootState::Normal; r->tries = 0; return true; }

// ---- la partizione di destinazione
class PartitionOps {
 public:
  virtual ~PartitionOps() = default;
  virtual bool begin(uint32_t size) = 0;                                          // sceglie la partizione OTA libera (non quella in funzione) e si prepara a scrivere `size` byte
  virtual bool write(const uint8_t* d, size_t n) = 0;
  virtual bool end() = 0;                                                         // chiude e fa il controllo dell'immagine del sistema (esp_ota_end)
  virtual size_t readBack(uint32_t off, uint8_t* buf, size_t n) = 0;              // rilegge quello che e' stato scritto
  virtual bool setBoot() = 0;                                                     // il prossimo avvio e' la partizione nuova
  virtual bool bootPrevious() = 0;                                                // il prossimo avvio e' la partizione di prima (ritorno indietro)
  virtual void abort() {}
  virtual uint8_t newSlot() const { return 0; }
  virtual uint8_t runningSlot() const { return 0; }
};

enum class Apply : uint8_t { Ok = 0, VerifyFailed, NoSlot, WriteFailed, EndFailed, ReadBackFailed, BootFailed };
inline const char* applyText(Apply a) {
  switch (a) {
    case Apply::Ok: return "installato: riavvio nel firmware nuovo";
    case Apply::VerifyFailed: return "l'immagine non e' valida";
    case Apply::NoSlot: return "nessuna partizione libera";
    case Apply::WriteFailed: return "scrittura non riuscita";
    case Apply::EndFailed: return "il controllo del sistema ha rifiutato l'immagine";
    case Apply::ReadBackFailed: return "la partizione riletta non coincide";
    case Apply::BootFailed: return "non riesco a impostare il prossimo avvio";
  }
  return "?";
}

// Il nodo non si aggiorna con una voce in corso, ne' mentre sta gia' aggiornando.
inline bool canApplyNow(bool voiceActive, bool applying) { return !voiceActive && !applying; }

// Copia l'immagine verificata nella partizione nuova, la rilegge, e solo alla fine imposta il prossimo avvio. In ogni errore il prossimo avvio resta quello di prima e il registro non cambia.
// `rec` diventa Pending (il firmware nuovo e' in prova, e' da confermare). Il chiamante poi salva il registro in NVS e riavvia.
inline Apply apply(Source& staged, PartitionOps& part, const Policy& pol, BootRecord* rec, Verdict* why = nullptr, void (*progress)(uint32_t done, uint32_t total) = nullptr) {
  Header h;
  const Verdict v = verify(staged, pol, &h);
  if (why) *why = v;
  if (v != Verdict::Ok) return Apply::VerifyFailed;
  if (!part.begin(h.length)) return Apply::NoSlot;
  uint8_t buf[512]; uint32_t done = 0;
  while (done < h.length) {
    const size_t want = h.length - done < sizeof buf ? h.length - done : sizeof buf;
    if (staged.read(kHeaderBytes + done, buf, want) != want || !part.write(buf, want)) { part.abort(); return Apply::WriteFailed; }
    done += static_cast<uint32_t>(want);
    if (progress) progress(done, h.length);
  }
  if (!part.end()) { part.abort(); return Apply::EndFailed; }
  uint32_t crc = 0; Sha256Stream sha; done = 0;
  while (done < h.length) {                                                       // rilettura dalla partizione: CRC e SHA-256 devono essere quelli dell'intestazione
    const size_t want = h.length - done < sizeof buf ? h.length - done : sizeof buf;
    if (part.readBack(done, buf, want) != want) { part.abort(); return Apply::ReadBackFailed; }
    crc = crc32Update(crc, buf, want); sha.update(buf, want); done += static_cast<uint32_t>(want);
  }
  uint8_t d[32]; sha.final(d);
  if (crc != h.crc || std::memcmp(d, h.sha, 32) != 0) { part.abort(); return Apply::ReadBackFailed; }
  if (!part.setBoot()) { part.abort(); return Apply::BootFailed; }
  rec->state = BootState::Pending; rec->tries = 0; rec->prevVersion = pol.running; rec->newVersion = h.version; rec->prevSlot = part.runningSlot(); rec->newSlot = part.newSlot();
  return Apply::Ok;
}

// Chiamata quando onBoot ha detto Rollback: imposta l'avvio sulla partizione di prima. Il chiamante salva il registro e riavvia.
inline bool rollback(PartitionOps& part) { return part.bootPrevious(); }

}  // namespace ota
}  // namespace v3
