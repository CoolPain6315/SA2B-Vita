/* sa2v_chunkpkt_hook.c: guest-side hook of the compact chunk-strip draw (stage 2c; helper H-D, 2026-10-28).
 * Defines sub_42e1e0; integration renames the native's DEFINITION line in sa2v_native_ninja2.c to cdx_42e1e0 (as
 * sa2v_chunkdraw.c does for 0x42BED0), so every call of 0x42E1E0 (from 0x42CAD0) reaches this function first.
 * sa2v_chunkpkt.h has the rules (K1-K5) and the table V rows.
 *
 * Modes (sa2v_chunkpkt_mode | CPK_ON when chunkdraw bit CDW_CHUNKPKT is set):
 *   off      -> cdx_42e1e0 (the native, unchanged): one load and a call more per strip list (~16 per frame).
 *   refused  -> cdx_42e1e0 (sa2v_cpk_build's reason counted).
 *   CPK_ON   -> the native's prologue, 0x41C790 (the cache lookup; returns 0 with its flag clear), the final values of
 *               everything the native's strip loop and its callees 0x41BCF0 / memcpy write in the globals and in this
 *               frame (F04 F08 F0C F10 F14 F00 EFC, [E+8], E-4, E-8, E-0Ch), the guest UP buffer NOT written, the pending
 *               compact draw set, 0x41C620 (-> 0x41C070 -> wrapper 0x867D60 -> COM: SetVertexDeclaration,
 *               DrawPrimitiveUP, SetStreamSource exactly as the guest issues them; the front end takes the pending draw
 *               and passes it to the backend as an indexed UP draw), the pending draw cleared, the native's epilogue.
 *               Not reproduced (dead): the stack below this frame that 0x41BCF0 / memcpy would have written (their
 *               frames are overwritten by 0x41C620's chain anyway), the registers memcpy leaves (0x41C070 overwrites
 *               EAX/ECX/EDX before reading them: F04 > 0 always here).
 *   CPK_ON|CPK_EXPAND (research): also writes the expanded bytes into the guest buffer (stream / memhash checks).
 *   CPK_VERIFY -> builds the compact form, runs the native, compares the guest buffer bytes, F0C and E-8 (counted).
 * Host research builds (-DSA2V_CPK_TIMING) also time the build against the native and print CHUNKDRAW CHUNKPKT lines. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_chunkpkt.h"
#include "../d3d9/sa2v_gfx_fill.h"
#include "sa2v_stripprof.h"
#include "sa2v_vtxjob.h"   /* deferred vertex jobs: the gather fill, sync before the native reads slots */
#include "sa2v_nce.h"
#include "sa2v_ncx.h"      /* NCE: static geometry for the flagged 0x42E750 strips */
int sa2v_d3d9_nce_draw_direct(const void *cd, uint32_t decl_addr, int set_decl);   /* sa2v_d3d9.c (nce_chain) */
int sa2v_d3d9_nce_draw_up_direct(const void *cd, uint32_t decl_addr, int set_decl);   /* sa2v_d3d9.c (nce_cup) */

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
gfn cdx_42e1e0, sub_41c790, sub_41c620;
extern int sa2v_chunkdraw_mode;
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
/* `call va` with ESP = esp before the call, as sa2v_native_ninja2.c's gcall_f */
static void gcall(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, gfn *f, uint32_t va) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    f(s, va, g);
    MARK(0x42E1E0u);
    get_regs(s, r);
}

#ifdef SA2V_CPK_TIMING
#include <time.h>
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static uint64_t t_build, t_native, t_on;
#define TSTART(v) const uint64_t v = now_ns()
#define TADD(acc, v) ((acc) += now_ns() - (v))
#else
#define TSTART(v) ((void)0)
#define TADD(acc, v) ((void)0)
#endif

int sa2v_chunkpkt_mode_now(void);
static int mode_now(void) { return sa2v_chunkpkt_mode_now(); }
int sa2v_chunkpkt_mode_now(void) {
    int m = sa2v_chunkpkt_mode;
    if (sa2v_chunkdraw_mode & (int)CDW_CHUNKPKT) m |= CPK_ON;
#if !defined(__arm__) && !defined(__vita__)
    static int env = -1;
    if (env < 0) { const char *e = getenv("SA2V_CHUNKPKT"); env = e ? atoi(e) : 0; }
    m |= env;
#endif
    return m;
}
#ifdef SA2V_CPK_TIMING
static void at_exit(void) { sa2v_chunkpkt_dump(NULL); }
#endif

static uint8_t *s_exp;   /* CPK_VERIFY: the expansion to compare (allocated on first use: diagnostic mode only) */

/* the native reads the vertex slots on this thread: no queued job may still write them (sa2v_vtxjob.h V2) */
/* neon26: synchronous zero-copy direct-to-UP-ring gather fill (when vtx_jobs is inline, e.g. Chao gardens).
 * Eliminates the s_vtx intermediate buffer + memcpy(up_dst, s_vtx) double copy (~439 MB in Neutral Garden!). */
typedef struct {
    const uint8_t *g;
    uint32_t varr, nvtx, kind;
    const uint16_t *slot;
    const float *uv;
} cpk_dfill_ctx;
static cpk_dfill_ctx s_dfill_c;
/* ov1203: OFF by default. neon26 turned this on unconditionally and it broke City Escape on Vita 1 (invisible snowboard, cars drawn black;
 * VERIFIED 2026-12-03: neon25b good, neon26 bad, neon27f + cpk_e750=0 good). run.cfg cpk_dfill=1 restores the neon26 behaviour for debugging. */
