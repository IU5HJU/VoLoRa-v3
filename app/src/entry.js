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
// Posizione dal servizio nativo (15/12/2026): il WebView a schermo spento ferma navigator.geolocation, quindi il GPS lo legge il servizio in primo piano e manda alla pagina l'evento «posizione».
// `onFix({ lat, lon, acc, t })`; ritorna la funzione che ferma tutto, o null se il plugin non c'e' (allora la pagina usa il GPS del WebView).
window.__posNativa = async onFix => {
  try {
    const h = await GpsTime.addListener('posizione', ev => { try { onFix(ev); } catch (e) { /* la pagina gestisce i suoi errori */ } });
    await GpsTime.servizioAvvia();
    return async () => { try { await h.remove(); } catch (e) { /* gia' tolto */ } try { await GpsTime.servizioFerma(); } catch (e) { /* gia' fermo */ } };
  } catch (e) { return null; }
};
window.__posDiagnosi = () => GpsTime.diagnosi();      // diario della posizione: servizio vivo, fix nativi, ultimo fix (android-src/GpsTimePlugin.java)
window.__posServizio = async on => { try { if (on) await GpsTime.servizioAvvia(); else await GpsTime.servizioFerma(); } catch (e) { /* senza servizio la pagina funziona lo stesso, con lo schermo acceso */ } };
// Notifica del sistema (android-src/GpsTimePlugin.java, notifica): l'avviso del nodo e l'arrivo di un'immagine, anche con l'app in secondo piano.
window.__notifica = (titolo, testo) => { GpsTime.notifica({ titolo, testo }).catch(() => { /* senza permesso la pagina ha comunque riquadro, suono e vibrazione */ }); };
// Invio nativo della posizione alla scheda (18/12/2026, android-src/PosizioneBle.java): la pagina dice a quale scheda e' collegata e che il GPS guida la posizione; a pagina ferma (schermo spento) manda il servizio.
window.__posNativo = (indirizzo, attivo) => { GpsTime.posizioneNativa({ indirizzo: indirizzo || '', attivo: !!attivo }).catch(() => { /* senza plugin la pagina manda da sola, a schermo acceso */ }); };
window.__posInviata = () => { GpsTime.posizioneInviata().catch(() => { /* idem */ }); };
