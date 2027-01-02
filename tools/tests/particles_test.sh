#!/bin/bash
# particles_test.sh [folder of shader containers]: the compiled particle programs (halo3/generated/particles.inc) leave the
# same memory as the interpreter, bit for bit. It needs your disc's shaders, which tools/particles.sh leaves in
# halo3/out/particles/shaders.
#
# The code is for ARM. On another computer, give a cross compiler and an emulator:
#   CXX="aarch64-linux-gnu-g++ -static" RUN=qemu-aarch64 tools/tests/particles_test.sh
# DRAWS: made-up draws of each program (150).
set -euo pipefail
cd "$(dirname "$0")/../.."
shaders=${1:-halo3/out/particles/shaders}
work=halo3/out/particles/test
mkdir -p "$work"
build() {
    # shellcheck disable=SC2086
    ${CXX:-c++} -std=c++23 -O2 -w -ffp-contract=off -fno-strict-aliasing -Isdk/include -Isdk/src -Isdk/thirdparty \
        -Isdk/thirdparty/xxHash -Isdk/thirdparty/fmt/include "${@:2}" tools/tests/particles_test.cpp \
        sdk/src/xenos/ucode.cpp -o "$work/$1"
}
build interpreted & first=$!
build compiled "-DREX_X360_EXPORT_COMPILADOS=\"$PWD/halo3/generated/particles.inc\"" & second=$!
wait $first; wait $second
for kind in interpreted compiled; do
    ${RUN:-} "$work/$kind" "${DRAWS:-150}" "$shaders"/*v_*.bin > "$work/$kind.txt" &
done
wait
[ -s "$work/interpreted.txt" ] || { echo "nothing ran"; exit 1; }
if ! cmp "$work/interpreted.txt" "$work/compiled.txt"; then
    echo "the compiled programs differ from the interpreter"
    exit 1
fi
echo "the same memory after $(wc -l < "$work/compiled.txt") draws"
