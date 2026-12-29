#!/usr/bin/env python3
"""Vita IR cleanup for Remill-lifted SA2 functions (after OpenSA2's x87 double pass).

Makes Remill's runtime hooks visible to the optimiser instead of opaque external calls:
  * memcpy/memset calls -> internal always-inline wrappers around the LLVM intrinsics
    (so SROA/mem2reg can remove the x87 temporaries);
  * __remill_fpu_exception_test_and_clear -> 0 (FP exception flags are not modelled: HYPOTHESIS that SA2
    never reads them; the status-word condition codes used by fnstsw/sahf are computed elsewhere);
  * __remill_flag_computation_* / every __remill_compare_* the module declares -> return their result argument;
  * __remill_undefined_8 -> 0;
  * __remill_read/write_memory_{8,16,32,64,f32,f64} -> inline loads/stores at memory + address, where Remill's
    memory pointer (the lifted function's `ptr noalias %memory`, threaded through every call) IS the guest base.
Usage: python3 -I tools/vita_ir_cleanup.py IN.ll OUT.ll
"""
import os, re, sys

src = open(sys.argv[1]).read()
# The declarations are found with one pass over the lines (a ^declare...@name regex over the whole module per name
# cost ~80 ms per module, a third of the Python time of a rebuild; output unchanged, checked on 40 modules).
_lines = src.split("\n")
_decl = {}                                     # function name -> indexes of its `declare` lines
for _i, _l in enumerate(_lines[:-1]):          # a line without a newline after it was never matched
    if _l.startswith("declare "):
        _m = re.search(r"@([-\w.$]+)\(", _l)
        if _m: _decl.setdefault(_m.group(1), []).append(_i)
_gone = set()
def declared(name): return any(i not in _gone for i in _decl.get(name, ()))
def undeclare(name): _gone.update(_decl.get(name, ()))
compares = sorted(n[len("__remill_compare_"):] for n in _decl if n.startswith("__remill_compare_") and re.fullmatch(r"\w+", n[len("__remill_compare_"):]))
drop = ["memcpy", "memset", "__remill_fpu_exception_test_and_clear", "__remill_undefined_8",
        "__remill_flag_computation_carry", "__remill_flag_computation_zero",
        "__remill_flag_computation_sign", "__remill_flag_computation_overflow"] + ["__remill_compare_" + c for c in compares]
for name in drop:
    undeclare(name)
src = ""                                       # what this pass appends; the module's own lines are joined at the end
src += """
declare void @llvm.memset.p0.i64(ptr nocapture writeonly, i8, i64, i1 immarg)
define internal ptr @sa2v_memcpy(ptr %d, ptr %s, i64 %n) alwaysinline {
  call void @llvm.memcpy.p0.p0.i64(ptr %d, ptr %s, i64 %n, i1 false)
  ret ptr %d
}
define internal ptr @sa2v_memset(ptr %d, i32 %v, i64 %n) alwaysinline {
  %b = trunc i32 %v to i8
  call void @llvm.memset.p0.i64(ptr %d, i8 %b, i64 %n, i1 false)
  ret ptr %d
}
define internal i32 @__remill_fpu_exception_test_and_clear(i32 %a, i32 %b) alwaysinline {
  ret i32 0
}
define internal zeroext i8 @__remill_undefined_8() alwaysinline {
  ret i8 0
}
"""
for c in compares:
    src += "define internal zeroext i1 @__remill_compare_%s(i1 zeroext %%r) alwaysinline {\n  ret i1 %%r\n}\n" % c