int sa2v_cpk_dfill;
static uint32_t cpk_dfill_post(const sa2v_gfx_fill *f, void *dst) {
    const cpk_dfill_ctx *c = (const cpk_dfill_ctx *)f->arg;
    sa2v_cpk_gather_to((uint8_t *)dst, c->g, c->varr, c->nvtx, c->slot, c->uv, c->kind);
    return 0u;
}
static const sa2v_gfx_fill s_dfill = { cpk_dfill_post, NULL, &s_dfill_c };
static inline const sa2v_gfx_fill *cpk_make_dfill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, uint32_t kind) {
    s_dfill_c.g = g; s_dfill_c.varr = varr; s_dfill_c.nvtx = nvtx; s_dfill_c.slot = slot; s_dfill_c.uv = uv; s_dfill_c.kind = kind;
    return &s_dfill;
}

static void *native_synced(void *state, uint32_t pc, void *memory) {
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    if (vj) vj->sync();
    return cdx_42e1e0(state, pc, memory);
}
static void *cpk_42e1e0(void *state, uint32_t pc, void *memory);
void (*sa2v_arb_strip_fn)(void *state, void *memory, int phase);   /* anim replay class B (sa2v_animreplay_b.c): set while a stock walk is recorded / verified; 0 entry, 1 exit of every strip call */
void *sub_42e1e0(void *state, uint32_t pc, void *memory) {
    void (*const f)(void *, void *, int) = sa2v_arb_strip_fn;
    if (__builtin_expect(f == NULL, 1)) return cpk_42e1e0(state, pc, memory);
    f(state, memory, 0);
    void *const ret = cpk_42e1e0(state, pc, memory);
    f(state, memory, 1);
    return ret;
}
static void *cpk_42e1e0(void *state, uint32_t pc, void *memory) {
    const int mode = mode_now();
    if (!mode) return native_synced(state, pc, memory);
#ifdef SA2V_STRIPPROF
    const uint64_t sp_h0 = SPR_NOW(); uint64_t sp_h1 = 0, sp_h2 = 0;
#endif
#ifdef SA2V_CPK_TIMING
    static int once; if (!once) { once = 1; atexit(at_exit); }
#endif
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    sa2v_cpk_in in = {0};   /* (kind / skip must be 0: 9531113f added them and left them uninitialised here, the build then refused ~90% of the draws as vertex size != 24) */
    in.list = rd32(s + N_EAX); in.uv16 = rd32(s + N_EBX) != 0;
    in.varr = rd32(g + E + 4); in.nstrip = rd32(g + E + 8) & 0x3FFFu;
    in.base = rd32(g + 0x01933EF8u); in.off = rd32(g + 0x01933F0Cu);
    const uint32_t fmt = rd32(g + (in.uv16 ? 0x0174F80Cu : 0x0174F810u));
    sa2v_cpk_draw d; sa2v_cpk_globals gl;
    sa2v_cpk_stats_g.calls++;
#ifdef SA2V_CPK_TIMING
    if (sa2v_cpk_stats_g.calls % 4000u == 0) sa2v_chunkpkt_dump(NULL);   /* the harness exits without atexit */
#endif
    TSTART(tb);
    ncx_ctx *const xc = mode == CPK_ON ? sa2v_ncx_top : NULL;   /* NCX (sa2v_ncx.h): this strip belongs to an engaged unflagged call of a rigid model */
    const int vjm = sa2v_vj_mode();
    extern int sa2v_vj_has_pending(void) __attribute__((weak));
    const int defer_elig = vjm == 1 && mode == CPK_ON && !(xc && xc->mode == NCX_VERIFY);
    const int defer = defer_elig && (!&sa2v_vj_has_pending || sa2v_vj_has_pending());   /* rv1214ac: only defer gather when transforms are actually in flight */
    const int sync_direct = sa2v_cpk_dfill && !defer && mode == CPK_ON && (!xc || xc->mode == NCX_SERVE);
    const int bdefer = defer || sync_direct;
    if (!defer_elig && vjm != 2) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); }   /* inline gather below (sync even if vjm==0 via garden_inline) */
    int x_fast = 0;
    if (xc && sa2v_ncx_fast) { NCE_T0(); x_fast = sa2v_ncx_fastmatch(xc, g, &in, rd32(g + fmt + 0x24u), &d, &gl); NCE_T1(69); }   /* ncx_fast: the draw and the guest values from the entry, no compact build */
    if ((xc && !x_fast) || defer_elig) sa2v_cpk_allow_small = 1;   /* NCX / 3D chunks: strips of <= 8 expanded vertices are built too (never 2D HUD) */
    const int why = x_fast ? 0 : sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl, bdefer);
    if (xc || defer_elig) sa2v_cpk_allow_small = 0;
    TADD(t_build, tb);
#ifdef SA2V_STRIPPROF
    sp_h1 = SPR_NOW();
