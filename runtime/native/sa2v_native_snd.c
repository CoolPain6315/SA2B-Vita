/* Native replacements for hot sound-thread routines (the CRI/XAudio2 streaming thread, guest start 0x784760, and
 * the DirectSound stream thread 0x7C58B0). Like the other runtime/native files, each function defines the symbol
 * sub_X, so the link uses it instead of the translated function. Proven bit-identical (guest memory the caller can
 * see, registers, x87 status word) against the translated code at x87 control words 0x27F and 0x7F by
 * tools/x87sem/difftest/snd_native_diff.sh.
 *
 * Common contract (as the other natives): callees are called through the translated/native symbol or
 * __remill_function_call with the guest's registers and frame; callee-saved registers are assumed preserved by
 * callees (C-compiled game code and the runtime's thunks are). Not reproduced: the stack below the final ESP (dead
 * temporaries), the x87 register slots' contents (every function leaves the x87 stack as it found it), FOP/FIP,
 * the x87 exception flags and EFLAGS. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#if !defined(__arm__)
#  include <stdio.h>
#  include <stdlib.h>
#  include "sa2v_rt.h"
#  include <time.h>
#endif

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_EBP VITA_EBP
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_DSB VITA_DSBASE
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_EBP HOST_EBP
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_DSB HOST_DSBASE
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
typedef float __attribute__((may_alias, aligned(1))) f32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline uint32_t rd16(const u8 *p) { return *(const u16u *)p; }
static inline void wr16(u8 *p, uint32_t v) { *(u16u *)p = (uint16_t)v; }
static inline float ldf(const u8 *p) { return *(const f32u *)p; }
static inline void stf(u8 *p, float v) { *(f32u *)p = v; }
/* guest address arithmetic is 32-bit: G(a) is the host pointer of guest address a (wrapped) */
#define G(a) (g + (uint32_t)(a))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* PC24 rounding exactly as the translated code does it (see sa2v_native_misc.c r24) */
double __sa2v_round24_wide(double v);
static inline double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    const uint32_t e = (uint32_t)(b >> 52) & 2047u;
    return e - 898u < 251u ? (double)(float)v : __sa2v_round24_wide(v);
}
static inline double RR(int p24, double v) { return p24 ? r24(v) : v; }

uint32_t sa2v_native_snd_calls[4];          /* statistics: 0x7845C0, 0x7D0A70, 0x841D90, 0x84BDA0 */
extern volatile uint32_t sa2v_cur_fn;       /* the profiler's "running now" marker */
#define MARK(va) (sa2v_cur_fn = (va))

void *__remill_function_call(void *, uint32_t, void *);
void *sub_7acde0(void *, uint32_t, void *);     /* memset */
void *sub_841970(void *, uint32_t, void *);     /* CRI ramped mix */
void *sub_832da0(void *, uint32_t, void *);     /* CRI add */
void *sub_8418b0(void *, uint32_t, void *);     /* CRI mix with gain */
void *sub_84ba80(void *, uint32_t, void *);     /* CRI channel-set init from a template */

/* register context for calls (the guest's registers as the native tracks them) */
struct cx { u8 *s, *g; void *mem; uint32_t self, eax, ecx, edx, ebx, esi, edi, ebp; };
static void cx_call(struct cx *c, void *(*fn)(void *, uint32_t, void *), uint32_t pc, uint32_t esp) {
    u8 *s = c->s;
    wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx);
    wr32(s + N_ESI, c->esi); wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, esp);
    if (fn) fn(s, pc, c->mem); else __remill_function_call(s, pc, c->mem);
    MARK(c->self);
    c->eax = rd32(s + N_EAX); c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX);
}
static void cx_out(struct cx *c, uint32_t ebx, uint32_t esi, uint32_t edi, uint32_t ebp, uint32_t esp) {
    u8 *s = c->s;
    wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, ebx);
    wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_EBP, ebp); wr32(s + N_ESP, esp);
}
/* x87 compare a <=> b: C3/C2/C0 as FCOM/FUCOM set them (in status-word bit positions) */
static inline uint16_t fcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500;
    return a < b ? 0x0100 : a > b ? 0 : 0x4000;
}
/* the compare's C-bits into the state's status word; returns the FNSTSW image with `depth` values on the x87
 * stack (TOP = top0 - depth). The low 16 bits of EAX are replaced by it where the guest executes FNSTSW AX. */
static inline uint32_t fnstsw(u8 *s, uint16_t cc, unsigned top0, unsigned depth) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    sw = (uint16_t)((sw & ~0x4700u) | cc); memcpy(s + N_SW, &sw, 2);     /* C1 = 0, as FCOM/FUCOM leave it */
    return (uint32_t)(uint16_t)((sw & ~0x3800u) | (((top0 - depth) & 7u) << 11));
}
static inline unsigned top_of(const u8 *s) { uint16_t sw; memcpy(&sw, s + N_SW, 2); return (sw >> 11) & 7u; }
#define AH(img) ((img) >> 8)
static inline int par_even(uint32_t v) { return !__builtin_parity(v & 0xFFu); }   /* x86 PF */

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x007845C0: the XAudio2 stream thread's block producer (register argument ESI = the stream object O;
 * plain `ret`). EnterCriticalSection(O+33018h) (import [0x8731EC]); if the render callback O->[8] is set and
 * O->[4] == 1: n = callback(O->[0Ch], 6, ch, 200h) (cdecl; ch = six channel buffers O+14h + 800h*k on the stack),
 * else the six buffers are cleared (memset 0x7ACDE0, 3000h bytes) and n = 200h. Then n frames are interleaved into
 * block O->[33014h] (O + 3014h + C000h*idx) as dst[6i+k] = ch[map[k]][i] with map = the dwords at 0x1751500 (read
 * per element, as the guest; hoisted when no store can reach them), each float moved through the x87 (FLD/FSTP
 * dword: a plain copy, signalling NaNs quieted as on the x87; current translated code copies them unchanged, a
 * NaN-bits-only difference the difftest counts apart). If n > 0 the block is submitted:
 * SourceVoice O->[10h] vtable +54h (stdcall (voice, &XAUDIO2_BUFFER{0, 24n, block, 0...}, 0)). The block index
 * advances (wraps at 4); LeaveCriticalSection (import [0x873120]).
 * Out: EAX/ECX/EDX as LeaveCriticalSection leaves them; EBX/EDI/EBP restored; ESI as the callees leave it;
 * ESP = E + 4. Frame (40h bytes) written as the guest does (the channel pointer table and the buffer struct). */
/* snd_split (run.cfg snd_split=1|2|4, host SA2V_SND_SPLIT; default 1 = the guest's single call): render the 200h
 * frames as N callback calls of 200h/N frames, the six channel pointers advanced by the frames done so far, then the
 * pointer table restored and n = the sum (a short return ends the block early). The CRI master render takes its
 * renderer locks (CriSrObjMaster A/B) once per callback call, so the main thread's per-tick sound server waits out at
 * most one sub-render instead of a whole 512-sample render (PERFORMANCE.md, CRI lock analysis e547cf4). The master
 * render mixes in 80h-frame chunks internally, so the stream is the same unless main changes voice state between
 * sub-calls (it then takes effect up to 384 frames earlier). Host SA2V_SND_HASH=file: one FNV-1a line per block. */
int sa2v_snd_split = 1;
/* cri_queue (run.cfg, default 4 = the game's): XAudio2 buffers the stream thread keeps queued. The four 0xC000-byte block
 * slots (O + 3014h, one 512-frame 6-ch float block = 0x3000 bytes) hold 8 blocks at a 0x6000 stride, so 8 needs no new
 * memory; 0x7845C0 and 0x784760 are the only users of the slot index O->[33014h]. Effect: refills may come ~85 ms late
 * instead of ~42 ms before the effects stream runs dry; costs up to ~43 ms more effect-start latency (HYPOTHESIS). */
int sa2v_cri_queue = 4;
static inline uint32_t cri_q(void) { return sa2v_cri_queue == 8 ? 8u : 4u; }
uint32_t sa2v_snd_subcalls;                 /* statistics: callback calls made by the split path */
#if !defined(__arm__)
static FILE *snd_hash;
static int snd_check_every, snd_check_from = 200;
/* host SA2V_SND_TIME=N: wall time of each render callback call (the CRI renderer locks are taken inside it) and of
 * each block (EnterCriticalSection to LeaveCriticalSection), one SNDTIME line to stderr every N blocks. */
static int snd_time_every;
static uint64_t snd_t_rend, snd_t_blk, snd_t_max, snd_t_first, snd_t_last, snd_t_n, snd_t_rendw;
static inline uint64_t snd_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
static void snd_host_init(void) {
    static int init; if (init) return; init = 1;
    const char *e;
    if ((e = getenv("SA2V_SND_TIME"))) snd_time_every = atoi(e);
    if ((e = getenv("SA2V_SND_SPLIT"))) sa2v_snd_split = atoi(e);
    if ((e = getenv("SA2V_SND_HASH"))) snd_hash = fopen(e, "w");
    if ((e = getenv("SA2V_SND_CHECK"))) snd_check_every = atoi(e);
    if ((e = getenv("SA2V_SND_CHECK_FROM"))) snd_check_from = atoi(e);
}
#endif
static inline uint32_t xcopy(uint32_t v) {     /* FLD m32 / FSTP m32 */
    return ((v & 0x7F800000u) == 0x7F800000u && (v & 0x007FFFFFu)) ? v | 0x00400000u : v;
}

/* Voice guard (crash dump 2026-11-08 07:10: Data abort in sub_7845c0, the source-voice pointer O->[10h] held a float,
 * 0xBF15940B = sample data, so something wrote an audio sample over it: O + 10h is the dword just below channel buffer 0
 * at O + 14h). The XAudio2 source voice is a COM object of the scratch window (tag at +4); when O->[10h] is not one,
 * the last voice seen valid for this O is written back (the stream is not lost) and the event is counted. SNDHEAL line at exit. */
#define SND_COM_LO (0x02B00000u + 128u * 32u * 4u)           /* SA2V_SCRATCH_BASE + SA2V_COM_VT_BYTES */
#define SND_COM_HI (0x02B00000u + 128u * 32u * 4u + 11264u * 16u)   /* up to the largest pool the window can hold */
uint32_t sa2v_snd_heal[8];   /* [0] voices repaired, [1] bad value, [2] O->[8], [3] O->[0Ch], [4] first sample word O->[14h], [5] bad with nothing to repair from */
static struct { uint32_t o, voice; } snd_good[4];
static inline int snd_voice_ok(const u8 *g, uint32_t v) {
    return v >= SND_COM_LO && v < SND_COM_HI && !(v & 15u) && rd32(g + v + 4u) == 0xC0A0C0A0u;
}
static uint32_t snd_heal_voice(u8 *g, uint32_t O) {
    const uint32_t v = rd32(g + O + 0x10u);
    int i, free_i = -1;
    for (i = 0; i < 4; i++) { if (snd_good[i].o == O) break; if (!snd_good[i].o && free_i < 0) free_i = i; }
    if (snd_voice_ok(g, v)) {
        if (i < 4) snd_good[i].voice = v; else if (free_i >= 0) { snd_good[free_i].o = O; snd_good[free_i].voice = v; }
        return v;
    }
    if (!sa2v_snd_heal[0] && !sa2v_snd_heal[5]) { sa2v_snd_heal[1] = v; sa2v_snd_heal[2] = rd32(g + O + 8u); sa2v_snd_heal[3] = rd32(g + O + 0xCu); sa2v_snd_heal[4] = rd32(g + O + 0x14u); }
    if (i < 4 && snd_good[i].voice) { sa2v_snd_heal[0]++; wr32(g + O + 0x10u, snd_good[i].voice); return snd_good[i].voice; }
    sa2v_snd_heal[5]++;
    return v;
}
/* snd_mid (run.cfg snd_mid=2|4, default 0 = off; 2026-11-12, City Escape car pile-ups): render the block as N sub-renders like
 * snd_split=N and, between two sub-renders, answer a command the main thread is BLOCKED on (aud2 post_wait / flush) instead of
 * after the whole block. Why (VERIFIED, Vita, evidence/ov-20261112/d3-car-aud): 334 voice creates made main wait 598 ms; only
 * 106 ms of it was the create itself on this thread, the rest was queueing behind a 512-frame block (4.9 ms in a pile-up) and
 * the 1 ms sleep step. Each crash sound start is one such wait, outside the tick ("other" in FRAMETRACE: 2.4 -> 9.1 ms/frame).
 * Same rules as the drain between two blocks of a refill burst: ring order, on this thread, locks A+B free (the CRI render
 * takes them once per callback call), the stream critical section stays ours. Effect on the sound: a command lands up to 384
 * frames (8 ms) earlier than at the block boundary, as with snd_split when main got the renderer locks between sub-renders.
 * The 8 registers and ESP of the state are saved and restored by the drain; its replay frames go below S - 0x40. */
