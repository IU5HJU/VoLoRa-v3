// Suono dei tasti nel modo Dati (05/12/2026): nel modo Dati la voce V2 e l'audio della v2 non ci sono e i tasti non davano nessun segnale. Qui un uscita I2S SOLO in trasmissione, piccola (due buffer da 128
// campioni, uno stack da 3 KB, niente microfono, niente Codec2), con lo stesso amplificatore MAX98357A della voce. Un tono per volta, suonato da un task a parte (il ciclo principale non aspetta).
// Solo ESP32 (Arduino) nei firmware con la voce. STUDIO: compilato dalla CI, non provato su una scheda.
#pragma once
#if defined(VL3_VOICE_V2)
#include <Arduino.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cmath>

#if defined(BOARD_HELTEC_V3)
#include "board_pins_heltec_v3.h"
namespace kbpins = pins_heltec_v3;
#elif defined(BOARD_TBEAM_V12)
#include "board_pins_tbeam_v12.h"
namespace kbpins = pins_tbeam_v12;
#else
#include "board_pins_t3_v161.h"
namespace kbpins = pins_t3_v161;
#endif

namespace v3 {

class KeyBeeper {
 public:
  bool ok() const { return ok_; }
  // volume 0-10 (0 = muto)
  bool begin(int volume) {
    if (ok_) return true;
    setVolume(volume);
    pinMode(kbpins::kAmpShutdown, OUTPUT);
    digitalWrite(kbpins::kAmpShutdown, LOW);
    i2s_config_t cfg = {};
    cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate = kRate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = 2;
    cfg.dma_buf_len = kBlock;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;
    if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) return false;
    i2s_pin_config_t pin = {};
    pin.mck_io_num = I2S_PIN_NO_CHANGE;
    pin.bck_io_num = kbpins::kI2sBclk;
    pin.ws_io_num = kbpins::kI2sWs;
    pin.data_out_num = kbpins::kAmpData;
    pin.data_in_num = I2S_PIN_NO_CHANGE;
    if (i2s_set_pin(I2S_NUM_0, &pin) != ESP_OK) { i2s_driver_uninstall(I2S_NUM_0); return false; }
    if (xTaskCreate(&KeyBeeper::taskEntry, "keybeep", 3072, this, 1, &task_) != pdPASS) { i2s_driver_uninstall(I2S_NUM_0); return false; }
    ok_ = true;
    return true;
  }
  void setVolume(int v) { vol_ = v < 0 ? 0 : v > 10 ? 10 : v; }
  int volume() const { return vol_; }
  // non bloccante: se un tono e' gia' in corso, questo si scarta
  void beep(float hz, uint32_t ms) {
    if (!ok_ || vol_ == 0 || busy_) return;
    hz_ = hz; ms_ = ms; busy_ = true;
    xTaskNotifyGive(task_);
  }

 private:
  static constexpr int kRate = 16000, kBlock = 128;
  static void taskEntry(void* self) { static_cast<KeyBeeper*>(self)->run(); }
  void run() {
    int16_t buf[kBlock * 2];
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      digitalWrite(kbpins::kAmpShutdown, HIGH);                          // l'amplificatore si accende solo per il tono
      const float amp = 350.0f * static_cast<float>(vol_);               // al massimo circa l'11 % del fondo scala: un segnale di tasto, non un allarme
      const uint32_t total = ms_ * kRate / 1000;
      float ph = 0;
      const float step = 2.0f * 3.14159265f * hz_ / kRate;
      for (uint32_t done = 0; done < total; done += kBlock) {
        for (int i = 0; i < kBlock; i++) {
          const uint32_t k = done + static_cast<uint32_t>(i);
          const float env = k < 64 ? static_cast<float>(k) / 64.0f : (total - k < 64 ? static_cast<float>(total - k) / 64.0f : 1.0f);   // attacco e rilascio brevi: niente scatti
          const int16_t v = k < total ? static_cast<int16_t>(sinf(ph) * amp * env) : 0;
          ph += step;
          buf[2 * i] = v; buf[2 * i + 1] = v;
        }
        size_t w = 0;
        i2s_write(I2S_NUM_0, buf, sizeof(buf), &w, portMAX_DELAY);
      }
      memset(buf, 0, sizeof(buf));
      size_t w = 0;
      i2s_write(I2S_NUM_0, buf, sizeof(buf), &w, portMAX_DELAY);           // un blocco di silenzio per svuotare il DMA
      vTaskDelay(pdMS_TO_TICKS(60));
      digitalWrite(kbpins::kAmpShutdown, LOW);
      busy_ = false;
    }
  }
  bool ok_ = false;
  volatile bool busy_ = false;
  volatile float hz_ = 700;
  volatile uint32_t ms_ = 30;
  int vol_ = 7;
  TaskHandle_t task_ = nullptr;
};

}  // namespace v3
#endif
