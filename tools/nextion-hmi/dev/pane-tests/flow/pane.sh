#!/bin/sh
# Runs the flow tests that need a browser: the flow view and the inspector's
# action list, in headless Chrome, on a copy of the real project.
#
#   ./pane.sh [SHOT_DIR]
#
# It starts a test hmi-server (FLOW_PORT, default 8414) and a vite dev server
# of the web app (FLOW_VITE_PORT, default 5214), puts a temporary page into
# the web app (flowPreviewTmp.html and src/flowPreviewTmp.tsx, from preview/),
# and removes all of it again. It compiles once, so NEXTION_COMPILE_HOME
# should name an editor environment of your own (first use sets it up).
# The project is a frozen copy of the real one (samples/total-20261129.HMI, or
# $HMI_REAL), never the file the user works on; nothing is uploaded.
set -e
here=$(cd "$(dirname "$0")" && pwd)
tool=$(cd "$here/../../.." && pwd)
# The firmware the project is checked against is frozen with it (the sources
# as they were when samples/total-20261129.HMI was copied), so the tests don't
# change when the firmware does.
export NEXTION_FIRMWARE_SRC=${NEXTION_FIRMWARE_SRC:-$HOME/.local/share/nextion-hmi-dev/samples/firmware-20261129}
web=${WEB_REPO:-$HOME/projects/totalcontrol}
work=${FLOW_SCRATCH:-${TMPDIR:-/tmp}/flow-pane-$$}
port=${FLOW_PORT:-8414}
vport=${FLOW_VITE_PORT:-5214}
shots=${1:-}
mkdir -p "$work/home"
server=
vite=
cleanup() {
  test -n "$server" && kill "$server" 2>/dev/null
  test -n "$vite" && kill "$vite" 2>/dev/null
  rm -f "$web/flowPreviewTmp.html" "$web/src/flowPreviewTmp.tsx"
}
trap cleanup EXIT

cp "$here/preview/flowPreview.tsx" "$web/src/flowPreviewTmp.tsx"
cp "$here/preview/flowPreview.html" "$web/flowPreviewTmp.html"
NEXTION_HMI_HOME=$work/home "$tool/hmi-server" --port "$port" >"$work/server.log" 2>&1 &
server=$!
(cd "$web" && VITE_HMI_SERVER=http://127.0.0.1:$port exec npx vite --port "$vport" --strictPort) >"$work/vite.log" 2>&1 &
vite=$!
for i in $(seq 1 40); do
  curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && curl -s "http://localhost:$vport/flowPreviewTmp.html" >/dev/null 2>&1 && break
  sleep 0.5
done

cp "${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}" "$work/real.HMI"
chmod 644 "$work/real.HMI"
export FLOW_SERVER=http://127.0.0.1:$port
export FLOW_PANE=http://localhost:$vport/flowPreviewTmp.html
export FLOW_SCRATCH=$work
status=0
node "$here/drive.mjs" "$work/real.HMI" ${shots:+"$shots/drive"} || status=1
node "$here/inspector.mjs" "$work/real.HMI" ${shots:+"$shots/inspector"} || status=1
exit $status
