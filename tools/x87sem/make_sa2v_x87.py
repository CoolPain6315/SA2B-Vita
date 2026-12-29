#!/usr/bin/env python3
"""Generate our x87 semantics (sa2v) from Remill 5.0.7's lib/Arch/X86/Semantics/X87.cpp.

Only Remill's x87 part changes; every other x86 semantic is untouched, and the instruction names, operand
forms and ISEL bindings stay exactly as Remill's (so the decoder, the lifter and OpenSA2's passes see the same
shape). What is removed is the x87 bookkeeping that no SA2 code observes but that Remill writes on every
instruction and that dominated the size and time of lifted float code:

  1. FPU instruction/data pointers and last opcode (SetFPUIpOp / SetFPUDp): written by FSAVE/FSTENV only, which
     SA2 uses in 15 places in its C runtime; those images get stale pointers (documented risk).
  2. Sticky exception flags IE/DE/ZE/OE/UE/PE in the status word and the host-FPU exception probing around
     every operation (__remill_fpu_exception_test_and_clear). SA2 reads the status word almost only through
     FNSTSW + TEST AH (C0/C2/C3 compare codes: 8 826 of 8 840 sites) or SAHF; condition codes are kept.
  3. The status-dependent branches those flags drove: FLD's NaN quieting now tests the loaded value itself.
What is kept: the register stack (values, TOP), condition codes C0-C3, precision and rounding control (applied
afterwards by OpenSA2's pc24pass from the live control word), FIST/FISTP integer-indefinite results.

Usage: make_sa2v_x87.py STOCK_X87.cpp OUT_X87.cpp
Fails loudly if Remill's source does not have the expected shape (so a different Remill cannot be patched
silently).
"""
import re
import sys

src = open(sys.argv[1]).read()
n_before = len(src.splitlines())


def must_sub(pattern, repl, s, count_min=1, flags=0):
    new, k = re.subn(pattern, repl, s, flags=flags)
    if k < count_min:
        sys.exit(f"pattern not found ({k} < {count_min}): {pattern}")
    return new, k


report = {}

# 1. Instruction/data pointer bookkeeping -> no-ops.
src, report["fpu_pointer_macros"] = must_sub(
    r"#define SetFPUIpOp\(\) \\\n(?:.*\\\n)*.*while \(false\)\n",
    "#define SetFPUIpOp() do { } while (false)  /* sa2v: FPU ip/opcode not tracked */\n", src)
src, k = must_sub(
    r"#define SetFPUDp\(mem\) \\\n(?:.*\\\n)*.*while \(false\)\n",
    "#define SetFPUDp(mem) do { (void) (mem); } while (false)  /* sa2v: FPU dp not tracked */\n", src)
report["fpu_pointer_macros"] += k

# 3. FLD quieting: test the value, not the (no longer maintained) IE flag. Must precede step 2.
#    The x87 loads a signalling NaN as the same NaN with its quiet bit set. sa2v does not quiet it: that only
#    changes NaN payload bits (any arithmetic on it yields a quiet NaN on both machines), which the differential
#    tests report separately, and it saves an integer test and two FPU<->core transfers on every FLD m32/m64.
src, report["fld_quiet_dropped"] = must_sub(r"if \(state\.sw\.ie\) \{\n", "if (false) {  /* sa2v: no SNaN quieting */\n", src)

# 2a. Exception-flag stores (whole statements on one line).
src, report["exception_flag_stores"] = must_sub(
    r"^[ \t]*state\.sw\.(?:ie|de|pe|ue|oe|ze)[ \t]*\|?=[^;]*;[^\n]*\n", "", src, count_min=20, flags=re.M)
