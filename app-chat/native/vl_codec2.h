// Codec2 modo 1200 per l'app VoLoRa Chat (passo 4): involucro C sottile sopra la STESSA libreria che gira sulle schede (esp32_codec2 1.0.7, GPL-3, tabelle gia' generate).
// 320 campioni a 8 kHz (40 ms) <-> 6 byte (48 bit) per quadro: 150 byte al secondo. Senza JNI cosi' si prova anche sul PC (tests/test_codec_native.py).
#ifndef VL_CODEC2_H
#define VL_CODEC2_H
#ifdef __cplusplus
extern "C" {
#endif
#define VL_C2_SAMPLES 320
#define VL_C2_BYTES 6
void* vl_c2_new(void);
void vl_c2_free(void* c);
void vl_c2_encode(void* c, const short* pcm320, unsigned char* out6);
void vl_c2_decode(void* c, const unsigned char* in6, short* pcm320);
int vl_c2_samples(void* c);
int vl_c2_bytes(void* c);
#ifdef __cplusplus
}
#endif
#endif
