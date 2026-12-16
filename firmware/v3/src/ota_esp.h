// L'aggiornamento OTA sulla scheda del nodo (docs/ota-nodo-v3.md): la colla fra la logica provata sul PC (ota_image.h, ota_stage.h, ota_boot.h) e l'ESP32: la SD come appoggio, le partizioni
// ota_0/ota_1 con esp_ota_*, il registro d'avvio in NVS, la chiave del sysop. Solo per main_nodo.cpp (usa Arduino, SD, ESP-IDF). STUDIO: compilato dalla CI, MAI eseguito su una scheda.
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

#include "ota_boot.h"
#include "ota_stage.h"
#include "sd_layout.h"

#ifndef VL3_FW_BUILD
#define VL3_FW_BUILD 0                                   // il numero progressivo della compilazione in CI (-DVL3_FW_BUILD=GITHUB_RUN_NUMBER); 0 = compilazione a mano
#endif

namespace v3 {
namespace otaesp {

constexpr uint16_t kFwBuild = static_cast<uint16_t>(VL3_FW_BUILD);

// L'appoggio sulla SD: il file riservato /ota/staging.bin (sd_layout.h), aperto in lettura e scrittura a posizione libera.
class SdStorage : public ota::Storage {
 public:
  bool open() { if (f_) return true; f_ = SD.open(sdl::kOtaFile, "r+"); return static_cast<bool>(f_); }
  void close() { if (f_) f_.close(); }
  bool write(uint64_t off, const uint8_t* d, size_t n) override { if (!open() || !f_.seek(static_cast<uint32_t>(off))) return false; return f_.write(d, n) == n; }
  size_t read(uint64_t off, uint8_t* buf, size_t n) override { if (!open() || !f_.seek(static_cast<uint32_t>(off))) return 0; return f_.read(buf, n); }
  uint64_t capacity() const override { return sdl::kOtaReserveBytes; }
  bool flush() override { if (!f_) return false; f_.flush(); return true; }
 private:
  File f_;
};

// La partizione di destinazione: la prossima partizione OTA (mai quella in funzione).
class EspPartition : public ota::PartitionOps {
 public:
  bool begin(uint32_t size) override {
    next_ = esp_ota_get_next_update_partition(nullptr);
    if (!next_ || size > next_->size) return false;
    if (esp_ota_begin(next_, size, &h_) != ESP_OK) { h_ = 0; return false; }
    open_ = true; written_ = 0;
    return true;
  }
  bool write(const uint8_t* d, size_t n) override { if (!open_ || esp_ota_write(h_, d, n) != ESP_OK) return false; written_ += static_cast<uint32_t>(n); return true; }
  bool end() override { if (!open_) return false; open_ = false; return esp_ota_end(h_) == ESP_OK; }
  size_t readBack(uint32_t off, uint8_t* buf, size_t n) override { if (!next_ || off + n > written_) return 0; return esp_partition_read(next_, off, buf, n) == ESP_OK ? n : 0; }
  bool setBoot() override { return next_ && esp_ota_set_boot_partition(next_) == ESP_OK; }
  bool bootPrevious() override {
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, static_cast<esp_partition_subtype_t>(ESP_PARTITION_SUBTYPE_APP_OTA_MIN + prevSlot_), nullptr);
    return p && esp_ota_set_boot_partition(p) == ESP_OK;
  }
  void abort() override { if (open_) { esp_ota_abort(h_); open_ = false; } }
  uint8_t newSlot() const override { return slotOf(next_); }
  uint8_t runningSlot() const override { return slotOf(esp_ota_get_running_partition()); }
  void setPrevSlot(uint8_t s) { prevSlot_ = s; }
 private:
  static uint8_t slotOf(const esp_partition_t* p) { return p && p->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_MIN ? static_cast<uint8_t>(p->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_MIN) : 0; }
  const esp_partition_t* next_ = nullptr; esp_ota_handle_t h_ = 0; bool open_ = false; uint32_t written_ = 0; uint8_t prevSlot_ = 0;
};

// Lo stato dell'OTA del nodo: registro d'avvio, appoggio, chiave, richieste dalla pagina.
struct Ota {
  Preferences* prefs = nullptr;
  ota::BootRecord rec;
  SdStorage store;
  EspPartition part;
  uint8_t key[16] = {0}; bool haveKey = false;
  ota::Stage* stage = nullptr;
  volatile bool verifyReq = false, verifying = false;
  bool applyReq = false, applying = false; uint32_t applyPct = 0; ota::Apply applyResult = ota::Apply::Ok; bool applyDone = false; ota::Verdict applyWhy = ota::Verdict::Ok;
  uint32_t sinceSave = 0;
  char msg[160] = "";                                                     // l'ultimo esito, in chiaro, per la pagina

