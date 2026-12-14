"""La firma stabile dell'APK (app/scripts/patch-android.py, app/signing/): su un progetto Android finto il build.gradle riceve la firma, la chiave viene copiata, un secondo passaggio non
raddoppia niente e le modifiche successive della CI (versionCode) funzionano ancora; la chiave e' un archivio PKCS12 valido con l'alias previsto (serve keytool, altrimenti si salta quel controllo).
python3 tests/sim/test_patch_android.py"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


tmp = tempfile.mkdtemp(prefix="vl3-patch-")
try:
    man = os.path.join(tmp, "android", "app", "src", "main")
    jav = os.path.join(man, "java", "it", "iu5hju", "volora3")
    os.makedirs(jav)
    open(os.path.join(man, "AndroidManifest.xml"), "w").write('<?xml version="1.0" encoding="utf-8"?>\n<manifest xmlns:android="http://schemas.android.com/apk/res/android">\n  <application android:label="x"></application>\n</manifest>\n')
    gradle = os.path.join(tmp, "android", "app", "build.gradle")
    open(gradle, "w").write("apply plugin: 'com.android.application'\nandroid {\n  defaultConfig { versionCode 1\n    versionName \"1.0\" }\n  buildTypes { release { minifyEnabled false } }\n}\n")
    cmd = [sys.executable, os.path.join(ROOT, "app", "scripts", "patch-android.py"), "android/app/src/main/AndroidManifest.xml", "android/app/src/main/java/it/iu5hju/volora3"]
    r1 = subprocess.run(cmd, cwd=tmp, capture_output=True, text=True)
    g = open(gradle).read()
    check(r1.returncode == 0 and "signingConfigs" in g and "storeFile file('volora-apk.p12')" in g, "il build.gradle riceve la firma stabile")
    check(os.path.exists(os.path.join(tmp, "android", "app", "volora-apk.p12")), "la chiave e' copiata accanto al build.gradle (android/app)")
    check("debug { signingConfig signingConfigs.volora }" in g and "release { signingConfig signingConfigs.volora }" in g, "debug e release usano la chiave")
    r2 = subprocess.run(cmd, cwd=tmp, capture_output=True, text=True)
    check(r2.returncode == 0 and open(gradle).read().count("signingConfigs {") == 1, "un secondo passaggio non raddoppia la firma")
    subprocess.run(["sed", "-i", "s/versionCode 1/versionCode 9/; s/versionName \"1.0\"/versionName \"x\"/", gradle])
    check("versionCode 9" in open(gradle).read(), "il ritocco di versionCode della CI funziona ancora")
    check("neverForLocation" in open(os.path.join(man, "AndroidManifest.xml")).read(), "il manifest resta ritoccato come prima")
    if shutil.which("keytool"):
        k = subprocess.run(["keytool", "-list", "-keystore", os.path.join(ROOT, "app", "signing", "volora-apk.p12"), "-storepass", "volora3apk", "-storetype", "PKCS12"], capture_output=True, text=True)
        check(k.returncode == 0 and "volora3" in k.stdout and "PrivateKeyEntry" in k.stdout, "la chiave e' un PKCS12 valido con l'alias volora3 e la password prevista")
    else:
        print("salto: keytool non c'e'")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
