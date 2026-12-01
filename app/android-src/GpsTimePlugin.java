// Plugin Capacitor "GpsTime" (30/11/2026): l'ora UTC del fix GPS del telefono con la sua ETA' misurata sul tempo monotono di Android, cosi' l'ora attuale e'
//   utc_ora = utcMs + ageMs
// senza dipendere dall'orologio di sistema del telefono (che potrebbe essere sbagliato). La pagina la manda alla scheda con C_TIME (sorgente 2).
// Il permesso di posizione lo ha gia' chiesto la pagina (pulsante GPS); qui si controlla soltanto. STUDIO: mai provato su un telefono.
package it.iu5hju.volora3;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import androidx.core.content.ContextCompat;

import com.getcapacitor.JSObject;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;

@CapacitorPlugin(name = "GpsTime")
public class GpsTimePlugin extends Plugin {
    private static final long MAX_AGE_MS = 2000;        // un fix piu' vecchio di 2 s non si usa
    private static final long TIMEOUT_MS = 10000;       // attesa massima di un fix nuovo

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
