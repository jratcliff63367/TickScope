#!/usr/bin/env bash
# Build the standalone demo from source. The baseline never links a recorder.
set -euo pipefail
cd "$(dirname "$0")/.."
zig=(zig)
if ! command -v zig >/dev/null; then zig=(python3 -m ziglang); fi
out=build/browser
mkdir -p "$out"
flags=(-target wasm32-freestanding -std=c++17 -ffreestanding -nostdinc++ -nostdlib
       -fno-exceptions -fno-rtti -O3 -DTICKSCOPE_WASM_SINGLE=1 -Iinclude/public
       -Wl,--no-entry -Wl,--export-memory -Wl,--export=runTick -Wl,--strip-all)
"${zig[@]}" c++ "${flags[@]}" examples/Browser.cpp -o "$out/baseline.wasm"
"${zig[@]}" c++ "${flags[@]}" -DTICKSCOPE_ENABLED=1 examples/Browser.cpp src/{TickScope,Wasm}.cpp \
    -Wl,--export=tsFront -Wl,--export=tsPop -Wl,--export=tsLost -o "$out/profile.wasm"
cp viewer/index.html "$out/viewer.html"
cp browser/* "$out/"
