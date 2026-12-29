/* sa2v_aud2_sj.c: native CRI stream-joint (SJ) operations and CriSrVoiceCoreSj's copy loop (audio-mixfast helper,
 * 2026-10-28; work/audio-mixfast/RESULT.md). Key: run.cfg audio_sjnat=1 (host env SA2V_AUDIO_SJNAT), default 0 = the
 * translated functions (tsx_*), unchanged.
 *
 * Why: in the native mixer's heavy blocks the translated source chain dominates the render; CriSrVoiceCoreSj 0x8489D0
 * alone was 30 % of a 16+-voice block on the host (4 passes x ~14 small translated calls per voice chunk), and the
 * decoder driver 0x848DA0 / CriSrSourceSj 0x849DF0 call the same SJ API.
 *
 * What is native (each hook falls back to the translated function, whole call, when a precondition fails):
 *   SJ API (cdecl): 0x853275 GetChunk(sj, lane, nbyte, ck) = vtbl+8, 0x85328F Unget(sj, lane, ck) = vtbl+0Ch,
 *     0x8532A5 Put(sj, lane, ck) = vtbl+10h, 0x8532BB NumData(sj, lane) = vtbl+14h, 0x8532CC Split(src, n, first,
 *     rest), 0x853308 / 0x85337C GetChunk(sj, 0 / 1, -1, ck), 0x85336E NumData(sj, 1), 0x85331D / 0x853391
 *     (sj, ck, n): split ck at n, Put the first part on lane 1 / 0, Unget the rest on lane 0 / 1.
 *   The two SJ classes these reach in the effect-voice chain, by their vtable entries (0x938994 / 0x938A3C, .data):
 *     "uni" (chunk-descriptor lists: lanes at +10h + 4*lane, 16-byte nodes {next, -, ptr, len}, free list +24h, merge
 *     mode +0Ch): 0x8538A9 get, 0x8539BA unget (prepend), 0x853943 put (append), 0x85387B numdata;
 *     "rbf" (byte ring: counts +10h (lane 1) / +14h (lane 0), positions +1Ch / +18h, base +20h, size +24h, wrap
 *     margin +28h, statistics +2Ch..+38h): 0x85512C get, 0x8552B0 unget, 0x8551EA put (with the two margin copies
 *     through memcpy 0x7AB860), 0x8550CB numdata.
 *     Preconditions: the entry is one of these, the object's critical section [sj+8] is 0 (the lock helpers
 *     0x8550EC / 0x853729 then only load it; with a CS the translated call runs), rbf size != 0 where it divides.
 *   0x8489D0 CriSrVoiceCoreSj (thiscall, `ret 8`): 4 passes of GetChunk(in, 1, all) / GetChunk(out, 0, all) /
 *     copy min (vtbl+10h = 0x848A80 -> memcpy) / 0x85331D(out) / 0x853391(in), then the end check (0x8532BB,
 *     0x84A1D0), with vtable 0x899AFC, in = uni, out = rbf.
 * Exact: every guest memory write the functions make outside the dead stack below the returning ESP, in the guest's
 * order (aliasing of chunk descriptors handled by working on guest memory), and EAX, ECX, EDX, EBX, ESI, EDI, EBP, ESP
 * at return (EFLAGS and the dead stack below ESP are not reproduced: caller-saved / dead under the MSVC ABI). The
 * frames' locals the functions address (chunk descriptors) are kept at the guest's own stack addresses.
 * Verified by the host difftest below (SA2V_SJ_DIFFTEST: every call in a game run executed translated and native from
 * the same state, all touched memory and the registers compared). Not on the stream start/stop paths of main / the
 * voice manager except where they call these SJ functions (listed in RESULT.md). */
#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON)
#  include <arm_neon.h>
#endif
#if defined(__arm__)
#  include "offsets_vita.h"
#  define J_EAX VITA_EAX
#  define J_ECX VITA_ECX
#  define J_EDX VITA_EDX
#  define J_EBX VITA_EBX
#  define J_ESI VITA_ESI
#  define J_EDI VITA_EDI
#  define J_EBP VITA_EBP
#  define J_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define J_EAX HOST_EAX
#  define J_ECX HOST_ECX
#  define J_EDX HOST_EDX
#  define J_EBX HOST_EBX
#  define J_ESI HOST_ESI
#  define J_EDI HOST_EDI
#  define J_EBP HOST_EBP
#  define J_ESP HOST_ESP
#endif
#ifndef SA2V_SJ_MUT
#define SA2V_SJ_MUT 0            /* difftest self-checks only: 1 rbf get stats, 2 uni put ECX, 3 rbf put no wrap copy;
                                    part 2: 4 0x840970 count, 5 0x84A450 EAX, 6 0x848DA0 total, 7 0x841460 stop path,
                                    8 0x848DA0 header path, 9 0x840E60 matrix transposed */
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) sj_u32u;
static inline uint32_t R(const u8 *g, uint32_t a) { return *(const sj_u32u *)(g + a); }
static inline void W(u8 *g, uint32_t a, uint32_t v) { *(sj_u32u *)(g + a) = v; }
static inline uint32_t SR(const u8 *s, unsigned o) { return *(const sj_u32u *)(s + o); }
static inline void SW(u8 *s, unsigned o, uint32_t v) { *(sj_u32u *)(s + o) = v; }
extern volatile uint32_t sa2v_cur_fn;

int sa2v_audio_sjnat;                       /* run.cfg audio_sjnat (main.c), host env SA2V_AUDIO_SJNAT: bit mask, 1 SJ ops +
                                               VoiceCoreSj, 2 slot pass 0x841460, 4 decoder driver 0x848DA0,
                                               8 parameter copy 0x840E60 */
uint32_t sa2v_aud2_sj_stats[4];             /* SJ native calls, SJ fallbacks, 0x841460 / 0x848DA0 native, their fallbacks
                                               (host counters; not counted on the Vita) */
#if defined(__arm__)
#define SJ_COUNT(i) ((void)0)
#else
#define SJ_COUNT(i) (sa2v_aud2_sj_stats[i]++)
#include <stdlib.h>
__attribute__((constructor)) static void sj_env(void) { const char *e = getenv("SA2V_AUDIO_SJNAT"); if (e) sa2v_audio_sjnat = atoi(e); }
#endif

typedef struct { uint32_t eax, ecx, edx; } r3;   /* the caller-saved registers through a call chain */

void *sub_7ab860(void *, uint32_t, void *);     /* memcpy (native, sa2v_native_misc.c) */
#define F_UGET   0x008538A9u
#define F_UUNG   0x008539BAu
#define F_UPUT   0x00853943u
#define F_UNUM   0x0085387Bu
#define F_RGET   0x0085512Cu
#define F_RUNG   0x008552B0u
#define F_RPUT   0x008551EAu
#define F_RNUM   0x008550CBu

/* memcpy 0x7AB860 called by guest code whose ESP is esp before it pushes n, src, dst and calls: the native memcpy
 * runs with that frame (it reads its arguments there); returns its EAX, ECX, EDX */
static void g_memcpy(u8 *s, u8 *g, uint32_t esp, uint32_t ra, uint32_t dst, uint32_t src, uint32_t n, r3 *r) {
    const uint32_t e = esp - 16, esp0 = SR(s, J_ESP);
    W(g, e, ra); W(g, e + 4, dst); W(g, e + 8, src); W(g, e + 12, n);
    SW(s, J_ESP, e);
    sub_7ab860(s, 0x7ab860u, g);
    r->eax = SR(s, J_EAX); r->ecx = SR(s, J_ECX); r->edx = SR(s, J_EDX);
    SW(s, J_ESP, esp0);
}
/* memset(p, 0, 16) 0x7ACDE0 (n = 16 < 100h: the byte / rep stosd path): EAX = p, ECX = 0, EDX = 0 */
static inline void g_clear16(u8 *g, uint32_t p, r3 *r) { memset(g + p, 0, 16); r->eax = p; r->ecx = 0; r->edx = 0; }

/* 0x8532CC Split(src, n, first, rest), on guest memory in the guest's order (src may be first) */
static void sj_split(u8 *g, uint32_t src, uint32_t n, uint32_t first, uint32_t rest, r3 *r) {
    uint32_t edx = R(g, src);
    W(g, first, edx);
    W(g, first + 4, R(g, src + 4));
    edx = R(g, first + 4);
    W(g, rest + 4, edx);
    if (R(g, first + 4) > n) W(g, first + 4, n);
    edx = R(g, first + 4);
    const uint32_t left = R(g, rest + 4) - edx;
    W(g, rest + 4, left);
    if (left == 0) W(g, rest, 0);
    else { edx = R(g, first + 4) + R(g, first); W(g, rest, edx); }
    r->eax = first; r->ecx = rest; r->edx = edx;
}

