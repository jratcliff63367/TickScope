#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
name=TickScope-0.1.0-linux-x86_64
[[ $(uname -m) = x86_64 && $(uname -s) = Linux ]]
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DTS_STATIC=ON
cmake --build build-release --parallel 4
(cd build-release && ctest --output-on-failure)
mkdir -p dist
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
mkdir "$dir/$name"
install -m755 build-release/{TickScopeArena,TickScopeArenaProfile,TickScopeViewer,TickScopeTests,TickScopeBench} start.sh "$dir/$name/"
cp README.md "$dir/$name/"
tar -C "$dir" -czf "dist/$name.tar.gz" "$name"
(cd dist && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
