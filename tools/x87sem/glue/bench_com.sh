#!/bin/bash
# Host micro-benchmark of the D3D9 COM call path (see bench_com.c). Argument: calls per measurement (default 2,000,000).
set -e
cd "$(dirname "$0")/../../.."
O=build/x87sem/bench_com; mkdir -p $O
SRCS=$(python3 -I - <<'PY'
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
clang -O2 -w ${BENCH_CFLAGS:-} -include build/x87sem/offsets_host.h -Ibuild/x87sem -Itools/x87sem/glue $INC -pthread \
  tools/x87sem/glue/bench_com.c tools/x87sem/glue/sa2v_glue.c $SRCS -o $O/bench_com
$O/bench_com ${1:-2000000}
