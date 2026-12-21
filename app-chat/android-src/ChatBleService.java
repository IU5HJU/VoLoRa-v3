// Servizio in primo piano di VoLoRa Chat (passo 3a, 21/12/2026, docs/app-chat-v3.md §3c): e' LUI che possiede il collegamento Bluetooth LE con la scheda, non la pagina (a schermo spento il WebView si congela).
// 3a = SOLO collegamento: collega la scheda scelta, cerca il servizio VoLoRa V3, negozia l'MTU, si ricollega da solo se il collegamento cade, scrive un diario e mostra lo stato nella notifica fissa.
// NON riceve ancora nessun messaggio (le notifiche delle caratteristiche evt/data_out non sono attivate: passo 3b).
// Funziona senza Internet. STUDIO: compilato dalla CI, MAI provato su un telefono. Un solo collegamento alla volta: la scheda va sganciata dall'altra app VoLoRa V3.
package it.iu5hju.volora3chat;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;

import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.Date;
import java.util.Locale;
import java.util.UUID;

public class ChatBleService extends Service {
    public static final UUID SERVIZIO = UUID.fromString("c49a1433-9f1b-4af8-9826-951953e47edb");
    public static final String ACT_AVVIA = "it.iu5hju.volora3chat.AVVIA", ACT_FERMA = "it.iu5hju.volora3chat.FERMA", ACT_ESCI = "it.iu5hju.volora3chat.ESCI";
    static final String PREFS = "volora_chat_ble", K_ADDR = "addr", K_NOME = "nome", K_VOGLIO = "voglio";
    private static final String CANALE = "volora_chat_scheda";
    private static final int ID = 3301;
    private static final int MTU_VOLUTO = 247;

    // Stato visibile alla pagina (plugin): spento, collego, servizi, pronto, perso
    public interface Ascolto { void stato(); }
    public static volatile String stato = "spento", dettaglio = "";
    public static volatile String addr = "", nome = "";
    public static volatile int mtu = 0;
    public static volatile long dal = 0;
    public static volatile int ricolleghi = 0;
    public static volatile Ascolto ascolto = null;
    private static final ArrayDeque<String> diario = new ArrayDeque<String>();
    private static final SimpleDateFormat FMT = new SimpleDateFormat("HH:mm:ss", Locale.US);

    public static synchronized void log(String s) {
        diario.addLast(FMT.format(new Date()) + " " + s);
        while (diario.size() > 300) diario.removeFirst();
    }

    public static synchronized String diarioTesto() {
        StringBuilder b = new StringBuilder();
        for (String r : diario) b.append(r).append('\n');
        return b.toString();
    }

    private final Handler main = new Handler(Looper.getMainLooper());
    private BluetoothGatt gatt = null;
    private boolean voglio = false, ritentoInCorso = false;
    private int ritardoMs = 3000;
    private PowerManager.WakeLock wl = null;

