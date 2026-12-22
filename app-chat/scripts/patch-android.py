# Ritocca il progetto Android generato da `npx cap add android` (la CI lo rigenera a ogni compilazione): la firma e, dal passo 3a (21/12/2026), il Bluetooth nativo
# (permessi e servizio nel manifest, copia di android-src/*.java nel progetto).
# La chiave e' la STESSA dell'app esistente (app/signing/volora-apk.p12, letta soltanto, mai modificata): cosi' l'APK di VoLoRa Chat si installa sopra il precedente senza disinstallare
# (con la chiave di prova di Android, nuova a ogni compilazione, Android rifiuta l'aggiornamento e si perderebbe la cronologia delle chat). L'app esistente ha un altro appId (it.iu5hju.volora3):
# le due app stanno una accanto all'altra.
#   python3 scripts/patch-android.py android/app/src/main/AndroidManifest.xml
import os
import shutil
import sys

import re
path = sys.argv[1]
app_dir = os.path.normpath(os.path.join(os.path.dirname(path), "..", ".."))


def bluetooth():
    xml = open(path, encoding="utf-8").read()
    if "ChatBleService" not in xml:
        if "xmlns:tools" not in xml:
            xml = xml.replace('<manifest xmlns:android="http://schemas.android.com/apk/res/android"', '<manifest xmlns:android="http://schemas.android.com/apk/res/android"\n    xmlns:tools="http://schemas.android.com/tools"', 1)
        add = """
    <!-- Bluetooth LE nativo (passo 3a): cercare le schede senza chiedere la posizione, collegarsi, servizio in primo piano -->
    <uses-permission android:name="android.permission.BLUETOOTH_SCAN" android:usesPermissionFlags="neverForLocation" tools:targetApi="s" />
    <uses-permission android:name="android.permission.BLUETOOTH_CONNECT" />
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE" />
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_CONNECTED_DEVICE" />
    <uses-permission android:name="android.permission.POST_NOTIFICATIONS" />
    <uses-permission android:name="android.permission.WAKE_LOCK" />
    <!-- «Aggiorna l'app» (AggiornaApp): installare il nuovo APK sopra questo; Internet serve solo quando si preme il pulsante -->
    <uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />
    <!-- Vocale: registrazione dal microfono (passo 4) -->
    <uses-permission android:name="android.permission.RECORD_AUDIO" />
    <!-- Posizione del telefono mandata alla scheda dal servizio (3c2) -->
    <uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" />
    <uses-permission android:name="android.permission.ACCESS_COARSE_LOCATION" />
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_LOCATION" />
    <uses-feature android:name="android.hardware.bluetooth_le" android:required="false" />
"""
        servizio = '    <service android:name=".ChatBleService" android:exported="false" android:foregroundServiceType="connectedDevice|location" />\n'
        xml, n = re.subn(r"(</manifest>)", add + r"\1", xml, count=1)
        assert n == 1, "manifest senza </manifest>"
        xml, n = re.subn(r"(</application>)", servizio + r"    \1", xml, count=1)
        assert n == 1, "manifest senza </application>"
        open(path, "w", encoding="utf-8").write(xml)
        print("manifest ritoccato: Bluetooth e servizio")
    dest = os.path.join(app_dir, "src", "main", "java", "it", "iu5hju", "volora3chat")
    assert os.path.isdir(dest), "cartella dei sorgenti Java non trovata: " + dest
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "android-src")
    for nome in ("MainActivity.java", "ChatBleService.java", "VoloraChatPlugin.java", "AggiornaApp.java", "ChatInbox.java", "Codec2Jni.java", "VoceNativa.java"):
        shutil.copyfile(os.path.join(src, nome), os.path.join(dest, nome))
    print("sorgenti Java copiati in " + dest)


def nativo():
    """Libreria nativa del vocale (passo 4): copia native/ e i sorgenti di Codec2 (stessi delle schede) in app/src/main/cpp e aggiunge la compilazione CMake a build.gradle."""
    base = os.path.join(app_dir, "src", "main", "cpp")
    os.makedirs(base, exist_ok=True)
    qui = os.path.dirname(os.path.abspath(__file__))
    nat = os.path.join(qui, "..", "native")
    for nome in os.listdir(nat):
        if nome.endswith((".c", ".h", ".txt")):
            shutil.copyfile(os.path.join(nat, nome), os.path.join(base, nome))
    c2 = os.path.normpath(os.path.join(qui, "..", "..", "third_party", "VoLoRa-v2", "third_party", "esp32_codec2-1.0.7", "src"))
    assert os.path.isdir(c2), "sorgenti di Codec2 non trovati (git submodule update --init): " + c2
    dst = os.path.join(base, "codec2")
    shutil.rmtree(dst, ignore_errors=True)
    os.makedirs(dst)
    for nome in os.listdir(c2):
        if nome.endswith((".c", ".h")):
            shutil.copyfile(os.path.join(c2, nome), os.path.join(dst, nome))
    gradle = os.path.join(app_dir, "build.gradle")
    g = open(gradle, encoding="utf-8").read()
    if "externalNativeBuild" not in g:
        g += """

// Libreria nativa del vocale (scripts/patch-android.py): Codec2 1200 + ponte JNI
android {
    defaultConfig {
        ndk { abiFilters 'arm64-v8a', 'armeabi-v7a' }
    }
    externalNativeBuild {
        cmake { path "src/main/cpp/CMakeLists.txt" }
    }
}
"""
        open(gradle, "w", encoding="utf-8").write(g)
    print("libreria nativa Codec2 preparata in " + base)


bluetooth()
nativo()
gradle = os.path.join(app_dir, "build.gradle")
assert os.path.exists(gradle), "build.gradle non trovato: " + gradle
g = open(gradle, encoding="utf-8").read()
if "volora-apk.p12" in g:
    print("firma gia' ritoccata")
    sys.exit(0)
chiave = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "app", "signing", "volora-apk.p12"))
assert os.path.exists(chiave), "chiave di firma non trovata: " + chiave
shutil.copyfile(chiave, os.path.join(app_dir, "volora-apk.p12"))
g += """

// Firma stabile (scripts/patch-android.py): stessa chiave a ogni compilazione, cosi' l'APK si installa sopra il precedente
android {
    signingConfigs {
        volora {
            storeFile file('volora-apk.p12')
            storeType 'PKCS12'
            storePassword 'volora3apk'
            keyAlias 'volora3'
            keyPassword 'volora3apk'
        }
    }
    buildTypes {
        debug { signingConfig signingConfigs.volora }
        release { signingConfig signingConfigs.volora }
    }
}
"""
open(gradle, "w", encoding="utf-8").write(g)
print("firma stabile aggiunta a " + gradle)
