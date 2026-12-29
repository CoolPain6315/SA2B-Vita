#!/bin/bash
# hunt: the host harness with the hunt natives (EXTRA_SRC sa2v_hunt.c, tsx_ + hut_ copies), output build/hm/prof_glue
cd "$(dirname "$0")/../.."
EW="tsx:491be0 tsx:491bf0 tsx:491160 tsx:4911e0 tsx:41c070 tsx:41b1f0 tsx:716520 tsx:42e6c0 tsx:42d340 tsx:421320 tsx:41c620 tsx:42c4d0 tsx:42ca20"
for f in $(bash tools/hunter/callees.sh set); do EW="$EW tsx:$f"; done
HUT=1 DL_O=${DL_O:-build/hm} EXTRA_WRAPS="$EW" EXTRA_SRC="${HU_SRC:-runtime/native/sa2v_hunt.c}" ROOTS=${ROOTS:-728d70} DEPTH=${DEPTH:-8} bash tools/hunter/build_tree.sh