# Guest memory accesses inline: guest address a -> host base + a (OpenSA2's flat model), the base being Remill's
# memory pointer: callers pass the guest window as `memory` (the test harnesses do; the game runtime must). As a
# noalias argument it is a distinct object from the CPU state (so x87 and register values stay in host registers
# across guest stores), and, unlike the earlier noalias `sa2v_guest_base()` call, it is not a function-local object:
# a call result marked noalias let the optimiser treat guest memory as private to each function and delete guest
# stores that the function itself did not read back (0x77E6D0's FSTP to its own stack slot, 2026-10-22).
MEM = {"8": "i8", "16": "i16", "32": "i32", "64": "i64", "f32": "float", "f64": "double"}
inlined_mem = []
for suffix, ty in MEM.items():
    for kind in ("read", "write"):
        name = f"__remill_{kind}_memory_{suffix}"
        if not declared(name):
            continue
        undeclare(name)
        inlined_mem.append(name)
        if kind == "read":
            src += (f"define internal {ty} @{name}(ptr %m, i32 %a) alwaysinline {{\n"
                    f"  %x = zext i32 %a to i64\n  %p = getelementptr i8, ptr %m, i64 %x\n"
                    f"  %v = load {ty}, ptr %p, align 1\n  ret {ty} %v\n}}\n")
        else:
            src += (f"define internal ptr @{name}(ptr %m, i32 %a, {ty} %v) alwaysinline {{\n"
                    f"  %x = zext i32 %a to i64\n  %p = getelementptr i8, ptr %m, i64 %x\n"
                    f"  store {ty} %v, ptr %p, align 1\n  ret ptr %m\n}}\n")
# The sa2v PC24 rounding marker (tools/x87sem/make_sa2v_x87.py): inside float's normal range (2^-125 <= |v| <
# 2^126, an integer test of the exponent field, cheaper on the Vita's VFP than two compares) one conversion pair
# rounds under the host rounding mode, which the runtime keeps equal to the guest's RC; outside it, the runtime's
# slow path keeps the x87's wide exponent. The `.fast` form is the unchecked pair, for speculative clones made by
# tools/x87sem/top0_version.py, which check the FPU's overflow/underflow flags instead.
# SA2V_PC24_CHECK=rng (opt-in, 2026-10-24; default "exp" = the check below, output unchanged): the same integer test
# of the exponent field, but (1) a lower bound that encodes as an ARM immediate (biased exponent 912..1148, i.e.
# 2^-111 <= |v| < 2^126, instead of 898..1148: no movw per site; 237 is odd, so the optimiser cannot narrow the test
# to fewer bits with a constant that does not encode): 8 instead of 9 instructions per rounding. SA2V_PC24_CHECK=rngw
# adds branch weights that put the slow path out of line, so the fast path falls through (7 instructions), at the
# price of spill code in the out-of-line blocks. Exact: the
# range lies inside float's normal range in every rounding mode, where the float conversion is the x87's PC24
# rounding; the values it leaves out (2^-125..2^-111, 2.4e-38..3.9e-34) take the slow path, which gives the same.
# SA2V_PC24_CHECK=fast (opt-in, 2026-10-27): no range test at all: every PC24 rounding is the plain fptrunc/fpext pair.
# When both inputs of a +,-,*,/ or sqrt are floats (earlier PC24 results, FLD m32, float-exact constants) the
# optimiser narrows the double op + pair to ONE native float op (LLVM InstCombine fptrunc(fadd(fpext a, fpext b))
# -> fadd a, b; exact: 53 >= 2*24+2, so the double-then-float double rounding equals one float rounding). The
# difference from "exp"/"rng": a result outside float's normal range becomes inf / a subnormal / 0 instead of the x87's
# wide-exponent 24-bit value; such a conversion or float op raises the VFP's cumulative OFC/UFC flag (D-004 evidence:
# 1.6 M values, no miss), which the runtime can poll per frame (tools/x87sem/runtime/sa2v_x87_rt.c sa2v_pc24_flags_poll).
# SA2V_PC24_CHECK=count: every rounding calls the runtime's __sa2v_pc24_count (tools/x87sem/runtime/sa2v_pc24_count.c:
# checked rounding + per-function counters by kind, host measurement builds only).
_PC24 = os.environ.get("SA2V_PC24_CHECK", "exp")
if _PC24 not in ("exp", "rng", "rngw", "fast", "count"): sys.exit(f"SA2V_PC24_CHECK must be exp, rng, rngw, fast or count, not {_PC24}")
if _PC24 == "fast" and any(i not in _gone and "@__sa2v_pc24(double" in _lines[i] for i in _decl.get("__sa2v_pc24", ())):
    _gone.update(i for i in _decl["__sa2v_pc24"] if "@__sa2v_pc24(double" in _lines[i])
    src += """define internal double @__sa2v_pc24(double %v) alwaysinline {
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
}
define internal double @__sa2v_pc24.fast(double %v) alwaysinline {
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
}
"""
if _PC24 == "count" and any(i not in _gone and "@__sa2v_pc24(double" in _lines[i] for i in _decl.get("__sa2v_pc24", ())):
    _gone.update(i for i in _decl["__sa2v_pc24"] if "@__sa2v_pc24(double" in _lines[i])
    src += """define internal double @__sa2v_pc24(double %v) alwaysinline {
  %r = call double @__sa2v_pc24_count(double %v)
  ret double %r
}
define internal double @__sa2v_pc24.fast(double %v) alwaysinline {
  %r = call double @__sa2v_pc24_count(double %v)
  ret double %r
}
declare double @__sa2v_pc24_count(double) memory(inaccessiblemem: readwrite) nounwind willreturn
"""
_W = ', !prof !{!"branch_weights", i32 2000, i32 1}' if _PC24 == "rngw" else ""
if _PC24 in ("rng", "rngw") and any(i not in _gone and "@__sa2v_pc24(double" in _lines[i] for i in _decl.get("__sa2v_pc24", ())):
    _gone.update(i for i in _decl["__sa2v_pc24"] if "@__sa2v_pc24(double" in _lines[i])
    src += """define internal double @__sa2v_pc24(double %v) alwaysinline {
  %b = bitcast double %v to i64
  %s = lshr i64 %b, 52
  %t = trunc i64 %s to i32
  %e = and i32 %t, 2047
  %d = sub i32 %e, 912
  %in = icmp ult i32 %d, 237
  br i1 %in, label %narrow, label %wide""" + _W + """
narrow:
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
wide:
  %w = call double @__sa2v_round24_wide(double %v)
  ret double %w
}
define internal double @__sa2v_pc24.fast(double %v) alwaysinline {
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
}
"""
    if not declared("__sa2v_round24_wide"):
        src += "declare double @__sa2v_round24_wide(double)\n"
