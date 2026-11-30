#!/usr/bin/env sh
# Build and test the cross-platform Evihcra GUI and CLI on Linux or macOS.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
config=${1:-Release}
system=$(uname -s | tr '[:upper:]' '[:lower:]')
arch=$(uname -m)
build="$root/build/${system}-${arch}-${config}"

cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE="$config"
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure

printf 'GUI: %s/Evihcra\nCLI: %s/evihcra-cli\n' "$build" "$build"
