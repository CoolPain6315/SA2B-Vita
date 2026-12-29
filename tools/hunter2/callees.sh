#!/bin/bash
# hunt2 (2026-10-31): the hunt2 native set (runtime/native/sa2v_hunt2.c) and its external callees (tools/hunter2/ext.txt,
# written by tools/hunter2/gen.sh from the generated code). The verify copies h2t_VA = the translated set with callees
# renamed: inside the set h2t_*, outside h2c_* (replay stubs in sa2v_hunt2.c), the dispatcher's indirect call / jump
# ___remill_function_h2ic / ___remill_h2jp. Usage: callees.sh set|ext|redef-arm VA
cd "$(dirname "$0")/../.."
SET="728d70 72a520 7358a0 461060"
EXT=$(cat tools/hunter2/ext.txt 2>/dev/null)
case "$1" in
  set) echo $SET ;;
  ext) echo $EXT ;;
  redef-arm) r="--redefine-sym sub_$2=h2t_$2 --redefine-sym sa2v_preempt_flag=h2_nopreempt_flag"
             r="$r --redefine-sym __remill_function_call=__remill_function_h2ic --redefine-sym __remill_jump=__remill_h2jp"
             for y in $SET; do [ $y = $2 ] || r="$r --redefine-sym sub_$y=h2t_$y"; done
             for y in $EXT; do r="$r --redefine-sym sub_$y=h2c_$y"; done; echo $r ;;
  *) echo "usage: $0 set|ext|redef-arm VA" >&2; exit 2 ;;
esac
