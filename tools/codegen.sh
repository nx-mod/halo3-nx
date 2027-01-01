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
# --ignore-stamp: the steps below rewrite the generated code, so it always starts from fresh files.
"$REXGLUE" codegen --ignore-stamp "$MANIFEST" > codegen.log 2>&1 || { echo "codegen failed, see $APP/codegen.log"; exit 1; }
cd "$RAIZ"
if [ "${OPTIMIZE:-1}" = 1 ]; then
    # The game and its audio DLLs. OPTIMIZE=0 leaves the code as the generator writes it, to tell whether a fault is
    # in one of these steps: it is about 40 % more instructions.
    for GEN in "$APP"/generated/*/; do
        ls "$GEN"*_recomp.*.cpp > /dev/null 2>&1 || continue
        echo "== direct calls, optimized code ($(basename "$GEN"))"
        "$PY" tools/llamadas_directas.py --gen "${GEN%/}"
        # It writes nothing until it has understood everything: if it stops, the code is as it was, only slower.
        "$PY" tools/optimize_generated.py --gen "${GEN%/}" --report ||
            echo "== $(basename "$GEN") is NOT optimized (see above)"
    done
else
    echo "== direct calls"
    "$PY" tools/llamadas_directas.py --gen "$APP/generated/default"
    echo "== guest memory macros"
    "$PY" tools/guest_memory.py --gen "$APP/generated/default"
fi
echo "done"