#endif
    if (why) { sa2v_cpk_stats_g.refused[why]++; if (xc) sa2v_ncx_other_drawer(); return native_synced(state, pc, memory); }
    int x_try = x_fast;
    if (__builtin_expect(xc != NULL, 0) && !x_fast) {
        const int small = d.nexp <= 8u;
        xc->remat = 0;
        if (xc->mode == NCX_LEARN || xc->mode == NCX_VERIFY) sa2v_ncx_note(xc, g, &in, &d, &gl);
        if (xc->mode != NCX_LEARN) x_try = sa2v_ncx_match(xc, &in, &d);
        if (small) {   /* served only when the front end will take it (checked dry first); every other case is the stock native */
            int go = 0;
            if (x_try && xc->mode == NCX_SERVE) {
                const uint32_t w = rd32(g + 0x01A557C0u), decl = rd32(g + fmt + 0x1Cu); uint32_t xwhy = 0;
                go = w && decl && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u && sa2v_d3d9_ncx_draw_up(&d, decl, 0, NCX_M12(xc), 1, &xwhy);
                if (!go) sa2v_ncx_served(xc, 0, xwhy);
            } else if (x_try) { uint32_t xwhy = 0; sa2v_ncx_served(xc, sa2v_d3d9_ncx_draw_up(&d, rd32(g + fmt + 0x1Cu), 0, NCX_M12(xc), 1, &xwhy), xwhy); }   /* (verify: the dry result) */
            if (!go) return native_synced(state, pc, memory);
        }
        if (xc->remat) {   /* piece 2: the call's skipped slots were written just now (it left the engine): sync any Core 1 stmat before rebuilding */
            xc->remat = 0;
            if (!bdefer) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); }
            if (xc || defer_elig) sa2v_cpk_allow_small = 1;
            const int why2 = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl, bdefer);
            if (xc || defer_elig) sa2v_cpk_allow_small = 0;
            if (why2) { sa2v_cpk_stats_g.refused[why2]++; return native_synced(state, pc, memory); }
        }
    }
    if (defer && !d.vtx && !x_try) d.fill = sa2v_vj_gather_fill(g, in.varr, d.nvtx, d.slot, d.uv);   /* the job writes the bytes */
    else if (sync_direct && !d.vtx && !x_try && d.slot) d.fill = cpk_make_dfill(g, in.varr, d.nvtx, d.slot, d.uv, 0u);
    if (vjm == 2 && d.slot && d.vtx) sa2v_vj_gather_verify(g, in.varr, d.nvtx, d.slot, d.uv, d.vtx);
    sa2v_cpk_stats_g.built++; sa2v_cpk_stats_g.exp_verts += d.nexp; sa2v_cpk_stats_g.uniq_verts += d.nvtx;
    if (!(mode & CPK_ON)) {                    /* CPK_VERIFY: the native draws; compare what it wrote */
        TSTART(tn);
        void *ret = native_synced(state, pc, memory);
        TADD(t_native, tn);
        if (!s_exp) s_exp = malloc(SA2V_CPK_MAXV * SA2V_CPK_STRIDE);
        if (!s_exp) return ret;
        sa2v_cpk_expand(&d, s_exp);
        const int bytes_ok = memcmp(s_exp, g + in.base + gl.f08, d.nexp * SA2V_CPK_STRIDE) == 0;
        const int glob_ok = rd32(g + 0x01933F0Cu) == gl.f0c && rd32(g + E - 8) == gl.last_sv && rd32(g + E + 8) == 0 &&
                            rd32(g + E - 0x0C) == 0;
        if (bytes_ok && glob_ok) sa2v_cpk_stats_g.verify_ok++;
        else { if (!bytes_ok) sa2v_cpk_stats_g.verify_bad++; if (!glob_ok) sa2v_cpk_stats_g.verify_glob_bad++; }
        return ret;
    }
    /* CPK_ON: the native's prologue (sa2v_native_ninja2.c sub_42e1e0), then the strip loop's final effects */
    TSTART(to);
    MARK(0x42E1E0u);
    NCE_T0();   /* id 76 (NCX strips only): from here to the draw */
    regs r; get_regs(s, &r);
    wr32(g + E + 8, rd32(g + E + 8) & 0x3FFFu);
    wr32(g + E - 0x14, r.ebp); wr32(g + E - 0x18, r.esi); wr32(g + E - 0x1C, r.edi);
    r.esi = r.eax;
    wr32(g + E - 4, r.esi);
    if (r.ebx) { r.eax = fmt; wr32(g + 0x0174F7E8u, r.eax); }
    else { r.ecx = fmt; wr32(g + 0x0174F7E8u, r.ecx); }
    wr32(g + E - 0x20, r.esi);
    if (!g[0x01A5570Au]) r.eax = 0;   /* rv1214w: 0x41C790 with [1A5570A] == 0 is `je 41C892`: xor eax, ret */
    else gcall(s, g, &r, E - 0x20, 0x0042E216u, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {                            /* always (the flag was clear in sa2v_cpk_build); kept as the guest's test */
        wr32(g + 0x01933F14u, gl.f14); wr32(g + 0x01933F00u, gl.f00); wr32(g + 0x01933F10u, gl.f10);
        wr32(g + 0x01933F04u, gl.f04); wr32(g + 0x01933EFCu, gl.efc); wr32(g + 0x01933F08u, gl.f08);
        wr32(g + 0x01933F0Cu, gl.f0c);
        wr32(g + E - 8, gl.last_sv); wr32(g + E - 0x0C, 0); wr32(g + E + 8, 0);
        if ((mode & CPK_EXPAND) && d.vtx) sa2v_cpk_expand(&d, g + in.base + gl.f08);
        int up_direct = 0;
        if (__builtin_expect(x_try, 0)) NCE_T1(76);
        if (__builtin_expect(x_try, 0)) {   /* NCX: the strip from the static model-space block with the node matrix as the shader's world matrix; the guest chain's effects as nce_cup below */
            const uint32_t w = rd32(g + 0x01A557C0u); uint32_t xwhy = 0; int xd = 0;
            if (w && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u) {
                const uint32_t decl = rd32(g + fmt + 0x1Cu), cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
                if (decl) {
                    NCE_T0(); xd = sa2v_d3d9_ncx_draw_up(&d, decl, !cached, NCX_M12(xc), xc->mode == NCX_VERIFY, &xwhy); NCE_T1(32);
                    if (xd && xc->mode == NCX_SERVE) {
                        up_direct = 1;
                        wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0);
                        wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
                    }
                }
            }
            sa2v_ncx_served(xc, xd, xwhy);
#if !defined(__arm__) && !defined(__vita__)
            if (xd && xc->mode == NCX_VERIFY) { void sa2v_ncx_vsdump(const ncx_ctx *c, const sa2v_cpk_draw *d); sa2v_ncx_vsdump(xc, &d); }
#endif
            if (!up_direct) {   /* refused (or verify): the stock draw */
                d.gpu = 0; d.gbase = 0; d.gstart = 0;
                if (xc->remat || x_fast) {   /* (the slots were written late by the refusal, or ncx_fast skipped the build: sync Core 1 stmat if not deferred, then rebuild) */
                    if (xc->remat && !defer) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); }
                    xc->remat = 0;
                    sa2v_cpk_globals gl2;
                    sa2v_cpk_allow_small = 1;
                    const int why2 = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl2, defer);
                    sa2v_cpk_allow_small = 0;
                    if (why2) { d.vtx = NULL; d.nvtx = 0; }
                }
                if (defer && !d.vtx && d.nvtx) d.fill = sa2v_vj_gather_fill(g, in.varr, d.nvtx, d.slot, d.uv);
            }
        }
        if (!up_direct && sa2v_nce_cup == 1 && !g[0x01A5570Au]) {   /* nce_cup: the guest chain's effects without the guest code (the plain route only, as nce_chain for the 0x42E750 strips) */
            const uint32_t w = rd32(g + 0x01A557C0u);
            if (w && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u) {
                const uint32_t decl = rd32(g + fmt + 0x1Cu), cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
                if (decl) { NCE_T0(); up_direct = sa2v_d3d9_nce_draw_up_direct(&d, decl, !cached); NCE_T1(32); }
                if (up_direct) {
                    wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0);
                    wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
                }
            }
            sa2v_nce_note_cup(up_direct);
        }
        if (!up_direct) {
        NCE_T0();
        sa2v_chunkpkt_set_pending(&d);
        r.edi = 1; r.eax = SA2V_CPK_STRIDE; r.edx = fmt;
        r.ecx = rd32(g + E - 4);
        wr32(g + E - 0x20, r.ecx);
#ifdef SA2V_STRIPPROF
        sp_h2 = SPR_NOW();
#endif
        gcall(s, g, &r, E - 0x20, 0x0042E35Eu, sub_41c620, 0x0041C620u);
        sa2v_chunkpkt_clear_pending();
        NCE_T1(33);
        if (sa2v_nce_cup == 2 && !g[0x01A5570Au] && rd32(g + 0x01A557C0u)) {   /* verify: the stock chain's guest-visible effects equal what nce_cup=1 writes */
            const uint32_t w = rd32(g + 0x01A557C0u), decl = rd32(g + fmt + 0x1Cu);
            sa2v_nce_note_cup_cmp(rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0 && !rd32(g + 0x01933EFCu) && !rd32(g + 0x01933F00u) && !rd32(g + 0x01933F04u) && !rd32(g + 0x01933F08u) &&
                                  !rd32(g + 0x01933F10u) && !rd32(g + 0x01933F14u) && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u);
        }
        }
