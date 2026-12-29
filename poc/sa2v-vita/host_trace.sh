#!/bin/bash
# Host reference for the Vita run: tools/x87sem/glue/test_glue.c plus an import trace, linked like boot.sh does
# with the host objects of the same function list (build/sa2v-vita/functions.txt). Output: build/sa2v-vita/host/trace.txt
cd "$(dirname "$0")/../.."
H=build/sa2v-vita/host; mkdir -p $H
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split() if f.endswith(".c")]
print(" ".join(out))
PY
)
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
T=$H/table.c; echo '#include "sa2v_glue.h"' > $T; OBJS=""; HAVE=""
for VA in $(python3 -I -c "import sys; print(' '.join('0x%x' % v for v in sorted(set(int(x,16) for x in open('build/sa2v-vita/functions.txt').read().split()))))"); do
  O=build/x87sem/lift/boot_${VA#0x}.sa2v.host.o; P=build/x87sem/lift/boot_$(printf '%08x' $VA).sa2v.host.o
  [ -f $O ] || O=$P
  [ -f $O ] && { OBJS="$OBJS $O"; HAVE="$HAVE $VA"; echo "void *sub_${VA#0x}(void *, uint32_t, void *);" >> $T; }
done
for S in $(nm -u $OBJS 2>/dev/null | sed -n 's/^ *_\{0,1\}\(sub_[0-9a-f]*\)$/\1/p' | sort -u); do V=${S#sub_}; case " $HAVE " in *" 0x$V "*) continue;; esac
  echo "void sa2v_glue_fatal(const char *); void *$S(void *s, uint32_t pc, void *m) { (void)s; (void)pc; sa2v_glue_fatal(\"call to 0x$V: no translated function there\"); return m; }" >> $T; done
echo 'const sa2v_glue_fn sa2v_glue_table[] = {' >> $T; for VA in $HAVE; do echo "  {$VA, sub_${VA#0x}}," >> $T; done
echo '};' >> $T; echo 'const unsigned sa2v_glue_table_n = sizeof sa2v_glue_table / sizeof sa2v_glue_table[0];' >> $T
clang -O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -Itools/x87sem/glue $INC -o $H/test_glue_trace \
  poc/sa2v-vita/host_trace.c tools/x87sem/glue/sa2v_glue.c $T $OBJS $RT_SRCS \
  research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c || exit 1
SA2V_REC=$H/rec.sa2s SA2V_MAX_SECONDS=${1:-30} $H/test_glue_trace game-files/steam/sonic2app.exe.unpacked.exe pe > $H/trace.txt 2>&1; echo "rc=$?"; grep -v "^T " $H/trace.txt | tail -5; grep -c "^T " $H/trace.txt
