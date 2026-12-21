// Attivita' di VoLoRa Chat: come quella generata da `npx cap add android`, piu' la registrazione del plugin VoloraChat (Bluetooth nativo). Vedi scripts/patch-android.py.
package it.iu5hju.volora3chat;

import android.os.Bundle;

import com.getcapacitor.BridgeActivity;

public class MainActivity extends BridgeActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        ChatBleService.installaCrashLog(this);
        registerPlugin(VoloraChatPlugin.class);
        super.onCreate(savedInstanceState);
    }
}
