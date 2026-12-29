#!/bin/bash
# Lift one function of the DRM-free SA2 exe with Remill 5.0.7 using a chosen x86 semantics bitcode.
# Usage: tools/x87sem/lift.sh SEMANTICS_DIR 0xVA NAME [MAX_BYTES]   (env LIFT_BEFORE=0xN: the window starts N bytes
#        before VA, for functions that branch backwards; the entry stays VA)  -> build/x87sem/lift/NAME.<semtag>.ll
#        (env LIFT_JT=build/x87sem/jt/tables.json: lift a jump-table owner with its labels, writes NAME.jt.json for
#        tools/x87sem/jt_dispatch.py; see the comment in the window code below)
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$ROOT"
SEM="$1"; VA="$2"; NAME="$3"; MAX="${4:-0x400}"; TAG="$(basename "$SEM")"
# a window that starts before VA never reaches below the start of .text (0x401000)
if [ -n "$LIFT_BEFORE" ] && [ $(( VA - LIFT_BEFORE )) -lt $(( 0x401000 )) ]; then LIFT_BEFORE=$(printf '0x%x' $(( VA - 0x401000 ))); fi
EXE=game-files/steam/sonic2app.exe.unpacked.exe
mkdir -p build/x87sem/lift
rm -f build/x87sem/lift/$NAME.jt.json
if [[ "$NAME" == syn_* ]]; then
HEX=$(python3 -I -c "import sys; sys.path.insert(0,'tools/x87sem/difftest'); import cases; print(cases.SYN['$NAME'])")
else
HEX=$(python3 -I -c "
import struct
b=open('$EXE','rb').read(); va=int('$VA',16)-int('${LIFT_BEFORE:-0}',16)
# VA -> file offset through the section table (functions also live outside .text: the PSFD00 section at 0x871000)
lf=struct.unpack_from('<I',b,0x3C)[0]; nsec=struct.unpack_from('<H',b,lf+6)[0]; osz=struct.unpack_from('<H',b,lf+20)[0]
off=None; entry=int('$VA',16)
for i in range(nsec):
    q=lf+24+osz+40*i; vs,sva,raw,ptr=struct.unpack_from('<IIII',b,q+8); sva+=0x400000
    if sva<=entry<sva+raw: va=max(va,sva); off=ptr+va-sva; end=ptr+raw
if off is None: raise SystemExit('VA outside the file sections')
# LIFT_JT=tables.json (tools/x87sem/jt_tables.py --plan): a function owning switch jump tables is lifted from a stub
# placed just after its code (jz label_1 ... jz label_n; jmp VA) so that every table label becomes a block of the same
# lifted function (tools/x87sem/jt_dispatch.py then dispatches on them). The window is cut at the stub.
import json, os
jt = json.load(open('$LIFT_JT')).get('0x%x' % entry) if os.environ.get('LIFT_JT') else None
data = b[off:min(end, off+int('$MAX',16))]
if jt:
    lo, stub = int(jt['start'], 16), int(jt['stub'], 16); labels = [int(x, 16) for x in jt['labels']]
    if lo < va: raise SystemExit('jt: code starts before the window')
    data = b[off + lo - va:off + stub - va]; va = lo
    code = bytearray()
    for i, l in enumerate(labels): code += bytes([0x0F, 0x84]) + struct.pack('<i', l - (stub + 6 * i + 6))
    code += bytes([0xE9]) + struct.pack('<i', entry - (stub + 6 * len(labels) + 5))
    data = data + bytes(code)
    if len(data) > int('$MAX', 16): raise SystemExit('jt: window too large')
    json.dump({'va': '0x%x' % entry, 'stub': '0x%x' % stub, 'labels': jt['labels']}, open('build/x87sem/lift/$NAME.jt.json', 'w'))
    print('%x' % stub, file=open('build/x87sem/lift/$NAME.entry', 'w'))
print('%x' % va, file=open('build/x87sem/lift/$NAME.start','w'))
print(data.hex())")
fi
# a long-running container for this semantics (tools/x87sem/lift_server.sh start SEM) saves a container start per lift
if [ "$(docker inspect -f '{{.State.Running}}' sa2v-lift-$TAG 2>/dev/null)" = true ]; then RUN=(docker exec sa2v-lift-$TAG)
else RUN=(docker run --rm -v "$ROOT/build:/b" -v "$ROOT/$SEM/x86.bc:/usr/local/share/remill/14/semantics/x86.bc:ro" sa2v-remill); fi
START=0x$(cat build/x87sem/lift/$NAME.start 2>/dev/null || printf '%x' $(( VA - ${LIFT_BEFORE:-0} )))
ENTRY=$VA; [ -f build/x87sem/lift/$NAME.entry ] && ENTRY=0x$(cat build/x87sem/lift/$NAME.entry)   # jump-table stub
"${RUN[@]}" remill-lift-14 --arch x86 --os windows --address $START --entry_address $ENTRY --bytes $HEX --ir_out /b/x87sem/lift/$NAME.$TAG.ll >/dev/null 2>&1
rm -f build/x87sem/lift/$NAME.start build/x87sem/lift/$NAME.entry
ls -la build/x87sem/lift/$NAME.$TAG.ll | awk '{print $5, $9}'
