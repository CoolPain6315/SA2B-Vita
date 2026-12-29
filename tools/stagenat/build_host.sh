#!/bin/bash
# Host game harness (tools/profile/build_mods_ss.sh) WITH runtime/native/sa2v_stagenat.c: its translated bodies renamed tsx_<va>
# (the same Mach-O string-table patch the other wrapped natives use), output dir build/mods-sn (run with
# SA2V_MODS_W=build/mods-sn/w, SA2V_STAGE_NAT=bits, tools/profile/run_mods.sh). For the whole-run identity checks of stage_nat.
set -e
cd "$(dirname "$0")/../.."
T=build/stagenat/build_mods_sn.sh
mkdir -p build/stagenat
sed -e 's|^WRAPS="|WRAPS="tsx:4d55a0 tsx:4e69b0 tsx:7962b0 tsx:647790 tsx:46c730 tsx:6368b0 tsx:82f6e0 tsx:647ca0 tsx:6475a0 tsx:640730 tsx:41fde0 |' \
    -e 's|for m in sa2v_bootstage |for m in sa2v_stagenat sa2v_bootstage |' tools/profile/build_mods_ss.sh > $T
grep -q 'tsx:647ca0' $T
grep -q 'in sa2v_stagenat ' $T
SA2V_MODS_O=${SA2V_MODS_O:-build/mods-sn} bash $T
