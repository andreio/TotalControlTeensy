#!/bin/sh
# "New project" and "Device settings" of the Display pane, in headless Chrome:
# a project is created from the empty state, gets a text, is saved and
# compiled; a copy of the real project is turned to 90 degrees and compiled.
#
#   NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine ./pane.sh [SHOT_DIR]
#
# It starts a test hmi-server (NEWPROJECT_PORT, default 8415) and a vite dev
# server of the web app (NEWPROJECT_VITE_PORT, default 5215) unless they
# answer already, puts a temporary page into the web app
# (newprojectPreviewTmp.html and src/newprojectPreviewTmp.tsx, from preview/)
# and removes what it started and added. It compiles twice, so
# NEXTION_COMPILE_HOME must name an editor environment of your own.
# The user's project file is only read; nothing is uploaded.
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
work=${NEWPROJECT_SCRATCH:-${TMPDIR:-/tmp}/newproject-pane-$$}
port=${NEWPROJECT_PORT:-8415}
vport=${NEWPROJECT_VITE_PORT:-5215}
shots=${1:-}
# A frozen copy of the real project, never the file the user works on.
real=${NEWPROJECT_REAL:-${HMI_REAL:-$HOME/.local/share/nextion-hmi-dev/samples/total-20261129.HMI}}
mkdir -p "$work/hmi-home"
server=
vite=
cleanup() {
  test -n "$server" && kill "$server" 2>/dev/null
  test -n "$vite" && kill "$vite" 2>/dev/null
  rm -f "$web/newprojectPreviewTmp.html" "$web/src/newprojectPreviewTmp.tsx"
}
trap cleanup EXIT

cp "$here/preview/newprojectPreview.tsx" "$web/src/newprojectPreviewTmp.tsx"
cp "$here/preview/newprojectPreview.html" "$web/newprojectPreviewTmp.html"
if ! curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1; then
  NEXTION_HMI_HOME=$work/hmi-home "$tool/hmi-server" --port "$port" >"$work/server.log" 2>&1 &
  server=$!
fi
if ! curl -s "http://localhost:$vport/newprojectPreviewTmp.html" >/dev/null 2>&1; then
  (cd "$web" && VITE_HMI_SERVER=http://127.0.0.1:$port exec npx vite --port "$vport" --strictPort) >"$work/vite.log" 2>&1 &
  vite=$!
fi
for i in $(seq 1 60); do
  curl -s "http://127.0.0.1:$port/api/status" >/dev/null 2>&1 && curl -s "http://localhost:$vport/newprojectPreviewTmp.html" >/dev/null 2>&1 && break
  sleep 0.5
done

cp "$real" "$work/real.HMI"
chmod 644 "$work/real.HMI"
export NEWPROJECT_SERVER=http://127.0.0.1:$port
export NEWPROJECT_PANE=http://localhost:$vport/newprojectPreviewTmp.html
export NEWPROJECT_SCRATCH=$work
node "$here/drive.mjs" "$work/real.HMI" ${shots:+"$shots"}