#ifdef SA2V_STRIPPROF
        { const uint64_t e_ = SPR_NOW(); SPR_ADD(30, e_ - sp_h2); SPR_ADD(29, sp_h2 - sp_h1); SPR_ADD(28, e_ - sp_h0 + 0); }
#endif
    }
    r.edi = rd32(g + E - 0x1C); r.esi = rd32(g + E - 0x18); r.ebp = rd32(g + E - 0x14);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    TADD(t_on, to);
    return memory;
}


/* ---- cpk_e750 (poly-pkt branch, 2026-11-07; run.cfg cpk_e750=0/1/2): the compact draw for 0x42E750, the position-only sibling of 0x42E1E0 ----
 * The same design as the 0x42E1E0 hook above with the 0x42E750 differences (sa2v_native_ninja2.c cdx_42e750; sa2v_strip750.h): 24-byte vertices {x y z (a signalling NaN
 * quieted as fld/fstp does), the dword at slot + 18h, u, v}, entries of 6 + 2 * skip bytes (skip = bits 14-15 of the count word), the vertex format [0x174F800] (EBX != 0) or
 * [0x174F804], frame cells E-10h (last y), E-0Ch (last v), E-14h (0) and E-8 (2 * skip). The topology cache, the join / winding / joint-slot rules and the pending-draw hand-off to
 * the front end are the shared ones (sa2v_chunkpkt.c, kind 1; stride 24 travels with the draw). Taken only when no chunk_merge state is pending for this call (it would skip the
 * flush), the slots are read after the vertex-job queue is idle (full sync), nothing else refuses (sa2v_cpk_build2: display-list cache flag, a strip already open, vertex size != 24,
 * more than 8 and at most 4096 expanded vertices, negative slot, zero count); a refusal runs the native unchanged.
 * 1 = on (3 = on and also write the expanded bytes into the guest buffer: research, host stream / memhash compare against 0). 2 = verify: the compact form is built, the native runs, and the expansion is compared with the bytes the native wrote (nexp * 24) plus F0C and the frame cells.
 * The result of the native is kept. CPKE750 line at exit. */