# 2a'. An empty guard left behind by FPATAN.
src, report["empty_ie_guard"] = must_sub(r"[ \t]*if \(!state\.sw\.ie\) \{\n[ \t]*\}\n", "", src, count_min=0)
# 2b. Checked helpers -> plain operations (defined below, no exception probing).
src, report["checked_binop"] = must_sub(r"CheckedFloatBinOp\(\s*state,\s*", "X87BinOp(", src, count_min=10)
src, report["checked_unop"] = must_sub(r"CheckedFloatUnaryOp\(\s*state,\s*", "X87UnOp(", src, count_min=5)
src, report["checked_unop2"] = must_sub(r"CheckedFloatUnaryOp2\(\s*state,\s*", "X87UnOp2(", src, count_min=0)
# 2c. Flag reads left by Remill's integer-conversion helpers: the flags are never set now, so the
#     "first exception wins" guards read 0; make that explicit instead of reading a stale state field.
src, report["flag_reads"] = must_sub(r"!state\.sw\.ie && !state\.sw\.pe", "true /* sa2v: flags not tracked */", src,
                                     count_min=0)


# 4. Precision control: FADD/FSUB/FMUL/FDIV (all forms) and FSQRT round their result to the live control word's
#    PC (24/53/64 bits) under its RC, as the x87 does. Done here, in the semantic, so it no longer depends on
#    OpenSA2's pc24pass finding the op by its block label (our simpler semantics merge blocks).
src, report["fpatan_marked"] = must_sub(r"X87BinOp\(FDiv80, st1, st0\)", "SA2V_FPATAN_QUOTIENT", src, count_min=0)
src, report["pc_rounded_binops"] = must_sub(r"X87BinOp\((F(?:Add|Sub|Mul|Div)80),", r"X87PcBinOp(state, \1,", src, count_min=10)
src, report["pc_rounded_sqrt"] = must_sub(r"X87UnOp\(FSqrt80, st0\)", "X87PcRound(state, X87UnOp(FSqrt80, st0))", src, count_min=1)
# 4b. Register operands built inside a semantic (FCOMPP/FUCOMPP: `RF80W st0 = {&X87_ST0}`) must name the logical
#     register, like the operands Remill's decoder builds: with physical registers, SA2V_Read maps a logical
#     reference to its slot (TOP + n), so a physical address there would add TOP twice (found by the leaf fuzz:
#     FCOMPP at 0x476010 compared slots 4/5 instead of 6/7).
src, report["logical_operand_refs"] = must_sub(r"\{&X87_ST(\d)\}", r"{&state.st.elems[\1].val}", src, count_min=1)
# 5. FPATAN: x87 takes atan2(st1, st0) (full quadrant); Remill divides and calls one-argument atan (OpenSA2 found
#    this off by pi for st0 < 0). The quotient is no longer used.
src, report["fpatan_atan2"] = must_sub(r"Write\(X87_ST1, FAtan80\(res\)\);",
                                       "Write(X87_ST1, float80_t(__builtin_atan2l(static_cast<native_float80_t>(st1), static_cast<native_float80_t>(st0))));",
                                       src, count_min=1)
src = src.replace("SA2V_FPATAN_QUOTIENT", "X87BinOp(FDiv80, st1, st0)")
# 5b. FLDPI/FLDLN2/FLDLG2/FLDL2T/FLDL2E: the x87 rounds its internal constant under RC; Remill always pushes the
#     round-to-nearest double. In double mode, push the constant rounded to a double under RC (all are positive,
#     so toward zero = down). Values from 60-digit decimal expansions (2026-10-22); found by the leaf fuzz: the C
#     runtime's exception helper at 0x7BDCA0 stores FLDPI under round-up.
for rn, rd, ru in (("0x400921fb54442d18", "0x400921fb54442d18", "0x400921fb54442d19"),
                   ("0x3fe62e42fefa39ef", "0x3fe62e42fefa39ef", "0x3fe62e42fefa39f0"),
                   ("0x3fd34413509f79ff", "0x3fd34413509f79fe", "0x3fd34413509f79ff"),
                   ("0x400a934f0979a371", "0x400a934f0979a371", "0x400a934f0979a372"),
                   ("0x3ff71547652b82fe", "0x3ff71547652b82fe", "0x3ff71547652b82ff")):
    src, k = re.subn(r"uint64_t (\w+) = " + rn + r"ULL;",
                     lambda m: (f"uint64_t {m.group(1)} = state.x87.fxsave.cwd.rc == 2 ? {ru}ULL : "
                                f"(state.x87.fxsave.cwd.rc == 0 ? {rn}ULL : {rd}ULL);"), src)
    if k != 1:
        sys.exit(f"constant {rn} not found once ({k})")
    report["rc_constants"] = report.get("rc_constants", 0) + 1
