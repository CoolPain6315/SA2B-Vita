#!/bin/bash
# tests/build_gfx_inst.sh [tsan]: build/test_gfx_inst (ASan + UBSan) or build/tsan_gfx_inst (ThreadSanitizer); D2 instance items, docs/NATIVE_S2.md s.15
set -e
cd "$(dirname "$0")/.."
INC=$(find . -type d -not -path './build*' -not -path './tests*' | sed 's/^/-I/' | tr '\n' ' ')
SRC="tests/test_gfx_inst.c gxm/sa2v_gfx_thread.c d3d9/sa2v_gfx_tap.c gxm/sa2v_gfx_gxm.c platform/sa2v_plat_posix.c tests/nce_hostt_stub.c"
mkdir -p build
if [ "${1:-}" = tsan ]; then clang -w -g -O1 -fsanitize=thread -pthread $INC $SRC -o build/tsan_gfx_inst; echo built build/tsan_gfx_inst
else clang -w -g -O1 -fsanitize=address,undefined -pthread $INC $SRC -o build/test_gfx_inst; echo built build/test_gfx_inst; fi
