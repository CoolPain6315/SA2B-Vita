#!/usr/bin/env python3
"""Pre-pass for modules lifted with the sa2v x87 semantics (replaces OpenSA2's pc24pass for them).

The sa2v semantics already apply precision control, FPATAN, FLDCW/FNSTCW and FIST behaviour themselves, so
pc24pass's op instrumentation must not run (it would round twice and instrument the semantics' own helpers).
The one pc24pass fix still needed is the 80-bit memory accessors' attributes: Remill declares
__remill_read_memory_f80 / __remill_write_memory_f80 `readnone` although the value travels through an
out-pointer, so -O2 folds every `fld tbyte` to 0.0 (OpenSA2, pc24pass.py "FLD/FSTP m80"). Strip those
attributes on these declarations only.
Usage: prepass.py IN.ll OUT.ll"""
import re, sys
src = open(sys.argv[1]).read()
fixed = 0
def fix(m):
    global fixed
    line = m.group(0)
    new = re.sub(r"\s#\d+\s*$", "", line)           # drop the shared attribute group
    new = re.sub(r"\breadnone\b|\breadonly\b", "", new)
    if new != line:
        fixed += 1
    return new
src = re.sub(r"^declare [^\n]*@__remill_(?:read|write)_memory_f80\([^\n]*$", fix, src, flags=re.M)
open(sys.argv[2], "w").write(src)
print({"f80_accessor_decls_fixed": fixed})
