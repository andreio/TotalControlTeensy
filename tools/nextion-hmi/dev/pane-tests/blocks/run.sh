#!/bin/sh
# Runs the tests of the pane's blocks/ folder (the block engine) under Node.
#
#   ./run.sh                 every *.test.ts here
#   ./run.sh storage         one of them
#
# The tests read the real project as hmi-server sends it, and the catalog.
# make-fixture.py writes both without starting a server or an editor; the
# project file is only read: a frozen copy of the real project
# (~/.local/share/nextion-hmi-dev/samples/total-20261129.HMI, or $HMI_REAL),
# never the file the user works on, which changes under the tests.
# BLOCKS_JSON names a folder that already holds real.json and catalog.json.
set -e
here=$(cd "$(dirname "$0")" && pwd)
web=${WEB_REPO:-$HOME/projects/totalcontrol}
pane=$web/src/editor/displayEditor
out=${TMPDIR:-/tmp}/block-tests-$$
mkdir -p "$out"
trap 'rm -rf "$out"' EXIT

if [ -z "$BLOCKS_JSON" ]; then
  BLOCKS_JSON=$out/json
  python3 "$here/make-fixture.py" "$BLOCKS_JSON" ${HMI_REAL:+"$HMI_REAL"}
fi
export BLOCKS_JSON

status=0
for test in "$here"/${1:-*}.test.ts; do
  name=$(basename "$test" .test.ts)
  (cd "$web" && npx esbuild "$test" --bundle --platform=node --log-level=warning \
    --alias:@pane="$pane" --alias:@="$web/src" --outfile="$out/$name.cjs")
  node "$out/$name.cjs" || status=1
done
exit $status