/* ------------------------------------------------------------------------------------------------- uni class */
/* node allocation 0x8536D6 (thiscall ECX = sj): the free list's head, cleared; EAX = node or 0 */
static uint32_t uni_alloc(u8 *g, uint32_t sj, r3 *r) {
    const uint32_t node = R(g, sj + 0x24);
    if (!node) { r->eax = 0; r->ecx = sj; return 0; }
    W(g, sj + 0x24, R(g, node));
    g_clear16(g, node, r);
    r->eax = node;
    return node;
}
static void uni_get(u8 *g, uint32_t E, uint32_t sj, uint32_t lane, uint32_t nbyte, uint32_t ck, r3 *r) {   /* 0x8538A9 */
    const uint32_t A = sj + 4 * lane + 0x10, node = R(g, A);
    if (!node) { W(g, ck, 0); W(g, ck + 4, 0); r->eax = 0; return; }
    const uint32_t ptr = R(g, node + 8); W(g, E - 0xC, ptr);
    const uint32_t len = R(g, node + 0xC); W(g, E - 0x8, len);
    r->edx = len;
    if (len <= nbyte) {
        W(g, ck, ptr); W(g, ck + 4, len);
        W(g, A, R(g, node));
        g_clear16(g, node, r);                 /* 0x8536FA: the node back on the free list */
        W(g, node, R(g, sj + 0x24)); W(g, sj + 0x24, node);
    } else if (R(g, sj + 0xC) == 1) {
        sj_split(g, E - 0xC, nbyte, E - 0xC, E - 0x14, r);
        W(g, ck, R(g, E - 0xC));
        r->ecx = R(g, E - 0x8); W(g, ck + 4, r->ecx);
        W(g, node + 8, R(g, E - 0x14));
        W(g, node + 0xC, R(g, E - 0x10));
    } else { W(g, ck, 0); W(g, ck + 4, 0); }
    r->eax = 0;
}
static void uni_put(u8 *g, uint32_t sj, uint32_t lane, uint32_t ck, r3 *r) {       /* 0x853943 (append) */
    if (R(g, ck + 4) == 0 || R(g, ck) == 0) return;
    uint32_t esi = sj + 4 * lane + 0x10, ecx = 0, eax;
    while ((eax = R(g, esi)) != 0) { ecx = eax; esi = eax; }
    r->eax = 0; r->ecx = ecx;
    if (R(g, sj + 0xC) == 1 && ecx) {
        const uint32_t tl = R(g, ecx + 0xC), te = R(g, ecx + 8) + tl;
        r->eax = tl; r->edx = te;
        if (te == R(g, ck)) { r->edx = R(g, ck + 4) + tl; W(g, ecx + 0xC, r->edx); r->eax = 0; return; }
    }
    const uint32_t node = uni_alloc(g, sj, r);
    if (node) {
        W(g, node + 8, R(g, ck)); r->ecx = R(g, ck + 4); W(g, node + 0xC, r->ecx);
        W(g, esi, node);
    }
#if SA2V_SJ_MUT == 2
    r->ecx ^= 1;
#endif
    r->eax = 0;
}
static void uni_unget(u8 *g, uint32_t sj, uint32_t lane, uint32_t ck, r3 *r) {     /* 0x8539BA (prepend) */
    if (R(g, ck + 4) == 0 || R(g, ck) == 0) return;
    const uint32_t A = sj + 4 * lane + 0x10, head = R(g, A);
    r->eax = head;
    if (R(g, sj + 0xC) == 1 && head) {
        r->ecx = R(g, ck); r->edx = R(g, ck + 4) + r->ecx;
        if (r->edx == R(g, head + 8)) {
            W(g, head + 8, r->ecx); r->ecx = R(g, ck + 4); W(g, head + 0xC, R(g, head + 0xC) + r->ecx);
            r->eax = 0; return;
        }
    }
    const uint32_t node = uni_alloc(g, sj, r);
    if (node) {
        W(g, node + 8, R(g, ck)); W(g, node + 0xC, R(g, ck + 4));
        r->ecx = R(g, A); W(g, node, r->ecx); W(g, A, node);
    }
    r->eax = 0;
}
static void uni_num(u8 *g, uint32_t sj, uint32_t lane, r3 *r) {                    /* 0x85387B */
    uint32_t n = 0;
    for (uint32_t p = R(g, sj + 4 * lane + 0x10); p; p = R(g, p)) n += R(g, p + 0xC);
    r->eax = n;
}

/* ------------------------------------------------------------------------------------------------- rbf class */
static void rbf_get(u8 *g, uint32_t sj, uint32_t lane, uint32_t nbyte, uint32_t ck, r3 *r) {      /* 0x85512C */
    if (lane > 1) { W(g, ck + 4, 0); W(g, ck, 0); r->eax = 0; r->ecx = 0; return; }
    const uint32_t cnt = lane ? 0x10 : 0x14, pos = lane ? 0x1C : 0x18, st = lane ? 0x34 : 0x2C;
    uint32_t eax = R(g, sj + 0x28) - R(g, sj + pos) + R(g, sj + 0x24);
    const uint32_t c = R(g, sj + cnt);
    if (c < eax) eax = c;
    uint32_t edx = nbyte;
    W(g, ck + 4, eax);
    if (eax < edx) edx = eax;
    W(g, ck + 4, edx);
    W(g, ck, R(g, sj + 0x20) + R(g, sj + pos));
    const uint32_t rem = (R(g, sj + pos) + edx) % R(g, sj + 0x24);
    W(g, sj + pos, rem);
    W(g, sj + cnt, R(g, sj + cnt) - R(g, ck + 4));
    W(g, sj + st, R(g, sj + st) + R(g, ck + 4) + (SA2V_SJ_MUT == 1 && lane));
    r->eax = 0; r->ecx = ck; r->edx = rem;
}
static void rbf_put(u8 *s, u8 *g, uint32_t E, uint32_t sj, uint32_t lane, uint32_t ck, r3 *r) {   /* 0x8551EA */
    const uint32_t len = R(g, ck + 4);
    r->ecx = 0;
    if (len == 0) return;
    const uint32_t p = R(g, ck);
    if (p == 0) { r->eax = 0; return; }
    if (lane == 1) {
        uint32_t edx = R(g, sj + 0x20), ecx = R(g, sj + 0x28);
        const uint32_t off = p - edx;
        if (off < ecx) {                       /* the part written into the margin: mirrored after the ring */
            ecx -= off; if (len < ecx) ecx = len;
            g_memcpy(s, g, E - 0x10, 0x855237u, R(g, sj + 0x24) + edx + off, R(g, ck), ecx, r);
        }
        ecx = R(g, ck + 4); edx = R(g, sj + 0x20);
        const uint32_t end = ecx - edx + R(g, ck);
        edx = R(g, sj + 0x24);
        r->ecx = ecx; r->edx = edx;
        if (end > edx && SA2V_SJ_MUT != 3) {   /* the part written past the ring: copied to its start */
            const uint32_t over = end - edx;
            if (!(ecx < over)) ecx = over;
            edx = R(g, sj + 0x20);
            g_memcpy(s, g, E - 0x10, 0x855268u, edx, edx - ecx + end, ecx, r);
        }
        W(g, sj + 0x10, R(g, sj + 0x10) + R(g, ck + 4));
        W(g, sj + 0x38, R(g, sj + 0x38) + R(g, ck + 4));
        r->eax = 0;
    } else if (lane == 0) {
        W(g, sj + 0x14, R(g, sj + 0x14) + R(g, ck + 4));
        W(g, sj + 0x30, R(g, sj + 0x30) + R(g, ck + 4));
        r->eax = 0;
    } else { W(g, ck + 4, 0); W(g, ck, 0); r->eax = p; }
}
static void rbf_unget(u8 *g, uint32_t sj, uint32_t lane, uint32_t ck, r3 *r) {     /* 0x8552B0 */
    r->eax = 0;
    if (R(g, ck + 4) == 0 || R(g, ck) == 0) return;
    if (lane > 1) { W(g, ck + 4, 0); W(g, ck, 0); return; }
    const uint32_t cnt = lane ? 0x10 : 0x14, pos = lane ? 0x1C : 0x18, st = lane ? 0x34 : 0x2C;
    const uint32_t size = R(g, sj + 0x24);
    const uint32_t a = lane ? size - R(g, ck + 4) + R(g, sj + pos) : R(g, sj + pos) - R(g, ck + 4) + size;
    const uint32_t b = a % size, d = (R(g, ck) - R(g, sj + 0x20)) % size;
    if (b == d) {
        W(g, sj + pos, b);
        W(g, sj + cnt, R(g, sj + cnt) + R(g, ck + 4));
        W(g, sj + st, R(g, sj + st) - R(g, ck + 4));
    }
    r->ecx = size; r->edx = d;
}
static void rbf_num(u8 *g, uint32_t sj, uint32_t lane, r3 *r) {                    /* 0x8550CB */
    r->eax = lane == 1 ? R(g, sj + 0x10) : lane == 0 ? R(g, sj + 0x14) : 0;
}

/* ------------------------------------------------------------------------------------------- class dispatch */
/* the class behind sj if native operation k (0 get, 1 unget, 2 put, 3 num) is allowed: 1 uni, 2 rbf, 0 not */
static int sj_class(const u8 *g, uint32_t sj, int k) {
    const uint32_t vt = R(g, sj), f = R(g, vt + 8 + 4 * (uint32_t)k);
    static const uint32_t U[4] = {F_UGET, F_UUNG, F_UPUT, F_UNUM}, B[4] = {F_RGET, F_RUNG, F_RPUT, F_RNUM};
    if (f == U[k]) return R(g, sj + 8) == 0 ? 1 : 0;                  /* every uni operation takes the lock */
    if (f == B[k]) return (k == 3 || (R(g, sj + 8) == 0 && R(g, sj + 0x24) != 0)) ? 2 : 0;
    return 0;
}
/* the class operation as reached by `call [vtbl + 8 + 4k]` with the arguments pushed below the call ESP cesp (the
 * class function's entry ESP is cesp - 4); r holds EAX, ECX (= the vtable), EDX at the call */