    private void imposta(String nuovo, String det) {
        stato = nuovo; dettaglio = det; dal = SystemClock.elapsedRealtime();
        log(nuovo + (det.isEmpty() ? "" : ": " + det));
        aggiornaNotifica();
        Ascolto a = ascolto;
        if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } }
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        SharedPreferences sp = getSharedPreferences(PREFS, MODE_PRIVATE);
        String act = intent == null ? ACT_AVVIA : intent.getAction();      // intent nullo = riavvio da parte di Android
        if (ACT_FERMA.equals(act) || ACT_ESCI.equals(act)) {
            voglio = false; sp.edit().putBoolean(K_VOGLIO, false).apply();
            avviaInPrimoPiano();
            chiudi();
            imposta("spento", "scollegata dall'utente");
            stopForeground(true); stopSelf();
            if (ACT_ESCI.equals(act)) { log("esco dall'app: processo chiuso"); android.os.Process.killProcess(android.os.Process.myPid()); }
            return START_NOT_STICKY;
        }
        addr = sp.getString(K_ADDR, ""); nome = sp.getString(K_NOME, "");
        if (intent == null) log("riavviato da Android");
        if (addr.isEmpty()) { avviaInPrimoPiano(); log("nessuna scheda scelta"); stopForeground(true); stopSelf(); return START_NOT_STICKY; }
        voglio = true; sp.edit().putBoolean(K_VOGLIO, true).apply();
        avviaInPrimoPiano();
        if (wl == null) {
            try {
                PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
                if (pm != null) { wl = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "volorachat:scheda"); wl.setReferenceCounted(false); wl.acquire(); }
            } catch (RuntimeException e) { wl = null; }
        }
        if (gatt == null) collega();
        return START_STICKY;
    }

    private void avviaInPrimoPiano() {
        Notification n = notifica();
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(ID, n);
        } catch (RuntimeException e) {
            log("servizio in primo piano non partito: " + e.getMessage());
        }
    }

    private Notification notifica() {
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            if (nm != null) nm.createNotificationChannel(new NotificationChannel(CANALE, "Collegamento con la scheda", NotificationManager.IMPORTANCE_LOW));
            b = new Notification.Builder(this, CANALE);
        } else {
            b = new Notification.Builder(this);
        }
        String testo;
        if ("pronto".equals(stato)) testo = "Collegata a " + (nome.isEmpty() ? addr : nome);
        else if ("collego".equals(stato) || "servizi".equals(stato)) testo = "Collego " + (nome.isEmpty() ? addr : nome) + "...";
        else if ("perso".equals(stato)) testo = "Collegamento perso, riprovo...";
        else testo = "Scheda non collegata";
        b.setContentTitle("VoLoRa Chat").setContentText(testo).setSmallIcon(android.R.drawable.stat_sys_data_bluetooth).setOngoing(true);
        Intent apri = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (apri != null) {
            int fl = Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0;
            b.setContentIntent(PendingIntent.getActivity(this, 0, apri, fl));
        }
        if (Build.VERSION.SDK_INT >= 23) {
            // Pulsante «Esci» nella notifica: ferma il collegamento e chiude il processo dell'app (richiesta dell'autore, 21/12/2026: non c'era modo di chiudere l'app senza «Arresta» dalle impostazioni di Android)
            PendingIntent esci = PendingIntent.getService(this, 1, new Intent(this, ChatBleService.class).setAction(ACT_ESCI), PendingIntent.FLAG_IMMUTABLE);
            b.addAction(new Notification.Action.Builder(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel), "Esci", esci).build());
        }
        return b.build();
    }

    private void aggiornaNotifica() {
        try {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null && voglio) nm.notify(ID, notifica());
        } catch (RuntimeException e) { /* senza permesso notifiche non si aggiorna */ }
    }

    private void collega() {
        if (!voglio || gatt != null) return;
        try {
            BluetoothManager bm = (BluetoothManager) getSystemService(Context.BLUETOOTH_SERVICE);
            BluetoothAdapter ad = bm == null ? null : bm.getAdapter();
            if (ad == null || !ad.isEnabled()) { imposta("perso", "Bluetooth spento"); riprova(); return; }
            BluetoothDevice dev = ad.getRemoteDevice(addr);
            imposta("collego", addr);
            gatt = dev.connectGatt(this, false, cb, BluetoothDevice.TRANSPORT_LE);
            if (gatt == null) { imposta("perso", "connectGatt senza risposta"); riprova(); }
        } catch (SecurityException e) {
            imposta("perso", "permesso Bluetooth mancante"); riprova();
        } catch (RuntimeException e) {
            imposta("perso", "collegamento non partito: " + e.getMessage()); riprova();
        }
    }

    private void chiudi() {
        mtu = 0;
        BluetoothGatt g = gatt; gatt = null;
        if (g != null) { try { g.close(); } catch (RuntimeException e) { /* gia' chiuso */ } }
    }

    private void riprova() {
        if (!voglio || ritentoInCorso) return;
        ritentoInCorso = true;
        final int ms = ritardoMs;
        ritardoMs = Math.min(ritardoMs * 2, 30000);        // 3, 6, 12, 24, 30 s
        log("riprovo fra " + (ms / 1000) + " s");
        main.postDelayed(new Runnable() {
            @Override public void run() { ritentoInCorso = false; if (voglio && gatt == null) { ricolleghi++; collega(); } }
        }, ms);
    }

    private final BluetoothGattCallback cb = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(final BluetoothGatt g, final int st, final int nuovo) {
            main.post(new Runnable() { @Override public void run() {
                if (g != gatt) { try { g.close(); } catch (RuntimeException e) { /* vecchio */ } return; }
                if (nuovo == BluetoothProfile.STATE_CONNECTED) {
                    imposta("servizi", "collegata (stato " + st + "), chiedo l'MTU");
                    try {
                        if (!g.requestMtu(MTU_VOLUTO)) { log("requestMtu rifiutata: cerco subito i servizi"); g.discoverServices(); }
                    } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); }
                } else {
                    chiudi();
                    imposta("perso", "scollegata (stato " + st + ")");
                    riprova();
                }
            } });
        }

        @Override
        public void onMtuChanged(final BluetoothGatt g, final int m, final int st) {
            main.post(new Runnable() { @Override public void run() {
                if (g != gatt) return;
                mtu = st == BluetoothGatt.GATT_SUCCESS ? m : 23;
                log("MTU " + mtu + " (stato " + st + ")");
                try { g.discoverServices(); } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); }
            } });
        }

        @Override
        public void onServicesDiscovered(final BluetoothGatt g, final int st) {
            main.post(new Runnable() { @Override public void run() {
                if (g != gatt) return;
                if (st == BluetoothGatt.GATT_SUCCESS && g.getService(SERVIZIO) != null) { ritardoMs = 3000; imposta("pronto", "servizio VoLoRa V3 trovato, MTU " + mtu); }
                else { imposta("perso", "servizio VoLoRa V3 non trovato (stato " + st + ")"); chiudi(); riprova(); }
            } });
        }
    };

    @Override
    public void onDestroy() {
        voglio = false;
        chiudi();
        if (wl != null) { try { if (wl.isHeld()) wl.release(); } catch (RuntimeException e) { /* gia' rilasciato */ } wl = null; }
        super.onDestroy();
    }
}
