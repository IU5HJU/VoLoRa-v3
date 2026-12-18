// Invio della posizione alla scheda DAL LATO NATIVO (18/12/2026, docs/app-sfondo-gps-v3.md §6): a schermo spento il WebView viene congelato (il diario dell'autore: dopo circa un minuto la pagina si ferma per 3-4 minuti,
// mentre i fix del GPS nativo continuano) e con lui l'invio che passava dalla pagina. Qui il SERVIZIO scrive il comando POSITION (0x02 + blocco da 7 byte, come `packPos` di site/telefono.html) sulla caratteristica
// dei comandi della scheda, con un suo collegamento GATT. La pagina resta proprietaria del collegamento principale (invii, eventi); questo e' un secondo client GATT dell'app verso la stessa scheda.
// Quando la pagina e' viva (ha mandato una posizione negli ultimi 8 s, `paginaHaInviato`) il servizio non manda niente: lo fa lei. Quando e' ferma, manda il servizio con le stesse regole della pagina: nuovo punto se
// ci si e' mossi di almeno 25 m o sono passati 60 s dall'ultimo mandato.
// STUDIO: compilato dalla CI, MAI provato su un telefono. Non so se Android accetti due client GATT dello stesso telefono verso la stessa scheda con questa scheda: l'esito si legge nel diario (invii nativi, riusciti, ultimo esito).
package it.iu5hju.volora3;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.UUID;

public class PosizioneBle {
    private static final UUID SERVIZIO = UUID.fromString("c49a1433-9f1b-4af8-9826-951953e47edb");
    private static final UUID COMANDI = UUID.fromString("c49a1434-9f1b-4af8-9826-951953e47edb");
    private static final long PAGINA_VIVA_MS = 8000L, OGNI_MS = 60000L, ATTESA_SCRITTURA_MS = 10000L, RICONNETTI_MS = 5000L;
    private static final double MUOVI_M = 25.0;

    // Diagnosi (letta dalla pagina con GpsTime.diagnosi)
    public static volatile int inviati = 0, riusciti = 0, errori = 0;
    public static volatile String esito = "mai";
    public static volatile long esitoMs = 0;
    public static volatile boolean armato = false;

    private static final Object L = new Object();
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static String indirizzo = "";
    private static BluetoothGatt gatt = null;
    private static BluetoothGattCharacteristic car = null;
    private static boolean connessione = false, scrittura = false, riconnessione = false;
    private static long scritturaMs = 0, paginaMs = 0, ultimoMs = 0;
    private static boolean haUltimo = false, pendente = false;
    private static double ultLat = 0, ultLon = 0, pendLat = 0, pendLon = 0;
    private static Context contesto = null;

    // La pagina dice a quale scheda e' collegata (indirizzo) e se il GPS del telefono sta guidando la posizione (attivo). attivo = false o indirizzo vuoto: si chiude tutto.
    public static void arma(Context ctx, String addr, boolean attivo) {
        synchronized (L) {
            contesto = ctx.getApplicationContext();
            if (!attivo || addr == null || addr.isEmpty()) { armato = false; indirizzo = ""; chiudiLocale(); esito = "disarmato"; esitoMs = SystemClock.elapsedRealtime(); return; }
            if (armato && addr.equals(indirizzo)) return;
            chiudiLocale();
            indirizzo = addr; armato = true; haUltimo = false; pendente = false;
            esito = "armato"; esitoMs = SystemClock.elapsedRealtime();
        }
    }

    // La pagina ha appena mandato una posizione alla scheda: e' viva, il servizio sta fermo.
    public static void paginaHaInviato() { paginaMs = SystemClock.elapsedRealtime(); }

    // Un fix del GPS del servizio.
    public static void onFix(double lat, double lon) {
        synchronized (L) {
            if (!armato) return;
            final long now = SystemClock.elapsedRealtime();
            if (paginaMs != 0 && now - paginaMs < PAGINA_VIVA_MS) return;                       // la pagina gira: manda lei
            if (haUltimo && now - ultimoMs < OGNI_MS && distanzaM(ultLat, ultLon, lat, lon) < MUOVI_M) return;       // fermo: non si ripete il punto prima del tempo
            pendLat = lat; pendLon = lon; pendente = true;
            if (scrittura && now - scritturaMs > ATTESA_SCRITTURA_MS) { scrittura = false; errori++; esito = "scrittura senza risposta"; esitoMs = now; }
            if (car != null && connessione) invia();
            else collega();
        }
    }

    public static void chiudi() { synchronized (L) { armato = false; chiudiLocale(); } }

    // ---- interno (sempre sotto il blocco L) ----
    private static void collega() {
        if (gatt != null || contesto == null || indirizzo.isEmpty()) return;
        try {
            BluetoothManager bm = (BluetoothManager) contesto.getSystemService(Context.BLUETOOTH_SERVICE);
            BluetoothAdapter ad = bm == null ? null : bm.getAdapter();
            if (ad == null || !ad.isEnabled()) { esito = "Bluetooth spento"; esitoMs = SystemClock.elapsedRealtime(); return; }
            BluetoothDevice dev = ad.getRemoteDevice(indirizzo);
            gatt = dev.connectGatt(contesto, false, cb, BluetoothDevice.TRANSPORT_LE);
            esito = "collego"; esitoMs = SystemClock.elapsedRealtime();
        } catch (SecurityException e) {
            esito = "permesso Bluetooth mancante"; esitoMs = SystemClock.elapsedRealtime();
        } catch (RuntimeException e) {
            esito = "collegamento non partito: " + e.getMessage(); esitoMs = SystemClock.elapsedRealtime();
        }
    }