int sa2v_snd_mid = 4;   /* Wave 45: 4x128 = AUD2M_N (restores 100% native NEON AUD2M mixer + drain after last chunk + PI 160->155; 8x64 broke n%128!) */
uint32_t sa2v_snd_mid_drains;               /* statistics: drains made between sub-renders */
void sa2v_aud2_drain(void *state, void *memory) __attribute__((weak));
void sa2v_aud2_publish(void *memory) __attribute__((weak));
int sa2v_aud2_waiting(void) __attribute__((weak));
extern int sa2v_audio_native;
/* the render callback call(s) of sub_7845c0 (callback in C->ecx; returns n in C->eax) */
static uint32_t snd_render(struct cx *C, u8 *g, uint32_t S, uint32_t O, int parts) {
    uint32_t n;
    if (parts == 1) {
        C->eax = rd32(G(O + 0x0C)); C->edx = S + 4;
        wr32(G(S - 4), 0x200); wr32(G(S - 8), S + 4); wr32(G(S - 0x0C), 6); wr32(G(S - 0x10), C->eax);
        wr32(G(S - 0x14), 0x00784629u);
        cx_call(C, 0, C->ecx, S - 0x14);
        n = C->eax;
    } else {
        const uint32_t cb = C->ecx, part = 0x200u / (uint32_t)parts;
        n = 0;
        for (int j = 0; j < parts; j++) {
            for (uint32_t k = 0; k < 6; k++) wr32(G(S + 4 + 4 * k), O + 0x14u + 0x800u * k + 4u * n);
            C->eax = rd32(G(O + 0x0C)); C->ecx = cb; C->edx = S + 4;
            wr32(G(S - 4), part); wr32(G(S - 8), S + 4); wr32(G(S - 0x0C), 6); wr32(G(S - 0x10), C->eax);
            wr32(G(S - 0x14), 0x00784629u);
            cx_call(C, 0, cb, S - 0x14);
            sa2v_snd_subcalls++;
            const uint32_t r = C->eax;
            if (r > part) { n += r; break; }   /* not expected: keep the callback's count as the guest would */
            n += r;
            if (r < part) break;
            if (sa2v_snd_mid && sa2v_audio_native && sa2v_aud2_waiting && sa2v_aud2_waiting() && sa2v_aud2_drain) {
                wr32(C->s + N_ESP, S - 0x40u);                 /* below the callback's argument slots (S - 0x14) */
                sa2v_aud2_drain(C->s, C->mem); MARK(C->self);
                if (sa2v_aud2_publish) sa2v_aud2_publish(C->mem);
                sa2v_snd_mid_drains++;
            }
        }
        for (uint32_t k = 0; k < 6; k++) wr32(G(S + 4 + 4 * k), O + 0x14u + 0x800u * k);
        C->eax = n;
    }
    return n;
}
#if !defined(__arm__)
/* host check SA2V_SND_CHECK=N (every Nth rendered block, up to 12 checks): guest memory (256 MB) snapshot, render
 * unsplit -> M1, rewind, render unsplit again (noise floor: must equal M1), rewind, render split (sa2v_snd_split, or 4)
 * and compare with M1, the dead stack below the frame excluded. Prints SNDCHECK lines; the split result is kept.
 * Limitation: the main thread keeps running during the check, so a rewind can undo its writes; runs often fault in main
 * after the first one or two checks (SA2V_SND_CHECK_FROM=block, default 200 = after loading; one run at a time). */
static int snd_checks, snd_blocks;
#define SND_MLO 0x10000u                /* host guest window: null guard below, PROT_NONE above (prof_glue.c) */
#define SND_MHI ((uint32_t)SA2V_WINDOW_HI)
static uint32_t snd_diff(const u8 *a, const u8 *b, uint32_t lo, uint32_t hi, uint32_t *first, uint32_t *last) {
    uint32_t d = 0; *first = *last = 0;
    for (uint32_t x = SND_MLO; x < SND_MHI; x += 4096) {
        if (x + 4096 > lo && x < hi) {        /* the excluded stack window: byte compare outside it */
            for (uint32_t y = x; y < x + 4096; y++) if ((y < lo || y >= hi) && a[y] != b[y]) { if (!d) *first = y; *last = y; d++; }
            continue;
        }
        if (memcmp(a + x, b + x, 4096)) for (uint32_t y = x; y < x + 4096; y++) if (a[y] != b[y]) { if (!d) *first = y; *last = y; d++; }
    }
    return d;
}
static uint32_t snd_render_checked(struct cx *C, u8 *g, uint32_t S, uint32_t O, int parts) {
    snd_blocks++;
    if (!snd_check_every || snd_blocks < snd_check_from || snd_blocks % snd_check_every || snd_checks >= 12) return snd_render(C, g, S, O, parts);
    snd_checks++;
    static u8 *m0, *m1, *m2;
    if (!m0) { m0 = malloc(SND_MHI); m1 = malloc(SND_MHI); m2 = malloc(SND_MHI); }
    const int sp = parts > 1 ? parts : 4;
    const struct cx c0 = *C;                   /* the registers (cx_call writes them all, ESP included) */
    u8 sw0[2]; memcpy(sw0, C->s + N_SW, 2);
    memcpy(m0 + SND_MLO, g + SND_MLO, SND_MHI - SND_MLO);
    uint32_t n1 = snd_render(C, g, S, O, 1); const struct cx c1 = *C; memcpy(m1 + SND_MLO, g + SND_MLO, SND_MHI - SND_MLO);
    memcpy(g + SND_MLO, m0 + SND_MLO, SND_MHI - SND_MLO); *C = c0; memcpy(C->s + N_SW, sw0, 2);
    uint32_t n2 = snd_render(C, g, S, O, 1); memcpy(m2 + SND_MLO, g + SND_MLO, SND_MHI - SND_MLO);
    const uint32_t lo = S - 0x10000u, hi = S + 0x40u;
    uint32_t f, l, dn = snd_diff(m1, m2, lo, hi, &f, &l);
    fprintf(stderr, "SNDCHECK %d block %d unsplit-repeat n %u/%u diff %u bytes [%08x..%08x]\n", snd_checks, snd_blocks, n1, n2, dn, f, l);
    memcpy(g + SND_MLO, m0 + SND_MLO, SND_MHI - SND_MLO); *C = c0; memcpy(C->s + N_SW, sw0, 2);
    uint32_t ns = snd_render(C, g, S, O, sp);
    uint32_t ds = snd_diff(m1, g, lo, hi, &f, &l);
    uint32_t dout = 0;
    for (uint32_t k = 0; k < 6; k++) for (uint32_t i = 0; i < 4u * 0x200u; i++) dout += m1[O + 0x14u + 0x800u * k + i] != g[O + 0x14u + 0x800u * k + i];
    fprintf(stderr, "SNDCHECK %d block %d split%d n %u/%u diff %u bytes [%08x..%08x] channel-buffer bytes differing %u regs %s\n",
            snd_checks, snd_blocks, sp, n1, ns, ds, f, l, dout,
            c1.eax == C->eax && c1.ebx == C->ebx && c1.esi == C->esi && c1.edi == C->edi && c1.ebp == C->ebp ? "same" : "DIFF");
    {   /* split-only bytes: differ from M1 after the split render but were stable across the unsplit repeat (M1 == M2) */
        uint32_t so = 0, shown = 0, y = SND_MLO;
        while (y < SND_MHI) {
            if ((y >= lo && y < hi) || m1[y] == g[y] || m1[y] != m2[y]) { y++; continue; }
            uint32_t z = y; while (z < SND_MHI && m1[z] != g[z] && m1[z] == m2[z] && !(z >= lo && z < hi)) z++;
            so += z - y;
            if (shown++ < 8) fprintf(stderr, "SNDCHECK   split-only %08x..%08x (%u bytes)\n", y, z, z - y);
            y = z + 1;
        }
        fprintf(stderr, "SNDCHECK %d split-only bytes %u in %u ranges\n", snd_checks, so, shown);
    }
    return ns;
}
#endif
void *sub_7845c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x7845c0u);
#if !defined(__arm__)
    snd_host_init();
#endif
#if !defined(__arm__)
    const uint64_t tb0 = snd_time_every ? snd_now() : 0;
