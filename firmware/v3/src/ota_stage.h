// L'appoggio del firmware ricevuto (docs/ota-nodo-v3.md): la busta (ota_image.h) arriva a pezzi da 256 byte, in qualunque ordine e anche a riprese (Wi-Fi, Bluetooth, radio), e si scrive
// sul file riservato della SD (/ota/staging.bin, sd_layout.h) o in un'altra memoria (Storage). Una mappa dei pezzi ricevuti permette di riprendere dopo un'interruzione o un riavvio
// (saveMeta/loadMeta: si tiene in /ota/stato). Si rifiuta SUBITO, al primo pezzo, un firmware che il nodo non accetterebbe comunque (altra scheda, altro ruolo, non firmato, non piu' nuovo):
// via radio sarebbero ore di trasmissione sprecate. Quando la mappa e' piena `finish` verifica tutto (CRC, SHA-256, firma) e solo allora l'appoggio vale come «immagine pronta»:
// e' lo stato che alimenta il comando Sysop 8 AGGIORNA (node_sysop.h: stagedValid, stagedVersion). Solo logica, provata in tests/test_ota.cpp. STUDIO: mai usata su una scheda.
#pragma once
#include <cstdint>
#include <cstring>

#include "ota_image.h"

namespace v3 {
namespace ota {

constexpr uint32_t kGranule = 256;                                                  // il pezzo: ogni scrittura e ogni richiesta di ripresa e' di 256 byte (l'ultimo puo' essere piu' corto)
constexpr uint32_t kMaxGranules = (static_cast<uint32_t>(kHeaderBytes) + kMaxPayload + kGranule - 1) / kGranule;
constexpr size_t kMetaMax = 16 + (kMaxGranules + 7) / 8 + 4;

// La memoria dell'appoggio: la SD, una partizione, la RAM (prove).
class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool write(uint64_t off, const uint8_t* d, size_t n) = 0;
  virtual size_t read(uint64_t off, uint8_t* buf, size_t n) = 0;
  virtual uint64_t capacity() const = 0;
  virtual bool flush() { return true; }
};
class StorageSource : public Source {                                               // un Storage visto come Source
 public:
  explicit StorageSource(Storage& s) : s_(s) {}
  size_t read(uint64_t off, uint8_t* buf, size_t n) override { return s_.read(off, buf, n); }
 private:
  Storage& s_;
};

enum class Put : uint8_t { Ok = 0, Complete, NeedHeader, BadOffset, BadSize, Rejected, StorageError };

class Stage {
 public:
  Stage(Storage& st, const Policy& pol) : st_(st), pol_(pol) { reset(); }
  void reset() { haveHeader_ = false; total_ = 0; granules_ = 0; received_ = 0; std::memset(map_, 0, sizeof map_); valid_ = false; why_ = Verdict::Ok; h_ = Header(); }
  void setPolicy(const Policy& p) { pol_ = p; }                                      // per esempio dopo un riavvio con un'altra versione in funzione

  // Un pezzo: `off` multiplo di 256; `n` = 256, o il resto se e' l'ultimo. Il primo pezzo (off 0) porta l'intestazione.
  Put put(uint64_t off, const uint8_t* d, size_t n) {
    if (off % kGranule != 0 || n == 0 || n > kGranule) return Put::BadSize;
    if (!haveHeader_) {
      if (off != 0) return Put::NeedHeader;                                           // senza intestazione non si sa quanto e' lunga la busta: il primo pezzo e' lo 0
      Header h; Verdict v = parseHeader(d, n, &h);
      if (v == Verdict::Ok) v = checkHeader(h, pol_);
      if (v != Verdict::Ok) { why_ = v; return Put::Rejected; }
      const uint64_t total = kHeaderBytes + static_cast<uint64_t>(h.length);
      if (total > st_.capacity()) { why_ = Verdict::TooBig; return Put::Rejected; }
      h_ = h; total_ = total; granules_ = static_cast<uint32_t>((total + kGranule - 1) / kGranule); haveHeader_ = true; valid_ = false; received_ = 0; std::memset(map_, 0, sizeof map_);
    }
    if (off >= total_) return Put::BadOffset;
    const uint64_t left = total_ - off;
    if (n != (left < kGranule ? left : kGranule)) return Put::BadSize;                // tutti da 256, tranne l'ultimo che e' il resto
    const uint32_t g = static_cast<uint32_t>(off / kGranule);
    if (!has(g)) {
      if (!st_.write(off, d, n)) return Put::StorageError;
      map_[g >> 3] = static_cast<uint8_t>(map_[g >> 3] | (1u << (g & 7))); received_++; valid_ = false;
    }
    return received_ == granules_ ? Put::Complete : Put::Ok;
  }

