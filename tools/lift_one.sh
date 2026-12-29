#!/bin/bash
# Lift one function of the DRM-free SA2 exe with the pinned Remill (docker image sa2v-remill), apply
# OpenSA2's x87 double-mode pass, compile for the Vita CPU, and print x86 bytes vs ARM bytes.
# Usage: tools/lift_one.sh 0xVA name [max_bytes]
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
VA=$1; NAME=$2; MAX=${3:-0x400}
EXE=game-files/steam/sonic2app.exe.unpacked.exe
mkdir -p build/lift
HEX=$(python3 -I -c "
import sys; b=open('$EXE','rb').read(); va=int('$VA',16); off=va-0x401000+0x400
print(b[off:off+int('$MAX',16)].hex())")
docker run --rm -v "$ROOT/build:/b" sa2v-remill remill-lift-14 --arch x86 --os windows --address $VA --bytes $HEX --ir_out /b/lift/$NAME.ll >/dev/null 2>&1
python3 -I research/OpenSA2/tools/s8/f80_double.py rewrite build/lift/$NAME.ll build/lift/$NAME.dbl.ll >/dev/null
clang -target thumbv7a-none-eabihf -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -O2 -Wno-override-module -c build/lift/$NAME.dbl.ll -o build/lift/$NAME.o
# x86 size: offset just past the first ret in a linear disassembly (good for simple leaf functions)
python3 -I -c "
b=bytes.fromhex('$HEX'); open('build/lift/$NAME.x86.s','w').write('.text\n'+'\n'.join('.byte 0x%02x'%x for x in b)+'\n')"
clang -target i386-pc-linux-gnu -c build/lift/$NAME.x86.s -o build/lift/$NAME.x86.o
X86=$(objdump -d --no-show-raw-insn build/lift/$NAME.x86.o | awk '/ret/{sub(":","",$1); print $1; exit}')
X86=$(( 16#${X86:-0} + 1 ))
ARM=$(/usr/local/vitasdk/bin/arm-vita-eabi-size -A build/lift/$NAME.o | awk '$1==".text"{print $2}')
echo -e "$NAME\t$VA\tx86_extent_to_last_block_start=$X86\tarm_text=$ARM\tir_bytes=$(wc -c < build/lift/$NAME.ll)"
