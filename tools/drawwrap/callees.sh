#!/bin/bash
# drawwrap: the set and its external direct callees (from the listings: 0x716520 -> 426E40; 0x42E6C0 -> 42F640, 42D500;
# 0x42D340 -> 426BF0, 424350, 426E40, 41B1F0; 0x421320 -> 7A7E65, 421D40, 423490; 0x41C070 / 0x867D60: indirect only).
# Usage: callees.sh set|ext|redef-host VA|redef-arm VA   (redef: the symbol renames of the verify copy dwt_VA)
SET="716520 42e6c0 42d340 421320 41c070 867d60"
EXT="426e40 42f640 42d500 426bf0 424350 41b1f0 7a7e65 421d40 423490"
case "$1" in
  set) echo $SET ;;
  ext) echo $EXT ;;
  redef-arm) r="--redefine-sym sub_$2=dwt_$2 --redefine-sym __remill_function_call=__remill_function_dwic"
             for y in $SET; do [ $y = $2 ] || r="$r --redefine-sym sub_$y=dwt_$y"; done
             for y in $EXT; do r="$r --redefine-sym sub_$y=dwc_$y"; done; echo $r ;;
  *) echo "usage: $0 set|ext|redef-arm VA" >&2; exit 2 ;;
esac
