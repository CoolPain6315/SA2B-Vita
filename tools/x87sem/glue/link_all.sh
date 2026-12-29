#!/bin/bash
# Link test_glue from ALL translated objects at once (whole-program), efficiently for ~20,000 objects.
#   tools/x87sem/glue/link_all.sh host OUTDIR   -> OUTDIR/test_glue  (host build, like boot.sh but one link)
#   tools/x87sem/glue/link_all.sh vita OUTDIR   -> OUTDIR/{table.c,libsa2v_lifted.a}: the Vita inputs only
#                                                  (the CMake in poc/sa2v-vita does the final link, see below)
# How: link_table.py scans the objects with a few chunked nm calls (no per-symbol shell work), drops objects that
# redefine a symbol (reported in OUTDIR/report.txt), writes table.c (sorted table + trapping stubs for undefined sub_
# callees). The objects go into a static archive that is updated incrementally (only new/changed objects are added with
# ar; the command line never holds object names). The runtime sources are compiled once into OUTDIR/rt/*.o and reused.
# Everything runs single-job; wrap the call in `nice -n 19` while a translation job is running.
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
TARGET=${1:?host|vita}; OUT=${2:?outdir}; mkdir -p "$OUT/rt"
G=tools/x87sem/glue
if [ "$TARGET" = host ]; then
  LIFT=build/x87sem/lift; NM=nm; AR=ar; RANLIB=ranlib; CC=clang
  find $LIFT -name 'boot_*.sa2v.host.o' | sort > $OUT/allobjs.txt
elif [ "$TARGET" = vita ]; then
  NM=/usr/local/vitasdk/bin/arm-vita-eabi-nm; AR=/usr/local/vitasdk/bin/arm-vita-eabi-ar
  RANLIB=/usr/local/vitasdk/bin/arm-vita-eabi-ranlib
  find -H "${SA2V_OBJ_DIR:-build/sa2v-vita/obj}" -name 'sub_*.o' | sort > "$OUT/allobjs.txt"   # SA2V_OBJ_DIR: a test object dir
else echo "target must be host or vita" >&2; exit 2; fi
# skip an object another process is still writing (empty or younger than 2 s)
find $(cat $OUT/allobjs.txt) -size +0 -mtime -2s 2>/dev/null | sort > $OUT/young.txt || true
grep -vxFf $OUT/young.txt $OUT/allobjs.txt > $OUT/cand.txt || cp $OUT/allobjs.txt $OUT/cand.txt
# jump-table owners lifted with their labels (tools/x87sem/jt_link.py): a reached-set seed also takes each label's
# owner, and the table sends every label to its owner's entry switch
if [ -n "$SA2V_TABLE_SEED" ]; then
  python3 -I tools/x87sem/jt_link.py seed "$SA2V_TABLE_SEED" $OUT/seed_jt.txt $TARGET
  export SA2V_TABLE_SEED=$OUT/seed_jt.txt
fi
python3 -I $G/link_table.py $NM $OUT @$OUT/cand.txt
python3 -I tools/x87sem/jt_link.py table $OUT $TARGET
# static archive, incrementally: add the objects newer than the archive (all of them the first time)
A=$OUT/libsa2v_lifted.a
if [ -f $A ]; then
  # drop-outs (objects no longer wanted) require a rebuild; otherwise only add what is new
  $AR t $A 2>/dev/null | grep -v "^__.SYMDEF" | sort > $OUT/members.txt; sed 's|.*/||' $OUT/objs.txt | sort > $OUT/want.txt
  if [ -n "$(comm -23 $OUT/members.txt $OUT/want.txt)" ]; then rm -f $A; fi
