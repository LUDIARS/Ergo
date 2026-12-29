#!/bin/sh
# engine.cpp + the Sonus score player -> ../page/engine.js. Only needed when either changes.
# Needs a clang with the wasm32-wasi target and SONUS_DIR = a checkout of LUDIARS/Sonus.
S=${SONUS_DIR:?set SONUS_DIR}; CXX=${WASM_CXX:-clang++}; cd "$(dirname "$0")" || exit 1
"$CXX" --target=wasm32-wasi -mexec-model=reactor -msimd128 -std=c++20 -O3 -fno-exceptions -fno-rtti -ffp-contract=off \
  -I"$S/music/include" -I"$S/contract/public/include" engine.cpp $(ls "$S"/music/src/score/*.cpp | grep -v midi) \
  -o engine.wasm -Wl,--strip-all || exit 1
{ printf '"use strict";\n// Generated from engine.cpp by build.sh.\nconst BGM_ENGINE = "'; base64 -w0 engine.wasm; printf '";\n'; } > ../page/engine.js
rm engine.wasm
