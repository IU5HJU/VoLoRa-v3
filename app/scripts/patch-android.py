# Ritocca il progetto Android generato da `npx cap add android` (la CI lo rigenera a ogni compilazione):
#  - BLUETOOTH_SCAN con neverForLocation: la pagina inizializza il plugin con androidNeverForLocation=true, cioe' NON chiede il permesso di posizione per cercare le schede.
#    Se il manifest non porta il flag, Android 12+ non restituisce nessun risultato della ricerca senza il permesso di posizione (era il difetto della prima versione: "non rileva niente").
#    La posizione resta dichiarata (senza maxSdk) perche' serve al GPS del telefono della pagina.
#   python3 scripts/patch-android.py android/app/src/main/AndroidManifest.xml [android/app/src/main/java/it/iu5hju/volora3]
# Con il secondo argomento copia nel progetto il plugin GpsTime (android-src/GpsTimePlugin.java: ora del fix GPS con la sua eta') e la MainActivity che lo registra.
import os
import re
import shutil
import sys

path = sys.argv[1]


def copia_plugin():
    if len(sys.argv) < 3:
        return
    dest = sys.argv[2]
    assert os.path.isdir(dest), "cartella dei sorgenti Java non trovata: " + dest
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "android-src")
    for nome in ("GpsTimePlugin.java", "MainActivity.java", "PosizioneService.java"):
        shutil.copyfile(os.path.join(src, nome), os.path.join(dest, nome))
    print("plugin GpsTime copiato in " + dest)


xml = open(path, encoding="utf-8").read()
if "usesPermissionFlags" in xml:
    print("manifest gia' ritoccato")
    copia_plugin()
    sys.exit(0)
if "xmlns:tools" not in xml:
    xml = xml.replace("<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\"", "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\"\n    xmlns:tools=\"http://schemas.android.com/tools\"", 1)
add = """
    <!-- Bluetooth LE: cercare le schede senza chiedere la posizione (vedi scripts/patch-android.py) -->
    <uses-permission android:name="android.permission.BLUETOOTH_SCAN" android:usesPermissionFlags="neverForLocation" tools:targetApi="s" tools:node="replace" />
    <uses-permission android:name="android.permission.BLUETOOTH_CONNECT" tools:targetApi="s" />
    <!-- posizione per il GPS del telefono (pulsante nella pagina) -->
    <uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" />
    <uses-permission android:name="android.permission.ACCESS_COARSE_LOCATION" />
    <!-- servizio in primo piano «posizione attiva» (PosizioneService): il GPS del telefono segue il movimento anche a schermo spento -->
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE" />
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_LOCATION" />
    <uses-permission android:name="android.permission.POST_NOTIFICATIONS" />
"""
servizio = """    <service android:name=".PosizioneService" android:exported="false" android:foregroundServiceType="location" />
"""
xml, n = re.subn(r"(</manifest>)", add + r"\1", xml, count=1)
assert n == 1, "manifest senza </manifest>"
xml, n = re.subn(r"(</application>)", servizio + r"    \1", xml, count=1)
assert n == 1, "manifest senza </application>"
open(path, "w", encoding="utf-8").write(xml)
print("manifest ritoccato: BLUETOOTH_SCAN neverForLocation")
copia_plugin()