# 6. FLDCW keeps the guest's PC and RC (Remill forces PC24 and FNSTCW reports PC24 always); FLDCW still sets the
#    host rounding mode from RC, FNSTCW returns the stored word.
src, report["fldcw_keeps_pc"] = must_sub(r"(cw\.flat = Read\(cwd\);\n)\s*cw\.pc = kPrecisionSingle;\n", r"\1", src)
src, report["fnstcw_stored_word"] = must_sub(
    r"(DEF_SEM\(FNSTCW, M16W dst\) \{\n\s*auto &cw = state\.x87\.fxsave\.cwd;\n)(?:.*\n)*?(\s*Write\(dst, cw\.flat\);)",
    r"\1\2", src)
# 7. FIST/FISTP/FISTTP: the x87's integer-indefinite result (0x8000…) for NaN, infinity or out-of-range values,
#    instead of LLVM's fptosi (poison out of range).
for helper, rounding in (("ConvertToInt", "FRoundUsingMode80(input)"), ("TruncateToInt", "FTruncTowardZero80(input)")):
    pat = (r"template <typename C1, typename C2>\nDEF_HELPER\(" + helper +
           r", C1 cast, C2 convert, (\w+) input\)\n\s*->decltype\(cast\(input\)\) \{\n(?:.*\n)*?  return converted;\n\}\n")
    body = ("template <typename C1, typename C2>\nDEF_HELPER(" + helper + r", C1 cast, C2 convert, \1 input)\n"
            "    ->decltype(cast(input)) {\n"
            "  /* sa2v: x87 integer-indefinite on NaN/inf/out of range; in-range values convert exactly. */\n"
            "  typedef decltype(cast(input)) IT;\n"
            "  auto r = static_cast<native_float80_t>(" + rounding + ");\n"
            "  const native_float80_t lim = static_cast<native_float80_t>(1ULL << (sizeof(IT) * 8 - 1));\n"
            "  if (!(r >= -lim && r < lim)) {\n"
            "    return static_cast<IT>(-lim);  /* 0x8000..., the x87 integer indefinite */\n"
            "  }\n"
            "  return static_cast<IT>(r);\n"
            "}\n")
    src, report["indefinite_" + helper] = must_sub(pat, body, src)

# 8. Physical x87 registers indexed by TOP, like the hardware: ST(i) is state.st.elems[(TOP + i) & 7]. Remill keeps
#    state.st in ST order and shifts all eight 10-byte slots on every push and pop (about 8 copies per FLD/FSTP,
#    the bulk of lifted float code); here a push writes one slot and moves TOP. Remill's lifter still hands
#    register operands as pointers to the ST-order slots elems[k]; X87Slot() maps such a pointer to its physical
#    slot, which constant-folds after inlining. NOTE: anything outside these semantics that reads state.st (a
#    runtime accessor, FSAVE images, MMX) must use the same mapping (sa2v_x87_st() in the runtime).
src, report["push_macro"] = must_sub(r"#define PUSH_X87_STACK\(x\) \\\n(?:.*\\\n)*.*while \(false\)\n",
    "#define PUSH_X87_STACK(x) \\\n  do { \\\n    auto __x = x; \\\n"
    "    unsigned __t = (static_cast<unsigned>(state.x87.fxsave.swd.top) + 7u) & 7u; \\\n"
    "    state.x87.fxsave.swd.top = static_cast<uint16_t>(__t); \\\n"
    "    state.st.elems[__t].val = __x; \\\n  } while (false)\n", src)
src, report["pop_macro"] = must_sub(r"#define POP_X87_STACK\(\) \\\n(?:.*\\\n)*  \}\)\n",
    "#define POP_X87_STACK() \\\n  ({ \\\n"
    "    unsigned __t = static_cast<unsigned>(state.x87.fxsave.swd.top); \\\n"
    "    auto __x = state.st.elems[__t].val; \\\n"
    "    state.x87.fxsave.swd.top = static_cast<uint16_t>((__t + 1u) & 7u); \\\n"
    "    __x; \\\n  })\n", src)
