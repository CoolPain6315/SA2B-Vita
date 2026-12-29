/* ref64 (built from ref32.c by tools/x87sem/difftest/make_ref64.py): runs SYNTHETIC x87 snippets in a 64-bit
 * process, because a 32-bit process in the Colima VM was found to round FLD m64 under PC24 (see
 * evidence/x87sem-oracle-01). Only position-independent snippets whose encodings mean the same in 64-bit mode
 * (no push/pop of 32-bit registers, addresses through eax/ecx/edx, ret) are valid here.
 *
 * ref32: run a real SA2 function natively on a real x87 (32-bit Linux process in the Colima VM).
 *
 * Ground truth for the x87 translator: the game's own machine code, executed by the Intel CPU, with the
 * register, stack, memory and x87 control-word inputs a test case gives. The whole PE image (headers and
 * every section) is mapped at its original virtual addresses, so code that reads its own constants works.
 * Functions that call imports (IAT) are out of scope for this runner.
 *
 * Build (inside the sa2v-remill image): gcc -m32 -O1 -no-pie -fno-pic -o ref32 ref32.c
 * Usage: ref32 EXE CASES.bin OUT.bin
 * Case and result formats: see cases.py (the generator and comparer).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <setjmp.h>
#include <signal.h>

#define IMAGE_BASE 0x00400000u
#define IMAGE_END  0x02800000u   /* SizeOfImage 0x2375000 plus slack */
#define SCRATCH    0x03000000u   /* test-case memory: 16 MiB */
#define SCRATCH_SZ 0x01000000u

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

static void map_image(const uint8_t *pe) {
    (void) pe;   /* ref64: no PE image (a 64-bit non-PIE binary itself lives at 0x400000); scratch only */
    if (mmap((void *)SCRATCH, SCRATCH_SZ, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0)
        != (void *)SCRATCH) { perror("mmap scratch"); exit(2); }
    return;
    void *m = mmap((void *)IMAGE_BASE, IMAGE_END - IMAGE_BASE, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (m != (void *)IMAGE_BASE) { perror("mmap image"); exit(2); }
    uint32_t lfanew = u32(pe + 0x3C), nsec = u16(pe + lfanew + 6), optsz = u16(pe + lfanew + 20);
    uint32_t hdrs = u32(pe + lfanew + 24 + 60);
    memcpy((void *)IMAGE_BASE, pe, hdrs);
    const uint8_t *s = pe + lfanew + 24 + optsz;
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        uint32_t take = raw < vsize || !vsize ? raw : vsize;
        memcpy((void *)(IMAGE_BASE + va), pe + rawptr, take);
    }
    if (mmap((void *)SCRATCH, SCRATCH_SZ, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0)
        != (void *)SCRATCH) { perror("mmap scratch"); exit(2); }
}

/* Registers handed to and from the trampoline. */
typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi; } Regs;
Regs in_r, out_r;
uint32_t target; uint64_t saved_rsp;
uint16_t in_cw;
uint8_t fsave_area[108];

/* Switch to the case's guest stack (ESP from the case, with its return-address slot already pointing back
 * here), load the registers and the control word, call, then capture registers and the whole x87 state. */
__attribute__((noinline)) static void run_one(void) {
    __asm__ volatile(
        "push %%rbx\n\t push %%rbp\n\t push %%r12\n\t"
        "movq %%rsp, saved_rsp(%%rip)\n\t"
        "fninit\n\t"
        "fldcw in_cw(%%rip)\n\t"
        "movl in_r+0(%%rip), %%eax\n\t"
        "movl in_r+4(%%rip), %%ecx\n\t"
        "movl in_r+8(%%rip), %%edx\n\t"
        "movl in_r+12(%%rip), %%ebx\n\t"
        "movl in_r+20(%%rip), %%ebp\n\t"
        "movl in_r+24(%%rip), %%esi\n\t"
        "movl in_r+28(%%rip), %%edi\n\t"
        "movl target(%%rip), %%r12d\n\t"
        "movl in_r+16(%%rip), %%esp\n\t"
        "call *%%r12\n\t"
        "movl %%eax, out_r+0(%%rip)\n\t"
        "movl %%ecx, out_r+4(%%rip)\n\t"
        "movl %%edx, out_r+8(%%rip)\n\t"
        "movl %%ebx, out_r+12(%%rip)\n\t"
        "movl %%esp, out_r+16(%%rip)\n\t"
        "movl %%ebp, out_r+20(%%rip)\n\t"
        "movl %%esi, out_r+24(%%rip)\n\t"
        "movl %%edi, out_r+28(%%rip)\n\t"
        "fnsave fsave_area(%%rip)\n\t"
        "movq saved_rsp(%%rip), %%rsp\n\t"
        "pop %%r12\n\t pop %%rbp\n\t pop %%rbx\n\t"
        ::: "memory", "rax", "rcx", "rdx", "rsi", "rdi", "r12");
}

static sigjmp_buf fault_jmp;
static void on_fault(int sig) { siglongjmp(fault_jmp, sig); }

int main(int argc, char **argv) {
    static uint8_t altstack[65536];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack, .ss_flags = 0};
    sigaltstack(&ss, NULL);
    struct sigaction sa = {0};
    sa.sa_handler = on_fault;
    sa.sa_flags = SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    if (argc != 4) { fprintf(stderr, "usage: ref32 EXE CASES.bin OUT.bin\n"); return 2; }
    long n, cn;
    uint8_t *pe = read_file(argv[1], &n);
    map_image(pe);
    uint8_t *c = read_file(argv[2], &cn), *p = c;
    FILE *out = fopen(argv[3], "wb");
    /* CASES.bin: u32 magic 'X87C', u32 target, u32 ncases, then per case:
     *   u16 cw, u16 pad, 8 x u32 regs, u32 nblocks, {u32 addr, u32 len, bytes}..., u32 nouts, {u32 addr, u32 len}... */
    if (u32(p) != 0x43373858u) { fprintf(stderr, "bad case file\n"); return 2; }
    target = u32(p + 4);
    uint32_t ncases = u32(p + 8);
    p += 12;
    fwrite(&ncases, 4, 1, out);
    for (uint32_t k = 0; k < ncases; k++) {
        memset((void *)SCRATCH, 0, SCRATCH_SZ);
        in_cw = u16(p); p += 4;
        memcpy(&in_r, p, 32); p += 32;
        uint32_t nb = u32(p); p += 4;
        for (uint32_t b = 0; b < nb; b++) {
            uint32_t a = u32(p), l = u32(p + 4);
            memcpy((void *)a, p + 8, l);
            p += 8 + l;
        }
        uint32_t status = 0;
        if (sigsetjmp(fault_jmp, 1) == 0) { run_one(); out_r.esp += 4; /* report as a 32-bit CALL/RET pair would leave ESP: the case ESP is its return slot, RET pops it */ }
        else { status = 1; memset(&out_r, 0, sizeof out_r); memset(fsave_area, 0, sizeof fsave_area); __asm__ volatile("fninit"); }
        /* OUT.bin per case: u32 status (1 = the code faulted), 8 x u32 regs, 108-byte FNSAVE image, outputs. */
        fwrite(&status, 4, 1, out);
        fwrite(&out_r, 32, 1, out);
        fwrite(fsave_area, 108, 1, out);
        uint32_t no = u32(p); p += 4;
        for (uint32_t o = 0; o < no; o++) {
            uint32_t a = u32(p), l = u32(p + 4);
            fwrite((void *)a, l, 1, out);
            p += 8;
        }
    }
    fclose(out);
    return 0;
}
