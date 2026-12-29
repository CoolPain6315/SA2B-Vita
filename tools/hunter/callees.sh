#!/bin/bash
# hunt (2026-10-31): the hunter native set (runtime/native/sa2v_hunt.c) and its external callees (union of the lifted objects'
# sub_ references, build/x87sem lift, rc29). The verify copies hut_VA = the translated set with callees renamed: inside the set
# hut_*, outside huc_* (replay stubs in sa2v_hunt.c). Usage: callees.sh set|ext|redef-arm VA
SET="48e8c0 494df0 4951c0 461f10"
EXT="4273b0 4274e0 4275b0 427680 45a870 476cc0 476d80 47cd60 7acde0 426cc0 48c290 77fc30 427470 427750 48af70 48b020 48b130 48b230 77f3a0 7bdee0 8287c0 8290a0 859b6a 86bc80 4469e0 44b260 463870 463ee0 464680 464960 464b60 464c70 464cc0 464e30 4659a0 465db0 468e70 468fa0 48baf0 48ce40 77fba0 780310 86bf10"
case "$1" in
  set) echo $SET ;;
  ext) echo $EXT ;;
  redef-arm) r="--redefine-sym sub_$2=hut_$2 --redefine-sym sa2v_preempt_flag=hu_nopreempt_flag"
             for y in $SET; do [ $y = $2 ] || r="$r --redefine-sym sub_$y=hut_$y"; done
             for y in $EXT; do r="$r --redefine-sym sub_$y=huc_$y"; done; echo $r ;;
  *) echo "usage: $0 set|ext|redef-arm VA" >&2; exit 2 ;;
esac
