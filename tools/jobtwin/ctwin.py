#!/usr/bin/env python3
"""C job twins (branch colljob, 2026-11-15): a job-safe copy of an x86c native source file (the collresp2 item-response handlers), so a
job worker runs the fast native handlers instead of the slower translated twins. The copy is the same source with:
  - guest stores (wr32 / stf / std_ / wr16, the memmove / memset of the direct memcpy / memset paths) logged first: sa2v_jt_wstp (the
    worker's undo log, sa2v_jobtwin.c; stores into the worker's state or private block are not logged);
  - the Ninja matrix stack words 0x1A557FC / 0x267053C / 0x2670588 replaced by the worker's private copies (as tools/jobtwin/twin.py);
  - every guest callee sub_X -> cjt_X (the translated twin, tools/jobtwin/twin.py) or, for the matrix leaves, cjn_X (the native, called only
    when its output pointer is in the private block: sa2v_jobtwin.c); tsx_X (the handler's translated original) -> cjt_X;
  - the exported handler entries sub_H -> cjc_H with the mode fixed to 1 (native), the mode variable, the dump and the host
    constructor / destructor renamed out of the way.
Usage: ctwin.py IN.c OUT.c "H1 H2 ..." "N1 N2 ..." [fast]   (H: the handler entries defined by the file; N: callees routed to cjn_)

One copy (branch cjdrop, 2026-11-16; the former -Os default copy and its router are gone: ~149 KB less code on the Vita). The entries cjc_H
are the fast handlers: the same handlers with a cheap store-logging test and EXACTLY the same stores logged:
    - a store through gp(g, ..) / g + ..: the private-block test on (p - g) against the constant block bounds (jwr32 ...), no global
      loads (the old copy reloaded sa2v_jt_gbase / _plo / _phi after every may-alias store);
    - a store into the job's own register state (s + N_*): a plain store (sa2v_jt_wstp returns at once for the state);
    - each entry checks once that this holds (state == sa2v_jt_state, memory == sa2v_jt_gbase, the block bounds unchanged) and that
      coll_job_fast is 1; if not it ABORTS the job (sa2v_jt_abort(0xFFFF0010), counted in sa2v_jt_fast_fall): the job is undone and runs
      inline on main, exact by construction. coll_job_fast=0 therefore means "every job aborts to inline".
The trailing argument "fast" is accepted and ignored (old callers)."""
import re, sys
src, out, H, N = sys.argv[1], sys.argv[2], sys.argv[3].split(), sys.argv[4].split()
FAST = True   # the only copy (argv[5] "fast" accepted, ignored)
t = open(src).read()
def must(old, new, count=1):
    global t
    n = t.count(old)
    if n != count: sys.exit("ctwin.py: %r found %d times (expected %d)" % (old[:60], n, count))
    t = t.replace(old, new)
must("static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }",
     "void sa2v_jt_wstp(const void *p, uint32_t n);   /* sa2v_jobtwin.c */\n"
     "extern u8 *sa2v_jt_gbase; extern uint32_t sa2v_jt_plo, sa2v_jt_phi;\n"
     "/* the private block (stack, matrix storage) needs no log: the test inline, the call only for the rest */\n"
     "static inline __attribute__((always_inline)) void jt_wstp(const void *p, uint32_t n) {\n"
     "    if ((uintptr_t)((const u8 *)p - sa2v_jt_gbase) - sa2v_jt_plo < sa2v_jt_phi - sa2v_jt_plo) return;\n"
     "    sa2v_jt_wstp(p, n);\n}\n"
     "static inline void wr32(u8 *p, uint32_t v) { jt_wstp(p, 4); *(u32u *)p = v; }")
must("static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }", "static inline void std_(u8 *p, double v) { jt_wstp(p, 8); memcpy(p, &v, 8); }")
must("static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }",
     "static inline void wr16(u8 *p, uint32_t v) { jt_wstp(p, 2); const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }")
must("    memmove(g + d, g + sr, n);", "    for (uint32_t o_ = 0; o_ < n; o_ += 8) sa2v_jt_wstp(g + d + o_, n - o_ < 8 ? n - o_ : 8);\n    memmove(g + d, g + sr, n);")
must("    memset(g + d, (int)c, n);", "    for (uint32_t o_ = 0; o_ < n; o_ += 8) sa2v_jt_wstp(g + d + o_, n - o_ < 8 ? n - o_ : 8);\n    memset(g + d, (int)c, n);")
# the private matrix words (all spellings of the literals)
for a, b in ((0x1A557FC, 0x2980000), (0x267053C, 0x2980004), (0x2670588, 0x2980008)):
    t = re.sub(r"\b0x0*%x[uU]\b" % a, "0x%xu" % b, t, flags=re.I)
# names
for h in H:
    t = re.sub(r"\bsub_%s\b" % h, "cjc_%s" % h, t)
    t = re.sub(r"\btsx_%s\b" % h, "cjt_%s" % h, t)
for n in N:
    t = re.sub(r"\bsub_%s\b" % n, "cjn_%s" % n, t)
