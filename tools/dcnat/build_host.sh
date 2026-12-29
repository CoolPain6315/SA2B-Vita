#!/bin/bash
# Host harness for dc_nat (runtime/native/sa2v_dcnat.c): tools/native/build_host.sh's native-engine harness (boot_stage binary, no graphics) plus
# sa2v_dcnat.c, the renamed translated bodies tsx_X (NTICK_TSX) and tools/dcnat/host_stubs.c. Output build/native/dc_glue. Run: tools/dcnat/run.sh LOG
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/dcnat
clang -O1 -w -c -o build/dcnat/host_stubs.o tools/dcnat/host_stubs.c
NE_OUT=dc_glue NTICK_MODS="sa2v_dcnat" NTICK_TSX="781860 784bc0 4ef890 4edc60 4eea90" \
  NE_LDFLAGS="build/dcnat/host_stubs.o -Wl,-undefined,dynamic_lookup -Wl,-U,_sa2v_hh_host_report -Wl,-U,_sa2v_shspr_report -Wl,-U,_sa2v_shcull_report -Wl,-U,_sa2v_shpre_report" \
  bash tools/native/build_host.sh
