// Plugin Capacitor "GpsTime" (30/11/2026): l'ora UTC del fix GPS del telefono con la sua ETA' misurata sul tempo monotono di Android, cosi' l'ora attuale e'
//   utc_ora = utcMs + ageMs
// senza dipendere dall'orologio di sistema del telefono (che potrebbe essere sbagliato). La pagina la manda alla scheda con C_TIME (sorgente 2).
// Il permesso di posizione si chiede in anticipo con richiediPermessi (insieme al Bluetooth); qui si controlla soltanto. STUDIO: mai provato su un telefono.
package it.iu5hju.volora3;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import androidx.core.content.ContextCompat;

import java.util.ArrayList;
import java.util.List;

import com.getcapacitor.JSObject;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PermissionState;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;
import com.getcapacitor.annotation.Permission;
import com.getcapacitor.annotation.PermissionCallback;

// I permessi dell'app si chiedono TUTTI INSIEME alla prima ricerca della scheda (richiediPermessi, chiamata da ble-shim.js): Bluetooth (cercare e collegarsi, Android 12 e successivi) e posizione (il GPS del
// telefono per la posizione e l'ora). Prima Android li chiedeva in momenti diversi: la posizione al collegamento Bluetooth e di nuovo al pulsante GPS. Con la posizione gia' concessa il WebView non
// chiede piu' nulla alla pagina (Capacitor risponde da solo a onGeolocationPermissionsShowPrompt).
@CapacitorPlugin(name = "GpsTime", permissions = {
    @Permission(alias = "posizione", strings = { Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION }),
    @Permission(alias = "bluetooth", strings = { "android.permission.BLUETOOTH_SCAN", "android.permission.BLUETOOTH_CONNECT" }),
    @Permission(alias = "notifiche", strings = { "android.permission.POST_NOTIFICATIONS" })
})
public class GpsTimePlugin extends Plugin {
    private static GpsTimePlugin istanza = null;

    @Override
    public void load() {
        istanza = this;
    }

    // Un fix del servizio «posizione attiva» (PosizioneService) alla pagina: evento «posizione» { lat, lon, acc, t }. Senza pagina collegata (plugin non caricato) non fa nulla.
    public static void fix(double lat, double lon, float acc, long t) {
        GpsTimePlugin p = istanza;
        if (p == null) return;
        JSObject o = new JSObject();
        o.put("lat", lat);
        o.put("lon", lon);
        o.put("acc", (double) acc);
        o.put("t", t);
        o.put("em", System.currentTimeMillis());          // quando il servizio l'ha emesso (ora del telefono): la pagina scarta i fix consegnati dopo un congelamento
        p.notifyListeners("posizione", o);
    }

    private static final long MAX_AGE_MS = 2000;        // un fix piu' vecchio di 2 s non si usa
    private static final long TIMEOUT_MS = 10000;       // attesa massima di un fix nuovo

