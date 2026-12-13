#!/usr/bin/env bash
# Install the APK and the original game files on an Android device over adb.
#   sh port/android/deploy.sh <adb serial> <folder with VIPER.EXE, PICS, MAZES, ...> [amiga.adf]
# Files pushed by adb belong to the shell user; the app can only read them after the chmod below
# (otherwise it shows the dark red "no data" screen).
set -euo pipefail
ADB=${ADB:-adb}
D=$1; SRC=$2; ADF=${3:-}
A="$(cd "$(dirname "$0")" && pwd)"
DST=/sdcard/Android/data/org.super7.viper3d/files/data
export MSYS_NO_PATHCONV=1
if [ -n "$("$ADB" -s "$D" shell pidof wineserver)" ]; then echo "device busy (a game is running)"; exit 1; fi
"$ADB" -s "$D" install -r "$A/out/viper3d.apk"
"$ADB" -s "$D" shell mkdir -p "$DST"
"$ADB" -s "$D" push "$SRC/." "$DST/"
[ -n "$ADF" ] && "$ADB" -s "$D" push "$ADF" "$DST/"
"$ADB" -s "$D" shell chmod -R a+rwX "$DST"
echo "done: start 'Day of the Viper 3D' on the device"