phys = """
// sa2v: physical-register x87 stack (step 8 of tools/x87sem/make_sa2v_x87.py).
#undef X87_ST0
#undef X87_ST1
#undef X87_ST2
#undef X87_ST3
#undef X87_ST4
#undef X87_ST5
#undef X87_ST6
#undef X87_ST7
#define SA2V_ST(n) state.st.elems[(static_cast<unsigned>(state.x87.fxsave.swd.top) + (n)) & 7u].val
#define X87_ST0 SA2V_ST(0)
#define X87_ST1 SA2V_ST(1)
#define X87_ST2 SA2V_ST(2)
#define X87_ST3 SA2V_ST(3)
#define X87_ST4 SA2V_ST(4)
#define X87_ST5 SA2V_ST(5)
#define X87_ST6 SA2V_ST(6)
#define X87_ST7 SA2V_ST(7)
namespace {
ALWAYS_INLINE static unsigned X87Slot(State &state, const float80_t *ref) {
  auto base = reinterpret_cast<uintptr_t>(&state.st.elems[0].val);
  auto k = static_cast<unsigned>((reinterpret_cast<uintptr_t>(ref) - base) / sizeof(state.st.elems[0]));
  return (static_cast<unsigned>(state.x87.fxsave.swd.top) + k) & 7u;
}
template <typename T>
ALWAYS_INLINE static auto SA2V_Read(State &, Memory *memory, T &&op) -> decltype(_Read(memory, static_cast<T &&>(op))) {
  return _Read(memory, static_cast<T &&>(op));
}
ALWAYS_INLINE static float80_t &SA2V_Read(State &state, Memory *, RnW<float80_t> op) {
  return state.st.elems[X87Slot(state, op.val_ref)].val;
}
template <typename T, typename V>
ALWAYS_INLINE static Memory *SA2V_Write(State &, Memory *memory, T &&op, V &&val) {
  return _Write(memory, static_cast<T &&>(op), static_cast<V &&>(val));
}
template <typename V>  // a template too, so partial ordering (not cv-qualification ranking) picks it
ALWAYS_INLINE static Memory *SA2V_Write(State &state, Memory *memory, RnW<float80_t> op, V &&val) {
  state.st.elems[X87Slot(state, op.val_ref)].val = val;
  return memory;
}
}  // namespace
#undef Read
#define Read(op) SA2V_Read(state, memory, op)
#undef Write
#define Write(op, val) \\
  do { \\
    static_assert(sizeof(typename BaseType<decltype(op)>::BT) == sizeof(val), "Bad write!"); \\
    memory = SA2V_Write(state, memory, op, (val)); \\
  } while (false)
"""

helpers = """
namespace {
// sa2v: x87 arithmetic without host-exception probing (Remill's CheckedFloat*Op minus the status flags).
template <typename F, typename T>
ALWAYS_INLINE static auto X87UnOp(F func, T arg1) -> decltype(func(arg1)) {
  return func(arg1);
}
template <typename F1, typename F2, typename T>
ALWAYS_INLINE static auto X87UnOp2(F1 func1, F2 func2, T arg1) -> decltype(func2(func1(arg1))) {
  return func2(func1(arg1));
}
template <typename F, typename T>
ALWAYS_INLINE static auto X87BinOp(F func, T arg1, T arg2) -> decltype(func(arg1, arg2)) {
  return func(arg1, arg2);
}
// sa2v: round to the live control word's precision under its rounding mode (the host rounding mode follows RC,
// set by FLDCW). PC24 keeps the x87's wide exponent: a value outside float's normal range takes the out-of-line
// slow path, which scales by exact powers of two around the rounding. PC53 rounds to double; PC64 is kept.
// PC24 rounding marker. tools/vita_ir_cleanup.py defines it: plain float rounding when the value is inside float's
// normal range (an integer check of the exponent field), else the out-of-line slow path __sa2v_round24_wide in
// the runtime (tools/x87sem/runtime/sa2v_x87_rt.c), which scales by exact powers of two around the rounding.
// tools/x87sem/top0_version.py may give a function's fast clone the unchecked version, guarded by the FPU's
// overflow/underflow flags (see that file).
extern "C" double __sa2v_pc24(double v);
template <typename T>
ALWAYS_INLINE static float80_t X87PcRound(State &state, T in) {
  native_float80_t v = static_cast<native_float80_t>(in);
  switch (static_cast<unsigned>(state.x87.fxsave.cwd.pc)) {
    case 0:  // PC24: one marker call per rounding, a double in and out (it survives the double-mode pass)
      return float80_t(static_cast<native_float80_t>(__sa2v_pc24(static_cast<double>(v))));
    case 2: return float80_t(static_cast<native_float80_t>(static_cast<double>(v)));  // PC53
    default: return float80_t(v);                                                       // PC64 (and reserved)
  }
}
template <typename F, typename T>
ALWAYS_INLINE static float80_t X87PcBinOp(State &state, F func, T arg1, T arg2) {
  return X87PcRound(state, func(arg1, arg2));
}
}  // namespace
"""
anchor = "namespace {\n\n#define SetFPUIpOp()"
if anchor not in src:
    anchor = "namespace {\n"
