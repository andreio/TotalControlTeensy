#!/bin/bash
# Builds the simulator and runs its scenarios: the firmware's real src/*.cpp,
# compiled for this Mac with AddressSanitizer and UBSan, against simulated
# footswitches, display, MIDI ports and FRAM.
#
#   test/sim/run.sh             all scenarios
#   test/sim/run.sh pairs tap   those whose name has "pairs" or "tap"
#   test/sim/run.sh -l          list them
#
# One line per scenario; the exit status is non-zero when one fails.
# SIM_WARNINGS=1 shows the compiler's warnings for the firmware.
# SIM_NO_BUILD=1 runs what was built last.
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="$HERE/build"
GEN="$OUT/gen"
LIBS="$ROOT/.pio/libdeps/teensy40"
CXX="${CXX:-clang++}"

if [ ! -f "$LIBS/Bounce2/src/Bounce2.cpp" ] || [ ! -f "$LIBS/MIDI Library/src/MIDI.cpp" ]; then
  echo "The firmware's libraries are not in .pio/libdeps/teensy40: run 'pio run' once to fetch them." >&2
  exit 2
fi

run_sim() {
  # Every boot loads the firmware again, as a copy: its globals are not the
  # same ones twice.
  export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_odr_violation=0}"
  if [ -s "$OUT/insert" ]; then
    export DYLD_INSERT_LIBRARIES="$(cat "$OUT/insert")"
  fi
  "$OUT/sim" "$@"
}
if [ "${SIM_NO_BUILD:-0}" = 1 ] && [ -x "$OUT/sim" ]; then
  run_sim "$@"
  exit $?
fi

rm -rf "$OUT"
mkdir -p "$GEN"

# Does a program built with AddressSanitizer start? Apple clang 17 on macOS
# 15.4 and later hangs before main(): see hw/asan_start_fix.c, which is then
# loaded with the simulator. If that doesn't help either, the simulator is
# built with UBSan only, and says so.
cat > "$GEN/probe.c" <<'PROBE'
int main(void) { return 0; }
PROBE
starts() { # runs "$@" and gives it 5 seconds to end
  "$@" > /dev/null 2>&1 &
  local pid=$! waited=0
  while kill -0 "$pid" 2> /dev/null; do
    if [ "$waited" -ge 50 ]; then
      kill -9 "$pid" 2> /dev/null
      wait "$pid" 2> /dev/null
      return 1
    fi
    sleep 0.1
    waited=$((waited + 1))
  done
  wait "$pid"
}
SANITIZE="-fsanitize=address,undefined -fno-sanitize-recover=all"
INSERT=""
"${CXX%++}" -fsanitize=address "$GEN/probe.c" -o "$GEN/probe" 2> /dev/null
if ! starts "$GEN/probe"; then
  "${CXX%++}" -dynamiclib "$HERE/hw/asan_start_fix.c" -o "$OUT/libasanstartfix.dylib" 2> /dev/null
  if starts env DYLD_INSERT_LIBRARIES="$OUT/libasanstartfix.dylib" "$GEN/probe"; then
    INSERT="$OUT/libasanstartfix.dylib"
  else
    echo "NOTE: AddressSanitizer does not start with $CXX on this macOS: building with UBSan only." >&2
    SANITIZE="-fsanitize=undefined -fno-sanitize-recover=all"
  fi
fi

# The display's pages and components, for the display model.
awk '
  /^\/\/ Page / { match($0, /id [0-9]+/); page = substr($0, RSTART + 3, RLENGTH - 3) }
  /^enum NEXTION_.*_IDS/ {
    prefix = $2; sub(/^NEXTION_/, "", prefix); sub(/_IDS$/, "", prefix)
    prefix = prefix "_"; inPage = 1; next
  }
  /^};/ { inPage = 0 }
  inPage && /=/ {
    name = substr($1, length(prefix) + 1); gsub(/_/, "", name)
    id = $3; sub(/,/, "", id)
    printf "{%d, \"%s\", %d},\n", page, tolower(name), id
  }
