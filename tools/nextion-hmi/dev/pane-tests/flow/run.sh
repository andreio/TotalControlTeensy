#!/bin/sh
# Runs the tests of the pane's actions/, flow/, idmap/ and assets/ folders
# under Node.
#
#   ./run.sh                 every *.test.ts here (actions, flow, ids, assets)
#   ./run.sh actions         one of them
#
# The tests read projects as hmi-server sends them (the JSON of /api/open).
# FLOW_JSON is a folder of such files; without it the script starts a server
# of its own on FLOW_PORT (default 8414), opens the frozen copy of the real
# project (samples/total-20261129.HMI, or $HMI_REAL) and
# every development sample in it, and stops it again.
set -e
here=$(cd "$(dirname "$0")" && pwd)
tool=$(cd "$here/../../.." && pwd)
# The firmware the project is checked against is frozen with it (the sources
# as they were when samples/total-20261129.HMI was copied), so the tests don't
# change when the firmware does.
export NEXTION_FIRMWARE_SRC=${NEXTION_FIRMWARE_SRC:-$HOME/.local/share/nextion-hmi-dev/samples/firmware-20261129}
web=${WEB_REPO:-$HOME/projects/totalcontrol}
pane=$web/src/editor/displayEditor
out=${TMPDIR:-/tmp}/flow-tests-$$
mkdir -p "$out"
server=
trap 'test -n "$server" && kill "$server" 2>/dev/null; rm -rf "$out"' EXIT

if [ -z "$FLOW_JSON" ]; then
  port=${FLOW_PORT:-8414}
  FLOW_JSON=$out/json
  mkdir -p "$FLOW_JSON" "$out/home"
  # NEXTION_HMI_WARM=0: nothing is compiled here, so the server must not start
  # the headless editor (it would, once per opened file, in whatever
  # NEXTION_COMPILE_HOME says; unset, that is the user's own environment).
  NEXTION_HMI_WARM=0 NEXTION_HMI_HOME=$out/home "$tool/hmi-server" --port "$port" >"$out/server.log" 2>&1 &
  server=$!
  for i in 1 2 3 4 5 6 7 8 9 10; do
    curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && break
    sleep 0.5
  done
  # "The real project" is a frozen copy of it (or $HMI_REAL), never the file the
  # user works on, which changes under the tests.
  real=${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}
  for file in "$real" "$HOME"/.local/share/nextion-hmi-dev/samples/*.HMI; do
    [ -f "$file" ] || continue
    name=$(basename "$file" .HMI)
    if [ "$file" = "$real" ]; then
      [ -f "$FLOW_JSON/real.json" ] && continue
      name=real
    fi
    # The server keeps its own working copy; the file is only read.
    curl -s -X POST -H "Content-Type: application/octet-stream" --data-binary "@$file" \
      "http://127.0.0.1:$port/api/open?name=$name.HMI" -o "$FLOW_JSON/$name.json"
    # What `hmi ids --format c` prints for it, to hold the pane's export to (ids.test.ts).
    "$tool/hmi" ids "$file" --format c >"$FLOW_JSON/$name.ids.c" 2>/dev/null || rm -f "$FLOW_JSON/$name.ids.c"
    "$tool/hmi" ids "$file" --format c --all >"$FLOW_JSON/$name.ids-all.c" 2>/dev/null || rm -f "$FLOW_JSON/$name.ids-all.c"
  done
fi
export FLOW_JSON
export FLOW_FIRMWARE=${FLOW_FIRMWARE:-$here/firmware.fixture.json}

status=0
for test in "$here"/${1:-*}.test.ts; do
  name=$(basename "$test" .test.ts)
  (cd "$web" && npx esbuild "$test" --bundle --platform=node --log-level=warning \
    --alias:@pane="$pane" --alias:@="$web/src" --outfile="$out/$name.cjs")
  node "$out/$name.cjs" || status=1
done
exit $status
