// Servizio in primo piano "posizione attiva" (12/12/2026, decisione dell'autore: l'app segue il GPS anche a schermo spento).
// Non fa nulla da solo: tiene vivo il processo dell'app (e con lui la pagina, il GPS del telefono e il collegamento Bluetooth con la scheda) mostrando una notifica fissa.
// Si avvia e si ferma dalla pagina (GpsTimePlugin: servizioAvvia, servizioFerma). STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;

public class PosizioneService extends Service {
    private static final String CANALE = "volora_posizione";
    private static final int ID = 3201;
    private LocationManager lm = null;
    private PowerManager.WakeLock wl = null;       // CPU sveglia finche' il servizio e' acceso (18/12/2026): il GPS e l'invio nativo alla scheda non devono dormire a schermo spento
    // Diagnosi (17/12/2026, docs/app-sfondo-gps-v3.md): servizio vivo? quanti fix nativi, quando l'ultimo (tempo monotono di Android)
    public static volatile boolean attivo = false;
    public static volatile int nFix = 0;
    public static volatile long ultimoFix = 0;

    // Il GPS lo legge il SERVIZIO, non la pagina (15/12/2026): con lo schermo spento il WebView considera la pagina nascosta e ferma navigator.geolocation (la posizione si fermava quando si spegneva il telefono).
    // Ogni fix va alla pagina con l'evento «posizione» del plugin GpsTime (la pagina continua a girare in secondo piano: KeepRunning).
    private final LocationListener ascolto = new LocationListener() {
        @Override
        public void onLocationChanged(Location l) {
            nFix++;
            ultimoFix = android.os.SystemClock.elapsedRealtime();
            PosizioneBle.onFix(l.getLatitude(), l.getLongitude());                      // a pagina ferma manda il servizio (PosizioneBle)
            GpsTimePlugin.fix(l.getLatitude(), l.getLongitude(), l.getAccuracy(), l.getTime());
        }

        @Override
        public void onProviderEnabled(String p) { }

        @Override
        public void onProviderDisabled(String p) { }

        @Override
        public void onStatusChanged(String p, int s, Bundle e) { }
    };

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            if (nm != null) nm.createNotificationChannel(new NotificationChannel(CANALE, "Posizione e scheda", NotificationManager.IMPORTANCE_LOW));
            b = new Notification.Builder(this, CANALE);
        } else {
            b = new Notification.Builder(this);
        }
        b.setContentTitle("VoLoRa: posizione attiva")
         .setContentText("Il GPS del telefono aggiorna la posizione della scheda")
         .setSmallIcon(android.R.drawable.ic_menu_mylocation)
         .setOngoing(true);
        Notification n = b.build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION);
        else startForeground(ID, n);
        attivo = true;
        if (wl == null) {
            try {
                PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
                if (pm != null) { wl = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "volora:posizione"); wl.setReferenceCounted(false); wl.acquire(); }
            } catch (RuntimeException e) {
                wl = null;
            }
        }
        if (lm == null && checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED) {
            try {
                lm = (LocationManager) getSystemService(LOCATION_SERVICE);
                if (lm != null && lm.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
                    lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, 3000L, 0f, ascolto, Looper.getMainLooper());
                    Location ultimo = lm.getLastKnownLocation(LocationManager.GPS_PROVIDER);
                    if (ultimo != null && System.currentTimeMillis() - ultimo.getTime() < 30000L) GpsTimePlugin.fix(ultimo.getLatitude(), ultimo.getLongitude(), ultimo.getAccuracy(), ultimo.getTime());
                }
            } catch (SecurityException e) {
                lm = null;
            }
        }
        return START_NOT_STICKY;      // se Android lo ferma, la pagina non c'e' piu': non si riparte da soli
    }

    @Override
    public void onDestroy() {
        attivo = false;
        PosizioneBle.chiudi();
        if (wl != null) { try { if (wl.isHeld()) wl.release(); } catch (RuntimeException e) { /* gia' rilasciato */ } wl = null; }
        if (lm != null) { try { lm.removeUpdates(ascolto); } catch (SecurityException e) { /* gia' tolto */ } lm = null; }
        stopForeground(true);
        super.onDestroy();
    }
}
