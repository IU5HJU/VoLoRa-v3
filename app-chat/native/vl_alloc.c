// La libreria delle schede (esp32_codec2) chiede all'applicazione le funzioni di allocazione (come tools/codec_compare.c della v2).
#include <stdlib.h>
void* codec2_malloc(size_t n) { return malloc(n); }
void* codec2_calloc(size_t n, size_t m) { return calloc(n, m); }
void codec2_free(void* p) { free(p); }
