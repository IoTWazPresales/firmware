#!/bin/bash
# Builds the browser simulator: one HTML file with the real control core inside.
# Needs Emscripten (em++ on the PATH or EMXX set) and `npm ci` done in fissioninterface.
set -e
cd "$(dirname "$0")/.."
OUT=${1:-simulator/dist}; mkdir -p "$OUT" .pio/sim
AJ=${ARDUINOJSON:-$(ls -d .pio/libdeps/native/ArduinoJson/src "$HOME"/.platformio/lib/ArduinoJson/src 2>/dev/null | head -1)}
FLAGS="-std=gnu++17 -O2 -fexceptions -I$AJ -Ilib/ngcore/src -Ilib/ngsim/src"
export EMXX=${EMXX:-em++} FLAGS
ls lib/ngcore/src/*.cpp lib/ngsim/src/*.cpp simulator/sim.cpp | xargs -P"$(nproc)" -I{} bash -c 'o=.pio/sim/$(basename {}).o; if [ ! -f $o ] || [ -n "$(find {} lib simulator -newer $o \( -name "*.h" -o -path {} \) | head -1)" ]; then $EMXX $FLAGS -c {} -o $o; fi'
$EMXX -O2 -fexceptions .pio/sim/*.o -o .pio/sim/core.js -sMODULARIZE -sEXPORT_NAME=NeuroGrowSim -sSINGLE_FILE -sALLOW_MEMORY_GROWTH -sENVIRONMENT=web,node -sEXPORTED_RUNTIME_METHODS=ccall,cwrap -sSTACK_SIZE=1048576
if [ -z "$SKIP_WEB" ]; then (cd fissioninterface && CI=false GENERATE_SOURCEMAP=false npm run build >/dev/null); fi
python3 simulator/pack.py "$OUT"
