#!/bin/sh
# End-to-end checks of the block engine against a test hmi-server, the
# headless Nextion Editor and the compiler.
#
#   NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine ./e2e.sh [adopt|new-page|browser]
#
# adopt     the real project's main page becomes blocks; nothing may change
# new-page  a page built from blocks only, with stand-in art (no browser needed)
# browser   the same page with the real art code, drawn in headless Chrome
#
# Needs an editor environment of its own (NEXTION_COMPILE_HOME, about a minute
# to set up the first time) and starts its own hmi-server on BLOCKS_PORT
# (default 8402) unless one answers there already. Works on a copy of
# ~/.local/share/nextion-hmi-dev/samples/total-20261129.HMI (or $HMI_REAL) in BLOCKS_WORK
# (default: a temporary folder); the original is only read. Nothing is uploaded.
set -e
here=$(cd "$(dirname "$0")" && pwd)
tool=$(cd "$here/../../.." && pwd)
# The firmware the project is checked against is frozen with it (the sources
# as they were when samples/total-20261129.HMI was copied), so the tests don't
# change when the firmware does.
export NEXTION_FIRMWARE_SRC=${NEXTION_FIRMWARE_SRC:-$HOME/.local/share/nextion-hmi-dev/samples/firmware-20261129}
web=${WEB_REPO:-$HOME/projects/totalcontrol}
pane=$web/src/editor/displayEditor
if [ -z "$NEXTION_COMPILE_HOME" ]; then
  echo "set NEXTION_COMPILE_HOME to an editor environment of your own (see dev/README.md)" >&2
  exit 2
fi
port=${BLOCKS_PORT:-8402}
out=${TMPDIR:-/tmp}/block-e2e-$$
work=${BLOCKS_WORK:-$out/work}
mkdir -p "$out" "$work"
server=
trap 'test -n "$server" && kill "$server" 2>/dev/null; rm -rf "$out"' EXIT

if ! curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1; then
  NEXTION_HMI_HOME=${NEXTION_HMI_HOME:-$out/home} "$tool/hmi-server" --port "$port" >"$out/server.log" 2>&1 &
  server=$!
  for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && break
    sleep 0.5
  done
fi
cp "${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}" "$work/original.HMI"
chmod 644 "$work/original.HMI"
BLOCKS_JSON=$out/json
python3 "$here/make-fixture.py" "$BLOCKS_JSON" "$work/original.HMI"
export BLOCKS_JSON BLOCKS_SERVER="http://127.0.0.1:$port" BLOCKS_TOOL="$tool" WEB_REPO="$web"

status=0
for name in ${1:-adopt new-page browser}; do
  echo "== $name"
  if [ "$name" = browser ]; then
    # The same page with the real art code, drawn in headless Chrome.
    node "$here/e2e-browser.mjs" "$work/original.HMI" "$work" || status=1
    continue
  fi
  (cd "$web" && npx esbuild "$here/e2e-$name.ts" --bundle --platform=node --log-level=warning \
    --alias:@pane="$pane" --alias:@="$web/src" --outfile="$out/$name.cjs")
  node "$out/$name.cjs" "$work/original.HMI" "$work" || status=1
done
exit $status
