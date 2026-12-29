#!/bin/bash
# collresp2: the renamed translated handlers the Vita build links (sub_X -> tsx_X, arm-vita-eabi-objcopy --redefine-sym) from
# the main repo's deployed object set build/sa2v-vita/obj (read only; Thumb-folded, rc19+). Output: build/collresp2/vita/
# in this worktree (tools/collresp2/build_head.sh copies them into the build checkout's build/sa2v-vita/collresp2/).
set -e
cd "$(dirname "$0")/../.."
R="/Users/jamal/Sonic Adventure 2 PS Vita"; O=build/collresp2/vita; mkdir -p $O
for f in 480c50 47ffc0 47f920 483450 484460; do
  /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=tsx_$f "$R/build/sa2v-vita/obj/sub_$f.o" $O/tsx_$f.o
  /usr/local/vitasdk/bin/arm-vita-eabi-nm $O/tsx_$f.o | grep -q " T tsx_$f$" || { echo "tsx_$f missing in $O/tsx_$f.o"; exit 1; }
done
ls $O
