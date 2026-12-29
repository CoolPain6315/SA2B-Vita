/* Minimal Remill runtime for the differential tests (host and Vita): guest memory is base + uint32.
 * Anything a translated function needs that is not here fails to link, which is the intended signal. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t *g_guest;

#define RD(name, T) T name(void *m, uint32_t a) { T v; memcpy(&v, g_guest + a, sizeof v); return v; }
#define WR(name, T) void *name(void *m, uint32_t a, T v) { memcpy(g_guest + a, &v, sizeof v); return m; }
RD(__remill_read_memory_8, uint8_t)
RD(__remill_read_memory_16, uint16_t)
RD(__remill_read_memory_32, uint32_t)
RD(__remill_read_memory_64, uint64_t)
RD(__remill_read_memory_f32, float)
RD(__remill_read_memory_f64, double)
WR(__remill_write_memory_8, uint8_t)
WR(__remill_write_memory_16, uint16_t)
WR(__remill_write_memory_32, uint32_t)
WR(__remill_write_memory_64, uint64_t)
WR(__remill_write_memory_f32, float)
WR(__remill_write_memory_f64, double)

void *__remill_function_return(void *s, uint32_t pc, void *m) { return m; }
/* A harness may end the case instead of the process (layout_diff.c): called before each exit below. */
__attribute__((weak)) void sa2v_stop_hook(int kind, uint32_t pc) { (void)kind; (void)pc; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) {
    sa2v_stop_hook(1, pc);
    fprintf(stderr, "missing block at 0x%08x\n", pc);
    exit(3);
}
/* Non-leaf tests (run.sh CALLEES=...) link the callees' translations and a dispatcher for them. */
__attribute__((weak)) void *sa2v_call_hook(void *s, uint32_t pc, void *m, int *handled) { *handled = 0; return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    int handled = 1;
    void *r = sa2v_call_hook(s, pc, m, &handled);
    if (handled) return r;
    sa2v_stop_hook(2, pc);
    fprintf(stderr, "unexpected call to 0x%08x (only leaf functions are tested)\n", pc);
    exit(3);
}
void *__remill_jump(void *s, uint32_t pc, void *m) {
    sa2v_stop_hook(3, pc);
    fprintf(stderr, "unexpected indirect jump to 0x%08x\n", pc);
    exit(3);
}
void *__remill_error(void *s, uint32_t pc, void *m) {
    sa2v_stop_hook(4, pc);
    fprintf(stderr, "remill error at 0x%08x\n", pc);
    exit(3);
}

/* The guest window for code compiled by tools/vita_ir_cleanup.py (declared there as a noalias, memory-free call). */
void *sa2v_guest_base(void) { return g_guest; }

/* 80-bit guest memory in the double-mode model (OpenSA2's __remill_read/write_memory_f80_dbl contract: the
 * register image is the double's 8 bytes then zero padding). Host-test version: x86-64 long double is the x87
 * 80-bit format, so the conversion is the hardware's (round to nearest for 80 -> 64). Signalling-NaN payload
 * handling differs from OpenSA2's soft version; NaN payload bits are reported separately by the comparer. */
#if defined(__x86_64__)
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0;
    memcpy(&ld, g_guest + a, 10);
    double d = (double)ld;
    memset(out, 0, 16);
    memcpy(out, &d, 8);
    return m;
}
void *__remill_write_memory_f80_dbl(void *m, uint32_t a, const uint8_t *v) {
    double d;
    memcpy(&d, v, 8);
    long double ld = d;
    memcpy(g_guest + a, &ld, 10);
    return m;
}
#else
/* Targets without an 80-bit type (the Vita): the integer conversions in tools/x87sem/runtime/sa2v_f80_soft.c,
 * checked bit-for-bit against the x87 on 2M values (tools/x87sem/runtime/test_f80_soft.c). */
void sa2v_f80_from_double(double d, uint8_t out[10]);
double sa2v_f80_to_double(const uint8_t in[10]);
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    double d = sa2v_f80_to_double(g_guest + a);
    memset(out, 0, 16);
    memcpy(out, &d, 8);
    return m;
}
void *__remill_write_memory_f80_dbl(void *m, uint32_t a, const uint8_t *v) {
    double d;
    memcpy(&d, v, 8);
    sa2v_f80_from_double(d, g_guest + a);
    return m;
}
#endif
void *__remill_sync_hyper_call(void *s, void *m, uint32_t call) {
    fprintf(stderr, "sync hyper call %u (cpuid/rdtsc/emulate) not supported in the difftest runtime\n", call);
    exit(3);
}

/* Speculative PC24 clones (tools/x87sem/top0_version.py, SA2V_SPEC=1). The undo log: u32 count, then per guest
 * store {u64 old bytes, u32 address, u32 size}, undone newest first. */
#define SA2V_SPEC_LOG_CAP 65536     /* entries; keep equal to SPEC_LOG_CAP in top0_version.py */
static uint8_t spec_log[8 + 16 * SA2V_SPEC_LOG_CAP] __attribute__((aligned(8)));   /* one thread here */
void *sa2v_spec_log(void) { return spec_log; }
unsigned sa2v_spec_undos;   /* rollbacks so far (reported by the Vita test app) */
void sa2v_spec_undo(const uint8_t *log) {
    uint32_t n;
    sa2v_spec_undos++;
    memcpy(&n, log, 4);
    if (n > SA2V_SPEC_LOG_CAP) {
        fprintf(stderr, "speculative clone overflowed its undo log (%u stores) and must roll back\n", n);
        exit(4);
    }
    while (n--) {
        const uint8_t *e = log + 8 + 16 * n;
        uint32_t a, size;
        memcpy(&a, e + 8, 4);
        memcpy(&size, e + 12, 4);
        memcpy(g_guest + a, e, size);      /* little-endian: the old value's low bytes */
    }
}
#if !defined(__arm__)
/* Host flag hooks. The x86 detects underflow after rounding (the Vita's VFP before), so the host cannot stand in
 * for the Vita's flags; instead SA2V_SPEC_MODE picks a test: "undo" (default) rolls back every call, checking the
 * undo path; "fast" never does, showing what the unchecked clone alone computes. */
int sa2v_spec_rollbacks;
void sa2v_spec_flags_clear(void) {}
int sa2v_spec_flags(void) {
    static int mode = -1;
    if (mode < 0) { const char *m = getenv("SA2V_SPEC_MODE"); mode = m && !strcmp(m, "fast") ? 0 : 1; }
    sa2v_spec_rollbacks += mode;
    return mode;
}
#endif
