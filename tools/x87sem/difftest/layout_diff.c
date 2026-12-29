/* layout_diff: run one translated function (host object) on N generated cases and write a layout-neutral record of
 * each result, so two builds of the same function with different x87 slot layouts (remill vs fx, tools/x87sem/x87_layout.py)
 * can be compared byte for byte (tools/x87sem/difftest/layout_diff.sh). Unlike lifted_run.c the cases also fill the x87
 * register file (eight physical slots, a random TOP), the arithmetic flags and the x87 condition bytes, and point the
 * GPRs into a random-filled scratch window, so x87 values enter through the state as well as through memory.
 * Build: clang -O1 -DLIFTED_FN=sub_X -DLIFTED_VA=0xX -include OFFSETS_host.h layout_diff.c rt.c FN.host.o SHIMS sa2v_x87_rt.c
 * Usage: RUN EXE N SEED OUT.bin   (EXE: the game's unpacked exe, mapped at its VAs like lifted_run.c) */
#include <fenv.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define IMAGE_BASE 0x00400000u
#define IMAGE_END  0x02800000u
#define SCRATCH    0x03000000u
#define SCRATCH_SZ 0x01000000u
#define FILL       0x00100000u   /* random-filled part of the scratch window (pointers land inside it) */
#define STACK_LO   (SCRATCH + 0x00800000u)
#define FLAGS0     2064u          /* ArithFlags (16 bytes) */
#define SWF_OFF    ((HOST_ST0 & ~15) + 256)   /* FPUStatusFlags (20 bytes) */

extern uint8_t *g_guest;
void *LIFTED_FN(void *state, uint32_t pc, void *mem);
volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *s) { (void)s; sa2v_preempt_flag = 0; }

static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static float rf(void) { return ((int32_t)rnd() % 200000) / 100.0f; }
static uint8_t *image_copy;
static sigjmp_buf fault_jmp;
static void on_fault(int sig) { siglongjmp(fault_jmp, sig); }
static uint32_t stop_pc;
/* rt.c: an unexpected call / indirect jump / missing block / error ends this case (status 0x100 + kind, the
 * target recorded) instead of the process, so a function that calls through a generated pointer still compares */
void sa2v_stop_hook(int kind, uint32_t pc) { stop_pc = pc; siglongjmp(fault_jmp, 0x100 + kind); }
/* intrinsics rt.c leaves out: an undefined value is 0 in both builds; a hyper call (int / sysenter) ends the case */
uint64_t __remill_undefined_64(void) { return 0; }
void *__remill_async_hyper_call(void *s, uint32_t pc, void *m) { sa2v_stop_hook(6, pc); return m; }
static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static void map_image(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *pe = malloc(n);
    if (fread(pe, 1, n, f) != (size_t)n) exit(2);
    fclose(f);
    uint32_t lfanew = u32(pe + 0x3C), nsec = u16(pe + lfanew + 6), optsz = u16(pe + lfanew + 20);
    memcpy(g_guest + IMAGE_BASE, pe, u32(pe + lfanew + 24 + 60));
    const uint8_t *s = pe + lfanew + 24 + optsz;
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        memcpy(g_guest + IMAGE_BASE + va, pe + rawptr, raw < vsize || !vsize ? raw : vsize);
    }
    image_copy = malloc(IMAGE_END - IMAGE_BASE);
    memcpy(image_copy, g_guest + IMAGE_BASE, IMAGE_END - IMAGE_BASE);
}
static uint64_t hash(const uint8_t *p, size_t n) {   /* word sum + FNV mix: cheap over the 36 MiB image */
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); h = (h ^ w) * 1099511628211ull; }
    return h;
}
static uint32_t ptr(void) { return SCRATCH + (rnd() % (FILL - 0x1000)) / 4 * 4; }

