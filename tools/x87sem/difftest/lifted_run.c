/* lifted_run: run one translated SA2 function (Remill lift → OpenSA2 passes → our cleanup, compiled for this
 * host) on the same test cases as ref32, and write results in the same format.
 *
 * Guest memory is base + uint32 (OpenSA2's model): the PE image is mapped at its original VAs inside a
 * 64 MiB window, test memory at 0x03000000. The guest CPU state is Remill's X86State; the offsets come from
 * the generated offsets_<target>.h (tools/x87sem/gen_offsets.py), so this file has no layout knowledge.
 *
 * Build: clang -O1 -DLIFTED_FN=sub_426cc0 -include build/x87sem/offsets_host.h -o RUN lifted_run.c rt.c FN.host.o SHIMS
 * Usage: RUN EXE CASES.bin OUT.bin
 */
#include <fenv.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LIFTED_FN
#error "define LIFTED_FN (the lifted function's symbol, e.g. sub_426cc0)"
#endif
#define IMAGE_BASE 0x00400000u
#define WINDOW     0x04000000u
#define SCRATCH    0x03000000u
#define IMAGE_END  0x02800000u   /* the mapped image window ends here (the gap up to SCRATCH is unmapped) */
#define SCRATCH_SZ 0x01000000u

extern uint8_t *g_guest;
void *LIFTED_FN(void *state, uint32_t pc, void *mem);

static uint8_t *read_file(const char *p, long *n) {
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(2); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n);
    if (fread(b, 1, *n, f) != (size_t)*n) { perror("read"); exit(2); }
    fclose(f);
    return b;
}
static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static uint8_t *image_copy;
static sigjmp_buf fault_jmp;
static void on_fault(int sig) { siglongjmp(fault_jmp, sig); }

static void map_image(const uint8_t *pe) {
    uint32_t lfanew = u32(pe + 0x3C), nsec = u16(pe + lfanew + 6), optsz = u16(pe + lfanew + 20);
    memcpy(g_guest + IMAGE_BASE, pe, u32(pe + lfanew + 24 + 60));
    const uint8_t *s = pe + lfanew + 24 + optsz;
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        uint32_t take = raw < vsize || !vsize ? raw : vsize;
        memcpy(g_guest + IMAGE_BASE + va, pe + rawptr, take);
    }
    image_copy = malloc(IMAGE_END - IMAGE_BASE);
    memcpy(image_copy, g_guest + IMAGE_BASE, IMAGE_END - IMAGE_BASE);
}

int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: RUN EXE CASES.bin OUT.bin\n"); return 2; }
    /* The whole 32-bit guest space, reserved lazily, so a wild guest address faults like it would natively. Only
     * the image window is backed; other pages fault (and are reported as a fault, as on the real CPU). */
    g_guest = mmap(NULL, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    /* the same two windows ref32 maps: the PE image and the test scratch area */
    mprotect(g_guest + IMAGE_BASE, IMAGE_END - IMAGE_BASE, PROT_READ | PROT_WRITE);
    mprotect(g_guest + SCRATCH, SCRATCH_SZ, PROT_READ | PROT_WRITE);
    static uint8_t altstack[65536];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack, .ss_flags = 0};
    sigaltstack(&ss, NULL);
    struct sigaction sa = {0};
    sa.sa_handler = on_fault;
    sa.sa_flags = SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    long n, cn;
    map_image(read_file(argv[1], &n));
    uint8_t *c = read_file(argv[2], &cn), *p = c;
    if (u32(p) != 0x43373858u) { fprintf(stderr, "bad case file\n"); return 2; }
    uint32_t target = u32(p + 4), ncases = u32(p + 8);
    p += 12;
    FILE *out = fopen(argv[3], "wb");
    fwrite(&ncases, 4, 1, out);
    static uint8_t state[8192] __attribute__((aligned(16)));
    for (uint32_t k = 0; k < ncases; k++) {
        memcpy(g_guest + IMAGE_BASE, image_copy, IMAGE_END - IMAGE_BASE);   /* undo writes to globals */
        memset(g_guest + SCRATCH, 0, SCRATCH_SZ);
        memset(state, 0, sizeof state);
        uint16_t cw = u16(p); p += 4;
        uint32_t r[8];
        memcpy(r, p, 32); p += 32;
        const int offs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
        for (int i = 0; i < 8; i++) memcpy(state + offs[i], &r[i], 4);
        memcpy(state + HOST_FPU_CW, &cw, 2);
        uint32_t nb = u32(p); p += 4;
        for (uint32_t b = 0; b < nb; b++) {
            uint32_t a = u32(p), l = u32(p + 4);
            memcpy(g_guest + a, p + 8, l);
            p += 8 + l;
        }
        /* The runtime keeps the host's rounding mode equal to the guest CW's RC field (as OpenSA2's does). */
        static const int rc_mode[4] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
        fesetround(rc_mode[(cw >> 10) & 3]);
        uint32_t status = 0;
        if (sigsetjmp(fault_jmp, 1) == 0) LIFTED_FN(state, target, g_guest);
        else status = 1;
        fesetround(FE_TONEAREST);
        uint32_t o[8];
        for (int i = 0; i < 8; i++) memcpy(&o[i], state + offs[i], 4);
        fwrite(&status, 4, 1, out);
        if (status) memset(o, 0, sizeof o);
        fwrite(o, 32, 1, out);
        /* An FNSAVE-shaped image so the comparer reads both sides alike: CW, SW (TOP), and ST0..7 as 10-byte
         * slots holding what the lifted state holds (in double mode: the double's 8 bytes, then 2 zero bytes). */
        uint8_t fs[108] = {0};
        memcpy(fs + 0, state + HOST_FPU_CW, 2);
        memcpy(fs + 4, state + HOST_FPU_SW, 2);
        if (status) memset(fs, 0, sizeof fs);
#ifdef SA2V_PHYS_ST   /* sa2v semantics keep physical registers: ST(i) = elems[(TOP + i) & 7] */
        unsigned top = (fs[5] >> 3) & 7;
        for (int i = 0; i < 8; i++) memcpy(fs + 28 + 10 * i, state + HOST_ST0 + HOST_ST_STRIDE * ((top + i) & 7), 10);
#else
        for (int i = 0; i < 8; i++) memcpy(fs + 28 + 10 * i, state + HOST_ST0 + HOST_ST_STRIDE * i, 10);
#endif
        fwrite(fs, 108, 1, out);
        uint32_t no = u32(p); p += 4;
        for (uint32_t q = 0; q < no; q++) {
            uint32_t a = u32(p), l = u32(p + 4);
            fwrite(g_guest + a, l, 1, out);
            p += 8;
        }
    }
    fclose(out);
    return 0;
}
