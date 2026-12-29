#!/bin/bash
# chunkglue (2026-10-30; copy of tools/drawwrap/callees.sh): the set and its external callees (from the listings: 0x41C620 ->
# 41BE30, 421030, 422590, 4225D0, 4210A0, 41C6F0, 70A520, 7A5974 + tail jump 41C070; 0x42C4D0 -> 41FA60; 0x42CA20 -> 420480 +
# tail jumps 42C170 / 42C0A0 / 42C030). The translated copies reach the tail targets through __remill_function_call /
# __remill_jump (renamed __remill_function_cgic / __remill_cgjp in the verify copies).
# The verify copies cgt_VA are made of the set AND the tail targets (the lifted set functions hold the targets inline; in
# verify the native's tail jump runs cgt_<target>, see sa2v_chunkglue.c). copies: the set + the tail targets.
# Usage: callees.sh set|ext|tail|copies|redef-arm VA   (redef: the symbol renames of the verify copy cgt_VA)
SET="41c620 42c4d0 42ca20"
EXT="41be30 41c6f0 421030 4210a0 422590 4225d0 70a520 7a5974 41fa60 420480"
TAIL="41c070 42c170 42c0a0 42c030"
case "$1" in
  set) echo $SET ;;
  ext) echo $EXT ;;
  tail) echo $TAIL ;;
  copies) echo $SET $TAIL ;;
  redef-arm) r="--redefine-sym sub_$2=cgt_$2 --redefine-sym __remill_function_call=__remill_function_cgic --redefine-sym __remill_jump=__remill_cgjp"
             for y in $SET $TAIL; do [ $y = $2 ] || r="$r --redefine-sym sub_$y=cgt_$y"; done
             for y in $EXT; do r="$r --redefine-sym sub_$y=cgc_$y"; done; echo $r ;;
  *) echo "usage: $0 set|ext|tail|redef-arm VA" >&2; exit 2 ;;
esac
