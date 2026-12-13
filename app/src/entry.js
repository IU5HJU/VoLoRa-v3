// Punto d'ingresso dell'app: collega il plugin Bluetooth LE alla pagina (ble-shim.js) e il plugin dello schermo acceso.
import { registerPlugin } from '@capacitor/core';
import { BleClient } from '@capacitor-community/bluetooth-le';
import { KeepAwake } from '@capacitor-community/keep-awake';
import './ble-shim.js';

window.VolShim.installShim(BleClient, window);
// durante un invio lungo lo schermo non si spegne (un collegamento che cade per 60 s fa fallire l'invio)
window.__keepAwake = async on => { try { if (on) await KeepAwake.keepAwake(); else await KeepAwake.allowSleep(); } catch (e) { /* il plugin puo' rifiutare */ } };
// Ora del fix GPS del telefono (plugin nativo GpsTime, android-src/GpsTimePlugin.java): { utcMs, ageMs } con l'eta' del fix misurata sul tempo monotono di Android.
// La pagina la usa come sorgente "GPS del telefono" dell'orologio della scheda. Se il plugin non c'e' o il GPS non ha un fix la chiamata fallisce e la pagina manda l'ora di sistema.
const GpsTime = registerPlugin('GpsTime');
window.__gpsTime = () => GpsTime.get();
// Tutti i permessi insieme alla prima ricerca della scheda (Bluetooth e posizione): una sola serie di richieste invece di due momenti diversi.
window.__permessi = () => GpsTime.richiediPermessi();
// Servizio in primo piano «posizione attiva»: la pagina lo accende quando il GPS del telefono segue il movimento e lo spegne quando smette (android-src/PosizioneService.java). Se non parte, la pagina resta a schermo acceso.
window.__posServizio = async on => { try { if (on) await GpsTime.servizioAvvia(); else await GpsTime.servizioFerma(); } catch (e) { /* senza servizio la pagina funziona lo stesso, con lo schermo acceso */ } };
// Notifica del sistema (android-src/GpsTimePlugin.java, notifica): l'avviso del nodo e l'arrivo di un'immagine, anche con l'app in secondo piano.
window.__notifica = (titolo, testo) => { GpsTime.notifica({ titolo, testo }).catch(() => { /* senza permesso la pagina ha comunque riquadro, suono e vibrazione */ }); };