  void loadKey() {
    haveKey = false;
    const String k = prefs->getString("skey", "");
    if (k.length() != 32) return;
    for (int i = 0; i < 16; i++) { char b[3] = {k[2 * i], k[2 * i + 1], 0}; key[i] = static_cast<uint8_t>(strtoul(b, nullptr, 16)); }
    haveKey = true;
  }
  ota::Policy policy() const {
    ota::Policy p; p.board = ota::kBoardT3V161; p.role = ota::kRoleNode; p.running = kFwBuild;
    p.key = nullptr; p.keyLen = 0; p.requireSigned = false;   // niente firma (decisione dell'autore, docs/ota-nodo-v3.md §9): la busta si controlla con CRC, SHA-256 e lo SHA-256 di build.json
    p.allowDowngrade = false; p.badVersion = rec.badVersion;
    return p;
  }
  void saveRecord() { uint8_t b[ota::kBootRecordBytes]; ota::packRecord(rec, b); prefs->putBytes("otaboot", b, sizeof b); }
  void saveMeta() { if (!stage) return; uint8_t m[ota::kMetaMax]; const size_t n = stage->saveMeta(m, sizeof m); if (n) prefs->putBytes("otameta", m, n); else prefs->remove("otameta"); }

  // All'inizio di OGNI avvio, appena le preferenze sono aperte: il firmware in prova conta i suoi avvii e, se non si e' mai confermato, si torna a quello di prima.
  void boot() {
    loadKey();
    uint8_t b[ota::kBootRecordBytes];
    if (prefs->getBytes("otaboot", b, sizeof b) == sizeof b && ota::unpackRecord(b, sizeof b, &rec)) {} else rec = ota::BootRecord();
    const ota::BootAction a = ota::onBoot(&rec);
    if (rec.state != ota::BootState::Normal) saveRecord();
    if (rec.state == ota::BootState::Pending) Serial.printf("[ota] firmware nuovo (versione %u) IN PROVA: avvio %u di %u, si conferma dopo %.0f s di funzionamento sano\n", rec.newVersion, rec.tries, ota::kMaxBootTries, ota::kConfirmAfterS);
    if (a == ota::BootAction::Rollback) {
      Serial.printf("[ota] il firmware nuovo (versione %u) non si e' mai confermato: torno alla versione di prima (%u)\n", rec.newVersion, rec.prevVersion);
      part.setPrevSlot(rec.prevSlot);
      if (ota::rollback(part)) { Serial.println("[ota] ritorno indietro impostato: riavvio"); delay(300); ESP.restart(); }
      else Serial.println("[ota] ERRORE: non riesco a impostare il ritorno indietro: resto su questo firmware");
    }
  }
  // Dopo ogni giro: il firmware nuovo si conferma quando sta bene (radio viva, abbastanza tempo).
  void confirmIfHealthy(bool radioOk) {
    if (rec.state != ota::BootState::Pending) return;
    ota::Health h; h.uptimeS = millis() / 1000.0; h.radioOk = radioOk; h.loopAlive = true;
    if (ota::healthy(h) && ota::confirm(&rec)) { saveRecord(); Serial.printf("[ota] firmware %u confermato: la versione di prima (%u) si puo' considerare superata\n", rec.newVersion, rec.prevVersion); }
  }
  // L'appoggio (si crea al primo uso, con la policy di adesso); riprende da dove era dopo un riavvio.
  ota::Stage& st() {
    if (!stage) {
      stage = new ota::Stage(store, policy());
      uint8_t m[ota::kMetaMax]; const size_t n = prefs->getBytes("otameta", m, sizeof m);
      if (n && stage->loadMeta(m, n)) Serial.printf("[ota] appoggio ripreso: %u pezzi su %u\n", stage->received(), stage->granules());
    }
    stage->setPolicy(policy());
    return *stage;
  }
  bool areaReady(bool sdOk, uint64_t otaBytes) const { return sdOk && otaBytes >= sdl::kOtaReserveBytes; }
};

}  // namespace otaesp
}  // namespace v3
