// Ponte JNI: it.iu5hju.volora3chat.Codec2Jni (solo Android, compilato dalla CI con l'NDK).
#include <jni.h>
#include "vl_codec2.h"

JNIEXPORT jlong JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_create(JNIEnv* env, jclass cls) { (void) env; (void) cls; return (jlong) (intptr_t) vl_c2_new(); }
JNIEXPORT void JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_destroy(JNIEnv* env, jclass cls, jlong h) { (void) env; (void) cls; vl_c2_free((void*) (intptr_t) h); }
JNIEXPORT jint JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_samples(JNIEnv* env, jclass cls, jlong h) { (void) env; (void) cls; return vl_c2_samples((void*) (intptr_t) h); }
JNIEXPORT jint JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_bytes(JNIEnv* env, jclass cls, jlong h) { (void) env; (void) cls; return vl_c2_bytes((void*) (intptr_t) h); }

JNIEXPORT void JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_encode(JNIEnv* env, jclass cls, jlong h, jshortArray pcm, jint off, jbyteArray out, jint outOff) {
    (void) cls;
    jshort* p = (*env)->GetShortArrayElements(env, pcm, 0);
    jbyte* o = (*env)->GetByteArrayElements(env, out, 0);
    vl_c2_encode((void*) (intptr_t) h, (const short*) (p + off), (unsigned char*) (o + outOff));
    (*env)->ReleaseByteArrayElements(env, out, o, 0);
    (*env)->ReleaseShortArrayElements(env, pcm, p, JNI_ABORT);
}

JNIEXPORT void JNICALL Java_it_iu5hju_volora3chat_Codec2Jni_decode(JNIEnv* env, jclass cls, jlong h, jbyteArray in, jint off, jshortArray pcm, jint pcmOff) {
    (void) cls;
    jbyte* i = (*env)->GetByteArrayElements(env, in, 0);
    jshort* p = (*env)->GetShortArrayElements(env, pcm, 0);
    vl_c2_decode((void*) (intptr_t) h, (const unsigned char*) (i + off), (short*) (p + pcmOff));
    (*env)->ReleaseShortArrayElements(env, pcm, p, 0);
    (*env)->ReleaseByteArrayElements(env, in, i, JNI_ABORT);
}
