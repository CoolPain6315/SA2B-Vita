#!/bin/bash
# An object root for the eboot CMake (-DSA2V_VITA_OBJROOT=FARM) from a rebuilt object dir: FARM/obj -> OBJDIR, and every renamed
# translated object the CMake links from build/sa2v-vita/{aud2,fsk,cdx,nsh,shn,walk,xlu,objnat,...} remade from OBJDIR with the
# same symbol renames (objcopy --redefine-sym sub_VA=PREFIX_VA; chs/sup_720090.o also renames its callee sub_429710). Needed
# for the fx x87 layout (tools/x87sem/x87_layout.py): a renamed copy of a remill-layout object would read the x87 registers
# 6 bytes off. FX=1 writes the X87_LAYOUT_FX marker the CMake checks (-DSA2V_X87_FX=ON).
#   tools/x87sem/x87fx/make_farm.sh OBJDIR FARM [SRCROOT=build/sa2v-vita]
# Checks: every renamed object of SRCROOT is remade (same file names), and each new one defines the same global symbol
# names as the original (prints SYMDIFF otherwise and exits 1). Undefined references may differ with the recipe (CUR_FN=off
# drops sa2v_cur_fn, Thumb adds __sa2v_round24_wide / __aeabi_unwind_cpp_pr1): counted, and the eboot link resolves them.
set -e
cd "$(dirname "$0")/../../.."
OBJ=$(cd "$1" && pwd); FARM=$2; SRC=${3:-build/sa2v-vita}
OC=/usr/local/vitasdk/bin/arm-vita-eabi-objcopy; NM=/usr/local/vitasdk/bin/arm-vita-eabi-nm
mkdir -p "$FARM"; [ -e "$FARM/obj" ] || ln -s "$OBJ" "$FARM/obj"
bad=0; n=0; u=0
for d in aud2 aud2m bst cdx chs camnat collnat collresp envnat fld fsk nsh objnat randnat setnat shn sjnat skelnat vmsrv walk wsk xlu; do
  [ -d "$SRC/$d" ] || continue
  mkdir -p "$FARM/$d"
  for f in "$SRC/$d"/*.o; do
    b=$(basename "$f" .o); p=${b%%_*}; va=${b#*_}
    if [ "$p" = sub ]; then cp "$OBJ/sub_$va.o" "$FARM/$d/$b.o"
    elif [ "$b" = sup_720090 ]; then "$OC" --redefine-sym sub_720090=sup_720090 --redefine-sym sub_429710=sup_429710 "$OBJ/sub_$va.o" "$FARM/$d/$b.o"
    else "$OC" --redefine-sym sub_$va=${p}_$va "$OBJ/sub_$va.o" "$FARM/$d/$b.o"; fi
    if [ "$($NM -g --defined-only "$f" | awk '{print $NF}' | sort | tr '\n' ' ')" != "$($NM -g --defined-only "$FARM/$d/$b.o" | awk '{print $NF}' | sort | tr '\n' ' ')" ]; then
      echo "SYMDIFF $d/$b"; bad=1; fi
    [ "$($NM -u "$f" | awk '{print $NF}' | sort | tr '\n' ' ')" = "$($NM -u "$FARM/$d/$b.o" | awk '{print $NF}' | sort | tr '\n' ' ')" ] || u=$((u + 1))
    n=$((n + 1))
  done
done
[ "${FX:-0}" = 1 ] && echo "x87 slot layout fx (tools/x87sem/x87_layout.py); objects from $OBJ" > "$FARM/X87_LAYOUT_FX"
echo "farm $FARM: $n renamed objects remade from $OBJ ($u with other undefined references)"
exit $bad
