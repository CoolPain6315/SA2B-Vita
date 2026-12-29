/* sa2v_moviediag.c: movie diagnostics (branch video-fix; cmake -DSA2V_MOVIE_DIAG=ON, run.cfg movie_diag=1; diagnostic build only).
 * Wraps (ld --wrap=sub_<va>) the guest entry points the game's movie class (0x860xxx-0x861xxx) calls in the CRI MWPLY library, the movie open
 * 0x5F8A90 (file name in ECX, width / height as stack args) and the Bonus Video starter 0x40B300, plus the two native Sofdec kernels (colour
 * conversion 0x809420 on the main thread, IDCT 0x80D160 on the decoder thread). Per entry: calls, total and maximum time, how many returned 0 /
 * non-zero / negative. Output: MOVIEDIAG line (per second, deltas) and MOVIEOPEN lines (each 0x5F8A90 call: file, size). The wrappers change
 * nothing (they call the original with the same state); timing = two clock reads per call. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_plat.h"

int sa2v_moviediag_on;
extern int sa2v_movie_native_on;
void *sa2v_mn_hook(uint32_t va, void *s, void *g, int *handled);   /* sa2v_movienative.c */
char sa2v_movie_override[16];   /* run.cfg movie_override=e0428_m.sfd: the boot intro's open (op360*.sfd) plays this 11-character file instead (test aid) */
#define MD_LIST \
    X(7e02c0) X(7def50) X(7e0a70) X(7e0eb0) X(7e0f60) X(7e0ff0) X(7e1340) X(7e1f80) X(7e2560) X(7e25e0) X(7e2660) X(7e26b0) X(7e2780) X(7e2df0) \
    X(5f8a90) X(40b300) X(809420) X(80d160)
enum {
#define X(v) MD_##v,
    MD_LIST
#undef X
    MD_N };
static const uint32_t md_va[MD_N] = {
#define X(v) 0x##v,
    MD_LIST
#undef X
};
typedef struct { uint32_t calls, ret0, retnz, retneg; uint64_t us; uint32_t maxus; } md_t;
#define X(v) static const uint32_t md_va_of_##v = 0x##v;
MD_LIST
#undef X
static md_t md[MD_N], md_prev[MD_N];
static uint32_t md_open_n, md_get_ply, md_get_h, md_get_deliv, md_get_drop, md_get_calls_nz;
static char md_open_name[8][48]; static uint32_t md_open_w[8], md_open_h[8];
static uint32_t md_first_args[MD_N][4];

