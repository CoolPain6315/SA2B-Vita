#!/usr/bin/env python3
"""Prepare one lifted module for linking with the glue: merge Remill's per-call-shape callee declarations (sub_X.N),
and turn every function other than the entry into a declaration (each function is translated once, in its own
module). Usage: fix_module.py MODULE.ll ENTRY_VA"""
import re, sys
p = sys.argv[1]; s = open(p).read()
s = re.sub(r"@(sub_[0-9a-f]+)\.\d+\b", r"@\1", s)
entry = "sub_%x" % int(sys.argv[2], 16)
defined = set(re.findall(r"^define [^@]*@(sub_[0-9a-f]+)\(", s, flags=re.M))
# other functions Remill put into this module (callees inside the byte window, or empty stubs for ones outside
# it) become declarations: each function is translated once, in its own module, and linked by name
for d in defined - {entry}:
    s = re.sub(r"^define [^@]*@" + d + r"\(ptr noalias %state, i32 %program_counter, ptr noalias %memory\)[^{]*\{\n.*?^\}\n",
               "declare ptr @" + d + "(ptr noalias, i32, ptr noalias)\n", s, flags=re.M | re.S)
seen = {entry}; out = []
for line in s.split("\n"):
    m = re.match(r"declare [^@]*@(sub_[0-9a-f]+)\(", line)
    if m:
        if m.group(1) in seen: continue
        seen.add(m.group(1))
    out.append(line)
open(p, "w").write("\n".join(out))