int sa2v_cpk_e750;
gfn cdx_42e750;
static void *sub_42e750_i(void *state, uint32_t pc, void *memory);
int sa2v_e750_cm_idle(void);
void sa2v_cpk_e750_dump(void (*sink)(const char *));
static struct { uint32_t calls, cm, refused[SA2V_CPK_R_N], on, verify_ok, verify_bad, verify_glob_bad; uint64_t verts; } e7;
static uint32_t e7_x87q(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
void *sub_42e750(void *state, uint32_t pc, void *memory) {
    NCE_T0();
    void *nce_r_ = sub_42e750_i(state, pc, memory);
    NCE_T1(1);
    return nce_r_;
}
static void *sub_42e750_i(void *state, uint32_t pc, void *memory) {
#if !defined(__arm__) && !defined(__vita__)
    { static int env = -1; if (env < 0) { const char *e = getenv("SA2V_CPK_E750"); env = e ? atoi(e) : 0; if (env) sa2v_cpk_e750 = env; } }   /* host harness: no run.cfg */
#endif
    const int key = sa2v_cpk_e750;
    if (__builtin_expect(!key, 1)) return cdx_42e750(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    e7.calls++;
#if !defined(__arm__) && !defined(__vita__)
    if ((e7.calls & 0x1FFu) == 0) { sa2v_cpk_e750_dump(NULL); { extern void sa2v_nce_time_line(void); sa2v_nce_time_line(); } }   /* the harness leaves with _exit */
#endif
#if !defined(__arm__) && !defined(__vita__)
    { static int pr = -1; if (pr < 0) pr = getenv("SA2V_NCX_PROBE750") != NULL;
      if (pr && sa2v_ncx_top) { int sa2v_d3d9_ncx_probe(uint32_t *o, float *c140); const uint8_t *sa2v_d3d9_ncx_probe_prog(int ps, uint32_t *len);
        uint32_t o[8] = {0}; float c[4] = {0}; static uint32_t seen[64][8]; static unsigned ns, cnt[64];
        if (sa2v_d3d9_ncx_probe(o, c)) { o[7] = c[0] >= 2.0f; unsigned k; for (k = 0; k < ns; k++) if (!memcmp(seen[k], o, sizeof o)) break;
          if (k == ns && ns < 64) { memcpy(seen[ns++], o, sizeof o); fprintf(stderr, "NCXP750 new: vs len %u fnv %08x | ps len %u fnv %08x class %u | c0-3 ident %u c12-14 ident %u | c140 %g %g %g %g | fmt vsize %u uv16 %u\n", o[0], o[1], o[2], o[3], o[4], o[5], o[6], (double)c[0], (double)c[1], (double)c[2], (double)c[3], rd32(g + rd32(g + (rd32(s + N_EBX) ? 0x0174F800u : 0x0174F804u)) + 0x24u), rd32(s + N_EBX) != 0);
            for (int ps = 0; ps < 2; ps++) { uint32_t len = 0; const uint8_t *b = sa2v_d3d9_ncx_probe_prog(ps, &len); char nm[64]; snprintf(nm, sizeof nm, "prog_%s_%08x.bin", ps ? "ps" : "vs", o[ps ? 3 : 1]); FILE *f = b ? fopen(nm, "wb") : NULL; if (f) { fwrite(b, 1, len, f); fclose(f); } } }
          if (k < 64) cnt[k]++; if (!(e7.calls & 0x3FFu)) { for (unsigned i = 0; i < ns; i++) fprintf(stderr, "NCXP750 tuple %u count %u\n", i, cnt[i]); } } } }
#endif
    NCE_T0();   /* id 54: entry .. the serve decision (the hook's own glue before the draw; id 1 minus this = the rest) */
    nce_ctx *nc = sa2v_nce_top;   /* NCE (sa2v_nce.h): NULL unless this call belongs to an engaged 0x42D500 call */
    ncx_ctx *const xc = (!nc && key == 1 && sa2v_ncx_top && sa2v_ncx_top->k750) ? sa2v_ncx_top : NULL;   /* NCX ncx_t23 (sa2v_ncx.h): this strip belongs to an engaged unflagged call of a rigid type-23h model */
    if (__builtin_expect(sa2v_ncx_top != NULL, 0) && !xc) sa2v_ncx_other_drawer();   /* (any other key: the engaged call leaves the engine) */
    if (!sa2v_e750_cm_idle()) {
        e7.cm++;
        if (xc) sa2v_ncx_other_drawer();
        if (nc) { if (nc->mode == NCE_BUILD) nc->failed = 1; else if (nc->mode == NCE_SERVE) { sa2v_nce_vp_flush(state, memory, rd32(s + N_ESP) - 0x40u); nc->mode = NCE_FALLBACK; sa2v_nce_note_fallback_strip(); } }
        return cdx_42e750(state, pc, memory);
    }
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t cw = rd32(g + E + 8), list = r.ecx, uv16 = r.ebx != 0, skip = (cw >> 14) & 3u;
    const uint32_t fmt = rd32(g + (uv16 ? 0x0174F800u : 0x0174F804u));
    sa2v_cpk_in in = {0};
    in.list = list; in.nstrip = cw & 0x3FFFu; in.varr = rd32(g + E + 4); in.uv16 = uv16;
    in.base = rd32(g + 0x01933EF8u); in.off = rd32(g + 0x01933F0Cu); in.kind = 1; in.skip = skip;
    sa2v_cpk_draw d; sa2v_cpk_globals gl;
    uint32_t last_py = 0;
    int served = 0, x_try = 0;
    if (__builtin_expect(nc != NULL, 0) && nc->mode == NCE_SERVE) {
        int nce_ok_ = 0;
        if (!g[0x01A5570Au] && !rd32(g + 0x01933F04u) && rd32(g + fmt + 0x24u) == 24u) { NCE_T0(); nce_ok_ = sa2v_nce_strip(nc, list, cw, uv16, in.varr, in.base, in.off, &d, &gl, &last_py); NCE_T1(31); }
        if (nce_ok_) {
            served = 1;
            if (nc->verify) {   /* nce=3: the stock geometry is rebuilt (the skipped vertex pass first) and compared with the entry before the static draw */
                sa2v_nce_vp_flush(state, memory, E - 0x40u);
                sa2v_cpk_draw d2; sa2v_cpk_globals gl2; sa2v_cpk_allow_small = 1;
                const int why2 = sa2v_cpk_build2(g, &in, 24u, &d2, &gl2, 0);
                sa2v_cpk_allow_small = 0;
                if (!why2) sa2v_nce_cmp(nc, list, cw, uv16, in.varr, in.off, &d2, &gl2, e7_x87q(rd32(g + in.varr + (gl2.last_slot << 5) + 4u)));
            }
        } else {   /* anything the entry cannot answer for: the stock vertex pass runs now, the rest of this call is stock */
            sa2v_nce_vp_flush(state, memory, E - 0x40u); nc->mode = NCE_FALLBACK; sa2v_nce_note_fallback_strip();
            nc = NULL;
        }
    }
    NCE_T1(54);
    int e7_vj = 0;
    if (!served) {
        extern int sa2v_shd_job __attribute__((weak));
        extern int sa2v_vj_has_pending(void) __attribute__((weak));
        const int nce_small = nc && (nc->mode == NCE_BUILD || nc->mode == NCE_SHADOW);
        const int e7_elig = (&sa2v_shd_job && sa2v_shd_job && key == 1 && !nce_small && (!xc || xc->mode == NCX_SERVE) && sa2v_vj_mode() == 1);
        e7_vj = e7_elig && (!&sa2v_vj_has_pending || sa2v_vj_has_pending());
        if (!e7_elig) { NCE_T0(); const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); NCE_T1(36); }   /* (if e7_elig && !e7_vj, queue is already empty) */
        const int e7_direct = !e7_vj && sa2v_cpk_dfill && (key == 1) && !nc && !(xc && xc->mode == NCX_VERIFY);   /* (verify compares the CPU-transformed bytes: built inline) */
        if (nce_small || xc || e7_elig) sa2v_cpk_allow_small = 1;   /* (NCX / 3D e750: strips of <= 8 expanded vertices are built too) */
        NCE_T0();
        const int why = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl, e7_vj || e7_direct);
        NCE_T1(34);
        if (nce_small || xc || e7_elig) sa2v_cpk_allow_small = 0;
        if (why) { if (e7_vj) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); } e7.refused[why]++; if (nc && nc->mode == NCE_BUILD) sa2v_nce_build_fail(nc); if (xc) sa2v_ncx_other_drawer(); return cdx_42e750(state, pc, memory); }
        if (__builtin_expect(xc != NULL, 0)) {   /* as the 0x42E1E0 hook: learn / verify note the strip, serve / verify match it against the entry */
            const int small = d.nexp <= 8u;
            if (xc->mode == NCX_LEARN || xc->mode == NCX_VERIFY) sa2v_ncx_note(xc, g, &in, &d, &gl);
            if (xc->mode != NCX_LEARN) x_try = sa2v_ncx_match(xc, &in, &d);
            if (small) {   /* served only when the front end will take it (checked dry first); every other case is the stock native */
                int go = 0;
                const uint32_t w = rd32(g + 0x01A557C0u), decl = rd32(g + fmt + 0x1Cu); uint32_t xwhy = 0;
                if (x_try && xc->mode == NCX_SERVE) {
                    go = !g[0x01A5570Au] && w && decl && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u && sa2v_d3d9_ncx_draw_up(&d, decl, 0, NCX_M12(xc), 1, &xwhy);
                    if (!go) sa2v_ncx_served(xc, 0, xwhy);
                } else if (x_try) sa2v_ncx_served(xc, sa2v_d3d9_ncx_draw_up(&d, decl, 0, NCX_M12(xc), 1, &xwhy), xwhy);   /* (verify: the dry result) */
                if (!go) { if (e7_vj) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); } return cdx_42e750(state, pc, memory); }
            }
        }
        if (e7_vj && !d.vtx && d.slot && !x_try) d.fill = sa2v_vj_gather24c_fill(g, in.varr, d.nvtx, d.slot, d.uv);
        else if (e7_direct && !d.vtx && d.slot && !x_try) d.fill = cpk_make_dfill(g, in.varr, d.nvtx, d.slot, d.uv, 1u);
        last_py = e7_vj ? 0u : e7_x87q(rd32(g + in.varr + (gl.last_slot << 5) + 4u));
        if (nc) {
            if (nc->mode == NCE_BUILD) sa2v_nce_build_note(nc, g, list, cw, uv16, in.varr, &d, &gl, last_py);
            else if (nc->mode == NCE_SHADOW) sa2v_nce_shadow_cmp(nc, list, cw, uv16, in.varr, &d, &gl, last_py);
        }
    }
    e7.verts += d.nexp;
    if (key == 2 && !served) {
        void *ret = cdx_42e750(state, pc, memory);
        if (!s_exp) s_exp = malloc(SA2V_CPK_MAXV * SA2V_CPK_STRIDE);
        if (!s_exp) return ret;
        sa2v_cpk_expand(&d, s_exp);
        const int bytes_ok = memcmp(s_exp, g + in.base + gl.f08, d.nexp * 24u) == 0;
        const int glob_ok = rd32(g + 0x01933F0Cu) == gl.f0c && rd32(g + E - 0x0C) == gl.last_sv && rd32(g + E - 0x10) == last_py && rd32(g + E + 8) == 0 && rd32(g + E - 0x14) == 0;
        if (bytes_ok && glob_ok) e7.verify_ok++; else { if (!bytes_ok) e7.verify_bad++; if (!glob_ok) e7.verify_glob_bad++; }
        return ret;
    }
    MARK(0x42E750u);
    wr32(g + E - 0x1C, r.ebp); wr32(g + E - 0x20, r.esi); wr32(g + E - 0x24, r.edi);
    r.edi = skip; r.eax = cw & 0x3FFFu; r.esi = r.ecx;
    wr32(g + E - 4, r.esi); wr32(g + E + 8, r.eax);
    if (r.ebx) { r.eax = fmt; wr32(g + 0x0174F7E8u, r.eax); } else { r.ecx = fmt; wr32(g + 0x0174F7E8u, r.ecx); }
    wr32(g + E - 0x28, r.esi);
    if (!g[0x01A5570Au]) r.eax = 0;   /* rv1214w: 0x41C790 with no display-list cache ([1A5570A] == 0) is `je 41C892`: pops, xor eax, ret = eax 0, every other register unchanged (disassembled) */
    else gcall(s, g, &r, E - 0x28, 0x0042E793u, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {
        wr32(g + E - 8, skip + skip);
        wr32(g + 0x01933F14u, gl.f14); wr32(g + 0x01933F00u, gl.f00); wr32(g + 0x01933F10u, gl.f10);
        wr32(g + 0x01933F04u, gl.f04); wr32(g + 0x01933EFCu, gl.efc); wr32(g + 0x01933F08u, gl.f08);
        wr32(g + 0x01933F0Cu, gl.f0c);
        wr32(g + E - 0x10, last_py); wr32(g + E - 0x0C, gl.last_sv); wr32(g + E - 0x14, 0); wr32(g + E + 8, 0);
        if (key == 3 && served) {   /* host research: the recorder wants the guest's expanded bytes (needs the kept copy: SA2V_NCE_KEEP=1) */
            if (sa2v_cpk_scratch()) { sa2v_nce_expand_kept(sa2v_nce_top, sa2v_cpk_scratch()); memcpy(g + in.base + gl.f08, sa2v_cpk_scratch(), d.nexp * 24u); }
        } else if (key == 3 && d.vtx) sa2v_cpk_expand(&d, g + in.base + gl.f08);   /* research: also write the expanded bytes (host stream + memhash compare against key 0) */
        if (served) sa2v_nce_group_end(sa2v_nce_top);
#if !defined(__arm__) && !defined(__vita__)
        if (served) { extern void sa2v_nce_inst_strip(void); sa2v_nce_inst_strip(); }
#endif
        e7.on++;
        int direct = 0;
        if (served && sa2v_nce_chain == 1 && key == 1) {   /* nce_chain: the guest chain's effects without the guest code (see sa2v_nce.h); only the plain route: no display-list cache, wrapper draw native, no hook of ours */
            const uint32_t w = rd32(g + 0x01A557C0u);
            if (!g[0x01A5570Au] && w && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u) {
                const uint32_t decl = rd32(g + fmt + 0x1Cu), cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
                int dd_ = 0;
                if (decl) { NCE_T0(); dd_ = sa2v_d3d9_nce_draw_direct(&d, decl, !cached); NCE_T1(32); }
                if (dd_) {
                    wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0);
                    wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
                    direct = 1;
                }
            }
            sa2v_nce_note_chain(direct);
        }
        if (__builtin_expect(x_try, 0)) {   /* NCX: the strip from the static model-space block with the node matrix as the shader's world matrix; the guest chain's effects as nce_chain above */
            const uint32_t w = rd32(g + 0x01A557C0u); uint32_t xwhy = 0; int xd = 0;
            if (!g[0x01A5570Au] && w && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u) {
                const uint32_t decl = rd32(g + fmt + 0x1Cu), cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
                if (decl) {
                    NCE_T0(); xd = sa2v_d3d9_ncx_draw_up(&d, decl, !cached, NCX_M12(xc), xc->mode == NCX_VERIFY, &xwhy); NCE_T1(32);
                    if (xd && xc->mode == NCX_SERVE) {
                        direct = 1;
                        wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0);
                        wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
                    }
                }
            }
            sa2v_ncx_served(xc, xd, xwhy);
#if !defined(__arm__) && !defined(__vita__)
            if (xd && xc->mode == NCX_VERIFY) { void sa2v_ncx_vsdump(const ncx_ctx *c, const sa2v_cpk_draw *d); sa2v_ncx_vsdump(xc, &d); }
#endif
            if (!direct) {   /* refused (or verify): the stock draw of the compact form */
                d.gpu = 0; d.gbase = 0; d.gstart = 0;
                if (!d.vtx && d.slot) d.fill = e7_vj ? sa2v_vj_gather24c_fill(g, in.varr, d.nvtx, d.slot, d.uv) : cpk_make_dfill(g, in.varr, d.nvtx, d.slot, d.uv, 1u);
            }
        }
        const int cv = served && sa2v_nce_chain == 2 && key == 1 && !g[0x01A5570Au] && rd32(g + 0x01A557C0u);   /* nce_chain=2: the stock chain runs; its guest-visible effects are compared with what nce_chain=1 writes */
        if (!direct) {
            NCE_T0();
            sa2v_chunkpkt_set_pending(&d);
            r.edi = 1; r.eax = 24; r.edx = fmt;
            r.ecx = rd32(g + E - 4);
            wr32(g + E - 0x28, r.ecx);
            gcall(s, g, &r, E - 0x28, 0x0042E902u, sub_41c620, 0x0041C620u);
            sa2v_chunkpkt_clear_pending();
            NCE_T1(33);
        }
        if (cv) {
            const uint32_t w = rd32(g + 0x01A557C0u), decl = rd32(g + fmt + 0x1Cu);
            const int ok = rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0 && !rd32(g + 0x01933EFCu) && !rd32(g + 0x01933F00u) && !rd32(g + 0x01933F04u) && !rd32(g + 0x01933F08u) &&
                           !rd32(g + 0x01933F10u) && !rd32(g + 0x01933F14u) && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u;
            sa2v_nce_note_chain_cmp(ok);
        }
        if (served) sa2v_nce_group_done(sa2v_nce_top);
    }
    r.edi = rd32(g + E - 0x24); r.esi = rd32(g + E - 0x20); r.ebp = rd32(g + E - 0x1C);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}