' "$ROOT/src/nextion_ids.h" > "$GEN/ids_table.inc"

# sysex.cpp initialises arrays of variable length with "= {}", which GCC
# (the pedal's compiler) takes and clang doesn't. This copy sets them to zero
# with memset instead; nothing else differs.
{
  printf '#line 1 "%s"\n' "$ROOT/src/sysex.cpp"
  sed -E 's/^( *uint8_t )([A-Za-z]+)(\[[^]]+\]) = \{\};$/\1\2\3; memset(\2, 0, sizeof(\2));/' "$ROOT/src/sysex.cpp"
} > "$GEN/sysex.cpp"

# char is unsigned on the pedal (ARM).
FLAGS=(-std=gnu++17 -g -O1 -fno-omit-frame-pointer $SANITIZE -funsigned-char
  -DARDUINO=10819 -DTEENSYDUINO=159 -DUSB_MIDI_DUAL_SERIAL
  -I "$HERE/stubs" -I "$ROOT/src" -I "$GEN"
  -I "$LIBS/Bounce2/src" -I "$LIBS/MIDI Library/src")
if [ "${SIM_WARNINGS:-0}" = 1 ]; then
  FLAGS+=(-Wall -Wextra -Wno-unused-parameter)
else
  FLAGS+=(-w)
fi

# compile <object name> <source>: in the background, its output kept.
PIDS=()
NAMES=()
compile() {
  "$CXX" "${FLAGS[@]}" -c "$2" -o "$OUT/$1.o" > "$OUT/$1.log" 2>&1 &
  PIDS+=($!)
  NAMES+=("$1")
}

FIRMWARE=()
for source in "$ROOT"/src/*.cpp; do
  name="fw_$(basename "$source" .cpp)"
  if [ "$name" = fw_sysex ]; then
    source="$GEN/sysex.cpp"
  fi
  compile "$name" "$source"
  FIRMWARE+=("$OUT/$name.o")
done
compile fw_lib_bounce2 "$LIBS/Bounce2/src/Bounce2.cpp"
compile fw_lib_midi "$LIBS/MIDI Library/src/MIDI.cpp"
compile fw_shim "$HERE/harness/fw_shim.cpp"
FIRMWARE+=("$OUT/fw_lib_bounce2.o" "$OUT/fw_lib_midi.o" "$OUT/fw_shim.o")

compile hw_sim_hw "$HERE/hw/sim_hw.cpp"

HARNESS=()
for source in "$ROOT"/src/nextion_fonts.cpp "$HERE"/harness/display.cpp "$HERE"/harness/pedal.cpp "$HERE"/harness/main.cpp "$HERE"/scenarios/*.cpp; do
  name="t_$(basename "$source" .cpp)"
  compile "$name" "$source"
  HARNESS+=("$OUT/$name.o")
done

failed=0
for i in "${!PIDS[@]}"; do
  if ! wait "${PIDS[$i]}"; then
    failed=1
  fi
  if [ -s "$OUT/${NAMES[$i]}.log" ]; then
    cat "$OUT/${NAMES[$i]}.log" >&2
  fi
done
if [ "$failed" = 1 ]; then
  echo "The simulator did not compile." >&2
  exit 2
fi

"$CXX" $SANITIZE -dynamiclib "$OUT/hw_sim_hw.o" -o "$OUT/libsimhw.dylib" \
  -install_name "$OUT/libsimhw.dylib" || exit 2
"$CXX" $SANITIZE -dynamiclib "${FIRMWARE[@]}" "$OUT/libsimhw.dylib" \
  -o "$OUT/libfirmware.dylib" || exit 2
"$CXX" $SANITIZE "${HARNESS[@]}" "$OUT/libsimhw.dylib" -o "$OUT/sim" || exit 2

printf '%s' "$INSERT" > "$OUT/insert"
run_sim "$@"
