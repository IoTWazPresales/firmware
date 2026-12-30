#!/bin/bash
# Builds the board simulator: one HTML file with the real firmware inside, compiled for the browser.
# Needs Emscripten (em++ on the PATH or EMXX set) and `npm ci` done in fissioninterface.
#   SKIP_WEB=1  uses the interface as it was last built
set -e
cd "$(dirname "$0")/.."
OUT=${1:-simulator/dist}; mkdir -p "$OUT" .pio/sim
AJ=${ARDUINOJSON:-$(ls -d .pio/libdeps/native/ArduinoJson/src "$HOME"/.platformio/lib/ArduinoJson/src 2>/dev/null | head -1)}
export EMXX=${EMXX:-em++}
INC="-I$AJ -Isimulator/chip/include -Ilib/ngcore/src -Ilib/nggateway/src -Ilib/sx1302/src"
CXX="-std=gnu++17 -Os -fno-exceptions -DSIMULATOR -Wno-unused-command-line-argument"
VERSION="${FW_VERSION:-2.0.0}"
compile() {   # name of the program, flags, files
  local dir=.pio/sim/$1 flags="$2"; shift 2; mkdir -p "$dir"
  export dir; export ALL="$CXX $INC $flags"
  printf '%s\n' "$@" | xargs -P"$(nproc)" -I{} bash -c 'o=$dir/$(basename {}).o; if [ ! -f $o ] || [ -n "$(find {} src relay_board simulator/chip lib -newer $o \( -name "*.h" -o -path {} \) | head -1)" ]; then case {} in *.c) x="-x c -std=gnu11 -w";; *) x="-include chip.h";; esac; f="$ALL"; [ "${o%.c.o}" = "$o" ] || f="${f/-std=gnu++17 /}"; $EMXX $f $x -c {} -o $o || exit 255; fi'
  $EMXX -Os "$dir"/*.o -o "$dir.js" -sASYNCIFY -sASYNCIFY_STACK_SIZE=65536 -sMODULARIZE -sEXPORT_NAME=NeuroGrow_$(basename "$dir") -sSINGLE_FILE -sALLOW_MEMORY_GROWTH -sENVIRONMENT=web,node -sSTACK_SIZE=1048576 \
    -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,FS,HEAPU8,UTF8ToString,stringToNewUTF8 -sEXPORTED_FUNCTIONS=_malloc,_free -sFORCE_FILESYSTEM -sINCOMING_MODULE_JS_API=wasmBinary,instantiateWasm,print,printErr
}
compile main "-DMAIN_BOARD -DBOARD_NEUROGROW_V19 -DFW_BOARD=\"neurogrow-v19\" -DFW_VERSION=\"$VERSION\"" src/*.cpp lib/ngcore/src/*.cpp lib/nggateway/src/*.cpp lib/sx1302/src/*.c simulator/chip/chip.cpp
compile relay "-DRELAY_PINS=10,11,22,23 -DINPUT_PINS=1,2,3,15 -DLED_PIN=8 -DLED_ACTIVE_LOW=1 -DBUTTON_PIN=9 -DFW_VERSION=\"$VERSION\"" relay_board/main.cpp lib/ngcore/src/*.cpp simulator/chip/chip.cpp simulator/chip/lse01.cpp
ls -la .pio/sim/*.js | awk '{print $9, int($5/1024) " kB"}'
[ -n "$CORE_ONLY" ] && exit 0
if [ -z "$SKIP_WEB" ]; then (cd fissioninterface && CI=false GENERATE_SOURCEMAP=false npm run build >/dev/null); fi
python3 simulator/pack.py "$OUT"
