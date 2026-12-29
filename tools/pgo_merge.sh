#!/bin/bash
# Merge a Vita PGO stream (ux0:/data/sa2v/pgo.stream, one or more sessions) into a profile directory for SA2V_PGO=use.
# usage: tools/pgo_merge.sh <generate build dir> <profile out dir> <stream> [stream...]
#   e.g. tools/pgo_merge.sh build/sa2v-vita/cmake-pgo-generate build/pgo/profile-1 build/pgo/garden.stream build/pgo/city.stream
# gcov-tool merge-stream writes (or adds to) the .gcda at the object paths embedded in the stream, i.e. inside the generate build tree.
# Rule R1: nothing is deleted; .gcda files already in the generate tree are MOVED to <out>/old-<time> first so only these streams count.
set -e
G=$1; OUT=$2; shift 2; [ -d "$G" ] && [ $# -ge 1 ] || { sed -n 2,7p "$0"; exit 2; }
GT=/usr/local/vitasdk/bin/arm-vita-eabi-gcov-tool; HERE=$(cd "$(dirname "$0")" && pwd)
G=$(cd "$G" && pwd); mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd); OLD=$OUT/old-$(date +%H%M%S)
n=0; while IFS= read -r f; do mkdir -p "$OLD/$(dirname "${f#$G/}")"; mv "$f" "$OLD/${f#$G/}"; n=$((n+1)); done < <(find "$G" -name '*.gcda')
echo "moved $n stale .gcda aside to $OLD"
for s in "$@"; do "$GT" merge-stream "$s"; echo "merged $s"; done
m=0; while IFS= read -r f; do r=${f#$G/}; mkdir -p "$OUT/$(dirname "$r")"; cp "$f" "$OUT/$r"; m=$((m+1)); done < <(find "$G" -name '*.gcda')
# GCC looks the profile up as <dir>/<object path relative to the prefix, every "/" written "#">.gcda: add those flat names
while IFS= read -r f; do r=${f#$OUT/}; cp "$f" "$OUT/$(echo "$r" | tr / '#')"; done < <(find "$OUT" -name '*.gcda' -not -path '*/old-*' -not -name '*#*' -path '*/CMakeFiles/*')
echo "$m .gcda -> $OUT (tree copies + flat '#' names)"
python3 -I "$HERE/pgo_summary.py" --runs $# $(find "$OUT" -name '*.gcda' -not -path "*/old-*")