t = re.sub(r"\bsub_([0-9a-f]{6})\b", r"cjt_\1", t)
must("int sa2v_coll_resp2;", "static const int cjc_mode = 1;")
t = re.sub(r"\bsa2v_coll_resp2\b", "cjc_mode", t)
t = re.sub(r"\bsa2v_collresp2_dump\b", "cjc_collresp2_dump", t)
t = t.replace("__attribute__((constructor)) static void collresp2_env(void) { const char *e = getenv(\"SA2V_COLL_RESP2\"); if (e) cjc_mode = atoi(e); }", "")
t = t.replace("__attribute__((destructor)) static void collresp2_stats(void)", "static __attribute__((unused)) void collresp2_stats(void)")
if FAST:
    # the cheap tests (see the docstring); helpers right after the default copy's
    must("static inline void wr32(u8 *p, uint32_t v) { jt_wstp(p, 4); *(u32u *)p = v; }",
         "static inline void wr32(u8 *p, uint32_t v) { jt_wstp(p, 4); *(u32u *)p = v; }\n"
         "/* fast copy: the private block's bounds as constants (sa2v_jobtwin.c sa2v_jt_plo / _phi; each entry checks they still hold) */\n"
         "#define JT_PLO 0x02980000u\n#define JT_PN 0x00010000u\n"
         "extern const u8 *sa2v_jt_state; extern uint32_t sa2v_jt_fast_calls, sa2v_jt_fast_fall; extern volatile int sa2v_cj_fast;\n"
         "__attribute__((noreturn)) void sa2v_jt_abort(uint32_t why);\n"
         "#if defined(__arm__)\n#define JT_MUT 0\n#else\nextern int sa2v_cjf_mut;   /* host mutants (SA2V_CJF_MUT): 1 the guest stores are not logged, 2 a 32-bit guest store flips bit 0 */\n#define JT_MUT sa2v_cjf_mut\n#endif\n"
         "/* 1 = a store outside the private block (logged) */\n"
         "static inline __attribute__((always_inline)) int jt_wg(const u8 *g, const u8 *p, uint32_t n) {\n"
         "    if ((uintptr_t)(p - g) - (uintptr_t)JT_PLO < (uintptr_t)JT_PN) return 0;   /* = jt_wstp's test with g == sa2v_jt_gbase */\n"
         "    if (JT_MUT != 1) sa2v_jt_wstp(p, n);\n    return 1;\n}\n"
         "static inline __attribute__((always_inline)) void jwr32(u8 *g, u8 *p, uint32_t v) { if (jt_wg(g, p, 4) && JT_MUT == 2) v ^= 1u; *(u32u *)p = v; }\n"
         "static inline __attribute__((always_inline)) void jwr16(u8 *g, u8 *p, uint32_t v) { jt_wg(g, p, 2); const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }\n"
         "static inline __attribute__((always_inline)) void jstd_(u8 *g, u8 *p, double v) { jt_wg(g, p, 8); memcpy(p, &v, 8); }\n"
         "/* the job's register state: sa2v_jt_wstp never logs it ((p - sa2v_jt_state) < 4096) */\n"
         "static inline __attribute__((always_inline)) void swr32(u8 *p, uint32_t v) { *(u32u *)p = v; }\n"
         "static inline __attribute__((always_inline)) int jt_fast_ok(const void *state, const void *memory) {\n"
         "    extern u8 *sa2v_jt_gbase; extern uint32_t sa2v_jt_plo, sa2v_jt_phi;\n"
         "    return state == (const void *)sa2v_jt_state && memory == (const void *)sa2v_jt_gbase && sa2v_jt_plo == JT_PLO && sa2v_jt_phi == JT_PLO + JT_PN;\n}")
    must("static inline void stf(u8 *p, float v) {\n    uint32_t u; memcpy(&u, &v, 4);\n    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;\n    wr32(p, u);\n}",
         "static inline void stf(u8 *p, float v) {\n    uint32_t u; memcpy(&u, &v, 4);\n    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;\n    wr32(p, u);\n}\n"
         "static inline __attribute__((always_inline)) void jstf(u8 *g, u8 *p, float v) {\n    uint32_t u; memcpy(&u, &v, 4);\n"
         "    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;\n    jwr32(g, p, u);\n}")
    _Ns = sorted(set(re.findall(r"\bwr32\(s \+ (N_[A-Z0-9]+),", t)))
    n0 = len(re.findall(r"\bwr32\(s \+ N_", t))
    t = re.sub(r"\bwr32\(s \+ N_", "swr32(s + N_", t)
    t += "\n" + "".join('_Static_assert(%s >= 0 && %s + 4 <= 4096, "register state word inside the 4096 bytes sa2v_jt_wstp skips");\n' % (x, x) for x in _Ns)
    n1 = len(re.findall(r"\b(?:wr32|stf|std_|wr16)\((?=\(?gp\(g, |g \+ )", t))
    t = re.sub(r"\b(wr32|stf|std_|wr16)\((?=\(?gp\(g, |g \+ )", r"j\1(g, ", t)
    left = re.findall(r"[^\w](?:wr32|stf|std_|wr16)\((?!u8 \*p|p, )[^)]{0,40}", t)
    if left: sys.exit("ctwin.py fast: stores left on the slow path: %r" % left[:5])
    for h in H:
        must("void *cjc_%s(void *state, uint32_t pc, void *memory) {\n" % h,
             ("void *cjc_%s(void *state, uint32_t pc, void *memory) {\n" % h) +
             "    if (__builtin_expect(!sa2v_cj_fast || !jt_fast_ok(state, memory), 0)) { sa2v_jt_fast_fall++; sa2v_jt_abort(0xFFFF0010u); }\n"
             "    sa2v_jt_fast_calls++;\n")
    print("fast: %d state stores, %d guest stores rewritten" % (n0, n1))
import os
# local includes of the source resolve next to the source, wherever the copy is written
srcdir = os.path.relpath(os.path.dirname(os.path.abspath(src)), os.path.dirname(os.path.abspath(out)))
t = re.sub(r'#include "(sa2v_[\w.]+\.h)"', lambda m: '#include "%s/%s"' % (srcdir, m.group(1)), t)
hdr = "/* GENERATED by tools/jobtwin/ctwin.py from %s: the job-safe copy (see that script). Do not edit. */\n" % src
open(out, "w").write(hdr + t)
print("%s: written" % out)
