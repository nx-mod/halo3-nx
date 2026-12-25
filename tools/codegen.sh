#!/bin/bash
# Runs the code generator on one game folder and the steps the build depends on.
#
#   REXGLUE=sdk/out/linux-arm64/rexglue tools/codegen.sh halo3
#
# Set PYTHON if the Python launcher is not "python" (on Windows it is usually "py").
set -e
RAIZ=$(cd "$(dirname "$0")/.." && pwd)
APP=$RAIZ/${1:?usage: tools/codegen.sh <game folder>}
REXGLUE=${REXGLUE:?set REXGLUE to the rexglue executable built from sdk/}
PY=${PYTHON:-python}
cd "$APP"
echo "== codegen ($APP)"
MANIFEST=$(ls *_manifest.toml | head -n 1)
"$REXGLUE" codegen "$MANIFEST" > codegen.log 2>&1 || { echo "codegen failed, see $APP/codegen.log"; exit 1; }
cd "$RAIZ"
echo "== direct calls"
"$PY" tools/llamadas_directas.py --gen "$APP/generated/default"
echo "== guest memory macros"
"$PY" tools/guest_memory.py --gen "$APP/generated/default"
echo "done"
