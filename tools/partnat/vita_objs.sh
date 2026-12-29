#!/bin/bash
# Vita: the translated bodies the particle natives wrap, renamed sub_X -> tsx_X (as tools/vita_fsk_obj.sh does for the other
# natives), from the deployed object set build/sa2v-vita/obj/ into build/sa2v-vita/partnat/. Run after a re-lift / fold.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/sa2v-vita/partnat
for f in 491be0 491bf0 491160 4911e0 41c070 41b1f0; do
  /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=tsx_$f build/sa2v-vita/obj/sub_$f.o build/sa2v-vita/partnat/tsx_$f.o
done
ls -la build/sa2v-vita/partnat/ | awk '/tsx_/{print $5, $NF}'
