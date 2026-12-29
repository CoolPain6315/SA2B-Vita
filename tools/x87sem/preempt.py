#!/usr/bin/env python3
"""Preemption point at the entry of every lifted guest function (sub_X).

Windows preempts threads; our single-lock scheduler switches guest threads only inside imports. A guest thread that
loops without calling an import (the loading screen polling for its loader thread) starved every other guest
thread. Each lifted function now starts with a call to an always-inline check of a flag that a timer sets every few
milliseconds; when it is set, sa2v_preempt(state) (tools/x87sem/glue/sa2v_glue.c) yields to the scheduler.
A call instruction without a result is added, so the module's numbered values are unchanged.
Usage: preempt.py IN.ll OUT.ll"""
import re, sys
src = open(sys.argv[1]).read()
if "@sa2v_preempt_check" in src:
    open(sys.argv[2], "w").write(src); sys.exit(0)
n = 0
# Profiling: @sa2v_cur_fn holds the guest function running now (set at entry and again after each call returns), so a
# sampling thread can attribute time to guest functions (one store per entry/call; the app samples it).
# The check goes just before the entry block's terminator, after the entry's ~300 allocas: once the check is inlined
# its branch splits the block, and allocas after the split are dynamic (a stack adjustment each, never promoted to
# registers): measured 2026-10-23, the cause of a large slowdown of every function (PERFORMANCE.md).
def body(m):
    global n; n += 1
    va = int(m.group(1), 16)
    f = re.sub(r"^(  (?:%\S+ = )?(?:tail )?call ptr @(?:sub_[0-9a-f]+|__remill_function_call)\(.*)$",
               lambda c: c.group(1) + f"\n  store i32 {va}, ptr @sa2v_cur_fn, align 4", m.group(0), flags=re.M)
    return re.sub(r"^  (?:br|ret|switch|unreachable)\b", lambda t: f"  store i32 {va}, ptr @sa2v_cur_fn, align 4\n"
                  f"  call void @sa2v_preempt_check(ptr %state)\n" + t.group(0), f, count=1, flags=re.M)
src = re.sub(r"^define [^\n]*@sub_([0-9a-f]+)\(ptr noalias %state, i32 %program_counter, ptr noalias %memory\)[^\n]*\{\n.*?^\}$",
             body, src, flags=re.M | re.S)
src += """
@sa2v_preempt_flag = external global i8
@sa2v_cur_fn = external global i32
declare void @sa2v_preempt(ptr)
define internal void @sa2v_preempt_check(ptr %s) alwaysinline {
  %f = load volatile i8, ptr @sa2v_preempt_flag, align 1
  %c = icmp ne i8 %f, 0
  br i1 %c, label %y, label %d, !prof !{!"branch_weights", i32 1, i32 1000000}
y:
  call void @sa2v_preempt(ptr %s)
  br label %d
d:
  ret void
}
"""
open(sys.argv[2], "w").write(src)
print(f"preempt: {n} entries")
