#!/bin/bash
# Build Remill 5.0.7's 32-bit x86 semantics bitcode (x86.bc) inside the sa2v-remill image, from the pinned
# source tree, optionally with our replacement x87 semantics file. Like Remill's own build, the semantics for the
# 32-bit guest (ADDRESS_SIZE_BITS=32) are compiled for the 64-bit host triple (x86_fp80 in a 16-byte slot, size_t
# 64-bit), which is the IR shape OpenSA2's passes expect.
# Usage (host): tools/x87sem/build_semantics.sh OUT_DIR [X87_SEMANTICS_CPP]
#   OUT_DIR gets x86.bc; with no X87 file, Remill's own X87.cpp is used (stock rebuild, for comparison).
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="tools-ext/remill-src/remill-c0f90b9e4a251615288ed4b65ead81cea617da8c"
OUT="$1"; X87="${2:-}"
mkdir -p "$ROOT/$OUT"
# Work on a scratch copy of the semantics tree so the pristine source is never edited.
rm -rf "$ROOT/build/x87sem/src" && mkdir -p "$ROOT/build/x87sem" && cp -R "$ROOT/$SRC" "$ROOT/build/x87sem/src"
# Put fxsave32 first in `union FPU` so clang picks FpuFXSAVE as the union's IR type, as in the shipped
# x86.bc that OpenSA2's pc24pass parses. All members are at offset 0 with size 512: layout is unchanged.
python3 - "$ROOT/build/x87sem/src/include/remill/Arch/X86/Runtime/State.h" <<'PY'
import sys, re
p = sys.argv[1]; s = open(p).read()
fsave = """  struct : public FpuFSAVE {
    uint8_t _padding0[512 - sizeof(FpuFSAVE)];
  } __attribute__((packed)) fsave;

"""
assert fsave in s
s = s.replace(fsave, "", 1)
anchor = "  struct : public FpuFXSAVE64 {"
s = s.replace(anchor, fsave + anchor, 1)
open(p, "w").write(s)
PY
if [ -n "$X87" ]; then cp "$ROOT/$X87" "$ROOT/build/x87sem/src/lib/Arch/X86/Semantics/X87.cpp"; fi
# Semantics Remill lacks for instructions the game uses (MMX saturating add/sub, CVT(T)PS2PI): appended to MMX.cpp
if [ -n "$X87" ]; then cat "$ROOT/tools/x87sem/semantics_extra.cpp" >> "$ROOT/build/x87sem/src/lib/Arch/X86/Semantics/MMX.cpp"; fi
docker run --rm -v "$ROOT/build/x87sem/src:/s:ro" -v "$ROOT/$OUT:/o" sa2v-remill bash -c '
set -e
F="-emit-llvm -Wno-unknown-warning-option -w -mtune=generic -fno-vectorize -fno-slp-vectorize -ffreestanding -fno-common -fno-builtin -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -std=c++11"
I="-isystem /usr/lib/gcc/x86_64-linux-gnu/9/include -I/s/include -I/s"
D="-target x86_64-pc-linux-gnu -DADDRESS_SIZE_BITS=32 -DHAS_FEATURE_AVX=0 -DHAS_FEATURE_AVX512=0"
remill-clang-14 $I $D $F -O3 -g0 -c /s/lib/Arch/X86/Runtime/Instructions.cpp -o /tmp/i.bc
remill-clang-14 $I $D $F -O0 -g3 -c /s/lib/Arch/X86/Runtime/BasicBlock.cpp -o /tmp/b.bc
remill-clang-14 $I $D $F -c /s/lib/Arch/Runtime/Intrinsics.cpp -o /tmp/n.bc
remill-llvm-link-14 /tmp/i.bc /tmp/b.bc /tmp/n.bc -o /o/x86.bc
ls -la /o/x86.bc'
