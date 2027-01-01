#!/usr/bin/env bash
# the real program with an artificial gamepad, hidden and silent:  bash tests/padplay.sh [data folder]
set -e; cd "$(dirname "$0")/.."; U=/c/msys64/ucrt64; mkdir -p build-win
PATH="$U/bin:$PATH" "$U/bin/gcc" -O1 -std=c11 -w -DSDL_MAIN_HANDLED -I"$U/include/SDL2" tests/padplay.c src/game.c src/render.c src/assets.c src/exe.c src/gen.c src/gentest.c src/ui.c src/seq.c src/sound.c src/amiga.c src/seq_amiga.c src/import.c src/mission.c -L"$U/lib" -lSDL2 -l:libz.a -mconsole -lm -o build-win/padplay.exe
D="$(cygpath -m "$PWD")/build-win/padplay_folder/"; mkdir -p "$D"; export VIPER_MUTE=1 SDL_AUDIODRIVER=dummy VIPER_SEED=2783 PADPLAY_DIR="$D"
timeout 100 ./build-win/padplay.exe "${1:-../orig/game/dayviper}" 2>build-win/padplay.txt >/dev/null || true; cat build-win/padplay.txt
rm -rf build-win/padplay_folder build-win/padplay.txt build-win/padplay.exe
