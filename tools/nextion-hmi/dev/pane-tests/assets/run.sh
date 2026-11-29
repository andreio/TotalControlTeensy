#!/bin/sh
# Runs the browser test of the pane's Pictures and fonts view and its Ids
# view (drive.mjs), in headless Chrome, on a copy of the real project.
#
#   ./run.sh [SHOT_DIR]
#
# It starts a test hmi-server (ASSETS_PORT, default 8416) and a vite dev
# server of the web app (ASSETS_VITE_PORT, default 5216), puts a temporary
# page into the web app (assetsPreviewTmp.html and src/assetsPreviewTmp.tsx,
# the flow tests' preview page under another name), and removes all of it
# again. It compiles twice, so NEXTION_COMPILE_HOME must name an editor
# environment of your own (first use sets it up); without it the script stops.
# The project is a frozen copy of the real one (samples/total-20261129.HMI, or
# $HMI_REAL), never the file the user works on; nothing is uploaded. The firmware is
# what the server reads from src/ of this repository.
set -e
here=$(cd "$(dirname "$0")" && pwd)
tool=$(cd "$here/../../.." && pwd)
# The firmware the project is checked against is frozen with it (the sources
# as they were when samples/total-20261129.HMI was copied), so the tests don't
# change when the firmware does.
export NEXTION_FIRMWARE_SRC=${NEXTION_FIRMWARE_SRC:-$HOME/.local/share/nextion-hmi-dev/samples/firmware-20261129}
web=${WEB_REPO:-$HOME/projects/totalcontrol}
work=${ASSETS_SCRATCH:-${TMPDIR:-/tmp}/assets-pane-$$}
port=${ASSETS_PORT:-8416}
vport=${ASSETS_VITE_PORT:-5216}
shots=${1:-}
if [ -z "$NEXTION_COMPILE_HOME" ]; then
  echo "set NEXTION_COMPILE_HOME to an editor environment of your own (see dev/README.md)" >&2
  exit 2
fi
mkdir -p "$work/home"
server=
vite=
cleanup() {
  test -n "$server" && kill "$server" 2>/dev/null
  test -n "$vite" && kill "$vite" 2>/dev/null
  rm -f "$web/assetsPreviewTmp.html" "$web/src/assetsPreviewTmp.tsx"
}
trap cleanup EXIT

sed 's/flowPreviewTmp/assetsPreviewTmp/g' "$here/../flow/preview/flowPreview.html" >"$web/assetsPreviewTmp.html"
cp "$here/../flow/preview/flowPreview.tsx" "$web/src/assetsPreviewTmp.tsx"
NEXTION_HMI_HOME=$work/home "$tool/hmi-server" --port "$port" >"$work/server.log" 2>&1 &
server=$!
(cd "$web" && VITE_HMI_SERVER=http://127.0.0.1:$port exec npx vite --port "$vport" --strictPort) >"$work/vite.log" 2>&1 &
vite=$!
for i in $(seq 1 40); do
  curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && curl -s "http://localhost:$vport/assetsPreviewTmp.html" >/dev/null 2>&1 && break
  sleep 0.5
done

# The real project, with page main remembering picture 4 as its lit sheet:
# what the block engine writes once it has drawn one. Picture 4 does not
# exist yet; the test adds a picture named as a generated one, which gets
# that id.
rm -f "$work/real.HMI"
printf '%s\n' '//@page {"sheets":{"lit":4}}' >"$work/marker.txt"
"$tool/hmi" set "${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}" -o "$work/real.HMI" "main.main.codesload=@$work/marker.txt" >/dev/null
chmod 644 "$work/real.HMI"
export FLOW_SERVER=http://127.0.0.1:$port
export FLOW_PANE=http://localhost:$vport/assetsPreviewTmp.html
export FLOW_SCRATCH=$work
node "$here/drive.mjs" "$work/real.HMI" ${shots:+"$shots"}
