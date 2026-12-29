#!/bin/bash
# Vita compile check (no link, nothing deployed) of the files this change touches, with the exact flags / defines / include
# directories of an existing dev CMake tree (default /Users/jamal/sa2v-cri-clean/build/ov-dfmdev), re-pointed at THIS checkout.
# Usage: tools/colljob/vita_cc_check.sh [CMAKE_BUILD_DIR]
set -e
cd "$(dirname "$0")/../.."
HERE=$(pwd)
case "$HERE" in *" "*)   # the flags are split on spaces: reach this checkout through a space-free link (CJ_CC_LINK)
  L=${CJ_CC_LINK:-${TMPDIR:-/tmp}/sa2v-colljob-cc}; ln -sfn "$HERE" "$L"; HERE=$L ;; esac
B=${1:-/Users/jamal/sa2v-cri-clean/build/ov-dfmdev}
F=$B/CMakeFiles/sa2v_game.dir/flags.make
SRCTOP=$(grep -o '\-I[^ ]*/poc/sa2v-vita/\.\./\.\./runtime/imports' $F | head -1 | sed 's#^-I##; s#/poc/sa2v-vita/\.\./\.\./runtime/imports##')
fl() { grep "^$1 = " $F | sed "s/^$1 = //" | sed "s#$SRCTOP#$HERE#g"; }
DEFS=$(fl C_DEFINES); INCS=$(fl C_INCLUDES); FLAGS=$(fl C_FLAGS)
export PATH=/usr/local/vitasdk/bin:$PATH
mkdir -p build/colljob/vita build/jobtwin/c
bash tools/jobtwin/gen.sh vita build/jobtwin/vita tools/colljob/twinset.txt
python3 -I tools/jobtwin/ctwin.py runtime/native/sa2v_collresp2.c build/jobtwin/c/sa2v_collresp2_cjf.c "480c50 47ffc0 47f920 483450 484460" "426cc0 4273b0 427470 4274e0 4275b0 427680" > /dev/null
for f in runtime/native/sa2v_collnat.c runtime/native/sa2v_collresp.c runtime/native/sa2v_collresp2.c runtime/native/sa2v_colljob.c runtime/native/sa2v_jobtwin.c build/jobtwin/vita/cjta_stubs.c build/jobtwin/c/sa2v_collresp2_cjf.c tools/x87sem/glue/sa2v_glue.c runtime/native/sa2v_cpu_sections.c runtime/crt/sa2v_heap.c poc/sa2v-vita/src/main.c; do
  o=build/colljob/vita/$(basename $f .c).vita.o; X=""; case "$f" in *_cjf.c) X="-ffp-contract=off -O2";; esac
  arm-vita-eabi-gcc $DEFS $INCS $FLAGS $X -c $f -o $o 2> build/colljob/vita/$(basename $f .c).vita.log || { cat build/colljob/vita/$(basename $f .c).vita.log | grep -E "error" | head; echo "FAIL $f"; exit 1; }
  echo "OK $f ($(grep -c warning build/colljob/vita/$(basename $f .c).vita.log) warnings) -> $o"
done
