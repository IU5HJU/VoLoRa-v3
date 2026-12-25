// Plugin Capacitor "VoloraChat" (passo 3a, 21/12/2026): ponte fra la pagina e il servizio nativo ChatBleService.
//   permessi()  chiede Bluetooth (cerca/collega) e notifiche
//   cerca()     cerca per 6 s le schede VoLoRa V3 (filtro sul servizio GATT) e ne restituisce l'elenco {nome, addr, rssi}
//   scegli({addr, nome})  salva la scheda e avvia il servizio che la collega
//   scollega()  ferma il servizio
//   stato()     {stato, dettaglio, addr, nome, mtu, ricolleghi, etaS}
//   diario()    il diario del servizio (testo)
// Evento «stato» a ogni cambiamento. Funziona senza Internet. STUDIO: compilato dalla CI, MAI provato su un telefono.
package it.iu5hju.volora3chat;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.content.BroadcastReceiver;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.os.SystemClock;

import org.json.JSONArray;

import com.getcapacitor.JSArray;
import com.getcapacitor.JSObject;
import com.getcapacitor.PermissionState;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;
import com.getcapacitor.annotation.Permission;
import com.getcapacitor.annotation.PermissionCallback;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;

@CapacitorPlugin(name = "VoloraChat", permissions = {
    @Permission(alias = "bluetooth", strings = { "android.permission.BLUETOOTH_SCAN", "android.permission.BLUETOOTH_CONNECT" }),
    @Permission(alias = "notifiche", strings = { "android.permission.POST_NOTIFICATIONS" }),
    @Permission(alias = "microfono", strings = { "android.permission.RECORD_AUDIO" }),
    @Permission(alias = "posizione", strings = { "android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION" })
})
public class VoloraChatPlugin extends Plugin {
    private final Handler main = new Handler(Looper.getMainLooper());
    private ScanCallback scansione = null;