static void sj_op(u8 *s, u8 *g, int cls, int k, uint32_t cesp, uint32_t sj, uint32_t a1, uint32_t a2, uint32_t a3, r3 *r) {
    const uint32_t E = cesp - 4;
    if (cls == 1) {
        if (k == 0) uni_get(g, E, sj, a1, a2, a3, r); else if (k == 1) uni_unget(g, sj, a1, a2, r);
        else if (k == 2) uni_put(g, sj, a1, a2, r); else uni_num(g, sj, a1, r);
    } else {
        if (k == 0) rbf_get(g, sj, a1, a2, a3, r); else if (k == 1) rbf_unget(g, sj, a1, a2, r);
        else if (k == 2) rbf_put(s, g, E, sj, a1, a2, r); else rbf_num(g, sj, a1, r);
    }
}
/* 0x85331D (lp = 1, lu = 0) / 0x853391 (lp = 0, lu = 1): (sj, ck, n) with entry ESP E; cls checked for put + unget */
static void sj_split_put_unget(u8 *s, u8 *g, uint32_t E, uint32_t sj, uint32_t ck, uint32_t n, uint32_t lp, uint32_t lu, int cls, r3 *r) {
    const uint32_t ebp = E - 4;
    if (n > R(g, ck + 4)) { n = R(g, ck + 4); W(g, E + 0xC, n); }
    const uint32_t ptr = R(g, ck);
    W(g, ebp - 4, R(g, ck + 4));
    W(g, ebp - 8, ptr);
    sj_split(g, ebp - 8, n, ebp - 8, ebp - 0x10, r);
    /* 0x8532A5 (sj, lp, ebp-8): call ESP after 4 + 3 pushes below ebp - 0x10 */
    r->eax = sj; r->ecx = R(g, sj);
    sj_op(s, g, cls, 2, ebp - 0x10 - 0x1C - 4 - 0xC, sj, lp, ebp - 8, 0, r);
    r->eax = sj; r->ecx = R(g, sj);
    sj_op(s, g, cls, 1, ebp - 0x10 - 0x28 - 4 - 0xC, sj, lu, ebp - 0x10, 0, r);
}

/* ------------------------------------------------------------------------------------------------------ hooks */
#if defined(SA2V_SJ_DIFFTEST) && !defined(__arm__)
#include "sjdiff.h"      /* host difftest (dual execution; harness -I work/audio-srcnat2/sjdiff); never in a game build */
#else
#define SJ_HOOK(va, chk, ...) \
    void *tsx_##va(void *, uint32_t, void *); \
    void *sub_##va(void *state, uint32_t pc, void *memory) { \
        u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = SR(s, J_ESP); (void)E; (void)g; \
        if (!(sa2v_audio_sjnat & 1) || !(chk)) { if (sa2v_audio_sjnat & 1) SJ_COUNT(1); return tsx_##va(state, pc, memory); } \
        SJ_COUNT(0); sa2v_cur_fn = 0x##va##u; \
        r3 r = {SR(s, J_EAX), SR(s, J_ECX), SR(s, J_EDX)}; \
        __VA_ARGS__ \
        SW(s, J_EAX, r.eax); SW(s, J_ECX, r.ecx); SW(s, J_EDX, r.edx); \
        return memory; }
#endif
#define A(i) R(g, E + 4 * (i))
/* 0x853275 GetChunk(sj, lane, nbyte, ck): EAX = sj, ECX = vtbl, call [ecx+8] with the 4 arguments re-pushed */
SJ_HOOK(853275, sj_class(g, A(1), 0), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 0), 0, E - 0x10, A(1), A(2), A(3), A(4), &r);
    SW(s, J_ESP, E + 4); })
SJ_HOOK(85328f, sj_class(g, A(1), 1), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 1), 1, E - 0xC, A(1), A(2), A(3), 0, &r);
    SW(s, J_ESP, E + 4); })
SJ_HOOK(8532a5, sj_class(g, A(1), 2), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 2), 2, E - 0xC, A(1), A(2), A(3), 0, &r);
    SW(s, J_ESP, E + 4); })
/* 0x8532BB NumData(sj, lane): `pop ecx` x 2 after the call: ECX = lane */
SJ_HOOK(8532bb, sj_class(g, A(1), 3), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 3), 3, E - 8, A(1), A(2), 0, 0, &r);
    r.ecx = A(2); SW(s, J_ESP, E + 4); })
/* 0x85336E NumData(sj, 1) via 0x8532BB: ECX = 1 */
SJ_HOOK(85336e, sj_class(g, A(1), 3), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 3), 3, E - 8 - 4 - 8, A(1), 1, 0, 0, &r);
    r.ecx = 1; SW(s, J_ESP, E + 4); })
SJ_HOOK(8532cc, 1, {
    sj_split(g, A(1), A(2), A(3), A(4), &r);
    SW(s, J_ESP, E + 4); })
/* 0x853308 / 0x85337C (sj, ck): 0x853275(sj, 0 / 1, -1, ck) */
SJ_HOOK(853308, sj_class(g, A(1), 0), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 0), 0, E - 0x10 - 4 - 0x10, A(1), 0, 0xFFFFFFFFu, A(2), &r);
    SW(s, J_ESP, E + 4); })
SJ_HOOK(85337c, sj_class(g, A(1), 0), {
    r.eax = A(1); r.ecx = R(g, A(1));
    sj_op(s, g, sj_class(g, A(1), 0), 0, E - 0x10 - 4 - 0x10, A(1), 1, 0xFFFFFFFFu, A(2), &r);
    SW(s, J_ESP, E + 4); })
SJ_HOOK(85331d, sj_class(g, A(1), 2) && sj_class(g, A(1), 1) == sj_class(g, A(1), 2), {
    sj_split_put_unget(s, g, E, A(1), A(2), A(3), 1, 0, sj_class(g, A(1), 2), &r);
    SW(s, J_ESP, E + 4); })
SJ_HOOK(853391, sj_class(g, A(1), 2) && sj_class(g, A(1), 1) == sj_class(g, A(1), 2), {
    sj_split_put_unget(s, g, E, A(1), A(2), A(3), 0, 1, sj_class(g, A(1), 2), &r);
    SW(s, J_ESP, E + 4); })

/* 0x8489D0 CriSrVoiceCoreSj (thiscall ECX = core, 2 arguments, `ret 8`) */
static int vcsj_ok(const u8 *g, uint32_t c) {
    if (R(g, c) != 0x00899AFCu || R(g, 0x00899AFCu + 0x10) != 0x00848A80u) return 0;
    const uint32_t in = R(g, c + 4), out = R(g, c + 8);
    for (int k = 0; k < 4; k++) if (sj_class(g, in, k) != 1 || sj_class(g, out, k) != 2) return 0;
    return 1;
}
SJ_HOOK(8489d0, vcsj_ok(g, SR(s, J_ECX)), {
    const uint32_t c = SR(s, J_ECX), in = R(g, c + 4), out = R(g, c + 8);
    const uint32_t L = ((E - 4) & ~7u) - 0x14 - 0xC;          /* ESP in the body (locals at L+0Ch..L+1Fh) */
    const uint32_t cki = L + 0x18, cko = L + 0x10;
    for (int pass = 0; pass < 4; pass++) {
        r.eax = in; r.ecx = R(g, in);                         /* 0x85337C(in, cki) -> 0x853275 */
        sj_op(s, g, 1, 0, L - 8 - 4 - 0x10 - 4 - 0x10, in, 1, 0xFFFFFFFFu, cki, &r);
        r.eax = out; r.ecx = R(g, out);                       /* 0x853308(out, cko) */
        sj_op(s, g, 2, 0, L - 0x10 - 4 - 0x10 - 4 - 0x10, out, 0, 0xFFFFFFFFu, cko, &r);
        uint32_t n = R(g, cko + 4);
        if (R(g, cki + 4) < n) n = R(g, cki + 4);
        if (n) {                                              /* vtbl+10h = 0x848A80: memcpy(dst = out chunk, src = in chunk, n) */
            g_memcpy(s, g, L - 0x10, 0x848A94u, R(g, cko), R(g, cki), n, &r);
        }
        sj_split_put_unget(s, g, L - 0xC - 4, out, cko, n, 1, 0, 2, &r);          /* 0x85331D(out, cko, n) */
        sj_split_put_unget(s, g, L - 0x18 - 4, in, cki, n, 0, 1, 1, &r);          /* 0x853391(in, cki, n) */
    }
    if (R(g, c + 0x10) == 1) {
        r.eax = in; r.ecx = R(g, in);                         /* 0x8532BB(in, 1) */
        uni_num(g, in, 1, &r);
        r.ecx = 1;
        if (r.eax == 0) {                                     /* 0x84A1D0 (thiscall ECX = [core+0Ch]) */
            const uint32_t d = R(g, c + 0xC);
            W(g, d + 0x72C, 1); r.ecx = R(g, d + 0x68); g[(uint32_t)(r.ecx + 0x41)] = 1; r.eax = 1;
        }
    }
    SW(s, J_ESP, E + 4 + 8); })
#undef A

/* =================================================================================================================
 * Part 2 (audio-srcnat2 helper, 2026-10-28; work/audio-srcnat2/RESULT.md): the slot pass 0x841460 (audio_sjnat bit 2),
 * the decoder driver 0x848DA0 (bit 4) and the slot pass's voice parameter copy 0x840E60 (bit 8), native. Both are hand transliterations of the x86 with the guest registers
 * kept in locals: every guest memory write in the guest's order, and EAX..EBP, ESP at return, as the translated
 * function. Their frames (pushed registers, locals, chunk descriptors) are at the guest's own stack addresses.
 * Callees: the small hot ones are inlined (0x8408E0, 0x840970, 0x85381B, 0x84A4B0, 0x84A440, 0x84A450, 0x8489C0,
 * 0x84B560, 0x84A1C0, 0x84A1B0, 0x8547D0, 0x84A0E0, the SJ API through the uni / rbf class operations above when sj_class allows
 * it); every other callee, and an SJ call on an object sj_class rejects, is a guest call (sub_X with the guest's
 * stack frame, argument and return-address slots and registers; sub_X is the translated function or its native hook).
 * Not reproduced (dead under the MSVC ABI, as part 1): EFLAGS, the dead stack below the returning ESP, stale x87
 * register contents of the header path's fild / fstp (one int -> float conversion: (float)(int32_t), under the host
 * rounding mode the runtime keeps equal to the guest's RC, like the translated fstp).
 * Per-call fallback (the whole call translated): 0x848DA0 when the decoder's header callback ([this+48h]) is neither 0
 * nor the source's 0x84A0E0 (inlined);
 * 0x84A450 inside 0x841460 as a guest call when its division would trap (zero divisor).
 * Locking / threads: unchanged. Neither function takes a lock itself; the guest calls run the same translated code
 * (locks included) at the same points. Preemption: the native entry tests sa2v_preempt_flag like a translated entry.
 * ================================================================================================================= */
