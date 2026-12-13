// L'uscita dei comandi (05/12/2026): tutto quello che il firmware scrive sulla seriale passa da qui (main_mobile.cpp ridefinisce `Serial`), e quando un comando arriva dal Bluetooth (C_CMD) il testo
// scritto durante il comando si ferma anche in un buffer che l'app riceve (E_CMD). Cosi' l'app puo' fare tutto quello che si faceva da seriale, con le stesse risposte. Solo Arduino.
#pragma once
#include <Arduino.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

class CmdOut {
 public:
  static constexpr size_t kCap = 1400;
  explicit CmdOut(HardwareSerial& s) : s_(s) {}
  void begin(unsigned long baud) { s_.begin(baud); }
  int available() { return s_.available(); }
  int read() { return s_.read(); }
  void flush() { s_.flush(); }
  // un comando dal Bluetooth: da qui in poi il testo scritto si raccoglie
  // Il buffer (1,4 kB) si prende dallo heap SOLO per la durata di un comando dal Bluetooth e si rilascia con release(): tenerlo sempre costava 2,8 kB di RAM fissa con quello della risposta (07/12/2026), troppi per
  // la voce V2 sulla T3, che resta a pochi kB dalla fine della memoria (aborto «ALLOCAZIONE FALLITA» all'avvio della voce).
  void capture(bool on) {
    if (!on) { cap_ = false; return; }
    if (!buf_) buf_ = static_cast<char*>(malloc(kCap + 1));
    if (!buf_) { cap_ = false; return; }                                       // niente memoria: il comando gira lo stesso, ma la risposta non si raccoglie
    cap_ = true; n_ = 0; buf_[0] = 0; trunc_ = false;
  }
  void release() { cap_ = false; free(buf_); buf_ = nullptr; n_ = 0; }
  // Interrogazioni a intervalli (AVVISO ogni 3 s, VTROVATE ogni 5 s): la risposta va solo all'app, non alla seriale (14/12/2026: riempivano il registro di «AVVISO NESSUNO»). Vale solo mentre si raccoglie.
  void quiet(bool on) { quiet_ = on; }
  const char* captured() const { return buf_ ? buf_ : ""; }
  size_t capturedLen() const { return n_; }
  bool truncated() const { return trunc_; }
  size_t write(const uint8_t* b, size_t n) { if (!(quiet_ && cap_)) s_.write(b, n); append(reinterpret_cast<const char*>(b), n); return n; }
  size_t print(const char* t) { return write(reinterpret_cast<const uint8_t*>(t), strlen(t)); }
  size_t println(const char* t) { const size_t n = print(t); return n + print("\n"); }
  size_t println() { return print("\n"); }
  // le librerie incluse dopo la ridefinizione di `Serial` (per esempio XPowersLib) lo usano come la seriale vera: numeri, F("..."), basi: si inoltra alla seriale
  template <typename T> size_t print(const T& v) { return s_.print(v); }
  template <typename T> size_t print(const T& v, int base) { return s_.print(v, base); }
  template <typename T> size_t println(const T& v) { return s_.println(v); }
  template <typename T> size_t println(const T& v, int base) { return s_.println(v, base); }
  size_t write(uint8_t c) { return write(&c, 1); }
  size_t printf(const char* f, ...) __attribute__((format(printf, 2, 3))) {
    va_list a, b;
    va_start(a, f); va_copy(b, a);
    const int n = vsnprintf(nullptr, 0, f, a);
    va_end(a);
    if (n <= 0) { va_end(b); return 0; }
    char small[200];
    char* t = n < static_cast<int>(sizeof(small)) ? small : static_cast<char*>(malloc(static_cast<size_t>(n) + 1));
    if (!t) { va_end(b); return 0; }
    vsnprintf(t, static_cast<size_t>(n) + 1, f, b);
    va_end(b);
    const size_t w = write(reinterpret_cast<const uint8_t*>(t), static_cast<size_t>(n));
    if (t != small) free(t);
    return w;
  }
 private:
  void append(const char* t, size_t n) {
    if (!cap_ || !buf_) return;
    for (size_t i = 0; i < n; i++) { if (n_ + 1 < kCap) buf_[n_++] = t[i]; else trunc_ = true; }
    buf_[n_] = 0;
  }
  HardwareSerial& s_;
  bool cap_ = false, trunc_ = false, quiet_ = false;
  size_t n_ = 0;
  char* buf_ = nullptr;
};
inline CmdOut vl3Out(Serial);