    private final BroadcastReceiver esitoInstalla = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, -1);
            String m = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
            ChatBleService.log("installazione: stato " + st + (m == null ? "" : " " + m));
            if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent conf = i.getParcelableExtra(Intent.EXTRA_INTENT);
                if (conf != null) {
                    // Dall'ATTIVITA' dell'app (visibile), non dal ricevitore: i limiti di Android sulle finestre aperte in secondo piano possono nasconderla (21/12/2026: la finestra di conferma non e' comparsa e serviva «Forza arresto»)
                    try {
                        if (getActivity() != null) { getActivity().startActivity(conf); ChatBleService.log("finestra di conferma di Android aperta dall'attivita'"); }
                        else { conf.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); c.startActivity(conf); ChatBleService.log("finestra di conferma di Android aperta dal ricevitore (attivita' non disponibile)"); }
                    } catch (RuntimeException x) { ChatBleService.log("finestra di conferma NON aperta: " + x); evento("errore", 0, "non riesco ad aprire la conferma di Android: " + x.getMessage()); return; }
                }
                evento("conferma", 100, "conferma l'installazione nella finestra di Android");
            } else if (st == PackageInstaller.STATUS_SUCCESS) evento("fatto", 100, "installata");
            else {
                evento("errore", 0, "Android non ha installato (stato " + st + (m == null ? "" : ": " + m) + ")");
                ChatBleService.log("installazione non riuscita o annullata: riprendo il Bluetooth");
                try { avvia(ChatBleService.ACT_AVVIA); } catch (RuntimeException x) { /* app in secondo piano */ }
            }
        }
    };

    private void evento(String fase, int percento, String msg) {
        JSObject o = new JSObject(); o.put("fase", fase); o.put("percento", percento); o.put("messaggio", msg);
        notifyListeners("aggiorna", o);
    }

    // ---- vocale (passo 4a): registrazione e riproduzione native, Codec2 1200 (VoceNativa)
    @PluginMethod
    public void microfono(PluginCall call) {
        if (getPermissionState("microfono") == PermissionState.GRANTED) { JSObject o = new JSObject(); o.put("microfono", true); call.resolve(o); return; }
        requestPermissionForAliases(new String[] { "microfono" }, call, "dopoMic");
    }

    @PermissionCallback
    private void dopoMic(PluginCall call) { JSObject o = new JSObject(); o.put("microfono", getPermissionState("microfono") == PermissionState.GRANTED); call.resolve(o); }

    @PluginMethod
    public void registra(PluginCall call) {
        if (getPermissionState("microfono") != PermissionState.GRANTED) { call.reject("permesso del microfono mancante"); return; }
        String e = VoceNativa.inizia(new VoceNativa.Livello() { @Override public void peak(double p) { JSObject o = new JSObject(); o.put("peak", p); notifyListeners("livello", o); } });
        if (e != null) { ChatBleService.log("registrazione non partita: " + e); call.reject(e); return; }
        ChatBleService.log("registrazione vocale avviata");
        call.resolve();
    }

    @PluginMethod
    public void fermaRegistra(PluginCall call) {
        boolean annulla = Boolean.TRUE.equals(call.getBoolean("annulla", false));
        VoceNativa.Risultato r = VoceNativa.ferma(annulla);
        if (r == null) { ChatBleService.log("registrazione vocale " + (annulla ? "annullata" : "vuota o troppo breve")); JSObject o = new JSObject(); o.put("vuoto", true); call.resolve(o); return; }
        ChatBleService.log("registrazione vocale: " + r.frames + " quadri, " + r.bits.length + " byte, " + (r.ms / 1000.0) + " s");
        JSObject o = new JSObject(); o.put("b64", android.util.Base64.encodeToString(r.bits, android.util.Base64.NO_WRAP)); o.put("frames", r.frames); o.put("ms", r.ms); o.put("vuoto", false);
        call.resolve(o);
    }

    @PluginMethod
    public void riproduci(PluginCall call) {
        String b64 = call.getString("b64", "");
        String e = VoceNativa.riproduci(android.util.Base64.decode(b64 == null ? "" : b64, android.util.Base64.DEFAULT), new VoceNativa.Fine() { @Override public void fine(String esito) { JSObject o = new JSObject(); o.put("esito", esito); notifyListeners("riproduzione", o); } });
        if (e != null) { ChatBleService.log("riproduzione non partita: " + e); call.reject(e); return; }
        call.resolve();
    }

    @PluginMethod
    public void fermaRiproduci(PluginCall call) { VoceNativa.fermaRiproduci(); call.resolve(); }

    // Cassetta degli arrivi (ChatInbox): la pagina li legge, li scrive nella memoria delle chat e poi li toglie
    @PluginMethod
    public void inbox(PluginCall call) {
        try { JSObject o = new JSObject(); o.put("arrivi", new JSArray(ChatInbox.elenco(getContext()).toString())); call.resolve(o); }
        catch (Exception e) { call.reject("cassetta non leggibile: " + e.getMessage()); }
    }

    @PluginMethod
    public void inboxDati(PluginCall call) {
        try {
            Integer n = call.getInt("n");
            if (n == null) { call.reject("manca n"); return; }
            JSObject o = new JSObject(); o.put("b64", android.util.Base64.encodeToString(ChatInbox.dati(getContext(), n), android.util.Base64.NO_WRAP)); call.resolve(o);
        } catch (Exception e) { call.reject("arrivo non leggibile: " + e.getMessage()); }
    }

    @PluginMethod
    public void inboxTogli(PluginCall call) {
        Integer n = call.getInt("n");
        if (n == null) { call.reject("manca n"); return; }
        ChatInbox.togli(getContext(), n);
        call.resolve();
    }

    @PluginMethod
    public void aggiorna(PluginCall call) {
        call.resolve();
        // Prima si ferma ogni servizio attivo (collegamento con la scheda, notifica, wake lock): richiesta dell'autore, 21/12/2026 («se ci sono servizi attivi l'app non si aggiorna»). La scheda NON si dimentica:
        // se l'aggiornamento non parte il servizio riprende, e dopo l'aggiornamento l'app si ricollega da sola all'apertura.
        ChatBleService.log("aggiornamento: fermo il servizio del Bluetooth");
        avvia(ChatBleService.ACT_PAUSA);
        main.postDelayed(new Runnable() { @Override public void run() {
            AggiornaApp.avvia(getContext(), new AggiornaApp.Esito() { @Override public void fase(String f, int p, String m) {
                evento(f, p, m);
                if ("errore".equals(f) || "fatto".equals(f)) { ChatBleService.log("aggiornamento: finito senza installare, riprendo il Bluetooth"); main.post(new Runnable() { @Override public void run() { try { avvia(ChatBleService.ACT_AVVIA); } catch (RuntimeException e) { /* app in secondo piano */ } } }); }
            } });
        } }, 800L);
    }

    @PluginMethod
    public void versione(PluginCall call) {
        JSObject o = new JSObject();
        try {
            PackageInfo pi = getContext().getPackageManager().getPackageInfo(getContext().getPackageName(), 0);
            o.put("nome", pi.versionName); o.put("codice", android.os.Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode);
        } catch (Exception e) { o.put("nome", "?"); o.put("codice", 0); }
        call.resolve(o);
    }

    @Override
    public void load() {
        IntentFilter fi = new IntentFilter(AggiornaApp.ACT_ESITO);
        if (android.os.Build.VERSION.SDK_INT >= 33) getContext().registerReceiver(esitoInstalla, fi, Context.RECEIVER_NOT_EXPORTED); else getContext().registerReceiver(esitoInstalla, fi);
        // Ricollegamento automatico (richiesta dell'autore, 21/12/2026): se l'ultima volta si era collegata una scheda e non si e' premuto «Scollega», all'apertura dell'app il servizio la ricollega da solo
        SharedPreferences sp = getContext().getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE);
        if (sp.getBoolean(ChatBleService.K_VOGLIO, false) && !sp.getString(ChatBleService.K_ADDR, "").isEmpty() && getPermissionState("bluetooth") == PermissionState.GRANTED) {
            ChatBleService.log("apertura dell'app: ricollego l'ultima scheda " + sp.getString(ChatBleService.K_ADDR, ""));
            try { avvia(ChatBleService.ACT_AVVIA); } catch (RuntimeException e) { ChatBleService.log("ricollegamento automatico non partito: " + e.getMessage()); }
        }
        ChatBleService.faseAscolto = new ChatBleService.FaseAscolto() {
            @Override public void fase(long id, int fase, int cur, int target, int rec, int exp, int livello, int fresco) {
                JSObject o = new JSObject(); o.put("id", id); o.put("phase", fase); o.put("cur", cur); o.put("target", target); o.put("rec", rec); o.put("exp", exp); o.put("level", livello); o.put("fresh", fresco);
                notifyListeners("fase", o);
            }
        };
        ChatBleService.invioAscolto = new ChatBleService.InvioAscolto() {
            @Override public void ev(long id, String fase, int pct, int esito, int codice, int motivo, int eta, int rung) {
                JSObject o = new JSObject(); o.put("eta", eta); o.put("rung", rung); o.put("id", id); o.put("fase", fase); o.put("pct", pct); o.put("esito", esito); o.put("codice", codice); o.put("motivo", motivo);
                notifyListeners("invio", o);
            }
        };
        ChatInbox.nuovo = new Runnable() { @Override public void run() { notifyListeners("arrivo", new JSObject()); } };
        ChatBleService.ascolto = new ChatBleService.Ascolto() {
            @Override public void stato() { notifyListeners("stato", statoObj()); }
        };
    }

    private JSObject statoObj() {
        JSObject o = new JSObject();
        o.put("stato", ChatBleService.stato);
        o.put("dettaglio", ChatBleService.dettaglio);
        o.put("addr", ChatBleService.addr);
        o.put("nome", ChatBleService.nome);
        o.put("mtu", ChatBleService.mtu);
        o.put("ricolleghi", ChatBleService.ricolleghi);
        o.put("schedaCall", ChatBleService.schedaCall);
        o.put("schedaChip", ChatBleService.schedaChip);
        o.put("modo", ChatBleService.modo); o.put("nPosTx", ChatBleService.nPosTx); o.put("nViste", ChatBleService.nViste);
        if (ChatBleService.ultMs > 0) { o.put("lat", ChatBleService.ultLat); o.put("lon", ChatBleService.ultLon); o.put("latEtaS", (android.os.SystemClock.elapsedRealtime() - ChatBleService.ultMs) / 1000); }
        o.put("rxFase", ChatBleService.rxFase); o.put("rxValore", ChatBleService.rxValore); o.put("rxDa", ChatBleService.rxDa); o.put("rxCosa", ChatBleService.rxCosa); o.put("rxT", ChatBleService.rxT);
        o.put("pendenti", ChatBleService.pendenti);
        o.put("eventi", ChatBleService.nEvt);
        o.put("ricevuti", ChatBleService.nRicevuti);
        o.put("posSorgente", ChatBleService.posSorgente);
        o.put("posLoc", ChatBleService.posLoc);
        o.put("posEtaS", ChatBleService.ultMs == 0 ? -1 : (SystemClock.elapsedRealtime() - ChatBleService.ultMs) / 1000);
        o.put("posPermesso", getPermissionState("posizione") == PermissionState.GRANTED);
        o.put("crcErrati", ChatBleService.nCrcErrati);
        o.put("etaS", ChatBleService.dal == 0 ? 0 : (SystemClock.elapsedRealtime() - ChatBleService.dal) / 1000);
        return o;
    }

    @PluginMethod
    public void permessi(PluginCall call) {
        if (getPermissionState("bluetooth") == PermissionState.GRANTED && getPermissionState("notifiche") == PermissionState.GRANTED && getPermissionState("posizione") == PermissionState.GRANTED) { risposta(call); return; }
        requestPermissionForAliases(new String[] { "bluetooth", "notifiche", "posizione" }, call, "dopoPermessi");
    }

    @PermissionCallback
    private void dopoPermessi(PluginCall call) {
        risposta(call);
        // con il permesso di posizione appena dato il servizio riparte per leggere il GPS (e prendere il tipo «posizione»)
        SharedPreferences sp = getContext().getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE);
        if (getPermissionState("posizione") == PermissionState.GRANTED && sp.getBoolean(ChatBleService.K_VOGLIO, false) && !sp.getString(ChatBleService.K_ADDR, "").isEmpty()) { try { avvia(ChatBleService.ACT_AVVIA); } catch (RuntimeException e) { /* app in secondo piano */ } }
    }

    private void risposta(PluginCall call) {
        JSObject o = new JSObject();
        o.put("bluetooth", getPermissionState("bluetooth") == PermissionState.GRANTED);
        o.put("notifiche", getPermissionState("notifiche") == PermissionState.GRANTED);
        o.put("posizione", getPermissionState("posizione") == PermissionState.GRANTED);
        call.resolve(o);
    }

    @PluginMethod
    public void stato(PluginCall call) { call.resolve(statoObj()); }

    // Una riga di comando alla scheda come sulla seriale (MODO DATI, MODO VSTD): C_CMD 0x32
    @PluginMethod
    public void comando(final PluginCall call) {
        final String t = call.getString("testo", "");
        final ChatBleService sv = ChatBleService.istanza;
        if (sv == null) { call.reject("il servizio del Bluetooth non e' attivo"); return; }
        main.post(new Runnable() { @Override public void run() { String e = sv.comando(t == null ? "" : t.trim()); if (e == null) call.resolve(); else call.reject(e); } });
    }

    // Una riga scritta dalla pagina nel diario (23/12/2026: per capire dove si ferma la preparazione di un'immagine)
    @PluginMethod
    public void diarioRiga(PluginCall call) { String t = call.getString("testo", ""); if (t != null && !t.isEmpty()) ChatBleService.log("pagina: " + (t.length() > 300 ? t.substring(0, 300) : t)); call.resolve(); }

    @PluginMethod
    public void diarioSvuota(PluginCall call) { ChatBleService.svuotaDiario(); call.resolve(); }

    @PluginMethod
    public void diario(PluginCall call) {
        JSObject o = new JSObject();
        String cr = ChatBleService.ultimoCrash(getContext());
        o.put("testo", (cr.isEmpty() ? "" : "=== ULTIMO CRASH ===\n" + cr + "\n=== fine crash ===\n") + ChatBleService.diarioTesto());
        call.resolve(o);
    }

    /** «Internet» della mappa (25/12/2026): scarica il file di stato pubblico del reflector (/status.json). La fa l'app e non la pagina: la porta pubblica non manda CORS e puo' essere http. Un solo GET, 8 s, al massimo 2 MB. */
    @PluginMethod
    public void reflector(final PluginCall call) {
        final String url = call.getString("url", "");
        new Thread(new Runnable() { @Override public void run() {
            java.net.HttpURLConnection c = null;
            try {
                java.net.URL u = new java.net.URL(url);
                if (!"https".equals(u.getProtocol()) && !"http".equals(u.getProtocol())) { call.reject("indirizzo non valido"); return; }
                c = (java.net.HttpURLConnection) u.openConnection();
                c.setConnectTimeout(8000); c.setReadTimeout(8000); c.setRequestProperty("Accept", "application/json"); c.setInstanceFollowRedirects(true);
                int code = c.getResponseCode();
                if (code != 200) { call.reject("risposta " + code); return; }
                java.io.InputStream in = c.getInputStream(); java.io.ByteArrayOutputStream bo = new java.io.ByteArrayOutputStream(); byte[] b = new byte[8192]; int n;
                while ((n = in.read(b)) > 0) { bo.write(b, 0, n); if (bo.size() > 2 * 1024 * 1024) { call.reject("risposta troppo grande"); return; } }
                JSObject o = new JSObject(); o.put("testo", bo.toString("UTF-8")); call.resolve(o);
            } catch (Exception e) { call.reject("nessuna rete o reflector non raggiungibile"); }
            finally { if (c != null) c.disconnect(); }
        } }).start();
    }
    @PluginMethod
    public void nodi(PluginCall call) { JSObject o = new JSObject(); o.put("testo", ChatBleService.nodiTesto()); call.resolve(o); }
    @PluginMethod
    public void puntiTx(PluginCall call) { JSObject o = new JSObject(); o.put("testo", ChatBleService.puntiTxTesto()); call.resolve(o); }

    @PluginMethod
    public void telFatti(PluginCall call) { JSObject o = new JSObject(); o.put("ids", ChatBleService.telFattiPrendi()); call.resolve(o); }

    @PluginMethod
    public void viste(PluginCall call) { JSObject o = new JSObject(); o.put("testo", ChatBleService.visteTesto()); call.resolve(o); }

    @PluginMethod
    public void puntiTxSvuota(PluginCall call) { ChatBleService.puntiTxSvuota(); call.resolve(new JSObject()); }

    @PluginMethod
    public void cerca(final PluginCall call) {
        if (getPermissionState("bluetooth") != PermissionState.GRANTED) { call.reject("permesso Bluetooth mancante"); return; }
        if (scansione != null) { call.reject("ricerca gia' in corso"); return; }
        BluetoothManager bm = (BluetoothManager) getContext().getSystemService(Context.BLUETOOTH_SERVICE);
        BluetoothAdapter ad = bm == null ? null : bm.getAdapter();
        if (ad == null || !ad.isEnabled()) { call.reject("Bluetooth spento"); return; }
        final BluetoothLeScanner sc = ad.getBluetoothLeScanner();
        if (sc == null) { call.reject("ricerca non disponibile"); return; }
        final Map<String, JSObject> trovate = new LinkedHashMap<String, JSObject>();
        scansione = new ScanCallback() {
            @Override public void onScanResult(int tipo, ScanResult r) {
                BluetoothDevice d = r.getDevice();
                String n = r.getScanRecord() != null && r.getScanRecord().getDeviceName() != null ? r.getScanRecord().getDeviceName() : "";
                if (n.isEmpty()) { try { n = d.getName() == null ? "" : d.getName(); } catch (SecurityException e) { n = ""; } }
                JSObject o = new JSObject();
                o.put("addr", d.getAddress()); o.put("nome", n); o.put("rssi", r.getRssi());
                trovate.put(d.getAddress(), o);
            }
            @Override public void onScanFailed(int codice) { ChatBleService.log("ricerca fallita, codice " + codice); }
        };
        try {
            ArrayList<ScanFilter> filtri = new ArrayList<ScanFilter>();
            filtri.add(new ScanFilter.Builder().setServiceUuid(new ParcelUuid(ChatBleService.SERVIZIO)).build());
            sc.startScan(filtri, new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scansione);
            ChatBleService.log("ricerca schede avviata (6 s)");
        } catch (SecurityException e) { scansione = null; call.reject("permesso Bluetooth mancante"); return; }
        main.postDelayed(new Runnable() {
            @Override public void run() {
                try { sc.stopScan(scansione); } catch (RuntimeException e) { /* gia' fermata */ }
                scansione = null;
                JSArray a = new JSArray();
                for (JSObject o : trovate.values()) a.put(o);
                ChatBleService.log("ricerca finita: " + trovate.size() + " schede");
                JSObject r = new JSObject(); r.put("schede", a);
                call.resolve(r);
            }
        }, 6000L);
    }

    @PluginMethod
    public void scegli(PluginCall call) {
        String addr = call.getString("addr", "");
        if (addr == null || !addr.matches("([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}")) { call.reject("indirizzo non valido"); return; }
        String nome = call.getString("nome", "");
        SharedPreferences sp = getContext().getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE);
        sp.edit().putString(ChatBleService.K_ADDR, addr.toUpperCase()).putString(ChatBleService.K_NOME, nome == null ? "" : nome).apply();
        ChatBleService.addr = addr.toUpperCase(); ChatBleService.nome = nome == null ? "" : nome;
        ChatBleService.log("scheda scelta: " + ChatBleService.addr + " " + ChatBleService.nome);
        avvia(ChatBleService.ACT_AVVIA);
        call.resolve(statoObj());
    }

    // Invio di un testo (3c1): {id, dest, testo}. Risponde subito; l'esito arriva con l'evento «invio» {id, fase, pct, esito, codice, motivo}
    @PluginMethod
    public void invia(final PluginCall call) {
        // NON call.getLong: per un numero JSON piccolo (Integer) ritorna null e l'invio veniva rifiutato in silenzio (diario del 21/12/2026: «la pagina non ha mandato l'id del messaggio»)
        final long idv = call.getData().optLong("id", -1); final Long id = idv >= 0 && call.getData().has("id") ? Long.valueOf(idv) : null; final String dest = call.getString("dest", ""), testo = call.getString("testo", "");
        if (id == null) { ChatBleService.log("invio: la pagina non ha mandato l'id del messaggio"); call.reject("manca id"); return; }
        final boolean msgFlag = call.getBoolean("msg", false), mc = call.getBoolean("meshcom", false); final String viaNodo = call.getString("via", "");      // msg: messaggio corto (C_MSG_SEND); meshcom: modo compatibile MeshCom
        final String b64 = call.getString("b64", ""); final int kind = call.getInt("kind", 0), w = call.getInt("w", 0), h = call.getInt("h", 0);
        final int[] ends;
        {
            JSArray ar = call.getArray("ends");
            int n = ar == null ? 0 : Math.min(8, ar.length());
            ends = new int[n];
            for (int i = 0; i < n; i++) { try { ends[i] = ar.getInt(i); } catch (Exception x) { ends[i] = 0; } }
        }
        final ChatBleService sv = ChatBleService.istanza;
        if (sv == null) { ChatBleService.log("invio: il servizio del Bluetooth non e' attivo (istanza nulla)"); call.reject("il servizio del Bluetooth non e' attivo"); return; }
        main.post(new Runnable() { @Override public void run() {
            String e;
            try {
                String d2 = dest == null ? "" : dest.toUpperCase();
                if (b64 != null && !b64.isEmpty()) e = sv.inviaOggetto(id, d2, kind, android.util.Base64.decode(b64, android.util.Base64.DEFAULT), w, h, ends);
                else if (msgFlag) e = sv.inviaMsg(id, d2, (testo == null ? "" : testo).getBytes(java.nio.charset.StandardCharsets.UTF_8), mc, viaNodo == null ? "" : viaNodo.toUpperCase());
                else e = sv.invia(id, d2, (testo == null ? "" : testo).getBytes(java.nio.charset.StandardCharsets.UTF_8));
            } catch (RuntimeException x) { e = "errore: " + x; }
            if (e == null) call.resolve(); else call.reject(e);
        } });
    }

    // Locatore di riserva (6 caratteri, per esempio JN53ml): si salva nelle impostazioni e il servizio lo manda alla scheda quando il GPS del telefono non da' un fix
    @PluginMethod
    public void locatore(PluginCall call) {
        String l = call.getString("loc", "");
        l = l == null ? "" : l.trim();
        if (!l.isEmpty() && !l.matches("[A-Ra-r]{2}[0-9]{2}[A-Xa-x]{2}")) { call.reject("locatore non valido: due lettere, due cifre, due lettere (per esempio JN53ml)"); return; }
        if (!l.isEmpty()) l = l.substring(0, 2).toUpperCase() + l.substring(2, 4) + l.substring(4).toLowerCase();
        getContext().getSharedPreferences(ChatBleService.PREFS, Context.MODE_PRIVATE).edit().putString("loc", l).commit();
        ChatBleService.posLoc = l;
        ChatBleService.log("locatore di riserva: " + (l.isEmpty() ? "tolto" : l));
        call.resolve(statoObj());
    }

    @PluginMethod
    public void annulla(final PluginCall call) {
        final ChatBleService sv = ChatBleService.istanza;
        if (sv == null) { call.resolve(); return; }
        main.post(new Runnable() { @Override public void run() { try { sv.annulla(); } catch (RuntimeException e) { /* niente da annullare */ } call.resolve(); } });
    }

    @PluginMethod
    public void scollega(PluginCall call) {
        avvia(ChatBleService.ACT_FERMA);
        call.resolve(statoObj());
    }

    // «Esci»: ferma il collegamento, chiude l'app e ne uccide il processo
    @PluginMethod
    public void esci(PluginCall call) {
        call.resolve();
        avvia(ChatBleService.ACT_ESCI);                       // il servizio si ferma e chiude il processo
        main.postDelayed(new Runnable() { @Override public void run() {
            try { getActivity().finishAndRemoveTask(); } catch (RuntimeException e) { /* gia' chiusa */ }
            main.postDelayed(new Runnable() { @Override public void run() { android.os.Process.killProcess(android.os.Process.myPid()); } }, 400L);
        } }, 300L);
    }

    private void avvia(String azione) {
        Intent i = new Intent(getContext(), ChatBleService.class).setAction(azione);
        if (android.os.Build.VERSION.SDK_INT >= 26) getContext().startForegroundService(i); else getContext().startService(i);
    }
}