#endif
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    struct cx C = { s, g, memory, 0x7845c0u, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                    rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    const uint32_t E = rd32(s + N_ESP), S = E - 0x40, O = C.esi;
    wr32(G(S), C.ebx);                                          /* push ebx */
    C.ebx = O + 0x33018u;
    wr32(G(S - 4), C.ebx); wr32(G(S - 8), 0x007845D1u);
    cx_call(&C, 0, rd32(g + 0x008731ECu), S - 8);               /* EnterCriticalSection */
    for (uint32_t k = 0; k < 6; k++) wr32(G(S + 4 + 4 * k), O + 0x14u + 0x800u * k);
    C.ecx = rd32(G(O + 8)); C.edx = O + 0x2014u; C.eax = O + 0x14u;
    uint32_t n;
    if (C.ecx != 0 && rd32(G(O + 4)) == 1) {
        const int parts = (sa2v_snd_mid == 2 || sa2v_snd_mid == 4 || sa2v_snd_mid == 8) ? sa2v_snd_mid
                        : (sa2v_snd_split == 2 || sa2v_snd_split == 4 || sa2v_snd_split == 8) ? sa2v_snd_split : 1;
#if !defined(__arm__)
        if (snd_time_every) {
            const uint64_t t0 = snd_now();
            n = snd_render_checked(&C, g, S, O, parts);
            const uint64_t d = snd_now() - t0;
            snd_t_rend += d; snd_t_rendw += d; if (d > snd_t_max) snd_t_max = d;
        } else
        n = snd_render_checked(&C, g, S, O, parts);
#else
        n = snd_render(&C, g, S, O, parts);
#endif
    } else {
        wr32(G(S - 4), 0x3000); wr32(G(S - 8), 0); wr32(G(S - 0x0C), C.eax); wr32(G(S - 0x10), 0x0078463Bu);
        cx_call(&C, sub_7acde0, 0x7acde0, S - 0x10);
        n = C.eax = 0x200;
    }
    const uint32_t edi0 = C.edi, ebp0 = C.ebp;
    wr32(G(S - 4), edi0);                                       /* push edi */
    const uint32_t blk = O + 0x3014u + rd32(G(O + 0x33014u)) * (cri_q() == 8 ? 0x6000u : 0xC000u);
    C.ecx = 0;
    if (n != 0) {
        wr32(G(S - 8), ebp0);                                   /* push ebp */
        /* hoisting the map and the pointer slots is safe when no store [blk, blk + 24n) can reach them */
        const uint32_t end = blk + 24u * n;
        int hoist = n < 0x08000000u && end > blk && (end <= 0x01751500u || blk >= 0x01751518u);
        uint32_t src[6], slot[6];
        for (int k = 0; k < 6; k++) {
            slot[k] = S + 4 + 4 * rd32(g + 0x01751500u + 4 * k);
            if (!(slot[k] + 4u <= blk || slot[k] >= end) || slot[k] > 0xFFFFFFFBu) hoist = 0;
            src[k] = rd32(G(slot[k]));
        }
        uint32_t ebp = ebp0;
        if (hoist) {
            u8 *d = G(blk);
            for (uint32_t i = 0; i < n; i++, d += 24)
                for (int k = 0; k < 6; k++) wr32(d + 4 * k, xcopy(rd32(G(src[k] + 4 * i))));
            ebp = src[5];
        } else {
            for (uint32_t i = 0; i < n; i++)
                for (int k = 0; k < 6; k++) {
                    ebp = rd32(G(S + 4 + 4 * rd32(g + 0x01751500u + 4 * k)));
                    wr32(G(blk + 24 * i + 4 * k), xcopy(rd32(G(ebp + 4 * i))));
                }
        }
        (void)ebp;
#if !defined(__arm__)
        {   /* host check: FNV-1a of each interleaved block (split vs unsplit comparison) */
            if (snd_hash) { FILE *hf = snd_hash; uint32_t h = 2166136261u; const u8 *d = G(blk);
                      for (uint32_t i = 0; i < 24u * n; i++) h = (h ^ d[i]) * 16777619u;
                      fprintf(hf, "%u %08x\n", n, h); fflush(hf); }
        }
#endif
        C.ecx = n;
        C.ebp = rd32(G(S - 8));                                 /* pop ebp */
        /* submit */
        const uint32_t voice = snd_heal_voice(g, O), vt = rd32(G(voice));
        wr32(G(S + 0x1C), 0); wr32(G(S + 0x20), 24u * n); wr32(G(S + 0x24), blk);
        for (uint32_t a = S + 0x28; a != S + 0x40; a += 4) wr32(G(a), 0);
        wr32(G(S - 8), 0); wr32(G(S - 0x0C), S + 0x1C); wr32(G(S - 0x10), voice); wr32(G(S - 0x14), 0x00784730u);
        C.eax = rd32(G(vt + 0x54)); C.ecx = vt; C.edx = S + 0x1C; C.edi = blk;
        cx_call(&C, 0, C.eax, S - 0x14);
    } else {
        C.edi = blk;
    }
    {
        uint32_t ix = rd32(G(O + 0x33014u)) + 1; wr32(G(O + 0x33014u), ix);
        if (rd32(G(O + 0x33014u)) >= cri_q()) wr32(G(O + 0x33014u), 0);
    }
    C.edi = rd32(G(S - 4));                                     /* pop edi */
    wr32(G(S - 4), C.ebx); wr32(G(S - 8), 0x00784751u);
    cx_call(&C, 0, rd32(g + 0x00873120u), S - 8);               /* LeaveCriticalSection */
#if !defined(__arm__)
    if (snd_time_every) {
        const uint64_t t1 = snd_now();
        if (!snd_t_first) snd_t_first = tb0;
        snd_t_blk += t1 - tb0; snd_t_n++;
        if (snd_t_n % (uint64_t)snd_time_every == 0) {
            fprintf(stderr, "SNDTIME blocks %llu render avg %.3f ms max %.3f ms | block avg %.3f ms | render duty %.1f %% of wall (last %d blocks over %.2f s)\n",
                    (unsigned long long)snd_t_n, snd_t_rend / 1e6 / snd_time_every, snd_t_max / 1e6, snd_t_blk / 1e6 / snd_time_every,
                    100.0 * snd_t_rendw / (double)(t1 - (snd_t_last ? snd_t_last : snd_t_first)), snd_time_every,
                    (t1 - (snd_t_last ? snd_t_last : snd_t_first)) / 1e9);
            snd_t_rend = snd_t_blk = snd_t_max = snd_t_rendw = 0; snd_t_last = t1;
            extern int sa2v_snd_fast; extern uint32_t sa2v_snd_fast_stat[8];
            if (sa2v_snd_fast) fprintf(stderr, "SNDFAST resampler %u fast %u redone %u not eligible | ADX %u %u %u | gain %u %u\n",
                sa2v_snd_fast_stat[0], sa2v_snd_fast_stat[1], sa2v_snd_fast_stat[2], sa2v_snd_fast_stat[3], sa2v_snd_fast_stat[4],
                sa2v_snd_fast_stat[5], sa2v_snd_fast_stat[6], sa2v_snd_fast_stat[7]);
        }
    }
#endif
    cx_out(&C, rd32(G(S)), C.esi, C.edi, C.ebp, E + 4);
    sa2v_native_snd_calls[0]++;
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x007D0A70: the stream thread's ADX block decoder (cdecl (src, bytes, outL, histL, outR, histR, c1, c2,
 * keyp, mult, add); plain `ret`), a jump to the stereo decoder 0x7D0750 when [0x1763C14] == 0, else to the
 * stereo-to-mono one 0x7D03C0 (both reached only through this jump; they are inlined here).
 * Per pair of 18-byte frames (L at src, R at src + 12h; bytes / 2 pairs, C's truncating division): a big-endian
 * scale with bit 15 set ends the call (EAX = 2 * pairs done, no history written back); else the scrambled scale
 * sc = ((key ^ raw) & 1FFFh) + 1 with the 15-bit key at keyp advanced key = (key * mult + add) & 7FFFh (once per
 * channel). Then 32 samples per channel, two per byte: s = clamp16(((c1 * h0 + c2 * h1) >> 12) + nib * sc) (32-bit
 * wrapping IMUL, arithmetic shifts; the high nibble by SAR 4 of the signed byte, the low one through the table at
 * 0x878A78). Stereo: L to outL, R to outR (in the guest's order: L1, R1, L2, R2); mono: m = clamp16(7 * (L + R) /
 * 10) (the guest's multiply-high division) to outR then outL, twice. At the end the histories are stored as words.
 * Out: EAX = bytes (or 2 * pairs on a bad scale), ECX/EDX as the guest leaves them, the argument slots the guest
 * reuses ([E+4] = R's h0 as a dword, [E+0Ch] / [E+14h] = the advanced output pointers), EBX/ESI/EDI/EBP restored,
 * ESP = E + 4. (Outputs overlapping the arguments or the scale table are not modelled: the guest would decode its
 * own arguments.) */
static inline int32_t clamp16(int32_t v) { return v > 0x7FFF ? 0x7FFF : v < -0x8000 ? -0x8000 : v; }
static inline int32_t adx_pred(int32_t c1, int32_t c2, int32_t h0, int32_t h1, int32_t nib, int32_t sc) {
    const int32_t p = (int32_t)((uint32_t)c1 * (uint32_t)h0 + (uint32_t)c2 * (uint32_t)h1) >> 12;
    return clamp16((int32_t)((uint32_t)p + (uint32_t)nib * (uint32_t)sc));
}
static inline int32_t mono710(int32_t a, int32_t b) {
    const int32_t t = (int32_t)(7u * ((uint32_t)a + (uint32_t)b));
    int32_t q = (int32_t)(uint32_t)((uint64_t)((int64_t)t * 0x66666667LL) >> 32) >> 2;
    q += (int32_t)((uint32_t)q >> 31);
    return clamp16(q);
}
static inline uint32_t bswap16(uint32_t v) { return ((v >> 8) & 0xFFu) | ((v << 8) & 0xFF00u); }
void (*sa2v_adx_lat_decode)(uint32_t frames);   /* runtime/native/sa2v_musiclat.c (run.cfg music_lat / music_kick); NULL = off */
volatile unsigned sa2v_adx_decode_calls;   /* sa2v_music_game.c MUSICT: first ADX block decoded after a music start */
void *sub_7d0a70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x7d0a70u);
    sa2v_adx_decode_calls++;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const int mono = rd32(g + 0x01763C14u) != 0;
    uint32_t src = rd32(G(E + 4));
    const uint32_t len = rd32(G(E + 8)), h0p = rd32(G(E + 0x10)), h1p = rd32(G(E + 0x18));
    uint32_t oL = rd32(G(E + 0x0C)), oR = rd32(G(E + 0x14));
    const int32_t c1 = (int16_t)rd16(G(E + 0x1C)), c2 = (int16_t)rd16(G(E + 0x20));
    const uint32_t keyp = rd32(G(E + 0x24)), mult = rd32(G(E + 0x28)), add = rd32(G(E + 0x2C));
    int32_t tab[16];
    for (int i = 0; i < 16; i++) tab[i] = (int32_t)rd32(g + 0x00878A78u + 4 * i);
    int32_t hL0 = (int16_t)rd16(G(h0p)), hL1 = (int16_t)rd16(G(h0p + 2));
    int32_t hR0 = (int16_t)rd16(G(h1p)), hR1 = (int16_t)rd16(G(h1p + 2));
    const int32_t n = (int32_t)len / 2;
    uint32_t eax = len, ecx, edx;
    int32_t f;
    for (f = 0; f < n; f++) {
        const uint32_t rawL = bswap16(rd16(G(src)));
        if (rawL & 0x8000u) { eax = 2u * (uint32_t)f; ecx = mono ? rawL : src; edx = mono ? keyp : (uint32_t)f; goto bad; }
        uint32_t key = rd16(G(keyp));
        const int32_t scL = (int32_t)(((key ^ rawL) & 0x1FFFu) + 1u);
        key = (key * mult + add) & 0x7FFFu; wr16(G(keyp), key);
        const uint32_t rawR = bswap16(rd16(G(src + 0x12)));
        if (rawR & 0x8000u) { eax = 2u * (uint32_t)f; ecx = mono ? rawR : src; edx = mono ? keyp : key; goto bad; }
        const int32_t scR = (int32_t)(((key ^ rawR) & 0x1FFFu) + 1u);
        key = (key * mult + add) & 0x7FFFu; wr16(G(keyp), key);
        uint32_t p = src + 2;
        for (int j = 0; j < 16; j++, p++) {
            const int32_t bL = (int8_t)*G(p), bR = (int8_t)*G(p + 0x12);
            const int32_t sL1 = adx_pred(c1, c2, hL0, hL1, bL >> 4, scL);
            const int32_t sR1 = adx_pred(c1, c2, hR0, hR1, bR >> 4, scR);
            const int32_t sL2 = adx_pred(c1, c2, sL1, hL0, tab[bL & 15], scL);
            const int32_t sR2 = adx_pred(c1, c2, sR1, hR0, tab[bR & 15], scR);
            if (!mono) {
                wr16(G(oL), (uint32_t)sL1); wr16(G(oR), (uint32_t)sR1);
                wr16(G(oL + 2), (uint32_t)sL2); wr16(G(oR + 2), (uint32_t)sR2);
            } else {
                const int32_t m1 = mono710(sR1, sL1), m2 = mono710(sR2, sL2);
                wr16(G(oR), (uint32_t)m1); wr16(G(oL), (uint32_t)m1);
                wr16(G(oR + 2), (uint32_t)m2); wr16(G(oL + 2), (uint32_t)m2);
            }
            oL += 4; oR += 4;
            hL1 = sL1; hL0 = sL2; hR1 = sR1; hR0 = sR2;
        }
        src += 0x24;
    }
    /* the end: histories stored, in the guest's order */
    if (!mono) {
        wr16(G(h0p + 2), (uint32_t)hL1); wr16(G(h0p), (uint32_t)hL0);
        wr16(G(h1p), (uint32_t)hR0); wr16(G(h1p + 2), (uint32_t)hR1);
        ecx = src;
        edx = ((n > 0 ? (uint32_t)n : 0u) & 0xFFFF0000u) | (uint16_t)hL0;
    } else {
        wr16(G(h0p), (uint32_t)hL0); wr16(G(h0p + 2), (uint32_t)hL1);
        wr16(G(h1p + 2), (uint32_t)hR1); wr16(G(h1p), (uint32_t)hR0);
        ecx = (h0p & 0xFFFF0000u) | (uint16_t)hR0;
        edx = n > 0 ? oR : ((int32_t)len < 0 ? 0xFFFFFFFFu : 0u);
    }
    eax = rd32(G(E + 8));
    if (sa2v_adx_lat_decode && n > 0) sa2v_adx_lat_decode(32u * (uint32_t)n);   /* MUSICLAT: decoded frames */
bad:
    wr32(G(E + 4), (uint32_t)hR0); wr32(G(E + 0x0C), oL); wr32(G(E + 0x14), oR);
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    sa2v_native_snd_calls[1]++;
    return memory;
}

/* the SEH / __chkstk / cookie frame shared by 0x841D90 and 0x84BDA0 (as 0x831DE0 in sa2v_native_misc.c):
 * push -1, push handler, push fs:[0]; __chkstk(size) (its return address at E-10h, its push ecx at E-14h, the
 * return address copied to the new ESP - 4); cookie ^ ESP at E-10h; push ebx/ebp/esi/edi; cookie ^ ESP; fs:[0] =
 * E-0Ch. Returns S (ESP after the pushes). */
static uint32_t seh_enter(struct cx *c, uint32_t E, uint32_t handler, uint32_t size, uint32_t ret, uint32_t fsb, uint32_t cookie) {
    u8 *g = c->g;
    wr32(G(E - 4), 0xFFFFFFFFu); wr32(G(E - 8), handler); wr32(G(E - 0x0C), rd32(G(fsb)));
    const uint32_t B = E - 0x0C - size;                      /* ESP after __chkstk */
    wr32(G(E - 0x10), ret); wr32(G(E - 0x14), c->ecx); wr32(G(B - 4), ret);
    wr32(G(E - 0x10), cookie ^ B);
    wr32(G(B - 4), c->ebx); wr32(G(B - 8), c->ebp); wr32(G(B - 0x0C), c->esi); wr32(G(B - 0x10), c->edi);
    const uint32_t S = B - 0x14;
    wr32(G(S), cookie ^ (B - 0x10));
    wr32(G(fsb), E - 0x0C);
    return S;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00841D90: a CRI matrix mixer (stdcall (a1 = output channel set B, a2 = the mixer M); `ret 8`). Frame as
 * seh_enter (handler 0x86D7FB, __chkstk 109Ch); a local channel set L (8 buffers of 80h floats, gain [0x897100])
 * filled by M's input hook ([[M]]'s first virtual, thiscall (&L); called without a null check, as the guest).
 * No input channels: L's pointers cleared. Else for each input ch < 8 present in L with its flag set, and each
 * output k < 8 present in B: with new = M[4 + 4(k + 8ch)], old = M[124h + same]: if old != new (FUCOM; also
 * unordered) the ramp 0x841970(out, in, B.n, (float)((new - old) / L.n), old) and old = new; else unless
 * [0x899040] < new < [0x89903C] (silence): new == 1 -> 0x832DA0(out, in, B.n), else 0x8418B0(out, in, B.n, new);
 * B's flag k set when mixed. Then outputs 8..15 from input channel 0 (the guest's channel-map bytes are its zeroed
 * loop counters) with M[104h + 4k] / M[224h + 4k], skipped when both are below [0x89903C]; flags at B+58h. Then
 * L's pointers cleared, fs:[0] restored, the cookie check (only compares).
 * Out: EAX = the clearing loop's end, ECX = the cookie, EDX as the guest leaves it, EBX/ESI/EDI/EBP restored,
 * ESP = E + 0Ch, TOP unchanged, the status word's C-bits from the last compare (or callee). Every x87 step
 * rounded per the CW; FNSTSW images (EAX's low half, passed to callees) rebuilt as the guest's. */
void *sub_841d90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x841d90u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    struct cx C = { s, g, memory, 0x841d90u, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                    rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    const uint32_t ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = C.ebp;
    const uint32_t E = rd32(s + N_ESP), fsb = rd32(s + N_DSB - 16), cookie = rd32(g + 0x00917300u);
    const int p24 = pc24(s);
    const unsigned top0 = top_of(s);
    const uint32_t S = seh_enter(&C, E, 0x0086D7FBu, 0x109C, 0x00841DA8u, fsb, cookie), L = S + 0x24;
    const uint32_t a1 = rd32(G(E + 4)), a2 = rd32(G(E + 8));
    wr32(G(L + 0x4C), rd32(g + 0x00897100u));
    wr32(G(S + 0x20), a2);
    wr32(G(L + 0x40), 8); wr32(G(L + 0x44), 0); wr32(G(L + 0x48), 0x80);
    for (uint32_t i = 0; i < 4; i++) wr32(G(L + 0x50 + 4 * i), 0);
    for (uint32_t i = 0; i < rd32(G(L + 0x40)); i++) wr32(G(L + 4 * i), L + 0x60 + 0x204 * i);
    /* the input hook */
    C.ebx = a1; C.ebp = a2; C.esi = 0;
    C.ecx = rd32(G(a2)); C.eax = rd32(G(rd32(G(C.ecx)))); C.edx = L;
    wr32(G(S - 4), L); wr32(G(E - 4), 0); wr32(G(S - 8), 0x00841E4Au);
    cx_call(&C, 0, C.eax, S - 8);
    const double c_lo = ldf(g + 0x00899040u), c_hi = ldf(g + 0x0089903Cu), two32 = ldf(g + 0x00904DF8u);
    C.eax = 0;
    if (rd32(G(L + 0x44)) != 0) {
        uint32_t ch;
        for (ch = 0; ch < 8; ch++) {
            wr32(G(E - 0x18), ch); C.eax = ch;
            C.edx = G(L + 0x50)[ch];
            if (ch >= rd32(G(L + 0x40)) || ch >= 16) continue;
            const uint32_t in = rd32(G(L + 4 * ch));
            wr32(G(S + 0x14), in);
            if (in == 0 || C.edx == 0) continue;
            for (uint32_t k = 0; k < 8; k++) {
                if (k >= rd32(G(a1 + 0x40)) || k >= 16) continue;
                const uint32_t out = rd32(G(a1 + 4 * k));
                C.edx = rd32(G(a1 + 0x48));
                if (out == 0) continue;
                const uint32_t pn = a2 + 4 + 4 * (k + 8 * ch), po = a2 + 0x124 + 4 * (k + 8 * ch);
                const float nf = ldf(G(pn)), of = ldf(G(po));
                stf(G(S + 0x1C), nf); stf(G(S + 0x18), of);
                const double nw = nf, od = of;
                C.ebx = a1; C.esi = k; C.edi = pn; C.ebp = po;
                uint32_t img = fnstsw(s, fcc(od, nw), top0, 3);
                C.eax = (C.eax & 0xFFFF0000u) | img;
                if (par_even(AH(img) & 0x44)) {                        /* old != new or unordered: ramp */
                    const uint32_t nl = rd32(G(L + 0x48));
                    C.eax = nl;
                    stf(G(S - 4), of);
                    const double d = RR(p24, nw - od);
                    double q = (double)(int32_t)nl;
                    if ((int32_t)nl < 0) q = RR(p24, q + two32);
                    const float st = (float)RR(p24, d / q);
                    stf(G(S + 0x18), st); stf(G(S - 8), st);
                    wr32(G(S - 0x0C), C.edx); wr32(G(S - 0x10), in); wr32(G(S - 0x14), out); wr32(G(S - 0x18), 0x00841F3Fu);
                    C.ecx = out; C.edx = in;
                    cx_call(&C, sub_841970, 0x841970, S - 0x18);
                    G(a1 + k + 0x50)[0] = 1;
                    wr32(G(po), rd32(G(pn)));
                } else {
                    img = fnstsw(s, fcc(c_lo, nw), top0, 1); C.eax = (C.eax & 0xFFFF0000u) | img;
                    int mixit = 1;
                    if (!par_even(AH(img) & 5)) {                       /* c_lo < new */
                        img = fnstsw(s, fcc(c_hi, nw), top0, 1); C.eax = (C.eax & 0xFFFF0000u) | img;
                        if ((AH(img) & 0x41) == 0) mixit = 0;           /* c_hi > new: silent */
                    }
                    if (mixit) {
                        img = fnstsw(s, fcc(1.0, nw), top0, 1); C.eax = (C.eax & 0xFFFF0000u) | img;
                        if (!par_even(AH(img) & 0x44)) {                /* new == 1 */
                            C.eax = in;
                            wr32(G(S - 4), C.edx); wr32(G(S - 8), in); wr32(G(S - 0x0C), out); wr32(G(S - 0x10), 0x00841F87u);
                            C.ecx = out;
                            cx_call(&C, sub_832da0, 0x832da0, S - 0x10);
                        } else {
                            stf(G(S - 4), nf);
                            wr32(G(S - 8), C.edx); wr32(G(S - 0x0C), in); wr32(G(S - 0x10), out); wr32(G(S - 0x14), 0x00841FA1u);
                            C.ecx = out; C.edx = in;
                            cx_call(&C, sub_8418b0, 0x8418b0, S - 0x14);
                        }
                        G(a1 + k + 0x50)[0] = 1;
                    }
                }
                C.eax = ch;
            }
        }
        wr32(G(E - 0x18), 0); wr32(G(E - 0x14), 0);
        /* outputs 8..15 from input channel g[S+10A4h + k] (the zeroed counters: channel 0) */
        for (uint32_t k = 0; k < 8; k++) {
            const uint32_t idx = G(E - 0x18)[k];
            C.eax = idx;
            C.edx = G(L + 0x50)[idx & 0xFF];
            C.ecx = k + 8;
            if (idx >= rd32(G(L + 0x40)) || idx >= 16) continue;
            const uint32_t in = rd32(G(L + 4 * idx));
            if (in == 0 || C.edx == 0) continue;
            const uint32_t pn = a2 + 0x104 + 4 * k, po = a2 + 0x224 + 4 * k;
            const float nf = ldf(G(pn)), of = ldf(G(po));
            stf(G(S + 0x1C), nf); stf(G(S + 0x20), of);
            const double nw = nf, od = of;
            uint32_t img = fnstsw(s, fcc(nw, c_hi), top0, 2); C.eax = (C.eax & 0xFFFF0000u) | img;
            if (!par_even(AH(img) & 5)) {                               /* new < c_hi */
                img = fnstsw(s, fcc(od, c_hi), top0, 3); C.eax = (C.eax & 0xFFFF0000u) | img;
                if (!par_even(AH(img) & 5)) continue;                   /* old < c_hi too: skip */
            }
            if (k + 8 >= rd32(G(a1 + 0x40)) || k + 8 >= 16) continue;
            const uint32_t out = rd32(G(a1 + 0x20 + 4 * k));
            C.edx = rd32(G(a1 + 0x48));
            C.ecx = out;
            if (out == 0) continue;
            C.ebx = a1; C.esi = k; C.edi = in; C.ebp = po;
            img = fnstsw(s, fcc(od, nw), top0, 2); C.eax = (C.eax & 0xFFFF0000u) | img;
            if (par_even(AH(img) & 0x44)) {                             /* ramp */
                const uint32_t nl = rd32(G(L + 0x48));
                C.eax = nl;
                stf(G(S - 4), of);
                const double d = RR(p24, nw - od);
                double q = (double)(int32_t)nl;
                if ((int32_t)nl < 0) q = RR(p24, q + two32);
                const float st = (float)RR(p24, d / q);
                stf(G(S + 0x1C), st); stf(G(S - 8), st);
                wr32(G(S - 0x0C), C.edx); wr32(G(S - 0x10), in); wr32(G(S - 0x14), out); wr32(G(S - 0x18), 0x0084211Fu);
                cx_call(&C, sub_841970, 0x841970, S - 0x18);
                G(a1 + k + 0x58)[0] = 1;
                wr32(G(po), rd32(G(pn)));
            } else {
                img = fnstsw(s, fcc(1.0, nw), top0, 1); C.eax = (C.eax & 0xFFFF0000u) | img;
                if (!par_even(AH(img) & 0x44)) {                        /* new == 1 */
                    wr32(G(S - 4), C.edx); wr32(G(S - 8), in); wr32(G(S - 0x0C), out); wr32(G(S - 0x10), 0x0084214Cu);
                    cx_call(&C, sub_832da0, 0x832da0, S - 0x10);
                } else {
                    stf(G(S - 4), nf);
                    wr32(G(S - 8), C.edx); wr32(G(S - 0x0C), in); wr32(G(S - 0x10), out); wr32(G(S - 0x14), 0x00842165u);
                    cx_call(&C, sub_8418b0, 0x8418b0, S - 0x14);
                }
                G(a1 + k + 0x58)[0] = 1;
            }
        }
        C.ecx = 0;
    }
    C.eax = 0;
    for (uint32_t i = 0; i < rd32(G(L + 0x40)); ) { wr32(G(L + 4 * i), 0); C.eax = ++i; }
    /* epilogue: fs:[0] restored, the cookie check (0x7A597F: it only compares) */
    wr32(G(fsb), rd32(G(E - 0x0C)));
    wr32(G(E - 0x10AC), 0x008420BEu);
    C.ecx = rd32(G(E - 0x10)) ^ (E - 0x10A8);
    cx_out(&C, ebx0, esi0, edi0, ebp0, E + 0x0C);
    sa2v_native_snd_calls[2]++;
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x0084BDA0: a CRI gain stage (thiscall: ECX = the unit U; args a1 = output channel set B, a2 = a float
 * gain; `ret 8`). Frame as seh_enter (handler 0x86D9F6, __chkstk 10B0h). cur = U[104h], prev = U[108h].
 * cur == prev: g = (float)(a2 * cur); g == 1: U's input hook ([[U+8]]'s first virtual, thiscall (B)) fills B
 * directly; g == 0: the hook fills B, then B's flags (B+50h, B->[44h] bytes) cleared (memset 0x7ACDE0); else a
 * local set L = 0x84BA80(B) (thiscall L, ret 4), the hook fills L, B->[44h] = L's channel count and for each such
 * channel ch: if L's flag is 1 and both buffers exist, out[i] = (float)(in[i] * g) for i < B.n, B's flag = 1, else
 * 0. cur != prev (also unordered): the same with L, the gain ramping per sample:
 * out[i] = (float)(in[i] * (float)(((float)i * step + prev) * a2)), step = (float)((cur - prev) / L.n), every step
 * rounded per the CW (the guest's FILD/FMUL/FADD/FMUL/FSTP/FMUL/FSTP); then U[108h] = cur. L's pointers cleared,
 * fs:[0] restored, the cookie check.
 * Out: EAX as the guest leaves it (the clearing loop's end, the hook's / memset's EAX, or the FNSTSW image when g
 * == 1 without a hook), ECX = the cookie (EAX/ECX/EDX of the callees on the hook paths: ECX is reset to the
 * cookie only by the guest's epilogue - it is: the epilogue always runs), EDX as the guest leaves it,
 * EBX/ESI/EDI/EBP restored, ESP = E + 0Ch, TOP unchanged, C-bits of the last compare. (A negative B.n, which the
 * guest would loop on for 4 G elements, is not modelled.) */
static inline void gain_const(u8 *g, uint32_t dst, uint32_t src, uint32_t n, double gn, int p24) {
    if (p24) { for (uint32_t i = 0; i < n; i++) stf(G(dst + 4 * i), (float)r24((double)ldf(G(src + 4 * i)) * gn)); }
    else     { for (uint32_t i = 0; i < n; i++) stf(G(dst + 4 * i), (float)((double)ldf(G(src + 4 * i)) * gn)); }
}
static inline void gain_ramp(u8 *g, uint32_t dst, uint32_t src, uint32_t n, double step, double prev, double a2, double two32, int p24) {
    for (uint32_t i = 0; i < n; i++) {
        double j = (double)(int32_t)i;
        if ((int32_t)i < 0) j = RR(p24, j + two32);
        const float gf = (float)RR(p24, RR(p24, RR(p24, j * step) + prev) * a2);
        stf(G(dst + 4 * i), (float)RR(p24, (double)gf * (double)ldf(G(src + 4 * i))));
    }
}
/* snd_fast (sa2v_native_misc.c, which defines sa2v_snd_fast and explains the method): the gain loops in float. A
 * product of two floats rounded once to float is the translated code's r24 of the exact double product, and the ramp's
 * i * step, + prev, * a2 and * in are float operations on float values, unless a float result overflows or underflows
 * inexactly: the sticky flags are checked after each channel's loop, which is then redone with the exact code (the
 * fast loop is used only when the output and input buffers do not overlap, so the inputs are unchanged). */
extern int sa2v_snd_fast;
extern uint32_t sa2v_snd_fast_stat[8];   /* [6] gain loops done fast, [7] redone */
#if defined(__arm__)
#define SG_FMASK 0x0Cu
static inline uint32_t sg_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void sg_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#define SG_COUNT(c) ((void)0)
#else
#include <xmmintrin.h>
#define SG_FMASK 0x18u
static inline uint32_t sg_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void sg_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#define SG_COUNT(c) ((c)++)
#endif
#ifndef SF_MUTANT_NOFALLBACK
#define SF_MUTANT_NOFALLBACK 0
#endif
static inline int sg_ok(uint32_t dst, uint32_t src, uint32_t n) {
    const uint64_t b = 4ull * n;
    return n < 0x1000000u && (uint64_t)dst + b <= 0x100000000ull && (uint64_t)src + b <= 0x100000000ull &&
           ((uint64_t)dst + b <= src || (uint64_t)src + b <= dst);
}
static __attribute__((noinline)) void gain_const_f(u8 *g, uint32_t dst, uint32_t src, uint32_t n, float gf) {
    if (!sg_ok(dst, src, n)) { gain_const(g, dst, src, n, gf, 1); return; }
    const uint32_t c0 = sg_csr(); sg_setcsr(c0 & ~SG_FMASK);
    u8 *d = G(dst); const u8 *sp = G(src);
    for (uint32_t i = 0; i < n; i++) stf(d + 4 * i, ldf(sp + 4 * i) * gf);
    const uint32_t c1 = sg_csr(); sg_setcsr(c1 | (c0 & SG_FMASK));
    if (!(c1 & SG_FMASK) || SF_MUTANT_NOFALLBACK) { SG_COUNT(sa2v_snd_fast_stat[6]); return; }
    SG_COUNT(sa2v_snd_fast_stat[7]);
    gain_const(g, dst, src, n, gf, 1);
}
static __attribute__((noinline)) void gain_ramp_f(u8 *g, uint32_t dst, uint32_t src, uint32_t n, float step, float prev, float a2, double two32) {
    if (!sg_ok(dst, src, n)) { gain_ramp(g, dst, src, n, step, prev, a2, two32, 1); return; }
    const uint32_t c0 = sg_csr(); sg_setcsr(c0 & ~SG_FMASK);
    __asm__ volatile("" : "+m"(step), "+m"(prev), "+m"(a2));   /* the products below stay after the flag clear */
    u8 *d = G(dst); const u8 *sp = G(src);
    for (uint32_t i = 0; i < n; i++) stf(d + 4 * i, ((float)(int32_t)i * step + prev) * a2 * ldf(sp + 4 * i));
    const uint32_t c1 = sg_csr(); sg_setcsr(c1 | (c0 & SG_FMASK));
    if (!(c1 & SG_FMASK) || SF_MUTANT_NOFALLBACK) { SG_COUNT(sa2v_snd_fast_stat[6]); return; }
    SG_COUNT(sa2v_snd_fast_stat[7]);
    gain_ramp(g, dst, src, n, step, prev, a2, two32, 1);
}
void *sub_84bda0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x84bda0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    struct cx C = { s, g, memory, 0x84bda0u, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                    rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    const uint32_t ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = C.ebp;
    const uint32_t E = rd32(s + N_ESP), fsb = rd32(s + N_DSB - 16), cookie = rd32(g + 0x00917300u);
    const int p24 = pc24(s);
    const unsigned top0 = top_of(s);
    const uint32_t S = seh_enter(&C, E, 0x0086D9F6u, 0x10B0, 0x0084BDB8u, fsb, cookie), L = S + 0x40;
    const uint32_t U = C.ecx, B = rd32(G(E + 4));
    const double two32 = ldf(g + 0x00904DF8u);
    C.eax = E - 0x0C; C.esi = B; C.edi = U;
    wr32(G(S + 0x3C), U); wr32(G(S + 0x30), B);
    const double cur = ldf(G(U + 0x104)), prev = ldf(G(U + 0x108));
    uint32_t img = fnstsw(s, fcc(prev, cur), top0, 0); C.eax = (C.eax & 0xFFFF0000u) | img;
    int ramp = par_even(AH(img) & 0x44);
    if (!ramp) {
        const float gf = (float)RR(p24, (double)ldf(G(E + 8)) * cur);
        stf(G(S + 0x18), gf);
        const double gd = gf;
        img = fnstsw(s, fcc(gd, 1.0), top0, 2); C.eax = (C.eax & 0xFFFF0000u) | img;
        if (!par_even(AH(img) & 0x44)) {                                 /* g == 1: pass through */
            C.edi = rd32(G(U + 8)); C.ecx = rd32(G(C.edi));
            if (C.ecx) {
                C.eax = rd32(G(C.ecx)); C.edx = rd32(G(C.eax));
                wr32(G(S - 4), B); wr32(G(S - 8), 0x0084BE41u);
                cx_call(&C, 0, C.edx, S - 8);
            }
            goto out;
        }
        img = fnstsw(s, fcc(0.0, gd), top0, 0); C.eax = (C.eax & 0xFFFF0000u) | img;
        if (!par_even(AH(img) & 0x44)) {                                 /* g == 0 */
            C.edi = rd32(G(U + 8)); C.ecx = rd32(G(C.edi));
            if (C.ecx) {
                C.eax = rd32(G(C.ecx)); C.edx = rd32(G(C.eax));
                wr32(G(S - 4), B); wr32(G(S - 8), 0x0084BE61u);
                cx_call(&C, 0, C.edx, S - 8);
            }
            C.eax = rd32(G(B + 0x44));
            if (C.eax != 0) {
                C.ecx = B + 0x50;
                wr32(G(S - 4), C.eax); wr32(G(S - 8), 0); wr32(G(S - 0x0C), C.ecx); wr32(G(S - 0x10), 0x0084BE78u);
                cx_call(&C, sub_7acde0, 0x7acde0, S - 0x10);
            }
            goto out;
        }
    }
    /* L = 0x84BA80(B), the hook into L */
    C.ecx = L;
    wr32(G(S - 4), B); wr32(G(S - 8), ramp ? 0x0084C00Fu : 0x0084BE8Au);
    cx_call(&C, sub_84ba80, 0x84ba80, S - 8);
    {
        const uint32_t h = rd32(G(U + 8));
        if (ramp) C.eax = h; else C.edi = h;
        C.ecx = rd32(G(h));
        wr32(G(E - 4), ramp ? 1 : 0);
        if (C.ecx) {
            const uint32_t fn = rd32(G(rd32(G(C.ecx))));
            if (ramp) { C.edx = fn; C.eax = L; } else { C.eax = fn; C.edx = L; }
            wr32(G(S - 4), L); wr32(G(S - 8), ramp ? 0x0084C02Eu : 0x0084BEA9u);
            cx_call(&C, 0, fn, S - 8);
        }
    }
    if (!ramp) {
        const uint32_t nch = rd32(G(L + 0x44));
        C.eax = nch; C.edi = 0;
        wr32(G(S + 0x24), nch); wr32(G(B + 0x44), nch); wr32(G(S + 0x2C), 0);
        if (nch != 0) {
            const double gd = ldf(G(S + 0x18));
            C.ecx = L - B;
            uint32_t fl = B + 0x50;
            for (uint32_t ch = 0; ch < nch; ch++, fl++) {
                const uint32_t in = (ch < rd32(G(L + 0x40)) && ch < 16) ? rd32(G(L + 4 * ch)) : 0;
                C.edx = in; wr32(G(S + 0x18), in);
                uint32_t n = 0, out = 0;
                if (ch < rd32(G(B + 0x40)) && ch < 16) { n = rd32(G(B + 0x48)); out = rd32(G(B + 4 * ch)); }
                if (G(L + 0x50)[ch] == 1 && in != 0 && out != 0) {
                    if (sa2v_snd_fast && p24) gain_const_f(g, out, in, n, (float)gd); else gain_const(g, out, in, n, gd, p24);
                    *G(fl) = 1;
                } else *G(fl) = 0;
                C.eax = fl + 1;
            }
            wr32(G(S + 0x2C), nch); C.edi = nch;
        }
    } else {
        stf(G(S + 0x24), ldf(G(U + 0x108)));
        const double d = RR(p24, (double)ldf(G(U + 0x104)) - (double)ldf(G(U + 0x108)));
        const uint32_t nl = rd32(G(L + 0x48));
        C.eax = nl;
        double q = (double)(int32_t)nl;
        if ((int32_t)nl < 0) q = RR(p24, q + two32);
        const float stp = (float)RR(p24, d / q);
        const uint32_t nch = rd32(G(L + 0x44));
        C.eax = nch; C.edx = 0;
        wr32(G(S + 0x34), nch); wr32(G(B + 0x44), nch); wr32(G(S + 0x20), 0);
        stf(G(S + 0x1C), stp);
        if (nch != 0) {
            const double a2 = ldf(G(E + 8)), pv = ldf(G(S + 0x24)), sd = stp;
            C.ecx = L - B;
            uint32_t fl = B + 0x50;
            for (uint32_t ch = 0; ch < nch; ch++, fl++) {
                const uint32_t in = (ch < rd32(G(L + 0x40)) && ch < 16) ? rd32(G(L + 4 * ch)) : 0;
                wr32(G(S + 0x24), in);
                uint32_t n = 0, out = 0;
                if (ch < rd32(G(B + 0x40)) && ch < 16) { n = rd32(G(B + 0x48)); out = rd32(G(B + 4 * ch)); }
                if (G(L + 0x50)[ch] == 1 && in != 0 && out != 0) {
                    if (sa2v_snd_fast && p24) gain_ramp_f(g, out, in, n, (float)sd, (float)pv, (float)a2, two32); else gain_ramp(g, out, in, n, sd, pv, a2, two32, p24);
                    *G(fl) = 1;
                } else *G(fl) = 0;
                C.edx = ch + 1; C.eax = fl + 1;
            }
        }
        C.edi = U;
        wr32(G(U + 0x108), rd32(G(U + 0x104)));
    }
    C.ecx = 0; C.eax = 0;
    for (uint32_t i = 0; i < rd32(G(L + 0x40)); ) { wr32(G(L + 4 * i), 0); C.eax = ++i; }
out:
    wr32(G(fsb), rd32(G(E - 0x0C)));
    wr32(G(E - 0x10C0), 0x0084C2A3u);
    C.ecx = rd32(G(E - 0x10)) ^ (E - 0x10BC);
    cx_out(&C, ebx0, esi0, edi0, ebp0, E + 0x0C);
    sa2v_native_snd_calls[3]++;
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * x86c-generated natives (below the marker): the wrapper macros as sa2v_native_logic4.c (x87 CW / FISTP) and
 * sa2v_native_snd2.c (indirect calls), plus FISTP m64. Regenerate: work/fps-helpers-20261028/sound/x86c (helper notes). */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#if defined(__arm__)
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
#else
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#endif
#define N_FSB (N_DSB - 16)
typedef void *gfn(void *, uint32_t, void *);
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
/* a float store from the x87 (as sa2v_native_logic4.c): a stored NaN is quiet */
static inline void stfq(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
#define R(x) (p24 ? r24(x) : (x))
int sa2_x87_fesetround(int x86);
static inline __attribute__((always_inline)) double rint_rc(double v, unsigned rc) {
    if (!(__builtin_fabs(v) < 4503599627370496.0)) return v;
    const double t = __builtin_trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = __builtin_fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? __builtin_copysign(0.0, v) : r;
}
static inline __attribute__((always_inline)) uint32_t fist32(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -2147483648.0 && r < 2147483648.0) ? (uint32_t)(int32_t)r : 0x80000000u;
}
/* FISTP m64: the integer indefinite 8000000000000000h out of range (and for NaN) */
static inline __attribute__((always_inline)) uint64_t fist64(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0) ? (uint64_t)(int64_t)r : 0x8000000000000000ull;
}
#define X86C_FNSTCW() (cw_)
#define X86C_FLDCW(v) do { \
        cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } \
        if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); \
    } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
