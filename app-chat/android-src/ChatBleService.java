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
    public static final UUID CMD = UUID.fromString("c49a1434-9f1b-4af8-9826-951953e47edb"), EVT = UUID.fromString("c49a1436-9f1b-4af8-9826-951953e47edb"), DATA_OUT = UUID.fromString("c49a1437-9f1b-4af8-9826-951953e47edb");
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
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
    public static volatile String schedaCall = "", schedaChip = "";     // dal E_INFO della scheda (3b1)
    public static volatile int schedaVersione = 0, nEvt = 0, nDati = 0;
    public static volatile Ascolto ascolto = null;
    private static final ArrayDeque<String> diario = new ArrayDeque<String>();
    private static final SimpleDateFormat FMT = new SimpleDateFormat("HH:mm:ss", Locale.US);

    // Se l'app va in crash la traccia dell'errore si salva (21/12/2026: l'autore ha segnalato 2 crash senza altro) e il diario la mostra alla prossima apertura
    private static boolean crashLogInstallato = false;
    public static synchronized void installaCrashLog(Context ctx) {
        if (crashLogInstallato) return;
        crashLogInstallato = true;
        final Context app = ctx.getApplicationContext();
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
    private BluetoothGattCharacteristic cCmd = null, cEvt = null, cDati = null;
    private int passo = 0, tentativiHello = 0;
    private boolean infoRicevuto = false, scritturaConfermata = false, attesaBond = false;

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
            voglio = false;
            if (!ACT_ESCI.equals(act)) sp.edit().putBoolean(K_VOGLIO, false).apply();       // «Esci» NON dimentica la scheda: alla riapertura l'app la ricollega; «Scollega» si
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
            gatt = dev.connectGatt(this, false, cb, BluetoothDevice.TRANSPORT_LE);
            if (gatt == null) { imposta("perso", "connectGatt senza risposta"); riprova(); }
        } catch (SecurityException e) {
            imposta("perso", "permesso Bluetooth mancante"); riprova();
        } catch (RuntimeException e) {
            imposta("perso", "collegamento non partito: " + e.getMessage()); riprova();
        }
    }

    private void chiudi() {
        mtu = 0; cCmd = null; cEvt = null; cDati = null; infoRicevuto = false; attesaBond = false;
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
                BluetoothGattService sv = st == BluetoothGatt.GATT_SUCCESS ? g.getService(SERVIZIO) : null;
                if (sv != null) {
                    ritardoMs = 3000;
                    cCmd = sv.getCharacteristic(CMD); cEvt = sv.getCharacteristic(EVT); cDati = sv.getCharacteristic(DATA_OUT);
                    if (cCmd == null || cEvt == null || cDati == null) { imposta("perso", "caratteristiche della scheda mancanti"); chiudi(); riprova(); return; }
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
                scritturaConfermata = true;
                log("HELLO scritto: stato " + st + (st == 0 ? "" : " (se Android chiede il codice a 6 cifre della scheda, inseriscilo)"));
                if (st != BluetoothGatt.GATT_SUCCESS && !infoRicevuto) riprovaHello(g);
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

    private static String hex(byte[] v, int max) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < v.length && i < max; i++) b.append(String.format(Locale.US, "%02X", v[i] & 255));
        if (v.length > max) b.append("...");
        return b.toString();
    }

    // Un evento della scheda. 3b1: solo si legge E_INFO (0x80: versione, chip, maschera 2, blocco 3, tetto 3, posizione nota, lunghezza nominativo, nominativo) e si scrive il resto nel diario. Niente salvataggio.
    private void arrivo(UUID u, byte[] v) {
        if (DATA_OUT.equals(u)) { nDati++; if (nDati <= 3) log("data_out: " + v.length + " byte (3b2 non ancora attivo)"); return; }
        nEvt++;
        if (v.length == 0) return;
        int tipo = v[0] & 255;
        if (tipo == 0x80 && v.length >= 13 && v.length >= 13 + (v[12] & 255)) {
            schedaVersione = v[1] & 255; schedaChip = (v[2] & 255) != 0 ? "SX1262" : "SX1278";
            schedaCall = new String(v, 13, v[12] & 255, java.nio.charset.StandardCharsets.US_ASCII);
            infoRicevuto = true;
            imposta("pronto", "scheda " + schedaCall + " (" + schedaChip + ", protocollo " + schedaVersione + "), MTU " + mtu);
        } else {
            log("evento 0x" + String.format(Locale.US, "%02X", tipo) + " (" + v.length + " byte): " + hex(v, 24));
        }
    }

    @Override
    public void onDestroy() {
        voglio = false;
        try { unregisterReceiver(bondRx); } catch (RuntimeException e) { /* non registrato */ }
        chiudi();
        if (wl != null) { try { if (wl.isHeld()) wl.release(); } catch (RuntimeException e) { /* gia' rilasciato */ } wl = null; }
        super.onDestroy();
    }
}
