// Registrazione e riproduzione del vocale nel codice NATIVO (passo 4a, 22/12/2026): AudioRecord a 8 kHz mono, al massimo 30 s, normalizzato e codificato a fine registrazione con Codec2 1200
// (6 byte ogni 40 ms = 150 byte/s); la riproduzione decodifica e suona con AudioTrack. Niente WebView: funziona anche a schermo spento. Senza Internet.
// STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3chat;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.AudioTrack;
import android.media.MediaRecorder;
import android.os.Build;

public class VoceNativa {
    public static final int RATE = 8000, FR = 320, FRB = 6, MAX_S = 30;

    public interface Livello { void peak(double p); }
    public interface Fine { void fine(String esito); }
    public static class Risultato { public byte[] bits; public int frames; public int ms; }

    // ---- registrazione
    private static AudioRecord rec = null;
    private static Thread thRec = null;
    private static volatile boolean registrando = false;
    private static short[] pcm = null;
    private static volatile int n = 0;

    public static synchronized String inizia(final Livello lv) {
        if (registrando) return "gia' in registrazione";
        int min = AudioRecord.getMinBufferSize(RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        if (min <= 0) return "microfono non disponibile";
        int buf = Math.max(min, FR * 2 * 8);
        try {
            AudioRecord r = new AudioRecord(MediaRecorder.AudioSource.VOICE_RECOGNITION, RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, buf);
            if (r.getState() != AudioRecord.STATE_INITIALIZED) { r.release(); r = new AudioRecord(MediaRecorder.AudioSource.MIC, RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, buf); }
            if (r.getState() != AudioRecord.STATE_INITIALIZED) { r.release(); return "microfono non inizializzato"; }
            rec = r;
        } catch (SecurityException e) { return "permesso del microfono mancante"; }
        catch (RuntimeException e) { return "microfono: " + e; }
        pcm = new short[RATE * MAX_S]; n = 0; registrando = true;
        rec.startRecording();
        thRec = new Thread(new Runnable() { @Override public void run() {
            short[] b = new short[FR];
            long ultimo = 0;
            while (registrando && n < pcm.length) {
                int k = rec.read(b, 0, Math.min(b.length, pcm.length - n));
                if (k <= 0) break;
                System.arraycopy(b, 0, pcm, n, k); n += k;
                long now = System.currentTimeMillis();
                if (lv != null && now - ultimo > 80) { ultimo = now; int pk = 0; for (int i = 0; i < k; i++) pk = Math.max(pk, Math.abs((int) b[i])); lv.peak(pk / 32768.0); }
            }
            registrando = false;
        } }, "vocale-registra");
        thRec.start();
        return null;
    }

    public static boolean inRegistrazione() { return registrando; }
    public static int campioni() { return n; }

    // Ferma e codifica. annulla = scarta tutto. Restituisce null se annullato o vuoto.
    public static synchronized Risultato ferma(boolean annulla) {
        if (rec == null) return null;
        registrando = false;
        try { if (thRec != null) thRec.join(1500); } catch (InterruptedException e) { /* si va avanti */ }
        try { rec.stop(); } catch (RuntimeException e) { /* gia' fermo */ }
        rec.release(); rec = null;
        int tot = n; short[] p = pcm; pcm = null;
        if (annulla || p == null || tot < FR) return null;
        // normalizzazione: picco a circa il 70% del fondo scala (guadagno al massimo 8x): il parlato di un telefono tenuto in mano e' spesso basso
        int pk = 1; for (int i = 0; i < tot; i++) pk = Math.max(pk, Math.abs((int) p[i]));
        double g = Math.min(8.0, 0.7 * 32767.0 / pk);
        int frames = (tot + FR - 1) / FR;
        short[] x = new short[frames * FR];
        for (int i = 0; i < tot; i++) { double v = p[i] * g; x[i] = (short) Math.max(-32768, Math.min(32767, Math.round(v))); }
        long h = Codec2Jni.create();
        byte[] out = new byte[frames * FRB];
        try { for (int f = 0; f < frames; f++) Codec2Jni.encode(h, x, f * FR, out, f * FRB); } finally { Codec2Jni.destroy(h); }
        Risultato r = new Risultato(); r.bits = out; r.frames = frames; r.ms = frames * 40;
        return r;
    }

    // ---- riproduzione
    private static AudioTrack trk = null;
    private static Thread thPlay = null;
    private static volatile boolean suona = false;

    public static synchronized String riproduci(final byte[] bits, final Fine fine) {
        ferma2();
        if (bits == null || bits.length < FRB) return "vocale vuoto";
        final int frames = bits.length / FRB;
        int min = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT);
        try {
            AudioTrack t;
            if (Build.VERSION.SDK_INT >= 23) t = new AudioTrack.Builder()
                .setAudioAttributes(new android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_MEDIA).setContentType(android.media.AudioAttributes.CONTENT_TYPE_SPEECH).build())
                .setAudioFormat(new AudioFormat.Builder().setSampleRate(RATE).setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                .setBufferSizeInBytes(Math.max(min, FR * 2 * 4)).setTransferMode(AudioTrack.MODE_STREAM).build();
            else t = new AudioTrack(AudioManager.STREAM_MUSIC, RATE, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT, Math.max(min, FR * 2 * 4), AudioTrack.MODE_STREAM);
            trk = t;
        } catch (RuntimeException e) { return "altoparlante: " + e; }
        suona = true;
        final AudioTrack t = trk;
        thPlay = new Thread(new Runnable() { @Override public void run() {
            long h = Codec2Jni.create();
            String esito = "fine";
            try {
                t.play();
                short[] o = new short[FR];
                for (int f = 0; f < frames && suona; f++) { Codec2Jni.decode(h, bits, f * FRB, o, 0); t.write(o, 0, FR); }
                if (suona) { try { Thread.sleep(250); } catch (InterruptedException e) { /* uscita */ } }
            } catch (RuntimeException e) { esito = "errore: " + e; }
            finally { Codec2Jni.destroy(h); try { t.stop(); } catch (RuntimeException e) { /* gia' fermo */ } t.release(); suona = false; if (fine != null) fine.fine(esito); }
        } }, "vocale-riproduci");
        thPlay.start();
        return null;
    }

    private static void ferma2() { suona = false; Thread t = thPlay; if (t != null) { try { t.join(1500); } catch (InterruptedException e) { /* si va avanti */ } } }
    public static synchronized void fermaRiproduci() { ferma2(); }
}
