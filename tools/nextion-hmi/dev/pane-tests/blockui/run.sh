#!/bin/sh
# The block UI of the Display pane, in headless Chrome, on copies of the real
# project: text typed on the canvas, finding blocks, turning components into
# blocks, a page built from blocks (saved, compiled, compared with Nextion
# Editor's own rendering, re-themed, changed by hand and regenerated), pages
# kept alike, blocks copied, pasted and renamed (copyname), and the icon
# search, a grid's copies, the theme's colours, "Keep them, drop the block"
# and closing the gaps in the picture ids under a block (fields).
#
#   NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine ./run.sh [SHOT_DIR] [test ...]
#
# Tests: textedit adopt convert newpage kinds layout copyname fields fixes (default: all).
#
# It starts a test hmi-server (BLOCKUI_PORT, default 8412) and a vite dev
# server of the web app (BLOCKUI_VITE_PORT, default 5212) unless they answer
# already, puts a temporary page into the web app (blockuiPreviewTmp.html and
# src/blockuiPreviewTmp.tsx) and removes what it started and added. It
# compiles several times and drives the official editor once, so
# NEXTION_COMPILE_HOME must name an editor environment of your own: without it
# the server would warm up an editor in the user's environment.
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
if [ -z "$NEXTION_COMPILE_HOME" ]; then
  echo "set NEXTION_COMPILE_HOME to an editor environment of your own (see dev/README.md)" >&2
  exit 2
fi
work=${BLOCKUI_SCRATCH:-${TMPDIR:-/tmp}/blockui-$$}
port=${BLOCKUI_PORT:-8412}
vport=${BLOCKUI_VITE_PORT:-5212}
shots=${1:-}
test $# -gt 0 && shift
tests=${*:-textedit adopt convert newpage kinds layout copyname fields fixes}
mkdir -p "$work/hmi-home" "$work/work"
server=
vite=
added=
cleanup() {
  test -n "$server" && kill "$server" 2>/dev/null
  test -n "$vite" && kill "$vite" 2>/dev/null
  test -n "$added" && rm -f "$web/blockuiPreviewTmp.html" "$web/src/blockuiPreviewTmp.tsx"
  "$tool/nextion-compile" --stop >/dev/null 2>&1 || true
}
trap cleanup EXIT

if [ ! -f "$web/blockuiPreviewTmp.html" ]; then
  added=1
  cat >"$web/blockuiPreviewTmp.html" <<'HTML'
<!doctype html>
<html lang="en">
  <head>
    <meta charset="UTF-8" />
    <title>Block UI test (temporary)</title>
  </head>
  <body class="dark">
    <div id="root"></div>
    <script type="module" src="/src/blockuiPreviewTmp.tsx"></script>
  </body>
</html>
HTML
  cat >"$web/src/blockuiPreviewTmp.tsx" <<'TSX'
// Temporary: renders only the Display pane, for the block UI tests under
// headless Chrome (tools/nextion-hmi/dev/pane-tests/blockui/). Removed by
// run.sh when the tests are done.
import ReactDOM from "react-dom/client";
import "./index.css";
import "./App.css";
import { DisplayPane } from "./editor/displayEditor/displayPane";

ReactDOM.createRoot(document.getElementById("root")!).render(
  <div className="display-pane-host" style={{ height: "100vh" }}>
    <DisplayPane />
  </div>
);
TSX
fi
if ! curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1; then
  NEXTION_HMI_HOME=${NEXTION_HMI_HOME:-$work/hmi-home} "$tool/hmi-server" --port "$port" >"$work/server.log" 2>&1 &
  server=$!
fi
if ! curl -s "http://localhost:$vport/blockuiPreviewTmp.html" >/dev/null 2>&1; then
  (cd "$web" && VITE_HMI_SERVER=http://127.0.0.1:$port exec npx vite --port "$vport" --strictPort) >"$work/vite.log" 2>&1 &
  vite=$!
fi
for i in $(seq 1 40); do
  curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && curl -s "http://localhost:$vport/blockuiPreviewTmp.html" >/dev/null 2>&1 && break
  sleep 0.5
done

cp "${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}" "$work/work/real.HMI"
chmod 644 "$work/work/real.HMI"
export BLOCKUI_SERVER=http://127.0.0.1:$port
export BLOCKUI_PANE=http://localhost:$vport/blockuiPreviewTmp.html
export BLOCKUI_SCRATCH=$work
status=0
for name in $tests; do
  echo "== $name"
  if [ "$name" = textedit ]; then
    node "$here/textedit.mjs" "$work/work/real.HMI" ${shots:+"$shots"} || status=1
  else
    node "$here/$name.mjs" "$work/work/real.HMI" "$work/work" ${shots:+"$shots"} || status=1
  fi
done
exit $status