#define X86C_FIST32(v) fist32((v), cw_)
/* FCOM/FUCOM + FNSTSW as the translated code does them (as sa2v_native_math.c): C0/C2/C3 into the state's x87 flags
 * (FPUStatusFlags, 32 bytes before the CW), the image from them, C1 and the exception flags as the state holds them */
#define N_SWF (N_CW - 32)
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })
#define X86C_FIST64(v) fist64((v), cw_)
#ifndef COVX
#define COVX(a)
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; uint32_t rc_host = cw_ & 0xC00u; (void)pc0_; (void)rc_host;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
#define CALL(fn, va, ret, d0, d1) do { \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        __remill_function_call(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
gfn sub_852164, sub_849910, sub_8494d0;
uint32_t sa2v_native_snd_rate_calls;
#define stf stfq
/* ==== generated by work/fps-helpers-20261028/sound/x86c (x86c_snd.py + emit.py + basefold.py; do not edit below) ==== */

/* guest 0x0084ABB0: the CRI per-voice rate stage (thiscall: ECX = the unit R, arg B = the output channel set; `ret 4`),
 * 18 calls per block on the sound thread. Rate R[1Ch] == 1: R's input hook ([[R+8]]'s first virtual, thiscall (B))
 * fills B directly. Rate at or below the minimum [899BF0h] or above the maximum [899BBCh]: the CRI error report
 * 0x852164(0, message, 80h) and the rate clamped. Else B's flags cleared (memset 0x7ACDE0, B->[40h] bytes), the
 * input need v = 0x849910(R, n) (ST0 out), then chunk by chunk (at most 80h output samples, 81h chunks) the input /
 * output counts from v, the phase R[20h] and the rate (FLDCW truncation for the two FISTP qword) and the resampler
 * 0x8494D0(B, srate * rate, input, output, done). Generated by x86c (work/fps-helpers-20261028/sound/x86c, a copy
 * with FISTP m64 added) from the game's code: every guest memory access, register, x87 value, FNSTSW image and the
 * CW as the translated code; the CW's RC is set on the host lazily (X86C_RCSYNC). Proven bit-identical at CW 0x27F and
 * 0x7F by tools/x87sem/difftest/snd_native_diff.sh. */