int main(int argc, char **argv) {
    if (argc != 5) { fprintf(stderr, "usage: RUN EXE N SEED OUT.bin\n"); return 2; }
    g_guest = mmap(NULL, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    mprotect(g_guest + IMAGE_BASE, IMAGE_END - IMAGE_BASE, PROT_READ | PROT_WRITE);
    mprotect(g_guest + SCRATCH, SCRATCH_SZ, PROT_READ | PROT_WRITE);
    mprotect(g_guest + 0x1000, IMAGE_BASE - 0x1000, PROT_READ | PROT_WRITE);   /* zero globals used as pointers: readable zeros */
    if (getenv("LD_ALLMEM"))   /* every guest page readable/writable (lazy zero pages): wild pointers read zeros instead of faulting */
        mprotect(g_guest, 1ull << 32, PROT_READ | PROT_WRITE);
    static uint8_t altstack[65536];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack, .ss_flags = 0};
    sigaltstack(&ss, NULL);
    struct sigaction sa = {0};
    sa.sa_handler = on_fault; sa.sa_flags = SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL);
    map_image(argv[1]);
    const unsigned n = (unsigned)atoi(argv[2]);
    FILE *out = fopen(argv[4], "wb");
    static uint8_t state[8192] __attribute__((aligned(16)));
    static const uint16_t cws[6] = {0x007F, 0x027F, 0x037F, 0x047F, 0x087F, 0x0C7F};
    const int offs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
    unsigned faults = 0, stops = 0; int lastsig = 0;
    for (unsigned k = 0; k < n; k++) {
        rs = 0x9E3779B97F4A7C15ull * (k + 1) ^ (uint64_t)strtoull(argv[3], NULL, 0);
        memcpy(g_guest + IMAGE_BASE, image_copy, IMAGE_END - IMAGE_BASE);
        memset(g_guest + (getenv("LD_ALLMEM") ? 0 : 0x1000), 0, IMAGE_BASE - 0x1000);
        for (uint32_t a = 0; a < FILL; a += 4) {   /* floats, small ints and scratch pointers */
            uint32_t r = rnd(), v = (r & 3) == 0 ? (rnd() & 0xFF) : (r & 3) == 1 ? ptr() : 0;
            if ((r & 3) >= 2) { float f = rf(); memcpy(&v, &f, 4); }
            memcpy(g_guest + SCRATCH + a, &v, 4);
        }
        memset(g_guest + SCRATCH + FILL, 0, SCRATCH_SZ - FILL);
        for (uint32_t a = STACK_LO - 0x8000; a < STACK_LO + 0x8000; a += 4) { uint32_t v = (rnd() & 1) ? ptr() : rnd() & 0xFFFF; memcpy(g_guest + a, &v, 4); }
        memset(state, 0, sizeof state);
        for (int i = 0; i < 8; i++) { uint32_t v = (rnd() & 1) ? ptr() : rnd() % 64; memcpy(state + offs[i], &v, 4); }
        { uint32_t esp = STACK_LO + (rnd() % 64) * 16; memcpy(state + HOST_ESP, &esp, 4); }
        const uint16_t cw = cws[rnd() % 6];
        memcpy(state + HOST_FPU_CW, &cw, 2);
        const unsigned top = (rnd() & 1) ? 0 : rnd() & 7;   /* half the cases at TOP 0 (the .top0 clone), half anywhere */
        const uint16_t sw = (uint16_t)((top << 11) | (rnd() & 0x4700u));
        memcpy(state + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 8; i++) { const double d = (double)rf() * (1.0 + 0x1p-30 * (rnd() & 0xFF)); memcpy(state + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
        for (int i = 0; i < 16; i += 2) state[FLAGS0 + 1 + i] = rnd() & 1;   /* CF PF AF ZF SF DF OF ... (DF cleared below) */
        state[2075] = 0;
        for (int i = 0; i < 20; i++) state[SWF_OFF + i] = (i < 16) ? (rnd() & 1) : 0;
        static const int rc_mode[4] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
        fesetround(rc_mode[(cw >> 10) & 3]);
        uint32_t status = 0; stop_pc = 0;
        int sig;
        if ((sig = sigsetjmp(fault_jmp, 1)) == 0) LIFTED_FN(state, LIFTED_VA, g_guest);
        else if (sig >= 0x100) status = (uint32_t)sig, stops++;
        else status = (uint32_t)sig, faults++, lastsig = sig;
        fesetround(FE_TONEAREST);
        /* the record: status, GPRs, arithmetic flags, CW/SW, x87 condition bytes, the eight physical registers
         * (the double and the two tail bytes, wherever this build's layout keeps them), memory hashes */
        fwrite(&status, 4, 1, out); fwrite(&stop_pc, 4, 1, out);
        for (int i = 0; i < 8; i++) fwrite(state + offs[i], 4, 1, out);
        fwrite(state + FLAGS0, 16, 1, out);
        fwrite(state + HOST_FPU_CW, 2, 1, out); fwrite(state + HOST_FPU_SW, 2, 1, out);
        fwrite(state + SWF_OFF, 20, 1, out);
        for (int i = 0; i < 8; i++) fwrite(state + HOST_ST0 + HOST_ST_STRIDE * i, 10, 1, out);
        const uint64_t h[3] = {hash(g_guest + SCRATCH, SCRATCH_SZ), hash(g_guest + IMAGE_BASE, IMAGE_END - IMAGE_BASE),
                               hash(g_guest + 0x1000, IMAGE_BASE - 0x1000)};
        fwrite(h, 24, 1, out);
        fflush(out);   /* whole records on disk: a run the time limit ends still compares on its finished cases */
    }
    fclose(out);
    printf("%u cases, %u faulted (last signal %d), %u stopped at a call/jump\n", n, faults, lastsig, stops);
    return 0;
}
