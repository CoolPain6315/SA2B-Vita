# x86c: guest function → C native translator

Turns one loop-free or looping x86 guest function (integer and x87 code) into a C body for
`runtime/native/sa2v_native_ninja2.c`, the same way a person would hand-write a native, instruction by instruction.
Used for 0x48C290, 0x47D160, 0x48CE40 and 0x492970 (with its tail-jump targets 0x4941C0/0x493E80).
Every generated native must pass `tools/x87sem/difftest/ninja2_native_diff.sh` (bit-identical to the translated code
at x87 control words 0x7F and 0x27F) before it is used.

## Files
- `x86c.py LISTING START SELF calls.json` — translator; writes C statements to stdout.
  `LISTING` is llvm-objdump Intel output (`--x86-asm-syntax=intel --no-show-raw-insn`), `START` the entry address,
  `SELF` the native's own VA (for the sampler mark), `calls.json` the callee table (below).
- `emit.py VA BODY.c DESC.txt INDEX` — wraps a body into `void *sub_VA(...)` (PC24 and PC53 copies through `R()`),
  with the description comment from `DESC.txt` and counter `sa2v_native_ninja2_calls6[INDEX]`.
- `regen.sh` — disassembles the four functions from `game-files/steam/sonic2app.exe.unpacked.exe` (read only),
  translates them and replaces the generated section at the end of `sa2v_native_ninja2.c` (from the comment
  `/* guest 0x0048C290, collision` on). Intermediate listings and bodies go to `build/x87sem/x86c/`.
- `data/calls.json` — for each callee, `delta`: how many x87 values it leaves minus how many it takes
  (`_ftol` 0x8287C0 −1, atan2 0x859B6A −1, `_CIsqrt` 0x8290A0 0, 0x77F3A0/0x77FC30 +1, ordinary functions 0).
  A wrong delta makes the translator stop with an x87 depth mismatch or underflow.
- `data/*.desc` — the contract comments placed above each generated native.

## Model (what the generated code assumes)
- Integer registers are C variables (`eax`..`edi`, `esp` dynamic: `and esp, -8` frames work); every memory access
  is the guest's (`rd32/wr32/ldf/stf/ldd` on guest addresses), in the guest's order.
- The x87 stack is `double x[8]` with a depth known statically at every instruction (checked at every join);
  arithmetic is `R(a op b)` (PC24: rounded to 24 bits as the translated code does, PC53: double); float stores
  round to float.
- Flags are kept symbolically from the producing instruction to the Jcc/SETcc; ZF/SF are carried across jumps
  (`fl_z/fl_s`). FCOM/FUCOM + FNSTSW AX + TEST AH reproduce the guest's AH (condition codes, TOP, parity).
- Every branch target is a C label; branches become `goto`.
- Calls write the return address, all registers and the live x87 values (state slots TOP+i, TOP in the status
  word) into the state, call `sub_X` (translated or native), mark `sa2v_cur_fn`, and read everything back
  (ESP from the state, so callee-cleanup works).
- Supported instructions: the integer subset these functions use (mov/movzx/movsx/lea/add/sub/and/or/xor/imul/
  inc/dec/neg/shl/shr/sar/cmp/test/push/pop/call/ret/jcc/jmp/sete/setne/rep movsd) and the x87 subset
  (fld/fild/fld1/fldz/fst/fstp/fxch/fchs/fabs/fadd/fsub/fmul/fdiv[r][p]/fcom/fucom[p][p]/fnstsw). Anything else
  stops the translator with "unhandled ADDRESS INSTRUCTION": extend `x86c.py` for it.
- Not modelled: indirect jumps/calls (jump tables), exceptions, x87 status flags other than C0-C3/TOP, the tag word.

## Options (environment; all off by default, so existing outputs are unchanged)
- `X86C_DIN=n` / `X86C_DOUT=n`: the function takes n x87 values in ST0.. (emits `X86C_LOAD_ST(n)` first) / leaves n
  values at every `ret` (emits `X86C_RET_ST(n)`); the wrapper names the depth-0 TOP `top0` = entry TOP + DIN.
  Used for njCos 0x42AC30 and CheckDistance 0x77FBD0 (`runtime/native/sa2v_native_math.c`).
- `X86C_FNSTSW_STATE=1`: FNSTSW builds its image through the wrapper's `X86C_FNSTSW(fcc, depth)` macro (the translated
  code's image: C1 and exception flags from the state's x87 flags, the compare's C0/C2/C3 written back there).

## Regenerate
    tools/x87sem/x86c/regen.sh
    tools/timed focused-test "ninja2 difftest" -- tools/x87sem/difftest/ninja2_native_diff.sh

## Add a function
Write its listing, add its callees to `data/calls.json`, run `x86c.py` and `emit.py`, add the function to
`regen.sh`, then give it a setup case in `ninja2_native_diff.c` that reaches its paths. The difftest's label
coverage hook (`COVX`) shows which branch labels a test never reached.
