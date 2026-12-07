#!/bin/bash
# The AmpliFIRE link's protocol client, on this Mac: src/amplifire_client.cpp
# as it is built for the pedal (with AMPLIFIRE_LINK), against a scripted
# AmpliFIRE that loses, repeats and damages frames. No hardware, no Teensy
# core.
#
#   test/amplifire/run.sh
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${TMPDIR:-/tmp}/totalcontrol-amplifire-test"
CXX="${CXX:-clang++}"
mkdir -p "$OUT"

"$CXX" -std=gnu++17 -g -O1 -Wall -Wextra -Wno-unused-parameter \
  -fsanitize=address,undefined -fno-sanitize-recover=all -funsigned-char \
  -DAMPLIFIRE_LINK -I "$ROOT/src" \
  "$HERE/test_amplifire.cpp" "$ROOT/src/amplifire_client.cpp" \
  -o "$OUT/test_amplifire" || exit 2

# AddressSanitizer may hang at start on recent macOS (test/sim/run.sh): the
# simulator's fix is used when it is there.
if [ -f "$ROOT/test/sim/build/libasanstartfix.dylib" ]; then
  export DYLD_INSERT_LIBRARIES="$ROOT/test/sim/build/libasanstartfix.dylib"
fi
"$OUT/test_amplifire"