void sa2v_cpk_e750_dump(void (*sink)(const char *)) {
    char line[640]; int k = 0;
#define P(...) (k += snprintf(line + k, sizeof line - (unsigned)k, __VA_ARGS__))
    P("CPKE750 key %d: calls %u compact %u (%llu vertices) chunk_merge-pending %u verify ok %u bad %u glob_bad %u | refused", sa2v_cpk_e750, e7.calls, e7.on, (unsigned long long)e7.verts, e7.cm,
      e7.verify_ok, e7.verify_bad, e7.verify_glob_bad);
    for (int i = 1; i < SA2V_CPK_R_N; i++) P(" %u", e7.refused[i]);
    P(" | shared cache (kinds 0 and 1): hit %u miss %u arena flushes %u, arena high water %u B | front end took %u lost %u", sa2v_cpk_stats_g.cache_hit, sa2v_cpk_stats_g.cache_miss, sa2v_cpk_stats_g.cache_flush, sa2v_cpk_stats_g.arena_hiwater, sa2v_cpk_stats_g.taken, sa2v_cpk_stats_g.lost);
#undef P
    if (sink) sink(line);
#if !defined(__arm__) && !defined(__vita__)
    else fprintf(stderr, "%s\n", line);
#endif
}

/* one line per call; sink NULL = stderr (host). The Vita's main.c can pass its log sink at exit. */
void sa2v_chunkpkt_dump(void (*sink)(const char *)) {
    char line[512];
    const sa2v_cpk_stats *t = &sa2v_cpk_stats_g;
    int k = 0;
#define P(...) (k += snprintf(line + k, sizeof line - (unsigned)k, __VA_ARGS__))
    P("CHUNKDRAW CHUNKPKT calls %u built %u taken %u lost %u take_check ok %u bad %u verify ok %u bad %u glob_bad %u | expanded %llu unique %llu | refused",
      t->calls, t->built, t->taken, t->lost, t->take_ok, t->take_bad, t->verify_ok, t->verify_bad, t->verify_glob_bad,
      (unsigned long long)t->exp_verts, (unsigned long long)t->uniq_verts);
    for (int i = 1; i < SA2V_CPK_R_N; i++) P(" %u", t->refused[i]);
#ifdef SA2V_CPK_TIMING
    P(" | cache hit %u miss %u flush %u | max_exp %u arena %u", t->cache_hit, t->cache_miss, t->cache_flush, t->max_exp, t->arena_hiwater);
    P(" | host ns build %llu native %llu on %llu", (unsigned long long)t_build, (unsigned long long)t_native, (unsigned long long)t_on);
#endif
#undef P
    if (sink) sink(line);
#ifdef SA2V_CPK_TIMING
    else fprintf(stderr, "%s\n", line);
#endif
}
