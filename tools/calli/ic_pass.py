#!/usr/bin/env python3
"""tools/calli/ic_pass.py IN.ll OUT.ll TARGET (host | vita)   (p1-calli 2026-12-10, docs/P1_CALLI_GLUE_20261210.md)

Per-call-site inline cache for translated code: every `call ptr @__remill_function_call(...)` / `@__remill_jump(...)` of the module
(not musttail) becomes a call of an internal alwaysinline helper @__sa2v_ic.N with its own 2-entry fill-once cell @__sa2v_icc.N:

    if (sa2v_calli_ic_on) {
        if (cell[0].va == pc) f = cell[0].fn; else if (cell[1].va == pc) f = cell[1].fn; else return sa2v_calli_miss(cell, 2, s, pc, m);
        if (f) return f(s, pc, m);
    }
    return __remill_function_call(s, pc, m);          (__remill_jump / sa2v_calli_miss_jump for jump sites)

= sa2v_glue.h's sa2v_calli2 (the runtime fills the cells, tools/x87sem/glue/sa2v_glue.c). Run by tools/x87sem/pipeline_batch.py after
flags_local (so after the PGO round: profile matching is unchanged) when SA2V_CALLI_IC is set; clang round 2 inlines the helpers.
The cells go to one section (host __DATA,__sa2v_ic; Vita .data.sa2v_ic) so the hot ones sit together. Prints "calli N sites"."""
import re, sys

src, dst, target = sys.argv[1], sys.argv[2], sys.argv[3]
ps = 8 if target == "host" else 4
sec = "__DATA,__sa2v_ic" if target == "host" else ".data.sa2v_ic"
t = open(src).read()
pat = re.compile(r"^(\s*(?:%[\w.]+ = )?)((?:tail |notail )?)call ptr @__remill_(function_call|jump)\(", re.M)
sites = []


def sub(m):
    n = len(sites); sites.append(m.group(3))
    return f"{m.group(1)}{m.group(2)}call ptr @__sa2v_ic.{n}("


t = pat.sub(sub, t)
if sites:
    cty = "[2 x { i32, ptr }]"
    out = [t.rstrip("\n"), ""]
    if not re.search(r"^@sa2v_calli_ic_on = ", t, re.M): out.append("@sa2v_calli_ic_on = external global i32")
    for name in ("sa2v_calli_miss", "sa2v_calli_miss_jump"):
        if f"@{name}(" not in t: out.append(f"declare ptr @{name}(ptr, i32, ptr, i32, ptr)")
    for kind in sorted(set(sites)):
        if not re.search(r"^declare [^\n]*@__remill_%s\(" % kind, t, re.M): out.append(f"declare ptr @__remill_{kind}(ptr, i32, ptr)")
    for n, kind in enumerate(sites):
        miss = "sa2v_calli_miss" if kind == "function_call" else "sa2v_calli_miss_jump"
        c = f"@__sa2v_icc.{n}"
        out.append(f"""{c} = internal global {cty} zeroinitializer, section "{sec}", align 16
define internal ptr @__sa2v_ic.{n}(ptr %s, i32 %pc, ptr %m) alwaysinline nounwind {{
entry:
  %on = load i32, ptr @sa2v_calli_ic_on, align 4
  %ison = icmp ne i32 %on, 0
  br i1 %ison, label %chk0, label %slow
chk0:
  %va0 = load atomic i32, ptr {c} unordered, align 4
  %e0 = icmp eq i32 %va0, %pc
  br i1 %e0, label %hit0, label %chk1
hit0:
  %fp0 = getelementptr inbounds {cty}, ptr {c}, i32 0, i32 0, i32 1
  %f0 = load atomic ptr, ptr %fp0 unordered, align {ps}
  br label %have
chk1:
  %c1 = getelementptr inbounds {cty}, ptr {c}, i32 0, i32 1, i32 0
  %va1 = load atomic i32, ptr %c1 unordered, align 4
  %e1 = icmp eq i32 %va1, %pc
  br i1 %e1, label %hit1, label %miss
hit1:
  %fp1 = getelementptr inbounds {cty}, ptr {c}, i32 0, i32 1, i32 1
  %f1 = load atomic ptr, ptr %fp1 unordered, align {ps}
  br label %have
have:
  %f = phi ptr [ %f0, %hit0 ], [ %f1, %hit1 ]
  %nz = icmp ne ptr %f, null
  br i1 %nz, label %call, label %slow
call:
  %r = tail call ptr %f(ptr %s, i32 %pc, ptr %m)
  ret ptr %r
miss:
  %r2 = tail call ptr @{miss}(ptr {c}, i32 2, ptr %s, i32 %pc, ptr %m)
  ret ptr %r2
slow:
  %r3 = tail call ptr @__remill_{kind}(ptr %s, i32 %pc, ptr %m)
  ret ptr %r3
}}""")
    t = "\n".join(out) + "\n"
open(dst, "w").write(t)
print("calli %d sites" % len(sites))
