#!/usr/bin/env bash
# Android build without Gradle and without SDL: NDK clang -> libviper3d.so (NativeActivity), aapt2, zipalign,
# apksigner. Output: port/android/out/viper3d.apk (arm64-v8a, minSdk 26 for AAudio).
# The game data is not in the APK: the app imports the player's own copy on the first start.
# Personal build with your own game files inside (never distribute it): VIPER_BUNDLE=<zip with the game folder and
# the Amiga .adf> -> out/private/viper3d-private.apk. VIPER_PACKAGE=<name> changes the package name (test installs, always silent).
# Paths: ANDROID_HOME (SDK with NDK 29.0.14206865, build-tools 35, platform 35), JDK_HOME (JDK 17).
# Release signing: VIPER_KEYSTORE + VIPER_KS_PASS, else a local key is created in android/keystore/.
set -euo pipefail
A="$(cd "$(dirname "$0")" && pwd)"; SRC="$A/../src"
SDK="${ANDROID_HOME:-$HOME/dev/android-sdk}"; NDK="$SDK/ndk/29.0.14206865"
BT="$SDK/build-tools/35.0.0"; JAR="$SDK/platforms/android-35/android.jar"
CC="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/aarch64-linux-android26-clang.cmd"
GLUE="$NDK/sources/android/native_app_glue"
export PATH="${JDK_HOME:-$HOME/dev/jdk17}/bin:$PATH"
OUT="$A/out"; B="$OUT/build"; KS="${VIPER_KEYSTORE:-$A/keystore/viper3d.keystore}"; KP="${VIPER_KS_PASS:-viper3dkey}"
APK="$OUT/viper3d.apk"; DEF=(); LINK=()
if [ -n "${VIPER_BUNDLE:-}" ]; then
  DEF=(-DVIPER_BUNDLED); mkdir -p "$OUT/private"; APK="$OUT/private/viper3d-private.apk"
fi
if [ -n "${VIPER_PACKAGE:-}" ]; then DEF+=(-DVIPER_MUTE); LINK=(--rename-manifest-package "$VIPER_PACKAGE"); APK="${APK%.apk}-$VIPER_PACKAGE.apk"; fi
rm -rf "$B"; mkdir -p "$B/lib/arm64-v8a"
"$CC" -O2 -std=c11 -fPIC -shared -Wall -Wno-unused-parameter "${DEF[@]}" -I"$GLUE" -I"$SRC" \
  "$SRC/game.c" "$SRC/render.c" "$SRC/assets.c" "$SRC/exe.c" "$SRC/gen.c" "$SRC/ui.c" "$SRC/seq.c" "$SRC/sound.c" "$SRC/amiga.c" "$SRC/seq_amiga.c" "$SRC/import.c" \
  "$A/src/android_main.c" "$GLUE/android_native_app_glue.c" \
  -u ANativeActivity_onCreate -landroid -llog -lEGL -lGLESv2 -laaudio -lz -lm \
  -o "$B/lib/arm64-v8a/libviper3d.so"
"$BT/aapt2.exe" compile --dir "$A/res" -o "$B/res.zip"
"$BT/aapt2.exe" link -o "$B/base.apk" -I "$JAR" --manifest "$A/AndroidManifest.xml" -R "$B/res.zip" \
  --min-sdk-version 26 --target-sdk-version 35 "${LINK[@]}"
(cd "$B" && cp base.apk unsigned.apk && py -3 -I -c "
import zipfile
z=zipfile.ZipFile('unsigned.apk','a')
z.write('lib/arm64-v8a/libviper3d.so','lib/arm64-v8a/libviper3d.so', zipfile.ZIP_DEFLATED)
z.close()")
if [ -n "${VIPER_BUNDLE:-}" ]; then
  cp "$VIPER_BUNDLE" "$B/game.zip"
  (cd "$B" && py -3 -I -c "
import zipfile
z=zipfile.ZipFile('unsigned.apk','a')
z.write('game.zip','assets/game.zip', zipfile.ZIP_STORED)
z.close()")
fi
"$BT/zipalign.exe" -f -p 4 "$B/unsigned.apk" "$B/aligned.apk"
if [ ! -f "$KS" ]; then
  mkdir -p "$(dirname "$KS")"
  keytool -genkeypair -keystore "$KS" -storepass "$KP" -keypass "$KP" -alias viper3d \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Day of the Viper 3D" >/dev/null 2>&1
fi
"$BT/apksigner.bat" sign --ks "$KS" --ks-pass "pass:$KP" --key-pass "pass:$KP" --out "$APK" "$B/aligned.apk"
ls -l "$APK"
