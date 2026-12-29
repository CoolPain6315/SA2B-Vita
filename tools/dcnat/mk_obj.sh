#!/bin/bash
# dc_nat (sa2v_dcnat.c): the renamed translated bodies tsx_X the Vita build links, from the IC link's hot archive (the code the build
# really runs, falling back to the full lifted archive). Output <OBJROOT>/dcnat/ (default build/sa2v-vita). Nothing is deleted.
set -e
cd "$(dirname "$0")/../.."
AR=/usr/local/vitasdk/bin/arm-vita-eabi-ar; OC=/usr/local/vitasdk/bin/arm-vita-eabi-objcopy
L=${SA2V_LINK_DIR:-build/link-vita-neon4c-ic}; D=${1:-build/sa2v-vita}/dcnat; W=$(mktemp -d); mkdir -p "$D"
for f in 781860 784bc0 4ef890 4edc60 4eea90; do
  ( cd $W && { $AR x "$OLDPWD/$L/libsa2v_hot.a" sub_$f.o 2>/dev/null || $AR x "$OLDPWD/$L/libsa2v_lifted.a" sub_$f.o; } )
  $OC --redefine-sym sub_$f=tsx_$f $W/sub_$f.o "$D/tsx_$f.o"
done
