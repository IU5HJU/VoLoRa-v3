// «Aggiorna l'app» (richiesta dell'autore, 21/12/2026: «mi sono stufato di scaricare, ricaricare, cancellare»): scarica l'ultimo APK di sviluppo dal rilascio fisso `chat-dev` e lo installa sopra questo
// con l'installatore di Android (PackageInstaller). Stessa chiave di firma: chat e impostazioni restano. E' un EXTRA che serve solo quando si preme il pulsante e richiede Internet in quel momento:
// l'app per lavorare non ne ha bisogno (regola «senza Internet» di CLAUDE.md). Il download sta qui, nel codice nativo, non nella pagina. STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3chat;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.os.Build;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

public class AggiornaApp {
    static final String URL_APK = "https://github.com/IU5HJU/VoLoRa-v3/releases/download/chat-dev/VoLoRa-Chat.apk";
    public static final String ACT_ESITO = "it.iu5hju.volora3chat.INSTALLA_ESITO";
    private static volatile boolean inCorso = false;

    public interface Esito { void fase(String fase, int percento, String messaggio); }

    public static void avvia(final Context ctx, final Esito e) {
        if (inCorso) { e.fase("errore", 0, "aggiornamento gia' in corso"); return; }
        inCorso = true;
        new Thread(new Runnable() {
            @Override public void run() {
                try { fai(ctx.getApplicationContext(), e); }
                catch (Exception x) { ChatBleService.log("aggiornamento: errore " + x); e.fase("errore", 0, "non riuscito: " + x.getClass().getSimpleName() + (x.getMessage() == null ? "" : " (" + x.getMessage() + ")")); }
                finally { inCorso = false; }
            }
        }, "aggiorna-app").start();
    }

    private static void fai(Context ctx, Esito e) throws Exception {
        if (Build.VERSION.SDK_INT >= 26 && !ctx.getPackageManager().canRequestPackageInstalls()) {
            // Senza questo permesso Android non installa: si apre la pagina giusta delle impostazioni invece di scaricare per niente
            ChatBleService.log("aggiornamento: manca il permesso di installare app da questa app");
            try { ctx.startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, android.net.Uri.parse("package:" + ctx.getPackageName())).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); } catch (RuntimeException x) { /* impostazioni non apribili */ }
            e.fase("errore", 0, "Android non ha ancora il permesso: consenti a VoLoRa Chat di installare app, poi torna qui e premi di nuovo «Aggiorna ora»");
            return;
        }
        e.fase("scarico", 0, "mi collego a Internet");
        File dir = new File(ctx.getCacheDir(), "aggiorna");
        dir.mkdirs();
        File f = new File(dir, "VoLoRa-Chat.apk");
        String u = URL_APK;
        HttpURLConnection c = null;
        boolean ok = false;
        for (int i = 0; i < 6 && !ok; i++) {                       // i rilasci di GitHub rimandano a un altro indirizzo
            c = (HttpURLConnection) new URL(u).openConnection();
            c.setInstanceFollowRedirects(false); c.setConnectTimeout(15000); c.setReadTimeout(30000); c.setUseCaches(false); c.setRequestProperty("Cache-Control", "no-cache");
            int code = c.getResponseCode();
            if (code >= 300 && code < 400) { u = new URL(new URL(u), c.getHeaderField("Location")).toString(); c.disconnect(); continue; }
            if (code != 200) throw new IOException("risposta " + code + " dal sito");
            ok = true;
        }
        if (!ok) throw new IOException("troppi rimandi");
        long tot = c.getContentLengthLong(), fatti = 0;
        int ultimo = -1;
        InputStream in = c.getInputStream();
        OutputStream out = new FileOutputStream(f);
        try {
            byte[] b = new byte[16384]; int n;
            while ((n = in.read(b)) > 0) {
                out.write(b, 0, n); fatti += n;
                int p = tot > 0 ? (int) (fatti * 100 / tot) : 0;
                if (p != ultimo) { ultimo = p; e.fase("scarico", p, (fatti / 1024) + " kB"); }
            }
        } finally { out.close(); in.close(); c.disconnect(); }
        if (fatti < 100000) throw new IOException("file troppo piccolo (" + fatti + " byte)");
        ChatBleService.log("aggiornamento: scaricati " + fatti + " byte");
        // Che versione e' il file scaricato? (21/12/2026: l'autore doveva premere due volte; si sospetta una copia vecchia in cache)
        PackageInfo nuovo = ctx.getPackageManager().getPackageArchiveInfo(f.getAbsolutePath(), 0);
        PackageInfo vecchio = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0);
        if (nuovo == null) throw new IOException("il file scaricato non e' un APK valido");
        long cn = Build.VERSION.SDK_INT >= 28 ? nuovo.getLongVersionCode() : nuovo.versionCode, cv = Build.VERSION.SDK_INT >= 28 ? vecchio.getLongVersionCode() : vecchio.versionCode;
        String conf = "scaricata la versione " + nuovo.versionName + ", installata la " + vecchio.versionName;
        ChatBleService.log("aggiornamento: " + conf + " (codici " + cn + " e " + cv + ")");
        if (cn <= cv) { e.fase("fatto", 100, "Nessun aggiornamento: " + conf + ". Se hai appena pubblicato, riprova fra qualche minuto"); return; }
        e.fase("installo", 100, conf + ": chiedo ad Android di installare");
        installa(ctx, f);
    }

    private static void installa(Context ctx, File f) throws IOException {
        PackageInstaller pi = ctx.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        // Sessioni di installazione rimaste appese da un tentativo precedente (la conferma non data o mai comparsa): si annullano prima di cominciare
        for (PackageInstaller.SessionInfo si : pi.getMySessions()) { try { pi.abandonSession(si.getSessionId()); ChatBleService.log("annullata una sessione di installazione rimasta appesa (" + si.getSessionId() + ")"); } catch (RuntimeException x) { /* gia' chiusa */ } }
        int id = pi.createSession(p);
        PackageInstaller.Session s = pi.openSession(id);
        try {
            OutputStream out = s.openWrite("VoLoRa-Chat.apk", 0, f.length());
            InputStream in = new FileInputStream(f);
            try {
                byte[] b = new byte[65536]; int n;
                while ((n = in.read(b)) > 0) out.write(b, 0, n);
                s.fsync(out);
            } finally { in.close(); out.close(); }
            Intent i = new Intent(ACT_ESITO).setPackage(ctx.getPackageName());
            int fl = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);       // l'installatore aggiunge i suoi dati: serve MUTABLE
            s.commit(PendingIntent.getBroadcast(ctx, id, i, fl).getIntentSender());
        } finally { s.close(); }
    }
}