/* (a call the native player handles is timed too: it was recorded as 0 ms, so the start call with its hardware-decoder set-up was never measured) */
static inline void rec(int i, uint64_t dt, uint32_t eax) {
    md_t *m = &md[i];
    __atomic_add_fetch(&m->calls, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&m->us, dt, __ATOMIC_RELAXED);
    if (dt > m->maxus) m->maxus = (uint32_t)dt;
    if (!eax) m->ret0++; else if ((int32_t)eax < 0) m->retneg++; else m->retnz++;
}
#define X(v) \
    void *__real_sub_##v(void *, uint32_t, void *); \
    void *__wrap_sub_##v(void *s, uint32_t pc, void *g) { \
        if (__builtin_expect(!sa2v_moviediag_on && !sa2v_movie_native_on, 1)) return __real_sub_##v(s, pc, g); \
        const uint32_t esp = gc_rd32((uint8_t *)s + GC_ESP); \
        if (sa2v_movie_native_on) { int hd = 0; const uint64_t tn0 = sa2v_plat_mono_us(); void *rn = sa2v_mn_hook(md_va_of_##v, s, g, &hd); \
            if (hd) { rec(MD_##v, sa2v_plat_mono_us() - tn0, gc_rd32((uint8_t *)s + GC_EAX)); return rn; } } \
        if (!sa2v_moviediag_on) return __real_sub_##v(s, pc, g); \
        if (!md[MD_##v].calls) for (int k = 0; k < 4; k++) md_first_args[MD_##v][k] = gc_rd32((uint8_t *)g + esp + 4u + 4u * (unsigned)k); \
        if (MD_##v == MD_5f8a90 && sa2v_movie_override[0]) { \
            const uint32_t f0 = gc_rd32((uint8_t *)s + GC_ECX); char *gn = (char *)((uint8_t *)g) + f0; \
            if (!strncmp(gn, "op360", 5) && strlen(gn) == strlen(sa2v_movie_override)) memcpy(gn, sa2v_movie_override, strlen(sa2v_movie_override) + 1); \
        } \
        if (MD_##v == MD_5f8a90 && md_open_n < 8) { \
            const uint32_t f = gc_rd32((uint8_t *)s + GC_ECX); char *d = md_open_name[md_open_n]; \
            for (int k = 0; k < 47; k++) { d[k] = (char)((uint8_t *)g)[f + (unsigned)k]; if (!d[k]) break; } d[47] = 0; \
            md_open_w[md_open_n] = gc_rd32((uint8_t *)g + esp + 4u); md_open_h[md_open_n] = gc_rd32((uint8_t *)g + esp + 8u); md_open_n++; \
        } \
        const uint64_t t0 = sa2v_plat_mono_us(); \
        void *r = __real_sub_##v(s, pc, g); \
        const uint64_t dt = sa2v_plat_mono_us() - t0; \
        const uint32_t eax = gc_rd32((uint8_t *)s + GC_EAX); \
        rec(MD_##v, dt, eax); \
        if (MD_##v == MD_7e1f80) {   /* mwPlyGetFrm: the handle's delivered / dropped counters (+0xA0 / +0xA8, as FMVSYNC reads them) */ \
            const uint32_t ply = gc_rd32((uint8_t *)g + esp + 4u); \
            if (ply > 0x10000u && ply < 0x0A000000u - 0x100u) { const uint32_t h = gc_rd32((uint8_t *)g + ply + 0x6C); md_get_ply = ply; md_get_h = h; \
                if (h > 0x10000u && h < 0x0A000000u - 0x100u) { md_get_deliv = gc_rd32((uint8_t *)g + h + 0xA0); md_get_drop = gc_rd32((uint8_t *)g + h + 0xA8); } } \
            if (eax) md_get_calls_nz++; \
        } \
        return r; \
    }
MD_LIST
#undef X

/* one line per call of this function (the app's tick thread calls it once a second): per-entry deltas since the last line */
int sa2v_moviediag_line(char *b, int size) {
    int o = 0; unsigned active = 0; static uint32_t last_open;
    for (int i = 0; i < MD_N; i++) if (md[i].calls != md_prev[i].calls) active++;
    if (!active && md_open_n == last_open) return 0;
#define P(...) do { if (o < size - 1) o += snprintf(b + o, (size_t)(size - o), __VA_ARGS__); } while (0)
    P("MOVIEDIAG");
    for (int i = 0; i < MD_N; i++) {
        const md_t *m = &md[i], *p = &md_prev[i];
        const uint32_t dc = m->calls - p->calls; if (!dc) continue;
        P(" | %06x n %u ms %.2f max %.2f ret0 %u nz %u neg %u", md_va[i], dc, (double)(m->us - p->us) / 1000.0, m->maxus / 1000.0, m->ret0 - p->ret0, m->retnz - p->retnz, m->retneg - p->retneg);
    }
    P(" | GetFrm ply %08x handle %08x delivered %u dropped %u frames-returned %u", md_get_ply, md_get_h, md_get_deliv, md_get_drop, md_get_calls_nz);
    for (uint32_t k = last_open; k < md_open_n && k < 8; k++) P(" | OPEN#%u '%s' %ux%u", k, md_open_name[k], md_open_w[k], md_open_h[k]);
    last_open = md_open_n;
#undef P
    memcpy(md_prev, md, sizeof md);
    for (int i = 0; i < MD_N; i++) md[i].maxus = 0;
    return o;
}