  bool haveHeader() const { return haveHeader_; }
  const Header& header() const { return h_; }
  Verdict rejectedWhy() const { return why_; }                                        // perche' il primo pezzo e' stato rifiutato
  uint64_t total() const { return total_; }
  uint32_t granules() const { return granules_; }
  uint32_t received() const { return received_; }
  bool complete() const { return haveHeader_ && received_ == granules_; }
  bool has(uint32_t g) const { return g < granules_ && (map_[g >> 3] >> (g & 7) & 1); }
  // il primo pezzo che manca da `from` in poi, per chiedere la ripresa; -1 se non ne mancano
  int32_t nextMissing(uint32_t from = 0) const {
    if (!haveHeader_) return from == 0 ? 0 : -1;
    for (uint32_t g = from; g < granules_; g++) if (!has(g)) return static_cast<int32_t>(g);
    return -1;
  }

  // Quando non manca niente: verifica completa (CRC, SHA-256, firma) leggendo dall'appoggio. Se va bene l'immagine e' pronta (stagedValid).
  Verdict finish() {
    valid_ = false;
    if (!complete()) return Verdict::TooShort;
    if (!st_.flush()) return Verdict::TooShort;
    StorageSource src(st_);
    Header h; const Verdict v = verify(src, pol_, &h);
    if (v == Verdict::Ok) { valid_ = true; h_ = h; }
    why_ = v;
    return v;
  }
  bool stagedValid() const { return valid_; }
  uint16_t stagedVersion() const { return valid_ ? h_.version : 0; }
  void invalidate() { valid_ = false; }                                               // dopo l'attivazione (o un errore) l'appoggio non vale piu'

  // La mappa dei pezzi, da salvare su /ota/stato dopo qualche pezzo e al momento giusto: dopo un riavvio la ricezione riprende da dove era.
  size_t saveMeta(uint8_t* out, size_t cap) const {
    if (!haveHeader_) return 0;
    const size_t mb = (granules_ + 7) / 8, need = 14 + mb + 4;
    if (cap < need) return 0;
    out[0] = 'O'; out[1] = 'S'; out[2] = 1; out[3] = valid_ ? 1 : 0; put16(out + 4, h_.version); put32(out + 6, static_cast<uint32_t>(total_)); put32(out + 10, received_);
    std::memcpy(out + 14, map_, mb);
    put32(out + 14 + mb, crc32Update(0, out, 14 + mb));
    return need;
  }
  // Riprende: controlla la mappa (CRC), e che l'intestazione che sta davvero nell'appoggio sia quella della mappa e sia ancora accettabile con la policy di adesso.
  bool loadMeta(const uint8_t* d, size_t n) {
    reset();
    if (n < 18 || d[0] != 'O' || d[1] != 'S' || d[2] != 1) return false;
    const uint64_t total = get32(d + 6);
    if (total <= kHeaderBytes || total > st_.capacity()) return false;
    const uint32_t gr = static_cast<uint32_t>((total + kGranule - 1) / kGranule);
    const size_t mb = (gr + 7) / 8;
    if (gr > kMaxGranules || n != 14 + mb + 4 || crc32Update(0, d, 14 + mb) != get32(d + 14 + mb)) return false;
    uint8_t hb[kHeaderBytes];
    if (st_.read(0, hb, kHeaderBytes) != kHeaderBytes) return false;
    Header h;
    if (parseHeader(hb, kHeaderBytes, &h) != Verdict::Ok || checkHeader(h, pol_) != Verdict::Ok || h.version != get16(d + 4) || kHeaderBytes + static_cast<uint64_t>(h.length) != total) return false;
    if (!(d[14] & 1)) return false;                                                    // il pezzo 0 (l'intestazione) deve esserci
    std::memcpy(map_, d + 14, mb);
    uint32_t cnt = 0; for (uint32_t g = 0; g < gr; g++) if (map_[g >> 3] >> (g & 7) & 1) cnt++;
    if (cnt != get32(d + 10)) { std::memset(map_, 0, sizeof map_); return false; }
    h_ = h; total_ = total; granules_ = gr; received_ = cnt; haveHeader_ = true; valid_ = false;
    return true;
  }

 private:
  Storage& st_; Policy pol_;
  bool haveHeader_ = false, valid_ = false; uint64_t total_ = 0; uint32_t granules_ = 0, received_ = 0;
  uint8_t map_[(kMaxGranules + 7) / 8];
  Header h_; Verdict why_ = Verdict::Ok;
};

}  // namespace ota
}  // namespace v3
