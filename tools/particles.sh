#!/bin/bash
# particles.sh <iso or game folder> [halo3 | odst | mythic]: the game's particle programs (vertex shaders that write memory,
# run on the CPU) as C++, in its generated/particles.inc. Like the rest of generated/, it is translated from your disc: never
# commit it.
#
# SHADERS=<folder> takes shader containers already extracted by halo3/tools/halo3_shader_containers.py instead.
# PYTHON, CXX: the Python launcher and a C++23 compiler for this computer (python3, c++).
set -euo pipefail
cd "$(dirname "$0")/.."
sdk=$PWD/sdk
game=${2:-halo3}
work=$game/out/particles
mkdir -p "$work" "$game/generated"
if [ -z "${SHADERS:-}" ]; then
    SHADERS=$work/shaders
    rm -rf "$SHADERS"
    "${PYTHON:-python3}" halo3/tools/halo3_shader_containers.py "${1:?usage: tools/particles.sh <iso or game folder>}" "$SHADERS"
fi
"${CXX:-c++}" -std=c++23 -O1 -w -DXXH_INLINE_ALL -I"$sdk/include" -I"$sdk/thirdparty/fmt/include" -I"$sdk/thirdparty" \
    -I"$sdk/thirdparty/xxHash" "$sdk/src/x360/deko/export_compilador.cpp" "$sdk/src/xenos/ucode.cpp" -o "$work/compiler"
find "$SHADERS" -name '*v_*.bin' | LC_ALL=C sort | "$work/compiler" "$game/generated/particles.inc" -
