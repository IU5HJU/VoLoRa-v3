// Servizio in primo piano "posizione attiva" (12/12/2026, decisione dell'autore: l'app segue il GPS anche a schermo spento).
// Non fa nulla da solo: tiene vivo il processo dell'app (e con lui la pagina, il GPS del telefono e il collegamento Bluetooth con la scheda) mostrando una notifica fissa.
// Si avvia e si ferma dalla pagina (GpsTimePlugin: servizioAvvia, servizioFerma). STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

public class PosizioneService extends Service {
    private static final String CANALE = "volora_posizione";
    private static final int ID = 3201;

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
        return START_NOT_STICKY;      // se Android lo ferma, la pagina non c'e' piu': non si riparte da soli
    }

    @Override
    public void onDestroy() {
        stopForeground(true);
        super.onDestroy();
    }
}