extern volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *state);
typedef void *(*sj_gfn)(void *, uint32_t, void *);
void *__remill_function_call(void *, uint32_t, void *);
#define SN_GFN(va) void *sub_##va(void *, uint32_t, void *);
SN_GFN(840da0) SN_GFN(8412f0) SN_GFN(840e40) SN_GFN(84a170) SN_GFN(84a190) SN_GFN(840e60) SN_GFN(84a450) SN_GFN(85381b)
SN_GFN(854810) SN_GFN(8540a0) SN_GFN(8540c0) SN_GFN(854120) SN_GFN(8540d0) SN_GFN(853a30)
SN_GFN(853275) SN_GFN(85328f) SN_GFN(8532a5) SN_GFN(8532bb) SN_GFN(853308) SN_GFN(85331d) SN_GFN(85336e) SN_GFN(85337c)
SN_GFN(853391)
#ifndef SN_COV
#define SN_COV(i) ((void)0)      /* difftest builds: path coverage counters */
#endif
#ifndef SN_GUEST_CALL_HOOK
#define SN_GUEST_CALL_HOOK(va) ((void)0)
#endif

/* the guest registers of a transliterated function (ESP is tracked by the code itself) */
typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp; } gx;
/* `call f` with ESP = esp (arguments already written at esp, esp+4, ...): the return address ra goes to esp-4, the
 * registers into the state; afterwards x holds every register as the callee left it. */
static void gx_call(u8 *s, u8 *g, gx *x, uint32_t esp, uint32_t ra, sj_gfn f, uint32_t va) {
    W(g, esp - 4, ra);
    SW(s, J_EAX, x->eax); SW(s, J_ECX, x->ecx); SW(s, J_EDX, x->edx); SW(s, J_EBX, x->ebx);
    SW(s, J_ESI, x->esi); SW(s, J_EDI, x->edi); SW(s, J_EBP, x->ebp); SW(s, J_ESP, esp - 4);
    SN_GUEST_CALL_HOOK(va);
    f(s, va, g);
    x->eax = SR(s, J_EAX); x->ecx = SR(s, J_ECX); x->edx = SR(s, J_EDX); x->ebx = SR(s, J_EBX);
    x->esi = SR(s, J_ESI); x->edi = SR(s, J_EDI); x->ebp = SR(s, J_EBP);
    sa2v_cur_fn = 0;
}
#define GXL gx x_ = {eax, ecx, edx, ebx, esi, edi, ebp}
#define GXS eax = x_.eax; ecx = x_.ecx; edx = x_.edx; ebx = x_.ebx; esi = x_.esi; edi = x_.edi; ebp = x_.ebp
#define GC(esp_, ra_, f_, va_) do { GXL; gx_call(s, g, &x_, (esp_), (ra_), (f_), (va_)); GXS; } while (0)

/* The SJ API as called by guest code with ESP = cesp at the call (arguments at cesp, cesp+4, ...; the class function's
 * frame as in the hooks above): inline when the class allows it, else the guest call (the hook, which re-checks). */
static void api_get(u8 *s, u8 *g, gx *x, uint32_t cesp, uint32_t ra, uint32_t va, uint32_t sj, uint32_t lane, uint32_t nb, uint32_t ck) {
    const int c = sj_class(g, sj, 0);
    if (va == 0x853275u) { W(g, cesp, sj); W(g, cesp + 4, lane); W(g, cesp + 8, nb); W(g, cesp + 12, ck); }
    else { W(g, cesp, sj); W(g, cesp + 4, ck); }          /* the argument slots (as the guest's pushes) */
    if (c) {   /* 0x853275 (sj, lane, nb, ck); 0x853308 / 0x85337C (sj, ck) call it with ESP 0x14 lower */
        r3 r = {sj, R(g, sj), x->edx};
        sj_op(s, g, c, 0, cesp - 4 - 0x10 - (va == 0x853275u ? 0 : 0x14), sj, lane, nb, ck, &r);
        x->eax = r.eax; x->ecx = r.ecx; x->edx = r.edx;
        return;
    }
    if (va == 0x853275u) gx_call(s, g, x, cesp, ra, sub_853275, va);
    else gx_call(s, g, x, cesp, ra, lane ? sub_85337c : sub_853308, va);
}
/* 0x85328F Unget(sj, lane, ck) (k = 1) / 0x8532A5 Put(sj, lane, ck) (k = 2) */
static void api_ung_put(u8 *s, u8 *g, gx *x, uint32_t cesp, uint32_t ra, int k, uint32_t sj, uint32_t lane, uint32_t ck) {
    const int c = sj_class(g, sj, k);
    W(g, cesp, sj); W(g, cesp + 4, lane); W(g, cesp + 8, ck);
    if (c) {
        r3 r = {sj, R(g, sj), x->edx};
        sj_op(s, g, c, k, cesp - 4 - 0xC, sj, lane, ck, 0, &r);
        x->eax = r.eax; x->ecx = r.ecx; x->edx = r.edx;
        return;
    }
    gx_call(s, g, x, cesp, ra, k == 1 ? sub_85328f : sub_8532a5, k == 1 ? 0x85328fu : 0x8532a5u);
}
/* 0x8532BB NumData(sj, lane) / 0x85336E NumData(sj, 1) (one argument, calls 0x8532BB with ESP 0xC lower) */
static void api_num(u8 *s, u8 *g, gx *x, uint32_t cesp, uint32_t ra, uint32_t va, uint32_t sj, uint32_t lane) {
    const int c = sj_class(g, sj, 3);
    W(g, cesp, sj); if (va == 0x8532bbu) W(g, cesp + 4, lane);
    if (c) {
        r3 r = {sj, R(g, sj), x->edx};
        sj_op(s, g, c, 3, cesp - 4 - 8 - (va == 0x8532bbu ? 0 : 0xC), sj, lane, 0, 0, &r);
        x->eax = r.eax; x->ecx = lane; x->edx = r.edx;
        return;
    }
    if (va == 0x8532bbu) gx_call(s, g, x, cesp, ra, sub_8532bb, va);
    else gx_call(s, g, x, cesp, ra, sub_85336e, va);
}
/* 0x85331D (lp = 1) / 0x853391 (lp = 0) (sj, ck, n) */
static void api_spu(u8 *s, u8 *g, gx *x, uint32_t cesp, uint32_t ra, int lp, uint32_t sj, uint32_t ck, uint32_t n) {
    const int c = sj_class(g, sj, 2);
    W(g, cesp, sj); W(g, cesp + 4, ck); W(g, cesp + 8, n);   /* the n slot is read back / rewritten by the clamp */
    if (c && sj_class(g, sj, 1) == c) {
        r3 r = {x->eax, x->ecx, x->edx};
        sj_split_put_unget(s, g, cesp - 4, sj, ck, n, (uint32_t)lp, (uint32_t)!lp, c, &r);
        x->eax = r.eax; x->ecx = r.ecx; x->edx = r.edx;
        return;
    }
    gx_call(s, g, x, cesp, ra, lp ? sub_85331d : sub_853391, lp ? 0x85331du : 0x853391u);
}