    private static void chiudiLocale() {
        connessione = false; scrittura = false; car = null; pendente = false;
        BluetoothGatt g = gatt; gatt = null;
        if (g != null) { try { g.close(); } catch (RuntimeException e) { /* gia' chiuso */ } }
    }

    private static void riprova() {
        if (riconnessione) return;
        riconnessione = true;
        main.postDelayed(new Runnable() {
            @Override public void run() {
                synchronized (L) { riconnessione = false; if (armato && gatt == null && pendente) collega(); }
            }
        }, RICONNETTI_MS);
    }

    private static void invia() {
        if (scrittura || car == null || gatt == null || !pendente) return;
        final byte[] d = comando(pendLat, pendLon);
        final double la = pendLat, lo = pendLon;
        pendente = false;
        try {
            boolean ok;
            if (Build.VERSION.SDK_INT >= 33) ok = gatt.writeCharacteristic(car, d, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) == 0;
            else { car.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT); car.setValue(d); ok = gatt.writeCharacteristic(car); }
            inviati++;
            if (ok) { scrittura = true; scritturaMs = SystemClock.elapsedRealtime(); ultLat = la; ultLon = lo; }
            else { errori++; esito = "scrittura rifiutata dal telefono"; esitoMs = SystemClock.elapsedRealtime(); }
        } catch (SecurityException e) {
            errori++; esito = "permesso Bluetooth mancante"; esitoMs = SystemClock.elapsedRealtime();
        }
    }

    // POSITION: 0x02, poi il blocco da 7 byte (tipo 1 = GPS, latitudine e longitudine a 24 bit): stesso calcolo di packPos in site/telefono.html
    static byte[] comando(double lat, double lon) {
        long a = quant(lat, -90.0, 180.0), o = quant(lon, -180.0, 360.0);
        return new byte[] { 0x02, 1, (byte) (a >> 16), (byte) (a >> 8), (byte) a, (byte) (o >> 16), (byte) (o >> 8), (byte) o };
    }

    private static long quant(double v, double lo, double span) {
        long q = Math.round((v - lo) / span * 16777216.0);
        return q < 0 ? 0 : q > 16777215L ? 16777215L : q;
    }

    static double distanzaM(double la1, double lo1, double la2, double lo2) {
        double r = 6371000.0, k = Math.PI / 180.0, dla = (la2 - la1) * k, dlo = (lo2 - lo1) * k;
        double h = Math.sin(dla / 2) * Math.sin(dla / 2) + Math.cos(la1 * k) * Math.cos(la2 * k) * Math.sin(dlo / 2) * Math.sin(dlo / 2);
        return 2 * r * Math.asin(Math.min(1.0, Math.sqrt(h)));
    }

    private static final BluetoothGattCallback cb = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(BluetoothGatt g, int status, int nuovo) {
            synchronized (L) {
                if (g != gatt) { try { g.close(); } catch (RuntimeException e) { /* di un collegamento vecchio */ } return; }
                if (nuovo == BluetoothProfile.STATE_CONNECTED) {
                    connessione = true; esito = "collegato, cerco i servizi"; esitoMs = SystemClock.elapsedRealtime();
                    try { g.discoverServices(); } catch (SecurityException e) { esito = "permesso Bluetooth mancante"; }
                } else {
                    esito = "scollegato (stato " + status + ")"; esitoMs = SystemClock.elapsedRealtime();
                    chiudiLocale();
                    if (armato) riprova();
                }
            }
        }

        @Override
        public void onServicesDiscovered(BluetoothGatt g, int status) {
            synchronized (L) {
                if (g != gatt) return;
                BluetoothGattService s = status == BluetoothGatt.GATT_SUCCESS ? g.getService(SERVIZIO) : null;
                car = s == null ? null : s.getCharacteristic(COMANDI);
                if (car == null) { esito = "servizio della scheda non trovato (stato " + status + ")"; esitoMs = SystemClock.elapsedRealtime(); return; }
                esito = "pronto"; esitoMs = SystemClock.elapsedRealtime();
                invia();
            }
        }

        @Override
        public void onCharacteristicWrite(BluetoothGatt g, BluetoothGattCharacteristic c, int status) {
            synchronized (L) {
                scrittura = false;
                if (status == BluetoothGatt.GATT_SUCCESS) { riusciti++; ultimoMs = SystemClock.elapsedRealtime(); haUltimo = true; esito = "ok"; }
                else { errori++; esito = "errore GATT " + status; }
                esitoMs = SystemClock.elapsedRealtime();
                if (pendente) invia();
            }
        }
    };
}
