#!/bin/bash
# Builds the APK from build-android/libmain.so, without Gradle: aapt2, javac, d8, zipalign, apksigner.
# Usage: android/apk.sh [version name] ; result: $OUT (default /root/android/mm3-android.apk)
set -e
cd "$(dirname "$0")/.."
SDK=${ANDROID_SDK:-/root/android/sdk}
NDK=${ANDROID_NDK:-/root/android/sdk/ndk/30.0.16248370}
BUILD=${BUILD:-build-android}
OUT=${OUT:-/root/android/mm3-android.apk}
KEY=${KEY:-/root/android/debug.keystore}      # kept outside the repository
NAME=${1:-0.1}
# Android takes an update only with a higher number: 1.0 is 10000, 1.0.3 is 10003, 1.2 is 10200.
CODE=${CODE:-$(echo "${NAME%%-*}" | awk -F. '{ print $1 * 10000 + $2 * 100 + $3 }')}
BT=$SDK/build-tools/35.0.0
JAR=$SDK/platforms/android-35/android.jar
W=$BUILD/apk
rm -rf "$W"; mkdir -p "$W/classes" "$W/dex" "$W/gen" "$W/root/lib/arm64-v8a" "$W/assets"
SDL=$BUILD/_deps/sdl3-src/android-project/app/src/main/java
SEED=${SEED:-android/sdlgpu-pipelines-seed.bin}
for part in "" .vs .ps; do [ ! -f "$SEED$part" ] || cp "$SEED$part" "$W/assets/sdlgpu-pipelines-seed.bin$part"; done
# The icon is made from the user's own game files (android/icon.py); without them, the drawn one.
ART=${ART:-/root/android/icon}
cp -r android/res "$W/res"
[ ! -f "$ART/default.xbe" ] || [ ! -f "$ART/logo.png" ] || python3 android/icon.py "$ART/default.xbe" "$ART/logo.png" "$W/res"
$BT/aapt2 compile --dir "$W/res" -o "$W/res.zip"
# PROFILE=1: a test package the profilers may sample over adb (simpleperf, perfetto); not for release.
cp android/AndroidManifest.xml "$W/AndroidManifest.xml"
[ -z "$PROFILE" ] || sed -i 's#^\( *\)<meta-data android:name="android.game_mode_config"#\1<profileable android:shell="true" />\n&#' "$W/AndroidManifest.xml"
$BT/aapt2 link -o "$W/base.apk" -I "$JAR" --manifest "$W/AndroidManifest.xml" -A "$W/assets" \
    --java "$W/gen" --version-code "$CODE" --version-name "$NAME" \
    --min-sdk-version 30 --target-sdk-version 34 "$W/res.zip"
javac -nowarn -Xlint:-options -source 11 -target 11 -classpath "$JAR" -d "$W/classes" \
    $(find android/java "$SDL" "$W/gen" -name '*.java') 2> "$W/javac.log" || { cat "$W/javac.log"; exit 1; }
$BT/d8 --release --min-api 30 --lib "$JAR" --output "$W/dex" $(find "$W/classes" -name '*.class')
$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip --strip-unneeded \
    -o "$W/root/lib/arm64-v8a/libmain.so" "$BUILD/libmain.so"
cp "$W/dex/classes.dex" "$W/root/"
cp "$W/base.apk" "$W/unaligned.apk"
# The library is stored, not compressed: Android maps it straight from the APK.
python3 - "$W/unaligned.apk" "$W/root" <<'EOF'
import sys, zipfile
apk, root = sys.argv[1:]
with zipfile.ZipFile(apk, 'a') as z:
    z.write(root + '/classes.dex', 'classes.dex', zipfile.ZIP_DEFLATED)
    z.write(root + '/lib/arm64-v8a/libmain.so', 'lib/arm64-v8a/libmain.so', zipfile.ZIP_STORED)
EOF
$BT/zipalign -f -P 16 4 "$W/unaligned.apk" "$W/aligned.apk"
[ -f "$KEY" ] || keytool -genkeypair -keystore "$KEY" -storepass android -keypass android -alias key \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=MM3 Native" >/dev/null 2>&1
$BT/apksigner sign --ks "$KEY" --ks-pass pass:android --key-pass pass:android --out "$OUT" "$W/aligned.apk"
$BT/zipalign -c -P 16 4 "$OUT" && $BT/apksigner verify --verbose "$OUT" | head -4
ls -la "$OUT"