fi
if [ -f $A ]; then   # objects missing from the archive (by name) plus objects rebuilt since the archive was written
  awk -F/ 'NR==FNR{m[$0]=1;next} !($NF in m)' $OUT/members.txt $OUT/objs.txt > $OUT/add.txt
  # Build worktrees use a symlink to the shared object directory. Follow that command-line directory so rebuilt
  # members replace their archived copies, rather than silently retaining old translated code.
  # (awk hash join, not `grep -xFf objs.txt`: BSD grep with a 22k-line fixed-string pattern file took >10 min when
  # 14k objects were newer than the archive, 2026-10-27 whole-program rebuild; awk does it in a second)
  find -H "$(dirname "$(head -1 "$OUT/objs.txt")")" -name '*.o' -newer "$A" | awk 'NR==FNR{w[$0]=1;next} ($0 in w)' "$OUT/objs.txt" - >> "$OUT/add.txt" || true
  sort -u $OUT/add.txt -o $OUT/add.txt
else cp $OUT/objs.txt $OUT/add.txt; fi
echo "archive: adding $(wc -l < $OUT/add.txt | tr -d ' ') objects"
if [ -s $OUT/add.txt ]; then
  # xargs batches the ar calls under the argument-length limit (ar rc updates an existing member of the same name)
  xargs -n 2000 $AR rcS $A < $OUT/add.txt
  $RANLIB $A
fi
# Hot-first link order (rc22): the 2,123 folded Thumb objects (hot 987 + warm 1,136, names in tools/vita/hot_thumb_objs.txt) go into
# their own small archive that the CMake links BEFORE the big one, so they sit right after the runtime .text and the hot->hot
# calls stay in bl range (fast-path veneer sites 1,994 -> ~500; Vita 2 measured -0.2/-0.25 ms core 0). Same objects, same symbols,
# only the order differs. SA2V_HOTFIRST=0 turns it off (the archive is moved aside, never deleted).
if [ "$TARGET" = vita ]; then
  H=$OUT/libsa2v_hot.a
  if [ "${SA2V_HOTFIRST:-1}" = 1 ] && [ -f $G/../../vita/hot_thumb_objs.txt ]; then
    awk -F/ 'NR==FNR{p[$NF]=$0;next} ($0 in p){print p[$0]}' $OUT/objs.txt $G/../../vita/hot_thumb_objs.txt > $OUT/hot_objs.txt
    [ -f $H.new ] && mv -f $H.new $H.new.old
    xargs -n 2000 $AR rcS $H.new < $OUT/hot_objs.txt   # members in list order (sorted by name)
    $RANLIB $H.new; mv -f $H.new $H; echo "hot-first archive: $(wc -l < $OUT/hot_objs.txt | tr -d ' ') objects"
  elif [ -f $H ]; then mv -f $H $H.off; echo "hot-first off: archive moved to $H.off"; fi
fi
[ "$TARGET" = vita ] && { echo "vita: table.c + archive ready in $OUT (poc/sa2v-vita CMake links them from build/link-all-vita)"; exit 0; }

# --- host link ---
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP", "NATIVE"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split() if f.endswith(".c")]
print(" ".join(out))
PY
)
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC"
STATIC="$G/test_glue.c $G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
RTO=""
# the newest header anywhere in the runtime/glue: a header change (a struct grew) must rebuild every object, or the
# objects disagree on layouts (a stale rt object read rt->cwd from the wrong offset, 2026-10-23)
HNEW=$(ls -t $(find runtime tools/x87sem/glue build/x87sem -maxdepth 3 -name '*.h' -not -path '*/build/*' 2>/dev/null) build/x87sem/offsets_host.h 2>/dev/null | head -1)
for S in $RT_SRCS $STATIC; do   # compile each runtime source once; recompile when the source or any header is newer
  O=$OUT/rt/$(echo $S | tr '/' '_').o; RTO="$RTO $O"
  [ -f $O ] && [ $O -nt $S ] && [ $O -nt "$HNEW" ] || $CC $FLAGS -c -o $O $S
done
$CC -O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC -c -o $OUT/table.o $OUT/table.c
TSXO=$(tools/x87sem/glue/host_tsx.sh $OUT/tsx)   # renamed bodies the natives wrap (tsx_*)
$CC -o $OUT/test_glue $RTO $OUT/table.o $TSXO $A
echo "linked $OUT/test_glue"