/* ------------------------------------------------------------------------------- 0x841460 slot pass (bit 2) */
/* 0x85381B FreeNodes(sj) (uni free-list length; the lock helpers only load [sj+8] when it is 0) */
static void inl_85381b(u8 *s, u8 *g, gx *x, uint32_t cesp, uint32_t ra, uint32_t sj) {
    if (R(g, sj + 8) == 0) {
        uint32_t n = 0;
        for (uint32_t p = R(g, sj + 0x24); p; p = R(g, p)) n++;
        x->eax = n;
        return;
    }
    W(g, cesp, sj);
    gx_call(s, g, x, cesp, ra, sub_85381b, 0x85381bu);
}
/* 0x8408E0 (thiscall ECX = slot, called with ESP = cesp): queued input chunks of the command block -> the slot's SJ lane 1 */
static void inl_8408e0(u8 *s, u8 *g, gx *o, uint32_t cesp) {
    const uint32_t E2 = cesp - 4, L = E2 - 8 - 0x10;
    uint32_t eax = o->eax, ecx = o->ecx, edx = o->edx, ebx = o->ebx, esi = o->esi, edi = o->edi, ebp = o->ebp;
    W(g, L + 0xC, ebx); W(g, L + 8, ebp); W(g, L + 4, esi); W(g, L, edi);
    edi = ecx; esi = R(g, edi + 0x14); ebp = 0; ebx = 0;
    for (;;) {
        eax = R(g, edi + 0x48);
        if (R(g, esi + 4 * eax + 0x18) != 0) {
            ecx = R(g, esi + 4 * eax + 8); W(g, L + 0x10, ecx);
            edx = R(g, esi + 4 * eax + 0x18);
            eax = R(g, edi + 0x34);
            W(g, L + 0x14, edx);
            { GXL; inl_85381b(s, g, &x_, L - 4, 0x840912u, eax); GXS; }
            if ((int32_t)eax <= 2) break;
            edx = R(g, edi + 0x34); ecx = L + 0x10;
            { GXL; api_ung_put(s, g, &x_, L - 0xC, 0x84092au, 2, edx, 1, ecx); GXS; }
            eax = R(g, edi + 0x48); W(g, esi + 4 * eax + 8, ebp);
            ecx = R(g, edi + 0x48); W(g, esi + 4 * ecx + 0x18, ebp);
        }
        eax = (R(g, edi + 0x48) + 1) & 3;
        if (R(g, esi + 4 * eax + 8) == ebp) break;
        W(g, edi + 0x48, eax);
        W(g, esi + 0x48, R(g, esi + 0x48) - 1);
        if (++ebx >= 4) break;
    }
    o->eax = eax; o->ecx = ecx; o->edx = edx;
    o->edi = R(g, L); o->esi = R(g, L + 4); o->ebp = R(g, L + 8); o->ebx = R(g, L + 0xC);
}
/* 0x840970 (thiscall ECX = slot): the slot's SJ lane 0 chunks -> the command block's 4 output ranges */
static void inl_840970(u8 *s, u8 *g, gx *o, uint32_t cesp) {
    const uint32_t E3 = cesp - 4, F = E3 - 4, L = ((F & ~7u) - 8) - 0x10;
    uint32_t eax = o->eax, ecx = o->ecx, edx = o->edx, ebx = o->ebx, esi = o->esi, edi = o->edi, ebp = o->ebp;
    W(g, F, ebp);
    W(g, L + 0xC, ebx); W(g, L + 8, F); W(g, L + 4, esi); W(g, L, edi);
    ebp = F;
    edi = ecx; esi = R(g, edi + 0x14); ebx = 0;
    do {
        ecx = R(g, edi + 0x34); eax = L + 0x10;
        { GXL; api_get(s, g, &x_, L - 0x10, 0x840999u, 0x853275u, ecx, 0, 0x7FFFFFFFu, eax); GXS; }
        edx = R(g, L + 0x14);
        if (edx == 0) break;
        eax = R(g, edi + 0x4C);
        ebp = R(g, esi + 4 * eax + 0x28) + R(g, esi + 4 * eax + 0x38);
        ecx = R(g, L + 0x10);
        if (ecx == ebp) W(g, esi + 4 * eax + 0x38, R(g, esi + 4 * eax + 0x38) + edx);
        else if (R(g, esi + 0x4C) < 4) {
            eax = (eax + 1) & 3;
            if (R(g, esi + 4 * eax + 0x28) != 0) {
                edx = R(g, edi + 0x34); ecx = L + 0x10;
                GXL; api_ung_put(s, g, &x_, L - 0xC, 0x8409f8u, 1, edx, 1, ecx); GXS;
            } else {
                W(g, edi + 0x4C, eax);
                W(g, esi + 4 * eax + 0x28, ecx);
                edx = R(g, edi + 0x4C);
                eax = R(g, L + 0x14);
                W(g, esi + 4 * edx + 0x38, eax);
#if SA2V_SJ_MUT != 4
                W(g, esi + 0x4C, R(g, esi + 0x4C) + 1);
#endif
            }
        }
    } while (++ebx < 4);
    o->eax = eax; o->ecx = ecx; o->edx = edx;
    o->edi = R(g, L); o->esi = R(g, L + 4); o->ebx = R(g, L + 0xC);
    o->ebp = R(g, R(g, L + 8));                 /* pop ebp (= F); mov esp, ebp; pop ebp */
}
static void nat_841460(u8 *s, u8 *g) {
    const uint32_t E = SR(s, J_ESP);
    uint32_t eax = SR(s, J_EAX), ecx = SR(s, J_ECX), edx = SR(s, J_EDX), ebx = SR(s, J_EBX), esi = SR(s, J_ESI),
             edi = SR(s, J_EDI), ebp = SR(s, J_EBP);
    W(g, E - 4, ecx); W(g, E - 8, esi);
    const uint32_t sp = E - 8;
    esi = ecx;
    eax = R(g, R(g, esi + 0x14) + 4);
    if (eax != 0) {
        if ((eax & 0x80) && R(g, esi + 0x28) != 0) { SN_COV(0); GC(sp, 0x841481u, sub_840da0, 0x840da0u); }
        ecx = R(g, esi + 0x14); eax = R(g, ecx + 4);
        if (eax & 8) g[esi + 0x54] |= 1; else if (eax & 0x10) g[esi + 0x54] &= 0xFE;
        eax = R(g, ecx + 4);
        if (eax & 1) {
            if (R(g, esi + 0x28) != 0) {
                SN_COV(1); ecx = esi; GC(sp, 0x8414adu, sub_840da0, 0x840da0u);
                ecx = R(g, esi + 0x14); W(g, ecx, 1);
            }
            SN_COV(2); ecx = esi; GC(sp, 0x8414bdu, sub_8412f0, 0x8412f0u);
        } else if (eax & 6) {
            const int pause = (eax & 2) != 0;
            eax = R(g, esi + 0x28);
            if (eax == 0) { SN_COV(6); W(g, ecx, 1); }
            else if (g[esi + 0x54] != 0) { SN_COV(3); ecx = esi; GC(sp, pause ? 0x8414d7u : 0x8414fbu, sub_840e40, 0x840e40u); }
            else { SN_COV(pause ? 4 : 5); ecx = R(g, eax + 0xC); if (pause) GC(sp, 0x8414e1u, sub_84a170, 0x84a170u); else GC(sp, 0x841505u, sub_84a190, 0x84a190u); }
        }
    }
    if (R(g, esi + 0x28) != 0) {
        if (R(g, esi + 0x44) == 0) {
            SN_COV(7); ecx = esi; GC(sp, 0x841520u, sub_840da0, 0x840da0u);
            edx = R(g, esi + 0x14); W(g, edx, 1 + (SA2V_SJ_MUT == 7));
        }
        eax = R(g, esi + 0x14);
        if (g[eax + 4] & 0x20) { SN_COV(8); ecx = esi; GC(sp, 0x841539u, sub_840e60, 0x840e60u); }
        ecx = R(g, esi + 0x28);
        if (ecx != 0) {
            edx = R(g, esi + 0x18);
            eax = (eax & ~0xFFu) | g[edx + 1];
            if (eax & 0xFF) {                                   /* 0x84A4B0 (thiscall, 1 argument) */
                ecx = R(g, ecx + 0xC); eax &= 0xFF;
                W(g, sp - 4, eax); W(g, sp - 8, 0x841556u);
                if (g[ecx + 0x720] == 0) { SN_COV(9); g[ecx + 0x720] = (u8)eax; }
            }
        }
    }
    if (R(g, esi + 0x40) != 0) {
        W(g, sp - 4, 0x841563u); ecx = esi; { GXL; inl_8408e0(s, g, &x_, sp); GXS; }
        W(g, sp - 4, 0x84156au); ecx = esi; { GXL; inl_840970(s, g, &x_, sp); GXS; }
        eax = R(g, esi + 0x14);
        if (R(g, eax + 0x68) == 1) {
            ecx = R(g, eax + 0x24) + R(g, eax + 0x20) + R(g, eax + 0x1C) + R(g, eax + 0x18);
            if (ecx == 0) { ecx = R(g, esi + 0x28); if (ecx != 0) { SN_COV(10); W(g, ecx + 0x10, 1); } }   /* 0x8489C0 */
        }
        edx = R(g, esi + 0x28); ecx = R(g, edx + 0xC);
        eax = R(g, R(g, ecx + 0x6C) + 0x54);                    /* 0x84A440 */
        ecx = R(g, esi + 0x14); W(g, ecx + 0x50, eax);
        edx = R(g, esi + 0x28); ecx = R(g, edx + 0xC);
        {                                                       /* 0x84A450 */
            const uint32_t t = ecx, a = R(g, R(g, t + 0x6C) + 0x54), m = g[t + 0x720], edx0 = edx;
            W(g, sp - 4, 0x8415a9u); W(g, sp - 8, esi);            /* its return address, its push esi */
            if (a == 0) eax = 0;
            else if (m == 1) {
                edx = 0; ecx = R(g, t + 0x724);
                SN_COV(11); if (ecx == 0) eax = 0; else { edx = a % ecx; eax = edx; }
            } else if (m == 2) {
                const uint32_t d = R(g, t + 0x728);
                edx = R(g, t + 0x724) + d;
                if (a <= edx) { SN_COV(12); eax = a; }
                else if (d == 0) { ecx = t; edx = edx0; GC(sp, 0x8415a9u, sub_84a450, 0x84a450u); }   /* its #DE */
                else { SN_COV(13); ecx = R(g, t + 0x724); edx = (a - ecx) % d; eax = edx + ecx; }
            } else { edx = m - 2; eax = 0; }
#if SA2V_SJ_MUT == 5
            eax ^= 1;
#endif
        }
        ecx = R(g, esi + 0x14); W(g, ecx + 0x64, eax);
    }
    edx = R(g, esi + 0x14);
    if (R(g, edx) == 2 && R(g, esi + 0x40) != 0) {
        eax = R(g, esi + 0x34);
        W(g, sp - 4, 1); W(g, sp - 8, eax);
        { GXL; api_num(s, g, &x_, sp - 8, 0x8415c8u, 0x8532bbu, eax, 1); GXS; }
        if (eax != 0) { SN_COV(14); ecx = R(g, esi + 0x14); W(g, ecx, 3); }
    }
    edx = R(g, esi + 0x14);
    if (R(g, edx) == 3 && R(g, esi + 0x28) != 0) {
        ecx = R(g, esi + 0x58);
        int go = 1;
        if (ecx != 0) { eax = g[ecx + 0xD]; go = eax == 1; }    /* 0x84B560 */
        if (go) { SN_COV(15); eax = R(g, esi + 0x14); g[esi + 0x54] &= 0xFD; W(g, eax, 4); }
    }
    eax = R(g, esi + 0x28);
    if (eax != 0) {
        ecx = g[esi + 0x54] != 0;
        W(g, sp - 4, edi);
        const uint32_t edi1 = edi;
        edi = ecx; ecx = R(g, eax + 0xC);
        eax = R(g, ecx + 0x70C);                                /* 0x84A1C0 */
        if (edi != eax) {
            edx = R(g, esi + 0x28); ecx = R(g, edx + 0xC);
            SN_COV(16); eax = edi; W(g, ecx + 0x70C, eax);      /* 0x84A1B0 */
        }
        edi = edi1;
    }
    eax = R(g, esi + 0x14); ecx = R(g, eax); W(g, esi + 0x50, ecx);
    esi = R(g, E - 8); ecx = R(g, E - 4);
    SW(s, J_EAX, eax); SW(s, J_ECX, ecx); SW(s, J_EDX, edx); SW(s, J_EBX, ebx);
    SW(s, J_ESI, esi); SW(s, J_EDI, edi); SW(s, J_EBP, ebp); SW(s, J_ESP, E + 4);
}

