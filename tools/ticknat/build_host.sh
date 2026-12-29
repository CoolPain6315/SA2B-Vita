#!/bin/bash
# Host harness with runtime/native/sa2v_ticknat.c (regenerated first): build/native/ne_glue_tn (the translated 0x63F450 / 0x6C0F80 renamed tsx_*).
set -e
cd "$(dirname "$0")/../.."
bash tools/ticknat/gen.sh > /dev/null
NTICK_MODS="sa2v_ticknat ${NTICK_MODS:-}" NTICK_TSX="63f450 6c0f80 47e750 4d6ad0 4d8790 6d0ad0 4da7a0 754df0 6e7170 4da1e0 4d7670 6337f0 62f740 62f6a0 6b9d60 ${NTICK_TSX:-}" NE_OUT=${NE_OUT:-ne_glue_tn} bash tools/native/build_host.sh
