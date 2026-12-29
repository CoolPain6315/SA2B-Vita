#!/bin/bash
# Vita compile check (no link, nothing deployed) of the files this change touches, with the exact flags / defines / include
# directories of an existing dev CMake tree (default /Users/jamal/sa2v-ov26-packet/build/ov-pk1), re-pointed at THIS checkout.
# Usage: tools/ticknat/vita_cc_check.sh [CMAKE_BUILD_DIR]
set -e
cd "$(dirname "$0")/../.."
HERE=$(pwd)
case "$HERE" in *" "*)   # the flags are split on spaces: reach this checkout through a space-free link (SN_CC_LINK)
  L=${SN_CC_LINK:-${TMPDIR:-/tmp}/sa2v-ticknat-cc}; ln -sfn "$HERE" "$L"; HERE=$L ;; esac
B=${1:-/Users/jamal/sa2v-ov26-packet/build/ov-pk1}
F=$B/CMakeFiles/sa2v_game.dir/flags.make
SRCTOP=$(grep -o '\-I[^ ]*/poc/sa2v-vita/\.\./\.\./runtime/imports' $F | head -1 | sed 's#^-I##; s#/poc/sa2v-vita/\.\./\.\./runtime/imports##')
fl() { grep "^$1 = " $F | sed "s/^$1 = //" | sed "s#$SRCTOP#$HERE#g"; }
DEFS=$(fl C_DEFINES); INCS=$(fl C_INCLUDES); FLAGS=$(fl C_FLAGS)
export PATH=/usr/local/vitasdk/bin:$PATH
mkdir -p build/ticknat
for f in runtime/native/sa2v_ticknat.c poc/sa2v-vita/src/main.c; do
  o=build/ticknat/$(basename $f .c).vita.o
  arm-vita-eabi-gcc $DEFS $INCS $FLAGS -c $f -o $o 2> build/ticknat/$(basename $f .c).vita.log || { cat build/ticknat/$(basename $f .c).vita.log | grep -E "error" | head; echo "FAIL $f"; exit 1; }
  echo "OK $f ($(grep -c warning build/ticknat/$(basename $f .c).vita.log) warnings) -> $o"
done
