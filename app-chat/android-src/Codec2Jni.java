// Ponte verso la libreria nativa volora_codec2 (Codec2 modo 1200, gli stessi sorgenti delle schede). Vedi native/ e scripts/patch-android.py.
package it.iu5hju.volora3chat;

public class Codec2Jni {
    static { System.loadLibrary("volora_codec2"); }
    public static native long create();
    public static native void destroy(long h);
    public static native int samples(long h);
    public static native int bytes(long h);
    public static native void encode(long h, short[] pcm, int off, byte[] out, int outOff);
    public static native void decode(long h, byte[] in, int off, short[] pcm, int pcmOff);
}
