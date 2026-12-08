// Web Bluetooth per la pagina del telefono dentro l'app Android.
// Il WebView di Android non ha navigator.bluetooth: questo strato offre alla pagina (site/telefono.html, che non cambia) la parte di Web Bluetooth che usa,
// appoggiandosi al plugin @capacitor-community/bluetooth-le (BleClient). Nessuna dipendenza: si prova con un BleClient finto (tests/page/run_app_shim.js).
// STUDIO: mai eseguito su un telefono.
(function (root) {
  'use strict';
  function toView(v) {                                    // la pagina scrive Uint8Array, il plugin vuole DataView
    if (v instanceof DataView) return v;
    const u = v instanceof Uint8Array ? v : new Uint8Array(v.buffer ? v.buffer : v);
    return new DataView(u.buffer, u.byteOffset, u.byteLength);
  }

  function installShim(BleClient, win) {
    win = win || root;
    let initialized = false;
    const init = async () => {
      if (initialized) return;
      // un'unica richiesta di permessi per tutto (Bluetooth e posizione): app/android-src/GpsTimePlugin.java, richiediPermessi. Senza il plugin (prove sul PC) si va avanti.
      if (typeof win.__permessi === 'function') { try { await win.__permessi(); } catch (e) { /* si prova lo stesso: il plugin Bluetooth chiede quello che manca */ } }
      await BleClient.initialize({ androidNeverForLocation: true });
      initialized = true;
    };

    // L'abbinamento (codice a 6 cifre) al PRIMO collegamento: Android mostra la finestra del codice e l'utente ci mette qualche secondo. Prima si andava avanti subito e la prima scrittura cifrata falliva
    // («Writing characteristic failed with status code 201»); il secondo tentativo riusciva perche' l'abbinamento nel frattempo era finito. Ora si aspetta che la scheda risulti abbinata (fino a 45 s) e
    // le scritture che falliscono per l'autenticazione si ritentano da sole.
    const sleep = ms => new Promise(r => setTimeout(r, win.__shimFast ? 5 : ms));
    async function ensureBonded(deviceId) {
      if (!BleClient.isBonded || !BleClient.createBond) return;
      if (await BleClient.isBonded(deviceId)) return;
      try { await BleClient.createBond(deviceId); } catch (e) { /* si aspetta lo stesso */ }
      const t0 = Date.now();
      while (Date.now() - t0 < 45000) { if (await BleClient.isBonded(deviceId)) return; await sleep(500); }
    }
    const AUTH_ERR = /status code|characteristic|authenticat|encrypt|bond|insufficient/i;
    async function withRetry(deviceId, fn) {
      for (let i = 0; ; i++) {
        try { return await fn(); } catch (e) {
          if (i >= 3 || !AUTH_ERR.test(String((e && e.message) || e))) throw e;
          try { await ensureBonded(deviceId); } catch (e2) { /* si ritenta */ }
          await sleep(1200);
        }
      }
    }

    function makeChar(deviceId, service, uuid) {
      const ch = { uuid, properties: {}, _l: [], _on: false };
      ch.addEventListener = (type, f) => { if (type === 'characteristicvaluechanged') ch._l.push(f); };
      ch.startNotifications = async () => {
        if (!ch._on) {
          ch._on = true;
          await withRetry(deviceId, () => BleClient.startNotifications(deviceId, service, uuid, value => { for (const f of ch._l) f({ target: { value } }); }));
        }
        return ch;
      };
      ch.writeValue = async v => { await withRetry(deviceId, () => BleClient.write(deviceId, service, uuid, toView(v))); };
      ch.writeValueWithoutResponse = async v => { await withRetry(deviceId, () => BleClient.writeWithoutResponse(deviceId, service, uuid, toView(v))); };
      return ch;
    }

    function makeDevice(d) {
      const listeners = [];
      const dev = { id: d.deviceId, name: d.name || 'VoLoRa-V3', gatt: { connected: false } };
      dev.gatt.device = dev;
      dev.addEventListener = (type, f) => { if (type === 'gattserverdisconnected') listeners.push(f); };
      const server = { device: dev, connected: false };
      server.getPrimaryService = async service => ({ getCharacteristic: async uuid => makeChar(d.deviceId, service, uuid) });
      dev.gatt.connect = async () => {
        await BleClient.connect(d.deviceId, () => {       // la scheda e' sparita o ha chiuso
          dev.gatt.connected = false; server.connected = false;
          for (const f of listeners) f({ target: dev });
        });
        // la caratteristica e' cifrata (codice a 6 cifre): si chiede l'accoppiamento subito, cosi' la finestra di Android compare qui e non a meta' di una scrittura
        try { await ensureBonded(d.deviceId); } catch (e) { /* si prova lo stesso */ }
        // la dimensione dei pacchetti dipende dall'MTU negoziato (il plugin ne chiede 512, la scheda ne da' 185): la pagina non deve scrivere oltre MTU-3 byte per volta
        try { dev.mtu = await BleClient.getMtu(d.deviceId); } catch (e) { dev.mtu = 0; }
        try { if (BleClient.requestConnectionPriority) await BleClient.requestConnectionPriority(d.deviceId, 1); } catch (e) { /* solo Android: non e' grave */ }       // 1 = alta priorita': intervalli brevi, piu' pacchetti al secondo
        dev.gatt.connected = true; server.connected = true;
        return Object.assign(server, { getPrimaryService: server.getPrimaryService });
      };
      dev.gatt.disconnect = () => { dev.gatt.connected = false; server.connected = false; BleClient.disconnect(d.deviceId).catch(() => {}); };
      return dev;
    }

    const bluetooth = {
      getAvailability: async () => { try { await init(); return true; } catch (e) { return false; } },
      requestDevice: async opts => {
        await init();
        const services = [];
        for (const f of (opts && opts.filters) || []) for (const s of f.services || []) services.push(s);
        const d = await BleClient.requestDevice({ services });          // il selettore di Android: elenca solo le schede VoLoRa-V3
        return makeDevice(d);
      }
    };
    Object.defineProperty(win.navigator, 'bluetooth', { value: bluetooth, configurable: true });
    return bluetooth;
  }

  root.VolShim = { installShim };
})(typeof window !== 'undefined' ? window : globalThis);
