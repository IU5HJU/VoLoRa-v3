// Attivita' dell'app: come quella generata da `npx cap add android`, piu' la registrazione del plugin GpsTime (ora del fix GPS). Vedi scripts/patch-android.py.
package it.iu5hju.volora3;

import android.os.Bundle;

import com.getcapacitor.BridgeActivity;

public class MainActivity extends BridgeActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        registerPlugin(GpsTimePlugin.class);
        super.onCreate(savedInstanceState);
    }
}
