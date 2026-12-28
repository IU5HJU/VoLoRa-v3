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
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.IntentFilter;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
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
    public static final UUID DATA_IN = UUID.fromString("c49a1435-9f1b-4af8-9826-951953e47edb");
    public static final UUID CMD = UUID.fromString("c49a1434-9f1b-4af8-9826-951953e47edb"), EVT = UUID.fromString("c49a1436-9f1b-4af8-9826-951953e47edb"), DATA_OUT = UUID.fromString("c49a1437-9f1b-4af8-9826-951953e47edb");
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    public static final String ACT_AVVIA = "it.iu5hju.volora3chat.AVVIA", ACT_FERMA = "it.iu5hju.volora3chat.FERMA", ACT_ESCI = "it.iu5hju.volora3chat.ESCI", ACT_PAUSA = "it.iu5hju.volora3chat.PAUSA";
    static final String PREFS = "volora_chat_ble", K_ADDR = "addr", K_NOME = "nome", K_VOGLIO = "voglio", K_USCITO = "uscito";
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
    // stato della RICEZIONE di un oggetto (E_RXSTATE 0x9A, 24/12/2026): fase 0 niente, 1 avviso (valore = secondi al SI), 2 riavvio in Dati, 3 pronta e in attesa, 4 ricevo (valore = percento)
    public static volatile int rxFase = 0, rxValore = 0; public static volatile String rxDa = "", rxCosa = ""; public static volatile long rxT = 0;
    public static volatile String modo = "";                         // "dati" se la scheda ha detto E_RADIO modo 3 (Dati, voce spenta) da quando e' collegata; "" = Voce o non detto (23/12/2026)
    public static volatile int pendenti = 0;                           // messaggi di testo mandati e ancora senza conferma (ACK)
    public static volatile String schedaCall = "", schedaChip = "";     // dal E_INFO della scheda (3b1)
    public static volatile int schedaVersione = 0, nEvt = 0, nDati = 0;
    public static volatile double ultLat = 0, ultLon = 0;       // ultimo punto GPS vero (resta finche' vive il processo: se il GPS perde il fix si manda questo, mai il centro del locatore)
    public static volatile long ultMs = 0;                       // quando (tempo monotono); 0 = nessun fix da quando l'app e' aperta
    public static volatile String posSorgente = "nessuna", posLoc = "";      // da dove viene la posizione mandata alla scheda: gps / locatore / nessuna
    public static volatile Ascolto ascolto = null;
    private static final ArrayDeque<String> diario = new ArrayDeque<String>();
    private static final SimpleDateFormat FMT = new SimpleDateFormat("HH:mm:ss", Locale.US);

    // Se l'app va in crash la traccia dell'errore si salva (21/12/2026: l'autore ha segnalato 2 crash senza altro) e il diario la mostra alla prossima apertura
    private static boolean crashLogInstallato = false;
    public static synchronized void installaCrashLog(Context ctx) {
        if (crashLogInstallato) return;
        crashLogInstallato = true;
        final Context app = ctx.getApplicationContext();
        ctxDiario = app;
        try { log("=== avvio dell'app, versione " + app.getPackageManager().getPackageInfo(app.getPackageName(), 0).versionName + " ==="); } catch (Exception e) { log("=== avvio dell'app ==="); }
        final Thread.UncaughtExceptionHandler prec = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override public void uncaughtException(Thread t, Throwable e) {
                try {
                    java.io.StringWriter w = new java.io.StringWriter(); e.printStackTrace(new java.io.PrintWriter(w));
                    String tr = w.toString(); if (tr.length() > 2500) tr = tr.substring(0, 2500);
                    app.getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("crash", FMT.format(new Date()) + " thread " + t.getName() + "\n" + tr).commit();
                } catch (RuntimeException x) { /* non si riesce a salvare */ }
                if (prec != null) prec.uncaughtException(t, e);
            }
        });
    }

    public static String ultimoCrash(Context ctx) { return ctx.getApplicationContext().getSharedPreferences(PREFS, MODE_PRIVATE).getString("crash", ""); }

    private static Context ctxDiario = null;
    private static java.io.File fileDiario() { return ctxDiario == null ? null : new java.io.File(ctxDiario.getFilesDir(), "diario.txt"); }

    // Il diario sta anche su FILE (21/12/2026: con il riavvio dell'app la copia in memoria si azzerava e le righe dell'aggiornamento andavano perse). Si tengono circa gli ultimi 60 kB.
    public static synchronized void log(String s) {
        String riga = FMT.format(new Date()) + " " + s;
        diario.addLast(riga);
        while (diario.size() > 300) diario.removeFirst();
        java.io.File f = fileDiario();
        if (f == null) return;
        try {
            if (f.length() > 60000) {
                byte[] tutto = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int o = 0, k; while (o < tutto.length && (k = in.read(tutto, o, tutto.length - o)) > 0) o += k; in.close();
                java.io.FileOutputStream out = new java.io.FileOutputStream(f, false); out.write(tutto, tutto.length / 2, tutto.length - tutto.length / 2); out.close();
            }
            java.io.FileOutputStream w = new java.io.FileOutputStream(f, true); w.write((riga + "\n").getBytes("UTF-8")); w.close();
        } catch (Exception e) { /* il diario su file non e' essenziale */ }
    }

    public static synchronized void svuotaDiario() {
        diario.clear();
        java.io.File f = fileDiario();
        if (f != null) f.delete();
        log("=== diario svuotato ===");
    }

    public static synchronized String diarioTesto() {
        java.io.File f = fileDiario();
        if (f != null && f.exists()) {
            try { byte[] b = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int o = 0, k; while (o < b.length && (k = in.read(b, o, b.length - o)) > 0) o += k; in.close(); return new String(b, "UTF-8"); } catch (Exception e) { /* si ripiega sulla memoria */ }
        }
        StringBuilder b = new StringBuilder();
        for (String r : diario) b.append(r).append('\n');
        return b.toString();
    }

    private final Handler main = new Handler(Looper.getMainLooper());
    private BluetoothGatt gatt = null;
    private boolean voglio = false, ritentoInCorso = false;
    private int ritardoMs = 3000;
    private PowerManager.WakeLock wl = null;
    private BluetoothGattCharacteristic cCmd = null, cEvt = null, cDati = null, cDataIn = null;
    private int passo = 0, tentativiHello = 0;
    // Ricezione (3b2): oggetti in arrivo dalla radio (E_RX, poi pezzi data_out [obj(2), offset(3), dati]) e coda dei comandi verso la scheda (gli ACK) una scrittura alla volta
    private static class Rx { int kind, size; long crc; String da, a = ""; byte[] buf; int got; long t, ultimo, richiesto; int richieste; }
    private final java.util.LinkedHashMap<Integer, Rx> inArrivo = new java.util.LinkedHashMap<Integer, Rx>();
    private final java.util.ArrayDeque<byte[]> codaCmd = new java.util.ArrayDeque<byte[]>(), codaDati = new java.util.ArrayDeque<byte[]>();
    // Invio (3c1): un solo oggetto alla volta. Eventi verso la pagina: fase "inizio" | "invio" | "avanza" | "fine" (esito 0 consegnato, 1 fallito, 2 annullato, 3 errore della scheda con codice)
    public interface InvioAscolto { void ev(long id, String fase, int pct, int esito, int codice, int motivo, int eta, int rung); }
    public interface FaseAscolto { void fase(long id, int fase, int cur, int target, int rec, int exp, int livello, int fresco); }
    public static volatile FaseAscolto faseAscolto = null;
    public static volatile InvioAscolto invioAscolto = null;
    public static volatile ChatBleService istanza = null;
    private static class Tx { long id; int obj, eta = 0, rung = -1; byte[] dati; String dest; int motivo = 0; boolean eraBeginOk = false, asking = false; byte[] begin; }
    private Tx tx = null;
    private Runnable watchdogTx = null;
    private int fallimentiDiFila = 0;      // collegamenti falliti uno dopo l'altro: dopo 5 il diario non si riempie piu' (una riga ogni 20), dopo 3 si usa il collegamento automatico di Android
    // Posizione (3c2, come la vecchia app: docs/app-sfondo-gps-v3.md): GPS del telefono letto dal servizio (ogni 3 s); alla scheda C_POSITION se ci si e' mossi di 25 m o sono passati 60 s; se il GPS tace da 30 s, il locatore scritto nell'app (riserva), ogni 60 s
    private LocationManager lm = null;
    private boolean gpsAttivo = false, posAny = false;
    private double posLat = 0, posLon = 0;
    private long posMs = 0, posLogMs = 0;       // il diario scrive la posizione al massimo una volta ogni 5 minuti (25/12/2026: erano il 40% delle righe e i diari incollati nei messaggi arrivavano tagliati) (con il telefono in movimento erano 3 righe ogni 3 s e coprivano tutto il resto)
    private String posSorg = "";
    private Runnable posLoop = null;
    private boolean scritturaInCorso = false;
    public static volatile int nRicevuti = 0, nCrcErrati = 0;
    private boolean infoRicevuto = false, scritturaConfermata = false, attesaBond = false;

    private void imposta(String nuovo, String det) {
        stato = nuovo; dettaglio = det; dal = SystemClock.elapsedRealtime();
        boolean muto = ("collego".equals(nuovo) || "perso".equals(nuovo)) && fallimentiDiFila > 5 && fallimentiDiFila % 20 != 0;
        if (!muto) log(nuovo + (det.isEmpty() ? "" : ": " + det) + (fallimentiDiFila > 5 ? " [" + fallimentiDiFila + " tentativi falliti di fila]" : ""));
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
        if (intent == null && sp.getBoolean(K_USCITO, false)) {
            // «Esci» uccide il processo, ma Android riavvia da solo un servizio START_STICKY ucciso: era il motivo per cui l'app risultava ancora in esecuzione (21/12/2026). Se l'utente era uscito, il riavvio si spegne subito.
            avviaInPrimoPiano(); log("riavvio da Android dopo «Esci»: mi fermo"); stopForeground(true); stopSelf();
            return START_NOT_STICKY;
        }
        if (intent != null && ACT_AVVIA.equals(act)) sp.edit().putBoolean(K_USCITO, false).apply();
        if (ACT_FERMA.equals(act) || ACT_ESCI.equals(act) || ACT_PAUSA.equals(act)) {
            voglio = false;
            if (ACT_FERMA.equals(act)) sp.edit().putBoolean(K_VOGLIO, false).apply();       // «Esci» NON dimentica la scheda: alla riapertura l'app la ricollega; «Scollega» si
            avviaInPrimoPiano();
            fermaGps();
            chiudi();
            imposta("spento", ACT_PAUSA.equals(act) ? "fermo per l'aggiornamento dell'app" : "scollegata dall'utente");
            stopForeground(true); stopSelf();
            if (ACT_ESCI.equals(act)) { sp.edit().putBoolean(K_USCITO, true).commit(); log("esco dall'app: processo chiuso"); android.os.Process.killProcess(android.os.Process.myPid()); }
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
        avviaGps();
        if (posLoop == null) {
            posLoop = new Runnable() { @Override public void run() { if (!voglio) { posLoop = null; return; } posTick(false); main.postDelayed(this, 5000L); } };
            main.postDelayed(posLoop, 5000L);
        }
        if (gatt == null) collega();
        return START_STICKY;
    }

    private void avviaInPrimoPiano() {
        Notification n = notifica();
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                int tipo = ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE;
                if (checkSelfPermission(android.Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED) tipo |= ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION;       // il tipo «posizione» solo con il permesso (Android 14 altrimenti rifiuta)
                startForeground(ID, n, tipo);
            }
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
        if ("pronto".equals(stato)) testo = "Collegata a " + (schedaCall.isEmpty() ? (nome.isEmpty() ? addr : nome) : schedaCall);
        else if ("saluto".equals(stato)) testo = "Collegata, saluto la scheda...";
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
            boolean auto = fallimentiDiFila >= 3;        // dopo 3 fallimenti si lascia fare ad Android (collegamento automatico, senza i 30 s di ogni tentativo)
            gatt = dev.connectGatt(this, auto, cb, BluetoothDevice.TRANSPORT_LE);
            final BluetoothGatt gg = gatt;
            main.postDelayed(new Runnable() { @Override public void run() {
                if (voglio && gatt == gg && gg != null && "collego".equals(stato)) { fallimentiDiFila++; chiudi(); imposta("perso", "nessun collegamento dopo 120 s"); riprova(); }
            } }, 120000L);
            if (gatt == null) { imposta("perso", "connectGatt senza risposta"); riprova(); }
        } catch (SecurityException e) {
            imposta("perso", "permesso Bluetooth mancante"); riprova();
        } catch (RuntimeException e) {
            imposta("perso", "collegamento non partito: " + e.getMessage()); riprova();
        }
    }

    private void chiudi() {
        modo = ""; if (tx != null) fineTx(1, 0, 0, "collegamento con la scheda perso"); mtu = 0; cCmd = null; cEvt = null; cDati = null; cDataIn = null; infoRicevuto = false; attesaBond = false; inArrivo.clear(); codaCmd.clear(); codaDati.clear(); scritturaInCorso = false;
        BluetoothGatt g = gatt; gatt = null;
        if (g != null) { try { g.close(); } catch (RuntimeException e) { /* gia' chiuso */ } }
    }

    private void riprova() {
        if (!voglio || ritentoInCorso) return;
        ritentoInCorso = true;
        final int ms = ritardoMs;
        ritardoMs = Math.min(ritardoMs * 2, 30000);        // 3, 6, 12, 24, 30 s
        if (fallimentiDiFila <= 5 || fallimentiDiFila % 20 == 0) log("riprovo fra " + (ms / 1000) + " s");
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
                    fallimentiDiFila++;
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
                BluetoothGattService sv = st == BluetoothGatt.GATT_SUCCESS ? g.getService(SERVIZIO) : null;
                if (sv != null) {
                    ritardoMs = 3000;
                    cCmd = sv.getCharacteristic(CMD); cEvt = sv.getCharacteristic(EVT); cDati = sv.getCharacteristic(DATA_OUT); cDataIn = sv.getCharacteristic(DATA_IN);
                    if (cCmd == null || cEvt == null || cDati == null || cDataIn == null) { imposta("perso", "caratteristiche della scheda mancanti"); chiudi(); riprova(); return; }
                    imposta("saluto", "servizio trovato, MTU " + mtu + ": mi abbono agli eventi");
                    infoRicevuto = false; tentativiHello = 0; passo = 0;
                    avanza(g);
                } else { imposta("perso", "servizio VoLoRa V3 non trovato (stato " + st + ")"); chiudi(); riprova(); }
            } });
        }

        @Override
        public void onDescriptorWrite(final BluetoothGatt g, final BluetoothGattDescriptor d, final int st) {
            main.post(new Runnable() { @Override public void run() {
                if (g != gatt) return;
                log("abbonamento " + (passo == 1 ? "evt" : "data_out") + ": stato " + st);
                if (st != BluetoothGatt.GATT_SUCCESS) { imposta("perso", "abbonamento rifiutato (stato " + st + ")"); chiudi(); riprova(); return; }
                avanza(g);
            } });
        }

        @Override
        public void onCharacteristicWrite(final BluetoothGatt g, final BluetoothGattCharacteristic c, final int st) {
            main.post(new Runnable() { @Override public void run() {
                if (g != gatt) return;
                scritturaConfermata = true; scritturaInCorso = false;
                if (st != 0 || !infoRicevuto) log((infoRicevuto ? "comando scritto: stato " : "HELLO scritto: stato ") + st + (st == 0 || infoRicevuto ? "" : " (se Android chiede il codice a 6 cifre della scheda, inseriscilo)"));
                if (st != BluetoothGatt.GATT_SUCCESS && !infoRicevuto) riprovaHello(g);
                pompaCmd(g);
            } });
        }

        @Override
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c) {     // Android fino alla 12
            final byte[] v = c.getValue(); final UUID u = c.getUuid(); final BluetoothGatt gg = g;
            main.post(new Runnable() { @Override public void run() { if (gg == gatt) arrivo(u, v == null ? new byte[0] : v.clone()); } });
        }

        @Override
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c, final byte[] v) {     // Android 13 e successivi
            final UUID u = c.getUuid(); final BluetoothGatt gg = g;
            main.post(new Runnable() { @Override public void run() { if (gg == gatt) arrivo(u, v == null ? new byte[0] : v.clone()); } });
        }
    };

    // ---- passi del saluto (3b1): abbonamento a evt, abbonamento a data_out, C_HELLO; si va avanti a ogni risposta del telefono, mai due operazioni insieme
    private void avanza(BluetoothGatt g) {
        passo++;
        try {
            if (passo == 1) abbona(g, cEvt);
            else if (passo == 2) abbona(g, cDati);
            else if (passo == 3) {
                if (g.getDevice().getBondState() != BluetoothDevice.BOND_BONDED) {
                    // La scheda chiede l'abbinamento per le scritture (firmware WRITE_ENC|WRITE_AUTHEN) ma Android da solo non lo avvia (provato 21/12/2026: scrittura senza risposta, nessuna finestra del codice): lo si chiede esplicitamente
                    attesaBond = true;
                    imposta("saluto", "abbinamento: inserisci il codice a 6 cifre che la scheda mostra sullo schermo");
                    if (!g.getDevice().createBond()) { attesaBond = false; log("createBond rifiutato dal telefono"); imposta("saluto", "abbinamento non partito"); return; }
                    final BluetoothGatt gg = g;
                    final long t0 = SystemClock.elapsedRealtime();
                    // Si guarda lo stato dell'abbinamento anche ogni 0,5 s (come la vecchia app): la notifica di sistema da sola non e' comparsa nel diario del 21/12/2026
                    main.postDelayed(new Runnable() {
                        int ultimo = -1;
                        @Override public void run() {
                            if (!attesaBond || gatt != gg) return;
                            int b;
                            try { b = gg.getDevice().getBondState(); } catch (SecurityException e) { attesaBond = false; return; }
                            if (b != ultimo) { ultimo = b; log("stato abbinamento: " + (b == BluetoothDevice.BOND_BONDED ? "abbinata" : b == BluetoothDevice.BOND_BONDING ? "in corso (finestra del codice)" : "non abbinata")); }
                            if (b == BluetoothDevice.BOND_BONDED) { attesaBond = false; try { saluta(gg); } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); } return; }
                            if (SystemClock.elapsedRealtime() - t0 > 90000L) { attesaBond = false; imposta("saluto", "abbinamento non completato dopo 90 s"); return; }
                            main.postDelayed(this, 500L);
                        }
                    }, 500L);
                    return;
                }
                saluta(g);
            }
        } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); }
    }

    private void saluta(final BluetoothGatt g) {
        scriviHello(g);
        main.postDelayed(new Runnable() { @Override public void run() { if (voglio && gatt == g && !infoRicevuto) imposta("saluto", "nessuna risposta E_INFO dopo 10 s"); } }, 10000L);
    }

    // Cambia lo stato di abbinamento della scheda: a fine abbinamento si manda il saluto
    private final BroadcastReceiver bondRx = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            BluetoothDevice d = i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE);
            if (d == null || !d.getAddress().equalsIgnoreCase(addr)) return;
            final int st = i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, -1), prima = i.getIntExtra(BluetoothDevice.EXTRA_PREVIOUS_BOND_STATE, -1);
            log("abbinamento: " + (st == BluetoothDevice.BOND_BONDED ? "RIUSCITO" : st == BluetoothDevice.BOND_BONDING ? "in corso" : "non riuscito (codice errato o rifiutato)") + " [" + prima + " -> " + st + "]");
            if (!attesaBond) return;
            if (st == BluetoothDevice.BOND_BONDED) { attesaBond = false; final BluetoothGatt g = gatt; if (g != null) { try { saluta(g); } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); } } }
            else if (st == BluetoothDevice.BOND_NONE && prima == BluetoothDevice.BOND_BONDING) { attesaBond = false; imposta("saluto", "abbinamento non riuscito: riprova con Scollega e Cerca schede"); }
        }
    };

    @Override
    public void onCreate() {
        super.onCreate();
        istanza = this;
        installaCrashLog(this);
        IntentFilter f = new IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(bondRx, f, Context.RECEIVER_NOT_EXPORTED); else registerReceiver(bondRx, f);
    }

    private void abbona(BluetoothGatt g, BluetoothGattCharacteristic c) {
        g.setCharacteristicNotification(c, true);
        BluetoothGattDescriptor d = c.getDescriptor(CCCD);
        if (d == null) { log("manca il descrittore di notifica di " + c.getUuid()); avanza(g); return; }
        boolean ok;
        if (Build.VERSION.SDK_INT >= 33) ok = g.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == 0;
        else { d.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE); ok = g.writeDescriptor(d); }
        if (!ok) { imposta("perso", "abbonamento non partito"); chiudi(); riprova(); }
    }

    private void scriviHello(BluetoothGatt g) {
        tentativiHello++;
        scritturaInCorso = true;
        final byte[] hello = new byte[] { 0x01, 1 };            // C_HELLO, versione del protocollo 1 (come la pagina del telefono)
        boolean ok;
        if (Build.VERSION.SDK_INT >= 33) ok = g.writeCharacteristic(cCmd, hello, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) == 0;
        else { cCmd.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT); cCmd.setValue(hello); ok = g.writeCharacteristic(cCmd); }
        String bond;
        try { int b = g.getDevice().getBondState(); bond = b == BluetoothDevice.BOND_BONDED ? "abbinata" : b == BluetoothDevice.BOND_BONDING ? "abbinamento in corso" : "NON abbinata"; } catch (SecurityException e) { bond = "?"; }
        log("HELLO inviato (tentativo " + tentativiHello + (ok ? "" : ", rifiutato dal telefono") + "), scheda " + bond);
        scritturaConfermata = false;
        final int n = tentativiHello;
        main.postDelayed(new Runnable() { @Override public void run() {
            if (!voglio || g != gatt || scritturaConfermata || infoRicevuto || n != tentativiHello) return;
            String b2;
            try { int b = g.getDevice().getBondState(); b2 = b == BluetoothDevice.BOND_BONDED ? "abbinata" : b == BluetoothDevice.BOND_BONDING ? "abbinamento in corso" : "NON abbinata"; } catch (SecurityException e) { b2 = "?"; }
            log("nessuna conferma della scrittura dopo 8 s (tentativo " + n + "), scheda " + b2);
        } }, 8000L);
        if (!ok) riprovaHello(g);
    }

    private void riprovaHello(final BluetoothGatt g) {
        if (tentativiHello >= 4) { imposta("saluto", "HELLO non riuscito dopo " + tentativiHello + " tentativi"); return; }
        main.postDelayed(new Runnable() { @Override public void run() {
            if (!voglio || g != gatt || infoRicevuto) return;
            try { scriviHello(g); } catch (SecurityException e) { imposta("perso", "permesso Bluetooth mancante"); }
        } }, 3000L);
    }




    // ---- posizione (3c2)
    private static long quant(double v, double lo, double span) { long q = Math.round((v - lo) / span * 16777216.0); return q < 0 ? 0 : q > 16777215L ? 16777215L : q; }

    private static double distanzaM(double la1, double lo1, double la2, double lo2) {
        double r = 6371000.0, k = Math.PI / 180.0, dla = (la2 - la1) * k, dlo = (lo2 - lo1) * k;
        double h = Math.sin(dla / 2) * Math.sin(dla / 2) + Math.cos(la1 * k) * Math.cos(la2 * k) * Math.sin(dlo / 2) * Math.sin(dlo / 2);
        return 2 * r * Math.asin(Math.min(1.0, Math.sqrt(h)));
    }

    private final LocationListener ascoltoGps = new LocationListener() {
        @Override public void onLocationChanged(Location l) {
            boolean primo = ultMs == 0;
            ultLat = l.getLatitude(); ultLon = l.getLongitude(); ultMs = SystemClock.elapsedRealtime();
            if (primo) log("GPS del telefono: primo fix");
            posTick(false);
        }
        @Override public void onProviderEnabled(String p) { }
        @Override public void onProviderDisabled(String p) { }
        @Override public void onStatusChanged(String p, int st, Bundle e) { }
    };

    private void avviaGps() {
        if (gpsAttivo) return;
        try {
            if (checkSelfPermission(android.Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) { log("GPS del telefono: manca il permesso di posizione (menu Posizione)"); return; }
            lm = (LocationManager) getSystemService(LOCATION_SERVICE);
            if (lm == null || !lm.isProviderEnabled(LocationManager.GPS_PROVIDER)) { log("GPS del telefono spento: uso il locatore se c'e'"); return; }
            lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, 3000L, 0f, ascoltoGps, Looper.getMainLooper());
            gpsAttivo = true; log("GPS del telefono acceso");
        } catch (SecurityException e) { log("GPS del telefono: permesso negato"); }
        catch (RuntimeException e) { log("GPS del telefono non avviato: " + e); }
    }

    private void fermaGps() {
        if (lm != null && gpsAttivo) { try { lm.removeUpdates(ascoltoGps); } catch (RuntimeException e) { /* gia' tolto */ } }
        gpsAttivo = false; lm = null;
    }

    // Decide che cosa mandare alla scheda (C_POSITION 0x02 + 7 byte). forza = manda comunque (collegamento appena pronto, prima di un invio).
    // Regola (22/12/2026, dopo le righe dritte sulla mappa): se c'e' mai stato un fix GPS si manda SEMPRE l'ultimo punto GPS vero (rinfrescato ogni 60 s, perche' la scheda dimentica la posizione del telefono dopo 5 min),
    // anche se il GPS ha perso il fix; il locatore serve solo se NON c'e' mai stato un fix da quando l'app e' aperta. Nessun passaggio avanti e indietro fra GPS e locatore.
    private void posTick(boolean forza) {
        long now = SystemClock.elapsedRealtime();
        boolean haFix = ultMs != 0, fresco = haFix && now - ultMs < 30000;
        String loc = getSharedPreferences(PREFS, MODE_PRIVATE).getString("loc", "");
        String sorg = haFix ? (fresco ? "gps" : "gps_vecchio") : (loc.isEmpty() ? "nessuna" : "locatore");
        if (!sorg.equals(posSorgente)) { posSorgente = sorg; log("posizione da: " + sorg); Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } } }
        posLoc = loc;
        if (!voglio || gatt == null || !infoRicevuto) return;
        byte[] blocco = null;
        if (haFix) {
            boolean mosso = !posAny || !"gps".equals(posSorg) || distanzaM(posLat, posLon, ultLat, ultLon) >= 25.0;
            if (forza || (fresco && mosso) || now - posMs >= 60000L) {
                long a = quant(ultLat, -90.0, 180.0), o = quant(ultLon, -180.0, 360.0);
                blocco = new byte[] { 1, (byte) (a >> 16), (byte) (a >> 8), (byte) a, (byte) (o >> 16), (byte) (o >> 8), (byte) o };
            }
        } else if (!loc.isEmpty()) {
            if (forza || !"locatore".equals(posSorg) || now - posMs >= 60000L) {
                blocco = new byte[7]; blocco[0] = 0;
                byte[] c = loc.getBytes(java.nio.charset.StandardCharsets.US_ASCII);
                System.arraycopy(c, 0, blocco, 1, Math.min(6, c.length));
            }
        }
        if (blocco == null) return;
        byte[] cmd = new byte[8]; cmd[0] = 0x02; System.arraycopy(blocco, 0, cmd, 1, 7);
        posAny = true; posMs = now; posSorg = haFix ? "gps" : "locatore"; posLat = ultLat; posLon = ultLon;
        if (forza || now - posLogMs >= 300000L) { posLogMs = now; log("posizione alla scheda: " + (haFix ? String.format(Locale.US, "GPS %.5f, %.5f%s", ultLat, ultLon, fresco ? "" : " (ultimo punto, " + ((now - ultMs) / 1000) + " s fa)") : "locatore " + loc)); }
        accoda(cmd);
    }

    // ---- invio (3c1): C_BEGIN, poi la scheda chiede i byte con E_PULL e li scriviamo su data_in; avanzamento e E_DONE. Formati come la pagina del telefono (site/telefono.html).
    private static long crc32(byte[] b) { java.util.zip.CRC32 c = new java.util.zip.CRC32(); c.update(b); return c.getValue(); }

    // Dalla pagina (plugin). Restituisce null se l'invio parte, altrimenti il motivo per cui non puo' partire.
    public String invia(long id, String dest, byte[] testo) { return inviaOggetto(id, dest, 0, testo, 0, 0, new int[0]); }

    // kind: 0 testo, 1 file, 2 immagine. ends: fine di ogni livello (JPEG progressivo), al massimo 8.
    public String inviaOggetto(long id, String dest, int kind, byte[] dati, int w, int h, int[] ends) {
        log("invio richiesto dalla pagina: messaggio " + id + ", a '" + dest + "', tipo " + kind + ", " + dati.length + " byte (stato " + stato + ", info " + infoRicevuto + ")");
        String no = invia2(id, dest, kind, dati, w, h, ends);
        if (no != null) log("invio NON partito: " + no);
        return no;
    }

    private String invia2(long id, String dest, int kind, byte[] testo, int w, int h, int[] ends) {
        if (!"pronto".equals(stato) || !infoRicevuto || gatt == null) return "la scheda non e' collegata";
        if (tx != null) return "un altro invio e' in corso";
        if (testo.length == 0 || testo.length > (kind == 0 ? 1024 : 65536)) return kind == 0 ? "testo vuoto o oltre 1 kB" : "oggetto vuoto o oltre 64 kB";
        if (kind < 0 || kind > 2 || ends.length > 8) return "tipo o livelli non validi";
        byte[] d = dest.getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        if (d.length == 0 || d.length > 12) return "destinatario non valido";
        Tx t = new Tx(); t.id = id; t.dati = testo; t.dest = dest; t.obj = 1 + (int) (Math.random() * 65534);
        // C_BEGIN: obj(2), tipo, dimensione(3), CRC32(4), larghezza(2), altezza(2), livelli(1), fine di ogni livello(3 ciascuno), destinatario, nome (vuoto)
        byte[] b = new byte[1 + 2 + 1 + 3 + 4 + 2 + 2 + 1 + 3 * ends.length + 1 + d.length + 1];
        int o = 0;
        b[o++] = 0x10; b[o++] = (byte) (t.obj >> 8); b[o++] = (byte) t.obj; b[o++] = (byte) kind;
        b[o++] = (byte) (testo.length >> 16); b[o++] = (byte) (testo.length >> 8); b[o++] = (byte) testo.length;
        long crc = crc32(testo);
        b[o++] = (byte) (crc >> 24); b[o++] = (byte) (crc >> 16); b[o++] = (byte) (crc >> 8); b[o++] = (byte) crc;
        b[o++] = (byte) (w >> 8); b[o++] = (byte) w; b[o++] = (byte) (h >> 8); b[o++] = (byte) h;
        b[o++] = (byte) ends.length;
        for (int e : ends) { b[o++] = (byte) (e >> 16); b[o++] = (byte) (e >> 8); b[o++] = (byte) e; }
        b[o++] = (byte) d.length; System.arraycopy(d, 0, b, o, d.length); o += d.length;
        b[o++] = 0;                                                                   // nessun nome
        t.begin = b;
        posTick(true);
        tx = t;
        log("INVIO " + t.id + ": oggetto " + t.obj + ", tipo " + kind + ", " + testo.length + " byte a " + dest + ", " + ends.length + " livelli, CRC " + Long.toHexString(crc));
        accoda(b);
        avviso(t, "inizio", 0, -1, 0);
        armaWatchdogTx(30000L, "la scheda non risponde al comando di invio");
        return null;
    }

    // ---- messaggi di testo (22/12/2026, docs/messaggi-testo-v3.md): C_MSG_SEND 0x23 e gli eventi E_MSG_ID 0x98, E_MSG_STATE 0x99, E_MSG_RX 0x97. Non occupano `tx`: la scheda tiene una coda (4) e
    // il messaggio resta «inviato» finche' non arriva l'ACK; piu' messaggi possono essere in attesa insieme. MAI provato con una scheda.
    private static final class Msg { long id; String dest, via; byte[] testo; boolean mc, provatoOggetto; int ident = -1, rung = -1; long t; }
    private final java.util.ArrayDeque<Msg> msgAttesa = new java.util.ArrayDeque<>();            // mandati, in attesa di E_MSG_ID (la risposta e' nello stesso ordine)
    private final java.util.HashMap<Integer, Msg> msgInCorso = new java.util.HashMap<>();        // con identificativo, in attesa di trasmesso / consegnato / non consegnato

    /** Un messaggio corto (fino a 140 byte UTF-8; con mc ASCII fino a 150, senza graffe). Restituisce null se e' partito il comando, altrimenti il motivo. */
    public String inviaMsg(final long id, String dest, byte[] testo, boolean mc, String via) {
        if (via == null) via = "";
        log("messaggio " + id + " richiesto dalla pagina: a '" + dest + "', " + testo.length + " byte" + (mc ? ", compatibile MeshCom" : "") + (via.isEmpty() ? "" : ", VIA NODO " + via) + " (stato " + stato + ")");
        if (!"pronto".equals(stato) || !infoRicevuto || gatt == null) return "la scheda non e' collegata";
        byte[] d = dest.getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        if (d.length == 0 || d.length > 8) return "destinatario non valido";
        if (testo.length == 0 || testo.length > (mc ? 150 : 140)) return "testo vuoto o troppo lungo (al massimo " + (mc ? 150 : 140) + " byte)";
        if (msgAttesa.size() + msgInCorso.size() >= 8) return "troppi messaggi in attesa di conferma";
        final Msg m = new Msg(); m.id = id; m.dest = dest; m.via = via.isEmpty() ? null : via; m.testo = testo; m.mc = mc; m.t = SystemClock.elapsedRealtime();
        byte[] v = via.getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        if (v.length > 8) return "nodo non valido";
        byte[] b = new byte[4 + d.length + testo.length + (v.length > 0 ? 1 + v.length : 0)];
        b[0] = 0x23; b[1] = (byte) ((mc ? 1 : 0) | (v.length > 0 ? 2 : 0)); b[2] = (byte) d.length; System.arraycopy(d, 0, b, 3, d.length);
        b[3 + d.length] = (byte) testo.length; System.arraycopy(testo, 0, b, 4 + d.length, testo.length);
        if (v.length > 0) { b[4 + d.length + testo.length] = (byte) v.length; System.arraycopy(v, 0, b, 5 + d.length + testo.length, v.length); }
        posTick(true);
        msgAttesa.addLast(m);
        aggPendenti();
        accoda(b);
        avvisoMsg(m, "inizio", 0, -1, 0, 0);
        main.postDelayed(new Runnable() { @Override public void run() {
            if (msgAttesa.remove(m)) { aggPendenti(); log("messaggio " + m.id + ": la scheda non ha risposto al comando"); avvisoMsg(m, "fine", 100, 1, 0, 0); }
        } }, 15000L);
        return null;
    }

    private void avvisoMsg(Msg m, String fase, int pct, int esito, int codice, int motivo) {
        InvioAscolto a = invioAscolto;
        if (a != null) { try { a.ev(m.id, fase, pct, esito, codice, motivo, 0, m.rung); } catch (RuntimeException e) { /* pagina non pronta */ } }
    }

    // E_MSG_ID 0x98: [0x98, identificativo]: la scheda ha preso in carico il primo messaggio in attesa
    private void msgId(byte[] v) {
        Msg m = msgAttesa.pollFirst();
        if (m == null || v.length < 2) { log("E_MSG_ID senza messaggio in attesa"); return; }
        m.ident = v[1] & 255; aggPendenti();
        long adesso = SystemClock.elapsedRealtime();
        for (java.util.Iterator<Msg> it = msgInCorso.values().iterator(); it.hasNext(); ) { if (adesso - it.next().t > 1800000L) it.remove(); }
        msgInCorso.put(m.ident, m);
        log("messaggio " + m.id + ": la scheda lo ha preso in carico (identificativo " + m.ident + ")");
    }

    // E_ERR con oggetto 0 mentre un comando di messaggio e' in attesa: errore del comando. Il codice 5 (comando non valido) e' anche la risposta di un firmware vecchio: si ripiega sull'invio come oggetto.
    private boolean msgErr(byte[] v) {
        if (msgAttesa.isEmpty() || v.length < 4 || v[1] != 0 || v[2] != 0) return false;
        Msg m = msgAttesa.pollFirst(); aggPendenti();
        int codice = v[3] & 255;
        log("messaggio " + m.id + ": errore della scheda " + codice);
        if (codice == 5 && !m.mc && !m.provatoOggetto && tx == null) {
            m.provatoOggetto = true;
            String no = invia2(m.id, m.dest, 0, m.testo, 0, 0, new int[0]);
            if (no == null) { log("messaggio " + m.id + ": firmware senza messaggi, rimandato come oggetto"); return true; }
        }
        avvisoMsg(m, "fine", 100, 1, codice, 0);
        return true;
    }

    // E_MSG_STATE 0x99: [0x99, identificativo, 0 trasmesso / 1 consegnato / 2 non consegnato, gradini sentiti, rssi, snr, tentativi]
    // SECONDO ACK (25/12/2026): E_MSG_STATE di tipo 4 = il TELEFONO del destinatario ha salvato il messaggio. Puo' arrivare molto dopo la consegna alla scheda (anche dopo un riavvio dell'app):
    // si tiene l'elenco dei messaggi consegnati alla scheda (identificativo -> id dell'app, 30 minuti, file msgtel.txt) e, a conferma ricevuta, l'id va in telfatti.txt finche' la pagina lo legge.
    private static java.io.File fileTel(String n) { return ctxDiario == null ? null : new java.io.File(ctxDiario.getFilesDir(), n); }
    private static synchronized String leggiFile(java.io.File f) {
        if (f == null || !f.exists()) return "";
        try { byte[] b = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int n = 0; while (n < b.length) { int r = in.read(b, n, b.length - n); if (r < 0) break; n += r; } in.close(); return new String(b, 0, n, java.nio.charset.StandardCharsets.UTF_8); } catch (java.io.IOException e) { return ""; }
    }
    private static synchronized void scriviFile(java.io.File f, String t) { if (f == null) return; try { java.io.FileOutputStream o = new java.io.FileOutputStream(f, false); o.write(t.getBytes(java.nio.charset.StandardCharsets.UTF_8)); o.close(); } catch (java.io.IOException e) { /* niente */ } }
    private static synchronized void attesaTelAggiungi(int ident, long id) {
        long ora = System.currentTimeMillis(); StringBuilder sb = new StringBuilder();
        for (String r : leggiFile(fileTel("msgtel.txt")).split("\n")) { String[] c = r.split(";"); if (c.length < 3) continue; try { if (ora - Long.parseLong(c[2]) > 1800000L || Integer.parseInt(c[0]) == ident) continue; } catch (NumberFormatException e) { continue; } sb.append(r).append('\n'); }
        sb.append(ident).append(';').append(id).append(';').append(ora).append('\n'); scriviFile(fileTel("msgtel.txt"), sb.toString());
    }
    private static synchronized long attesaTelPrendi(int ident) {
        long ora = System.currentTimeMillis(), trovato = -1; StringBuilder sb = new StringBuilder();
        for (String r : leggiFile(fileTel("msgtel.txt")).split("\n")) { String[] c = r.split(";"); if (c.length < 3) continue; try { if (ora - Long.parseLong(c[2]) > 1800000L) continue; if (Integer.parseInt(c[0]) == ident) { trovato = Long.parseLong(c[1]); continue; } } catch (NumberFormatException e) { continue; } sb.append(r).append('\n'); }
        scriviFile(fileTel("msgtel.txt"), sb.toString()); return trovato;
    }
    /** Gli id dei messaggi il cui telefono ha confermato e che la pagina non ha ancora letto: «12,15» (vuoto se nessuno). Si svuota alla lettura. */
    /** L'ultima lista dei nodi ricevuta: «ora in ms\nnodo\ntesto NODI ...» (vuoto se non c'e'). */
    public static synchronized String nodiTesto() { return leggiFile(fileTel("nodi.txt")); }
    public static synchronized String telFattiPrendi() { String t = leggiFile(fileTel("telfatti.txt")).trim(); if (!t.isEmpty()) scriviFile(fileTel("telfatti.txt"), ""); return t.replace('\n', ','); }
    private void msgStato(byte[] v) {
        if (v.length < 7) return;
        if ((v[2] & 255) == 4) {                                              // secondo ACK: il telefono del destinatario ha il messaggio
            long id = attesaTelPrendi(v[1] & 255);
            if (id < 0) { log("secondo ACK (telefono) per un messaggio che non conosco (identificativo " + (v[1] & 255) + ")"); return; }
            synchronized (ChatBleService.class) { scriviFile(fileTel("telfatti.txt"), leggiFile(fileTel("telfatti.txt")) + id + "\n"); }
            log("messaggio " + id + ": il TELEFONO del destinatario l'ha ricevuto (secondo ACK)");
            Msg m = new Msg(); m.id = id; avvisoMsg(m, "telefono", 100, 0, 0, 0); return;
        }
        Msg m = msgInCorso.get(v[1] & 255);
        if (m == null) { log("E_MSG_STATE per un messaggio sconosciuto (" + (v[1] & 255) + ")"); return; }
        int kind = v[2] & 255, heard = v[3] & 255;
        if (kind == 6) {                                      // via nodo: che cosa il nodo ha saputo dal reflector sul destinatario (fascia 1 fresca, 2-7 eta', 14 non trovata)
            log("messaggio " + m.id + ": il nodo dice: " + (heard == 1 ? "destinatario sentito da un nodo da meno di 10 minuti" : heard == 14 ? "destinatario NON trovato in rete (provo solo in radio)" : "ultimo nodo che ha sentito il destinatario: fascia " + heard + " (" + (heard == 2 ? "10-30 min" : heard == 3 ? "30-60 min" : heard == 4 ? "1-3 ore" : heard == 5 ? "3-6 ore" : heard == 6 ? "6-12 ore" : "12-24 ore") + " fa)"));
            avvisoMsg(m, "rete", heard, -1, 0, 0);
            return;
        }
        if (kind == 5) {                                      // via nodo (25/12/2026): il NODO ha preso in carico il messaggio e da qui ritenta lui; l'ACK del destinatario arrivera' girato dal nodo (stato 1)
            log("messaggio " + m.id + ": il NODO " + (m.via == null ? "" : m.via + " ") + "ha preso in carico il messaggio (resto in attesa dell'ACK del destinatario)");
            avvisoMsg(m, "nodo", 60, -1, 0, 0);
            final byte idn = (byte) m.ident;
            main.postDelayed(new Runnable() { @Override public void run() { Msg x = msgInCorso.get(idn & 255); if (x == m) { msgInCorso.remove(idn & 255); aggPendenti(); log("messaggio " + m.id + ": nessun ACK del destinatario girato dal nodo dopo 30 minuti"); } } }, 1800000L);
            return;
        }
        if (kind != 3) log("messaggio " + m.id + ": " + (kind == 0 ? "trasmesso" : kind == 1 ? "CONSEGNATO (ACK, gradini sentiti " + heard + ", RSSI " + v[4] + ", SNR " + v[5] + ")" : "NON consegnato dopo " + (v[6] & 255) + " tentativi"));
        if (kind == 3) {                                      // una copia e' uscita: heard = codice del gradino (0 R5, 1 R10, 2 R11), tentativo in v[6]
            m.rung = new int[] { 5, 10, 11 }[Math.min(2, heard)];
            log("messaggio " + m.id + ": copia trasmessa a R" + m.rung + " (tentativo " + (v[6] & 255) + ")");
            avvisoMsg(m, "copia", v[6] & 255, -1, 0, 0);
            return;
        }
        if (kind == 0) {
            if ("CQ".equals(m.dest) || "NODI".equals(m.dest)) { msgInCorso.remove(m.ident); aggPendenti(); avvisoMsg(m, "fine", 100, 0, 0, 0); }        // un CQ non ha ACK: finito
            else avvisoMsg(m, "trasmesso", 50, -1, 0, 0);
        } else if (kind == 1) {
            m.rung = (heard & 1) != 0 ? 5 : (heard & 2) != 0 ? 10 : 11;
            attesaTelAggiungi(m.ident, m.id);                                                       // il secondo ACK (telefono) puo' arrivare dopo
            msgInCorso.remove(m.ident); aggPendenti(); avvisoMsg(m, "fine", 100, 0, 0, heard);        // motivo = maschera dei gradini sentiti (bit 0 R5, bit 1 R10, bit 2 R11)
        } else { msgInCorso.remove(m.ident); aggPendenti(); avvisoMsg(m, "fine", 100, 1, 100, 0); }
    }

    // E_MSG_RX 0x97: [0x97, rssi, snr, gradino, flag, identificativo, lunghezza mittente, mittente, lunghezza destinatario, destinatario, posizione(7), lunghezza testo, testo]
    private void msgRx(byte[] v) {
        try {
            int p = 6; if (v.length < p + 1) throw new RuntimeException();
            int fl = v[p] & 255; p++; String da = new String(v, p, fl, java.nio.charset.StandardCharsets.US_ASCII); p += fl;
            int tl = v[p] & 255; p++; String a = new String(v, p, tl, java.nio.charset.StandardCharsets.US_ASCII); p += tl + 7;
            int n = v[p] & 255; p++;
            if (p + n != v.length) throw new RuntimeException();
            byte[] testo = java.util.Arrays.copyOfRange(v, p, p + n);
            java.util.zip.CRC32 c = new java.util.zip.CRC32(); c.update(testo);
            nRicevuti++;
            int ident = v[5] & 255; final byte[] ackMsg = new byte[3 + fl]; ackMsg[0] = 0x24; ackMsg[1] = (byte) ident; ackMsg[2] = (byte) fl; System.arraycopy(da.getBytes(java.nio.charset.StandardCharsets.US_ASCII), 0, ackMsg, 3, fl);
            int percorso = (v[4] >> 4) & 3; final String qualePercorso = percorso == 3 ? "RICEVUTO DAL NODO E IN DIRETTO" : percorso == 2 ? "RIPETUTO DA UN NODO" : percorso == 1 ? "diretto" : "percorso non noto";
            if ((v[4] & 8) != 0) {                                                      // stesso messaggio, arrivata anche l'altra copia: la bolla dice «dal nodo e diretto»
                ChatInbox.percorso(this, da, c.getValue(), testo.length, percorso);
                log("MESSAGGIO da " + da + " (identificativo " + ident + "): percorso aggiornato: " + qualePercorso); return;
            }
            String tx0 = new String(testo, java.nio.charset.StandardCharsets.UTF_8);
            if (tx0.equals("NODI") || tx0.startsWith("NODI ")) {                       // la LISTA DEI NODI (25/12/2026): messaggio di servizio, non va in chat; si tiene l'ultima e si conferma
                synchronized (ChatBleService.class) { scriviFile(fileTel("nodi.txt"), System.currentTimeMillis() + "\n" + da + "\n" + tx0 + "\n"); }
                log("lista dei nodi da " + da + " (R" + new int[] { 5, 10, 11 }[Math.min(2, v[3] & 255)] + ", RSSI " + v[1] + ", SNR " + v[2] + "): " + tx0);
                accoda(ackMsg); return;
            }
            if (!messaggioNuovo(da, ident, c.getValue())) { log("MESSAGGIO da " + da + " (identificativo " + ident + ") gia' ricevuto: rimandato dalla scheda, solo conferma"); accoda(ackMsg); return; }       // la scheda lo rimanda finche' non lo confermiamo (25/12/2026)
            int k = ChatInbox.aggiungi(this, "text", da, a, testo, c.getValue(), v[1], v[2], true, new int[] { 5, 10, 11 }[Math.min(2, v[3] & 255)], percorso);
            log("MESSAGGIO da " + da + " per " + a + " (R" + new int[] { 5, 10, 11 }[Math.min(2, v[3] & 255)] + ", RSSI " + v[1] + ", SNR " + v[2] + (((v[4] & 2) != 0) ? ", MeshCom" : "") + ", " + qualePercorso + "): " + new String(testo, java.nio.charset.StandardCharsets.UTF_8) + (k < 0 ? " (NON salvato)" : ", arrivo n. " + k));
            if (k >= 0) accoda(ackMsg);                                              // C_MSG_RX_ACK: salvato, la scheda puo' liberarlo (se non e' stato salvato la scheda lo rimanda)
        } catch (RuntimeException e) { log("E_MSG_RX malformato (" + v.length + " byte)"); }
    }

    // Una riga di comando come sulla seriale (C_CMD 0x32 [lunghezza, testo]): per esempio «MODO DATI» (la scheda si riavvia) e «MODO VSTD». Restituisce null se e' partito, altrimenti il motivo.
    public String comando(String testo) {
        if (!"pronto".equals(stato) || !infoRicevuto || gatt == null) return "la scheda non e' collegata";
        byte[] t = testo.getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        if (t.length == 0 || t.length > 100) return "comando non valido";
        byte[] b = new byte[2 + t.length]; b[0] = 0x32; b[1] = (byte) t.length; System.arraycopy(t, 0, b, 2, t.length);
        log("comando alla scheda: " + testo);
        ultimoCmd = testo.trim().toUpperCase(Locale.US);
        if (ultimoCmd.matches("MODO (DATI|VSTD|VDIR|VOCE|VOCE3)")) riavvioAtteso = true;        // il cambio di modo da/verso i Dati riavvia la scheda: la sua coda di messaggi e gli identificativi ripartono
        accoda(b);
        return null;
    }

    private void aggPendenti() { pendenti = msgAttesa.size() + msgInCorso.size(); Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } } }

    // Messaggi gia' ricevuti (30 minuti, al massimo 80): la scheda rimanda un messaggio finche' non lo confermiamo, quindi puo' arrivare due volte. File msgvisti.txt: «mittente;identificativo;crc;ms».
    private static synchronized boolean messaggioNuovo(String da, int ident, long crc) {
        java.io.File f = ctxDiario == null ? null : new java.io.File(ctxDiario.getFilesDir(), "msgvisti.txt"); if (f == null) return true;
        long ora = System.currentTimeMillis(); StringBuilder sb = new StringBuilder(); boolean visto = false; java.util.ArrayList<String> righe = new java.util.ArrayList<String>();
        try {
            if (f.exists()) { byte[] b = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int n = 0; while (n < b.length) { int r = in.read(b, n, b.length - n); if (r < 0) break; n += r; } in.close();
                for (String riga : new String(b, 0, n, java.nio.charset.StandardCharsets.UTF_8).split("\n")) { String[] c = riga.split(";"); if (c.length < 4) continue; long t; try { t = Long.parseLong(c[3]); } catch (NumberFormatException e) { continue; } if (ora - t > 1800000L) continue; if (c[0].equals(da) && c[1].equals("" + ident) && c[2].equals("" + crc)) visto = true; righe.add(riga); } }
            if (!visto) righe.add(da + ";" + ident + ";" + crc + ";" + ora);
            for (int i = Math.max(0, righe.size() - 80); i < righe.size(); i++) sb.append(righe.get(i)).append('\n');
            java.io.FileOutputStream out = new java.io.FileOutputStream(f, false); out.write(sb.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8)); out.close();
        } catch (java.io.IOException e) { return true; }
        return !visto;
    }

    // E_POSTX 0x9B [tipo 0 beacon R10 / 1 voce R5, forma 0 locatore / 1 GPS, lat int32 BE, lon int32 BE]: posizione REALMENTE trasmessa in radio (25/12/2026). Si salva su file (una riga per punto):
    // la mappa disegna solo questi punti, mai i punti GPS del telefono.
    private static java.io.File fileTx() { return ctxDiario == null ? null : new java.io.File(ctxDiario.getFilesDir(), "postx.txt"); }
    public static synchronized String puntiTxTesto() {
        java.io.File f = fileTx(); if (f == null || !f.exists()) return "";
        try { byte[] b = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int n = 0; while (n < b.length) { int r = in.read(b, n, b.length - n); if (r < 0) break; n += r; } in.close(); return new String(b, 0, n, java.nio.charset.StandardCharsets.UTF_8); } catch (java.io.IOException e) { return ""; }
    }
    public static synchronized void puntiTxSvuota() { java.io.File f = fileTx(); if (f != null) f.delete(); }
    private void posTx(byte[] v) {
        if (v.length < 11) return;
        int kind = v[1] & 255, gps = v[2] & 255;
        int lat = ((v[3] & 255) << 24) | ((v[4] & 255) << 16) | ((v[5] & 255) << 8) | (v[6] & 255);
        int lon = ((v[7] & 255) << 24) | ((v[8] & 255) << 16) | ((v[9] & 255) << 8) | (v[10] & 255);
        log("posizione trasmessa (" + (kind == 1 ? "voce a R5" : "beacon a R10") + ", " + (gps == 1 ? "GPS" : "locatore") + "): " + (lat / 1e7) + ", " + (lon / 1e7));
        java.io.File f = fileTx(); if (f == null) return;
        synchronized (ChatBleService.class) {
            try {
                String testo = puntiTxTesto();
                if (testo.length() > 40000) { String[] r = testo.split("\n"); StringBuilder sb = new StringBuilder(); for (int i = Math.max(0, r.length - 400); i < r.length; i++) sb.append(r[i]).append('\n'); testo = sb.toString(); }
                testo += System.currentTimeMillis() + ";" + kind + ";" + gps + ";" + lat + ";" + lon + "\n";
                java.io.FileOutputStream out = new java.io.FileOutputStream(f, false); out.write(testo.getBytes(java.nio.charset.StandardCharsets.UTF_8)); out.close();
            } catch (java.io.IOException e) { log("posizione trasmessa: file non scritto: " + e.getMessage()); }
        }
        nPosTx++; Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } }
    }
    public static volatile int nPosTx = 0;

    // E_HEARD 0x9C [tipo 0 beacon R10 / 1 voce R5, via 0 diretta / 1 solo via nodo, forma, lat, lon, rssi, snr, gradino, lung. nominativo, nominativo]: stazione SENTITA dalla scheda (25/12/2026).
    // Tabella «stazioni viste», una riga per nominativo: nominativo;lat;lon;gps;ts;tipo;gradino;rssi;snr;tsDiretta;tsViaNodo (file viste.txt, al massimo 200 stazioni).
    private static final java.util.LinkedHashMap<String, String[]> viste = new java.util.LinkedHashMap<String, String[]>();
    private static boolean visteLette = false;
    private static java.io.File fileViste() { return ctxDiario == null ? null : new java.io.File(ctxDiario.getFilesDir(), "viste.txt"); }
    public static synchronized String visteTesto() {
        leggiViste(); StringBuilder sb = new StringBuilder();
        for (String[] r : viste.values()) { for (int i = 0; i < r.length; i++) { if (i > 0) sb.append(';'); sb.append(r[i]); } sb.append('\n'); }
        return sb.toString();
    }
    private static void leggiViste() {
        if (visteLette) return; visteLette = true; java.io.File f = fileViste(); if (f == null || !f.exists()) return;
        try { byte[] b = new byte[(int) f.length()]; java.io.FileInputStream in = new java.io.FileInputStream(f); int n = 0; while (n < b.length) { int r = in.read(b, n, b.length - n); if (r < 0) break; n += r; } in.close();
            for (String riga : new String(b, 0, n, java.nio.charset.StandardCharsets.UTF_8).split("\n")) { String[] c = riga.split(";"); if (c.length >= 11) viste.put(c[0], c); } } catch (java.io.IOException e) { /* tabella vuota */ }
    }
    private void sentita(byte[] v) {
        if (v.length < 17) return;
        int kind = v[1] & 255, via = v[2] & 255, gps = v[3] & 255, rung = v[14] & 255, lc = v[15] & 255;
        if (16 + lc > v.length) return;
        int lat = ((v[4] & 255) << 24) | ((v[5] & 255) << 16) | ((v[6] & 255) << 8) | (v[7] & 255), lon = ((v[8] & 255) << 24) | ((v[9] & 255) << 16) | ((v[10] & 255) << 8) | (v[11] & 255);
        int rssi = v[12], snr = v[13];
        String call = new String(v, 16, lc, java.nio.charset.StandardCharsets.UTF_8).replace(";", "").trim(); if (call.isEmpty()) return;
        long ora = System.currentTimeMillis();
        synchronized (ChatBleService.class) {
            leggiViste(); String[] vecchia = viste.get(call);
            long tsDir = vecchia != null ? Long.parseLong(vecchia[9]) : 0, tsVia = vecchia != null ? Long.parseLong(vecchia[10]) : 0;
            if (via == 1) tsVia = ora; else tsDir = ora;
            String[] r;
            if (via == 1 && vecchia != null && tsDir > 0) r = new String[] { call, "" + lat, "" + lon, "" + gps, "" + ora, vecchia[5], vecchia[6], vecchia[7], vecchia[8], "" + tsDir, "" + tsVia };      // copia ripetuta: si tengono qualita' e gradino dell'ultima copia diretta
            else r = new String[] { call, "" + lat, "" + lon, "" + gps, "" + ora, "" + kind, "" + rung, "" + rssi, "" + snr, "" + tsDir, "" + tsVia };
            viste.remove(call); viste.put(call, r);
            while (viste.size() > 200) { String k = viste.keySet().iterator().next(); viste.remove(k); }
            java.io.File f = fileViste();
            if (f != null) { try { java.io.FileOutputStream out = new java.io.FileOutputStream(f, false); out.write(visteTesto().getBytes(java.nio.charset.StandardCharsets.UTF_8)); out.close(); } catch (java.io.IOException e) { log("stazioni viste: file non scritto: " + e.getMessage()); } }
        }
        log("stazione sentita: " + call + (via == 1 ? " SOLO via nodo" : " diretta") + " (" + (kind == 1 ? "voce R5" : "beacon R10") + ", RSSI " + rssi + ", SNR " + snr + ")");
        nViste++; Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } }
    }
    public static volatile int nViste = 0;

    // E_RXSTATE 0x9A [fase, valore, lunghezza mittente, mittente, lunghezza descrizione, descrizione]
    private void rxStato(byte[] v) {
        if (v.length < 5) return;
        int lf = v[3] & 255; if (4 + lf >= v.length) return;
        String da = new String(v, 4, lf, java.nio.charset.StandardCharsets.UTF_8);
        int lw = v[4 + lf] & 255; String cosa = (5 + lf + lw <= v.length) ? new String(v, 5 + lf, lw, java.nio.charset.StandardCharsets.UTF_8) : "";
        int fase = v[1] & 255, valore = v[2] & 255;
        boolean cambia = fase != rxFase || !da.equals(rxDa) || !cosa.equals(rxCosa) || (fase == 4 && valore / 5 != rxValore / 5) || fase == 1;
        if (fase != rxFase) log("ricezione: fase " + fase + (da.isEmpty() ? "" : " da " + da) + (cosa.isEmpty() ? "" : " (" + cosa + ")"));
        rxFase = fase; rxValore = valore; rxDa = da; rxCosa = cosa; rxT = System.currentTimeMillis();
        if (cambia) { Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } } }
    }

    // E_RADIO 0x8E [modo, sotto-modo, occupata]: modo 3 = la scheda e' in Dati (voce spenta). In Voce standard il firmware non lo manda.
    private void radioModo(byte[] v) {
        if (v.length < 4) return;
        String nuovo = (v[1] & 255) == 3 ? "dati" : "voce";
        if (!nuovo.equals(modo)) { modo = nuovo; log("la scheda e' in modo " + ("dati".equals(modo) ? "DATI (voce spenta)" : "Voce") + " (E_RADIO)"); Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } } }
    }

    // E_CMD 0x93 [seq, flag (bit 0 = ultimo pezzo), testo]: la risposta a un comando arriva a pezzi. Da qui l'app capisce in che modo e' la scheda anche quando l'E_RADIO non e' arrivato
    // (la scheda lo manda al collegamento, prima che l'app si sia abbonata agli eventi): «modo DATI (...)» risponde a MODO; «OK sei gia' in questo modo» risponde a MODO DATI / MODO VSTD.
    private void rispostaCmd(byte[] v) {
        if (v.length < 3) return;
        if (cmdTesto.length() > 2000) cmdTesto.setLength(0);
        cmdTesto.append(new String(v, 3, v.length - 3, java.nio.charset.StandardCharsets.UTF_8));
        if ((v[2] & 1) == 0) return;
        String t = cmdTesto.toString().trim(); cmdTesto.setLength(0);
        log("risposta della scheda a «" + ultimoCmd + "»: " + (t.length() > 160 ? t.substring(0, 160) + "..." : t).replace('\n', ' '));
        String nuovo = null;
        if (t.regionMatches(true, 0, "modo DATI", 0, 9)) nuovo = "dati";
        else if (t.regionMatches(true, 0, "modo VOCE", 0, 9)) nuovo = "voce";
        else if (t.contains("sei gia' in questo modo")) nuovo = ultimoCmd.equals("MODO DATI") ? "dati" : ultimoCmd.startsWith("MODO V") ? "voce" : null;
        if (nuovo != null && !nuovo.equals(modo)) { modo = nuovo; log("la scheda e' in modo " + ("dati".equals(modo) ? "DATI" : "Voce") + " (risposta al comando)"); Ascolto a = ascolto; if (a != null) { try { a.stato(); } catch (RuntimeException e) { /* pagina non pronta */ } } }
    }

    // Dopo un riavvio della scheda (cambio di modo) la coda dei messaggi e gli identificativi ripartono da zero: quelli rimasti senza conferma non si possono piu' seguire.
    private boolean riavvioAtteso = false;
    private String ultimoCmd = "";
    private final StringBuilder cmdTesto = new StringBuilder();
    private void messaggiPersi() {
        if (!riavvioAtteso) return;                                  // un semplice ricollegamento Bluetooth: la scheda ha ancora la sua coda e le notizie arrivano dopo
        riavvioAtteso = false;
        if (msgAttesa.isEmpty() && msgInCorso.isEmpty()) return;
        log("scheda ricollegata: " + (msgAttesa.size() + msgInCorso.size()) + " messaggi senza conferma non seguibili");
        for (Msg m : new java.util.ArrayList<>(msgAttesa)) avvisoMsg(m, "fine", 100, 1, 101, 0);
        for (Msg m : new java.util.ArrayList<>(msgInCorso.values())) avvisoMsg(m, "fine", 100, 1, 101, 0);
        msgAttesa.clear(); msgInCorso.clear(); aggPendenti();
    }

    // L'utente annulla l'invio in corso (C_CANCEL 0x12 + oggetto). Restituisce false se non c'e' niente da annullare.
    public boolean annulla() {
        Tx t = tx;
        if (t == null) return false;
        if (gatt != null && infoRicevuto) { codaCmd.addLast(new byte[] { 0x12, (byte) (t.obj >> 8), (byte) t.obj }); pompaCmd(gatt); }
        log("INVIO " + t.id + " annullato dall'utente: mando C_CANCEL");
        fineTx(2, 0, 0, "annullato");
        return true;
    }

    private void avviso(Tx t, String fase, int pct, int esito, int codice) {
        InvioAscolto a = invioAscolto;
        if (a != null) { try { a.ev(t.id, fase, pct, esito, codice, t.motivo, t.eta, t.rung); } catch (RuntimeException e) { /* pagina non pronta */ } }
    }

    private void armaWatchdogTx(long ms, final String perche) {
        if (watchdogTx != null) main.removeCallbacks(watchdogTx);
        final Tx t = tx;
        watchdogTx = new Runnable() { @Override public void run() {
            if (tx == t && t != null) {
                // L'app rinuncia: dice anche alla scheda di smettere (C_CANCEL 0x12 + oggetto), altrimenti resta a cercare il destinatario
                if (gatt != null && infoRicevuto) { codaCmd.addLast(new byte[] { 0x12, (byte) (t.obj >> 8), (byte) t.obj }); pompaCmd(gatt); log("invio abbandonato: mando C_CANCEL alla scheda"); }
                fineTx(1, 0, 0, perche);
            }
        } };
        main.postDelayed(watchdogTx, ms);
    }

    private void fineTx(int esito, int codice, int motivo, String perche) {
        Tx t = tx; if (t == null) return;
        tx = null;
        if (watchdogTx != null) { main.removeCallbacks(watchdogTx); watchdogTx = null; }
        codaDati.clear();
        if (motivo != 0) t.motivo = motivo;
        log("FINE invio " + t.id + ": " + (esito == 0 ? "consegnato" : esito == 2 ? "annullato" : "FALLITO") + (codice != 0 ? ", errore scheda " + codice : "") + (t.motivo != 0 ? ", motivo " + t.motivo : "") + (perche == null || perche.isEmpty() ? "" : " (" + perche + ")"));
        if (esito == 0 && t.dest != null && !t.dest.isEmpty() && !"CQ".equalsIgnoreCase(t.dest) && t.dati != null && t.dati.length > 0) {        // tre spunte per le immagini (25/12/2026): si ricorda a chi e con quale CRC, il telefono del destinatario lo confermera'
            java.util.zip.CRC32 c = new java.util.zip.CRC32(); c.update(t.dati); objAttesaAggiungi(t.dest, c.getValue(), t.id);
        }
        avviso(t, "fine", 100, esito, codice);
    }

    // Immagini e file consegnati alla scheda del destinatario in attesa che il SUO telefono confermi (OBJ_PHONE): «destinatario;crc;id;ms» in objtel.txt, 30 minuti.
    private static synchronized void objAttesaAggiungi(String dest, long crc, long id) {
        long ora = System.currentTimeMillis(); StringBuilder sb = new StringBuilder();
        for (String r : leggiFile(fileTel("objtel.txt")).split("\n")) { String[] c = r.split(";"); if (c.length < 4) continue; try { if (ora - Long.parseLong(c[3]) > 1800000L) continue; } catch (NumberFormatException e) { continue; } sb.append(r).append('\n'); }
        sb.append(dest.toUpperCase(Locale.US)).append(';').append(crc).append(';').append(id).append(';').append(ora).append('\n'); scriviFile(fileTel("objtel.txt"), sb.toString());
    }
    private static synchronized long objAttesaPrendi(String da, long crc) {
        long ora = System.currentTimeMillis(), trovato = -1; StringBuilder sb = new StringBuilder();
        for (String r : leggiFile(fileTel("objtel.txt")).split("\n")) { String[] c = r.split(";"); if (c.length < 4) continue; try { if (ora - Long.parseLong(c[3]) > 1800000L) continue; if (trovato < 0 && c[0].equalsIgnoreCase(da) && Long.parseLong(c[1]) == crc) { trovato = Long.parseLong(c[2]); continue; } } catch (NumberFormatException e) { continue; } sb.append(r).append('\n'); }
        scriviFile(fileTel("objtel.txt"), sb.toString()); return trovato;
    }
    // E_OBJ_PHONE 0x9D [crc(4), lunghezza nominativo, nominativo]: il telefono del destinatario ha salvato l'immagine/file con quel CRC (25/12/2026)
    private void objTelefono(byte[] v) {
        if (v.length < 6) return;
        long crc = rd(v, 1, 4); int lf = v[5] & 255; if (6 + lf > v.length) return;
        String da = new String(v, 6, lf, java.nio.charset.StandardCharsets.US_ASCII);
        long id = objAttesaPrendi(da, crc);
        if (id < 0) { log("conferma del telefono di " + da + " per un oggetto che non conosco o gia' confermato (di solito la SECONDA copia della conferma, CRC " + Long.toHexString(crc) + ")"); return; }
        synchronized (ChatBleService.class) { scriviFile(fileTel("telfatti.txt"), leggiFile(fileTel("telfatti.txt")) + id + "\n"); }
        log("messaggio " + id + ": il TELEFONO di " + da + " ha ricevuto l'oggetto (OBJ_PHONE)");
        Msg m = new Msg(); m.id = id; avvisoMsg(m, "telefono", 100, 0, 0, 0);
    }

    private void eventoInvio(int tipo, byte[] v) {
        if (v.length < 3) return;
        int obj = (int) rd(v, 1, 2);
        Tx t = tx;
        if (t == null || obj != t.obj) { if (tipo != 0x8A) log("evento 0x" + String.format(Locale.US, "%02X", tipo) + " per l'oggetto " + obj + ": nessun invio in corso con quel numero"); return; }
        armaWatchdogTx(660000L, "nessuna notizia dalla scheda per 11 minuti");
        if (tipo == 0x81 && v.length >= 9) {            // E_BEGIN_OK: tempo stimato (3), gradino, blocco
            t.eraBeginOk = true;
            t.eta = (int) rd(v, 3, 3); t.rung = v[6] & 255;
            log("scheda pronta: tempo di radio stimato " + rd(v, 3, 3) + " s, gradino R" + (v[6] & 255) + ", blocco " + rd(v, 7, 2));
            avviso(t, "invio", 0, -1, 0);
        } else if (tipo == 0x89 && v.length >= 8) {     // E_PULL: offset (3), lunghezza (2)
            int off = (int) rd(v, 3, 3), len = (int) rd(v, 6, 2);
            if (len == 0 || off + len > t.dati.length) { log("richiesta fuori dall'oggetto scartata (offset " + off + ", " + len + ")"); return; }
            int max = Math.max(1, mtu - 3 - 5), inviati = 0;
            while (inviati < len) {
                int n = Math.min(max, len - inviati), po = off + inviati;
                byte[] pk = new byte[5 + n];
                pk[0] = (byte) (t.obj >> 8); pk[1] = (byte) t.obj; pk[2] = (byte) (po >> 16); pk[3] = (byte) (po >> 8); pk[4] = (byte) po;
                System.arraycopy(t.dati, po, pk, 5, n);
                codaDati.addLast(pk); inviati += n;
            }
            log("la scheda chiede " + len + " byte da " + off + ": " + ((len + max - 1) / max) + " pacchetti da al massimo " + max);
            pompaCmd(gatt);
        } else if (tipo == 0x85 && v.length >= 8) {     // E_PROGRESS: percento, gradino, secondi che mancano (3)
            avviso(t, "avanza", v[3] & 255, -1, 0);
        } else if (tipo == 0x8A && v.length >= 12) {    // E_DIAG: motivo (si usa a fine invio)
            t.motivo = v[3] & 255;
            log("diagnosi dell'invio: motivo " + t.motivo + ", livelli " + (v[4] & 255) + ", byte " + rd(v, 5, 3) + ", gradino R" + (v[8] & 255) + ", " + (v[9] & 255) + "%");
        } else if (tipo == 0x96) {
            log("la scheda dice ABORT: motivo " + (v.length > 3 ? (v[3] & 255) : -1));
        } else if (tipo == 0x82 && v.length >= 4) {     // E_ERR: il codice 11 non e' un errore (la scheda sta chiamando il nodo)
            int code = v[3] & 255;
            if (code == 11) { if (!t.asking) avviso(t, "chiedo", 0, -1, 0); t.asking = true; log("la scheda sta chiamando il nodo (non e' un errore): aspetto il SI"); return; }
            if (code == 14 && t.asking) {       // il nodo ha detto SI: si rimanda lo STESSO C_BEGIN, che stavolta parte (come la pagina del telefono)
                t.asking = false;
                avviso(t, "si", 0, -1, 0);
                log("il nodo ha accettato: rimando il C_BEGIN");
                final Tx tt = t;
                main.postDelayed(new Runnable() { @Override public void run() { if (tx == tt) { posTick(true); accoda(tt.begin); armaWatchdogTx(30000L, "la scheda non risponde al comando di invio"); } } }, 400L);
                return;
            }
            fineTx(3, code, 0, "rifiutato dalla scheda");
        } else if (tipo == 0x86 && v.length >= 4) {     // E_DONE: 0 consegnato, 1 fallito, 2 annullato
            fineTx(v[3] & 255, 0, 0, "");
        }
    }

    // ---- ricezione (3b2). Formati come la pagina del telefono (site/telefono.html): tutti i numeri a piu' byte sono big-endian.
    private static long rd(byte[] b, int o, int n) { long x = 0; for (int i = 0; i < n; i++) x = x * 256 + (b[o + i] & 255); return x; }

    // E_RX 0x87: [0x87, obj(2), tipo(1: 0 testo, 1 file, 2 immagine), dimensione(3), CRC32(4), lunghezza nominativo, nominativo]
    private void offerta(byte[] v) {
        if (v.length < 12 || v.length < 12 + (v[11] & 255)) { log("E_RX troppo corto (" + v.length + " byte)"); return; }
        int obj = (int) rd(v, 1, 2);
        Rx r = new Rx();
        r.kind = v[3] & 255; r.size = (int) rd(v, 4, 3); r.crc = rd(v, 7, 4); r.da = new String(v, 12, v[11] & 255, java.nio.charset.StandardCharsets.US_ASCII); r.t = SystemClock.elapsedRealtime();
        if (r.size <= 0 || r.size > 262144) { log("E_RX: dimensione " + r.size + " non accettata"); return; }
        r.buf = new byte[r.size];
        // Dal firmware del 21/12/2026: in coda al nominativo, [lunghezza destinatario, destinatario] («CQ» = CQ di gruppo). Un firmware vecchio non lo manda: destinatario vuoto
        int p = 12 + (v[11] & 255);
        r.a = (v.length > p && v.length >= p + 1 + (v[p] & 255)) ? new String(v, p + 1, v[p] & 255, java.nio.charset.StandardCharsets.US_ASCII) : "";
        r.ultimo = r.t;
        inArrivo.put(obj, r);
        armaControlloRx();
        while (inArrivo.size() > 8) { Integer primo = inArrivo.keySet().iterator().next(); inArrivo.remove(primo); }       // gli incompleti piu' vecchi si scartano
        log("in arrivo da " + r.da + ": oggetto " + obj + ", " + (r.kind == 0 ? "testo" : r.kind == 2 ? "immagine" : "file") + ", " + r.size + " byte" + (r.a.isEmpty() ? "" : ", per " + r.a));
    }

    // C_RX_FROM 0x15 [obj(2), offset(3)] (23/12/2026): una notifica persa lasciava l'oggetto bucato e l'app lo buttava (foto con doppia spunta del mittente e niente nell'app): si chiede di rimandare da dove manca.
    private void chiediRimando(int obj, Rx r) {
        long ora = SystemClock.elapsedRealtime();
        if (ora - r.richiesto < 1500) return;                       // una richiesta alla volta: i pezzi gia' in volo arrivano fuori ordine e si ignorano
        if (++r.richieste > 10) { log("oggetto " + obj + ": troppe richieste di rimando (" + r.got + " di " + r.size + " byte), lo lascio"); inArrivo.remove(obj); return; }
        r.richiesto = ora;
        accoda(new byte[] { 0x15, (byte) (obj >> 8), (byte) obj, (byte) (r.got >> 16), (byte) (r.got >> 8), (byte) r.got });
    }
    private boolean controlloRxArmato = false;
    private void armaControlloRx() {
        if (controlloRxArmato) return;
        controlloRxArmato = true;
        main.postDelayed(new Runnable() { @Override public void run() {
            long ora = SystemClock.elapsedRealtime();
            for (java.util.Map.Entry<Integer, Rx> e : new java.util.ArrayList<>(inArrivo.entrySet())) {
                Rx r = e.getValue();
                if (ora - r.ultimo > 4000 && r.got < r.size) { log("oggetto " + e.getKey() + ": fermo a " + r.got + " di " + r.size + " byte da " + ((ora - r.ultimo) / 1000) + " s: chiedo alla scheda di rimandare"); chiediRimando(e.getKey(), r); }
                if (ora - r.ultimo > 120000) { log("oggetto " + e.getKey() + ": nessuna notizia da 2 minuti, lo lascio"); inArrivo.remove(e.getKey()); }
            }
            controlloRxArmato = false;
            if (!inArrivo.isEmpty()) armaControlloRx();
        } }, 4000L);
    }

    // data_out: [obj(2), offset(3), dati]: si accetta solo il pezzo che continua l'oggetto (come la pagina)
    private void pezzo(byte[] v) {
        if (v.length <= 5) return;
        int obj = (int) rd(v, 0, 2), off = (int) rd(v, 2, 3);
        Rx r = inArrivo.get(obj);
        if (r == null) { if (nDati <= 5) log("data_out per un oggetto sconosciuto (" + obj + ")"); return; }
        if (off != r.got || off + v.length - 5 > r.size) {
            if (off > r.got) { log("data_out: mancano dei pezzi (oggetto " + obj + ", arrivato " + off + " invece di " + r.got + "): chiedo alla scheda di rimandare"); chiediRimando(obj, r); }
            return;                                                  // pezzo vecchio o gia' avuto: si ignora
        }
        r.ultimo = SystemClock.elapsedRealtime(); r.richieste = 0;
        System.arraycopy(v, 5, r.buf, off, v.length - 5); r.got += v.length - 5;
        if (r.got == r.size) { inArrivo.remove(obj); finito(obj, r); }
    }

    private void finito(int obj, Rx r) {
        java.util.zip.CRC32 c = new java.util.zip.CRC32(); c.update(r.buf);
        boolean ok = c.getValue() == r.crc;
        if (ok) {
            nRicevuti++;
            String tipo = r.kind == 0 ? "text" : r.kind == 2 ? "image" : "file";
            int n = ChatInbox.aggiungi(this, tipo, r.da, r.a, r.buf, r.crc, 0, 0, false);
            log("RICEVUTO da " + r.da + ": " + tipo + " " + r.size + " byte, CRC giusto" + (n < 0 ? " (NON salvato)" : ", arrivo n. " + n));
        } else { nCrcErrati++; log("CRC SBAGLIATO da " + r.da + ": oggetto " + obj + ", " + r.size + " byte (atteso " + Long.toHexString(r.crc) + ", calcolato " + Long.toHexString(c.getValue()) + ")"); }
        accoda(new byte[] { 0x14, (byte) (obj >> 8), (byte) obj });        // C_RX_ACK: la scheda libera la copia (la pagina lo manda anche a CRC sbagliato: stesso comportamento)
    }

    // E_TEXT_RX 0x8D: [0x8D, rssi, snr, lunghezza nominativo, nominativo, posizione(7), identificativo, lunghezza testo, testo]
    private void testoRx(byte[] v) {
        if (v.length < 4) return;
        int cl = v[3] & 255, p = 4 + cl;
        if (v.length < p + 9 || v.length != p + 9 + (v[p + 8] & 255)) { log("E_TEXT_RX malformato (" + v.length + " byte)"); return; }
        String da = new String(v, 4, cl, java.nio.charset.StandardCharsets.US_ASCII);
        byte[] testo = java.util.Arrays.copyOfRange(v, p + 9, v.length);
        // Messaggi di SERVIZIO (25/12/2026): non sono per l'utente e non vanno in chat. Per ora il «PRONTO» del destinatario che si e' riavviato in Dati («V3 B>A PRONTO»):
        // lo usa la scheda del mittente per partire subito; qui resta solo nel diario.
        String tx = new String(testo, java.nio.charset.StandardCharsets.UTF_8);
        if (tx.matches("V3 [A-Z0-9/]{1,8}>[A-Z0-9/]{1,8} PRONTO")) { log("servizio (non in chat): " + tx + " da " + da + " (RSSI " + v[1] + ", SNR " + v[2] + ") = il destinatario e' pronto"); return; }
        java.util.zip.CRC32 c = new java.util.zip.CRC32(); c.update(testo);
        nRicevuti++;
        int n = ChatInbox.aggiungi(this, "text", da, "", testo, c.getValue(), v[1], v[2], true);
        log("TESTO da " + da + " (RSSI " + v[1] + ", SNR " + v[2] + "): " + new String(testo, java.nio.charset.StandardCharsets.UTF_8) + (n < 0 ? " (NON salvato)" : ", arrivo n. " + n));
    }

    // Una sola scrittura alla volta verso la scheda: i comandi si mettono in coda
    private void accoda(byte[] cmd) {
        codaCmd.addLast(cmd);
        BluetoothGatt g = gatt;
        if (g != null) pompaCmd(g);
    }

    private void pompaCmd(BluetoothGatt g) {
        if (scritturaInCorso || cCmd == null || g != gatt || !infoRicevuto) return;
        final boolean dati = codaCmd.isEmpty();
        if (dati && codaDati.isEmpty()) return;
        byte[] d = dati ? codaDati.peekFirst() : codaCmd.peekFirst();
        BluetoothGattCharacteristic c = dati ? cDataIn : cCmd;
        int tipo = dati ? BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE : BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT;
        boolean ok;
        try {
            if (Build.VERSION.SDK_INT >= 33) ok = g.writeCharacteristic(c, d, tipo) == 0;
            else { c.setWriteType(tipo); c.setValue(d); ok = g.writeCharacteristic(c); }
        } catch (SecurityException e) { log("permesso Bluetooth mancante"); return; }
        if (ok) {
            if (dati) codaDati.removeFirst(); else codaCmd.removeFirst();
            scritturaInCorso = true;
            if (!dati && (d[0] & 255) != 0x02) log("inviato comando 0x" + String.format(Locale.US, "%02X", d[0] & 255));
            else main.postDelayed(new Runnable() { @Override public void run() { if (scritturaInCorso && gatt != null) { scritturaInCorso = false; pompaCmd(gatt); } } }, 400L);       // se Android non conferma una scrittura senza risposta, si va avanti lo stesso
        } else {
            log("scrittura 0x" + String.format(Locale.US, "%02X", d[0] & 255) + " rifiutata dal telefono: riprovo fra 1 s");
            main.postDelayed(new Runnable() { @Override public void run() { BluetoothGatt gg = gatt; if (gg != null) pompaCmd(gg); } }, 1000L);
        }
    }

    private static String hex(byte[] v, int max) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < v.length && i < max; i++) b.append(String.format(Locale.US, "%02X", v[i] & 255));
        if (v.length > max) b.append("...");
        return b.toString();
    }

    // Un evento della scheda. 3b1: solo si legge E_INFO (0x80: versione, chip, maschera 2, blocco 3, tetto 3, posizione nota, lunghezza nominativo, nominativo) e si scrive il resto nel diario. Niente salvataggio.
    private void arrivo(UUID u, byte[] v) {
        if (DATA_OUT.equals(u)) { nDati++; pezzo(v); return; }
        nEvt++;
        if (v.length == 0) return;
        int tipo = v[0] & 255;
        if (tipo == 0x80 && v.length >= 13 && v.length >= 13 + (v[12] & 255)) {
            schedaVersione = v[1] & 255; schedaChip = (v[2] & 255) != 0 ? "SX1262" : "SX1278";
            schedaCall = new String(v, 13, v[12] & 255, java.nio.charset.StandardCharsets.US_ASCII);
            infoRicevuto = true;
            messaggiPersi();
            main.postDelayed(new Runnable() { @Override public void run() { if ("".equals(modo) && infoRicevuto && gatt != null) comando("MODO"); } }, 2500L);        // se l'E_RADIO non e' arrivato, si chiede il modo alla scheda
            imposta("pronto", "scheda " + schedaCall + " (" + schedaChip + ", protocollo " + schedaVersione + "), MTU " + mtu);
            fallimentiDiFila = 0;
            posAny = false; posTick(true);                      // la posizione va alla scheda subito, prima di ogni invio
        } else if (tipo == 0x9D) {
            objTelefono(v);
        } else if (tipo == 0x9C) {
            sentita(v);
        } else if (tipo == 0x9B) {
            posTx(v);
        } else if (tipo == 0x9A) {
            rxStato(v);
        } else if (tipo == 0x8E) {
            radioModo(v);
        } else if (tipo == 0x93) {
            rispostaCmd(v);
        } else if (tipo == 0x98) {
            msgId(v);
        } else if (tipo == 0x99) {
            msgStato(v);
        } else if (tipo == 0x97) {
            msgRx(v);
        } else if (tipo == 0x82 && msgErr(v)) {
            // errore di un comando di messaggio: gia' gestito
        } else if (tipo == 0x81 || tipo == 0x82 || tipo == 0x85 || tipo == 0x86 || tipo == 0x89 || tipo == 0x8A || tipo == 0x96) {
            eventoInvio(tipo, v);
        } else if (tipo == 0x87) {
            offerta(v);
        } else if (tipo == 0x8D) {
            testoRx(v);
        } else {
            if (tx != null && (tipo == 0x92 || tipo == 0x94 || tipo == 0x8E)) armaWatchdogTx(660000L, "nessuna notizia dalla scheda per 11 minuti");
            if (tx != null && tipo == 0x92 && v.length >= 8) {        // E_PHASE: fase, gradino attuale, gradino provato (255 = nessuno), ricevuti, attesi, livello (con segno), fresco
                FaseAscolto fa = faseAscolto;
                if (fa != null) { try { fa.fase(tx.id, v[1] & 255, v[2] & 255, (v[3] & 255) == 255 ? -1 : (v[3] & 255), v[4] & 255, v[5] & 255, v[6], v[7] & 255); } catch (RuntimeException e) { /* pagina non pronta */ } }
            }       // le fasi della negoziazione sono notizie: la scheda sta lavorando
            log("evento 0x" + String.format(Locale.US, "%02X", tipo) + " (" + v.length + " byte): " + hex(v, 24));
        }
    }

    @Override
    public void onDestroy() {
        voglio = false;
        fermaGps();
        if (istanza == this) istanza = null;
        try { unregisterReceiver(bondRx); } catch (RuntimeException e) { /* non registrato */ }
        chiudi();
        if (wl != null) { try { if (wl.isHeld()) wl.release(); } catch (RuntimeException e) { /* gia' rilasciato */ } wl = null; }
        super.onDestroy();
    }
}
