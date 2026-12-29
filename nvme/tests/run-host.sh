#!/bin/sh
set -eu

src=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
repo=$(CDPATH='' cd -- "$src/.." && pwd)
kernel=${ASTIA_KERNEL_SOURCE_DIR:-$repo/../astiakrn}
out=${NVME_HOST_TEST_BUILD:-${TMPDIR:-/tmp}/astia-nvme-host-test}
arch=${ASTIA_ARCH:-x86_64}
rm -rf "$out"
mkdir -p "$out"

run_test() {
    name=$1

    "${ASTIA_HOST_CXX_COMPILER:-${CXX:-c++}}" -std=c++20 -Wall -Wextra -Werror -pedantic \
        -DASTIA_HOST_TEST=1 \
        -ffunction-sections -fdata-sections \
        ${ASTIA_HOST_SANITIZER_FLAGS:-} \
        -I"$kernel/include" -I"$kernel/include/arch/$arch" \
        "$src/tests/$name.cpp" \
        "$kernel/src/mm/kernel_mapping.cpp" \
        -Wl,--gc-sections \
        ${ASTIA_HOST_SANITIZER_FLAGS:-} \
        -o "$out/$name"
    "$out/$name"
}

run_test nvme_protocol_test
run_test nvme_start_test
run_test nvme_teardown_test
run_test nvme_async_test
