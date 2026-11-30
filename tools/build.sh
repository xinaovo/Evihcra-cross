#!/usr/bin/env sh
# Build and test the cross-platform Evihcra GUI and CLI on Linux or macOS.
# Set EVIHCRA_SKIP_TESTS=1 to build without compiling or running tests.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
config=${1:-Release}
system=$(uname -s | tr '[:upper:]' '[:lower:]')
arch=$(uname -m)
build="$root/build/${system}-${arch}-${config}"

if [ "${EVIHCRA_SKIP_TESTS:-0}" = "1" ]; then
    build_testing=OFF
else
    build_testing=ON
fi

cmake -S "$root" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE="$config" \
    -DBUILD_TESTING="$build_testing"
cmake --build "$build" --parallel 4
if [ "$build_testing" = "ON" ]; then
    ctest --test-dir "$build" --output-on-failure
fi

printf 'GUI: %s/Evihcra\nCLI: %s/evihcra-cli\n' "$build" "$build"
