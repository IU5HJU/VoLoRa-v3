// Cassetta degli arrivi (passo 3b2, 21/12/2026): quello che la scheda riceve dalla radio viene riassemblato e controllato dal SERVIZIO nativo e messo qui su file; la pagina lo prende e lo scrive nella
// memoria delle chat quando e' viva (a schermo spento il WebView e' congelato, ma gli arrivi non si perdono). Ogni arrivo: <n>.json (meta) e <n>.bin (contenuto). Funziona senza Internet.
// STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3chat;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

public class ChatInbox {
    private static final String CANALE = "volora_chat_arrivi";
    private static final Object L = new Object();
    public static volatile Runnable nuovo = null;          // la pagina (plugin) avvisa che e' arrivato qualcosa

    private static File dir(Context c) { File d = new File(c.getFilesDir(), "inbox"); d.mkdirs(); return d; }

    // tipo: "text" | "file" | "image". rssi/snr: 0 se sconosciuti (E_RX non li porta). Restituisce il numero progressivo.
    public static int aggiungi(Context c, String tipo, String da, String a, byte[] dati, long crc, int rssi, int snr, boolean haLivello) { return aggiungi(c, tipo, da, a, dati, crc, rssi, snr, haLivello, -1); }

    // rung: gradino su cui e' stata sentita la prima copia di un messaggio (5, 10, 11), -1 se sconosciuto (23/12/2026)
    public static int aggiungi(Context c, String tipo, String da, String a, byte[] dati, long crc, int rssi, int snr, boolean haLivello, int rung) { return aggiungi(c, tipo, da, a, dati, crc, rssi, snr, haLivello, rung, -1); }

    // percorso (27/12/2026): bit 0 = sentito DIRETTO dalla scheda del mittente, bit 1 = sentito RIPETUTO da un nodo; 0 = non si sa
    public static int aggiungi(Context c, String tipo, String da, String a, byte[] dati, long crc, int rssi, int snr, boolean haLivello, int rung, int percorso) {
        int n;
        synchronized (L) {
            SharedPreferences sp = c.getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE);
            n = sp.getInt("inbox_n", 0) + 1;
            sp.edit().putInt("inbox_n", n).commit();
            try {
                JSONObject j = new JSONObject();
                j.put("n", n); j.put("tipo", tipo); j.put("da", da); j.put("a", a); j.put("ts", System.currentTimeMillis()); j.put("size", dati.length); j.put("crc", crc);
                if (haLivello) { j.put("rssi", rssi); j.put("snr", snr); }
                if (rung >= 0) j.put("rung", rung);
                if (percorso > 0) j.put("route", percorso);
                FileOutputStream b = new FileOutputStream(new File(dir(c), n + ".bin")); try { b.write(dati); } finally { b.close(); }
                FileOutputStream m = new FileOutputStream(new File(dir(c), n + ".json")); try { m.write(j.toString().getBytes("UTF-8")); } finally { m.close(); }      // il .json per ultimo: segna l'arrivo completo
            } catch (Exception e) { ChatBleService.log("arrivo non salvato: " + e); return -1; }
        }
        avvisa(c, tipo, da, dati);
        Runnable r = nuovo; if (r != null) { try { r.run(); } catch (RuntimeException e) { /* pagina non pronta */ } }
        return n;
    }

    // Un messaggio gia' consegnato e' arrivato anche per un altro percorso (diretto + dal nodo): la pagina aggiorna la bolla. Voce della cassetta senza notifica.
    public static int percorso(Context c, String da, long crc, int size, int percorso) {
        int n;
        synchronized (L) {
            SharedPreferences sp = c.getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE);
            n = sp.getInt("inbox_n", 0) + 1;
            sp.edit().putInt("inbox_n", n).commit();
            try {
                JSONObject j = new JSONObject();
                j.put("n", n); j.put("tipo", "percorso"); j.put("da", da); j.put("a", ""); j.put("ts", System.currentTimeMillis()); j.put("size", size); j.put("crc", crc); j.put("route", percorso);
                FileOutputStream b = new FileOutputStream(new File(dir(c), n + ".bin")); try { b.write(new byte[0]); } finally { b.close(); }
                FileOutputStream m = new FileOutputStream(new File(dir(c), n + ".json")); try { m.write(j.toString().getBytes("UTF-8")); } finally { m.close(); }
            } catch (Exception e) { ChatBleService.log("percorso non salvato: " + e); return -1; }
        }
        Runnable r = nuovo; if (r != null) { try { r.run(); } catch (RuntimeException e) { /* pagina non pronta */ } }
        return n;
    }

    public static JSONArray elenco(Context c) {
        JSONArray a = new JSONArray();
        synchronized (L) {
            File[] fs = dir(c).listFiles();
            if (fs == null) return a;
            java.util.Arrays.sort(fs);
            java.util.ArrayList<JSONObject> v = new java.util.ArrayList<JSONObject>();
            for (File f : fs) {
                if (!f.getName().endsWith(".json")) continue;
                try { v.add(new JSONObject(new String(leggi(f), "UTF-8"))); } catch (Exception e) { /* arrivo rovinato: lo si salta */ }
            }
            java.util.Collections.sort(v, new java.util.Comparator<JSONObject>() { @Override public int compare(JSONObject x, JSONObject y) { return Integer.compare(x.optInt("n"), y.optInt("n")); } });
            for (JSONObject j : v) a.put(j);
        }
        return a;
    }

    public static byte[] dati(Context c, int n) throws IOException { synchronized (L) { return leggi(new File(dir(c), n + ".bin")); } }

    public static void togli(Context c, int n) { synchronized (L) { new File(dir(c), n + ".json").delete(); new File(dir(c), n + ".bin").delete(); } }

    private static byte[] leggi(File f) throws IOException {
        FileInputStream in = new FileInputStream(f);
        try { byte[] b = new byte[(int) f.length()]; int o = 0, k; while (o < b.length && (k = in.read(b, o, b.length - o)) > 0) o += k; return b; } finally { in.close(); }
    }

    // Avviso con suono (canale a importanza normale, diverso da quello fisso del collegamento)
    private static void avvisa(Context c, String tipo, String da, byte[] dati) {
        try {
            NotificationManager nm = (NotificationManager) c.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm == null) return;
            Notification.Builder b;
            if (Build.VERSION.SDK_INT >= 26) { nm.createNotificationChannel(new NotificationChannel(CANALE, "Messaggi ricevuti", NotificationManager.IMPORTANCE_DEFAULT)); b = new Notification.Builder(c, CANALE); }
            else b = new Notification.Builder(c);
            String testo = "text".equals(tipo) ? new String(dati, "UTF-8") : ("image".equals(tipo) ? "Immagine" : "File") + " di " + dati.length + " byte";
            b.setContentTitle("VoLoRa Chat: da " + (da.isEmpty() ? "?" : da)).setContentText(testo).setSmallIcon(android.R.drawable.stat_notify_chat).setAutoCancel(true);
            Intent apri = c.getPackageManager().getLaunchIntentForPackage(c.getPackageName());
            if (apri != null) b.setContentIntent(PendingIntent.getActivity(c, 2, apri, Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0));
            nm.notify(4000 + (int) (System.currentTimeMillis() % 1000), b.build());
        } catch (Exception e) { ChatBleService.log("avviso non mostrato: " + e); }
    }
}
