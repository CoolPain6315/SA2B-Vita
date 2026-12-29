#!/bin/bash
# Build the Vita objects of the translated game: for every VA in a function list, lift (window as boot.sh --one),
# fix_module.py, pipeline.sh ... vita (non-speculative), keep only build/sa2v-vita/obj/sub_<va>.o, then generate the
# function table + untranslated-callee stubs (from arm-vita-eabi-nm -u) in build/sa2v-vita/table.c.
# Resumable: a function whose object exists is skipped; a function that failed is listed in build/sa2v-vita/failed.txt
# (delete the line to retry). Usage:
#   tools/x87sem/glue/vita_build.sh [-j N] [FUNCTIONS.txt]     (default list build/glue-boot-02/functions.txt, N=2)
#   tools/x87sem/glue/vita_build.sh --table [FUNCTIONS.txt]    (only regenerate table.c)
#   tools/x87sem/glue/vita_build.sh --one 0xVA                 (internal)
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
O=build/sa2v-vita; W=$O/work; NM=/usr/local/vitasdk/bin/arm-vita-eabi-nm
mkdir -p $O/obj $W
if [ "$1" = "--one" ]; then
  VA=$2; X=${VA#0x}; N=vboot_$X; B=$W/$N.sa2v
  [ -f $O/obj/sub_$X.o ] && exit 0
  GZ=""; for C in build/x87sem/lift/boot_$X.sa2v.ll.gz build/x87sem/lift/boot_$(printf '%08x' $((16#$X))).sa2v.ll.gz; do [ -f $C ] && GZ=$C && break; done
  if [ -n "$GZ" ]; then gunzip -c $GZ > $B.ll   # already lifted and fixed by boot.sh (the pipeline below is what changes)
  else
    if ! LIFT_BEFORE=${BOOT_BEFORE:-0x4000} tools/x87sem/lift.sh build/x87sem/sa2v $VA $N ${BOOT_WINDOW:-0xF000} >/dev/null 2>&1; then
      echo "$VA lift" >> $O/failed.txt; exit 0; fi
    mv build/x87sem/lift/$N.sa2v.ll $B.ll
    python3 -I tools/x87sem/glue/fix_module.py $B.ll $VA
  fi
  if tools/x87sem/pipeline.sh $B.ll $B vita > $B.log 2>&1; then
    mv $B.vita.o $O/obj/sub_$X.o; echo "$VA $(tail -1 $B.log | sed 's/.*text_bytes=//')" >> $O/sizes.tsv
  else echo "$VA pipeline" >> $O/failed.txt; mv $B.log $O/fail_$X.log; fi
  rm -f $B.*   # ~1 MB of IR per function: keep only the object
  exit 0
fi
J=2
if [ "$1" = "-j" ]; then J=$2; shift 2; fi
TABLE_ONLY=0; if [ "$1" = "--table" ]; then TABLE_ONLY=1; shift; fi
LIST=${1:-build/glue-boot-02/functions.txt}
# canonical VA spelling (0x%x): the list may hold 0x007abd56 and 0x7abd56 for the same function
SORTED=$(python3 -I -c "import sys; print('\n'.join('0x%x' % v for v in sorted(set(int(x, 16) for x in open(sys.argv[1]).read().split()))))" "$LIST")
for F in $O/obj/sub_0*.o; do [ -f "$F" ] || continue; C=$O/obj/sub_$(printf '%x' $((16#$(basename $F .o | sed s/sub_//)))).o; if [ -f $C ]; then rm -f $F; else mv $F $C; fi; done
if [ $TABLE_ONLY = 0 ]; then
  echo "$SORTED" | while read VA; do [ -f $O/obj/sub_${VA#0x}.o ] || grep -q "^$VA " $O/failed.txt 2>/dev/null || echo $VA; done \
    | xargs -P$J -n1 "$0" --one
fi
# table: functions with an object; every other referenced sub_X (callee, or a function that failed) -> trapping stub
T=$O/table.c; echo '#include "sa2v_glue.h"' > $T
HAVE=""; for VA in $SORTED; do [ -f $O/obj/sub_${VA#0x}.o ] && HAVE="$HAVE $VA"; done
for VA in $HAVE; do echo "void *sub_${VA#0x}(void *, uint32_t, void *);" >> $T; done
$NM -u $O/obj/*.o 2>/dev/null | sed -n 's/^ *U *_\{0,1\}\(sub_[0-9a-f]*\)$/\1/p' | sort -u > $O/undef.txt
for S in $(cat $O/undef.txt); do
  V=${S#sub_}; case " $HAVE " in *" 0x$V "*) continue;; esac
  echo "void sa2v_glue_fatal(const char *); void *$S(void *s, uint32_t pc, void *m) { (void)s; (void)pc; sa2v_glue_fatal(\"call to 0x$V: no translated function there\"); return m; }" >> $T
done
echo 'const sa2v_glue_fn sa2v_glue_table[] = {' >> $T
for VA in $HAVE; do echo "  {$VA, sub_${VA#0x}}," >> $T; done
echo '};' >> $T
echo 'const unsigned sa2v_glue_table_n = sizeof sa2v_glue_table / sizeof sa2v_glue_table[0];' >> $T
echo "objects: $(ls $O/obj | wc -l), failed: $(sort -u $O/failed.txt 2>/dev/null | wc -l), table entries: $(echo $HAVE | wc -w), stubs: $(grep -c 'sa2v_glue_fatal(\"call' $T)"