if any(i not in _gone and "@__sa2v_pc24(double" in _lines[i] for i in _decl.get("__sa2v_pc24", ())):
    _gone.update(i for i in _decl["__sa2v_pc24"] if "@__sa2v_pc24(double" in _lines[i])
    src += """define internal double @__sa2v_pc24(double %v) alwaysinline {
  %b = bitcast double %v to i64
  %s = lshr i64 %b, 52
  %t = trunc i64 %s to i32
  %e = and i32 %t, 2047
  %d = sub i32 %e, 898
  %in = icmp ult i32 %d, 251
  br i1 %in, label %narrow, label %wide
narrow:
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
wide:
  %w = call double @__sa2v_round24_wide(double %v)
  ret double %w
}
define internal double @__sa2v_pc24.fast(double %v) alwaysinline {
  %f = fptrunc double %v to float
  %r = fpext float %f to double
  ret double %r
}
"""
    if not declared("__sa2v_round24_wide"):
        src += "declare double @__sa2v_round24_wide(double)\n"
# The sa2v PC24 slow path is a pure function of its argument (and of the rounding mode, which LLVM does not
# model here): without this the optimiser assumes the call may write the CPU state and reloads x87 slots after it.
_head = "\n".join(l for i, l in enumerate(_lines) if i not in _gone)
src = _head.replace("@memcpy(", "@sa2v_memcpy(").replace("@memset(", "@sa2v_memset(") + src
_out = src.split("\n")
for _i, _l in enumerate(_out):
    if _l.startswith("declare ") and "@__sa2v_round24_wide(double" in _l:
        _m = re.match(r"(declare .*@__sa2v_round24_wide\(double[^)]*\))", _l)
        if _m: _out[_i] = _m.group(1) + " memory(none) nounwind willreturn"
src = "\n".join(_out)
for f in ["carry", "zero", "sign", "overflow"]:
    src += "define internal zeroext i1 @__remill_flag_computation_%s(i1 zeroext %%r, ...) alwaysinline {\n  ret i1 %%r\n}\n" % f
open(sys.argv[2], "w").write(src)