src = src.replace(anchor, helpers + "\n" + anchor, 1)

# 7. FICOM/FICOMP (compare ST0 with a 16/32-bit integer in memory): Remill 5.0.7 has no semantics for them (they
#    lifted as kX86EmulateInstruction hyper calls; 11 sites in sonic2app.exe, 2026-10-23). Same shape as FCOMmem.
ficom = """
namespace {
template <typename S2>
DEF_FPU_SEM(FICOM, RF80W src1, S2 src2) {
  SetFPUIpOp();
  SetFPUDp(src2);
  auto st0 = Read(src1);
  native_float80_t iv = static_cast<native_float80_t>(Signed(Read(src2)));
  OrderedCompare(memory, state, st0, iv);
  return memory;
}
template <typename S2>
DEF_FPU_SEM(FICOMP, RF80W src1, S2 src2) {
  memory = FICOM<S2>(memory, state, src1, src2, pc, fop);
  (void) POP_X87_STACK();
  return memory;
}
}  // namespace
DEF_ISEL(FICOM_ST0_MEMmem32int) = FICOM<M32>;
DEF_ISEL(FICOM_ST0_MEMmem16int) = FICOM<M16>;
DEF_ISEL(FICOMP_ST0_MEMmem32int) = FICOMP<M32>;
DEF_ISEL(FICOMP_ST0_MEMmem16int) = FICOMP<M16>;
"""
assert "DEF_ISEL(FCOMPP) = DoFCOMPP;" in src and "DEF_SEM(FICOM" not in src
src = src.replace("DEF_ISEL(FCOMPP) = DoFCOMPP;", "DEF_ISEL(FCOMPP) = DoFCOMPP;\n" + ficom, 1)
report["ficom"] = 1

leftover = re.findall(r"state\.sw\.(?:ie|de|pe|ue|oe|ze)\b[^;\n]*", src)
header = ("// GENERATED by tools/x87sem/make_sa2v_x87.py from Remill 5.0.7's X87.cpp: sa2v x87 semantics.\n"
          "// Do not edit; change the generator. Edits: " + ", ".join(f"{k}={v}" for k, v in report.items()) + "\n")
pos = src.find("#define PUSH_X87_STACK")
src = src[:pos] + phys + "\n" + src[pos:]
# Restore Remill's own Read/Write and ST macros at the end of this file: other semantics files are compiled after it.
src += ("\n#undef Read\n#define Read(op) _Read(memory, op)\n#undef Write\n#define Write(op, val) \\\n  do { \\\n"
        "    static_assert(sizeof(typename BaseType<decltype(op)>::BT) == sizeof(val), \"Bad write!\"); \\\n"
        "    memory = _Write(memory, op, (val)); \\\n  } while (false)\n"
        + "".join(f"#undef X87_ST{i}\n#define X87_ST{i} state.st.elems[{i}].val\n" for i in range(8)))
open(sys.argv[2], "w").write(header + src)
print({**report, "lines_before": n_before, "lines_after": len(src.splitlines()), "remaining_flag_refs": len(leftover)})
for l in leftover:
    print("  remaining:", l.strip())
