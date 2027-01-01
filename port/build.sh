#!/usr/bin/env bash
# Windows build with MSYS2 UCRT64 gcc + SDL2 (C:\msys64\ucrt64).
# Output: port/build-win/viper3d.exe (+ SDL2.dll)
set -euo pipefail
OUT="${OUT:-viper3d.exe}"   # OUT=viper3d-dev.exe while the game is running (Windows locks the exe)
cd "$(dirname "$0")"
U=/c/msys64/ucrt64
mkdir -p build-win
PATH="$U/bin:$PATH" "$U/bin/gcc" -O2 -std=c11 -Wall -Wextra -Wno-unused-parameter \
  -I"$U/include/SDL2" -Dmain=SDL_main \
  src/main.c src/game.c src/render.c src/assets.c src/exe.c src/gen.c src/gentest.c src/ui.c src/seq.c src/sound.c src/amiga.c src/seq_amiga.c src/import.c src/mission.c \
  -L"$U/lib" -lmingw32 -lSDL2main -lSDL2 -l:libz.a -mconsole -lm \
  -o "build-win/$OUT"
for d in SDL2.dll SDL3.dll libiconv-2.dll; do cp -u "$U/bin/$d" build-win/; done
echo "built build-win/$OUT"