    @PluginMethod
    public void richiediPermessi(final PluginCall call) {
        final List<String> da = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 31 && getPermissionState("bluetooth") != PermissionState.GRANTED) da.add("bluetooth");     // prima di Android 12 il Bluetooth non ha permessi a parte (serve la posizione)
        if (getPermissionState("posizione") != PermissionState.GRANTED) da.add("posizione");
        if (Build.VERSION.SDK_INT >= 33 && getPermissionState("notifiche") != PermissionState.GRANTED) da.add("notifiche");     // la notifica fissa del servizio «posizione attiva» (senza, il servizio gira lo stesso ma non si vede)
        if (da.isEmpty()) { risposta(call); return; }
        requestPermissionForAliases(da.toArray(new String[0]), call, "permessiConcessi");
    }

    @PermissionCallback
    private void permessiConcessi(PluginCall call) {
        risposta(call);
    }

    private void risposta(PluginCall call) {
        JSObject o = new JSObject();
        o.put("bluetooth", Build.VERSION.SDK_INT < 31 || getPermissionState("bluetooth") == PermissionState.GRANTED);
        o.put("posizione", getPermissionState("posizione") == PermissionState.GRANTED);
        call.resolve(o);
    }

    // Servizio in primo piano (PosizioneService): tiene l'app viva a schermo spento mentre il GPS del telefono segue il movimento.
    @PluginMethod
    public void servizioAvvia(final PluginCall call) {
        final Context ctx = getContext();
        try {
            ContextCompat.startForegroundService(ctx, new android.content.Intent(ctx, PosizioneService.class));
            call.resolve();
        } catch (Exception e) {
            call.reject("servizio non avviato: " + e.getMessage());
        }
    }

    // Notifica del sistema (14/12/2026): l'avviso del nodo e l'arrivo di un'immagine si sentono e si vedono anche se la pagina e' in fondo o l'app e' in secondo piano. Suono e vibrazione di sistema; un tocco riapre l'app.
    @PluginMethod
    public void notifica(final PluginCall call) {
        final Context ctx = getContext();
        try {
            NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm == null) { call.reject("notifiche non disponibili"); return; }
            if (Build.VERSION.SDK_INT >= 26) {
                NotificationChannel ch = new NotificationChannel("volora_avvisi", "Avvisi e ricezioni", NotificationManager.IMPORTANCE_HIGH);
                ch.enableVibration(true);
                nm.createNotificationChannel(ch);
            }
            Intent apri = ctx.getPackageManager().getLaunchIntentForPackage(ctx.getPackageName());
            PendingIntent pi = apri == null ? null : PendingIntent.getActivity(ctx, 0, apri, PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0));
            Notification.Builder b = Build.VERSION.SDK_INT >= 26 ? new Notification.Builder(ctx, "volora_avvisi") : new Notification.Builder(ctx).setPriority(Notification.PRIORITY_HIGH).setDefaults(Notification.DEFAULT_ALL);
            b.setContentTitle(call.getString("titolo", "VoLoRa")).setContentText(call.getString("testo", "")).setSmallIcon(android.R.drawable.ic_dialog_info).setAutoCancel(true);
            if (pi != null) b.setContentIntent(pi);
            nm.notify((int) (System.currentTimeMillis() & 0x7fffffff), b.build());
            call.resolve();
        } catch (Exception e) {
            call.reject("notifica non riuscita: " + e.getMessage());
        }
    }

    // Diagnosi del servizio «posizione attiva»: vivo o fermo, quanti fix ha avuto, quanto tempo fa l'ultimo (-1 = mai).
    @PluginMethod
    public void diagnosi(final PluginCall call) {
        JSObject o = new JSObject();
        o.put("servizio", PosizioneService.attivo);
        o.put("fix", PosizioneService.nFix);
        long u = PosizioneService.ultimoFix;
        o.put("ultimoFa", u == 0 ? -1 : SystemClock.elapsedRealtime() - u);
        o.put("nativoArmato", PosizioneBle.armato);
        o.put("nativoInviati", PosizioneBle.inviati);
        o.put("nativoRiusciti", PosizioneBle.riusciti);
        o.put("nativoErrori", PosizioneBle.errori);
        o.put("nativoEsito", PosizioneBle.esito);
        o.put("nativoEsitoFa", PosizioneBle.esitoMs == 0 ? -1 : SystemClock.elapsedRealtime() - PosizioneBle.esitoMs);
        call.resolve(o);
    }

    // La pagina dice al servizio a quale scheda e' collegata (indirizzo Bluetooth) e se il GPS guida la posizione: da qui, quando la pagina e' ferma (schermo spento), la posizione alla scheda la manda il servizio (PosizioneBle).
    @PluginMethod
    public void posizioneNativa(final PluginCall call) {
        PosizioneBle.arma(getContext(), call.getString("indirizzo", ""), Boolean.TRUE.equals(call.getBoolean("attivo", false)));
        call.resolve();
    }

    // La pagina ha appena mandato una posizione alla scheda: e' viva, il servizio sta fermo.
    @PluginMethod
    public void posizioneInviata(final PluginCall call) {
        PosizioneBle.paginaHaInviato();
        call.resolve();
    }

    @PluginMethod
    public void servizioFerma(final PluginCall call) {
        final Context ctx = getContext();
        ctx.stopService(new android.content.Intent(ctx, PosizioneService.class));
        call.resolve();
    }

    @PluginMethod
    public void get(final PluginCall call) {
        final Context ctx = getContext();
        if (ContextCompat.checkSelfPermission(ctx, Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) {
            call.reject("permesso di posizione non concesso");
            return;
        }
        final LocationManager lm = (LocationManager) ctx.getSystemService(Context.LOCATION_SERVICE);
        if (lm == null || !lm.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
            call.reject("GPS spento");
            return;
        }
        try {
            final Location last = lm.getLastKnownLocation(LocationManager.GPS_PROVIDER);
            if (last != null && ageMs(last) <= MAX_AGE_MS) {
                resolveWith(call, last);
                return;
            }
        } catch (SecurityException e) {
            call.reject("permesso di posizione non concesso");
            return;
        }
        final Handler handler = new Handler(Looper.getMainLooper());
        final boolean[] done = {false};
        final LocationListener listener = new LocationListener() {
            @Override
            public void onLocationChanged(Location location) {
                if (done[0]) return;
                done[0] = true;
                lm.removeUpdates(this);
                resolveWith(call, location);
            }

            @Override
            public void onStatusChanged(String provider, int status, Bundle extras) { }

            @Override
            public void onProviderEnabled(String provider) { }

            @Override
            public void onProviderDisabled(String provider) { }
        };
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (done[0]) return;
                done[0] = true;
                lm.removeUpdates(listener);
                call.reject("nessun fix GPS entro 10 secondi");
            }
        }, TIMEOUT_MS);
        try {
            lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, 1000L, 0f, listener, Looper.getMainLooper());
        } catch (SecurityException e) {
            done[0] = true;
            call.reject("permesso di posizione non concesso");
        }
    }

    private static long ageMs(Location l) {
        return (SystemClock.elapsedRealtimeNanos() - l.getElapsedRealtimeNanos()) / 1000000L;
    }

    private static void resolveWith(PluginCall call, Location l) {
        JSObject o = new JSObject();
        o.put("utcMs", l.getTime());           // ora UTC del fix (ms Unix)
        o.put("ageMs", ageMs(l));              // quanto e' vecchio il fix adesso, sul tempo monotono
        call.resolve(o);
    }
}
