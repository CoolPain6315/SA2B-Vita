#!/bin/bash
# Host diagnostic (coll_job, 2026-11-15): which translated functions does the collision pair pass 0x486190 reach in practice? Builds
# build/colljob/cj_reach = cj_glue + counting wrappers for every lifted function in LIST (tools/colljob/closure.txt by default: the
# translated closure of the item responses), each object renamed sub_X -> cjr_X (same length). The counts are taken while the pass runs
# inline under coll_job=4 (sa2v_colljob.c sets sa2v_cj_inpass) and printed at exit as CJREACH lines. Run: BIN=build/colljob/cj_reach run.sh ...
set -e
cd "$(dirname "$0")/../.."
O=build/colljob; R=$O/reach; mkdir -p $R
LIST=$(cat ${1:-tools/colljob/closure.txt})
python3 -I - $R $LIST <<'PY'
import sys
R = sys.argv[1]; fs = sys.argv[2:]
c = ['#include <stdint.h>', '#include <stdio.h>', '#include <stdlib.h>', 'extern volatile int sa2v_cj_inpass;']
for f in fs:
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % f, "rb").read()
    a, b = b"\0_sub_%s\0" % f.encode(), b"\0_cjr_%s\0" % f.encode()
    assert d.count(a) == 1, f
    open("%s/cjr_%s.o" % (R, f), "wb").write(d.replace(a, b))
c.append("static unsigned long long n_[%d], t_[%d];" % (len(fs), len(fs)))
for i, f in enumerate(fs):
    c.append("void *cjr_%s(void *, uint32_t, void *);" % f)
    c.append("void *sub_%s(void *s, uint32_t pc, void *g) { t_[%d]++; if (sa2v_cj_inpass) n_[%d]++; return cjr_%s(s, pc, g); }" % (f, i, i, f))
c.append("static const char *nm_[] = {%s};" % ",".join('"%s"' % f for f in fs))
c.append("static void dump(void) { for (int i = 0; i < %d; i++) if (n_[i] || t_[i]) fprintf(stderr, \"CJREACH %%s in-pass %%llu all %%llu\\n\", nm_[i], n_[i], t_[i]); }" % len(fs))
c.append("extern void (*sa2v_reach_dump_p)(void); __attribute__((constructor)) static void reg(void) { sa2v_reach_dump_p = dump; }")
open("%s/reach.c" % R, "w").write("\n".join(c) + "\n")
PY
clang -O1 -w -c -o $R/reach.o $R/reach.c
# the cj_glue link line with the reach objects first (they define sub_X; the archive's members are then not pulled)
L=build/link-all-host; B=build/bootstage
RTO=$(cat $O/rto.txt)
clang -o $O/cj_reach $R/reach.o $R/cjr_*.o $O/stubs.o $RTO $O/sa2v_collnat.o $O/sa2v_collresp.o $O/sa2v_collresp2.o $O/sa2v_colljob.o $O/sa2v_jobtwin.o $O/twin/*.o $O/census.o $O/prof_glue.o $O/sa2v_prof.o $O/sa2v_bootstage.o $O/wssky_stub.o \
  $B/bst_434160.o $B/bst_4436a0.o $B/bst_426760.o $O/cjx_*.o $O/tsx_*.o $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/table.o $L/libsa2v_lifted.a
echo "built $O/cj_reach"
