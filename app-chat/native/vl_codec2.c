#include <string.h>
#include "vl_codec2.h"
#include "codec2.h"

void* vl_c2_new(void) { return codec2_create(CODEC2_MODE_1200); }
void vl_c2_free(void* c) { if (c) codec2_destroy((struct CODEC2*) c); }
void vl_c2_encode(void* c, const short* pcm320, unsigned char* out6) { short tmp[VL_C2_SAMPLES]; memcpy(tmp, pcm320, sizeof(tmp)); codec2_encode((struct CODEC2*) c, out6, tmp); }
void vl_c2_decode(void* c, const unsigned char* in6, short* pcm320) { codec2_decode((struct CODEC2*) c, pcm320, in6); }
int vl_c2_samples(void* c) { return codec2_samples_per_frame((struct CODEC2*) c); }
int vl_c2_bytes(void* c) { return codec2_bytes_per_frame((struct CODEC2*) c); }