static inline __attribute__((always_inline)) void body_84abb0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_84abb0: COVX(0x84abb0);
        /* 84abb0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 84abb1 mov ebp, esp */
        ebp = esp;
        /* 84abb3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 84abb6 fld1  */
        /* 84abb8 sub esp, 0x24 */
        const uint32_t t2 = (uint32_t)(esp - 0x24u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 84abbb push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 84abbc push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 84abbd push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 84abbe mov edi, ecx */
        edi = ecx;
        /* 84abc0 fcomp dword ptr [edi + 0x1c] */
        const unsigned t7 = cmpcc(1.0, (double)ldf((gp(g, edi) + 0x1c)));
        /* 84abc3 fnstsw ax */
        ax_sw = X86C_FNSTSW(t7, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84abc5 test ah, 0x44 */
        /* 84abc8 jp 0x84abea */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_84abea;
        }
        goto L_84abca;
        L_84abea: COVX(0x84abea);
        /* 84abea fld dword ptr [0x899bf0] */
        const double t8 = (double)ldf(g + (uint32_t)(0x899bf0u));
        /* 84abf0 fcomp dword ptr [edi + 0x1c] */
        const unsigned t9 = cmpcc(t8, (double)ldf((gp(g, edi) + 0x1c)));
        /* 84abf3 fnstsw ax */
        ax_sw = X86C_FNSTSW(t9, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84abf5 test ah, 0x1 */
        /* 84abf8 jne 0x84ac20 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_84ac20;
        }
        goto L_84abfa;
        L_84abca: COVX(0x84abca);
        /* 84abca mov edi, dword ptr [edi + 0x8] */
        edi = rd32((gp(g, edi) + 0x8));
        /* 84abcd mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 84abcf test ecx, ecx */
        const uint32_t t10 = (ecx & ecx);
        /* 84abd1 je 0x84ae6f */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_84ae6f;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_84abd7;
        L_84ac20: COVX(0x84ac20);
        /* 84ac20 fld dword ptr [0x899bbc] */
        const double t11 = (double)ldf(g + (uint32_t)(0x899bbcu));
        /* 84ac26 fcomp dword ptr [edi + 0x1c] */
        const unsigned t12 = cmpcc(t11, (double)ldf((gp(g, edi) + 0x1c)));
        /* 84ac29 fnstsw ax */
        ax_sw = X86C_FNSTSW(t12, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84ac2b test ah, 0x5 */
        /* 84ac2e jp 0x84ac56 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_84ac56;
        }
        goto L_84ac30;
        L_84abfa: COVX(0x84abfa);
        /* 84abfa push 0x80 */
        const uint32_t t13 = 0x80u;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 84abff push 0x899d20 */
        const uint32_t t14 = 0x899d20u;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 84ac04 push 0x0 */
        const uint32_t t15 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 84ac06 call 0x852164 */
        X86C_RCSYNC();
        CALL(sub_852164, 0x852164u, 0x84ac0bu, 0, 0);
        /* 84ac0b fld dword ptr [0x899bf0] */
        const double t16 = (double)ldf(g + (uint32_t)(0x899bf0u));
        /* 84ac11 fstp dword ptr [edi + 0x1c] */
        stf((gp(g, edi) + 0x1c), (float)t16);
        /* 84ac14 add esp, 0xc */
        const uint32_t t17 = (uint32_t)(esp + 0xcu);
        esp = t17;
        /* 84ac17 pop edi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        edi = t18;
        /* 84ac18 pop esi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        esi = t19;
        /* 84ac19 pop ebx */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebx = t20;
        /* 84ac1a mov esp, ebp */
        esp = ebp;
        /* 84ac1c pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 84ac1d ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_84ae6f: COVX(0x84ae6f);
        /* 84ae6f pop edi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        edi = t22;
        /* 84ae70 pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 84ae71 pop ebx */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebx = t24;
        /* 84ae72 mov esp, ebp */
        esp = ebp;
        /* 84ae74 pop ebp */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebp = t25;
        /* 84ae75 ret 0x4 */
        X86C_RCSYNC();
        esp += 4 + 0x4;
        goto out;
        L_84abd7: COVX(0x84abd7);
        /* 84abd7 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 84abd9 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 84abdc mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 84abde push edx */
        const uint32_t t26 = edx;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 84abdf call eax */
        X86C_RCSYNC();
        const uint32_t t27 = eax;
        CALLI(t27, 0x84abe1u, 0, 0);
        /* 84abe1 pop edi */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        edi = t28;
        /* 84abe2 pop esi */
        const uint32_t t29 = rd32(gp(g, esp));
        esp += 4;
        esi = t29;
        /* 84abe3 pop ebx */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        ebx = t30;
        /* 84abe4 mov esp, ebp */
        esp = ebp;
        /* 84abe6 pop ebp */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        ebp = t31;
        /* 84abe7 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_84ac56: COVX(0x84ac56);
        /* 84ac56 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 84ac59 fld dword ptr [ecx + 0x4c] */
        const double t32 = (double)ldf((gp(g, ecx) + 0x4c));
        /* 84ac5c mov eax, dword ptr [ecx + 0x40] */
        eax = rd32((gp(g, ecx) + 0x40));
        /* 84ac5f test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 84ac61 fmul dword ptr [edi + 0x1c] */
        X86C_RCSYNC();
        const double t34 = R(t32 * (double)ldf((gp(g, edi) + 0x1c)));
        /* 84ac64 mov esi, dword ptr [ecx + 0x48] */
        esi = rd32((gp(g, ecx) + 0x48));
        /* 84ac67 mov dword ptr [esp + 0x18], esi */
        wr32((gp(g, esp) + 0x18), esi);
        /* 84ac6b fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t34);
        /* 84ac6f fld dword ptr [edi + 0x1c] */
        const double t35 = (double)ldf((gp(g, edi) + 0x1c));
        /* 84ac72 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t35);
        /* 84ac76 jbe 0x84ac87 */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_84ac87;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_84ac78;
        L_84ac30: COVX(0x84ac30);
        /* 84ac30 push 0x80 */
        const uint32_t t36 = 0x80u;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 84ac35 push 0x899cf4 */
        const uint32_t t37 = 0x899cf4u;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 84ac3a push 0x0 */
        const uint32_t t38 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 84ac3c call 0x852164 */
        X86C_RCSYNC();
        CALL(sub_852164, 0x852164u, 0x84ac41u, 0, 0);
        /* 84ac41 fld dword ptr [0x899bbc] */
        const double t39 = (double)ldf(g + (uint32_t)(0x899bbcu));
        /* 84ac47 fstp dword ptr [edi + 0x1c] */
        stf((gp(g, edi) + 0x1c), (float)t39);
        /* 84ac4a add esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp + 0xcu);
        esp = t40;
        /* 84ac4d pop edi */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        edi = t41;
        /* 84ac4e pop esi */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        esi = t42;
        /* 84ac4f pop ebx */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        ebx = t43;
        /* 84ac50 mov esp, ebp */
        esp = ebp;
        /* 84ac52 pop ebp */
        const uint32_t t44 = rd32(gp(g, esp));
        esp += 4;
        ebp = t44;
        /* 84ac53 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_84ac87: COVX(0x84ac87);
        /* 84ac87 push esi */
        const uint32_t t45 = esi;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 84ac88 mov ecx, edi */
        ecx = edi;
        /* 84ac8a call 0x849910 */
        X86C_RCSYNC();
        CALL(sub_849910, 0x849910u, 0x84ac8fu, 0, 1);
        /* 84ac8f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 84ac93 xor ebx, ebx */
        ebx = 0u;
        /* 84ac95 xor eax, eax */
        eax = 0u;
        /* 84ac97 test esi, esi */
        const uint32_t t46 = (esi & esi);
        /* 84ac99 jbe 0x84ae6f */
        if (t46 == 0) {
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_84ae6f;
        }
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_84ac9f;
        L_84ac78: COVX(0x84ac78);
        /* 84ac78 push eax */
        const uint32_t t47 = eax;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 84ac79 add ecx, 0x50 */
        const uint32_t t48 = (uint32_t)(ecx + 0x50u);
        ecx = t48;
        /* 84ac7c push 0x0 */
        const uint32_t t49 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 84ac7e push ecx */
        const uint32_t t50 = ecx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 84ac7f call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x84ac84u, 0, 0);
        /* 84ac84 add esp, 0xc */
        const uint32_t t51 = (uint32_t)(esp + 0xcu);
        esp = t51;
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_84ac87;
        L_84ac9f: COVX(0x84ac9f);
        /* 84ac9f fldz  */
        /* 84aca1 fld1  */
        /* 84aca3 fld dword ptr [esp + 0x14] */
        const double t52 = (double)ldf((gp(g, esp) + 0x14));
        /* 84aca7 jmp 0x84acb1 */
        { const double n0_ = t52; const double n1_ = 1.0; const double n2_ = 0.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84acb1;
        L_84acb1: COVX(0x84acb1);
        /* 84acb1 cmp eax, 0x80 */
        const uint32_t t53 = eax;
        const uint32_t t54 = 0x80u;
        /* 84acb6 ja 0x84ae88 */
        if (t53 > t54) {
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_84ae88;
        }
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_84acbc;
        L_84ae88: COVX(0x84ae88);
        /* 84ae88 fstp st(0) */
        /* 84ae8a pop edi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        edi = t55;
        /* 84ae8b fstp st(1) */
        /* 84ae8d pop esi */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        esi = t56;
        /* 84ae8e fstp st(0) */
        /* 84ae90 pop ebx */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        ebx = t57;
        /* 84ae91 mov esp, ebp */
        esp = ebp;
        /* 84ae93 pop ebp */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        ebp = t58;
        /* 84ae94 ret 0x4 */
        X86C_RCSYNC();
        esp += 4 + 0x4;
        goto out;
        L_84acbc: COVX(0x84acbc);
        /* 84acbc fld dword ptr [0x899bbc] */
        const double t59 = (double)ldf(g + (uint32_t)(0x899bbcu));
        /* 84acc2 add eax, 0x1 */
        const uint32_t t60 = (uint32_t)(eax + 0x1u);
        eax = t60;
        /* 84acc5 fcom st(1) */
        const unsigned t61 = cmpcc(t59, x[0]);
        /* 84acc7 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 84accb fnstsw ax */
        ax_sw = X86C_FNSTSW(t61, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84accd test ah, 0x5 */
        /* 84acd0 jp 0x84acd8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t59; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_84acd8;
        }
        { const double n0_ = t59; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_84acd2;
        L_84acd8: COVX(0x84acd8);
        /* 84acd8 fstp st(0) */
        /* 84acda fst dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)x[1]);
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84acde;
        L_84acd2: COVX(0x84acd2);
        /* 84acd2 fstp dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 84acd6 jmp 0x84acde */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84acde;
        L_84acde: COVX(0x84acde);
        /* 84acde fld1  */
        /* 84ace0 fcom st(1) */
        const unsigned t62 = cmpcc(1.0, x[0]);
        /* 84ace2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84ace4 fstp st(1) */
        /* 84ace6 test ah, 0x5 */
        /* 84ace9 jp 0x84ae78 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_84ae78;
        }
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_84acef;
        L_84ae78: COVX(0x84ae78);
        /* 84ae78 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 84ae7c fstp st(2) */
        /* 84ae7e fstp st(0) */
        /* 84ae80 xor esi, esi */
        esi = 0u;
        /* 84ae82 fstp st(0) */
        /* 84ae84 sub ecx, ebx */
        const uint32_t t63 = (uint32_t)(ecx - ebx);
        const uint32_t t64 = ecx;
        ecx = t63;
        /* 84ae86 jmp 0x84ae14 */
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_84ae14;
        L_84acef: COVX(0x84acef);
        /* 84acef mov dl, byte ptr [edi + 0x64] */
        edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(edi + 0x64u)]) & 0xFFu) << 0);
        /* 84acf2 fld dword ptr [esp + 0x10] */
        const double t65 = (double)ldf((gp(g, esp) + 0x10));
        /* 84acf6 cmp dl, 0x1 */
        const uint32_t t66 = ((edx >> 0) & 0xFFu);
        const uint32_t t67 = 0x1u;
        /* 84acf9 fst dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)t65);
        /* 84acfd jne 0x84ad14 */
        if ((uint8_t)t66 != (uint8_t)t67) {
        { const double n0_ = t65; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint8_t)t66 == (uint8_t)t67; fl_s = ((int8_t)(uint8_t)(t66 - t67) < 0);
        goto L_84ad14;
        }
        { const double n0_ = t65; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint8_t)t66 == (uint8_t)t67; fl_s = ((int8_t)(uint8_t)(t66 - t67) < 0);
        goto L_84acff;
        L_84ae14: COVX(0x84ae14);
        /* 84ae14 fld dword ptr [esp + 0x2c] */
        const double t68 = (double)ldf((gp(g, esp) + 0x2c));
        /* 84ae18 push ebx */
        const uint32_t t69 = ebx;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 84ae19 push ecx */
        const uint32_t t70 = ecx;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 84ae1a push esi */
        const uint32_t t71 = esi;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 84ae1b push ecx */
        const uint32_t t72 = ecx;
        esp -= 4; wr32(gp(g, esp), t72);
        /* 84ae1c mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 84ae1f fstp dword ptr [esp] */
        X86C_RCSYNC();
        stf(gp(g, esp), (float)t68);
        /* 84ae22 push ecx */
        const uint32_t t73 = ecx;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 84ae23 mov ecx, edi */
        ecx = edi;
        /* 84ae25 call 0x8494d0 */
        CALL(sub_8494d0, 0x8494d0u, 0x84ae2au, 0, 0);
        /* 84ae2a fld dword ptr [esp + 0x14] */
        const double t74 = (double)ldf((gp(g, esp) + 0x14));
        /* 84ae2e add ebx, eax */
        const uint32_t t75 = (uint32_t)(ebx + eax);
        ebx = t75;
        /* 84ae30 test esi, esi */
        const uint32_t t76 = (esi & esi);
        /* 84ae32 mov dword ptr [esp + 0x20], esi */
        wr32((gp(g, esp) + 0x20), esi);
        /* 84ae36 fild dword ptr [esp + 0x20] */
        const double t77 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 84ae3a jge 0x84ae42 */
        if (!((int32_t)t76 < 0)) {
        { const double n0_ = t77; const double n1_ = t74; x[0] = n0_; x[1] = n1_; }
        fl_z = t76 == 0; fl_s = ((int32_t)t76 < 0);
        goto L_84ae42;
        }
        { const double n0_ = t77; const double n1_ = t74; x[0] = n0_; x[1] = n1_; }
        fl_z = t76 == 0; fl_s = ((int32_t)t76 < 0);
        goto L_84ae3c;
        L_84ad14: COVX(0x84ad14);
        /* 84ad14 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84ad16;
        L_84acff: COVX(0x84acff);
        /* 84acff fucom st(3) */
        const unsigned t78 = cmpcc(x[0], x[3]);
        /* 84ad01 fnstsw ax */
        ax_sw = X86C_FNSTSW(t78, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84ad03 fstp st(3) */
        /* 84ad05 test ah, 0x44 */
        /* 84ad08 jnp 0x84ad16 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84ad16;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_84ad0a;
        L_84ae42: COVX(0x84ae42);
        /* 84ae42 fsubp st(1), st */
        X86C_RCSYNC();
        const double t79 = R(x[1] - x[0]);
        /* 84ae44 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t79);
        /* 84ae48 fldz  */
        /* 84ae4a fld dword ptr [esp + 0x14] */
        const double t80 = (double)ldf((gp(g, esp) + 0x14));
        /* 84ae4e fcom st(1) */
        const unsigned t81 = cmpcc(t80, 0.0);
        /* 84ae50 fnstsw ax */
        ax_sw = X86C_FNSTSW(t81, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84ae52 test ah, 0x5 */
        /* 84ae55 jp 0x84ae61 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t80; const double n1_ = 0.0; x[0] = n0_; x[1] = n1_; }
        goto L_84ae61;
        }
        { const double n0_ = t80; const double n1_ = 0.0; x[0] = n0_; x[1] = n1_; }
        goto L_84ae57;
        L_84ae3c: COVX(0x84ae3c);
        /* 84ae3c fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t82 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t82; x[0] = n0_; }
        goto L_84ae42;
        L_84ad16: COVX(0x84ad16);
        /* 84ad16 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_84ad18;
        L_84ad0a: COVX(0x84ad0a);
        /* 84ad0a fxch st(2) */
        /* 84ad0c fsub st, st(1) */
        X86C_RCSYNC();
        const double t83 = R(x[2] - x[1]);
        /* 84ad0e fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t83);
        /* 84ad12 jmp 0x84ad18 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_84ad18;
        L_84ae61: COVX(0x84ae61);
        /* 84ae61 cmp ebx, dword ptr [esp + 0x18] */
        const uint32_t t84 = ebx;
        const uint32_t t85 = rd32((gp(g, esp) + 0x18));
        /* 84ae65 jb 0x84aca9 */
        if (t84 < t85) {
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_84aca9;
        }
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_84ae6b;
        L_84ae57: COVX(0x84ae57);
        /* 84ae57 fstp st(0) */
        /* 84ae59 fst dword ptr [esp + 0x14] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 84ae5d fld dword ptr [esp + 0x14] */
        const double t86 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t86; x[0] = n0_; }
        goto L_84ae61;
        L_84ad18: COVX(0x84ad18);
        /* 84ad18 fld dword ptr [esp + 0x10] */
        const double t87 = (double)ldf((gp(g, esp) + 0x10));
        /* 84ad1c fsub dword ptr [edi + 0x20] */
        X86C_RCSYNC();
        const double t88 = R(t87 - (double)ldf((gp(g, edi) + 0x20)));
        /* 84ad1f fdiv dword ptr [edi + 0x1c] */
        const double t89 = R(t88 / (double)ldf((gp(g, edi) + 0x1c)));
        /* 84ad22 fadd st, st(1) */
        const double t90 = R(t89 + x[0]);
        /* 84ad24 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t90);
        /* 84ad28 fld dword ptr [esp + 0x10] */
        const double t91 = (double)ldf((gp(g, esp) + 0x10));
        /* 84ad2c fnstcw word ptr [esp + 0x10] */
        wr16((gp(g, esp) + 0x10), X86C_FNSTCW());
        /* 84ad30 movzx eax, word ptr [esp + 0x10] */
        eax = rd16z((gp(g, esp) + 0x10));
        /* 84ad35 fld st(0) */
        /* 84ad37 or eax, 0xc00 */
        const uint32_t t92 = (uint32_t)(eax | 0xc00u);
        eax = t92;
        /* 84ad3c mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 84ad40 fldcw word ptr [esp + 0x20] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x20)));
        /* 84ad44 fistp qword ptr [esp + 0x20] */
        { const uint64_t q_ = X86C_FIST64(t91); wr32((gp(g, esp) + 0x20), (uint32_t)q_); wr32((gp(g, esp) + 0x20) + 4u, (uint32_t)(q_ >> 32)); }
        /* 84ad48 mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 84ad4c mov eax, ecx */
        eax = ecx;
        /* 84ad4e test eax, eax */
        const uint32_t t93 = (eax & eax);
        /* 84ad50 fldcw word ptr [esp + 0x10] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x10)));
        /* 84ad54 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 84ad58 fild dword ptr [esp + 0x20] */
        const double t94 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 84ad5c jge 0x84ad64 */
        if (!((int32_t)t93 < 0)) {
        { const double n0_ = t94; const double n1_ = t91; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_84ad64;
        }
        { const double n0_ = t94; const double n1_ = t91; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_84ad5e;
        L_84aca9: COVX(0x84aca9);
        /* 84aca9 fld1  */
        /* 84acab mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 84acaf fxch st(1) */
        { const double n1_ = 1.0; const double n2_ = x[1]; x[1] = n1_; x[2] = n2_; }
        goto L_84acb1;
        L_84ae6b: COVX(0x84ae6b);
        /* 84ae6b fstp st(0) */
        /* 84ae6d fstp st(0) */
        goto L_84ae6f;
        L_84ad64: COVX(0x84ad64);
        /* 84ad64 fsubp st(1), st */
        X86C_RCSYNC();
        const double t95 = R(x[1] - x[0]);
        /* 84ad66 fsubr st, st(1) */
        const double t96 = R(x[2] - t95);
        /* 84ad68 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t96);
        /* 84ad6c fld dword ptr [esp + 0x20] */
        const double t97 = (double)ldf((gp(g, esp) + 0x20));
        /* 84ad70 fmul dword ptr [esp + 0x28] */
        const double t98 = R(t97 * (double)ldf((gp(g, esp) + 0x28)));
        /* 84ad74 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t98);
        /* 84ad78 fld dword ptr [esp + 0x20] */
        const double t99 = (double)ldf((gp(g, esp) + 0x20));
        /* 84ad7c fcomp st(2) */
        const unsigned t100 = cmpcc(t99, x[3]);
        /* 84ad7e fnstsw ax */
        ax_sw = X86C_FNSTSW(t100, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 84ad80 fstp st(1) */
        /* 84ad82 test ah, 0x5 */
        /* 84ad85 jp 0x84ad8a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_84ad8a;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_84ad87;
        L_84ad5e: COVX(0x84ad5e);
        /* 84ad5e fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t101 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t101; x[0] = n0_; }
        goto L_84ad64;
        L_84ad8a: COVX(0x84ad8a);
        /* 84ad8a cmp ecx, 0x80 */
        const uint32_t t102 = ecx;
        const uint32_t t103 = 0x80u;
        /* 84ad90 jbe 0x84ad97 */
        if (t102 <= t103) {
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_84ad97;
        }
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_84ad92;
        L_84ad87: COVX(0x84ad87);
        /* 84ad87 add ecx, 0x1 */
        const uint32_t t104 = (uint32_t)(ecx + 0x1u);
        ecx = t104;
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_84ad8a;
        L_84ad97: COVX(0x84ad97);
        /* 84ad97 test ecx, ecx */
        const uint32_t t105 = (ecx & ecx);
        /* 84ad99 fld dword ptr [edi + 0x20] */
        const double t106 = (double)ldf((gp(g, edi) + 0x20));
        /* 84ad9c fstp dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)t106);
        /* 84ada0 jbe 0x84adc0 */
        if (t105 == 0) {
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_84adc0;
        }
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_84ada2;
        L_84ad92: COVX(0x84ad92);
        /* 84ad92 mov ecx, 0x80 */
        ecx = 0x80u;
        goto L_84ad97;
        L_84adc0: COVX(0x84adc0);
        /* 84adc0 fld dword ptr [esp + 0x10] */
        const double t107 = (double)ldf((gp(g, esp) + 0x10));
        { const double n0_ = t107; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_84adc4;
        L_84ada2: COVX(0x84ada2);
        /* 84ada2 lea eax, [ecx - 0x1] */
        eax = (uint32_t)(ecx + 0xffffffffu);
        /* 84ada5 test eax, eax */
        const uint32_t t108 = (eax & eax);
        /* 84ada7 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 84adab fild dword ptr [esp + 0x20] */
        const double t109 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 84adaf jge 0x84adb7 */
        if (!((int32_t)t108 < 0)) {
        { const double n0_ = t109; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
        goto L_84adb7;
        }
        { const double n0_ = t109; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
        goto L_84adb1;
        L_84adc4: COVX(0x84adc4);
        /* 84adc4 cmp dl, 0x1 */
        const uint32_t t110 = ((edx >> 0) & 0xFFu);
        const uint32_t t111 = 0x1u;
        /* 84adc7 fstp dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 84adcb fld dword ptr [esp + 0x10] */
        const double t112 = (double)ldf((gp(g, esp) + 0x10));
        /* 84adcf fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t112);
        /* 84add3 jne 0x84addd */
        if ((uint8_t)t110 != (uint8_t)t111) {
        { const double n0_ = t112; x[0] = n0_; }
        fl_z = (uint8_t)t110 == (uint8_t)t111; fl_s = ((int8_t)(uint8_t)(t110 - t111) < 0);
        goto L_84addd;
        }
        { const double n0_ = t112; x[0] = n0_; }
        fl_z = (uint8_t)t110 == (uint8_t)t111; fl_s = ((int8_t)(uint8_t)(t110 - t111) < 0);
        goto L_84add5;
        L_84adb7: COVX(0x84adb7);
        /* 84adb7 fmul dword ptr [edi + 0x1c] */
        X86C_RCSYNC();
        const double t113 = R(x[0] * (double)ldf((gp(g, edi) + 0x1c)));
        /* 84adba fadd dword ptr [esp + 0x10] */
        const double t114 = R(t113 + (double)ldf((gp(g, esp) + 0x10)));
        /* 84adbe jmp 0x84adc4 */
        { const double n0_ = t114; x[0] = n0_; }
        goto L_84adc4;
        L_84adb1: COVX(0x84adb1);
        /* 84adb1 fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t115 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t115; x[0] = n0_; }
        goto L_84adb7;
        L_84addd: COVX(0x84addd);
        /* 84addd fstp st(0) */
        /* 84addf fstp st(0) */
        goto L_84ade1;
        L_84add5: COVX(0x84add5);
        /* 84add5 faddp st(1), st */
        X86C_RCSYNC();
        const double t116 = R(x[1] + x[0]);
        /* 84add7 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t116);
        /* 84addb jmp 0x84ade1 */
        goto L_84ade1;
        L_84ade1: COVX(0x84ade1);
        /* 84ade1 fld dword ptr [esp + 0x10] */
        const double t117 = (double)ldf((gp(g, esp) + 0x10));
        /* 84ade5 fnstcw word ptr [esp + 0x10] */
        wr16((gp(g, esp) + 0x10), X86C_FNSTCW());
        /* 84ade9 movzx eax, word ptr [esp + 0x10] */
        eax = rd16z((gp(g, esp) + 0x10));
        /* 84adee or eax, 0xc00 */
        const uint32_t t118 = (uint32_t)(eax | 0xc00u);
        eax = t118;
        /* 84adf3 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 84adf7 fldcw word ptr [esp + 0x20] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x20)));
        /* 84adfb fistp qword ptr [esp + 0x20] */
        { const uint64_t q_ = X86C_FIST64(t117); wr32((gp(g, esp) + 0x20), (uint32_t)q_); wr32((gp(g, esp) + 0x20) + 4u, (uint32_t)(q_ >> 32)); }
        /* 84adff mov esi, dword ptr [esp + 0x20] */
        esi = rd32((gp(g, esp) + 0x20));
        /* 84ae03 cmp esi, 0x80 */
        const uint32_t t119 = esi;
        const uint32_t t120 = 0x80u;
        /* 84ae09 fldcw word ptr [esp + 0x10] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x10)));
        /* 84ae0d jbe 0x84ae14 */
        if (t119 <= t120) {
        fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
        goto L_84ae14;
        }
        fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
        goto L_84ae0f;
        L_84ae0f: COVX(0x84ae0f);
        /* 84ae0f mov esi, 0x80 */
        esi = 0x80u;
        goto L_84ae14;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_84abb0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_84abb0(s, g, SELF, 0); }
void *sub_84abb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x84ABB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_84abb0(s, g, SELF, 1); else body_84abb0_pc53(s, g, SELF);
    sa2v_native_snd_rate_calls++;
    return memory;
}
#undef stf

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00784760: the XAudio2 stream thread (stdcall (O); `ret 4`): until O->[33038h] != 0: GetState(voice O->[10h],
 * &state) (vtable +64h, stdcall), render 4 - BuffersQueued blocks (0x7845C0, ESI = O) when fewer than 4 are queued, then
 * Sleep(10) (import [0x873238]). Native so the refill period is a setting: run.cfg cri_sleep=N ms (default 10 = the
 * game's own value, behaviour unchanged). Why: the effects stream underruns when a refill comes > ~42 ms (4 x 512
 * frames) after the previous one (PERFORMANCE.md 2026-10-28 07:40, SFX stutter). Frame as the guest's (ebp chain,
 * 8-aligned locals, the 16-byte XAUDIO2_VOICE_STATE at [esp+10h] after the three pushes). Out: EAX = 0, ESP = E + 8,
 * EBX/ESI/EDI/EBP restored. */
int sa2v_cri_sleep_ms = 10;
/* native audio redesign (docs/AUDIO_REDESIGN.md): run.cfg audio_native (default 0 = today's path). With >= 1 the audio
 * thread replays main's queued CRI commands before each render (they take locks A/B themselves, uncontended) and
 * publishes the status snapshot after it. Weak: absent until runtime/audio/sa2v_aud2.c is linked. */
int sa2v_audio_native;
void sa2v_aud2_drain(void *state, void *memory) __attribute__((weak));
void sa2v_aud2_publish(void *memory) __attribute__((weak));
void sa2v_aud2_shutdown(void *state, void *memory) __attribute__((weak));
int sa2v_aud2_waiting(void) __attribute__((weak));
void sa2v_aud2_audio_wait_us(uint64_t wait_us, int (*extra_ready)(void)) __attribute__((weak));
int sa2v_aud2_vmsrv_pending(void) __attribute__((weak));
int sa2v_glue_is_own_state(const void *state) __attribute__((weak));
uint64_t sa2v_plat_mono_us(void);
void sa2v_plat_sleep_us(uint64_t us) __attribute__((weak));
void sa2v_aud2_vmsrv_poll(void *state, void *memory) __attribute__((weak));   /* H6: runtime/native/sa2v_aud2_vmsrv.c */
void sa2v_aud2_vmsrv_release(void) __attribute__((weak));
/* hang diagnostics (runtime/platform/sa2v_hangrep.c): the loop's phase << 24 | a running step counter; plain stores
 * (one writer), read by the hang reporter only. Codes = SA2V_A2P_* in runtime/audio/sa2v_aud2.h. */
__attribute__((weak)) volatile uint32_t sa2v_aud2_phase;
static uint32_t a2p_n;
#define A2P(code) (sa2v_aud2_phase = ((uint32_t)(code) << 24) | (++a2p_n & 0xFFFFFFu))
/* snd_pin (run.cfg snd_pin=<core mask, bit i = core i; 0 = the own_cores default>, ab_live-able; docs/CORES_DEEP.md on ov26-jig): the stream thread 0x784760 is
 * the 12-16 ms a frame guest thread that floats between cores 1 and 2 at the GXM thread's priority (Vita m121: 11.9 ms of it on core 2 next to gxm_submit 18.9).
 * The thread changes its own affinity (and priority, snd_pin_prio, 0 = unchanged) at the top of its loop when the request differs. Scheduling only. */
extern int sa2v_cri_kick __attribute__((weak)); uint32_t sa2v_aud2_pending(void) __attribute__((weak));
int sa2v_snd_pin, sa2v_snd_pin_prio; unsigned sa2v_snd_pin_def = 6; uint32_t sa2v_snd_pin_changes; int sa2v_snd_pin_now = -1;   /* Wave 43B: prio 0 (160, strictly below vtxjob/159 & 0x7c58b0/156 so audio render never stalls PARTJOB/DEFORMJOB; snd_mid=4 handles K_CRE latency) */
void sa2v_plat_set_cores(unsigned core_mask); void sa2v_plat_set_prio(int prio);
static __attribute__((noinline)) void snd_pin_apply(void) {
    const int req = sa2v_snd_pin;
    sa2v_plat_set_cores(req ? (unsigned)req : sa2v_snd_pin_def);
    if (sa2v_snd_pin_prio > 0) sa2v_plat_set_prio(sa2v_snd_pin_prio);
    sa2v_snd_pin_now = req; sa2v_snd_pin_changes++;
}
void *sub_784760(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x784760u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    struct cx C = { s, g, memory, 0x784760u, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                    rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    const uint32_t E = rd32(s + N_ESP), ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = C.ebp;
    wr32(G(E - 4), ebp0);                                       /* push ebp; mov ebp, esp */
    C.ebp = E - 4;
    const uint32_t F = ((E - 4) & ~7u) - 0x14u;                 /* and esp, -8; sub esp, 14h */
    wr32(G(F - 4), ebx0); wr32(G(F - 8), esi0);                 /* push ebx; push esi */
    const uint32_t O = rd32(G(C.ebp + 8)); C.esi = O;
    C.eax = rd32(G(O + 0x33038u));
    wr32(G(F - 12), edi0);                                      /* push edi */
    const uint32_t SP = F - 12;
    if (C.eax == 0) {
        C.ebx = rd32(g + 0x00873238u);                          /* Sleep */
        do {
            const uint64_t t_iter = sa2v_plat_mono_us();
            if (__builtin_expect(sa2v_snd_pin != sa2v_snd_pin_now, 0)) snd_pin_apply();
            A2P(1); C.eax = snd_heal_voice(g, O); C.ecx = rd32(G(C.eax)); C.edx = SP + 0x10;
            wr32(G(SP - 4), C.edx); wr32(G(SP - 8), C.eax); wr32(G(SP - 0x0C), 0x00784790u);
            C.eax = rd32(G(C.ecx + 0x64));
            cx_call(&C, 0, C.eax, SP - 0x0C);                   /* GetState (stdcall, 2 args) */
            C.eax = rd32(G(SP + 0x14));                         /* BuffersQueued */
            if (sa2v_audio_native && sa2v_aud2_drain) {         /* main's commands land at this block boundary */
                const uint32_t q = C.eax; wr32(s + N_ESI, C.esi); A2P(2); sa2v_aud2_drain(state, memory); MARK(0x784760u);
                if (sa2v_aud2_vmsrv_poll) { A2P(3); sa2v_aud2_vmsrv_poll(state, memory); MARK(0x784760u); }   /* H6: voice-manager pass */
                C.eax = q; C.esi = O;
            }
            if (C.eax < cri_q()) {
                C.edi = cri_q() - C.eax;
                do {
                    wr32(G(SP - 4), 0x007847A5u);
                    A2P(4); cx_call(&C, sub_7845c0, 0x7845c0, SP - 4);
                    C.esi = rd32(s + N_ESI);                    /* ESI as the block producer leaves it (= O) */
                    if (sa2v_audio_native && C.edi > 1 && sa2v_aud2_waiting && (sa2v_aud2_waiting() || ((&sa2v_cri_kick && (sa2v_cri_kick & 2)) && sa2v_aud2_pending && sa2v_aud2_pending())) && sa2v_aud2_drain) {
                        /* main waits (post_wait / flush): answer between two blocks of a refill burst, not after it */
                        wr32(s + N_ESI, C.esi); A2P(5); sa2v_aud2_drain(state, memory); MARK(0x784760u); C.esi = O;
                        if (sa2v_aud2_publish) sa2v_aud2_publish(memory);
                    }
                } while (--C.edi);
            }
            if (sa2v_audio_native && sa2v_aud2_publish) { A2P(6); sa2v_aud2_publish(memory); }   /* after drain (+ render) */
            if (sa2v_audio_native && sa2v_aud2_waiting && sa2v_aud2_waiting() && sa2v_aud2_drain) {   /* main blocks in post_wait: */
                wr32(s + N_ESI, C.esi); sa2v_aud2_drain(state, memory); MARK(0x784760u); C.esi = O;  /* answer before sleeping */
                if (sa2v_aud2_publish) sa2v_aud2_publish(memory);
            }
            const uint32_t ms = sa2v_cri_sleep_ms > 0 && sa2v_cri_sleep_ms <= 10 ? (uint32_t)sa2v_cri_sleep_ms : 10u;
            if (sa2v_audio_native && sa2v_aud2_waiting && sa2v_aud2_drain) {
                if (sa2v_aud2_audio_wait_us && sa2v_glue_is_own_state && sa2v_glue_is_own_state(state)) {
                    /* neon1: own-core audio thread sleeps directly on aud_wake (woken in <20 us by main waiting or vmsrv tick),
                     * eliminating 10x/cycle Win32 Sleep(1) thunks + s->rl lock acquisitions (~7-11 ms/f saved on cores 1-2).
                     * Anchor t_end to iteration start t_iter, but if a heavy multi-voice SFX burst took >= ms, always yield
                     * 500 us instead of looping with 0-ms sleep (0-ms spin starved CRI ADX FS / vsync / GXM on Vita). */
                    const uint64_t t_end = t_iter + (uint64_t)ms * 1000u;
                    if (sa2v_plat_mono_us() >= t_end) {
                        if (sa2v_plat_sleep_us) sa2v_plat_sleep_us(500u);
                    } else for (;;) {
                        const uint64_t now = sa2v_plat_mono_us();
                        if (now >= t_end) break;
                        A2P(7);
                        sa2v_aud2_audio_wait_us(t_end - now, sa2v_aud2_vmsrv_pending);
                        if (sa2v_aud2_waiting() || (sa2v_aud2_pending && sa2v_aud2_pending())) {
                            wr32(s + N_ESI, C.esi); A2P(8); sa2v_aud2_drain(state, memory); MARK(0x784760u); C.esi = O;
                            if (sa2v_aud2_publish) sa2v_aud2_publish(memory);
                        }
                        if (sa2v_aud2_vmsrv_poll) { wr32(s + N_ESI, C.esi); A2P(9); sa2v_aud2_vmsrv_poll(state, memory); MARK(0x784760u); C.esi = O; }
                    }
                } else {
                    /* baton-thread fallback (e.g. host tests): 1 ms Win32 Sleep steps */
                    for (uint32_t k = 0; k < ms; k++) {
                        wr32(G(SP - 4), 1u); wr32(G(SP - 8), 0x007847AEu);
                        A2P(7); cx_call(&C, 0, C.ebx, SP - 8);      /* Sleep(1) */
                        if (sa2v_aud2_waiting() || (sa2v_aud2_pending && sa2v_aud2_pending())) {
                            wr32(s + N_ESI, C.esi); A2P(8); sa2v_aud2_drain(state, memory); MARK(0x784760u); C.esi = O;
                            if (sa2v_aud2_publish) sa2v_aud2_publish(memory);
                        }
                        if (sa2v_aud2_vmsrv_poll) { wr32(s + N_ESI, C.esi); A2P(9); sa2v_aud2_vmsrv_poll(state, memory); MARK(0x784760u); C.esi = O; }
                    }
                }
            } else {
                wr32(G(SP - 4), ms); wr32(G(SP - 8), 0x007847AEu);
                A2P(7); cx_call(&C, 0, C.ebx, SP - 8);          /* Sleep (stdcall, 1 arg) */
            }
            C.ecx = rd32(G(C.esi + 0x33038u));
        } while (C.ecx == 0);
    }
    A2P(10);
    if (sa2v_aud2_vmsrv_release) sa2v_aud2_vmsrv_release();    /* H6: the server thread runs its passes again */
    if (sa2v_audio_native && sa2v_aud2_shutdown) sa2v_aud2_shutdown(state, memory);   /* no command may wait on a dead loop */
    C.eax = 0;
    cx_out(&C, ebx0, esi0, edi0, ebp0, E + 8);                  /* pop edi/esi/ebx; mov esp, ebp; pop ebp; ret 4 */
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00833580 (the CRI master render, thiscall, `ret 10h`): audio_native >= 2 runs the native mixer
 * (runtime/native/sa2v_aud2_mix.c, H2: bit-identical to the CRI render on recorded City Escape windows); it returns 0
 * before taking any lock when the graph is not the known one, and the original (linked renamed tsx_833580) runs. */
#if defined(SA2V_HAVE_AUD2M)
void *tsx_833580(void *, uint32_t, void *);
int aud2m_render_833580(void *state, void *memory);
extern uint32_t aud2m_render_stats[5];
extern void (*sa2v_aud2_log_sink)(const char *);
static uint32_t aud2m_native_n, aud2m_orig_n;
static void aud2m_line(void) {
    char line[200];
    snprintf(line, sizeof line, "AUD2M renders native %u original %u | mixer stats %u %u %u %u last reason %u",
             aud2m_native_n, aud2m_orig_n, aud2m_render_stats[0], aud2m_render_stats[1], aud2m_render_stats[2],
             aud2m_render_stats[3], aud2m_render_stats[4]);
#if !defined(__arm__)
    if (getenv("SA2V_AUD2_LOG")) fprintf(stderr, "%s\n", line);
#else
    if (sa2v_aud2_log_sink) sa2v_aud2_log_sink(line);
#endif
}
void *sub_833580(void *state, uint32_t pc, void *memory) {
    if (sa2v_audio_native >= 2 && aud2m_render_833580(state, memory)) {
        if ((++aud2m_native_n & 1023u) == 0) aud2m_line();
        return memory;
    }
    if (sa2v_audio_native >= 2 && (++aud2m_orig_n & 1023u) == 0) aud2m_line();
    return tsx_833580(state, pc, memory);
}
#endif

/* ---------------------------------------------------------------------------------------------------------------
 * Wave 47: CRI AHX (MPEG-2 Layer 2 voice codec, used by all 2,727 clips in event_adx_e.afs) native synthesis:
 *   - 0x0084D750: 32->64 IMDCT matrix multiply (__cdecl, plain ret)
 *   - 0x007DB690: Polyphase synthesis filterbank (calls 0x84D750 + 16 window funcs 0x7DC310..0x7DDF30)
 * Cuts 0x7c58b0 voice-decode hold time inside CRI CS 0x175486C from ~7.5 ms/tick down to <0.45 ms/tick (~18x),
 * eliminating 6.5-10.4 ms cs_yield frame spikes on bosses & stages whenever voice lines play. */
static inline float ahx_fneg32(float x) {
    uint32_t u; memcpy(&u, &x, 4); u ^= 0x80000000u; memcpy(&x, &u, 4); return x;
}
static inline void ahx_imdct_pc53(const float *S, const float *M, float *V) {
    double Sd[32];
    for (int k = 0; k < 32; k++) Sd[k] = (double)S[k];
    for (int r = 0; r < 16; r += 2) {
        const float *m0 = M + r * 32, *m1 = m0 + 32;
        float a0 = (float)(Sd[0] * (double)m0[0]);
        float a1 = (float)(Sd[0] * (double)m1[0]);
        for (int k = 1; k < 32; k++) {
            a0 = (float)(Sd[k] * (double)m0[k] + (double)a0);
            a1 = (float)(Sd[k] * (double)m1[k] + (double)a1);
        }
        V[r]     = a0; V[32 - r]     = ahx_fneg32(a0);
        V[r + 1] = a1; V[31 - r]     = ahx_fneg32(a1);
    }
    V[16] = 0.0f;
    const float *M2 = M + 1056;
    for (int r = 0; r < 14; r += 2) {
        const float *m0 = M2 + r * 32, *m1 = m0 + 32;
        float a0 = (float)(Sd[0] * (double)m0[0]);
        float a1 = (float)(Sd[0] * (double)m1[0]);
        for (int k = 1; k < 32; k++) {
            a0 = (float)(Sd[k] * (double)m0[k] + (double)a0);
            a1 = (float)(Sd[k] * (double)m1[k] + (double)a1);
        }
        V[33 + r] = a0; V[63 - r] = a0;
        V[34 + r] = a1; V[62 - r] = a1;
    }
    {
        const float *m0 = M2 + 14 * 32;
        float a0 = (float)(Sd[0] * (double)m0[0]);
        for (int k = 1; k < 32; k++) a0 = (float)(Sd[k] * (double)m0[k] + (double)a0);
        V[47] = a0; V[49] = a0;
    }
    float acc = S[0];
    for (int k = 1; k < 32; k++) acc = (float)(Sd[k] + (double)acc);
    V[48] = ahx_fneg32(acc);
}
static inline void ahx_imdct_pc24(const float *S, const float *M, float *V) {
    for (int r = 0; r < 16; r++) {
        const float *m = M + r * 32;
        float a = (float)r24((double)S[0] * (double)m[0]);
        for (int k = 1; k < 32; k++) a = (float)r24(r24((double)S[k] * (double)m[k]) + (double)a);
        V[r] = a; V[32 - r] = ahx_fneg32(a);
    }
    V[16] = 0.0f;
    const float *M2 = M + 1056;
    for (int r = 0; r < 15; r++) {
        const float *m = M2 + r * 32;
        float a = (float)r24((double)S[0] * (double)m[0]);
        for (int k = 1; k < 32; k++) a = (float)r24(r24((double)S[k] * (double)m[k]) + (double)a);
        V[33 + r] = a; V[63 - r] = a;
    }
    float acc = S[0];
    for (int k = 1; k < 32; k++) acc = (float)r24((double)S[k] + (double)acc);
    V[48] = ahx_fneg32(acc);
}
void *sub_84d750(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x84d750u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t S_a = rd32(G(E + 4u)), M_a = rd32(G(E + 8u)), V_a = rd32(G(E + 0x0Cu));
    const float *S = (const float *)(const void *)G(S_a);
    const float *M = (const float *)(const void *)G(M_a);
    float *V = (float *)(void *)G(V_a);
    if (!pc24(s)) ahx_imdct_pc53(S, M, V);
    else          ahx_imdct_pc24(S, M, V);
    wr32(s + N_EAX, S_a + 0x78u);
    wr32(s + N_ECX, V_a + 0xC0u);
    wr32(s + N_EDX, S_a);
    wr32(s + N_ESP, E + 4u);
    return memory;
}
void *sub_7db690(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x7db690u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t synth = rd32(G(E + 4u)), sb_a = rd32(G(E + 8u));
    const uint32_t ch = rd32(G(E + 0x0Cu)), pcm_a = rd32(G(E + 0x10u));
    const uint32_t off = (rd32(G(synth + ch * 4u + 4u)) - 0x40u) & 0x3FFu;
    wr32(G(synth + ch * 4u + 4u), off);
    const uint32_t coef_a = rd32(G(synth + 0x0Cu));
    const uint32_t win_a  = rd32(G(synth + 0x10u));
    const uint32_t vbase_a = synth + 0x14u + (ch << 12);
    const float *S = (const float *)(const void *)G(sb_a);
    const float *M = (const float *)(const void *)G(coef_a);
    float *Vb = (float *)(void *)G(vbase_a);
    const float *W = (const float *)(const void *)G(win_a);
    int16_t *pcm = (int16_t *)(void *)G(pcm_a);
    const int p24 = pc24(s);

    if (!p24) ahx_imdct_pc53(S, M, Vb + off);
    else      ahx_imdct_pc24(S, M, Vb + off);

    static const uint32_t tap_off[16] = {
        0u, 96u, 128u, 224u, 256u, 352u, 384u, 480u, 512u, 608u, 640u, 736u, 768u, 864u, 896u, 992u
    };
    const int sse2 = rd32(G(0x01D19BA4u)) != 0u;
    uint32_t ecx = off >> 6, eax = 0u;
    const float *vp[16];
    for (int t = 0; t < 16; t++) vp[t] = Vb + ((off + tap_off[t]) & 1023u);

    for (int i = 0; i < 32; i++) {
        const float *wi = W + i * 16;
        float sum;
        if (!p24) {
            sum = (float)((double)vp[0][i] * (double)wi[0] + 0.0);
            for (int t = 1; t < 16; t++)
                sum = (float)((double)vp[t][i] * (double)wi[t] + (double)sum);
        } else {
            sum = (float)r24(r24((double)vp[0][i] * (double)wi[0]) + 0.0);
            for (int t = 1; t < 16; t++)
                sum = (float)r24(r24((double)vp[t][i] * (double)wi[t]) + (double)sum);
        }
        int16_t out;
        if (sum > 2147483648.0f) {
            out = 0x7FFF; eax = 0x7FFFu;
        } else if (sum < -2147483648.0f) {
            out = (int16_t)-32768; ecx = 0xFFFF8000u;
        } else if (sum == 2147483648.0f) {
            out = (int16_t)-32768; eax = 0xFFFF8000u;
        } else if (!(sum == sum)) {
            const int32_t q = sse2 ? (int32_t)0x80000000u : 0;
            out = (int16_t)(q >> 16); eax = (uint32_t)(q >> 16);
        } else {
            const int32_t q = (int32_t)sum;
            out = (int16_t)(q >> 16); eax = (uint32_t)(q >> 16);
        }
        pcm[i] = out;
    }
    wr32(s + N_EAX, eax);
    wr32(s + N_ECX, ecx);
    wr32(s + N_EDX, vbase_a + off * 4u);
    wr32(s + N_ESP, E + 4u);
    return memory;
}
