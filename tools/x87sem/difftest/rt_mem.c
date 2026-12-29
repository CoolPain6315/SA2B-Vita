/* The memory-side runtime pieces of rt.c without its call/jump hooks, for builds that link the translator glue
 * (tools/x87sem/glue): the 80-bit guest memory accessors of the double-mode model and the hyper-call trap.
 * g_guest must be set to the guest base by the program. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t *g_guest;

void sa2v_f80_from_double(double d, uint8_t out[10]);
double sa2v_f80_to_double(const uint8_t in[10]);
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    double d = sa2v_f80_to_double((const uint8_t *)m + a);
    memset(out, 0, 16);
    memcpy(out, &d, 8);
    return m;
}
void *__remill_write_memory_f80_dbl(void *m, uint32_t a, const uint8_t *v) {
    double d;
    memcpy(&d, v, 8);
    sa2v_f80_from_double(d, (uint8_t *)m + a);
    return m;
}
/* CPUID and RDTSC (Remill SyncHyperCall kX86CPUID = 0x102, kX86ReadTSC = 0x103); others stop the program.
 * CPUID reports a plain Pentium 4-class CPU (FPU, TSC, CMOV, MMX, FXSR, SSE, SSE2), the level a PC player's CPU
 * gives the game's C runtime (which then picks its SSE2 math paths, as on PC). */
#if defined(__vita__) || defined(__arm__)
#define RO(r) VITA_##r
#else
#define RO(r) HOST_##r
#endif
#include <time.h>
static void set32(void *s, unsigned off, uint32_t v) { memcpy((uint8_t *)s + off, &v, 4); }
static uint32_t get32(void *s, unsigned off) { uint32_t v; memcpy(&v, (uint8_t *)s + off, 4); return v; }
void *__remill_sync_hyper_call(void *s, void *m, uint32_t call) {
    if (call == 0x102) {                         /* CPUID */
        uint32_t leaf = get32(s, RO(EAX)), a = 0, b = 0, c = 0, d = 0;
        if (leaf == 0) { a = 1; b = 0x756e6547; d = 0x49656e69; c = 0x6c65746e; }        /* "GenuineIntel" */
        else if (leaf == 1) { a = 0x00000F29; d = (1u << 0) | (1u << 4) | (1u << 8) | (1u << 15) | (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26); }
        set32(s, RO(EAX), a); set32(s, RO(EBX), b); set32(s, RO(ECX), c); set32(s, RO(EDX), d);
        return m;
    }
    if (call == 0x103) {                         /* RDTSC: a 1 GHz counter from the host clock */
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t t = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
        set32(s, RO(EAX), (uint32_t)t); set32(s, RO(EDX), (uint32_t)(t >> 32));
        return m;
    }
    { uint32_t pc; memcpy(&pc, (uint8_t *)s + 2472, 4);   /* State.gpr.rip (x86 32-bit: the PC Remill stored) */
      fprintf(stderr, "sync hyper call %u not supported yet (pc field 0x%08x)\n", call, pc);
      extern void sa2v_glue_print_shadow(void *, int) __attribute__((weak));
      if (sa2v_glue_print_shadow) sa2v_glue_print_shadow(s, 2);
      /* through the app's trap handler when there is one (the Vita app logs it; a bare exit was silent there) */
      extern void sa2v_glue_fatal(const char *) __attribute__((weak));
      if (sa2v_glue_fatal) { char m[96]; snprintf(m, sizeof m, "sync hyper call %u (an instruction without semantics)", call); sa2v_glue_fatal(m); } }
    exit(3);
    return m;
}
void *__remill_async_hyper_call(void *s, uint32_t pc, void *m) {
    (void)s;
    fprintf(stderr, "async hyper call (INT/INT3/UD2-type instruction) at 0x%08x\n", pc);
    extern void sa2v_glue_fatal(const char *) __attribute__((weak));
    if (sa2v_glue_fatal) { char m[96]; snprintf(m, sizeof m, "async hyper call (INT/INT3/UD2) at 0x%08x", pc); sa2v_glue_fatal(m); }
    exit(3);
    return m;
}
/* Remill's "undefined value" hooks (flags/registers an instruction leaves undefined): any value is valid; 0. In the
 * double-mode model the 80-bit one is a double. */
uint8_t  __remill_undefined_8(void)  { return 0; }
uint16_t __remill_undefined_16(void) { return 0; }
uint32_t __remill_undefined_32(void) { return 0; }
uint64_t __remill_undefined_64(void) { return 0; }
float    __remill_undefined_f32(void) { return 0; }
double   __remill_undefined_f64(void) { return 0; }
double   __remill_undefined_f80(void) { return 0; }
