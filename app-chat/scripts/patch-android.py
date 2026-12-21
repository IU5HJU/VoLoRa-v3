# Ritocca il progetto Android generato da `npx cap add android` (la CI lo rigenera a ogni compilazione). Per ora UNA sola cosa: la firma.
# La chiave e' la STESSA dell'app esistente (app/signing/volora-apk.p12, letta soltanto, mai modificata): cosi' l'APK di VoLoRa Chat si installa sopra il precedente senza disinstallare
# (con la chiave di prova di Android, nuova a ogni compilazione, Android rifiuta l'aggiornamento e si perderebbe la cronologia delle chat). L'app esistente ha un altro appId (it.iu5hju.volora3):
# le due app stanno una accanto all'altra.
#   python3 scripts/patch-android.py android/app/src/main/AndroidManifest.xml
import os
import shutil
import sys

path = sys.argv[1]
app_dir = os.path.normpath(os.path.join(os.path.dirname(path), "..", ".."))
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