/* --------------------------------------------------------------------- 0x848DA0 ADX decoder driver (bit 4) */
/* 0x8547D0 FooterSize(ptr, len, out) (cdecl): -1 short, -2 no 0x8001 footer, else 0 with *out = size */
static void inl_8547d0(const u8 *g8, u8 *g, uint32_t *eax, uint32_t *ecx, uint32_t *edx, uint32_t p, uint32_t len, uint32_t out) {
    (void)g8;
    *ecx = out; W(g, out, 0);
    if (len < 0x10) { *eax = 0xFFFFFFFFu; return; }
    *eax = p; *edx = (uint32_t)g[p] << 8 | g[p + 1];
    if (*edx != 0x8001u) { *eax = 0xFFFFFFFEu; return; }
    *edx = ((uint32_t)g[p + 2] << 8 | g[p + 3]) + 4;
    *eax = (uint32_t)(int32_t)(int16_t)*edx;
    W(g, out, *eax);
    *eax = 0;
}
static inline uint32_t R16(const u8 *g, uint32_t a) { uint16_t v; memcpy(&v, g + a, 2); return v; }
static inline uint32_t sn_u32(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static void nat_848da0(u8 *s, u8 *g) {
    const uint32_t E = SR(s, J_ESP);
    uint32_t eax = SR(s, J_EAX), ecx = SR(s, J_ECX), edx = SR(s, J_EDX), ebx = SR(s, J_EBX), esi = SR(s, J_ESI),
             edi = SR(s, J_EDI), ebp = SR(s, J_EBP);
    const uint32_t F = E - 4, B = ((F & ~7u) - 0x80u) - 0x10u;   /* ESP in the body; locals at B+10h..B+8Fh */
    W(g, F, ebp);
    W(g, B + 0xC, ebx); W(g, B + 8, F); W(g, B + 4, esi); W(g, B, edi);
    edi = 0; esi = ecx;
    W(g, B + 0x10, edi);
#define APIG(cesp, ra, va, sj, lane, nb, ck) do { GXL; api_get(s, g, &x_, cesp, ra, va, sj, lane, nb, ck); GXS; } while (0)
#define APIU(cesp, ra, k, sj, lane, ck) do { GXL; api_ung_put(s, g, &x_, cesp, ra, k, sj, lane, ck); GXS; } while (0)
#define APIS(cesp, ra, lp, sj, ck, n) do { GXL; api_spu(s, g, &x_, cesp, ra, lp, sj, ck, n); GXS; } while (0)
    for (;;) {                                                   /* 0x848DC0 */
        ebp = 1;
        if (R(g, esi + 0x3C) == edi) { W(g, esi + 0x38, edi); goto l070; }
        if (R(g, esi + 0x38) != ebp) goto l070;
        if (R(g, esi + 0x134) == edi) {                          /* a header to parse */
            ecx = R(g, esi + 4); eax = B + 0x28;
            APIG(B - 8, 0x848df1u, 0x85337cu, ecx, 1, 0xFFFFFFFFu, eax);
            eax = R(g, B + 0x2C); ecx = R(g, B + 0x28); edx = esi + 0xC0;
            W(g, B - 0xC, edx); W(g, B - 0x10, eax); W(g, B - 0x14, ecx);
            GC(B - 0x14, 0x848e07u, sub_854810, 0x854810u);
            ebx = eax;
            if (ebx > edi) {
                SN_COV(17); ecx = R(g, esi + 0x48); eax = R(g, esi + 0xCC); W(g, esi + 0x30, eax);
                if (ecx != edi) {                                /* the header callback (obj, value), cdecl */
                    edx = R(g, esi + 0x4C); W(g, B - 4, eax); W(g, B - 8, edx);
                    if (ecx == 0x0084A0E0u) {                    /* the source's 0x84A0E0: the value into its slot table */
                        SN_COV(18);
                        const uint32_t o = edx, v = eax;
                        ecx = g[o + 0x721]; W(g, o + 4 * ecx + 0x724, v);
                        ecx = 1; if (g[o + 0x720] != 1) g[o + 0x721] = 1;
                        eax = o; edx = v;
                    } else { const uint32_t fn = ecx; GC(B - 8, 0x848e2bu, __remill_function_call, fn); }   /* (not reached) */
                }
                eax = (uint32_t)(int32_t)(int8_t)g[esi + 0xC5];
                const float rate = (float)(int32_t)R(g, esi + 0xC8);   /* fild / fstp m32 */
                ecx = R(g, esi + 0xBC); W(g, B - 4, ecx);
                memcpy(g + esi + 0x28, &rate, 4);
                W(g, esi + 0x2C, eax); W(g, esi + 0x134, ebp); W(g, esi + 0x44, edi + (SA2V_SJ_MUT == 8));
                GC(B - 4, 0x848e56u, sub_8540a0, 0x8540a0u);
                edx = (uint32_t)(int32_t)(int8_t)g[esi + 0xC5]; eax = R(g, esi + 0xBC);
                W(g, B - 8, edx); W(g, B - 0xC, eax);
                GC(B - 0xC, 0x848e6au, sub_8540c0, 0x8540c0u);
                ecx = R(g, esi + 0xC8); edx = (uint32_t)(int32_t)(int16_t)R16(g, esi + 0xD4); eax = R(g, esi + 0xBC);
                W(g, B - 0x10, ecx); W(g, B - 0x14, edx); W(g, B - 0x18, eax);
                GC(B - 0x18, 0x848e85u, sub_854120, 0x854120u);
                if (g[esi + 0xC5] != 0) {
                    ebp = esi + 0xD6;
                    do {
                        ecx = R16(g, ebp + 0x10); edx = R16(g, ebp); eax = R(g, esi + 0xBC);
                        W(g, B - 4, ecx); W(g, B - 8, edx); W(g, B - 0xC, edi); W(g, B - 0x10, eax);
                        GC(B - 0x10, 0x848eb7u, sub_8540d0, 0x8540d0u);
                        ecx = (uint32_t)(int32_t)(int8_t)g[esi + 0xC5];
                        edi++; ebp += 2;
                    } while (edi < ecx);
                    edi = 0; ebp = 1;
                }
            }
            eax = R(g, esi + 4); edx = B + 0x28;
            APIS(B - 0xC, 0x848edfu, 0, eax, edx, ebx);
        }
        if (R(g, esi + 0x134) != ebp) goto l130;                 /* 0x848EE2 */
        edx = R(g, esi + 4); ecx = B + 0x20;
        W(g, B + 0x18, edi); ebx = 0;
        APIG(B - 8, 0x848f02u, 0x85337cu, edx, 1, 0xFFFFFFFFu, ecx);
        ecx = R(g, B + 0x24); edx = R(g, B + 0x20); eax = B + 0x14;
        W(g, B - 0xC, eax); W(g, B - 0x10, ecx); W(g, B - 0x14, edx);
        inl_8547d0(g, g, &eax, &ecx, &edx, edx, ecx, eax);
        eax = R(g, B + 0x14);
        if (eax > edi) {                                         /* the segment's footer: consume it, next header */
            SN_COV(19);
            ecx = R(g, esi + 4); { const uint32_t n = eax; eax = B + 0x20; APIS(B - 0xC, 0x848f30u, 0, ecx, eax, n); }
            W(g, esi + 0x134, edi);
            continue;
        }
        if (R(g, esi + 0x2C) > edi) {                            /* 0x848F3E: one output chunk per channel */
            ebp = B + 0x50; ebx = esi + 8;
            for (;;) {
                edx = R(g, ebx);
                APIG(B - 8, 0x848f59u, 0x853308u, edx, 0, 0xFFFFFFFFu, ebp);
                ecx = R(g, ebp);
                if (ecx == 0) goto l0bc;
                eax = R(g, ebp + 4);
                if (eax == 0) goto l0bc;
                W(g, B + 0x30 + 4 * edi, ecx);
                eax >>= 2; edi++; ebx += 4; ebp += 8;
                W(g, B + 0x1C, eax);
                if (!(edi < R(g, esi + 0x2C))) break;
            }
            ebx = eax;
        }
        ecx = R(g, esi + 0x2C); ebp = R(g, esi + 0x30) - R(g, esi + 0x44);   /* 0x848F8D: ADX frames 0x853A30 */
        W(g, B - 4, ebx); W(g, B - 8, B + 0x30); eax = R(g, B + 0x24); W(g, B - 0xC, ecx); ecx = R(g, B + 0x20);
        edx = B + 0x18; W(g, B - 0x10, edx); edx = R(g, esi + 0xBC);
        W(g, B - 0x14, eax); W(g, B - 0x18, ecx); W(g, B - 0x1C, ebp); W(g, B - 0x20, edx);
        GC(B - 0x20, 0x848fb9u, sub_853a30, 0x853a30u);
        edi = eax; if (edi > ebp) edi = ebp;
        eax = R(g, B + 0x18); edx = R(g, esi + 4);
        W(g, esi + 0x44, R(g, esi + 0x44) + edi);
#if SA2V_SJ_MUT != 6
        W(g, B + 0x10, R(g, B + 0x10) + edi);
#endif
        { const uint32_t n = eax; ecx = B + 0x20; APIS(B - 0xC, 0x848fdeu, 0, edx, ecx, n); }
        ebx = 0;
        if (R(g, esi + 0x2C) > ebx) {
            eax = 4 * edi; W(g, B + 0x1C, eax); ebp = B + 0x50; edi = esi + 8;
            do {
                ecx = R(g, B + 0x1C); edx = R(g, edi);
                APIS(B - 0xC, 0x849008u, 1, edx, ebp, ecx);
                ebx++; edi += 4; ebp += 8;
            } while (ebx < R(g, esi + 0x2C));
        }
        ecx = R(g, esi + 4); eax = B + 0x20;                     /* 0x849019 */
        APIG(B - 8, 0x849027u, 0x85337cu, ecx, 1, 0xFFFFFFFFu, eax);
        eax = R(g, B + 0x24); ecx = R(g, B + 0x20); edx = B + 0x14;
        W(g, B - 0xC, edx); W(g, B - 0x10, eax); W(g, B - 0x14, ecx);
        inl_8547d0(g, g, &eax, &ecx, &edx, ecx, eax, edx);
        eax = R(g, B + 0x14);
        if (eax == 0) goto l0dd;
        { const uint32_t n = eax; eax = R(g, esi + 4); edx = B + 0x20; APIS(B - 0xC, 0x849059u, 0, eax, edx, n); }
        W(g, esi + 0x134, 0); edi = 0;
    }
l070:
    if (R(g, esi + 0x3C) == edi) W(g, esi + 0x38, edi);
    if (R(g, esi + 0x38) == 2) {
        SN_COV(22); eax = R(g, esi + 4); edx = B + 0x28;
        APIG(B - 0x10, 0x84908fu, 0x853275u, eax, ebp, 0xFFFFFFFFu, edx);
        if (R(g, B + 0x2C) > 0x12) W(g, esi + 0x38, ebp);
        edx = R(g, esi + 4); ecx = B + 0x28;
        APIU(B - 0xC, 0x8490abu, 1, edx, ebp, ecx);
    }
l0ae:
    eax = R(g, B + 0x10);
    goto ret;
l0bc:
    SN_COV(20);
    edx = R(g, esi + 4); ecx = B + 0x20;
    APIS(B - 0xC, 0x8490ccu, 0, edx, ecx, 0);
    eax = R(g, B + 0x10);
    goto ret;
l0dd:
    SN_COV(21);
    ecx = R(g, esi + 4); eax = B + 0x20;
    APIU(B - 0xC, 0x8490edu, 1, ecx, 1, eax);
    edx = R(g, esi + 0x30) - R(g, esi + 0x44);
    if ((int32_t)edx > 0) goto l130;
    ecx = R(g, esi + 4); eax = B + 0x20;
    APIG(B - 0x10, 0x84910cu, 0x853275u, ecx, 1, 0xFFFFFFFFu, eax);
    if (R(g, B + 0x24) <= 0x12) W(g, esi + 0x38, 2);
    eax = R(g, esi + 4); edx = B + 0x20;
    APIU(B - 0xC, 0x84912du, 1, eax, 1, edx);
l130:
    if (g[esi + 0x41] != 1) goto l0ae;
    ecx = R(g, esi + 4);
    { GXL; api_num(s, g, &x_, B - 4, 0x849143u, 0x85336eu, ecx, 1); GXS; }
    if (eax != 0) goto l0ae;
    SN_COV(23); eax = R(g, B + 0x10); W(g, esi + 0x38, 2);
ret:
    {
        const uint32_t fr = R(g, B + 8);                         /* pop edi / esi / ebp / ebx; mov esp, ebp; pop ebp */
        SW(s, J_EAX, eax); SW(s, J_ECX, ecx); SW(s, J_EDX, edx);
        SW(s, J_EDI, R(g, B)); SW(s, J_ESI, R(g, B + 4)); SW(s, J_EBX, R(g, B + 0xC)); SW(s, J_EBP, R(g, fr));
        SW(s, J_ESP, fr + 4 + 4 + 4);                            /* ret 4 */
    }
#undef APIG
#undef APIU
#undef APIS
}

/* ----------------------------------------------------------- 0x840E60 voice parameter copy (bit 8) */
/* fld m32 / fadd m32 / fstp m32 exactly as the translated code does them (float -> double, double add, double ->
 * float under the host rounding mode the runtime keeps equal to the guest's RC); the asm keeps the compiler from
 * narrowing the double operations to float ones */
#if defined(__arm__)
#  define SN_KEEP(d) __asm__ volatile("" : "+w"(d))
#else
#  define SN_KEEP(d) __asm__ volatile("" : "+x"(d))
#endif
static inline float sn_ld(const u8 *g, uint32_t a) { float f; memcpy(&f, g + a, 4); return f; }
static inline void sn_st(u8 *g, uint32_t a, float f) { memcpy(g + a, &f, 4); }
static inline float sn_cp(float f) { double d = (double)f; SN_KEEP(d); return (float)d; }          /* fld; fstp */
static inline float sn_fadd(float a, float b) { double d = (double)a; SN_KEEP(d); d += (double)b; SN_KEEP(d); return (float)d; }
SN_GFN(84a210) SN_GFN(84a290) SN_GFN(841af0) SN_GFN(84a3b0) SN_GFN(84b030) SN_GFN(84b0c0) SN_GFN(7a597f)
/* 0x840E60 (thiscall ECX = slot): the parameter block [slot+18h] into the source [[slot+28h]+0Ch]: pause flag, pitch
 * 0x84A210, 0x84A430, 6 levels 0x84A290, channel map 0x841AF0, the 8 x 8 send matrix (64 x 0x84B070, inline), 0x84A3B0,
 * 0x84B030, 2 x 0x84B0C0 (the first inline, the last a guest call: its EAX carries the x87 status word) */
static void nat_840e60(u8 *s, u8 *g) {
    const uint32_t E = SR(s, J_ESP);
    uint32_t eax = SR(s, J_EAX), ecx = SR(s, J_ECX), edx = SR(s, J_EDX), ebx = SR(s, J_EBX), esi = SR(s, J_ESI),
             edi = SR(s, J_EDI), ebp = SR(s, J_EBP);
    eax = R(g, 0x917300u) ^ (E - 0x18); W(g, E - 4, eax);      /* the stack cookie */
    W(g, E - 0x1C, ebx); ebx = ecx;
    ecx = R(g, ebx + 0x28);
    if (ecx != 0) {
        const uint32_t S = E - 0x28;                             /* ESP in the body */
        eax = R(g, R(g, ebx + 0x14) + 4);
        W(g, E - 0x20, ebp); W(g, E - 0x24, esi);
        esi = R(g, ebx + 0x18);
        W(g, S, edi); W(g, S + 0x14, esi);
        if (eax & 8) g[ebx + 0x54] |= 1; else if (eax & 0x10) g[ebx + 0x54] &= 0xFE;
        ecx = R(g, ecx + 0xC);
        edx = g[ebx + 0x54] != 0; edi = edx;
        W(g, S - 4, 0x840eb0u); eax = R(g, ecx + 0x70C);         /* 0x84A1C0 */
        if (edi != eax) {
            eax = R(g, ebx + 0x28); ecx = R(g, eax + 0xC);
            W(g, S - 4, edi); W(g, S - 8, 0x840ec0u); eax = edi; W(g, ecx + 0x70C, eax);   /* 0x84A1B0 */
        }
        ecx = R(g, R(g, ebx + 0x28) + 0xC);
        sn_st(g, S - 4, sn_cp(sn_ld(g, esi + 0xC)));
        GC(S - 4, 0x840ed2u, sub_84a210, 0x84a210u);
        edx = R(g, ebx + 0x28); ecx = R(g, edx + 0xC);
        sn_st(g, S - 4, sn_cp(sn_ld(g, esi + 0x10)));
        W(g, S - 8, 0x840ee4u); sn_st(g, ecx + 0x6E0, sn_cp(sn_ld(g, S - 4)));          /* 0x84A430 */
        eax = R(g, ebx + 0x28); ecx = R(g, eax + 0xC);
        for (int i = 0; i < 6; i++) sn_st(g, S - 0x18 + 4 * (uint32_t)i, sn_cp(sn_ld(g, esi + 0x14 + 4 * (uint32_t)i)));
        GC(S - 0x18, 0x840f1bu, sub_84a290, 0x84a290u);
        ecx = g[esi + 0x19C]; eax = g[esi];
        W(g, S - 4, ecx); edx = S + 0x1C; W(g, S - 8, edx); W(g, S - 0xC, eax);
        GC(S - 0xC, 0x840f31u, sub_841af0, 0x841af0u);
        {                                                        /* the 8 x 8 matrix: value -> 0x84B070(row, col, v) */
            const uint32_t d = R(g, R(g, ebx + 0x28) + 0xC);
            const uint32_t P = R(g, S + 0x14);
            const int alt = !(R(g, d + 0x10) != 0 && R(g, d + 0x70C) != 1);   /* 0x84B070's second branch */
            SN_COV(alt ? 26 : 27);
            for (ebp = 0; ebp < 8; ebp++) {
                for (esi = 0; esi < 8; esi++) {
                    const uint32_t m = P + 0x6C + 4 * (8 * ebp + esi);
                    float v;
                    ecx = g[S + esi + 0x1C];
                    if (ecx == ebp) { SN_COV(25); v = sn_fadd(sn_ld(g, m), sn_ld(g, P + 0x4C + 4 * esi)); sn_st(g, S + 0x18, v); }
                    else v = sn_cp(sn_ld(g, m));
                    sn_st(g, d + 4 * (SA2V_SJ_MUT == 9 ? ebp + 8 * esi : esi + 8 * ebp) + 0x734, sn_cp(v));
                }
            }
            /* the registers after the last 0x84B070 (ebp = 7, esi = 7) and the loop's own */
            ecx = d; eax = alt ? 7 : 7 + 8 * 7; edx = alt ? 7 + 8 * 7 : 7;
            W(g, S - 4, sn_u32(sn_cp(sn_ld(g, P + 0x6C + 4 * 63)))); W(g, S - 8, 7); W(g, S - 0xC, 7); W(g, S - 0x10, 0x840f84u);
            if (g[S + 7 + 0x1C] == 7) W(g, S - 4, sn_u32(sn_ld(g, S + 0x18)));
            W(g, S + 0x10, P + 0x4C + 4 * 8);
            ebp = 8; esi = 8; edi = P + 0x6C + 4 * 64;
        }
        esi = R(g, S + 0x14);
        edx = R(g, ebx + 0x28); ecx = R(g, edx + 0xC);
        sn_st(g, S - 4, sn_cp(sn_ld(g, esi + 0x38))); sn_st(g, S - 8, sn_cp(sn_ld(g, esi + 0x30)));
        GC(S - 8, 0x840fbbu, sub_84a3b0, 0x84a3b0u);
        eax = R(g, ebx + 0x28); ecx = R(g, eax + 0xC);
        sn_st(g, S - 4, sn_cp(sn_ld(g, esi + 8)));
        GC(S - 4, 0x840fcdu, sub_84b030, 0x84b030u);
        ecx = R(g, R(g, ebx + 0x28) + 0xC);                     /* 0x84B0C0(0, v): v < 0 -> +0 */
        {
            float v = sn_cp(sn_ld(g, esi + 0x16C));
            sn_st(g, S - 4, v); W(g, S - 8, 0); W(g, S - 0xC, 0x840fe4u);
            double dv = (double)v; SN_KEEP(dv);
            if (dv < 0.0) { SN_COV(24); sn_st(g, S - 4, 0.0f); dv = 0.0; }
            const int b1 = R(g, ecx + 0x10) != 0 && R(g, ecx + 0x70C) != 1;
            sn_st(g, ecx + 0x834, (float)dv);
            if (b1) eax = 0; else { SN_COV(28); edx = 0; }                       /* (b2: AX = the x87 status word; the next call's fnstsw replaces it) */
        }
        edx = R(g, ebx + 0x28); ecx = R(g, edx + 0xC);
        sn_st(g, S - 4, sn_cp(sn_ld(g, esi + 0x170))); W(g, S - 8, 1);
        GC(S - 8, 0x840ffbu, sub_84b0c0, 0x84b0c0u);
        edi = R(g, S); esi = R(g, S + 4); ebp = R(g, S + 8);
    }
    ecx = R(g, E - 4); ebx = R(g, E - 0x1C);                     /* 0x840FFE */
    ecx ^= E - 0x18;
    if (ecx != R(g, 0x917300u)) GC(E - 0x18, 0x84100au, sub_7a597f, 0x7a597fu);   /* the cookie check's failure path */
    SW(s, J_EAX, eax); SW(s, J_ECX, ecx); SW(s, J_EDX, edx); SW(s, J_EBX, ebx);
    SW(s, J_ESI, esi); SW(s, J_EDI, edi); SW(s, J_EBP, ebp); SW(s, J_ESP, E + 4);
}

/* the hooks (difftest variants in sjdiff.h) */
static int ok_841460(const u8 *s, const u8 *g) { (void)s; (void)g; return 1; }
static int ok_848da0(const u8 *s, const u8 *g) { const uint32_t cb = R(g, SR(s, J_ECX) + 0x48); return cb == 0 || cb == 0x0084A0E0u; }
#ifndef SN_HOOK
#define SN_HOOK(va, bit) \
    void *tsx_##va(void *, uint32_t, void *); \
    void *sub_##va(void *state, uint32_t pc, void *memory) { \
        u8 *s = (u8 *)state, *g = (u8 *)memory; \
        if (!(sa2v_audio_sjnat & (bit)) || !ok_##va(s, g)) { if (sa2v_audio_sjnat & (bit)) SJ_COUNT(3); return tsx_##va(state, pc, memory); } \
        if (sa2v_preempt_flag) sa2v_preempt(state); \
        SJ_COUNT(2); sa2v_cur_fn = 0x##va##u; \
        nat_##va(s, g); \
        return memory; }
#endif
#ifndef SN_HOOK_RR
#define SN_HOOK_RR(va, bit) SN_HOOK(va, bit)
#endif
static int ok_840e60(const u8 *s, const u8 *g) { (void)s; (void)g; return 1; }
SN_HOOK(841460, 2)
SN_HOOK(848da0, 4)
SN_HOOK_RR(840e60, 8)

/* 2026-12-13: native CriSrSourceSj (0x849DF0) direct pull into aud2m_mix's L->ch[] buffers.
 * Skips translated 0x849DF0, skips 4 KB guest channel-set copy, runs SJ GetChunk / Put+Unget natively in C,
 * and NEON-converts format-1 int16 PCM directly to float. Returns 1 if handled natively, 0 to fall back. */
void *__remill_function_call(void *, uint32_t, void *);
uint32_t sa2v_sj_849df0_stats[4];   /* [0] native calls, [1] fallbacks, [2] first pre_cb, [3] first post_cb */
int sa2v_sj_pull_849df0(void *state, u8 *g, uint32_t src, float *const out[8], u8 fl[16],
                        uint32_t *out_act, uint32_t n_want, float rate) {
    const uint32_t fmt = R(g, src + 0x1Cu);
    const uint32_t nch = R(g, src + 0x24u);
    if (fmt > 1u || nch > 8u) { sa2v_sj_849df0_stats[1]++; return 0; }
    int cls[8];
    for (uint32_t ch = 0; ch < nch; ch++) {
        const uint32_t sj = R(g, src + 0x28u + 4u * ch);
        const int c0 = sj_class(g, sj, 0);
        if (!c0 || sj_class(g, sj, 1) != c0 || sj_class(g, sj, 2) != c0) { sa2v_sj_849df0_stats[1]++; return 0; }
        cls[ch] = c0;
    }
    u8 *s = (u8 *)state;
    const uint32_t esp0 = SR(s, J_ESP), ecx0 = SR(s, J_ECX);
    const uint32_t B = (esp0 - 0x180u) & ~15u;
    const uint32_t ck = B - 0x20u;
    /* minimal CriSrChannelSet header at B (pre_cb only reads B+0x48/0x4C) */
    memset(g + B, 0, 0x60u);
    W(g, B + 0x40u, 8u);
    W(g, B + 0x48u, n_want);
    { uint32_t rb; memcpy(&rb, &rate, 4); W(g, B + 0x4Cu, rb); }
    const uint32_t cb_obj = R(g, src + 0x50u);
    const uint32_t pre_cb = R(g, src + 0x48u);
    const uint32_t post_cb = R(g, src + 0x4Cu);
    if (pre_cb && !sa2v_sj_849df0_stats[2]) sa2v_sj_849df0_stats[2] = pre_cb;
    if (post_cb && !sa2v_sj_849df0_stats[3]) sa2v_sj_849df0_stats[3] = post_cb;
    if (pre_cb) {
        if (pre_cb == 0x0084AF90u && R(g, cb_obj + 0x3Cu) == 0u && (sa2v_audio_sjnat & 4)) {
            const uint32_t dec = R(g, cb_obj + 0x68u);
            const uint32_t vfn = dec ? R(g, R(g, dec) + 4u) : 0u;
            const uint32_t hcb = dec ? R(g, dec + 0x48u) : 1u;
            if (vfn == 0x00848DA0u && (hcb == 0u || hcb == 0x0084A0E0u)) {
                const uint32_t sp = ck - 0x10u;
                W(g, sp + 4u, R(g, B + 0x48u)); W(g, sp, 0x0084AFC4u);
                SW(s, J_ESP, sp); SW(s, J_ECX, dec);
                nat_848da0(s, g);
                SW(s, J_ESP, esp0); SW(s, J_ECX, ecx0);
                goto pre_done;
            }
        }
        const uint32_t sp = ck - 0x14u;
        W(g, sp + 8u, B); W(g, sp + 4u, cb_obj); W(g, sp, 0x00849E0Bu);
        SW(s, J_ESP, sp); SW(s, J_ECX, pre_cb);
        __remill_function_call(s, pre_cb, g);
        SW(s, J_ESP, esp0); SW(s, J_ECX, ecx0);
    }
pre_done:;
    const uint32_t elem = (fmt == 1u) ? 2u : 4u;
    const uint32_t want = R(g, B + 0x48u);
    uint32_t last_got = 0;
    r3 r = { 0, 0, 0 };
    const uint32_t cesp = ck - 0x40u;
    for (uint32_t ch = 0; ch < nch; ch++) {
        const uint32_t sj = R(g, src + 0x28u + 4u * ch);
        r.eax = sj; r.ecx = R(g, sj);
        sj_op(s, g, cls[ch], 0, cesp, sj, 1u, 0xFFFFFFFFu, ck, &r);
        const uint32_t len = R(g, ck + 4u);
        if (!len) {
            sj_split_put_unget(s, g, cesp, sj, ck, 0u, 0u, 1u, cls[ch], &r);
            fl[ch] = 0;
            continue;
        }
        uint32_t got = len / elem;
        if (got > want) got = want;
        last_got = got;
        const uint32_t bytes = got * elem;
        const uint32_t dptr = R(g, ck);
        float *dst = out[ch];
        if (dst && got) {
            if (fmt == 0u) {
                memcpy(dst, g + dptr, bytes);
            } else {
                const int16_t *sp16 = (const int16_t *)(const void *)(g + dptr);
                uint32_t i = 0;
#if defined(__ARM_NEON)
                for (; i + 4u <= got; i += 4u)
                    vst1q_f32(dst + i, vcvtq_f32_s32(vmovl_s16(vld1_s16(sp16 + i))));
#endif
                for (; i < got; i++) dst[i] = (float)sp16[i];
            }
        }
        sj_split_put_unget(s, g, cesp, sj, ck, bytes, 0u, 1u, cls[ch], &r);
        if (dst && got < want) memset(dst + got, 0, (size_t)(want - got) * 4u);
        if (bytes) fl[ch] = 1;
    }
    W(g, src + 0x54u, R(g, src + 0x54u) + last_got);
    *out_act = nch;
    if (post_cb) {
        if (post_cb == 0x0084B180u && R(g, cb_obj + 0x180u) != 8u && R(g, cb_obj + 0x72Cu) != 1u) {
            /* 0x84B180 -> 0x84AFD0 no-op fast path (steady-state playback) */
        } else {
            const uint32_t sp = ck - 0x10u;
            W(g, sp + 4u, cb_obj); W(g, sp, 0x00849FE5u);
            SW(s, J_ESP, sp); SW(s, J_EAX, post_cb);
            __remill_function_call(s, post_cb, g);
            SW(s, J_ESP, esp0); SW(s, J_ECX, ecx0);
        }
    }
    sa2v_sj_849df0_stats[0]++;
    return 1;
}
