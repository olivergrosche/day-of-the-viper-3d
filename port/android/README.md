# Day of the Viper 3D – Android

Native app without Java code and without SDL: `NativeActivity` + EGL/GLES2 + AAudio, the same game core as on
the PC (`port/src`). arm64-v8a, Android 8 (API 26) or newer.

## Build

    ANDROID_HOME=<sdk> JDK_HOME=<jdk17> sh port/android/build-apk.sh

Needs NDK 29.0.14206865, build-tools 35.0.0 and platform android-35 in the SDK. Output:
`port/android/out/viper3d.apk`, signed with `port/android/keystore/viper3d.keystore` (created on the first build;
keep it, updates must be signed with the same key) or with `VIPER_KEYSTORE` / `VIPER_KS_PASS`.

## Game data

The APK contains no game files. On the first start the app shows a setup screen:

1. Copy the DOS game folder (with `PICS`, `MAZES`, `GUARDS`, `VIPER.EXE` or `ENEMY.PE`) or a ZIP of it into
   `Download` or `Documents`; for the Amiga style also the Amiga floppy image (`.adf`).
2. Tap the screen (or press A) and allow *All files access* for the app, then go back.

The app searches `Download`, `Documents` and the top two levels of the storage, copies what it finds into
`/sdcard/Android/data/org.super7.viper3d/files/data/` and starts the game. Saves stay in the app's own files.

For development the files can also be pushed with adb: `sh port/android/deploy.sh <serial> <game folder>
[viper.adf]` (installs the APK, pushes the files and makes them readable for the app).

Silent test runs: create the empty file `/sdcard/Android/data/org.super7.viper3d/files/mute`.
