#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
export RATTLE_BAZEL_DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

echo "=== 1. Prove & test Rattle crates ==="
bazel test --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 --nocache_test_results //base/... //opt/...
bazel build --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 //:glsl_pathtracer_bridge //:libglsl_pathtracer_rattle.so

echo "=== 2. Check zero axioms / unsafe / duplicates ==="
if grep -rnE '\baxiom\b|\bpostulate\b|\bunproved\b|proved\s*=\s*False' base/ opt/ src/ proofs/ specs/ BUILD.bazel base/BUILD.bazel opt/BUILD.bazel; then
    echo "ERROR: found axiom/unproved/proved=False" >&2
    exit 1
fi
if grep -rnE '\bunsafe\b' base/src/ opt/src/ src/ | grep -v '#\[unsafe(no_mangle)\]'; then
    echo "ERROR: found unsafe block" >&2
    exit 1
fi
echo "Zero axioms, zero unproved, zero unsafe blocks."

echo "=== 3. Compile & run C++14 FFI parity harness ==="
mkdir -p build
cp bazel-bin/libglsl_pathtracer_rattle.so build/
g++ -O3 -DNDEBUG -std=gnu++14 -ffp-contract=off \
    -I../src/core -I../src/math -I../thirdparty/stb -I../thirdparty/gl3w \
    -c ../src/core/EnvironmentMap.cpp -o build/EnvironmentMap.cpp.o
g++ -O3 -DNDEBUG -std=gnu++14 -ffp-contract=off -DWITH_RATTLE_FFI \
    -I../src/core -I../src/math -I../thirdparty/stb -I../thirdparty/gl3w -Iinclude \
    harness/verify_and_bench.cpp build/EnvironmentMap.cpp.o \
    -Lbuild -Wl,-rpath,"$PWD/build" -lglsl_pathtracer_rattle \
    -o build/verify_ffi
taskset -c 0 ./build/verify_ffi --hdr ../assets/HDR/sunset.hdr
echo "ALL CHECKS PASSED."
