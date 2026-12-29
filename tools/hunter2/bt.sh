#!/bin/bash
# hunt2: the host harness with the hunt + hunt2 natives (EXTRA_SRC sa2v_hunt.c + sa2v_hunt2.c, tsx_ + hut_ + h2t_ copies),
# output $DL_O/prof_glue (default build/hm2). Root 0x728D70 (native under hunt2: timed through its object, NATWRAP=0).
cd "$(dirname "$0")/../.."
EW="tsx:491be0 tsx:491bf0 tsx:491160 tsx:4911e0 tsx:41c070 tsx:41b1f0 tsx:716520 tsx:42e6c0 tsx:42d340 tsx:421320 tsx:41c620 tsx:42c4d0 tsx:42ca20"
for f in $(bash tools/hunter/callees.sh set) $(bash tools/hunter2/callees.sh set); do EW="$EW tsx:$f"; done
HUT=1 HUT2=1 NATWRAP=0 DL_O=${DL_O:-build/hm2} EXTRA_WRAPS="$EW" EXTRA_SRC="runtime/native/sa2v_hunt.c ${H2_SRC:-runtime/native/sa2v_hunt2.c}" ROOTS=${ROOTS:-728d70} DEPTH=${DEPTH:-0} bash tools/hunter2/build_tree.sh
