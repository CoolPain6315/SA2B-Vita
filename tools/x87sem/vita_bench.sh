#!/bin/bash
# Build the Vita difftest app with stock + sa2v versions of the matrix kernels, run it on the Vita, fetch and
# compare against the real-x87 reference. Usage: tools/x87sem/vita_bench.sh EVIDENCE_DIR
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$ROOT"
E_DIR="$1"; mkdir -p "$E_DIR"; V="python3 tools/vita.py"; D=build/x87sem/difftest
for f in njCalcPoint njMultiMatrix; do for t in stock sa2v; do tools/x87sem/pipeline.sh build/x87sem/lift/$f.$t.ll build/x87sem/lift/$f.$t vita >/dev/null; done; done
poc/difftest-vita/build.sh njCalcPoint:stock njCalcPoint:sa2v njMultiMatrix:stock njMultiMatrix:sa2v >/dev/null
$V ping >/dev/null || { echo "Vita not reachable"; exit 1; }
$V cmd "nosleep on" >/dev/null   # auto-suspend off (the Vita powered off once mid-test, 2026-10-22)
$V quit SAVP00004 >/dev/null; sleep 1
$V put build/difftest-vita/cmake/eboot.bin ux0:/app/SAVP00004/eboot.bin >/dev/null
curl -s -m 10 -Q "DELE ux0:/data/sa2vdiff/log.txt" "ftp://${VITA_IP:?set VITA_IP}:1337/" >/dev/null || true
$V launch SAVP00004 >/dev/null
# Poll gently: vitacompanion's FTP server stopped answering for ~15 min twice during benches with 2 s polling (2026-10-22; cause not confirmed)
for i in $(seq 1 24); do sleep 5; $V get ux0:/data/sa2vdiff/log.txt "$E_DIR/log.txt" >/dev/null 2>&1 && grep -q "^done" "$E_DIR/log.txt" && break; done
grep "ns/call" "$E_DIR/log.txt"
for f in njCalcPoint njMultiMatrix; do for t in stock sa2v; do
  $V get ux0:/data/sa2vdiff/$f.$t.vita.bin "$E_DIR/$f.$t.vita.bin" >/dev/null
  echo "$f $t vs real x87: $(python3 -I tools/x87sem/difftest/cases.py cmp $f $D/$f.cases.bin $D/$f.ref.bin "$E_DIR/$f.$t.vita.bin" | grep -v 'e\.g\.' | grep -v nanbits | tr '\n' ' ')"
done; done
