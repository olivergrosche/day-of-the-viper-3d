#!/usr/bin/env bash
# rules the original has, one check each:  bash tests/rules.sh [folder with other sources]
set -e; cd "$(dirname "$0")/.."; S="${1:-src}"; U=/c/msys64/ucrt64; mkdir -p build-win; M=""; [ -f "$S/mission.c" ] && M="$S/mission.c"; grep -q text_done "$S/viper.h" || M="$M -DOLD_SOURCES"
PATH="$U/bin:$PATH" "$U/bin/gcc" -O1 -std=c11 -w -DSDL_MAIN_HANDLED -I"$S" -I"$U/include/SDL2" tests/rules.c "$S"/{game,render,assets,exe,gen,gentest,ui,seq,sound,amiga,seq_amiga,import}.c $M -L"$U/lib" -lSDL2 -l:libz.a -mconsole -lm -o build-win/rules.exe
VIPER_SEED=2783 VIPER_MUTE=1 ./build-win/rules.exe ../orig/game/dayviper 2>&1 >/dev/null | grep -v '^\[viper\]'; rm -f build-win/rules.exe
