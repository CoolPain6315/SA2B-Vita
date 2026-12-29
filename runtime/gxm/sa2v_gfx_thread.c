/* GXM submission thread (design: sa2v_gfx_thread.h). Plain C99 + GCC/Clang __atomic builtins; threads and semaphores
 * through runtime/platform (pthreads on the Mac, sceKernel on the Vita). */
#include "sa2v_gfx_thread.h"
#include "../d3d9/sa2v_fet.h"
#include "sa2v_pkt_apply.h"
#include "sa2v_plat.h"
#include "sa2v_pace.h"
#include "sa2v_nce.h"   /* NCE section timers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#ifdef __vita__
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#else
#include <time.h>
#endif

volatile uint32_t sa2v_gfx_thread_fn;
/* TEST ONLY (run.cfg diag_nod3d; runtime/d3d9/sa2v_d3d9.c holds the strong definition, this weak one lets tests that do not link the
 * front end link too, also on Mach-O where an undefined weak reference does not):
 *   1, 2 = draw submissions are dropped in the wrappers below before anything is recorded (no lock, no delta, no copy);
 *   3    = decomposition arm: everything is recorded and the worker applies every state delta as usual, but it never calls the inner
 *          backend's draw / draw_up / draw_packet / draw_up_fill (a deferred vertex job is still waited for: it writes into the record).
 *          Main-thread cost = the full wrapper with the GXM worker and the GPU idle, so arm 3 - arm 1 = what the wrapper costs the main
 *          thread and arm 0 - arm 3 = what the running worker / GPU cost it (shared L2 and DRAM). Boot-time only: the backend's
 *          incremental constant staging would miss the skipped draws after a live switch back. */
int sa2v_diag_nod3d __attribute__((weak));
/* frame pacing (sa2v_pace.h): the game thread's per-frame mailbox rides with the Present record to the worker (indexed by the
 * Present's sequence number; stored before the record is committed, so the worker never sees the record first) */
static uint32_t pq_n[16], pq_t[16], pq_s[16];
/* the profiler marker is a plain word on the Vita (relaxed store = str); atomic so several test instances may share it */
#define PHASE(v) __atomic_store_n(&sa2v_gfx_thread_fn, (v), __ATOMIC_RELAXED)

void sa2v_gfx_thread_cfg_default(sa2v_gfx_thread_cfg *c) {
    memset(c, 0, sizeof *c);
    c->ring_kb = 1024; c->core = 2; c->stack_kb = 512; c->batch = 32; c->spin = 2000; c->frames_ahead = 1;
}

/* ----------------------------------------------------------------------------------------- state delta codec */
#define FULL_BIT 0x80000000u
#define BITS(m, i) for (uint32_t _m = (m), i; _m && ((i = (uint32_t)__builtin_ctz(_m)), 1); _m &= _m - 1u)

uint32_t sa2v_gfx_delta_enc(const sa2v_gfx_state *s, int full, uint32_t *out) {
    uint32_t *o = out;
    const uint32_t c = s->dirty;
    if (full) {
        *o++ = FULL_BIT | (c & ~FULL_BIT);
        memcpy(o, s, sizeof *s); o += (sizeof *s + 3u) / 4u;
        return (uint32_t)(o - out) * 4u;
    }
    *o++ = c & ~FULL_BIT;
    if (c & SA2V_DIRTY_TARGETS)  { memcpy(o, s->rt, sizeof s->rt); o += SA2V_GFX_RTS; *o++ = s->ds; }
    if (c & SA2V_DIRTY_VIEWPORT) { memcpy(o, &s->vp, sizeof s->vp); o += sizeof s->vp / 4u; }
    if (c & SA2V_DIRTY_SCISSOR)  { memcpy(o, &s->scissor, sizeof s->scissor); o += sizeof s->scissor / 4u; }
    if (c & SA2V_DIRTY_DECL)     { *o++ = s->decl; *o++ = s->fvf; }
    if (c & SA2V_DIRTY_VS)       *o++ = s->vs;
    if (c & SA2V_DIRTY_PS)       *o++ = s->ps;
    if (c & SA2V_DIRTY_INDICES)  *o++ = s->indices;
    if (c & SA2V_DIRTY_STREAMS)  { *o++ = s->stream_dirty; BITS(s->stream_dirty, i) { memcpy(o, &s->stream[i], 16); o += 4; } }
    if (c & SA2V_DIRTY_TEXTURES) { *o++ = s->tex_dirty; BITS(s->tex_dirty, i) *o++ = s->tex[i]; }
    if (c & SA2V_DIRTY_RS) {
        memcpy(o, s->rs_dirty, sizeof s->rs_dirty); o += SA2V_GFX_RS / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_RS / 32u; w++) BITS(s->rs_dirty[w], b) *o++ = s->rs[32u * w + b];
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        memcpy(o, s->ss_dirty, sizeof s->ss_dirty); o += sizeof s->ss_dirty / 4u;
        for (uint32_t i = 0; i < SA2V_GFX_SAMPLERS; i++) BITS(s->ss_dirty[i], b) *o++ = s->ss[i][b];
    }
    if (c & SA2V_DIRTY_VSF) {
        memcpy(o, s->vsf_dirty, sizeof s->vsf_dirty); o += SA2V_GFX_VS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_VS_F / 32u; w++) BITS(s->vsf_dirty[w], b) { memcpy(o, s->vsf[32u * w + b], 16); o += 4; }
    }
    if (c & SA2V_DIRTY_PSF) {
        memcpy(o, s->psf_dirty, sizeof s->psf_dirty); o += SA2V_GFX_PS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_PS_F / 32u; w++) BITS(s->psf_dirty[w], b) { memcpy(o, s->psf[32u * w + b], 16); o += 4; }
    }
    if (c & SA2V_DIRTY_INTBOOL) {
        *o++ = (uint32_t)s->vsi_dirty | (uint32_t)s->psi_dirty << 16; *o++ = (uint32_t)s->vsb_dirty | (uint32_t)s->psb_dirty << 16;
        BITS(s->vsi_dirty, i) { memcpy(o, s->vsi[i], 16); o += 4; }
        BITS(s->psi_dirty, i) { memcpy(o, s->psi[i], 16); o += 4; }
        BITS(s->vsb_dirty, i) *o++ = s->vsb[i];
        BITS(s->psb_dirty, i) *o++ = s->psb[i];
    }
    return (uint32_t)(o - out) * 4u;
}

/* Compact encoding (cfg.delta_v2, run.cfg gxm_delta=2; fe-hotpath 2026-10-28, work/fe-hotpath/RESULT.md): the header carries
 * V2_BIT and the four mask-array sections (render states, sampler states, VS / PS constants) send a summary word (bit w =
 * mask word w is non-zero), then only the non-zero mask words (sampler masks: u16, two per word), then the values in the
 * same order as v1. The other sections are v1's. Game census (City Escape btrace, 610k records): v1 sends 32 mask bytes per
 * such section although 15 of 16 sampler masks and ~6.7 of 8 constant mask words are zero; the encoder walks only the
 * non-zero words. The worker decodes either form per record (v1 and v2 records may mix); a full state is always v1's. */
#define V2_BIT 0x40000000u
static inline uint32_t sum8(const uint32_t *m) {      /* bit w = m[w] != 0, w < 8; Wave 17 fast-path word 0 */
    const uint32_t hi = m[1] | m[2] | m[3] | m[4] | m[5] | m[6] | m[7];
    if (__builtin_expect(hi == 0u, 1)) return (uint32_t)(m[0] != 0u);
    return (uint32_t)(m[0] != 0u) | ((uint32_t)(m[1] != 0u) << 1) |
           ((uint32_t)(m[2] != 0u) << 2) | ((uint32_t)(m[3] != 0u) << 3) |
           ((uint32_t)(m[4] != 0u) << 4) | ((uint32_t)(m[5] != 0u) << 5) |
           ((uint32_t)(m[6] != 0u) << 6) | ((uint32_t)(m[7] != 0u) << 7);
}
static inline uint32_t sum16(const uint16_t *m) {     /* bit i = m[i] != 0, i < 16; Wave 34A: direct word loads (no memcpy(32)) */
    typedef uint32_t __attribute__((may_alias, aligned(2))) gt_u32a2;
    const gt_u32a2 *w = (const gt_u32a2 *)(const void *)m;
    if (__builtin_expect((w[1] | w[2] | w[3] | w[4] | w[5] | w[6] | w[7]) == 0u, 1)) {
        return (uint32_t)(m[0] != 0u) | ((uint32_t)(m[1] != 0u) << 1);
    }
    uint32_t r = 0;
    for (uint32_t k = 0; k < 8u; k++) {
        if (w[k]) {
            r |= (uint32_t)(m[2u * k] != 0u) << (2u * k);
            r |= (uint32_t)(m[2u * k + 1u] != 0u) << (2u * k + 1u);
        }
    }
    return r;
}
uint32_t sa2v_gfx_delta_enc2(const sa2v_gfx_state *s, int full, uint32_t *out) {
    FET_SUB(FET_SUB_DELTA_ENC);
    if (full) return sa2v_gfx_delta_enc(s, 1, out);
    uint32_t *o = out;
    const uint32_t c = s->dirty;
    *o++ = (c & ~(FULL_BIT | V2_BIT)) | V2_BIT;
    if (c & SA2V_DIRTY_TARGETS)  { memcpy(o, s->rt, sizeof s->rt); o += SA2V_GFX_RTS; *o++ = s->ds; }
    if (c & SA2V_DIRTY_VIEWPORT) { memcpy(o, &s->vp, sizeof s->vp); o += sizeof s->vp / 4u; }
    if (c & SA2V_DIRTY_SCISSOR)  { memcpy(o, &s->scissor, sizeof s->scissor); o += sizeof s->scissor / 4u; }
    if (c & SA2V_DIRTY_DECL)     { *o++ = s->decl; *o++ = s->fvf; }
    if (c & SA2V_DIRTY_VS)       *o++ = s->vs;
    if (c & SA2V_DIRTY_PS)       *o++ = s->ps;
    if (c & SA2V_DIRTY_INDICES)  *o++ = s->indices;
    if (c & SA2V_DIRTY_STREAMS)  { *o++ = s->stream_dirty; BITS(s->stream_dirty, i) { memcpy(o, &s->stream[i], 16); o += 4; } }
    if (c & SA2V_DIRTY_TEXTURES) { *o++ = s->tex_dirty; BITS(s->tex_dirty, i) *o++ = s->tex[i]; }
    if (c & SA2V_DIRTY_RS) {
        const uint32_t m = sum8(s->rs_dirty); *o++ = m;
        BITS(m, w) *o++ = s->rs_dirty[w];
        BITS(m, w) BITS(s->rs_dirty[w], b) *o++ = s->rs[32u * w + b];
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        const uint32_t m = sum16(s->ss_dirty); *o++ = m;
        uint32_t half = 0, pend = 0;
        BITS(m, i) { if (half) { *o++ = pend | (uint32_t)s->ss_dirty[i] << 16; half = 0; } else { pend = s->ss_dirty[i]; half = 1; } }
        if (half) *o++ = pend;
        BITS(m, i) BITS(s->ss_dirty[i], b) *o++ = s->ss[i][b];
    }
    if (c & SA2V_DIRTY_VSF) {
        const uint32_t m = sum8(s->vsf_dirty); *o++ = m;
        BITS(m, w) *o++ = s->vsf_dirty[w];
        BITS(m, w) {
            uint32_t bm = s->vsf_dirty[w];
            const float (*base)[4] = &s->vsf[32u * w];
            while (bm) {
                const uint32_t b = (uint32_t)__builtin_ctz(bm);
#if defined(__ARM_NEON)
                if (b <= 28u && ((bm >> b) & 0xFu) == 0xFu) {
                    const uint32_t *src = (const uint32_t *)(const void *)base[b];
                    vst1q_u32(o,      vld1q_u32(src));
                    vst1q_u32(o + 4,  vld1q_u32(src + 4));
                    vst1q_u32(o + 8,  vld1q_u32(src + 8));
                    vst1q_u32(o + 12, vld1q_u32(src + 12));
                    o += 16; bm &= ~(0xFu << b); continue;
                }
                vst1q_u32(o, vld1q_u32((const uint32_t *)(const void *)base[b]));
#else
                memcpy(o, base[b], 16);
#endif
                o += 4; bm &= bm - 1u;
            }
        }
    }
    if (c & SA2V_DIRTY_PSF) {
        const uint32_t m = sum8(s->psf_dirty); *o++ = m;
        BITS(m, w) *o++ = s->psf_dirty[w];
        BITS(m, w) {
            uint32_t bm = s->psf_dirty[w];
            const float (*base)[4] = &s->psf[32u * w];
            while (bm) {
                const uint32_t b = (uint32_t)__builtin_ctz(bm);
#if defined(__ARM_NEON)
                if (b <= 28u && ((bm >> b) & 0xFu) == 0xFu) {
                    const uint32_t *src = (const uint32_t *)(const void *)base[b];
                    vst1q_u32(o,      vld1q_u32(src));
                    vst1q_u32(o + 4,  vld1q_u32(src + 4));
                    vst1q_u32(o + 8,  vld1q_u32(src + 8));
                    vst1q_u32(o + 12, vld1q_u32(src + 12));
                    o += 16; bm &= ~(0xFu << b); continue;
                }
                vst1q_u32(o, vld1q_u32((const uint32_t *)(const void *)base[b]));
#else
                memcpy(o, base[b], 16);
#endif
                o += 4; bm &= bm - 1u;
            }
        }
    }
    if (c & SA2V_DIRTY_INTBOOL) {
        *o++ = (uint32_t)s->vsi_dirty | (uint32_t)s->psi_dirty << 16; *o++ = (uint32_t)s->vsb_dirty | (uint32_t)s->psb_dirty << 16;
        BITS(s->vsi_dirty, i) { memcpy(o, s->vsi[i], 16); o += 4; }
        BITS(s->psi_dirty, i) { memcpy(o, s->psi[i], 16); o += 4; }
        BITS(s->vsb_dirty, i) *o++ = s->vsb[i];
        BITS(s->psb_dirty, i) *o++ = s->psb[i];
    }
    return (uint32_t)(o - out) * 4u;
}
/* Wave 14: single-pass delta_enc2 + clear of ONLY the non-zero dirty masks (eliminates second clear_dirty scan) */
static __attribute__((noinline)) uint32_t sa2v_gfx_delta_enc2_clear(sa2v_gfx_state *s, uint32_t *out) {
    FET_SUB(FET_SUB_DELTA_ENC);
    uint32_t *o = out;
    const uint32_t c = s->dirty;
    s->dirty = 0u;
    *o++ = (c & ~(FULL_BIT | V2_BIT)) | V2_BIT;
    if (__builtin_expect(c & (SA2V_DIRTY_TARGETS | SA2V_DIRTY_VIEWPORT | SA2V_DIRTY_SCISSOR |
                              SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_INDICES), 0)) {
        if (c & SA2V_DIRTY_TARGETS)  { memcpy(o, s->rt, sizeof s->rt); o += SA2V_GFX_RTS; *o++ = s->ds; }
        if (c & SA2V_DIRTY_VIEWPORT) { memcpy(o, &s->vp, sizeof s->vp); o += sizeof s->vp / 4u; }
        if (c & SA2V_DIRTY_SCISSOR)  { memcpy(o, &s->scissor, sizeof s->scissor); o += sizeof s->scissor / 4u; }
        if (c & SA2V_DIRTY_DECL)     { *o++ = s->decl; *o++ = s->fvf; }
        if (c & SA2V_DIRTY_VS)       *o++ = s->vs;
        if (c & SA2V_DIRTY_PS)       *o++ = s->ps;
        if (c & SA2V_DIRTY_INDICES)  *o++ = s->indices;
    }
    if (c & SA2V_DIRTY_STREAMS)  {
        const uint32_t m = s->stream_dirty; s->stream_dirty = 0u; *o++ = m;
        if (__builtin_expect(m == 1u, 1)) { memcpy(o, &s->stream[0], 16); o += 4; }
        else { BITS(m, i) { memcpy(o, &s->stream[i], 16); o += 4; } }
    }
    if (c & SA2V_DIRTY_TEXTURES) {
        const uint32_t m = s->tex_dirty; s->tex_dirty = 0u; *o++ = m;
        if (__builtin_expect(m == 1u, 1)) *o++ = s->tex[0];
        else { BITS(m, i) *o++ = s->tex[i]; }
    }
    if (c & SA2V_DIRTY_RS) {
        const uint32_t m = sum8(s->rs_dirty); *o++ = m;
        BITS(m, w) *o++ = s->rs_dirty[w];
        BITS(m, w) { const uint32_t bm = s->rs_dirty[w]; s->rs_dirty[w] = 0u; BITS(bm, b) *o++ = s->rs[32u * w + b]; }
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        const uint32_t m = sum16(s->ss_dirty); *o++ = m;
        uint32_t half = 0, pend = 0;
        BITS(m, i) { if (half) { *o++ = pend | (uint32_t)s->ss_dirty[i] << 16; half = 0; } else { pend = s->ss_dirty[i]; half = 1; } }
        if (half) *o++ = pend;
        BITS(m, i) { const uint32_t bm = s->ss_dirty[i]; s->ss_dirty[i] = 0u; BITS(bm, b) *o++ = s->ss[i][b]; }
    }
    if (c & SA2V_DIRTY_VSF) {
        const uint32_t v0 = s->vsf_dirty[0];
        const uint32_t hi = s->vsf_dirty[1] | s->vsf_dirty[2] | s->vsf_dirty[3] | s->vsf_dirty[4] | s->vsf_dirty[5] | s->vsf_dirty[6] | s->vsf_dirty[7];
        if (__builtin_expect(hi == 0u && v0 == 0x0000F00Fu, 1)) {
            /* Wave 17/30B: straight-line fast path for dl_obj world+normal matrix (VS c0-3 & c12-15) */
            s->vsf_dirty[0] = 0u;
            *o++ = 1u; *o++ = 0x0000F00Fu;
#if defined(__ARM_NEON)
            const uint32_t *s0 = (const uint32_t *)(const void *)s->vsf[0];
            vst1q_u32(o,      vld1q_u32(s0));      vst1q_u32(o + 4,  vld1q_u32(s0 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s0 + 8));  vst1q_u32(o + 12, vld1q_u32(s0 + 12));
            const uint32_t *s12 = (const uint32_t *)(const void *)s->vsf[12];
            vst1q_u32(o + 16, vld1q_u32(s12));     vst1q_u32(o + 20, vld1q_u32(s12 + 4));
            vst1q_u32(o + 24, vld1q_u32(s12 + 8)); vst1q_u32(o + 28, vld1q_u32(s12 + 12));
#else
            memcpy(o, s->vsf[0], 64); memcpy(o + 16, s->vsf[12], 64);
#endif
            o += 32;
        } else if (hi == 0u && v0 == 0x0000000Fu) {
            s->vsf_dirty[0] = 0u;
            *o++ = 1u; *o++ = 0x0000000Fu;
#if defined(__ARM_NEON)
            const uint32_t *s0 = (const uint32_t *)(const void *)s->vsf[0];
            vst1q_u32(o,      vld1q_u32(s0));      vst1q_u32(o + 4,  vld1q_u32(s0 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s0 + 8));  vst1q_u32(o + 12, vld1q_u32(s0 + 12));
#else
            memcpy(o, s->vsf[0], 64);
#endif
            o += 16;
        } else {
            const uint32_t m = hi ? sum8(s->vsf_dirty) : (uint32_t)(v0 != 0u);
            *o++ = m;
            BITS(m, w) *o++ = s->vsf_dirty[w];
            BITS(m, w) {
                uint32_t bm = s->vsf_dirty[w]; s->vsf_dirty[w] = 0u;
                const float (*base)[4] = &s->vsf[32u * w];
                while (bm) {
                    const uint32_t b = (uint32_t)__builtin_ctz(bm);
#if defined(__ARM_NEON)
                    if (b <= 28u && ((bm >> b) & 0xFu) == 0xFu) {
                        const uint32_t *src = (const uint32_t *)(const void *)base[b];
                        vst1q_u32(o,      vld1q_u32(src));
                        vst1q_u32(o + 4,  vld1q_u32(src + 4));
                        vst1q_u32(o + 8,  vld1q_u32(src + 8));
                        vst1q_u32(o + 12, vld1q_u32(src + 12));
                        o += 16; bm &= ~(0xFu << b); continue;
                    }
                    vst1q_u32(o, vld1q_u32((const uint32_t *)(const void *)base[b]));
#else
                    memcpy(o, base[b], 16);
#endif
                    o += 4; bm &= bm - 1u;
                }
            }
        }
    }
    if (c & SA2V_DIRTY_PSF) {
        const uint32_t p3 = s->psf_dirty[3];
        const uint32_t oth = s->psf_dirty[0] | s->psf_dirty[1] | s->psf_dirty[2] | s->psf_dirty[4] | s->psf_dirty[5] | s->psf_dirty[6] | s->psf_dirty[7];
        if (__builtin_expect(oth == 0u && p3 == 0x000000F0u, 1)) {
            /* Wave 17/30B: straight-line fast path for dl_obj PS c100-103 */
            s->psf_dirty[3] = 0u;
            *o++ = 8u; *o++ = 0x000000F0u;
#if defined(__ARM_NEON)
            const uint32_t *s100 = (const uint32_t *)(const void *)s->psf[100];
            vst1q_u32(o,      vld1q_u32(s100));     vst1q_u32(o + 4,  vld1q_u32(s100 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s100 + 8)); vst1q_u32(o + 12, vld1q_u32(s100 + 12));
#else
            memcpy(o, s->psf[100], 64);
#endif
            o += 16;
        } else {
            const uint32_t m = sum8(s->psf_dirty);
            *o++ = m;
            BITS(m, w) *o++ = s->psf_dirty[w];
            BITS(m, w) {
                uint32_t bm = s->psf_dirty[w]; s->psf_dirty[w] = 0u;
                const float (*base)[4] = &s->psf[32u * w];
                while (bm) {
                    const uint32_t b = (uint32_t)__builtin_ctz(bm);
#if defined(__ARM_NEON)
                    if (b <= 28u && ((bm >> b) & 0xFu) == 0xFu) {
                        const uint32_t *src = (const uint32_t *)(const void *)base[b];
                        vst1q_u32(o,      vld1q_u32(src));
                        vst1q_u32(o + 4,  vld1q_u32(src + 4));
                        vst1q_u32(o + 8,  vld1q_u32(src + 8));
                        vst1q_u32(o + 12, vld1q_u32(src + 12));
                        o += 16; bm &= ~(0xFu << b); continue;
                    }
                    vst1q_u32(o, vld1q_u32((const uint32_t *)(const void *)base[b]));
#else
                    memcpy(o, base[b], 16);
#endif
                    o += 4; bm &= bm - 1u;
                }
            }
        }
    }
    if (c & SA2V_DIRTY_INTBOOL) {
        const uint32_t vsi = s->vsi_dirty, psi = s->psi_dirty, vsb = s->vsb_dirty, psb = s->psb_dirty;
        s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0u;
        *o++ = vsi | (psi << 16); *o++ = vsb | (psb << 16);
        BITS(vsi, i) { memcpy(o, s->vsi[i], 16); o += 4; }
        BITS(psi, i) { memcpy(o, s->psi[i], 16); o += 4; }
        BITS(vsb, i) *o++ = s->vsb[i];
        BITS(psb, i) *o++ = s->psb[i];
    }
    return (uint32_t)(o - out) * 4u;
}

/* ce60-offload dfast (run.cfg gxm_dfast=1, default 0; 2 = verify; ab_live gxm_dfast 0/1/2): the v2 delta of the commonest small patterns, written
 * directly. Host census (CE / WB / IG, SA2V_FE_TSC put_state census): 61-72 % of all state records carry only stream 0 / texture 0 /
 * sampler 0 marks (0x0580 38 %, 0x0080 23 %, 0x0180 11 % on CE). Returns the bytes (the SAME bytes sa2v_gfx_delta_enc2 writes: unit test
 * test_dfast compares them for random states), or 0 = not such a pattern (the caller uses delta_enc2). */
int sa2v_gfx_dfast;   /* default 0 until Vita-verified (coordinator 2026-12-05) */
int sa2v_gfx_dfast_mut;
uint32_t sa2v_gfx_dfast_n[3];   /* producer: 0 fast records, 1 verified (gxm_dfast=2), 2 verify mismatches */   /* TEST ONLY (test_dfast): 1 drops the sampler summary word, 2 sends stream 0 for any single stream */
#define SA2V_DFAST_MASK (SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_INDICES | \
                         SA2V_DIRTY_STREAMS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_RS | \
                         SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF)

static inline uint32_t *dfast_emit_f4(uint32_t *o, const float (*base)[4], uint32_t bm) {
    while (bm) {
        const uint32_t b = (uint32_t)__builtin_ctz(bm);
#if defined(__ARM_NEON)
        if (b <= 28u && ((bm >> b) & 0xFu) == 0xFu) {
            const uint32_t *src = (const uint32_t *)(const void *)base[b];
            vst1q_u32(o,      vld1q_u32(src));
            vst1q_u32(o + 4,  vld1q_u32(src + 4));
            vst1q_u32(o + 8,  vld1q_u32(src + 8));
            vst1q_u32(o + 12, vld1q_u32(src + 12));
            o += 16; bm &= ~(0xFu << b); continue;
        }
        vst1q_u32(o, vld1q_u32((const uint32_t *)(const void *)base[b]));
#else
        memcpy(o, base[b], 16);
#endif
        o += 4; bm &= bm - 1u;
    }
    return o;
}

__attribute__((hot))
uint32_t sa2v_gfx_delta_small(const sa2v_gfx_state *s, uint32_t *out) {
    const uint32_t c = s->dirty;
    if (c & ~SA2V_DFAST_MASK) return 0;
    if ((c & SA2V_DIRTY_STREAMS) && s->stream_dirty != 1u &&
        !(sa2v_gfx_dfast_mut == 2 && __builtin_popcount(s->stream_dirty) == 1)) return 0;
    if ((c & SA2V_DIRTY_TEXTURES) && s->tex_dirty != 1u) return 0;
    uint32_t r0 = 0u, sm = 0u, v0 = 0u, v2 = 0u, p0 = 0u, p3 = 0u;
    if (c & SA2V_DIRTY_RS) {
        r0 = s->rs_dirty[0];
        if (!r0 || (s->rs_dirty[1] | s->rs_dirty[2] | s->rs_dirty[3] |
                    s->rs_dirty[4] | s->rs_dirty[5] | s->rs_dirty[6] | s->rs_dirty[7])) return 0;
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        uint64_t w[4]; memcpy(w, s->ss_dirty, sizeof w);
        if ((w[0] >> 16) | w[1] | w[2] | w[3]) return 0;   /* samplers 1-15 */
        sm = s->ss_dirty[0];
        if (!sm) return 0;
    }
    if (c & SA2V_DIRTY_VSF) {
        v0 = s->vsf_dirty[0];
        v2 = s->vsf_dirty[2];
        if (!(v0 | v2) || (s->vsf_dirty[1] | s->vsf_dirty[3] | s->vsf_dirty[4] |
                           s->vsf_dirty[5] | s->vsf_dirty[6] | s->vsf_dirty[7])) return 0;
    }
    if (c & SA2V_DIRTY_PSF) {
        p0 = s->psf_dirty[0];
        p3 = s->psf_dirty[3];
        if (!(p0 | p3) || (s->psf_dirty[1] | s->psf_dirty[2] | s->psf_dirty[4] |
                           s->psf_dirty[5] | s->psf_dirty[6] | s->psf_dirty[7])) return 0;
    }
    uint32_t *o = out;
    *o++ = c | V2_BIT;
    if (c & SA2V_DIRTY_DECL)     { *o++ = s->decl; *o++ = s->fvf; }
    if (c & SA2V_DIRTY_VS)       *o++ = s->vs;
    if (c & SA2V_DIRTY_PS)       *o++ = s->ps;
    if (c & SA2V_DIRTY_INDICES)  *o++ = s->indices;
    if (c & SA2V_DIRTY_STREAMS)  { *o++ = 1u; memcpy(o, &s->stream[0], 16); o += 4; }
    if (c & SA2V_DIRTY_TEXTURES) { *o++ = 1u; *o++ = s->tex[0]; }
    if (c & SA2V_DIRTY_RS)       { *o++ = 1u; *o++ = r0; BITS(r0, b) *o++ = s->rs[b]; }
    if (c & SA2V_DIRTY_SAMPLERS) { if (sa2v_gfx_dfast_mut != 1) *o++ = 1u; *o++ = sm; BITS(sm, b) *o++ = s->ss[0][b]; }
    if (c & SA2V_DIRTY_VSF) {
        if (__builtin_expect(!v2 && v0 == 0x0000F00Fu, 1)) {
            *o++ = 1u; *o++ = 0x0000F00Fu;
#if defined(__ARM_NEON)
            const uint32_t *s0 = (const uint32_t *)(const void *)s->vsf[0];
            vst1q_u32(o,      vld1q_u32(s0));      vst1q_u32(o + 4,  vld1q_u32(s0 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s0 + 8));  vst1q_u32(o + 12, vld1q_u32(s0 + 12));
            const uint32_t *s12 = (const uint32_t *)(const void *)s->vsf[12];
            vst1q_u32(o + 16, vld1q_u32(s12));     vst1q_u32(o + 20, vld1q_u32(s12 + 4));
            vst1q_u32(o + 24, vld1q_u32(s12 + 8)); vst1q_u32(o + 28, vld1q_u32(s12 + 12));
#else
            memcpy(o, s->vsf[0], 64); memcpy(o + 16, s->vsf[12], 64);
#endif
            o += 32;
        } else if (!v2 && v0 == 0x0000000Fu) {
            *o++ = 1u; *o++ = 0x0000000Fu;
#if defined(__ARM_NEON)
            const uint32_t *s0 = (const uint32_t *)(const void *)s->vsf[0];
            vst1q_u32(o,      vld1q_u32(s0));      vst1q_u32(o + 4,  vld1q_u32(s0 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s0 + 8));  vst1q_u32(o + 12, vld1q_u32(s0 + 12));
#else
            memcpy(o, s->vsf[0], 64);
#endif
            o += 16;
        } else {
            *o++ = (uint32_t)(v0 != 0u) | ((uint32_t)(v2 != 0u) << 2);
            if (v0) *o++ = v0;
            if (v2) *o++ = v2;
            if (v0) o = dfast_emit_f4(o, s->vsf, v0);
            if (v2) o = dfast_emit_f4(o, &s->vsf[64], v2);
        }
    }
    if (c & SA2V_DIRTY_PSF) {
        if (__builtin_expect(!p0 && p3 == 0x000000F0u, 1)) {
            *o++ = 8u; *o++ = 0x000000F0u;
#if defined(__ARM_NEON)
            const uint32_t *s100 = (const uint32_t *)(const void *)s->psf[100];
            vst1q_u32(o,      vld1q_u32(s100));     vst1q_u32(o + 4,  vld1q_u32(s100 + 4));
            vst1q_u32(o + 8,  vld1q_u32(s100 + 8)); vst1q_u32(o + 12, vld1q_u32(s100 + 12));
#else
            memcpy(o, s->psf[100], 64);
#endif
            o += 16;
        } else {
            *o++ = (uint32_t)(p0 != 0u) | ((uint32_t)(p3 != 0u) << 3);
            if (p0) *o++ = p0;
            if (p3) *o++ = p3;
            if (p0) o = dfast_emit_f4(o, s->psf, p0);
            if (p3) o = dfast_emit_f4(o, &s->psf[96], p3);
        }
    }
    return (uint32_t)(o - out) * 4u;
}

/* the front end's clear_dirty (runtime/d3d9/sa2v_d3d9.c): only the masks of categories in `dirty` can be non-zero.
 * The 32-byte mask arrays are cleared with plain stores (arm-vita-eabi-gcc -O3 emitted a memset call for each). */
#if defined(__ARM_NEON)
#define Z8(a) do { uint32_t *z_ = (uint32_t *)(void *)(a); const uint32x4_t zv_ = vdupq_n_u32(0u); vst1q_u32(z_, zv_); vst1q_u32(z_ + 4, zv_); } while (0)
#else
#define Z8(a) do { uint32_t *z_ = (uint32_t *)(void *)(a); z_[0] = 0; z_[1] = 0; z_[2] = 0; z_[3] = 0; z_[4] = 0; z_[5] = 0; z_[6] = 0; z_[7] = 0; } while (0)
#endif
_Static_assert(sizeof(((sa2v_gfx_state *)0)->rs_dirty) == 32 && sizeof(((sa2v_gfx_state *)0)->ss_dirty) == 32 &&
               sizeof(((sa2v_gfx_state *)0)->vsf_dirty) == 32 && sizeof(((sa2v_gfx_state *)0)->psf_dirty) == 32, "Z8 clears 32 bytes");
static void clear_masks(sa2v_gfx_state *s) {
    const uint32_t c = s->dirty;
    if (!c) return;
    s->dirty = 0;
    if (c & SA2V_DIRTY_RS) Z8(s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) Z8(s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) Z8(s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) Z8(s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}

/* v2's four mask sections; each mask array is zeroed first, so the copy matches the producer's mask word for word even if
 * a producer ever left a stale word outside its category (v1 copies the whole array: same result) */
static const uint32_t *apply_v2(sa2v_gfx_state *s, const uint32_t *p, uint32_t c) {
    if (c & SA2V_DIRTY_RS) {
        const uint32_t m = *p++; Z8(s->rs_dirty);
        BITS(m, w) s->rs_dirty[w] = *p++;
        BITS(m, w) BITS(s->rs_dirty[w], b) s->rs[32u * w + b] = *p++;
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        const uint32_t m = *p++; Z8(s->ss_dirty);
        uint32_t half = 0;
        BITS(m, i) { if (half) { s->ss_dirty[i] = (uint16_t)(*p++ >> 16); half = 0; } else { s->ss_dirty[i] = (uint16_t)*p; half = 1; } }
        if (half) p++;
        BITS(m, i) BITS(s->ss_dirty[i], b) s->ss[i][b] = *p++;
    }
    if (c & SA2V_DIRTY_VSF) {
        const uint32_t m = *p++; Z8(s->vsf_dirty);
        BITS(m, w) s->vsf_dirty[w] = *p++;
        BITS(m, w) BITS(s->vsf_dirty[w], b) { memcpy(s->vsf[32u * w + b], p, 16); p += 4; }
    }
    if (c & SA2V_DIRTY_PSF) {
        const uint32_t m = *p++; Z8(s->psf_dirty);
        BITS(m, w) s->psf_dirty[w] = *p++;
        BITS(m, w) BITS(s->psf_dirty[w], b) { memcpy(s->psf[32u * w + b], p, 16); p += 4; }
    }
    return p;
}

uint32_t sa2v_gfx_delta_apply(sa2v_gfx_state *s, const uint32_t *in) {
    const uint32_t *p = in;
    const uint32_t h = *p++;
    if (h & FULL_BIT) { memcpy(s, p, sizeof *s); p += (sizeof *s + 3u) / 4u; return (uint32_t)(p - in) * 4u; }
    clear_masks(s);
    const uint32_t c = h & ~V2_BIT;
    s->dirty = c;
    if (c & SA2V_DIRTY_TARGETS)  { memcpy(s->rt, p, sizeof s->rt); p += SA2V_GFX_RTS; s->ds = *p++; }
    if (c & SA2V_DIRTY_VIEWPORT) { memcpy(&s->vp, p, sizeof s->vp); p += sizeof s->vp / 4u; }
    if (c & SA2V_DIRTY_SCISSOR)  { memcpy(&s->scissor, p, sizeof s->scissor); p += sizeof s->scissor / 4u; }
    if (c & SA2V_DIRTY_DECL)     { s->decl = *p++; s->fvf = *p++; }
    if (c & SA2V_DIRTY_VS)       s->vs = *p++;
    if (c & SA2V_DIRTY_PS)       s->ps = *p++;
    if (c & SA2V_DIRTY_INDICES)  s->indices = *p++;
    if (c & SA2V_DIRTY_STREAMS)  { s->stream_dirty = (uint16_t)*p++; BITS(s->stream_dirty, i) { memcpy(&s->stream[i], p, 16); p += 4; } }
    if (c & SA2V_DIRTY_TEXTURES) { s->tex_dirty = (uint16_t)*p++; BITS(s->tex_dirty, i) s->tex[i] = *p++; }
    if (h & V2_BIT) p = apply_v2(s, p, c);
    else {
    if (c & SA2V_DIRTY_RS) {
        memcpy(s->rs_dirty, p, sizeof s->rs_dirty); p += SA2V_GFX_RS / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_RS / 32u; w++) BITS(s->rs_dirty[w], b) s->rs[32u * w + b] = *p++;
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        memcpy(s->ss_dirty, p, sizeof s->ss_dirty); p += sizeof s->ss_dirty / 4u;
        for (uint32_t i = 0; i < SA2V_GFX_SAMPLERS; i++) BITS(s->ss_dirty[i], b) s->ss[i][b] = *p++;
    }
    if (c & SA2V_DIRTY_VSF) {
        memcpy(s->vsf_dirty, p, sizeof s->vsf_dirty); p += SA2V_GFX_VS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_VS_F / 32u; w++) BITS(s->vsf_dirty[w], b) { memcpy(s->vsf[32u * w + b], p, 16); p += 4; }
    }
    if (c & SA2V_DIRTY_PSF) {
        memcpy(s->psf_dirty, p, sizeof s->psf_dirty); p += SA2V_GFX_PS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_PS_F / 32u; w++) BITS(s->psf_dirty[w], b) { memcpy(s->psf[32u * w + b], p, 16); p += 4; }
    }
    }
    if (c & SA2V_DIRTY_INTBOOL) {
        s->vsi_dirty = (uint16_t)p[0]; s->psi_dirty = (uint16_t)(p[0] >> 16); s->vsb_dirty = (uint16_t)p[1]; s->psb_dirty = (uint16_t)(p[1] >> 16); p += 2;
        BITS(s->vsi_dirty, i) { memcpy(s->vsi[i], p, 16); p += 4; }
        BITS(s->psi_dirty, i) { memcpy(s->psi[i], p, 16); p += 4; }
        BITS(s->vsb_dirty, i) s->vsb[i] = *p++;
        BITS(s->psb_dirty, i) s->psb[i] = *p++;
    }
    return (uint32_t)(p - in) * 4u;
}
/* Merge variant used when t->ws still has unconsumed dirty bits (e.g. after R_STATE or R_DRAW_INST(SA2V_INST_MTX_ONLY)):
 * ORs incoming dirty bits/masks into s instead of clearing s first, so an empty or partial follow-up delta never wipes prior state. */
static const uint32_t *apply_v2_merge(sa2v_gfx_state *s, const uint32_t *p, uint32_t c) {
    if (c & SA2V_DIRTY_RS) {
        const uint32_t m = *p++; uint32_t rm[8] = {0};
        BITS(m, w) { rm[w] = *p++; s->rs_dirty[w] |= rm[w]; }
        BITS(m, w) BITS(rm[w], b) s->rs[32u * w + b] = *p++;
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        const uint32_t m = *p++; uint16_t sm[SA2V_GFX_SAMPLERS] = {0}; uint32_t half = 0;
        BITS(m, i) { if (half) { sm[i] = (uint16_t)(*p++ >> 16); half = 0; } else { sm[i] = (uint16_t)*p; half = 1; } s->ss_dirty[i] |= sm[i]; }
        if (half) p++;
        BITS(m, i) BITS(sm[i], b) s->ss[i][b] = *p++;
    }
    if (c & SA2V_DIRTY_VSF) {
        const uint32_t m = *p++; uint32_t vm[8] = {0};
        BITS(m, w) { vm[w] = *p++; s->vsf_dirty[w] |= vm[w]; }
        BITS(m, w) BITS(vm[w], b) { memcpy(s->vsf[32u * w + b], p, 16); p += 4; }
    }
    if (c & SA2V_DIRTY_PSF) {
        const uint32_t m = *p++; uint32_t pm[8] = {0};
        BITS(m, w) { pm[w] = *p++; s->psf_dirty[w] |= pm[w]; }
        BITS(m, w) BITS(pm[w], b) { memcpy(s->psf[32u * w + b], p, 16); p += 4; }
    }
    return p;
}
static uint32_t sa2v_gfx_delta_apply_merge(sa2v_gfx_state *s, const uint32_t *in) {
    const uint32_t *p = in;
    const uint32_t h = *p++;
    if (h & FULL_BIT) { memcpy(s, p, sizeof *s); p += (sizeof *s + 3u) / 4u; return (uint32_t)(p - in) * 4u; }
    const uint32_t c = h & ~V2_BIT;
    if (!c) return 4u;
    s->dirty |= c;
    if (c & SA2V_DIRTY_TARGETS)  { memcpy(s->rt, p, sizeof s->rt); p += SA2V_GFX_RTS; s->ds = *p++; }
    if (c & SA2V_DIRTY_VIEWPORT) { memcpy(&s->vp, p, sizeof s->vp); p += sizeof s->vp / 4u; }
    if (c & SA2V_DIRTY_SCISSOR)  { memcpy(&s->scissor, p, sizeof s->scissor); p += sizeof s->scissor / 4u; }
    if (c & SA2V_DIRTY_DECL)     { s->decl = *p++; s->fvf = *p++; }
    if (c & SA2V_DIRTY_VS)       s->vs = *p++;
    if (c & SA2V_DIRTY_PS)       s->ps = *p++;
    if (c & SA2V_DIRTY_INDICES)  s->indices = *p++;
    if (c & SA2V_DIRTY_STREAMS)  { const uint16_t sm = (uint16_t)*p++; s->stream_dirty |= sm; BITS(sm, i) { memcpy(&s->stream[i], p, 16); p += 4; } }
    if (c & SA2V_DIRTY_TEXTURES) { const uint16_t tm = (uint16_t)*p++; s->tex_dirty |= tm; BITS(tm, i) s->tex[i] = *p++; }
    if (h & V2_BIT) p = apply_v2_merge(s, p, c);
    else {
    if (c & SA2V_DIRTY_RS) {
        uint32_t rm[SA2V_GFX_RS / 32u]; memcpy(rm, p, sizeof rm); p += SA2V_GFX_RS / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_RS / 32u; w++) { s->rs_dirty[w] |= rm[w]; BITS(rm[w], b) s->rs[32u * w + b] = *p++; }
    }
    if (c & SA2V_DIRTY_SAMPLERS) {
        uint16_t sm[SA2V_GFX_SAMPLERS]; memcpy(sm, p, sizeof sm); p += sizeof sm / 4u;
        for (uint32_t i = 0; i < SA2V_GFX_SAMPLERS; i++) { s->ss_dirty[i] |= sm[i]; BITS(sm[i], b) s->ss[i][b] = *p++; }
    }
    if (c & SA2V_DIRTY_VSF) {
        uint32_t vm[SA2V_GFX_VS_F / 32u]; memcpy(vm, p, sizeof vm); p += SA2V_GFX_VS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_VS_F / 32u; w++) { s->vsf_dirty[w] |= vm[w]; BITS(vm[w], b) { memcpy(s->vsf[32u * w + b], p, 16); p += 4; } }
    }
    if (c & SA2V_DIRTY_PSF) {
        uint32_t pm[SA2V_GFX_PS_F / 32u]; memcpy(pm, p, sizeof pm); p += SA2V_GFX_PS_F / 32u;
        for (uint32_t w = 0; w < SA2V_GFX_PS_F / 32u; w++) { s->psf_dirty[w] |= pm[w]; BITS(pm[w], b) { memcpy(s->psf[32u * w + b], p, 16); p += 4; } }
    }
    }
    if (c & SA2V_DIRTY_INTBOOL) {
        const uint16_t vsi = (uint16_t)p[0], psi = (uint16_t)(p[0] >> 16), vsb = (uint16_t)p[1], psb = (uint16_t)(p[1] >> 16); p += 2;
        s->vsi_dirty |= vsi; s->psi_dirty |= psi; s->vsb_dirty |= vsb; s->psb_dirty |= psb;
        BITS(vsi, i) { memcpy(s->vsi[i], p, 16); p += 4; }
        BITS(psi, i) { memcpy(s->psi[i], p, 16); p += 4; }
        BITS(vsb, i) s->vsb[i] = *p++;
        BITS(psb, i) s->psb[i] = *p++;
    }
    return (uint32_t)(p - in) * 4u;
}

/* ----------------------------------------------------------------------------------------- ring and records */
/* native render queue sizing (docs/NATIVE_RQ.md): bytes of UP vertex/index data moved by each stage. 0 inline UP draws recorded, 1 bytes the producer copied into the ring for them,
 * 2 deferred-fill draws, 3 vertex bytes their job writes into the ring, 4 index bytes the producer copied for them, 5 UP draws the GXM backend executed,
 * 6 bytes it copied into the UP ring (vertices + indices), 7 index elements it scanned. Written by one producer under the lock (0-4) / by the worker (5-7). */
uint32_t sa2v_rq_up_n[16];   /* 8 placed draws the backend executed, 9 their bytes, 10 placed data not in the frame's slice (refused), 11 producer fallbacks: region full,
                              * 12 fallbacks: lifetime guard, 13 verify mismatches (placed bytes != the record's copy), 14 placed deferred-fill draws, 15 placed bytes written by the producer */
volatile int sa2v_gt_rq_up;  /* rq_up mode (set by the app: run.cfg rq_up / ab_live): bit 1 deferred-fill draws, 2 inline UP draws, 4 verify (placed AND copied, compared by the worker) */

/* per-core timing of the UP paths (run.cfg rq_time=1; docs/NATIVE_RQ.md): microsecond sums, one clock read per timed call, off = one load.
 * Producer (core 0): 0-2 inline UP draws on the copy path (calls, whole wrapper us, data-copy us), 3-5 the same placed; 6-7 fill draws copy path (calls, us), 8-9 placed.
 * Worker (core 2): 10-11 R_DRAW_UP exec, 12-14 R_DRAW_UP_FILL exec (+ ticket wait us), 15-17 R_DRAW_UPO exec (+ ticket wait us), 18-19 Present exec, 20 all other records,
 * 21-22 idle (empty ring: spin + sleep) us and episodes. Backend (gxm.c, core 2, inside the exec above): 23-24 UP copy-path geometry block (index scan + alloc + memcpy) calls/us,
 * 25-26 the placed check calls/us. 27 = Present count, 28 = clock at the last Present (segment normalisation). */
uint32_t sa2v_rq_t[32];
volatile int sa2v_rq_time;
static inline uint32_t rq_us(void) {
    if (!sa2v_rq_time) return 0u;
#ifdef __vita__
    return (uint32_t)sceKernelGetProcessTimeWide();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
#endif
}
static uint32_t rq_data_us;   /* producer: the data copy of the call in progress (under the producer lock) */
static int rq_placed_path;    /* producer: the call in progress took the placed path */
static uint32_t rq_wait_us;   /* worker: the ticket wait of the record in progress */
enum { R_WRAP = 1, R_QUIT, R_STATE, R_BEGIN, R_END, R_CLEAR, R_DRAW, R_DRAW_UP, R_PRESENT, R_DEV_CREATE, R_DEV_RESET, R_DEV_DESTROY,
       R_RES_CREATE, R_RES_UPDATE, R_RES_DESTROY, R_DRAW_PACKET, R_DRAW_S, R_DRAW_S_MTX, R_DRAW_UP_FILL, R_DRAW_UPO, R_SPLICE, R_DRAW_INST, R_DRAW_GROUP, R_V2_DEF, R_V2_BATCH, R_DRAW_RUN, R_DRAW_NCX, R_CHAO_BATCH, R_PTCL_BATCH, R_NCX_BATCH, R_BFLY_UP, R_AR_BATCH, R_FLUSH_DEFERRED };
uint32_t sa2v_gfx_ar_n[3];    /* Wave 15 R_AR_BATCH: 0 batches started, 1 bones appended, 2 worker bones drawn */
int sa2v_ar_batch = 1;        /* run.cfg ar_batch=0/1 (default 1): coalesce multi-bone AnimReplay v2 calls into one ring record + one delta */
typedef struct { uint32_t delta_bytes, pad; sa2v_gfx_inst inst; } chao_batch_ent;
_Static_assert((sizeof(chao_batch_ent) & 7u) == 0u, "chao_batch_ent 8B aligned");
typedef struct { uint32_t delta_bytes, pad; sa2v_gfx_ncx nx; } ncx_batch_ent;
_Static_assert((sizeof(ncx_batch_ent) & 7u) == 0u, "ncx_batch_ent 8B aligned");
uint32_t sa2v_gfx_ncx_n[2];   /* R_DRAW_NCX counters: 0 producer calls, 1 worker execs */
int sa2v_ncx_gxt = 1;         /* run.cfg ncx_gxt=0/1 (default 1): offload NCX m12/proj/tg composition + double-dirtying to Core 2 via R_DRAW_NCX */
/* R_DRAW_INST (D2, docs/NATIVE_S2.md s.15): [hdr][sa2v_gfx_inst][state delta, unless a VERIFY / FB item]: the worker expands the item on its state copy
 * (sa2v_gfx_inst_expand) and draws. The producer's delta is its state BEFORE the item's matrix registers and bindings. */
uint32_t sa2v_gfx_inst_n[8]; int sa2v_gfx_inst_mut;
uint64_t sa2v_gfx_inst_ring[4];   /* rv2g sizing: ring bytes of D2 items (whole, count, state delta part) */
void (*sa2v_gfx_inst_mtx)(const uint32_t *m, int p24, const uint32_t *fb, uint32_t *t1, uint32_t *t2);
static inline void inst_reg(float (*regs)[4], uint32_t *dirty, uint32_t r, const uint32_t *src, sa2v_gfx_state *s, uint32_t cat) {
    /* written and marked ALWAYS (the flush marks only changed registers): the worker's copy of these 12 is not a sound base for a compare, because a main
     * record's delta (a Clear, a Present, a whole-state resync) may have put the front end's lagging values into it since the last draw. A superset of
     * the stock marks; test_gfx_inst.c's soundness check found the compare version leaving a changed register unmarked. */
    memcpy(regs[r], src, 16); dirty[r >> 5] |= 1u << (r & 31u); s->dirty |= cat;
}
void sa2v_gfx_inst_expand(sa2v_gfx_state *s, const sa2v_gfx_inst *it, const uint32_t *fb, sa2v_gfx_draw *g) {
    if (it->flags & SA2V_INST_MTX) {
        uint32_t t1[16], t2[16];
        sa2v_gfx_inst_mtx(it->m, (it->flags & SA2V_INST_P24) != 0, fb, t1, t2);
        for (uint32_t i = 0; i < 4; i++) inst_reg(s->vsf, s->vsf_dirty, i, t1 + 4u * i, s, SA2V_DIRTY_VSF);            /* the order of 0x424350's three uploads */
        if (sa2v_gfx_inst_mut != 1 && !(it->flags & SA2V_INST_NO_PS100)) for (uint32_t i = 0; i < 4; i++) inst_reg(s->psf, s->psf_dirty, 100u + i, t1 + 4u * i, s, SA2V_DIRTY_PSF);
        for (uint32_t i = 0; i < 4; i++) inst_reg(s->vsf, s->vsf_dirty, 12u + i, t2 + 4u * i, s, SA2V_DIRTY_VSF);
    }
    if (s->stream[0].vb != it->vb || s->stream[0].offset || s->stream[0].stride != it->stride) {                          /* = nce_draw_static (sa2v_d3d9.c) */
        s->stream[0].vb = it->vb; s->stream[0].offset = 0; s->stream[0].stride = it->stride; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
    }
    if (s->indices != it->ib && sa2v_gfx_inst_mut != 2) { s->indices = it->ib; s->dirty |= SA2V_DIRTY_INDICES; }
    memset(g, 0, sizeof *g);
    g->prim = (it->flags & SA2V_INST_TLIST) ? 4u : 5u; g->indexed = 1; g->base_vertex = it->base_vertex; g->vertices = it->vertices; g->start_index = it->start_index; g->prim_count = it->prim_count;
}
/* R_DRAW_GROUP (rv2i): [hdr][sa2v_gfx_grp][n x sa2v_gfx_ginst][state delta]. Counters (worker): 0 groups, 1 instances, 2 groups drawn instanced (GPU),
 * 3 groups expanded (single draws), 4 expanded because draw_group refused, 5 largest group. sa2v_gfx_grp_mut (host tests): 1 = the instanced path's c66 row
 * taken from register 65, 2 = expansion skips the last instance. */
uint32_t sa2v_gfx_grp_n[8]; int sa2v_gfx_grp_mut, sa2v_gfx_grp_expand;
/* d2=2: what the stock draw record must show if the item's expansion is right. 0 = equal; bits: 1 VS c0-3, 2 PS c100-103, 4 VS c12-15, 8 stream 0, 16 indices, 32 descriptor */
static uint32_t inst_verify(const sa2v_gfx_state *s, const sa2v_gfx_inst *it, const uint32_t *fb, const sa2v_gfx_draw *d) {
    uint32_t bad = 0;
    if (it->flags & SA2V_INST_MTX) {
        uint32_t t1[16], t2[16];
        sa2v_gfx_inst_mtx(it->m, (it->flags & SA2V_INST_P24) != 0, fb, t1, t2);
        if (memcmp(s->vsf[0], t1, 64)) bad |= 1u;
        if (memcmp(s->psf[100], t1, 64)) bad |= 2u;
        if (memcmp(s->vsf[12], t2, 64)) bad |= 4u;
    }
    if (s->stream[0].vb != it->vb || s->stream[0].offset || s->stream[0].stride != it->stride) bad |= 8u;
    if (s->indices != it->ib) bad |= 16u;
    const uint32_t exp_prim = (it->flags & SA2V_INST_TLIST) ? 4u : 5u;
    if (d->prim != exp_prim || !d->indexed || d->up || d->base_vertex != it->base_vertex || d->vertices != it->vertices || d->start_index != it->start_index ||
        d->prim_count != it->prim_count || d->start_vertex || d->min_vertex) bad |= 32u;
    return bad;
}
/* R_SPLICE (native-mt L1): [hdr][job pointer, 8 bytes]: replay a job's sub-stream here (sa2v_gfx_thread.h "Job sub-streams"). */
uint32_t sa2v_gfx_splice_n[8]; int sa2v_gfx_splice_mut;
uint32_t sa2v_gfx_job_up_n[8];
/* R_DRAW_UPO (rq_up): an UP draw whose vertex / index bytes the PRODUCER already wrote into the backend's frame ring (placed). [hdr][draw][8 words:
 * vb, ib, has_indices, voff, ioff, max_index, flags (1 = verify copy follows), 0][verify: A8(vb) + A8(ib) copy][state delta]; aux = the fill ticket (deferred
 * job writing the vertices there) or 0. R_PRESENT's aux = the split the backend must apply from the next frame on (0 = no placing next frame). */
#define UPO_W 8u
/* R_DRAW_UP_FILL (deferred vertex jobs, draw_up_fill): an R_DRAW_UP record whose vertex bytes a job writes into the
 * record itself after the producer committed it; aux = the job's ticket. The worker waits for the ticket (bounded waits
 * in the job system) before it reads them; the ring space stays reserved until the worker has executed the record. */
/* R_DRAW_S (cfg.delta_v2 only): a plain DrawPrimitive (not indexed, not UP, the other fields zero) carries 4 words
 * {prim, prim_count, vertices, start_vertex} instead of the 40-byte sa2v_gfx_draw; the worker rebuilds the descriptor
 * (zeroed, so padding and the zero fields are as the front end's memset left them). */
#define DRAW_S_BYTES 16u
typedef struct { uint32_t type, size, delta_off, aux; } rec_hdr;      /* size = whole record, multiple of 8 */
#define A8(n) (((n) + 7u) & ~7u)
#define HDR ((uint32_t)sizeof(rec_hdr))

struct sa2v_gfx_thread {
    sa2v_gfx_backend inner;
    sa2v_gfx_thread_cfg cfg;
    uint8_t *ring; uint32_t size, mask;
    int ring_uid;                               /* Vita memblock (0 = malloc) */
    /* producer side */
    uint32_t head_local, since_kick, need_full, presents_sent, alive;
    uint32_t tail_seen;                         /* the worker's tail as last read: free space is at least size - (head_local - tail_seen) */
    uint32_t head_pub, since_pub;               /* head as last published; records since */
    volatile uint32_t plock;                    /* producer lock: on the producer's own cache line (the worker never touches it) */
    volatile uint32_t want;                     /* gxm_plock: threads waiting for the lock while the owner keeps it */
    int pmode;                                  /* gxm_plock mode (cfg.plock; changed only by the owner between its calls) */
    uint32_t held;                              /* owner-private: 1 = the owner keeps the lock across calls (mode 1) */
    uint32_t incall;                            /* owner-private (mode 1): 1 = inside a producer call (between lock and unlock); a block-hook
                                                 * release (sa2v_gfx_thread_owner_release) must not drop the lock then (pwait's rl_wait_release retake) */
    uintptr_t owner_tp;                         /* the presenting thread's TPIDRURO (0 = not captured yet) */
    int owner_tid;                              /* its kernel thread id (mode 2 cross-check) */
    uint64_t delta_sum, pkt_sum;
    sa2v_gfx_state *mirror;                     /* verify mode */
    sa2v_gfx_state *clear_st;                   /* Wave 14 (producer only): front-end state eligible for fused encode+clear */
    sa2v_gfx_acc_fn acc_fn;                     /* Wave 14 (producer only): folds dirty bits into active d1/rv2/ar accumulators before clear */
    uint8_t pad0[64];
    volatile uint32_t head;                     /* published by the producer (release) */
    uint8_t pad1[60];
    volatile uint32_t tail;                     /* records before it are executed (release, by the worker) */
    uint8_t pad2[60];
    volatile uint32_t sleeping, prod_wait, presents_done, quit_done;
    volatile uint32_t w_sleeps;
    sa2v_plat_sem wsem, psem;
    void (*fill_wait)(uint32_t ticket);         /* the job system's wait (R_DRAW_UP_FILL; set before the first such record) */
    void (*fill_wait2)(uint32_t ticket);        /* neon18: secondary fill wait (ticket bit 31 = 1, e.g. Chao cm_fill worker) */
    /* rq_up (producer side, under the lock): the backend's UP ring (base, bytes per slice, slices); the producer's part of a slice is [0, up_limit) */
    uint8_t *up_base; uint32_t up_slice, up_ns, up_limit, up_pos; int up_ok, up_on, up_mode;
    sa2v_gfx_job *up_jobs[8]; uint32_t up_njobs, up_epoch;   /* native-mt E: jobs holding an UP arena (C-J6); the ring epoch (moves at device create / reset / destroy) */
    sa2v_gfx_inst iv; uint32_t iv_on, inst_fb[16];   /* D2 (worker only): the pending verify item; the guest's fallback matrix as last sent */
    sa2v_gfx_state ws;                          /* the worker's copy of the state */
    /* rv2n (worker only): the blocks v2_def sent, and the scratch state a run is drawn on (allocated at the first use) */
    sa2v_v2_cblk *v2cb; sa2v_v2_rsb *v2rs; sa2v_v2_ssb *v2ss; sa2v_gfx_state *v2s;
    uint8_t v2_live;                                             /* Wave 7 (worker only): t->v2s matches live GXM state */
    uint32_t v2m_misc, v2m_vsf[8], v2m_psf[8], v2m_rs[8];        /* fields diverged between t->v2s and t->ws while v2_live */
    uint16_t v2m_ss[SA2V_GFX_SAMPLERS], v2m_tex;
    uint8_t *run_hdr; uint32_t run_end, run_n;   /* rv2n stage B (producer): the open R_DRAW_RUN record (appendable while it is the last, unpublished record) */
    uint8_t *cb_hdr; uint32_t cb_end, cb_n;      /* Wave 6 (producer): open R_CHAO_BATCH record */
    uint8_t *nb_hdr; uint32_t nb_end, nb_n;      /* Wave 12 (producer): open R_NCX_BATCH record (NCX + NCXH 60 Hz shadows) */
    uint8_t *ab_hdr; uint32_t ab_end, ab_n;      /* Wave 15 (producer): open R_AR_BATCH record (multi-bone AnimReplay v2) */
    uint32_t ncx_carry_dirty, ncx_carry_vsf0, ncx_carry_vsf5, ncx_carry_psf3;   /* R_DRAW_NCX / R_DRAW_S_MTX / R_DRAW_UPO (worker only): dirty bits to carry after restoring ws */
    uint32_t ps100_pend[16]; uint8_t ps100_dirty;               /* Wave 6 (worker only): deferred PS c100..103 */
    uint8_t ws_unconsumed;                                      /* Wave 23 (worker only): t->ws has unconsumed dirty state (R_STATE / R_DRAW_INST MTX_ONLY) */
    uint8_t pad3[64];
    sa2v_gfx_thread_stats st;
};

#define LD(p)  __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define ST(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define XCHG(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define FENCE() __atomic_thread_fence(__ATOMIC_SEQ_CST)
static inline void relax(void) {
#if defined(__arm__) || defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#endif
}

static inline void up_dsb(void) {
#if defined(__arm__)
    __asm__ volatile("dsb" ::: "memory");   /* the uncached writes must have left the core before the worker (another core) tells the GPU to read them */
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
/* -------- worker */
#define ND3_DISCARD() __builtin_expect(sa2v_diag_nod3d == 3, 0)   /* TEST ONLY: see sa2v_diag_nod3d above */
static float grp_buf[SA2V_GRP_MAX * 32u];   /* (worker only) */
static void grp_exec(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx, const sa2v_gfx_grp *gh, const sa2v_gfx_ginst *in) {
    sa2v_gfx_inst it; memset(&it, 0, sizeof it);
    it.vb = gh->vb; it.ib = gh->ib; it.stride = gh->stride; it.base_vertex = gh->base_vertex; it.vertices = gh->vertices; it.start_index = gh->start_index; it.prim_count = gh->prim_count;
    const uint32_t n = gh->n < SA2V_GRP_MAX ? gh->n : SA2V_GRP_MAX;
    sa2v_gfx_grp_n[0]++; sa2v_gfx_grp_n[1] += n; if (n > sa2v_gfx_grp_n[5]) sa2v_gfx_grp_n[5] = n;
    sa2v_gfx_draw d;
    if (b->draw_group && !sa2v_gfx_grp_expand) {
        sa2v_gfx_inst_expand(&t->ws, &it, t->inst_fb, &d);   /* (no matrix: binds stream 0 / indices, builds the descriptor) */
        const float *c66 = t->ws.vsf[sa2v_gfx_grp_mut == 1 ? 65 : 66];
        for (uint32_t i = 0; i < n; i++) {
            uint32_t t1[16], t2[16]; float *o = grp_buf + 32u * i;
            sa2v_gfx_inst_mtx(in[i].m, (in[i].flags & SA2V_INST_P24) != 0, t->inst_fb, t1, t2);
            memcpy(o, t1, 64); memcpy(o + 16, t2, 48); memcpy(o + 28, c66, 16);
        }
        if (b->draw_group(ctx, &t->ws, &d, grp_buf, n) == 0) { sa2v_gfx_grp_n[2]++; return; }
        sa2v_gfx_grp_n[4]++;
    }
    sa2v_gfx_grp_n[3]++;
    const uint32_t ne = sa2v_gfx_grp_mut == 2 && n ? n - 1u : n;
    for (uint32_t i = 0; i < ne; i++) {   /* = ne D2 items with the group's state */
        it.flags = SA2V_INST_MTX | (in[i].flags & SA2V_INST_P24); memcpy(it.m, in[i].m, 64);
        sa2v_gfx_inst_expand(&t->ws, &it, t->inst_fb, &d);
        b->draw(ctx, &t->ws, &d);
    }
}
/* rv2n: one run of direct draws (sa2v_gfx_backend.v2_batch). The state each draw gets is exactly what the land bake's front-end path built
 * (lb_emit_draw in sa2v_landbake.c, starting from the front end's state at the run = t->ws): only blocks / fields that change are written,
 * with the same dirty marks the front end would set; the scratch copy's marks are cleared after each draw as the front end clears its own. */
/* rv2n stage B (docs/RENDERER_V2_N.md): R_DRAW_RUN = [hdr aux=n][n x run_item], no delta. A plain non-indexed draw whose front-end delta is
 * empty or only stream 0 is appended to the open run instead of a record of its own: the worker sets stream 0 per item and draws.
 * run.cfg rv2n_b=1 (default 0). Counters: 0 runs started, 1 draws appended, 2 worker items drawn. */
int sa2v_rv2n_b;
uint32_t sa2v_gfx_run_n[3];
typedef struct { uint32_t prim, count, vertices, start, vb, offset, stride, freq; } run_item;
/* run_tex (ce60-mechgpu, docs/MECHGPU_20261205.md): the mech stages' plain draws mostly change stream 0 + texture 0 + sampler 0's
 * ADDRESSU / ADDRESSV together (delta 0x580), which stage B cannot take. run.cfg run_tex=1: such a draw (delta a subset of stream 0,
 * texture 0, sampler 0 types 1-2) is appended to the run as well, with a run_ext after its run_item (RUN_EXT bit); the worker
 * writes the fields with the dirty marks the delta would give. run_tex=1 also turns the stage B path on. 2 = count-only (no change).
 * Counters: 0 ext items appended, 1 eligible draws (any mode), 2 worker ext items drawn, 3 ext items with texture 0. */
int sa2v_run_tex;
uint32_t sa2v_gfx_runx_n[4];
int sa2v_run_tex_mut;   /* TEST ONLY (tests/test_gfx_thread.c test_run_tex): 1 worker drops the sampler dirty marks, 2 worker drops ADDRESSV,
                         * 3 producer ignores samplers 1-15, 4 producer drops the texture flag */
typedef struct { uint32_t tex0, flags, ss1, ss2; } run_ext;   /* flags: bit 0 texture 0 dirty, bits 1-2 = sampler 0's dirty types 1-2 */
#define RUN_STR 0x80000000u
#define RUN_EXT 0x40000000u
#define RUN_PRIM 0x3FFFFFFFu
static void v2_land_exec(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx, const sa2v_v2_hdr *h); uint32_t sa2v_gfx_v2_n[6];   /* 0 runs, 1 draws, 2 defs, 3 runs dropped (no memory / bad index), 4 cb switches, 5 const regs written */
static inline void v2_leave(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx) {
    if (__builtin_expect(t->v2_live, 0)) {
        if (b->v2_reset) b->v2_reset(ctx);
        t->v2_live = 0;
    }
}
static inline void v2_note_ws_delta(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx) {
    if (__builtin_expect(!t->v2_live, 1)) return;
    const uint32_t d = t->ws.dirty;
    if (!d) return;
    const uint32_t ok_d = SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_DECL | SA2V_DIRTY_RS | SA2V_DIRTY_SAMPLERS |
                          SA2V_DIRTY_TEXTURES | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
    if ((d & ~ok_d) || ((d & SA2V_DIRTY_STREAMS) && (t->ws.stream_dirty & ~1u))) { v2_leave(t, b, ctx); return; }
    t->v2m_misc |= d & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_DECL | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES);
    if (d & SA2V_DIRTY_VSF) for (unsigned i = 0; i < 8u; i++) t->v2m_vsf[i] |= t->ws.vsf_dirty[i];
    if (d & SA2V_DIRTY_PSF) for (unsigned i = 0; i < 8u; i++) t->v2m_psf[i] |= t->ws.psf_dirty[i];
    if (d & SA2V_DIRTY_RS)  for (unsigned i = 0; i < 8u; i++) t->v2m_rs[i]  |= t->ws.rs_dirty[i];
    if (d & SA2V_DIRTY_SAMPLERS) for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) t->v2m_ss[i] |= t->ws.ss_dirty[i];
    if (d & SA2V_DIRTY_TEXTURES) t->v2m_tex |= t->ws.tex_dirty;
}
static void v2_sync_from_ws(sa2v_gfx_thread *t) {
    sa2v_gfx_state *s = t->v2s;
    const sa2v_gfx_state *w = &t->ws;
    const uint32_t mm = t->v2m_misc;
    if (mm & SA2V_DIRTY_VS) { if (s->vs != w->vs) { s->vs = w->vs; s->dirty |= SA2V_DIRTY_VS; } }
    if (mm & SA2V_DIRTY_PS) { if (s->ps != w->ps) { s->ps = w->ps; s->dirty |= SA2V_DIRTY_PS; } }
    if (mm & SA2V_DIRTY_DECL) { if (s->decl != w->decl) { s->decl = w->decl; s->dirty |= SA2V_DIRTY_DECL; } }
    if (mm & SA2V_DIRTY_INDICES) { if (s->indices != w->indices) { s->indices = w->indices; s->dirty |= SA2V_DIRTY_INDICES; } }
    if (mm & SA2V_DIRTY_STREAMS) {
        if (s->stream[0].vb != w->stream[0].vb || s->stream[0].offset != w->stream[0].offset || s->stream[0].stride != w->stream[0].stride || s->stream[0].freq != w->stream[0].freq) {
            s->stream[0] = w->stream[0]; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
        }
    }
    t->v2m_misc = 0;
    for (unsigned i = 0; i < 8u; i++) {
        uint32_t bits = t->v2m_vsf[i];
        if (!bits) continue;
        t->v2m_vsf[i] = 0;
        while (bits) {
            const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
            const unsigned r = (i << 5) | q;
            if (memcmp(s->vsf[r], w->vsf[r], 16)) { memcpy(s->vsf[r], w->vsf[r], 16); s->vsf_dirty[i] |= 1u << q; s->dirty |= SA2V_DIRTY_VSF; }
        }
    }
    for (unsigned i = 0; i < 8u; i++) {
        uint32_t bits = t->v2m_psf[i];
        if (!bits) continue;
        t->v2m_psf[i] = 0;
        while (bits) {
            const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
            const unsigned r = (i << 5) | q;
            if (memcmp(s->psf[r], w->psf[r], 16)) { memcpy(s->psf[r], w->psf[r], 16); s->psf_dirty[i] |= 1u << q; s->dirty |= SA2V_DIRTY_PSF; }
        }
    }
    for (unsigned i = 0; i < 8u; i++) {
        uint32_t bits = t->v2m_rs[i];
        if (!bits) continue;
        t->v2m_rs[i] = 0;
        while (bits) {
            const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
            const unsigned r = (i << 5) | q;
            if (s->rs[r] != w->rs[r]) { s->rs[r] = w->rs[r]; s->rs_dirty[i] |= 1u << q; s->dirty |= SA2V_DIRTY_RS; }
        }
    }
    for (unsigned g = 0; g < SA2V_GFX_SAMPLERS; g++) {
        uint32_t bits = t->v2m_ss[g];
        if (!bits) continue;
        t->v2m_ss[g] = 0;
        while (bits) {
            const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
            if (s->ss[g][q] != w->ss[g][q]) { s->ss[g][q] = w->ss[g][q]; s->ss_dirty[g] |= (uint16_t)(1u << q); s->dirty |= SA2V_DIRTY_SAMPLERS; }
        }
    }
    uint32_t tb = t->v2m_tex;
    if (tb) {
        t->v2m_tex = 0;
        while (tb) {
            const unsigned g = (unsigned)__builtin_ctz(tb); tb &= tb - 1u;
            if (s->tex[g] != w->tex[g]) { s->tex[g] = w->tex[g]; s->tex_dirty |= (uint16_t)(1u << g); s->dirty |= SA2V_DIRTY_TEXTURES; }
        }
    }
}
static inline void v2_reg(float (*regs)[4], uint32_t *mask, uint32_t *v2m, sa2v_gfx_state *s, uint32_t cat, unsigned reg, const float *v) {
    if (!memcmp(regs[reg], v, 16)) return;
    memcpy(regs[reg], v, 16); mask[reg >> 5] |= 1u << (reg & 31u); v2m[reg >> 5] |= 1u << (reg & 31u); s->dirty |= cat; sa2v_gfx_v2_n[5]++;
}
static inline void v2_reg_masked(float (*regs)[4], uint32_t *mask, uint32_t *v2m, sa2v_gfx_state *s, uint32_t cat, unsigned reg, const float *v, uint8_t lmask) {
    if ((lmask & 0xFu) == 0u || (lmask & 0xFu) == 0xFu) { v2_reg(regs, mask, v2m, s, cat, reg, v); return; }
    int chg = 0;
    for (unsigned l = 0; l < 4u; l++) if ((lmask >> l) & 1u) {
        uint32_t a, b; memcpy(&a, &regs[reg][l], 4); memcpy(&b, &v[l], 4);
        if (a != b) { regs[reg][l] = v[l]; chg = 1; }
    }
    if (chg) { mask[reg >> 5] |= 1u << (reg & 31u); v2m[reg >> 5] |= 1u << (reg & 31u); s->dirty |= cat; sa2v_gfx_v2_n[5]++; }
}
int sa2v_gfx_v2_mtx_mut;   /* host tests: 1 = the P24 bit ignored, 2 = rows 4-7 from t1 */
static void v2_exec(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx, const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *xt) {
    if (__builtin_expect(h->n == 0xFFFFFFFFu, 0)) { v2_land_exec(t, b, ctx, h); return; }   /* land_mt record (w_v2_land) */
    if (!h->n) { if (!t->v2_live && t->ws.dirty) t->ws_unconsumed = 1; return; }
    if (!t->v2s) t->v2s = (sa2v_gfx_state *)malloc(sizeof *t->v2s);
    if (!t->v2s || !t->v2cb || !t->v2rs || !t->v2ss || h->n > SA2V_V2_RUN) { sa2v_gfx_v2_n[3]++; if (!t->v2_live && t->ws.dirty) t->ws_unconsumed = 1; return; }
    sa2v_v2_hdr hx;
    if (h->pad[2] & SA2V_V2H_MTX) {   /* worker-side dl_obj expansion (ce60-mbake): rows 0-3 / 4-7 from the matrix and the fallback, as D2 */
        if (!sa2v_gfx_inst_mtx) { sa2v_gfx_v2_n[3]++; if (!t->v2_live && t->ws.dirty) t->ws_unconsumed = 1; return; }
        uint32_t m[16], fb[16], t1[16], t2[16]; memcpy(m, h->cam[0], 64); memcpy(fb, h->cam[4], 64);
        sa2v_gfx_inst_mtx(m, (h->pad[2] & SA2V_V2H_P24) != 0 && sa2v_gfx_v2_mtx_mut != 1, fb, t1, t2);
        memcpy(&hx, h, sizeof hx); memcpy(hx.cam[0], t1, 64); memcpy(hx.cam[4], sa2v_gfx_v2_mtx_mut == 2 ? t1 : t2, 64); h = &hx;
    }
    t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
    t->ws_unconsumed = 0;
    sa2v_gfx_state *s = t->v2s;
    if (!t->v2_live) {
        memcpy(s, &t->ws, sizeof *s);
        s->dirty = 0x3FFFu; memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty); memset(s->ss_dirty, 0xFF, sizeof s->ss_dirty); s->tex_dirty = 0xFFFFu; s->stream_dirty = 0xFFFFu;
        memset(s->vsf_dirty, 0xFF, sizeof s->vsf_dirty); memset(s->psf_dirty, 0xFF, sizeof s->psf_dirty); s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0xFFFFu;
        if (b->v2_reset) b->v2_reset(ctx);
        t->v2m_misc = 0; memset(t->v2m_vsf, 0, sizeof t->v2m_vsf); memset(t->v2m_psf, 0, sizeof t->v2m_psf);
        memset(t->v2m_rs, 0, sizeof t->v2m_rs); memset(t->v2m_ss, 0, sizeof t->v2m_ss); t->v2m_tex = 0;
        t->v2_live = 1;
    } else {
        v2_sync_from_ws(t);
    }
    const sa2v_v2_sh *sh = NULL;
    uint16_t sh_mask = 0u;
    if (__builtin_expect((h->pad[2] & SA2V_V2H_SH) != 0u, 0)) {
        memcpy(&sh, &h->pad[0], sizeof sh);
        if (sh && sh->nsel <= 5u) {
            sh_mask = sh->tex_mask;
            const float v155 = (float)(sh->nsel + 1u);
            if (s->vsf[155][0] != v155) { s->vsf[155][0] = v155; s->vsf_dirty[155 >> 5] |= 1u << (155 & 31u); t->v2m_vsf[155 >> 5] |= 1u << (155 & 31u); s->dirty |= SA2V_DIRTY_VSF; }
            for (unsigned k = 0; k < sh->nsel; k++) {
                const unsigned stg = sh->stage[k];
                if (stg < SA2V_GFX_SAMPLERS) {
                    if (s->tex[stg] != sh->tex[k]) { s->tex[stg] = sh->tex[k]; s->tex_dirty |= (uint16_t)(1u << stg); t->v2m_tex |= (uint16_t)(1u << stg); s->dirty |= SA2V_DIRTY_TEXTURES; }
                    if ((sh->ss_valid >> k) & 1u) {
                        for (unsigned q = 0; q < 7u; q++) {
                            if (s->ss[stg][1u + q] != sh->ss[k][q]) { s->ss[stg][1u + q] = sh->ss[k][q]; s->ss_dirty[stg] |= (uint16_t)(1u << (1u + q)); t->v2m_ss[stg] |= (uint16_t)(1u << (1u + q)); s->dirty |= SA2V_DIRTY_SAMPLERS; }
                        }
                    }
                }
                if ((sh->cm_valid >> k) & 1u) {
                    for (unsigned r = 0; r < 3u; r++) v2_reg(s->vsf, s->vsf_dirty, t->v2m_vsf, s, SA2V_DIRTY_VSF, 164u + 4u * k + r, sh->proj[k][r]);
                }
            }
        }
    }
    unsigned cur_cb = 0xFFFFu, cur_rs = 0xFFFFu, cur_ss = 0xFFFFu;
    for (uint32_t i = 0; i < h->n; i++) {
        const sa2v_v2_item *d = &it[i];
        if (d->cb >= SA2V_V2_TAB || d->rsb >= SA2V_V2_TAB || d->ssb >= SA2V_V2_TAB) { sa2v_gfx_v2_n[3]++; continue; }
        if (d->cb != cur_cb) {
            cur_cb = d->cb; const sa2v_v2_cblk *cb = &t->v2cb[d->cb]; sa2v_gfx_v2_n[4]++;
            if (s->vs != cb->vs) { s->vs = cb->vs; s->dirty |= SA2V_DIRTY_VS; t->v2m_misc |= SA2V_DIRTY_VS; }
            if (s->ps != cb->ps) { s->ps = cb->ps; s->dirty |= SA2V_DIRTY_PS; t->v2m_misc |= SA2V_DIRTY_PS; }
            const uint32_t n = cb->n < SA2V_V2_CREG ? cb->n : SA2V_V2_CREG;
            for (uint32_t c = 0; c < n; c++) {
                const sa2v_v2_creg *r = &cb->r[c]; const float *v = r->kind ? h->cam[(r->kind - 1u) & 15u] : r->v;
                if (r->ps) v2_reg_masked(s->psf, s->psf_dirty, t->v2m_psf, s, SA2V_DIRTY_PSF, r->reg, v, r->lmask);
                else v2_reg_masked(s->vsf, s->vsf_dirty, t->v2m_vsf, s, SA2V_DIRTY_VSF, r->reg, v, r->lmask);
            }
        }
        if (d->rsb != cur_rs) {
            cur_rs = d->rsb; const sa2v_v2_rsb *rb = &t->v2rs[d->rsb];
            for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { uint32_t bits = rb->m[w];
                while (bits) { const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u; const unsigned r = (w << 5) | q;
                    if (s->rs[r] != rb->v[r]) { s->rs[r] = rb->v[r]; s->rs_dirty[w] |= 1u << q; t->v2m_rs[w] |= 1u << q; s->dirty |= SA2V_DIRTY_RS; } } }
        }
        if (d->ssb != cur_ss) {
            cur_ss = d->ssb; const sa2v_v2_ssb *sb = &t->v2ss[d->ssb];
            for (unsigned g = 0; g < SA2V_V2_NSTG; g++) { uint32_t bits = (sh_mask >> g & 1u) ? 0u : (sb->m[g] & ~1u);
                while (bits) { const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
                    if (s->ss[g][q] != sb->v[g][q]) { s->ss[g][q] = sb->v[g][q]; s->ss_dirty[g] |= (uint16_t)(1u << q); t->v2m_ss[g] |= (uint16_t)(1u << q); s->dirty |= SA2V_DIRTY_SAMPLERS; } } }
        }
        for (unsigned g = 0; g < SA2V_V2_NSTG; g++) if (!(sh_mask >> g & 1u) && (d->texm >> g & 1u) && s->tex[g] != d->tex[g]) { s->tex[g] = d->tex[g]; s->tex_dirty |= (uint16_t)(1u << g); t->v2m_tex |= (uint16_t)(1u << g); s->dirty |= SA2V_DIRTY_TEXTURES; }
        if (s->decl != d->decl) { s->decl = d->decl; s->dirty |= SA2V_DIRTY_DECL; t->v2m_misc |= SA2V_DIRTY_DECL; }
        const sa2v_v2_iext *x = xt ? &xt[i] : NULL; const uint32_t xf = x ? x->flags : 0u;
        sa2v_gfx_draw g; memset(&g, 0, sizeof g);
        if (__builtin_expect(xf & SA2V_V2X_PLACED, 0)) {   /* ce60-mbake: vertex / index bytes already in this frame's UP ring slice */
            if (!b->draw_up_placed) { sa2v_gfx_v2_n[3]++; continue; }
            g.prim = d->prim; g.prim_count = d->count; g.stride = d->stride; g.up = 1; g.min_vertex = x->min_vertex;
            g.vertices = x->vertices ? x->vertices : (x->vbytes / (d->stride ? d->stride : 1u));
            if (x->ibytes) { g.indexed = 1; g.index_format = x->index_format; }
            if (!ND3_DISCARD()) b->draw_up_placed(ctx, s, &g, x->voff, x->vbytes, x->ioff, x->ibytes, x->max_index);
            clear_masks(s); s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
            sa2v_gfx_v2_n[1]++;
            continue;
        }
        if (s->stream[0].vb != d->vb || s->stream[0].stride != d->stride || s->stream[0].offset) {
            s->stream[0].vb = d->vb; s->stream[0].offset = 0; s->stream[0].stride = d->stride; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; t->v2m_misc |= SA2V_DIRTY_STREAMS; }
        if (__builtin_expect(xf & SA2V_V2X_IDX, 0)) {      /* ce60-mbake: indexed vertex-buffer draw */
            if (s->indices != x->ib) { s->indices = x->ib; s->dirty |= SA2V_DIRTY_INDICES; t->v2m_misc |= SA2V_DIRTY_INDICES; }
            g.prim = d->prim; g.prim_count = d->count; g.indexed = 1; g.base_vertex = x->base_vertex; g.min_vertex = x->min_vertex;
            g.vertices = x->vertices; g.start_index = x->start_index;
        } else {
            g.prim = d->prim; g.start_vertex = d->start; g.prim_count = d->count; g.vertices = d->prim == 4u ? 3u * d->count : d->count + 2u;
        }
        if (!ND3_DISCARD()) b->draw(ctx, s, &g);
        clear_masks(s); s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
        sa2v_gfx_v2_n[1]++;
    }
    sa2v_gfx_v2_n[0]++;
} /* Wave 15 R_AR_BATCH: execute nbones consecutive AnimReplay v2 bones on t->v2s with ONE initial v2_sync_from_ws and shared cur_rs/cur_ss across bones */
static void ar_batch_exec(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx, const uint8_t *q, uint32_t nbones) {
    if (!nbones) return;
    if (!t->v2s) t->v2s = (sa2v_gfx_state *)malloc(sizeof *t->v2s);
    if (!t->v2s || !t->v2cb || !t->v2rs || !t->v2ss) { sa2v_gfx_v2_n[3] += nbones; return; }
    t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
    t->ws_unconsumed = 0;
    sa2v_gfx_state *s = t->v2s;
    if (!t->v2_live) {
        memcpy(s, &t->ws, sizeof *s);
        s->dirty = 0x3FFFu; memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty); memset(s->ss_dirty, 0xFF, sizeof s->ss_dirty); s->tex_dirty = 0xFFFFu; s->stream_dirty = 0xFFFFu;
        memset(s->vsf_dirty, 0xFF, sizeof s->vsf_dirty); memset(s->psf_dirty, 0xFF, sizeof s->psf_dirty); s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0xFFFFu;
        if (b->v2_reset) b->v2_reset(ctx);
        t->v2m_misc = 0; memset(t->v2m_vsf, 0, sizeof t->v2m_vsf); memset(t->v2m_psf, 0, sizeof t->v2m_psf);
        memset(t->v2m_rs, 0, sizeof t->v2m_rs); memset(t->v2m_ss, 0, sizeof t->v2m_ss); t->v2m_tex = 0;
        t->v2_live = 1;
    } else {
        v2_sync_from_ws(t);
    }
    unsigned cur_rs = 0xFFFFu, cur_ss = 0xFFFFu;
    for (uint32_t bi = 0; bi < nbones; bi++) {
        const sa2v_v2_hdr *h = (const sa2v_v2_hdr *)q;
        const uint32_t hn = h->n;
        const sa2v_v2_item *it = (const sa2v_v2_item *)(q + A8(sizeof *h));
        const uint32_t fi = A8(hn * (uint32_t)sizeof *it);
        const sa2v_v2_iext *xt = (const sa2v_v2_iext *)((const uint8_t *)it + fi);
        q += A8(sizeof *h) + fi + A8(hn * (uint32_t)sizeof *xt);
        if (!hn || hn > SA2V_V2_RUN) { sa2v_gfx_v2_n[3]++; continue; }
        sa2v_v2_hdr hx;
        if (h->pad[2] & SA2V_V2H_MTX) {
            if (!sa2v_gfx_inst_mtx) { sa2v_gfx_v2_n[3]++; continue; }
            uint32_t m[16], fb[16], t1[16], t2[16]; memcpy(m, h->cam[0], 64); memcpy(fb, h->cam[4], 64);
            sa2v_gfx_inst_mtx(m, (h->pad[2] & SA2V_V2H_P24) != 0 && sa2v_gfx_v2_mtx_mut != 1, fb, t1, t2);
            memcpy(&hx, h, sizeof hx); memcpy(hx.cam[0], t1, 64); memcpy(hx.cam[4], sa2v_gfx_v2_mtx_mut == 2 ? t1 : t2, 64); h = &hx;
        }
        unsigned cur_cb = 0xFFFFu;   /* MUST reset per bone so h->cam bone matrix always loads! */
        for (uint32_t i = 0; i < hn; i++) {
            const sa2v_v2_item *d = &it[i];
            if (d->cb >= SA2V_V2_TAB || d->rsb >= SA2V_V2_TAB || d->ssb >= SA2V_V2_TAB) { sa2v_gfx_v2_n[3]++; continue; }
            if (d->cb != cur_cb) {
                cur_cb = d->cb; const sa2v_v2_cblk *cb = &t->v2cb[d->cb]; sa2v_gfx_v2_n[4]++;
                if (s->vs != cb->vs) { s->vs = cb->vs; s->dirty |= SA2V_DIRTY_VS; t->v2m_misc |= SA2V_DIRTY_VS; }
                if (s->ps != cb->ps) { s->ps = cb->ps; s->dirty |= SA2V_DIRTY_PS; t->v2m_misc |= SA2V_DIRTY_PS; }
                const uint32_t n = cb->n < SA2V_V2_CREG ? cb->n : SA2V_V2_CREG;
                for (uint32_t c = 0; c < n; c++) {
                    const sa2v_v2_creg *r = &cb->r[c]; const float *v = r->kind ? h->cam[(r->kind - 1u) & 15u] : r->v;
                    if (r->ps) v2_reg_masked(s->psf, s->psf_dirty, t->v2m_psf, s, SA2V_DIRTY_PSF, r->reg, v, r->lmask);
                    else v2_reg_masked(s->vsf, s->vsf_dirty, t->v2m_vsf, s, SA2V_DIRTY_VSF, r->reg, v, r->lmask);
                }
            }
            if (d->rsb != cur_rs) {
                cur_rs = d->rsb; const sa2v_v2_rsb *rb = &t->v2rs[d->rsb];
                for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { uint32_t bits = rb->m[w];
                    while (bits) { const unsigned qi = (unsigned)__builtin_ctz(bits); bits &= bits - 1u; const unsigned r = (w << 5) | qi;
                        if (s->rs[r] != rb->v[r]) { s->rs[r] = rb->v[r]; s->rs_dirty[w] |= 1u << qi; t->v2m_rs[w] |= 1u << qi; s->dirty |= SA2V_DIRTY_RS; } } }
            }
            if (d->ssb != cur_ss) {
                cur_ss = d->ssb; const sa2v_v2_ssb *sb = &t->v2ss[d->ssb];
                for (unsigned g = 0; g < SA2V_V2_NSTG; g++) { uint32_t bits = sb->m[g] & ~1u;
                    while (bits) { const unsigned qi = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
                        if (s->ss[g][qi] != sb->v[g][qi]) { s->ss[g][qi] = sb->v[g][qi]; s->ss_dirty[g] |= (uint16_t)(1u << qi); t->v2m_ss[g] |= (uint16_t)(1u << qi); s->dirty |= SA2V_DIRTY_SAMPLERS; } } }
            }
            for (unsigned g = 0; g < SA2V_V2_NSTG; g++) if ((d->texm >> g & 1u) && s->tex[g] != d->tex[g]) { s->tex[g] = d->tex[g]; s->tex_dirty |= (uint16_t)(1u << g); t->v2m_tex |= (uint16_t)(1u << g); s->dirty |= SA2V_DIRTY_TEXTURES; }
            if (s->decl != d->decl) { s->decl = d->decl; s->dirty |= SA2V_DIRTY_DECL; t->v2m_misc |= SA2V_DIRTY_DECL; }
            const sa2v_v2_iext *x = &xt[i];
            if (s->stream[0].vb != d->vb || s->stream[0].stride != d->stride || s->stream[0].offset) {
                s->stream[0].vb = d->vb; s->stream[0].offset = 0; s->stream[0].stride = d->stride; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; t->v2m_misc |= SA2V_DIRTY_STREAMS;
            }
            if (s->indices != x->ib) { s->indices = x->ib; s->dirty |= SA2V_DIRTY_INDICES; t->v2m_misc |= SA2V_DIRTY_INDICES; }
            sa2v_gfx_draw g; memset(&g, 0, sizeof g);
            g.prim = d->prim; g.prim_count = d->count; g.indexed = 1; g.base_vertex = x->base_vertex; g.min_vertex = x->min_vertex;
            g.vertices = x->vertices; g.start_index = x->start_index;
            if (!ND3_DISCARD()) b->draw(ctx, s, &g);
            clear_masks(s); s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
            sa2v_gfx_v2_n[1]++;
        }
        sa2v_gfx_v2_n[0]++;
        sa2v_gfx_ar_n[2]++;
    }
}
/* land_mt (native/sa2v_landmt.c): an R_V2_BATCH record whose header has n = ~0, pad[0] = bytes, the callback in cam[0], then the caller's record by value. The worker asks the callback for runs until it returns 0 and executes each exactly as an R_V2_BATCH record at this position (the record's state delta was applied by exec). */ static __attribute__((noinline)) void v2_land_exec(sa2v_gfx_thread *t, const sa2v_gfx_backend *b, void *ctx, const sa2v_v2_hdr *h) { static sa2v_v2_hdr lh; static sa2v_v2_item li[SA2V_V2_RUN]; sa2v_v2_land_fn fn; memcpy(&fn, h->cam, sizeof fn); const uint8_t *rec = (const uint8_t *)h + A8(sizeof *h); uint32_t cur = 0; int ran = 0; while (fn && fn(rec, h->pad[0], &lh, li, &cur)) { if (lh.n && lh.n <= SA2V_V2_RUN) { v2_exec(t, b, ctx, &lh, li, NULL); ran = 1; } } if (!ran && !t->v2_live && t->ws.dirty) t->ws_unconsumed = 1; }
static void v2_def_exec(sa2v_gfx_thread *t, uint32_t kind, uint32_t idx, const uint8_t *p, uint32_t bytes) {
    if (!t->v2cb) { t->v2cb = (sa2v_v2_cblk *)calloc(SA2V_V2_TAB, sizeof *t->v2cb); t->v2rs = (sa2v_v2_rsb *)calloc(SA2V_V2_TAB, sizeof *t->v2rs); t->v2ss = (sa2v_v2_ssb *)calloc(SA2V_V2_TAB, sizeof *t->v2ss); }
    if (!t->v2cb || !t->v2rs || !t->v2ss || idx >= SA2V_V2_TAB) { sa2v_gfx_v2_n[3]++; return; }
    void *dst = kind == SA2V_V2_DEF_CB ? (void *)&t->v2cb[idx] : kind == SA2V_V2_DEF_RSB ? (void *)&t->v2rs[idx] : kind == SA2V_V2_DEF_SSB ? (void *)&t->v2ss[idx] : NULL;
    const uint32_t cap = kind == SA2V_V2_DEF_CB ? sizeof(sa2v_v2_cblk) : kind == SA2V_V2_DEF_RSB ? sizeof(sa2v_v2_rsb) : sizeof(sa2v_v2_ssb);
    if (!dst || bytes > cap) { sa2v_gfx_v2_n[3]++; return; }
    memset(dst, 0, cap); memcpy(dst, p, bytes); sa2v_gfx_v2_n[2]++;
}
static inline void ncx_flush_carry(sa2v_gfx_thread *t) {
    if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
        t->ws.dirty |= t->ncx_carry_dirty;
        if (t->ncx_carry_vsf0) t->ws.vsf_dirty[0] |= t->ncx_carry_vsf0;
        if (t->ncx_carry_vsf5) t->ws.vsf_dirty[5] |= t->ncx_carry_vsf5;
        if (t->ncx_carry_psf3) t->ws.psf_dirty[3] |= t->ncx_carry_psf3;
        if (t->ncx_carry_dirty & SA2V_DIRTY_STREAMS) t->ws.stream_dirty |= 1u;
        t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
    }
}
static inline void ps100_on_delta(sa2v_gfx_thread *t) {
    if (__builtin_expect(t->ps100_dirty && (t->ws.dirty & SA2V_DIRTY_PSF) && (t->ws.psf_dirty[3] & 0xF0u), 0)) {
        for (uint32_t i = 0; i < 4u; i++)
            if (!(t->ws.psf_dirty[3] & (0x10u << i))) { memcpy(t->ws.psf[100u + i], t->ps100_pend + 4u * i, 16); t->ws.psf_dirty[3] |= (0x10u << i); }
        t->ps100_dirty = 0;
    }
}
static inline void ps100_flush(sa2v_gfx_thread *t) {
    if (__builtin_expect(t->ps100_dirty != 0u, 0)) {
        for (uint32_t i = 0; i < 4u; i++) inst_reg(t->ws.psf, t->ws.psf_dirty, 100u + i, t->ps100_pend + 4u * i, &t->ws, SA2V_DIRTY_PSF);
        t->ps100_dirty = 0;
    }
}
static void exec(sa2v_gfx_thread *t, const uint8_t *r) {
    const rec_hdr *h = (const rec_hdr *)r;
    const sa2v_gfx_backend *b = &t->inner;
    void *ctx = b->ctx;
    if (h->delta_off) {
        PHASE(0xFD0031u);
        if (__builtin_expect(t->ws_unconsumed, 0)) sa2v_gfx_delta_apply_merge(&t->ws, (const uint32_t *)(r + h->delta_off));
        else sa2v_gfx_delta_apply(&t->ws, (const uint32_t *)(r + h->delta_off));
        ps100_on_delta(t); v2_note_ws_delta(t, b, ctx);
    }
    const uint8_t *p = r + HDR;
    if (h->type != R_V2_BATCH && h->type != R_AR_BATCH && h->type != R_V2_DEF && h->type != R_STATE && h->type != R_SPLICE) v2_leave(t, b, ctx);
    switch (h->type) {
    case R_STATE: if (t->ws.dirty) t->ws_unconsumed = 1; break;
    case R_BEGIN: b->begin_scene(ctx); break;
    case R_END: b->end_scene(ctx); break;
    case R_CLEAR: {
        sa2v_gfx_clear c; memcpy(&c, p, sizeof c);
        c.rects = h->aux ? (const sa2v_gfx_rect *)(p + A8(sizeof c)) : NULL;   /* same NULL-ness as the caller's */
        t->ws_unconsumed = 0;
        b->clear(ctx, &t->ws, &c); break;
    }
    case R_DRAW:
        if (__builtin_expect(t->iv_on, 0)) {   /* d2=2: the stock record of the strip a verify item described */
            const uint32_t bad = inst_verify(&t->ws, &t->iv, t->inst_fb, (const sa2v_gfx_draw *)p); t->iv_on = 0;
            if (bad) { sa2v_gfx_inst_n[5]++; sa2v_gfx_inst_n[6] |= bad; } else sa2v_gfx_inst_n[4]++;
        }
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break; b->draw(ctx, &t->ws, (const sa2v_gfx_draw *)p); break;
    case R_DRAW_NCX: {
        const sa2v_gfx_ncx *nx = (const sa2v_gfx_ncx *)p;
        sa2v_gfx_state *s = &t->ws;
        const uint32_t fl = nx->flags;
        const uint32_t m_vsf0 = (fl & SA2V_NCX_F_NRM) ? 0x7007u : 7u;
        const uint32_t m_vsf5 = ((fl & SA2V_NCX_F_PROJ) ? 0x00777770u : 0u) | ((fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) ? 7u : 0u);
        if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
            const uint32_t rem0 = t->ncx_carry_vsf0 & ~m_vsf0;
            const uint32_t rem5 = t->ncx_carry_vsf5 & ~m_vsf5;
            if (rem0) { s->vsf_dirty[0] |= rem0; s->dirty |= SA2V_DIRTY_VSF; }
            if (rem5) { s->vsf_dirty[5] |= rem5; s->dirty |= SA2V_DIRTY_VSF; }
            if (t->ncx_carry_psf3) { s->psf_dirty[3] |= t->ncx_carry_psf3; s->dirty |= SA2V_DIRTY_PSF; }
            t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
        }
        float sv0[3][4], sv12[3][4], svp[19][4], svt[3][4];
        memcpy(sv0, s->vsf[0], 48);
        for (unsigned r_ = 0; r_ < 3u; r_++) memcpy(s->vsf[r_], nx->m12 + 4u * r_, 16);
        if (fl & SA2V_NCX_F_NRM) {
            memcpy(sv12, s->vsf[12], 48);
            for (unsigned r_ = 0; r_ < 3u; r_++) memcpy(s->vsf[12u + r_], nx->m12 + 4u * r_, 12);
        }
        if (fl & SA2V_NCX_F_PROJ) {
            memcpy(svp, s->vsf[164], sizeof svp);
            const float *m = nx->m12;
            for (unsigned r_ = 0; r_ < 19u; r_++) {
                if ((r_ & 3u) == 3u) continue;
                const float x = svp[r_][0], y = svp[r_][1], z = svp[r_][2]; float *o = s->vsf[164u + r_];
                o[0] = (x * m[0] + y * m[4]) + z * m[8];
                o[1] = (x * m[1] + y * m[5]) + z * m[9];
                o[2] = (x * m[2] + y * m[6]) + z * m[10];
                o[3] = ((x * m[3] + y * m[7]) + z * m[11]) + svp[r_][3];
            }
        }
        if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) {
            memcpy(svt, s->vsf[160], sizeof svt);
            const float *m = nx->m12;
            const int is_tg2 = (fl & SA2V_NCX_F_TG2) != 0;
            for (unsigned r_ = 0; r_ < 3u; r_++) {
                const float x = svt[r_][0], y = svt[r_][1], z = svt[r_][2]; float *o = s->vsf[160u + r_];
                o[0] = (x * m[0] + y * m[4]) + z * m[8];
                o[1] = (x * m[1] + y * m[5]) + z * m[9];
                o[2] = (x * m[2] + y * m[6]) + z * m[10];
                o[3] = is_tg2 ? ((x * m[3] + y * m[7]) + z * m[11]) + svt[r_][3] : svt[r_][3];
            }
        }
        const uint32_t old_ib = s->indices;
        s->stream[0].vb = nx->vb; s->stream[0].offset = 0; s->stream[0].stride = nx->stride;
        s->indices = nx->ib;
        s->vsf_dirty[0] |= m_vsf0;
        if (m_vsf5) s->vsf_dirty[5] |= m_vsf5;
        s->stream_dirty |= 1u;
        s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
        ps100_flush(t);
        if (!ND3_DISCARD()) b->draw(ctx, s, &nx->draw);
        memcpy(s->vsf[0], sv0, 48);
        if (fl & SA2V_NCX_F_NRM) memcpy(s->vsf[12], sv12, 48);
        if (fl & SA2V_NCX_F_PROJ) memcpy(s->vsf[164], svp, sizeof svp);
        if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) memcpy(s->vsf[160], svt, sizeof svt);
        s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0;
        s->indices = old_ib;
        t->ncx_carry_vsf0 = m_vsf0;
        t->ncx_carry_vsf5 = m_vsf5;
        t->ncx_carry_dirty = SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
        t->ws_unconsumed = 0;
        sa2v_gfx_ncx_n[1]++;
        break;
    }
    case R_NCX_BATCH: {
        sa2v_gfx_state *s = &t->ws;
        const uint8_t *q = p;
        for (uint32_t bi = 0; bi < h->aux; bi++) {
            const ncx_batch_ent *e = (const ncx_batch_ent *)q;
            const uint32_t db = e->delta_bytes;
            if (db) {
                if (__builtin_expect(t->ws_unconsumed, 0)) sa2v_gfx_delta_apply_merge(s, (const uint32_t *)(q + sizeof *e));
                else sa2v_gfx_delta_apply(s, (const uint32_t *)(q + sizeof *e));
                ps100_on_delta(t);
            } else if (!t->ws_unconsumed) { clear_masks(s); }
            t->ws_unconsumed = 0;
            const sa2v_gfx_ncx *nx = &e->nx;
            const uint32_t fl = nx->flags;
            const uint32_t m_vsf0 = (fl & SA2V_NCX_F_NRM) ? 0x7007u : 7u;
            const uint32_t m_vsf5 = ((fl & SA2V_NCX_F_PROJ) ? 0x00777770u : 0u) | ((fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) ? 7u : 0u);
            if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
                const uint32_t rem0 = t->ncx_carry_vsf0 & ~m_vsf0;
                const uint32_t rem5 = t->ncx_carry_vsf5 & ~m_vsf5;
                if (rem0) { s->vsf_dirty[0] |= rem0; s->dirty |= SA2V_DIRTY_VSF; }
                if (rem5) { s->vsf_dirty[5] |= rem5; s->dirty |= SA2V_DIRTY_VSF; }
                if (t->ncx_carry_psf3) { s->psf_dirty[3] |= t->ncx_carry_psf3; s->dirty |= SA2V_DIRTY_PSF; }
                t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
            }
            float sv0[3][4], sv12[3][4], svp[19][4], svt[3][4];
            memcpy(sv0, s->vsf[0], 48);
            for (unsigned r_ = 0; r_ < 3u; r_++) memcpy(s->vsf[r_], nx->m12 + 4u * r_, 16);
            if (fl & SA2V_NCX_F_NRM) {
                memcpy(sv12, s->vsf[12], 48);
                for (unsigned r_ = 0; r_ < 3u; r_++) memcpy(s->vsf[12u + r_], nx->m12 + 4u * r_, 12);
            }
            if (fl & SA2V_NCX_F_PROJ) {
                memcpy(svp, s->vsf[164], sizeof svp);
                const float *m = nx->m12;
                for (unsigned r_ = 0; r_ < 19u; r_++) {
                    if ((r_ & 3u) == 3u) continue;
                    const float x = svp[r_][0], y = svp[r_][1], z = svp[r_][2]; float *o = s->vsf[164u + r_];
                    o[0] = (x * m[0] + y * m[4]) + z * m[8];
                    o[1] = (x * m[1] + y * m[5]) + z * m[9];
                    o[2] = (x * m[2] + y * m[6]) + z * m[10];
                    o[3] = ((x * m[3] + y * m[7]) + z * m[11]) + svp[r_][3];
                }
            }
            if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) {
                memcpy(svt, s->vsf[160], sizeof svt);
                const float *m = nx->m12;
                const int is_tg2 = (fl & SA2V_NCX_F_TG2) != 0;
                for (unsigned r_ = 0; r_ < 3u; r_++) {
                    const float x = svt[r_][0], y = svt[r_][1], z = svt[r_][2]; float *o = s->vsf[160u + r_];
                    o[0] = (x * m[0] + y * m[4]) + z * m[8];
                    o[1] = (x * m[1] + y * m[5]) + z * m[9];
                    o[2] = (x * m[2] + y * m[6]) + z * m[10];
                    o[3] = is_tg2 ? ((x * m[3] + y * m[7]) + z * m[11]) + svt[r_][3] : svt[r_][3];
                }
            }
            const uint32_t old_ib = s->indices;
            s->stream[0].vb = nx->vb; s->stream[0].offset = 0; s->stream[0].stride = nx->stride;
            s->indices = nx->ib;
            s->vsf_dirty[0] |= m_vsf0;
            if (m_vsf5) s->vsf_dirty[5] |= m_vsf5;
            s->stream_dirty |= 1u;
            s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
            ps100_flush(t);
            if (!ND3_DISCARD()) b->draw(ctx, s, &nx->draw);
            memcpy(s->vsf[0], sv0, 48);
            if (fl & SA2V_NCX_F_NRM) memcpy(s->vsf[12], sv12, 48);
            if (fl & SA2V_NCX_F_PROJ) memcpy(s->vsf[164], svp, sizeof svp);
            if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) memcpy(s->vsf[160], svt, sizeof svt);
            s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0;
            s->indices = old_ib;
            t->ncx_carry_vsf0 = m_vsf0;
            t->ncx_carry_vsf5 = m_vsf5;
            t->ncx_carry_dirty = SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
            sa2v_gfx_ncx_n[1]++;
            q += sizeof *e + db;
        }
        break;
    }
    case R_DRAW_INST: {
        const sa2v_gfx_inst *it = (const sa2v_gfx_inst *)p;
        if (it->flags & SA2V_INST_FB) { memcpy(t->inst_fb, it->m, 64); sa2v_gfx_inst_n[2]++; break; }
        if (it->flags & SA2V_INST_VERIFY) { if (t->iv_on) sa2v_gfx_inst_n[7]++; t->iv = *it; t->iv_on = 1; sa2v_gfx_inst_n[3]++; break; }
        if (it->flags & SA2V_INST_MTX_ONLY) {
            if (it->flags & SA2V_INST_MTX) {
                uint32_t t1[16], t2[16];
                sa2v_gfx_inst_mtx(it->m, (it->flags & SA2V_INST_P24) != 0, t->inst_fb, t1, t2);
                for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, i, t1 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
                for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.psf, t->ws.psf_dirty, 100u + i, t1 + 4u * i, &t->ws, SA2V_DIRTY_PSF);
                t->ps100_dirty = 0;
                for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, 12u + i, t2 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
                sa2v_gfx_inst_n[1]++;
            }
            if (t->ws.dirty) t->ws_unconsumed = 1;
            break;
        }
        const uint32_t old_ib = t->ws.indices;
        sa2v_gfx_draw d; sa2v_gfx_inst_expand(&t->ws, it, t->inst_fb, &d);
        if ((it->flags & (SA2V_INST_MTX | SA2V_INST_NO_PS100)) == (SA2V_INST_MTX | SA2V_INST_NO_PS100)) {
            memcpy(t->ps100_pend, t->ws.vsf[0], 64); t->ps100_dirty = 1;
        } else if (it->flags & SA2V_INST_MTX) {
            t->ps100_dirty = 0;
        } else if (!(it->flags & SA2V_INST_NO_PS100)) {
            ps100_flush(t);
        }
        sa2v_gfx_inst_n[0]++; if (it->flags & SA2V_INST_MTX) sa2v_gfx_inst_n[1]++;
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (!ND3_DISCARD()) b->draw(ctx, &t->ws, &d);
        t->ws.stream[0].vb = 0; t->ws.stream[0].offset = 0; t->ws.stream[0].stride = 0;
        t->ws.indices = old_ib;
        t->ncx_carry_dirty |= SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
        break;
    }
    case R_CHAO_BATCH: {
        sa2v_gfx_state *s = &t->ws;
        uint32_t old_ib = s->indices;
        const uint8_t *q = p;
        for (uint32_t bi = 0; bi < h->aux; bi++) {
            const chao_batch_ent *e = (const chao_batch_ent *)q;
            const uint32_t db = e->delta_bytes;
            if (db) {
                if (__builtin_expect(t->ws_unconsumed, 0)) sa2v_gfx_delta_apply_merge(s, (const uint32_t *)(q + sizeof *e));
                else sa2v_gfx_delta_apply(s, (const uint32_t *)(q + sizeof *e));
                ps100_on_delta(t);
            } else if (!t->ws_unconsumed) { clear_masks(s); }
            t->ws_unconsumed = 0;
            if (s->dirty & SA2V_DIRTY_INDICES) old_ib = s->indices;
            const sa2v_gfx_inst *it = &e->inst;
            sa2v_gfx_draw d;
            sa2v_gfx_inst_expand(s, it, t->inst_fb, &d);
            if (bi == 0u) ncx_flush_carry(t);
            if ((it->flags & (SA2V_INST_MTX | SA2V_INST_NO_PS100)) == (SA2V_INST_MTX | SA2V_INST_NO_PS100)) {
                memcpy(t->ps100_pend, s->vsf[0], 64); t->ps100_dirty = 1;
            } else if (it->flags & SA2V_INST_MTX) {
                t->ps100_dirty = 0;
            } else if (!(it->flags & SA2V_INST_NO_PS100)) {
                ps100_flush(t);
            }
            sa2v_gfx_inst_n[0]++; if (it->flags & SA2V_INST_MTX) sa2v_gfx_inst_n[1]++;
            if (!ND3_DISCARD()) b->draw(ctx, s, &d);
            q += sizeof *e + db;
        }
        s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0;
        s->indices = old_ib;
        t->ncx_carry_dirty |= SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
        break;
    }
    case R_V2_DEF: { uint32_t k[2]; memcpy(k, p, 8); v2_def_exec(t, k[0], k[1], p + 8, h->aux); break; }
    case R_DRAW_RUN: {
        const run_item *it = (const run_item *)p; sa2v_gfx_state *s = &t->ws;
        for (uint32_t i = 0; i < h->aux; i++) {
            const run_item *q = it;
            it++;
            if (!t->ws_unconsumed) clear_masks(s);
            t->ws_unconsumed = 0;
            if (q->prim & RUN_STR) {   /* the front end had stream 0 dirty: same dirty marks as the delta would give */
                s->stream[0].vb = q->vb; s->stream[0].offset = q->offset; s->stream[0].stride = q->stride; s->stream[0].freq = q->freq;
                s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; }
            if (q->prim & RUN_EXT) {   /* run_tex: texture 0 / sampler 0 address modes, as the delta's sections would write them */
                const run_ext *x = (const run_ext *)(const void *)it; it = (const run_item *)(const void *)(x + 1);
                if (x->flags & 1u) { s->tex[0] = x->tex0; s->tex_dirty |= 1u; s->dirty |= SA2V_DIRTY_TEXTURES; }
                if (x->flags & 6u) { if (sa2v_run_tex_mut != 1) { s->ss_dirty[0] |= (uint16_t)(x->flags & 6u); s->dirty |= SA2V_DIRTY_SAMPLERS; }
                                     if (x->flags & 2u) s->ss[0][1] = x->ss1;
                                     if ((x->flags & 4u) && sa2v_run_tex_mut != 2) s->ss[0][2] = x->ss2; }
                sa2v_gfx_runx_n[2]++;
            }
            ps100_flush(t);
            ncx_flush_carry(t);
            if (ND3_DISCARD()) continue;
            sa2v_gfx_draw d; memset(&d, 0, sizeof d);
            d.prim = q->prim & RUN_PRIM; d.prim_count = q->count; d.vertices = q->vertices; d.start_vertex = q->start;
            b->draw(ctx, s, &d);
        }
        sa2v_gfx_run_n[2] += h->aux; break;
    }
    case R_V2_BATCH: { const sa2v_v2_hdr *vh = (const sa2v_v2_hdr *)p; const sa2v_v2_item *vi = (const sa2v_v2_item *)(p + A8(sizeof *vh));   /* pad[1] == 1 (v2_batch_x): the n item extensions follow the items */
        ps100_flush(t);
        v2_exec(t, b, ctx, vh, vi, vh->n != 0xFFFFFFFFu && vh->pad[1] == 1u ? (const sa2v_v2_iext *)((const uint8_t *)vi + A8(vh->n * (uint32_t)sizeof *vi)) : NULL); break; }
    case R_AR_BATCH: {
        const uint32_t db = *(const uint32_t *)p;
        if (db) {
            PHASE(0xFD0031u);
            if (__builtin_expect(t->ws_unconsumed, 0)) sa2v_gfx_delta_apply_merge(&t->ws, (const uint32_t *)(p + 8u));
            else sa2v_gfx_delta_apply(&t->ws, (const uint32_t *)(p + 8u));
            ps100_on_delta(t); v2_note_ws_delta(t, b, ctx);
        }
        ps100_flush(t);
        ar_batch_exec(t, b, ctx, p + 8u + db, h->aux);
        break;
    }
    case R_DRAW_GROUP: {
        const sa2v_gfx_grp *gh = (const sa2v_gfx_grp *)p;
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break;
        grp_exec(t, b, ctx, gh, (const sa2v_gfx_ginst *)(p + A8(sizeof *gh)));
        break;
    }
    case R_DRAW_S: {
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break;
        const uint32_t *q = (const uint32_t *)p;
        sa2v_gfx_draw d; memset(&d, 0, sizeof d);
        d.prim = q[0]; d.prim_count = q[1]; d.vertices = q[2]; d.start_vertex = q[3];
        b->draw(ctx, &t->ws, &d); break;
    }
    case R_DRAW_S_MTX: {
        const uint32_t *q = (const uint32_t *)p;
        const uint32_t *mm = q + 4;
        uint32_t t1[16], t2[16];
        sa2v_gfx_inst_mtx(mm + 1, (mm[0] & SA2V_INST_P24) != 0, t->inst_fb, t1, t2);
        ps100_flush(t);
        if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
            if (t->ncx_carry_vsf5) { t->ws.vsf_dirty[5] |= t->ncx_carry_vsf5; t->ws.dirty |= SA2V_DIRTY_VSF; }
            if (t->ncx_carry_dirty & SA2V_DIRTY_STREAMS) { t->ws.stream_dirty |= 1u; t->ws.dirty |= SA2V_DIRTY_STREAMS; }
            if (t->ncx_carry_dirty & SA2V_DIRTY_INDICES) t->ws.dirty |= SA2V_DIRTY_INDICES;
            t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
        }
        float sv0[4][4], sv12[4][4], svp[4][4];
        memcpy(sv0, t->ws.vsf[0], 64);
        memcpy(sv12, t->ws.vsf[12], 64);
        memcpy(svp, t->ws.psf[100], 64);
        for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, i, t1 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
        for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.psf, t->ws.psf_dirty, 100u + i, t1 + 4u * i, &t->ws, SA2V_DIRTY_PSF);
        for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, 12u + i, t2 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
        sa2v_gfx_inst_n[1]++;
        if (!ND3_DISCARD()) {
            sa2v_gfx_draw d; memset(&d, 0, sizeof d);
            d.prim = q[0]; d.prim_count = q[1]; d.vertices = q[2]; d.start_vertex = q[3];
            b->draw(ctx, &t->ws, &d);
        }
        memcpy(t->ws.vsf[0], sv0, 64);
        memcpy(t->ws.vsf[12], sv12, 64);
        memcpy(t->ws.psf[100], svp, 64);
        t->ncx_carry_vsf0 = 0xF00Fu;
        t->ncx_carry_psf3 = 0xF0u;
        t->ncx_carry_dirty = SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
        t->ws_unconsumed = 0;
        break;
    }
    case R_DRAW_UP_FILL: {                    /* the job's ticket first: then the vertex bytes are in the record */
        PHASE(0xFD0033u);
        { const uint32_t tw = rq_us(); if (h->aux & 0x80000000u) t->fill_wait2(h->aux & 0x7FFFFFFFu); else t->fill_wait(h->aux); if (tw) rq_wait_us = rq_us() - tw; }
        PHASE(0xFD0031u);
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break;
        const uint32_t *u = (const uint32_t *)(p + A8(sizeof(sa2v_gfx_draw)));
        const uint8_t *v = (const uint8_t *)u + 16, *ix = v + A8(u[0]);
        b->draw_up(ctx, &t->ws, (const sa2v_gfx_draw *)p, v, u[0], u[2] ? ix : NULL, u[1]); break;
    }
    case R_DRAW_UPO: {                        /* rq_up: placed by the producer; a fill ticket first (then the job has written the vertices) */
        const uint32_t *u = (const uint32_t *)(p + A8(sizeof(sa2v_gfx_draw)));
        const int has_mtx = (u[6] & 2u) != 0u;
        float sv0[4][4], sv12[4][4], svp[4][4];
        if (has_mtx) {                      /* neon20 + Wave 13: fused dl_obj matrix with Core 2 save/restore (eliminates Core 0 12-reg dirty poisoning!) */
            const uint32_t *mm = u + UPO_W;
            uint32_t t1[16], t2[16];
            sa2v_gfx_inst_mtx(mm + 1, (mm[0] & SA2V_INST_P24) != 0, t->inst_fb, t1, t2);
            ps100_flush(t);
            if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
                if (t->ncx_carry_vsf5) { t->ws.vsf_dirty[5] |= t->ncx_carry_vsf5; t->ws.dirty |= SA2V_DIRTY_VSF; }
                if (t->ncx_carry_dirty & SA2V_DIRTY_STREAMS) { t->ws.stream_dirty |= 1u; t->ws.dirty |= SA2V_DIRTY_STREAMS; }
                if (t->ncx_carry_dirty & SA2V_DIRTY_INDICES) t->ws.dirty |= SA2V_DIRTY_INDICES;
                t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
            }
            memcpy(sv0, t->ws.vsf[0], 64);
            memcpy(sv12, t->ws.vsf[12], 64);
            memcpy(svp, t->ws.psf[100], 64);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, i, t1 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.psf, t->ws.psf_dirty, 100u + i, t1 + 4u * i, &t->ws, SA2V_DIRTY_PSF);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, 12u + i, t2 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
            sa2v_gfx_inst_n[1]++;
        } else {
            ps100_flush(t);
            ncx_flush_carry(t);
        }
        if (h->aux) { PHASE(0xFD0033u); const uint32_t tw = rq_us(); if (h->aux & 0x80000000u) t->fill_wait2(h->aux & 0x7FFFFFFFu); else t->fill_wait(h->aux); if (tw) rq_wait_us = rq_us() - tw; PHASE(0xFD0031u); }
        up_dsb();
        if (!ND3_DISCARD()) {
            if ((u[6] & 1u) && t->up_base) {      /* verify: the bytes the backend will fetch must equal the producer's copy (a fill's vertex copy does not exist: indices only) */
                const uint8_t *cp = (const uint8_t *)u + UPO_W * 4u;
                if (!u[7] && memcmp(t->up_base + u[3], cp, u[0])) sa2v_rq_up_n[13]++;
                if (u[2] && u[1] && memcmp(t->up_base + u[4], cp + A8(u[0]), u[1])) sa2v_rq_up_n[13]++;
            }
            b->draw_up_placed(ctx, &t->ws, (const sa2v_gfx_draw *)p, u[3], u[0], u[4], u[1], u[5]);
        }
        if (has_mtx) {
            memcpy(t->ws.vsf[0], sv0, 64);
            memcpy(t->ws.vsf[12], sv12, 64);
            memcpy(t->ws.psf[100], svp, 64);
            t->ncx_carry_vsf0 = 0xF00Fu;
            t->ncx_carry_psf3 = 0xF0u;
            t->ncx_carry_dirty = SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
        }
        t->ws_unconsumed = 0;
        break;
    }
    case R_BFLY_UP: {
        const sa2v_gfx_draw *gd = (const sa2v_gfx_draw *)p;
        const uint32_t *u = (const uint32_t *)(p + A8(sizeof(sa2v_gfx_draw)));
        const uint32_t voff = u[0], n_inst = u[1], has_mtx = u[2];
        const uint8_t *cur = (const uint8_t *)(u + 4);
        float sv0[4][4], sv12[4][4], svp[4][4];
        if (has_mtx) {
            const uint32_t *mm = (const uint32_t *)cur;
            cur += A8(17u * 4u);
            uint32_t t1[16], t2[16];
            sa2v_gfx_inst_mtx(mm + 1, (mm[0] & SA2V_INST_P24) != 0, t->inst_fb, t1, t2);
            ps100_flush(t);
            if (__builtin_expect(t->ncx_carry_dirty != 0u, 0)) {
                if (t->ncx_carry_vsf5) { t->ws.vsf_dirty[5] |= t->ncx_carry_vsf5; t->ws.dirty |= SA2V_DIRTY_VSF; }
                if (t->ncx_carry_dirty & SA2V_DIRTY_STREAMS) { t->ws.stream_dirty |= 1u; t->ws.dirty |= SA2V_DIRTY_STREAMS; }
                if (t->ncx_carry_dirty & SA2V_DIRTY_INDICES) t->ws.dirty |= SA2V_DIRTY_INDICES;
                t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0;
            }
            memcpy(sv0, t->ws.vsf[0], 64);
            memcpy(sv12, t->ws.vsf[12], 64);
            memcpy(svp, t->ws.psf[100], 64);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, i, t1 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.psf, t->ws.psf_dirty, 100u + i, t1 + 4u * i, &t->ws, SA2V_DIRTY_PSF);
            for (uint32_t i = 0; i < 4; i++) inst_reg(t->ws.vsf, t->ws.vsf_dirty, 12u + i, t2 + 4u * i, &t->ws, SA2V_DIRTY_VSF);
            sa2v_gfx_inst_n[1]++;
        } else {
            ps100_flush(t);
            ncx_flush_carry(t);
        }
        if (!ND3_DISCARD() && t->up_base) {
            const sa2v_gfx_bfly_inst *insts = (const sa2v_gfx_bfly_inst *)(const void *)cur;
            uint8_t *dst = t->up_base + voff;
            uint32_t out_nv = 0;
            uint8_t last_v[24];
            for (uint32_t k = 0; k < n_inst; k++) {
                const sa2v_gfx_bfly_inst *bk = &insts[k];
                const float *fm = bk->sm;
                uint8_t v0[24];
#if defined(__ARM_NEON)
                const float32x4_t c0 = { fm[0], fm[4], fm[8], 0.0f };
                const float32x4_t c1 = { fm[1], fm[5], fm[9], 0.0f };
                const float32x4_t c2 = { fm[2], fm[6], fm[10], 0.0f };
                const float32x4_t c3 = { fm[3], fm[7], fm[11], 0.0f };
                {
                    const uint8_t *s0 = bk->tv + (uint32_t)bk->ti[0] * 24u;
                    float x, y, z, o4[4];
                    memcpy(&x, s0, 4); memcpy(&y, s0 + 4, 4); memcpy(&z, s0 + 8, 4);
                    vst1q_f32(o4, vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, x), c1, y), c2, z));
                    memcpy(v0, o4, 12); memcpy(v0 + 12, s0 + 12, 12);
                }
#else
                {
                    const uint8_t *s0 = bk->tv + (uint32_t)bk->ti[0] * 24u;
                    float x, y, z;
                    memcpy(&x, s0, 4); memcpy(&y, s0 + 4, 4); memcpy(&z, s0 + 8, 4);
                    const float vx = fm[0]*x + fm[1]*y + fm[2]*z + fm[3];
                    const float vy = fm[4]*x + fm[5]*y + fm[6]*z + fm[7];
                    const float vz = fm[8]*x + fm[9]*y + fm[10]*z + fm[11];
                    memcpy(v0, &vx, 4); memcpy(v0 + 4, &vy, 4); memcpy(v0 + 8, &vz, 4);
                    memcpy(v0 + 12, s0 + 12, 12);
                }
#endif
                if (out_nv > 0u) {
                    memcpy(dst + out_nv * 24u, last_v, 24); out_nv++;
                    memcpy(dst + out_nv * 24u, v0, 24); out_nv++;
                    if (out_nv & 1u) { memcpy(dst + out_nv * 24u, v0, 24); out_nv++; }
                }
                memcpy(dst + out_nv * 24u, v0, 24); out_nv++;
                for (uint32_t j = 1u; j < bk->nexp; j++) {
                    const uint8_t *sj = bk->tv + (uint32_t)bk->ti[j] * 24u;
                    uint8_t *dj = (j + 1u == bk->nexp) ? last_v : (dst + out_nv * 24u);
#if defined(__ARM_NEON)
                    float x, y, z, o4[4];
                    memcpy(&x, sj, 4); memcpy(&y, sj + 4, 4); memcpy(&z, sj + 8, 4);
                    vst1q_f32(o4, vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, x), c1, y), c2, z));
                    memcpy(dj, o4, 12); memcpy(dj + 12, sj + 12, 12);
#else
                    float x, y, z;
                    memcpy(&x, sj, 4); memcpy(&y, sj + 4, 4); memcpy(&z, sj + 8, 4);
                    const float vx = fm[0]*x + fm[1]*y + fm[2]*z + fm[3];
                    const float vy = fm[4]*x + fm[5]*y + fm[6]*z + fm[7];
                    const float vz = fm[8]*x + fm[9]*y + fm[10]*z + fm[11];
                    memcpy(dj, &vx, 4); memcpy(dj + 4, &vy, 4); memcpy(dj + 8, &vz, 4);
                    memcpy(dj + 12, sj + 12, 12);
#endif
                    if (j + 1u == bk->nexp) memcpy(dst + out_nv * 24u, last_v, 24);
                    out_nv++;
                }
            }
            up_dsb();
            b->draw_up_placed(ctx, &t->ws, gd, voff, gd->vertices * 24u, voff, 0u, 0u);
        }
        if (has_mtx) {
            memcpy(t->ws.vsf[0], sv0, 64);
            memcpy(t->ws.vsf[12], sv12, 64);
            memcpy(t->ws.psf[100], svp, 64);
            t->ncx_carry_vsf0 = 0xF00Fu;
            t->ncx_carry_psf3 = 0xF0u;
            t->ncx_carry_dirty = SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
        }
        t->ws_unconsumed = 0;
        break;
    }
    case R_PTCL_BATCH: {
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        up_dsb();
        if (ND3_DISCARD()) break;
        const uint32_t *hdr = (const uint32_t *)p;
        const uint32_t n = hdr[0], stride = hdr[1];
        const uint32_t *it = hdr + 2;
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t tex0 = it[4u * i + 0u], voff = it[4u * i + 1u], vb = it[4u * i + 2u], nv = it[4u * i + 3u];
            if (t->ws.tex[0] != tex0) {
                t->ws.tex[0] = tex0;
                t->ws.tex_dirty |= 1u;
                t->ws.dirty |= SA2V_DIRTY_TEXTURES;
            }
            sa2v_gfx_draw gd;
            memset(&gd, 0, sizeof gd);
            gd.prim = 5u; gd.prim_count = nv - 2u; gd.vertices = nv; gd.stride = stride; gd.up = 1u;
            b->draw_up_placed(ctx, &t->ws, &gd, voff, vb, voff + ((vb + 15u) & ~15u), 0u, 0u);
        }
        break;
    }
    case R_DRAW_UP: {
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break;
        const uint32_t *u =(const uint32_t *)(p + A8(sizeof(sa2v_gfx_draw)));    /* vbytes, ibytes, has_indices, has_vertices */
        const uint8_t *v = (const uint8_t *)u + 16, *ix = v + A8(u[0]);
        b->draw_up(ctx, &t->ws, (const sa2v_gfx_draw *)p, u[3] ? v : NULL, u[0], u[2] ? ix : NULL, u[1]); break;
    }
    case R_PRESENT: {
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        const uint32_t q = (__atomic_load_n(&t->presents_done, __ATOMIC_RELAXED) + 1u) & 15u;   /* this Present's sequence number */
        sa2v_pace_cur_n = pq_n[q]; sa2v_pace_cur_ticks = pq_t[q]; sa2v_pace_cur_start = pq_s[q];
        b->present(ctx, &t->ws); sa2v_pace_cur_n = 0; sa2v_pace_cur_ticks = 0;
        if (b->up_split) b->up_split(ctx, h->aux);   /* rq_up: the next frame's backend allocations start behind the producer's part (0 = no placing) */
        break;
    }
    case R_DRAW_PACKET: {                     /* [sa2v_pkt_record][delta runs: aux bytes][state delta] */
        const sa2v_pkt_record *pr = (const sa2v_pkt_record *)p;
        const uint8_t *dl = h->aux ? p + A8(sizeof *pr) : NULL;
        sa2v_pkt_apply_state(&t->ws, pr, dl, h->aux);     /* the fields the front end may have written without dirty bits */
        ps100_flush(t);
        ncx_flush_carry(t);
        t->ws_unconsumed = 0;
        if (ND3_DISCARD()) break;
        b->draw_packet(ctx, &t->ws, pr, dl, h->aux); break;
    }
    case R_DEV_CREATE: t->ps100_dirty = 0; t->ws_unconsumed = 0; t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0; b->device_create(ctx, (const sa2v_gfx_device_desc *)p); break;
    case R_DEV_RESET: t->ps100_dirty = 0; t->ws_unconsumed = 0; t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0; b->device_reset(ctx, (const sa2v_gfx_device_desc *)p); break;
    case R_DEV_DESTROY: t->ps100_dirty = 0; t->ws_unconsumed = 0; t->ncx_carry_dirty = 0; t->ncx_carry_vsf0 = 0; t->ncx_carry_vsf5 = 0; t->ncx_carry_psf3 = 0; b->device_destroy(ctx); break;
    case R_RES_CREATE: case R_RES_DESTROY: case R_RES_UPDATE: {
        sa2v_gfx_resource res; memcpy(&res, p, sizeof res);
        const uint8_t *q = p + A8(sizeof res);
        sa2v_gfx_update up;
        if (h->type == R_RES_UPDATE) { memcpy(&up, q, sizeof up); q += A8(sizeof up); }
        res.code = res.code ? q : NULL; q += A8(res.code_bytes);
        if (h->type == R_RES_CREATE) b->resource_create(ctx, &res);
        else if (h->type == R_RES_DESTROY) b->resource_destroy(ctx, &res);
        else { if (!h->aux) up.data = up.data ? q : NULL; b->resource_update(ctx, &res, &up); }   /* aux: lent bytes, not in the ring */
        break;
    }
    case R_FLUSH_DEFERRED: {
        extern void sa2v_gxm_flush_deferred_worker(void) __attribute__((weak));
        if (&sa2v_gxm_flush_deferred_worker) sa2v_gxm_flush_deferred_worker();
        break;
    }
    case R_SPLICE: {
        sa2v_gfx_job *j; memcpy(&j, p, sizeof j);
        uint32_t js = LD(&j->state);
        if (js < SA2V_GFX_JOB_DONE && sa2v_gfx_splice_mut != 3) {          /* the builder is still at work: the WORKER waits, never the producer */
            const uint64_t w0 = sa2v_plat_mono_us(); uint32_t n = 0;
            while ((js = LD(&j->state)) < SA2V_GFX_JOB_DONE) { if (++n < 2000u) relax(); else sa2v_plat_sleep_us(50); }
            sa2v_gfx_splice_n[3]++; sa2v_gfx_splice_n[4] += (uint32_t)(sa2v_plat_mono_us() - w0);
        }
        if (js == SA2V_GFX_JOB_DONE || sa2v_gfx_splice_mut == 3) {
            const uint32_t used = j->used; uint32_t o = 0;
            while (o + HDR <= used) { const rec_hdr *jh = (const rec_hdr *)(j->buf + o); if (!jh->size || o + jh->size > used) break; exec(t, j->buf + o); o += jh->size; sa2v_gfx_splice_n[5]++; }
            sa2v_gfx_splice_n[1]++; sa2v_gfx_splice_n[6] += used;
        } else sa2v_gfx_splice_n[2]++;
        ST(&j->pending, 0u);
        break;
    }
    default: break;
    }
    if (h->type == R_PRESENT) __atomic_fetch_add(&t->presents_done, 1u, __ATOMIC_RELEASE);
    PHASE(0xFD0032u);
}

__attribute__((weak)) volatile uint32_t sa2v_in_display_pass = 0;
static void worker(void *arg) {
    sa2v_gfx_thread *t = (sa2v_gfx_thread *)arg;
    if (t->cfg.core >= 0 && t->cfg.core <= 2) sa2v_plat_set_cores(1u << t->cfg.core);
    uint32_t tail = 0, idle0 = 0;
    for (;;) {
        uint32_t head = LD(&t->head);
        if (head == tail) {
            if (__builtin_expect(sa2v_rq_time, 0) && !idle0) idle0 = rq_us();
            extern volatile uint32_t sa2v_in_display_pass;
            uint32_t sp = __atomic_load_n(&t->cfg.spin, __ATOMIC_RELAXED);
            if (!sp && __atomic_load_n(&sa2v_in_display_pass, __ATOMIC_RELAXED)) sp = 600u;
            for (uint32_t n = sp; n && head == tail; n--) { relax(); head = __atomic_load_n(&t->head, __ATOMIC_RELAXED); }
            if (head != tail) __atomic_thread_fence(__ATOMIC_ACQUIRE);
            else {
                PHASE(0xFD0030u);
                __atomic_store_n(&t->sleeping, 1u, __ATOMIC_SEQ_CST);
                FENCE();
                head = LD(&t->head);
                if (head != tail && XCHG(&t->sleeping, 0u)) continue;   /* work arrived and nobody will post: go */
                sa2v_plat_sem_wait(&t->wsem);                         /* sleep, or consume the post already on its way */
                __atomic_fetch_add(&t->w_sleeps, 1u, __ATOMIC_RELAXED);
                continue;
            }
        }
        if (__builtin_expect(idle0, 0)) { sa2v_rq_t[21] += rq_us() - idle0; sa2v_rq_t[22]++; idle0 = 0; }
        uint32_t since_tail = 0;
        while (tail != head) {
            const uint8_t *r = t->ring + (tail & t->mask);
            const rec_hdr *h = (const rec_hdr *)r;
            const uint32_t type = h->type, size = h->size;
            if (type == R_QUIT) {
                ST(&t->tail, tail + size);
                __atomic_store_n(&t->quit_done, 1u, __ATOMIC_SEQ_CST);
                sa2v_plat_sem_post(&t->psem);
                __atomic_store_n(&t->quit_done, 2u, __ATOMIC_RELEASE);   /* last touch of *t: shutdown frees it after seeing 2 */
                return;
            }
            if (type != R_WRAP) {
                if (__builtin_expect(sa2v_rq_time, 0)) {
                    rq_wait_us = 0; const uint32_t t0 = rq_us();
                    exec(t, r);
                    const uint32_t dt = rq_us() - t0;
                    switch (type) {
                    case R_DRAW_UP: sa2v_rq_t[10]++; sa2v_rq_t[11] += dt; break;
                    case R_DRAW_UP_FILL: sa2v_rq_t[12]++; sa2v_rq_t[13] += dt; sa2v_rq_t[14] += rq_wait_us; break;
                    case R_DRAW_UPO: sa2v_rq_t[15]++; sa2v_rq_t[16] += dt; sa2v_rq_t[17] += rq_wait_us; break;
                    case R_PRESENT: sa2v_rq_t[18]++; sa2v_rq_t[19] += dt; break;
                    default: sa2v_rq_t[20] += dt; break;
                    }
                } else exec(t, r);
            }
            tail += size;
            since_tail++;
            if (since_tail >= 16u || tail == head || type == R_PRESENT || __atomic_load_n(&t->prod_wait, __ATOMIC_RELAXED)) {
                since_tail = 0;
                ST(&t->tail, tail);
                FENCE();
                if (__atomic_load_n(&t->prod_wait, __ATOMIC_RELAXED) && XCHG(&t->prod_wait, 0u)) sa2v_plat_sem_post(&t->psem);
            }
        }
    }
}

/* -------- producer */
static inline void raw_lock(sa2v_gfx_thread *t) { while (__atomic_exchange_n(&t->plock, 1u, __ATOMIC_ACQUIRE)) relax(); }
static inline void raw_unlock(sa2v_gfx_thread *t) { __atomic_store_n(&t->plock, 0u, __ATOMIC_RELEASE); }

/* gxm_plock (cfg.plock, small-wins 2026-10-29). Mode 0: raw_lock / raw_unlock per call, as before. Mode 1 (owner fast path):
 * the owner (the presenting thread) takes the lock once with raw_lock and keeps it across calls (`held`, owner-private), so
 * a call costs no ldrex/strex and no dmb. Its record writes reach the worker exactly as before: through publish()'s release
 * store of `head`, which is independent of the producer lock. Any other thread (exit, a fence, a call from a foreign thread)
 * increments `want` and waits in raw_lock; the owner sees `want` at its next lock() or unlock() and releases (raw_unlock,
 * a real release), so mutual exclusion is the same lock as mode 0. The owner also releases at the end of every Present,
 * when it parks (sa2v_gfx_thread_owner_release from the glue's park hook) and when it runs the exit itself. Mode 2: mode 0
 * plus counters (foreign calls; TPIDRURO vs kernel thread id). Thread identity: TPIDRURO (one mrc, per-thread on the Vita;
 * mode 2 checks it against sceKernelGetThreadId on hardware); host: the address of a thread-local byte. */
#define PMODE(t) __atomic_load_n(&(t)->pmode, __ATOMIC_RELAXED)
#define SET_PMODE(t, v) __atomic_store_n(&(t)->pmode, (v), __ATOMIC_RELAXED)
#define OWNER(t) __atomic_load_n(&(t)->owner_tp, __ATOMIC_RELAXED)
static inline uintptr_t self_tp(void) {
#if defined(__vita__) && defined(__arm__)
    uintptr_t v; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(v)); return v;
#else
    static __thread char tl; return (uintptr_t)&tl;
#endif
}
static int self_tid(void) {
#ifdef __vita__
    return (int)sceKernelGetThreadId();
#else
    return (int)(self_tp() >> 4);
#endif
}
static __attribute__((noinline)) void lock_other(sa2v_gfx_thread *t, const int owner_says) {
    if (PMODE(t) == 2 && OWNER(t)) {   /* verify: does TPIDRURO agree with the kernel thread id? */
        const int tid_says = self_tid() == t->owner_tid;
        __atomic_fetch_add(&t->want, 1u, __ATOMIC_RELAXED);
        raw_lock(t);
        __atomic_fetch_sub(&t->want, 1u, __ATOMIC_RELAXED);
        if (tid_says != owner_says) t->st.plock_id_bad++;
        if (!tid_says) t->st.plock_foreign++;
        return;
    }
    __atomic_fetch_add(&t->want, 1u, __ATOMIC_RELAXED);
    raw_lock(t);
    __atomic_fetch_sub(&t->want, 1u, __ATOMIC_RELAXED);
    if (OWNER(t) && !owner_says) t->st.plock_foreign++;
}
static __attribute__((noinline)) void lock_owner(sa2v_gfx_thread *t) {   /* mode 1, the owner, lock not kept (or handing over) */
    if (t->held) {
        t->held = 0; raw_unlock(t); t->st.plock_handoffs++;
        for (uint32_t i = 0; i < 100000u && __atomic_load_n(&t->want, __ATOMIC_RELAXED); i++) relax();   /* let the waiter in */
    }
    raw_lock(t); t->held = 1; t->st.plock_owner_acq++;
}
static inline void lock(sa2v_gfx_thread *t) {
    const int m = PMODE(t);
    if (__builtin_expect(m == 0, 1)) { raw_lock(t); return; }
    const uintptr_t o = OWNER(t);
    const int own = o && self_tp() == o;
    if (m == 1 && own) {
        t->incall = 1;
        if (t->held && !__atomic_load_n(&t->want, __ATOMIC_RELAXED)) { t->st.plock_fast++; return; }
        lock_owner(t); return;
    }
    lock_other(t, own);
}
static inline void unlock(sa2v_gfx_thread *t) {
    if (PMODE(t) == 1 && OWNER(t) && self_tp() == OWNER(t) && t->held) {
        t->incall = 0;
        if (!__atomic_load_n(&t->want, __ATOMIC_RELAXED)) return;   /* keep it */
        t->held = 0; raw_unlock(t); t->st.plock_handoffs++; return;
    }
    raw_unlock(t);
}
/* the owner gives the kept lock back (no effect for other threads or when not kept) */
static void owner_release(sa2v_gfx_thread *t) {
    if (OWNER(t) && self_tp() == OWNER(t) && t->held) { t->held = 0; raw_unlock(t); }
}

/* make the records written so far visible to the worker (one release store, batched: PUB_RECORDS records or at a kick / wait) */
#define PUB_RECORDS 32u
extern void sa2v_vj_flush_pub(void) __attribute__((weak));
static inline void publish(sa2v_gfx_thread *t) {
    if (t->head_pub != t->head_local) {
        if (&sa2v_vj_flush_pub) sa2v_vj_flush_pub();
        t->head_pub = t->head_local;
        ST(&t->head, t->head_local);
    }
    t->since_pub = 0;
}
static void kick(sa2v_gfx_thread *t) {
    publish(t);
    t->since_kick = 0;
    FENCE();
    if (__atomic_load_n(&t->sleeping, __ATOMIC_RELAXED) && XCHG(&t->sleeping, 0u)) { sa2v_plat_sem_post(&t->wsem); t->st.kicks++; }
}

enum { W_SPACE, W_FENCE, W_PRESENT, W_TICKET };
static int cond_ok(sa2v_gfx_thread *t, int kind, uint32_t arg) {
    if (kind == W_SPACE) return t->size - (t->head_local - LD(&t->tail)) >= arg;
    if (kind == W_FENCE) return LD(&t->tail) == t->head_local;
    if (kind == W_TICKET) return t->head_local - LD(&t->tail) <= t->head_local - arg;   /* the record ending at `arg` has run */
    return (int32_t)(LD(&t->presents_done) - arg) >= 0;
}
/* app hook (run.cfg rl_wait_release=1, default NULL): called around the producer's blocking wait; begin returns a token
 * (NULL = nothing released) that end gets back. Lock order: the producer lock (lock(t)) is held across; no thread that
 * holds the runtime lock takes it meanwhile (only baton D3D9 callers take it, and the baton is not handed on). */
void *(*sa2v_gfx_wait_begin)(void);
void (*sa2v_gfx_wait_end)(void *token);
static void pwait(sa2v_gfx_thread *t, int kind, uint32_t arg) {
    publish(t);
    if (cond_ok(t, kind, arg)) return;
    kick(t);
    for (int i = 0; i < 200; i++) { relax(); if (cond_ok(t, kind, arg)) goto counted; }
    {
        const uint64_t t0 = sa2v_plat_mono_us();
        uint32_t save = 0;
        if (t->cfg.main_phase) { save = *t->cfg.main_phase; *t->cfg.main_phase = 0xFD0020u + (uint32_t)kind; }
        void *const hk = sa2v_gfx_wait_begin ? sa2v_gfx_wait_begin() : NULL;   /* rl_wait_release: drop the runtime lock */
        for (;;) {
            __atomic_store_n(&t->prod_wait, 1u, __ATOMIC_SEQ_CST);
            FENCE();
            if (cond_ok(t, kind, arg)) { XCHG(&t->prod_wait, 0u); break; }   /* a post already sent stays as a spare token: harmless */
            sa2v_plat_sem_wait(&t->psem);
        }
        if (hk) sa2v_gfx_wait_end(hk);
        if (t->cfg.main_phase) *t->cfg.main_phase = save;
        const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0);
        if (kind == W_SPACE) t->st.wait_us_space += us; else if (kind == W_FENCE) t->st.wait_us_fence += us;
        else if (kind == W_TICKET) t->st.wait_us_lent += us; else t->st.wait_us_present += us;
    }
counted:
    if (kind == W_SPACE) t->st.waits_space++; else if (kind == W_FENCE) t->st.waits_fence++;
    else if (kind == W_TICKET) t->st.waits_lent++; else t->st.waits_present++;
}

/* reserve `need` contiguous bytes (need <= size) */
static uint8_t *rbegin(sa2v_gfx_thread *t, uint32_t need) {
    const uint32_t pos = t->head_local & t->mask, contig = t->size - pos;
    if (contig < need) {
        pwait(t, W_SPACE, contig);
        /* A record is aligned to eight bytes, so the tail can be only eight bytes long.
         * The worker reads only type/size for R_WRAP; writing a full 16-byte header here
         * crossed the allocation at ring+size-8 (Vita Chaos/Wild Canyon core, 2026-10-24). */
        uint32_t *w = (uint32_t *)(t->ring + pos); w[0] = R_WRAP; w[1] = contig;
        t->head_local += contig; t->st.wraps++;
        t->tail_seen = LD(&t->tail);               /* (pwait read a newer tail; a stale one could exceed `size` behind head) */
    }
    if (t->size - (t->head_local - t->tail_seen) < need) {   /* only then read the worker's tail (its cache line) */
        t->tail_seen = LD(&t->tail);
        const uint32_t fill = t->head_local - t->tail_seen;
        if (fill > t->st.fill_peak) t->st.fill_peak = fill;
        if (t->size - fill < need) { pwait(t, W_SPACE, need); t->tail_seen = LD(&t->tail); }
    }
    return t->ring + (t->head_local & t->mask);
}
static void rcommit_aux(sa2v_gfx_thread *t, uint8_t *r, uint32_t type, uint32_t used, uint32_t delta_off, uint32_t aux) {
    used = A8(used);
    rec_hdr *h = (rec_hdr *)r; h->type = type; h->size = used; h->delta_off = delta_off; h->aux = aux;
    t->head_local += used;
    t->st.records++;
    { uint64_t b = ((uint64_t)t->st.bytes_hi << 32 | t->st.bytes_lo) + used; t->st.bytes_hi = (uint32_t)(b >> 32); t->st.bytes_lo = (uint32_t)b; }
    if (++t->since_kick >= t->cfg.batch) kick(t);
    else if (++t->since_pub >= PUB_RECORDS) publish(t);
}
static void rcommit(sa2v_gfx_thread *t, uint8_t *r, uint32_t type, uint32_t used, uint32_t delta_off) { rcommit_aux(t, r, type, used, delta_off, 0); }

/* encode the state at `dst` (room for SA2V_GFX_DELTA_MAX); returns bytes. `pr` (a packet draw, else NULL): the worker
 * writes the record's fields into its copy after the delta (sa2v_pkt_apply_state), so verify mode does the same to the
 * mirror before comparing; a front end whose state disagrees with its packet (contract C1) is counted (packet_incoherent),
 * repaired with a whole state now and again in the next record (the worker's copy then holds the packet's fields). */
static uint32_t put_state_pkt_ex(sa2v_gfx_thread *t, const sa2v_gfx_state *st, uint8_t *dst,
                                 const sa2v_pkt_record *pr, const void *dl, uint32_t db, int allow_clear) {
    uint32_t *o = (uint32_t *)dst;
    const int full = t->need_full != 0;
#if defined(SA2V_FE_TSC) && (defined(__x86_64__) || defined(__i386__))
    if (sa2v_fet_on && sa2v_fet_main && !full) {
        const uint32_t c = st->dirty & 0x3FFFu; sa2v_fet_dpat[c]++;
        if (c & SA2V_DIRTY_STREAMS) sa2v_fet_dent[7] += (uint32_t)__builtin_popcount(st->stream_dirty);
        if (c & SA2V_DIRTY_TEXTURES) sa2v_fet_dent[8] += (uint32_t)__builtin_popcount(st->tex_dirty);
        if (c & SA2V_DIRTY_RS) for (unsigned w = 0; w < 8; w++) sa2v_fet_dent[9] += (uint32_t)__builtin_popcount(st->rs_dirty[w]);
        if (c & SA2V_DIRTY_SAMPLERS) for (unsigned w = 0; w < 16; w++) sa2v_fet_dent[10] += (uint32_t)__builtin_popcount(st->ss_dirty[w]);
        if (c & SA2V_DIRTY_VSF) for (unsigned w = 0; w < 8; w++) sa2v_fet_dent[11] += (uint32_t)__builtin_popcount(st->vsf_dirty[w]);
        if (c & SA2V_DIRTY_PSF) for (unsigned w = 0; w < 8; w++) sa2v_fet_dent[12] += (uint32_t)__builtin_popcount(st->psf_dirty[w]);
    }
#endif
    if (__builtin_expect(!full && t->cfg.delta_v2 && !t->mirror, 1)) {
        const uint32_t c = st->dirty;
        if (!c) {
            *o = V2_BIT; t->st.deltas++; t->delta_sum += 4u;
            if (4u > t->st.delta_bytes_max) t->st.delta_bytes_max = 4u;
            return 4u;
        }
        const int do_clr = allow_clear && st == t->clear_st && sa2v_gfx_dfast != 2;
        if (sa2v_gfx_dfast != 2 && c == SA2V_DIRTY_STREAMS && st->stream_dirty == 1u) {
            /* Wave 34A: streams are not in D1_ACC_CAT_MASK -> skip indirect acc_fn call */
            o[0] = SA2V_DIRTY_STREAMS | V2_BIT; o[1] = 1u; memcpy(o + 2, &st->stream[0], 16);
            if (do_clr) { t->clear_st->stream_dirty = 0u; t->clear_st->dirty = 0u; }
            if (sa2v_gfx_dfast) sa2v_gfx_dfast_n[0]++;
            t->st.deltas++; t->delta_sum += 24u;
            if (24u > t->st.delta_bytes_max) t->st.delta_bytes_max = 24u;
            return 24u;
        }
        if (sa2v_gfx_dfast != 2 && c == (SA2V_DIRTY_VSF | SA2V_DIRTY_PSF) &&
            st->vsf_dirty[0] == 0x0000F00Fu &&
            (st->vsf_dirty[1] | st->vsf_dirty[2] | st->vsf_dirty[3] | st->vsf_dirty[4] | st->vsf_dirty[5] | st->vsf_dirty[6] | st->vsf_dirty[7]) == 0u &&
            st->psf_dirty[3] == 0x000000F0u &&
            (st->psf_dirty[0] | st->psf_dirty[1] | st->psf_dirty[2] | st->psf_dirty[4] | st->psf_dirty[5] | st->psf_dirty[6] | st->psf_dirty[7]) == 0u) {
            /* Wave 34A: pure dl_obj 12-reg matrix delta (0 D1 slot bits -> skip acc_fn + delta_small + generic loops!) */
            o[0] = (SA2V_DIRTY_VSF | SA2V_DIRTY_PSF) | V2_BIT;
            o[1] = 1u; o[2] = 0x0000F00Fu;
#if defined(__ARM_NEON)
            {
                const uint32_t *s0 = (const uint32_t *)(const void *)st->vsf[0];
                const uint32_t *s12 = (const uint32_t *)(const void *)st->vsf[12];
                const uint32_t *p100 = (const uint32_t *)(const void *)st->psf[100];
                vst1q_u32(o + 3,  vld1q_u32(s0));      vst1q_u32(o + 7,  vld1q_u32(s0 + 4));
                vst1q_u32(o + 11, vld1q_u32(s0 + 8));  vst1q_u32(o + 15, vld1q_u32(s0 + 12));
                vst1q_u32(o + 19, vld1q_u32(s12));     vst1q_u32(o + 23, vld1q_u32(s12 + 4));
                vst1q_u32(o + 27, vld1q_u32(s12 + 8)); vst1q_u32(o + 31, vld1q_u32(s12 + 12));
                o[35] = 8u; o[36] = 0x000000F0u;
                vst1q_u32(o + 37, vld1q_u32(p100));     vst1q_u32(o + 41, vld1q_u32(p100 + 4));
                vst1q_u32(o + 45, vld1q_u32(p100 + 8)); vst1q_u32(o + 49, vld1q_u32(p100 + 12));
            }
#else
            memcpy(o + 3,  st->vsf[0],  64u);
            memcpy(o + 19, st->vsf[12], 64u);
            o[35] = 8u; o[36] = 0x000000F0u;
            memcpy(o + 37, st->psf[100], 64u);
#endif
            if (do_clr) { t->clear_st->vsf_dirty[0] = 0u; t->clear_st->psf_dirty[3] = 0u; t->clear_st->dirty = 0u; }
            if (sa2v_gfx_dfast) sa2v_gfx_dfast_n[0]++;
            t->st.deltas++; t->delta_sum += 212u;
            if (212u > t->st.delta_bytes_max) t->st.delta_bytes_max = 212u;
            return 212u;
        }
        if (do_clr && t->acc_fn) t->acc_fn(st);
        if (sa2v_gfx_dfast != 2 && c == SA2V_DIRTY_TEXTURES && st->tex_dirty == 1u) {
            o[0] = SA2V_DIRTY_TEXTURES | V2_BIT; o[1] = 1u; o[2] = st->tex[0];
            if (do_clr) { t->clear_st->tex_dirty = 0u; t->clear_st->dirty = 0u; }
            if (sa2v_gfx_dfast) sa2v_gfx_dfast_n[0]++;
            t->st.deltas++; t->delta_sum += 12u;
            if (12u > t->st.delta_bytes_max) t->st.delta_bytes_max = 12u;
            return 12u;
        }
        if (sa2v_gfx_dfast == 2 && !(c & ~SA2V_DFAST_MASK)) {
            const uint32_t n = sa2v_gfx_delta_small(st, o);
            if (n) {
                uint32_t ref[SA2V_GFX_DELTA_MAX / 4u]; memcpy(ref, o, n);
                const uint32_t m = sa2v_gfx_delta_enc2(st, 0, o);
                sa2v_gfx_dfast_n[1]++; if (m != n || memcmp(ref, o, n)) sa2v_gfx_dfast_n[2]++;
                t->st.deltas++; t->delta_sum += m; if (m > t->st.delta_bytes_max) t->st.delta_bytes_max = m; return m;
            }
        }
        if (do_clr) {
            const uint32_t n = sa2v_gfx_delta_enc2_clear(t->clear_st, o);
            t->need_full = 0;
#if defined(SA2V_FE_TSC) && (defined(__x86_64__) || defined(__i386__))
            if (sa2v_fet_on && sa2v_fet_main) sa2v_fet_dpat_bytes[c & 0x3FFFu] += n;
#endif
            t->st.deltas++; t->delta_sum += n; if (n > t->st.delta_bytes_max) t->st.delta_bytes_max = n;
            return n;
        }
        if (sa2v_gfx_dfast && !(c & ~SA2V_DFAST_MASK)) {
            const uint32_t n = sa2v_gfx_delta_small(st, o);
            if (n) {
                sa2v_gfx_dfast_n[0]++; t->st.deltas++; t->delta_sum += n; if (n > t->st.delta_bytes_max) t->st.delta_bytes_max = n; return n;
            }
        }
    }
    uint32_t n = t->cfg.delta_v2 ? sa2v_gfx_delta_enc2(st, full, o) : sa2v_gfx_delta_enc(st, full, o);
    t->need_full = 0;
#if defined(SA2V_FE_TSC) && (defined(__x86_64__) || defined(__i386__))
    if (sa2v_fet_on && sa2v_fet_main && !full) sa2v_fet_dpat_bytes[st->dirty & 0x3FFFu] += n;
#endif
    if (full) t->st.full_states++; else { t->st.deltas++; t->delta_sum += n; if (n > t->st.delta_bytes_max) t->st.delta_bytes_max = n; }
    if (t->mirror) {
        sa2v_gfx_delta_apply(t->mirror, o);
        if (pr) {
            if (!sa2v_pkt_state_matches(st, pr, dl, db)) t->st.packet_incoherent++;
            sa2v_pkt_apply_state(t->mirror, pr, dl, db);
        }
        t->st.verify_checks++;
        if (memcmp(t->mirror, st, sizeof *st)) {
            const uint32_t *a = (const uint32_t *)(const void *)t->mirror, *b = (const uint32_t *)(const void *)st;
            uint32_t w = 0; while (w < sizeof *st / 4u && a[w] == b[w]) w++;
            if (!t->st.verify_mismatch) t->st.verify_first_word = w;
            t->st.verify_mismatch++;
            n = sa2v_gfx_delta_enc(st, 1, o);                  /* send the whole state instead */
            sa2v_gfx_delta_apply(t->mirror, o);
            t->st.full_states++;
            if (pr) {                                          /* still differs after the packet's fields: resync next record */
                sa2v_pkt_apply_state(t->mirror, pr, dl, db);
                if (memcmp(t->mirror, st, sizeof *st)) t->need_full = 1;
            }
        }
    }
    return n;
}
static uint32_t put_state_pkt(sa2v_gfx_thread *t, const sa2v_gfx_state *st, uint8_t *dst,
                              const sa2v_pkt_record *pr, const void *dl, uint32_t db) {
    return put_state_pkt_ex(t, st, dst, pr, dl, db, 1);
}
static uint32_t put_state(sa2v_gfx_thread *t, const sa2v_gfx_state *st, uint8_t *dst) { return put_state_pkt_ex(t, st, dst, NULL, NULL, 0, 1); }
static uint32_t put_state_noclear(sa2v_gfx_thread *t, const sa2v_gfx_state *st, uint8_t *dst) { return put_state_pkt_ex(t, st, dst, NULL, NULL, 0, 0); }
void sa2v_gfx_thread_set_clear_state(sa2v_gfx_thread *t, sa2v_gfx_state *st, sa2v_gfx_acc_fn acc_fn) {
    if (!t) return;
    t->clear_st = st;
    t->acc_fn = acc_fn;
}

static void direct_fence(sa2v_gfx_thread *t) { pwait(t, W_FENCE, 0); t->st.direct_calls++; }

#define T_OF(c) ((sa2v_gfx_thread *)(c))
#define NOD3D_DROP() __builtin_expect(sa2v_diag_nod3d == 1 || sa2v_diag_nod3d == 2, 0)
/* rv2n_gc (stagec-pr1, sa2v_d3d9.c gc_draw): set while the front end holds an open run of draws not yet recorded; called at the top of every
 * recording entry below (not on_call / on_d3dx: observers), so the run's batch is recorded before anything that follows it. NULL = one load. */
void (*sa2v_gfx_pre_hook)(void);
#define PRE() do { if (__builtin_expect(sa2v_gfx_pre_hook != NULL, 0)) sa2v_gfx_pre_hook(); } while (0)
static void w_begin(void *c) { PRE(); sa2v_gfx_thread *t = T_OF(c); lock(t); uint8_t *r = rbegin(t, HDR); rcommit(t, r, R_BEGIN, HDR, 0); unlock(t); }
static void w_end(void *c) { PRE(); sa2v_gfx_thread *t = T_OF(c); lock(t); uint8_t *r = rbegin(t, HDR); rcommit(t, r, R_END, HDR, 0); unlock(t); }

static void w_clear(void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k) { PRE();
    FET_SUB(FET_SUB_W_CLEAR);
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    const uint32_t rb = k->rects && k->nrects ? 16u * k->nrects : 0u;
    const uint32_t fixed = HDR + A8(sizeof *k) + A8(rb);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    sa2v_gfx_clear cc = *k; cc.rects = NULL;
    memcpy(r + HDR, &cc, sizeof cc);
    if (rb) memcpy(r + HDR + A8(sizeof cc), k->rects, rb);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit_aux(t, r, R_CLEAR, fixed + n, fixed, k->rects != NULL);   /* aux: the caller passed a rects pointer */
    unlock(t);
}
/* ---- rq_up producer side (docs/NATIVE_RQ.md). Lifetime: the producer records frame f = presents_sent. Its Present #f waited for the worker to finish
 * Present #(f-1) (frames_ahead = 1), and the backend's display queue holds at most 2 pending frames, so when Present #(f-1) has returned frame f-4 is
 * displayed = finished on the GPU: slice f % 4 (the slice of frame f-4) is free. up_ok requires frames_ahead == 1 and 4 slices; up_alloc re-checks the
 * worker's progress (presents_done + 1 >= f) on every allocation and falls back to the copy path when it does not hold. */
static inline uint32_t up_index_count(uint32_t prim, uint32_t c) {   /* = sa2v_gxm_index_count (gxm_util.c; not linked into every user of this file) */
    switch (prim) { case 1: return c; case 2: return 2 * c; case 3: return c + 1; case 4: return 3 * c; case 5: case 6: return c + 2; }
    return 0;
}
static void up_query(sa2v_gfx_thread *t) {
    t->up_ok = 0; t->up_on = 0; t->up_pos = 0; t->up_epoch++;
    uint8_t *base = NULL; uint32_t slice = 0, ns = 0;
    if (t->inner.up_ring && t->inner.draw_up_placed && t->inner.up_split && t->cfg.frames_ahead == 1 && t->inner.up_ring(t->inner.ctx, &base, &slice, &ns) &&
        base && ns >= 4 && slice >= 65536u) {
        t->up_base = base; t->up_slice = slice; t->up_ns = ns;
        t->up_limit = (slice / 3u * 2u) & ~4095u;           /* the producer's part: two thirds of a slice; the backend's own allocations take the rest */
        t->up_ok = 1;
    }
}
/* room for `bytes` in the slice of the frame being recorded (16-aligned); NULL = use the copy path */
static uint8_t *up_alloc(sa2v_gfx_thread *t, uint32_t bytes, uint32_t *off) {
    if (!t->up_on) return NULL;
    if ((int32_t)(LD(&t->presents_done) + 1u - t->presents_sent) < 0) { sa2v_rq_up_n[12]++; return NULL; }   /* the lifetime argument above does not hold */
    const uint32_t pos = (t->up_pos + 15u) & ~15u;
    if (pos + bytes > t->up_limit) { sa2v_rq_up_n[11]++; return NULL; }
    t->up_pos = pos + bytes;
    *off = (t->presents_sent % t->up_ns) * t->up_slice + pos;
    return t->up_base + *off;
}
/* largest of the first nsrc indices (the same set the backend scans); returns 0 when the draw cannot be placed (bad sizes: the old path refuses it) */
static int up_scan(const sa2v_gfx_draw *d, const void *ix, uint32_t ib, uint32_t *mx) {
    const uint32_t nsrc = up_index_count(d->prim, d->prim_count); uint32_t m = 0;
    if (!nsrc || d->prim == 3) return 0;
    if (d->up == 2 && d->index_format == 101 && d->vertices > 0 && ib / 2u >= nsrc) { *mx = d->vertices - 1u; return 1; }
    if (d->index_format == 101) { if (ib / 2u < nsrc) return 0; const uint16_t *p = (const uint16_t *)ix; for (uint32_t i = 0; i < nsrc; i++) if (p[i] > m) m = p[i]; }
    else if (d->index_format == 102) { if (ib / 4u < nsrc) return 0; const uint32_t *p = (const uint32_t *)ix; for (uint32_t i = 0; i < nsrc; i++) if (p[i] > m) m = p[i]; }
    else return 0;
    *mx = m; return 1;
}
/* C-J6 (producer, under the lock): forget the arena jobs that left BUILD; wait for the ones still in BUILD whose arena slice comes round
 * now (frame + ns <= presents_sent), belongs to an older ring epoch, or all of them (`all`: device create / reset / destroy) */
static void up_jobs_guard(sa2v_gfx_thread *t, int all) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < t->up_njobs; i++) {
        sa2v_gfx_job *j = t->up_jobs[i];
        if (LD(&j->state) == SA2V_GFX_JOB_BUILD) {
            if (!all && j->up_epoch == t->up_epoch && (int32_t)(t->presents_sent - (j->up_frame + t->up_ns)) < 0) { t->up_jobs[n++] = j; continue; }
            sa2v_gfx_job_up_n[7]++;
            uint32_t w = 0; while (LD(&j->state) == SA2V_GFX_JOB_BUILD) { if (++w < 2000u) relax(); else sa2v_plat_sleep_us(50); }
        }
    }
    t->up_njobs = n;
}
/* run_tex eligibility of a non-empty delta `c`: only stream 0, texture 0 and sampler 0's types 1-2 (ADDRESSU / ADDRESSV) dirty */
static inline int run_ext_ok(const sa2v_gfx_state *st, uint32_t c) {
    if (c & ~(SA2V_DIRTY_STREAMS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS)) return 0;
    if ((c & SA2V_DIRTY_STREAMS) && st->stream_dirty != 1u) return 0;
    if ((c & SA2V_DIRTY_TEXTURES) && st->tex_dirty != 1u) return 0;
    if (c & SA2V_DIRTY_SAMPLERS) {
        uint64_t w[4]; memcpy(w, st->ss_dirty, sizeof w);
        const uint64_t other = (w[0] & ~(uint64_t)0xFFFFu) | w[1] | w[2] | w[3];   /* samplers 1-15 */
        if ((w[0] & 0xFFF9u) || !(w[0] & 6u) || (other && sa2v_run_tex_mut != 3)) return 0;
    }
    return 1;
}
static void w_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) { PRE();
    FET_SUB(FET_SUB_W_DRAW);
    if (NOD3D_DROP()) return;
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    if (t->cfg.delta_v2 && !(d->indexed | d->up) && !(d->base_vertex | d->min_vertex | d->start_index | d->stride | d->index_format)) {
        const uint32_t dc = st->dirty;
        const int base_ok = !dc || (dc == SA2V_DIRTY_STREAMS && st->stream_dirty == 1u);
        const int ext_ok = !base_ok && sa2v_run_tex && run_ext_ok(st, dc);
        if (ext_ok) sa2v_gfx_runx_n[1]++;
        if ((sa2v_rv2n_b || sa2v_run_tex == 1) && !t->mirror && !t->need_full && (base_ok || (ext_ok && sa2v_run_tex == 1))) {
            struct { run_item q; run_ext x; } qq;
            run_item q = { d->prim | ((dc & SA2V_DIRTY_STREAMS) ? RUN_STR : 0u) | (ext_ok ? RUN_EXT : 0u), d->prim_count, d->vertices, d->start_vertex, st->stream[0].vb, st->stream[0].offset, st->stream[0].stride, st->stream[0].freq };
            qq.q = q;
            if (ext_ok) { qq.x.tex0 = st->tex[0]; qq.x.flags = ((dc & SA2V_DIRTY_TEXTURES) && sa2v_run_tex_mut != 4 ? 1u : 0u) | ((dc & SA2V_DIRTY_SAMPLERS) ? (uint32_t)(st->ss_dirty[0] & 6u) : 0u);
                          qq.x.ss1 = st->ss[0][1]; qq.x.ss2 = st->ss[0][2]; sa2v_gfx_runx_n[0]++; if (dc & SA2V_DIRTY_TEXTURES) sa2v_gfx_runx_n[3]++; }
            if (dc && st == t->clear_st) {
                if (t->acc_fn) t->acc_fn(st);
                sa2v_gfx_state *cs = t->clear_st;
                if (dc & SA2V_DIRTY_STREAMS) cs->stream_dirty = 0u;
                if (dc & SA2V_DIRTY_TEXTURES) cs->tex_dirty = 0u;
                if (dc & SA2V_DIRTY_SAMPLERS) cs->ss_dirty[0] = 0u;
                cs->dirty = 0u;
            }
            const uint32_t pos = t->head_local & t->mask, IB = ext_ok ? (uint32_t)sizeof qq : (uint32_t)sizeof q;
            if (t->run_hdr && t->run_end == t->head_local && t->head_pub != t->head_local && t->run_n < 32u && pos && t->size - pos >= IB) {
                if (t->size - (t->head_local - t->tail_seen) < IB) t->tail_seen = LD(&t->tail);
                if (t->size - (t->head_local - t->tail_seen) >= IB) {
                    memcpy(t->ring + pos, &qq, IB);
                    rec_hdr *h = (rec_hdr *)t->run_hdr; h->size += IB; h->aux = ++t->run_n;
                    t->head_local += IB; t->run_end = t->head_local;
                    { uint64_t bb = ((uint64_t)t->st.bytes_hi << 32 | t->st.bytes_lo) + IB; t->st.bytes_hi = (uint32_t)(bb >> 32); t->st.bytes_lo = (uint32_t)bb; }
                    sa2v_gfx_run_n[1]++; unlock(t); return;
                }
            }
            uint8_t *r = rbegin(t, HDR + IB);
            memcpy(r + HDR, &qq, IB);
            rcommit_aux(t, r, R_DRAW_RUN, HDR + IB, 0, 1u);
            t->run_hdr = r; t->run_end = t->head_local; t->run_n = 1; sa2v_gfx_run_n[0]++;
            unlock(t); return;
        }
        const uint32_t fixed = HDR + DRAW_S_BYTES;
        uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
        uint32_t *q = (uint32_t *)(r + HDR); q[0] = d->prim; q[1] = d->prim_count; q[2] = d->vertices; q[3] = d->start_vertex;
        const uint32_t n = put_state(t, st, r + fixed);
        rcommit(t, r, R_DRAW_S, fixed + n, fixed);
        unlock(t); return;
    }
    const uint32_t fixed = HDR + A8(sizeof *d);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, d, sizeof *d);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_DRAW, fixed + n, fixed);
    unlock(t);
}
/* R_DRAW_NCX: static-block indexed draw with per-strip m12 / proj / texgen composed on Core 2 (no Core 0 vsf save/restore or double-dirtying) */
static int w_draw_ncx(void *c, const sa2v_gfx_state *st, const void *nxv) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!sa2v_ncx_gxt || !t->alive || t->mirror || !nxv) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    if (st && !t->need_full && t->cfg.delta_v2) {
        const uint32_t need = (uint32_t)sizeof(ncx_batch_ent) + (st->dirty ? SA2V_GFX_DELTA_MAX : 0u);
        const uint32_t pos = t->head_local & t->mask;
        if (t->nb_hdr && t->nb_end == t->head_local && t->head_pub != t->head_local &&
            t->nb_n < 128u && pos && t->size - pos >= need) {
            if (t->size - (t->head_local - t->tail_seen) < need) t->tail_seen = LD(&t->tail);
            if (t->size - (t->head_local - t->tail_seen) >= need) {
                uint8_t *dst = t->ring + pos;
                const uint32_t db = st->dirty ? A8(put_state(t, st, dst + sizeof(ncx_batch_ent))) : 0u;
                ncx_batch_ent *e = (ncx_batch_ent *)dst; e->delta_bytes = db; e->pad = 0u; memcpy(&e->nx, nxv, sizeof(sa2v_gfx_ncx));
                const uint32_t eb = (uint32_t)sizeof(ncx_batch_ent) + db;
                rec_hdr *h = (rec_hdr *)t->nb_hdr; h->size += eb; h->aux = ++t->nb_n;
                t->head_local += eb; t->nb_end = t->head_local;
                sa2v_gfx_ncx_n[0]++;
                unlock(t); return 1;
            }
        }
        if (t->since_pub >= PUB_RECORDS - 1u) publish(t);
        uint8_t *r = rbegin(t, HDR + need);
        const uint32_t db = st->dirty ? A8(put_state(t, st, r + HDR + sizeof(ncx_batch_ent))) : 0u;
        ncx_batch_ent *e = (ncx_batch_ent *)(r + HDR); e->delta_bytes = db; e->pad = 0u; memcpy(&e->nx, nxv, sizeof(sa2v_gfx_ncx));
        const uint32_t eb = (uint32_t)sizeof(ncx_batch_ent) + db;
        rcommit_aux(t, r, R_NCX_BATCH, HDR + eb, 0, 1u);
        t->nb_hdr = r; t->nb_end = t->head_local; t->nb_n = 1u;
        sa2v_gfx_ncx_n[0]++;
        unlock(t); return 1;
    }
    const uint32_t fixed = HDR + A8(sizeof(sa2v_gfx_ncx));
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, nxv, sizeof(sa2v_gfx_ncx));
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_DRAW_NCX, fixed + n, fixed);
    sa2v_gfx_ncx_n[0]++;
    unlock(t);
    return 1;
}
/* D2: see sa2v_gfx_backend.draw_inst. Refused while the verify mirror is on (the front end's matrix registers lag behind the worker's on purpose). */
static int w_draw_inst(void *c, const sa2v_gfx_state *st, const sa2v_gfx_inst *it) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!it) return t->alive && !t->mirror && sa2v_gfx_inst_mtx != NULL;
    if (it->flags & SA2V_INST_STATS) { memcpy(((sa2v_gfx_inst *)(uintptr_t)it)->m, sa2v_gfx_inst_n, sizeof sa2v_gfx_inst_n); return 1; }   /* (racy read of the worker's counters: a log line) */
    if (NOD3D_DROP()) return 1;
    lock(t);
    if (st && !t->mirror && !t->need_full && t->cfg.delta_v2 &&
        !(it->flags & (SA2V_INST_FB | SA2V_INST_VERIFY | SA2V_INST_MTX_ONLY))) {
        const uint32_t need = (uint32_t)sizeof(chao_batch_ent) + (st->dirty ? SA2V_GFX_DELTA_MAX : 0u);
        const uint32_t pos = t->head_local & t->mask;
        if (t->cb_hdr && t->cb_end == t->head_local && t->head_pub != t->head_local &&
            t->cb_n < 128u && pos && t->size - pos >= need) {
            if (t->size - (t->head_local - t->tail_seen) < need) t->tail_seen = LD(&t->tail);
            if (t->size - (t->head_local - t->tail_seen) >= need) {
                uint8_t *dst = t->ring + pos;
                const uint32_t db = st->dirty ? A8(put_state(t, st, dst + sizeof(chao_batch_ent))) : 0u;
                chao_batch_ent *e = (chao_batch_ent *)dst; e->delta_bytes = db; e->pad = 0u; e->inst = *it;
                const uint32_t eb = (uint32_t)sizeof(chao_batch_ent) + db;
                rec_hdr *h = (rec_hdr *)t->cb_hdr; h->size += eb; h->aux = ++t->cb_n;
                t->head_local += eb; t->cb_end = t->head_local;
                sa2v_gfx_inst_ring[0] += eb; sa2v_gfx_inst_ring[1]++; sa2v_gfx_inst_ring[2] += db;
                unlock(t); return 1;
            }
        }
        if (t->since_pub >= PUB_RECORDS - 1u) publish(t);
        uint8_t *r = rbegin(t, HDR + need);
        const uint32_t db = st->dirty ? A8(put_state(t, st, r + HDR + sizeof(chao_batch_ent))) : 0u;
        chao_batch_ent *e = (chao_batch_ent *)(r + HDR); e->delta_bytes = db; e->pad = 0u; e->inst = *it;
        const uint32_t eb = (uint32_t)sizeof(chao_batch_ent) + db;
        rcommit_aux(t, r, R_CHAO_BATCH, HDR + eb, 0, 1u);
        t->cb_hdr = r; t->cb_end = t->head_local; t->cb_n = 1u;
        sa2v_gfx_inst_ring[0] += HDR + eb; sa2v_gfx_inst_ring[1]++; sa2v_gfx_inst_ring[2] += db;
        unlock(t); return 1;
    }
    const uint32_t fixed = HDR + A8(sizeof *it);
    uint8_t *r = rbegin(t, fixed + (st ? SA2V_GFX_DELTA_MAX : 0u));
    memcpy(r + HDR, it, sizeof *it);
    if (st) { const uint32_t n = put_state(t, st, r + fixed); rcommit(t, r, R_DRAW_INST, fixed + n, fixed); sa2v_gfx_inst_ring[0] += fixed + n; sa2v_gfx_inst_ring[1]++; sa2v_gfx_inst_ring[2] += n; }
    else rcommit(t, r, R_DRAW_INST, fixed, 0);
    unlock(t);
    return 1;
}
/* rv2n: see sa2v_gfx_backend.v2_def / v2_batch */
static int w_v2_def(void *c, uint32_t kind, uint32_t idx, const void *data, uint32_t bytes) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!t->alive || t->mirror || bytes > 4096u) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    const uint32_t fixed = HDR + A8(8u + bytes);
    uint8_t *r = rbegin(t, fixed);
    const uint32_t k[2] = { kind, idx }; memcpy(r + HDR, k, 8); memcpy(r + HDR + 8, data, bytes);
    rcommit_aux(t, r, R_V2_DEF, fixed, 0, bytes);
    unlock(t);
    return 1;
}
static int w_v2_batch(void *c, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!t->alive || t->mirror || !st || !h->n || h->n > SA2V_V2_RUN) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    const uint32_t fixed = HDR + A8(sizeof *h) + A8(h->n * (uint32_t)sizeof *it);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, h, sizeof *h); memcpy(r + HDR + A8(sizeof *h), it, h->n * sizeof *it);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_V2_BATCH, fixed + n, fixed);
    unlock(t);
    return 1;
}
/* Wave 34B/68F: copy full 272B sa2v_v2_hdr (hdr + cam[0..15]) directly to ring with inline NEON & set pad[1]=1.
 * Wave 65/66 ANIMRP v2_acc_mode stores VS c66 diffuse RGBA in cam[9..15]; copying only 160B truncated cam[9..15]
 * and left stale ring bytes there, making Sonic's/Knuckles's rigid hand/upgrade models flash random colors! */
_Static_assert(sizeof(sa2v_v2_hdr) == 272u, "v2h_store_x NEON copy size");
static inline __attribute__((always_inline)) void v2h_store_x(uint8_t *dst, const sa2v_v2_hdr *h) {
#if defined(__ARM_NEON)
    const uint8_t *s_ = (const uint8_t *)(const void *)h;
    for (unsigned o = 0; o < 256u; o += 32u) {
        const uint8x16_t q0 = vld1q_u8(s_ + o), q1 = vld1q_u8(s_ + o + 16u);
        vst1q_u8(dst + o, q0); vst1q_u8(dst + o + 16u, q1);
    }
    vst1q_u8(dst + 256u, vld1q_u8(s_ + 256u));
#else
    memcpy(dst, h, sizeof *h);
#endif
    ((sa2v_v2_hdr *)(void *)dst)->pad[1] = 1u;
}
/* ce60-mbake: v2_batch + one sa2v_v2_iext per item (header pad[1] = 1 in the record marks them) */
static int w_v2_batch_x(void *c, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!t->alive || t->mirror || !st || !h->n || h->n > SA2V_V2_RUN || !x) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    const uint32_t fi = A8(h->n * (uint32_t)sizeof *it), fixed = HDR + A8(sizeof *h) + fi + A8(h->n * (uint32_t)sizeof *x);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    v2h_store_x(r + HDR, h);
    memcpy(r + HDR + A8(sizeof *h), it, h->n * sizeof *it);
    memcpy(r + HDR + A8(sizeof *h) + fi, x, h->n * sizeof *x);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_V2_BATCH, fixed + n, fixed);
    unlock(t);
    return 1;
}
/* Wave 15 R_AR_BATCH: coalesce consecutive clean AnimReplay v2 bones into one ring record + one initial delta.
 * Returns: 0 = refused, 1 = started new R_AR_BATCH (caller clears d->st.dirty), 2 = appended to open R_AR_BATCH (caller keeps d->st.dirty!). */
static int w_ar_v2_batch(void *c, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x, int can_append) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!t->alive || t->mirror || !st || !h->n || h->n > SA2V_V2_RUN || !x) return 0;
    if (NOD3D_DROP()) return 1;
    if (!sa2v_ar_batch) return w_v2_batch_x(c, st, h, it, x) ? 1 : 0;
    const uint32_t fi = A8(h->n * (uint32_t)sizeof *it), fx = A8(h->n * (uint32_t)sizeof *x);
    const uint32_t eb = A8(sizeof *h) + fi + fx;
    lock(t);
    if (can_append && !t->need_full && t->cfg.delta_v2 && t->ab_hdr && t->ab_end == t->head_local && t->head_pub != t->head_local && t->ab_n < 64u) {
        const uint32_t pos = t->head_local & t->mask;
        /* pos == 0: the open record ends exactly at the ring's end. Appending there would write the bone at ring + 0 while the
         * worker walks the record linearly past ring + size (Vita 2 core 2026-12-19, Mission Street: R_AR_BATCH at ring+size-0x5B10,
         * size 0x5F60, 64 bones, data abort reading the bone header at ring + size). Start a new record instead. */
        if (pos && t->size - pos >= eb) {
            if (t->size - (t->head_local - t->tail_seen) < eb) t->tail_seen = LD(&t->tail);
            if (t->size - (t->head_local - t->tail_seen) >= eb) {
                uint8_t *dst = t->ring + pos;
                v2h_store_x(dst, h);
                memcpy(dst + A8(sizeof *h), it, h->n * sizeof *it);
                memcpy(dst + A8(sizeof *h) + fi, x, h->n * sizeof *x);
                rec_hdr *rh = (rec_hdr *)t->ab_hdr;
                rh->size += eb; rh->aux = ++t->ab_n;
                t->head_local += eb; t->ab_end = t->head_local;
                sa2v_gfx_ar_n[1]++;
                unlock(t);
                return 2;
            }
        }
    }
    if (t->since_pub >= PUB_RECORDS - 1u) publish(t);
    uint8_t *r = rbegin(t, HDR + 8u + SA2V_GFX_DELTA_MAX + eb);
    const uint32_t db = (st->dirty || t->need_full) ? A8(put_state(t, st, r + HDR + 8u)) : 0u;
    uint32_t *dh = (uint32_t *)(r + HDR); dh[0] = db; dh[1] = 0u;
    uint8_t *dst = r + HDR + 8u + db;
    v2h_store_x(dst, h);
    memcpy(dst + A8(sizeof *h), it, h->n * sizeof *it);
    memcpy(dst + A8(sizeof *h) + fi, x, h->n * sizeof *x);
    rcommit_aux(t, r, R_AR_BATCH, HDR + 8u + db + eb, 0, 1u);
    if (!t->need_full && t->cfg.delta_v2 && t->head_pub != t->head_local) { t->ab_hdr = r; t->ab_end = t->head_local; t->ab_n = 1u; }
    else t->ab_hdr = NULL;
    sa2v_gfx_ar_n[0]++;
    unlock(t);
    return 1;
}
/* ce60-mbake: room for `bytes` (16-aligned) in the UP ring slice of the frame being recorded, for PLACED v2 items; *off = the ring offset. NULL =
 * not available now (no placeable ring, slice full, lifetime check failed): the producer must draw that item another way this frame. */
uint8_t *sa2v_gfx_thread_v2_up_alloc(sa2v_gfx_thread *t, uint32_t bytes, uint32_t *off) {
    if (!t || !t->alive || !bytes || bytes > (1u << 20) || !off) return NULL;
    bytes = (bytes + 15u) & ~15u;
    lock(t);
    uint8_t *dst = (t->up_mode & 16) ? up_alloc(t, bytes, off) : NULL;
    unlock(t);
    return dst;
}
static int w_v2_land(void *c, const sa2v_gfx_state *st, sa2v_v2_land_fn fn, const void *rec, uint32_t bytes) { PRE(); sa2v_gfx_thread *t = T_OF(c); if (!t->alive) return 0; if (!st) { lock(t); pwait(t, W_FENCE, 0); unlock(t); return 1; } if (t->mirror || !fn || !rec || !bytes || bytes > 20480u || NOD3D_DROP()) return 0; lock(t); const uint32_t fixed = HDR + A8(sizeof(sa2v_v2_hdr)) + A8(bytes); uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX); sa2v_v2_hdr *vh = (sa2v_v2_hdr *)(r + HDR); memset(vh, 0, A8(sizeof *vh)); vh->n = 0xFFFFFFFFu; vh->pad[0] = bytes; memcpy(vh->cam, &fn, sizeof fn); memcpy(r + HDR + A8(sizeof *vh), rec, bytes); const uint32_t n = put_state(t, st, r + fixed); rcommit(t, r, R_V2_BATCH, fixed + n, fixed); unlock(t); return 1; }   /* land_mt: see sa2v_gfx_backend.v2_land */
/* rv2i: see sa2v_gfx_backend.draw_grp */
static int w_draw_grp(void *c, const sa2v_gfx_state *st, const sa2v_gfx_grp *gh, const sa2v_gfx_ginst *in) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!gh) return t->alive && !t->mirror && sa2v_gfx_inst_mtx != NULL;
    if (!gh->n || gh->n > SA2V_GRP_MAX || !st) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    const uint32_t fixed = HDR + A8(sizeof *gh) + A8(gh->n * (uint32_t)sizeof *in);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, gh, sizeof *gh); memcpy(r + HDR + A8(sizeof *gh), in, gh->n * sizeof *in);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_DRAW_GROUP, fixed + n, fixed);
    sa2v_gfx_inst_ring[0] += fixed + n; sa2v_gfx_inst_ring[3] += gh->n;
    unlock(t);
    return 1;
}
static void w_draw_up_i(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { PRE();
    FET_SUB(FET_SUB_W_DRAW_UP);
    if (NOD3D_DROP()) return;
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    const uint32_t vcopy = v ? vb : 0u, icopy = ix ? ib : 0u;
    if ((t->up_mode & 16) && t->up_on && v && vb && !d->indexed && d->prim != 3) {   /* native-mt F: the bytes already lie in this frame's slice (a helper's arena): record in place */
        const uint8_t *sb = t->up_base + (size_t)(t->presents_sent % t->up_ns) * t->up_slice, *p = (const uint8_t *)v;
        if (p >= sb && p < sb + t->up_pos && vb <= t->up_pos && (uint32_t)(p - sb) <= t->up_pos - vb && !((uint32_t)(p - sb) & 15u) &&
            (int32_t)(LD(&t->presents_done) + 1u - t->presents_sent) >= 0) {
            const int ver = (t->up_mode & 4) != 0; const uint32_t voff = (uint32_t)(p - t->up_base);
            const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + (ver ? A8(vb) : 0u);
            uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
            memcpy(r + HDR, d, sizeof *d);
            uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
            u[0] = vb; u[1] = 0u; u[2] = 0u; u[3] = voff; u[4] = voff + ((vb + 15u) & ~15u); u[5] = 0u; u[6] = (uint32_t)ver; u[7] = 0;
            if (ver) memcpy((uint8_t *)u + UPO_W * 4u, v, vb);
            const uint32_t n = put_state(t, st, r + fixed);
            rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, 0);
            sa2v_gfx_up_inplace_n[0]++; sa2v_gfx_up_inplace_n[1] += vb;
            unlock(t); return;
        }
    }
    if ((t->up_mode & 2) && t->up_on && v && vb && d->prim != 3) {   /* rq_up: write the data once, into the GPU-visible slice */
        uint32_t mx = 0, voff = 0; const int idx = d->indexed ? (ix != NULL && ib) : 0;
        if (!d->indexed || idx) {
            if (!idx || up_scan(d, ix, ib, &mx)) {
                const uint32_t need = ((vb + 15u) & ~15u) + (idx ? ((ib + 15u) & ~15u) : 0u);
                uint8_t *dst = up_alloc(t, need, &voff);
                if (dst) {
                    const uint32_t td = rq_us(); rq_placed_path = 1;
                    memcpy(dst, v, vb); if (idx) memcpy(dst + ((vb + 15u) & ~15u), ix, ib);
                    up_dsb();
                    if (td) rq_data_us = rq_us() - td;
                    const int ver = (t->up_mode & 4) != 0;
                    const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + (ver ? A8(vb) + A8(idx ? ib : 0u) : 0u);
                    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
                    memcpy(r + HDR, d, sizeof *d);
                    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
                    u[0] = vb; u[1] = idx ? ib : 0u; u[2] = idx; u[3] = voff; u[4] = voff + ((vb + 15u) & ~15u); u[5] = mx; u[6] = ver; u[7] = 0;
                    if (ver) { memcpy((uint8_t *)u + UPO_W * 4u, v, vb); if (idx) memcpy((uint8_t *)u + UPO_W * 4u + A8(vb), ix, ib); }
                    const uint32_t n = put_state(t, st, r + fixed);
                    rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, 0);
                    sa2v_rq_up_n[15] += vb + (idx ? ib : 0u);
                    unlock(t); return;
                }
            }
        }
    }
    const uint32_t fixed = HDR + A8(sizeof *d) + 16u + A8(vcopy) + A8(icopy);
    if (fixed > t->size / 2u) {                       /* too big for the ring: state record, then the call on this thread */
        uint8_t *r = rbegin(t, HDR + SA2V_GFX_DELTA_MAX);
        const uint32_t n = put_state_noclear(t, st, r + HDR);
        rcommit(t, r, R_STATE, HDR + n, HDR);
        direct_fence(t);
        v2_leave(t, &t->inner, t->inner.ctx); ps100_flush(t); ncx_flush_carry(t); t->ws_unconsumed = 0;
        if (!ND3_DISCARD()) t->inner.draw_up(t->inner.ctx, st, d, v, vb, ix, ib);
        unlock(t); return;
    }
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, d, sizeof *d);
    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
    u[0] = vb; u[1] = ib; u[2] = ix != NULL; u[3] = v != NULL;
    { const uint32_t td = rq_us();
    if (vcopy) memcpy((uint8_t *)u + 16, v, vcopy);
    if (icopy) memcpy((uint8_t *)u + 16 + A8(vcopy), ix, icopy);
    if (td) rq_data_us = rq_us() - td; }
    sa2v_rq_up_n[0]++; sa2v_rq_up_n[1] += vcopy + icopy;
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_DRAW_UP, fixed + n, fixed);
    unlock(t);
}
static void w_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { PRE();
    if (__builtin_expect(!sa2v_rq_time, 1)) { w_draw_up_i(c, st, d, v, vb, ix, ib); return; }
    rq_data_us = 0; rq_placed_path = 0;
    const uint32_t t0 = rq_us();
    w_draw_up_i(c, st, d, v, vb, ix, ib);
    const uint32_t dt = rq_us() - t0, k = rq_placed_path ? 3u : 0u;
    sa2v_rq_t[k]++; sa2v_rq_t[k + 1] += dt; sa2v_rq_t[k + 2] += rq_data_us;
}
/* deferred vertex jobs: as w_draw_up, but the job writes the vertex bytes into the record (f->post gets their place) */
static void w_draw_up_fill_i(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vb, const void *ix, uint32_t ib,
                           const sa2v_gfx_fill *f) { PRE();
    if (NOD3D_DROP()) return;
    NCE_T0();   /* id 61 */
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    const uint32_t icopy = ix ? ib : 0u;
    if ((t->up_mode & 1) && t->up_on && vb && d->prim != 3) {   /* rq_up: the job writes the vertices straight into the GPU-visible slice, the indices are copied there */
        uint32_t mx = 0, voff = 0; const int idx = d->indexed ? (ix != NULL && ib) : 0;
        if ((!d->indexed || idx) && (!idx || up_scan(d, ix, ib, &mx))) {
            const uint32_t need = ((vb + 15u) & ~15u) + (idx ? ((ib + 15u) & ~15u) : 0u);
            uint8_t *dst = up_alloc(t, need, &voff);
            if (dst) {
                t->st.fills++; rq_placed_path = 1;
                if (idx) memcpy(dst + ((vb + 15u) & ~15u), ix, ib);
                const int ver = (t->up_mode & 4) != 0;
                const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + (ver ? A8(vb) + A8(idx ? ib : 0u) : 0u);
                uint8_t *r = rbegin(t, fixed + (st ? SA2V_GFX_DELTA_MAX : 0u));
                memcpy(r + HDR, d, sizeof *d);
                uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
                u[0] = vb; u[1] = idx ? ib : 0u; u[2] = idx; u[3] = voff; u[4] = voff + ((vb + 15u) & ~15u); u[5] = mx; u[6] = ver; u[7] = 1;
                if (ver) { if (idx) memcpy((uint8_t *)u + UPO_W * 4u + A8(vb), ix, ib); }
                uint32_t ticket = f->post(f, dst);                /* from here the job owns dst[0, vb) until the ticket */
                if (!f->wait) { u[7] = 0u; ticket = 0u; up_dsb(); }
                else if (ticket & 0x80000000u) { if (t->fill_wait2 != f->wait) t->fill_wait2 = f->wait; }
                else { if (t->fill_wait != f->wait) t->fill_wait = f->wait; }
                if (st) {
                    const uint32_t n = put_state(t, st, r + fixed);
                    rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, ticket);
                } else {
                    rcommit_aux(t, r, R_DRAW_UPO, fixed, 0u, ticket);
                }
                sa2v_rq_up_n[14]++; sa2v_rq_up_n[15] += vb + (idx ? ib : 0u);
                unlock(t); return;
            }
        }
    }
    const uint32_t fixed = HDR + A8(sizeof *d) + 16u + A8(vb) + A8(icopy);
    t->st.fills++;
    sa2v_rq_up_n[2]++; sa2v_rq_up_n[3] += vb; sa2v_rq_up_n[4] += icopy;
    if (fixed > t->size / 2u || !vb) {               /* too big for the ring: as w_draw_up's direct path, with a scratch */
        if (st) {
            uint8_t *r = rbegin(t, HDR + SA2V_GFX_DELTA_MAX);
            const uint32_t n = put_state_noclear(t, st, r + HDR);
            rcommit(t, r, R_STATE, HDR + n, HDR);
        }
        direct_fence(t);
        v2_leave(t, &t->inner, t->inner.ctx); ps100_flush(t); ncx_flush_carry(t); t->ws_unconsumed = 0;
        uint8_t *tmp = (uint8_t *)malloc(vb ? vb : 1u);
        if (tmp) { const uint32_t tk_ = f->post(f, tmp); if (f->wait) { if (&sa2v_vj_flush_pub) sa2v_vj_flush_pub(); f->wait(tk_); } if (!ND3_DISCARD()) t->inner.draw_up(t->inner.ctx, st ? st : &t->ws, d, tmp, vb, ix, ib); free(tmp); }
        unlock(t); return;
    }
    uint8_t *r = rbegin(t, fixed + (st ? SA2V_GFX_DELTA_MAX : 0u));
    memcpy(r + HDR, d, sizeof *d);
    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
    u[0] = vb; u[1] = ib; u[2] = ix != NULL; u[3] = 1u;
    if (icopy) memcpy((uint8_t *)u + 16 + A8(vb), ix, icopy);
    uint32_t ticket, n = 0;
    { NCE_T0(); ticket = f->post(f, (uint8_t *)u + 16); NCE_T1(59); }   /* from here the job owns those vb bytes until the ticket */
    const uint32_t rtype = f->wait ? R_DRAW_UP_FILL : R_DRAW_UP;
    if (!f->wait) ticket = 0u;
    else if (ticket & 0x80000000u) { if (t->fill_wait2 != f->wait) t->fill_wait2 = f->wait; }
    else { if (t->fill_wait != f->wait) t->fill_wait = f->wait; }
    if (st) {
        { NCE_T0(); n = put_state(t, st, r + fixed); NCE_T1(60); }
        rcommit_aux(t, r, rtype, fixed + n, fixed, ticket);
    } else {
        rcommit_aux(t, r, rtype, fixed, 0u, ticket);
    }
    unlock(t);
    NCE_T1(61);
}
static void w_draw_up_fill(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_fill *f) { PRE();
    if (__builtin_expect(!sa2v_rq_time, 1)) { w_draw_up_fill_i(c, st, d, vb, ix, ib, f); return; }
    rq_placed_path = 0;
    const uint32_t t0 = rq_us();
    w_draw_up_fill_i(c, st, d, vb, ix, ib, f);
    const uint32_t dt = rq_us() - t0, k = rq_placed_path ? 8u : 6u;
    sa2v_rq_t[k]++; sa2v_rq_t[k + 1] += dt;
}
/* Stage 2a packet draw (sa2v_packet.h): one record = header + the sa2v_pkt_record by value (80 B) + the delta runs + the
 * state delta (4 B when the front end left nothing dirty). The worker applies the state delta, then the record's fields
 * (sa2v_pkt_apply_state: ids, stream 0, stage textures, delta register values; no dirty bits), then calls the inner
 * draw_packet with its copy: so a front end may write those fields into its state without dirty bits (cheapest) or with
 * them (the delta then carries them too); both leave the worker's copy equal to the front end's. */
static void w_draw_packet(void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *pr, const void *dl, uint32_t db) { PRE();
    if (NOD3D_DROP()) return;
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    if (!dl) db = 0;
    if (t->mirror && sa2v_pkt_delta_check(pr, db ? dl : NULL, db)) t->st.packet_bad++;   /* (verify only: the inner backend checks and refuses it) */
    const uint32_t fixed = HDR + A8(sizeof *pr) + A8(db);
    if (fixed > t->size / 2u) {                       /* (a delta can be at most ~8 KB: only with a tiny ring) */
        uint8_t *r = rbegin(t, HDR + SA2V_GFX_DELTA_MAX);
        const uint32_t n = put_state_pkt(t, st, r + HDR, pr, db ? dl : NULL, db);   /* (verify: the mirror gets the fields too) */
        rcommit(t, r, R_STATE, HDR + n, HDR);
        direct_fence(t);                              /* the worker is idle: its copy may be written from here */
        v2_leave(t, &t->inner, t->inner.ctx); ps100_flush(t); ncx_flush_carry(t); t->ws_unconsumed = 0;
        sa2v_pkt_apply_state(&t->ws, pr, db ? dl : NULL, db);
        if (!ND3_DISCARD()) t->inner.draw_packet(t->inner.ctx, &t->ws, pr, db ? dl : NULL, db);
        t->st.packets++;
        unlock(t); return;
    }
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, pr, sizeof *pr);
    if (db) memcpy(r + HDR + A8(sizeof *pr), dl, db);
    const uint32_t n = put_state_pkt(t, st, r + fixed, pr, db ? dl : NULL, db);
    const uint32_t used = A8(fixed + n);
    t->st.packets++; t->pkt_sum += used; if (used > t->st.packet_rec_max) t->st.packet_rec_max = used;
    rcommit_aux(t, r, R_DRAW_PACKET, fixed + n, fixed, db);
    unlock(t);
}
static void w_present(void *c, const sa2v_gfx_state *st) { PRE();
    sa2v_gfx_thread *t = T_OF(c); lock(t);
    { const uint32_t k1 = t->presents_sent + 1u, q = k1 & 15u;
      /* the slot is reused every 16 Presents: the worker must have run Present k1-16 (it reads the slot before presents_done passes it).
       * Always true with frames_ahead 1..15 (the wait below); frames_ahead 0 (unbounded) could otherwise lap the worker and overwrite a
       * mailbox it had not read yet. One acquire load per frame; it also gives the write-after-read ordering the race detector needs. */
      if (k1 > 16u && (int32_t)(LD(&t->presents_done) - (k1 - 16u)) < 0) pwait(t, W_PRESENT, k1 - 16u);
      pq_n[q] = sa2v_pace_mail_n; pq_t[q] = sa2v_pace_mail_ticks; pq_s[q] = sa2v_pace_mail_start;
      sa2v_pace_mail_n = 0; sa2v_pace_mail_ticks = 0; }
    uint8_t *r = rbegin(t, HDR + SA2V_GFX_DELTA_MAX);
    const uint32_t n = put_state(t, st, r + HDR);
    /* rq_up: the mode for the NEXT frame is decided here, at the frame boundary; the Present record carries the split the backend applies from then on */
    const int um = sa2v_gt_rq_up & 0x17, on_next = t->up_ok && (um & 0x13) != 0;   /* (bit 16: job UP arenas, native-mt E) */
    rcommit_aux(t, r, R_PRESENT, HDR + n, HDR, on_next ? t->up_limit : 0u);
    t->up_mode = um; t->up_on = on_next; t->up_pos = 0;
    const uint32_t k = ++t->presents_sent;
    if (t->up_njobs) up_jobs_guard(t, 0);   /* C-J6: the slice of frame k may hold the arena of a job that is still being written */
    if (sa2v_rq_time) { sa2v_rq_t[27] = k; sa2v_rq_t[28] = rq_us(); }
    kick(t);
    if (t->cfg.frames_ahead && k > t->cfg.frames_ahead) pwait(t, W_PRESENT, k - t->cfg.frames_ahead);
    if (PMODE(t) && !OWNER(t)) { t->owner_tid = self_tid(); __atomic_store_n(&t->owner_tp, self_tp(), __ATOMIC_RELAXED); }   /* gxm_plock: the presenter owns */
    unlock(t);
    if (PMODE(t) == 1) owner_release(t);   /* a window for other threads at every frame boundary */
}
static void dev_rec(sa2v_gfx_thread *t, uint32_t type, const sa2v_gfx_device_desc *dd) { PRE();
    lock(t);
    if (t->up_njobs) up_jobs_guard(t, 1);   /* C-J6: no builder writes into the ring the device change may free */
    const uint32_t fixed = HDR + (dd ? A8(sizeof *dd) : 0u);
    uint8_t *r = rbegin(t, fixed);
    if (dd) memcpy(r + HDR, dd, sizeof *dd);
    rcommit(t, r, type, fixed, 0);
    t->need_full = 1;                                 /* the front end resets/rebinds state around device changes */
    pwait(t, W_FENCE, 0);                              /* synchronous, as before */
    if (type == R_DEV_CREATE || type == R_DEV_RESET) up_query(t); else { t->up_ok = 0; t->up_on = 0; }   /* rq_up: the backend's ring exists now */
    unlock(t);
}
static void w_dev_create(void *c, const sa2v_gfx_device_desc *d) { dev_rec(T_OF(c), R_DEV_CREATE, d); }
static void w_dev_reset(void *c, const sa2v_gfx_device_desc *d) { dev_rec(T_OF(c), R_DEV_RESET, d); }
static void w_dev_destroy(void *c) { dev_rec(T_OF(c), R_DEV_DESTROY, NULL); }

static void res_rec(sa2v_gfx_thread *t, uint32_t type, const sa2v_gfx_resource *res, const sa2v_gfx_update *u) { PRE();
    lock(t);
    const uint32_t cb = res->code ? res->code_bytes : 0u, db = u && u->data ? u->bytes : 0u;
    const uint32_t need = HDR + A8(sizeof *res) + (u ? A8(sizeof *u) : 0u) + A8(cb) + A8(db);
    if (need > t->size / 2u) {                        /* a big texture upload: run it here once the worker is idle */
        direct_fence(t);
        if (type == R_RES_CREATE) t->inner.resource_create(t->inner.ctx, res);
        else if (type == R_RES_DESTROY) t->inner.resource_destroy(t->inner.ctx, res);
        else t->inner.resource_update(t->inner.ctx, res, u);
        unlock(t); return;
    }
    uint8_t *r = rbegin(t, need), *q = r + HDR;
    memcpy(q, res, sizeof *res); q += A8(sizeof *res);
    if (u) { memcpy(q, u, sizeof *u); q += A8(sizeof *u); }
    if (cb) memcpy(q, res->code, cb);
    q += A8(cb);
    if (db) memcpy(q, u->data, db);
    rcommit(t, r, type, need, 0);
    unlock(t);
}
/* zero-copy update: the record carries the caller's data pointer (aux = 1); the caller keeps the bytes until upload_wait.
 * The ticket is the ring position after the record: the worker advances `tail` past a record only after running it. */
static uint32_t w_res_update_borrowed(void *c, const sa2v_gfx_resource *res, const sa2v_gfx_update *u) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (res->code) { res_rec(t, R_RES_UPDATE, res, u); return 0; }   /* (not a texture level: copy as usual) */
    lock(t);
    const uint32_t need = HDR + A8(sizeof *res) + A8(sizeof *u);
    uint8_t *r = rbegin(t, need), *q = r + HDR;
    memcpy(q, res, sizeof *res); q += A8(sizeof *res);
    memcpy(q, u, sizeof *u);
    rcommit_aux(t, r, R_RES_UPDATE, need, 0, 1u);
    t->st.lent++;
    uint32_t ticket = t->head_local;
    if (!ticket) { pwait(t, W_FENCE, 0); }            /* 0 means "nothing pending": at the 4 GB wrap, just finish it now */
    unlock(t);
    return ticket;
}
static void w_upload_wait(void *c, uint32_t ticket) { PRE();
    sa2v_gfx_thread *t = T_OF(c);
    if (!ticket) return;
    lock(t);
    if (t->head_local - ticket < t->size) pwait(t, W_TICKET, ticket);   /* older than a whole ring: long done */
    unlock(t);
}
static void w_res_create(void *c, const sa2v_gfx_resource *r) { res_rec(T_OF(c), R_RES_CREATE, r, NULL); }
static void w_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { res_rec(T_OF(c), R_RES_UPDATE, r, u); }
static void w_res_destroy(void *c, const sa2v_gfx_resource *r) { res_rec(T_OF(c), R_RES_DESTROY, r, NULL); }
static void w_on_call(void *c, const sa2v_gfx_call *k) {
    sa2v_gfx_thread *t = T_OF(c); lock(t); direct_fence(t); t->inner.on_call(t->inner.ctx, k); unlock(t);
}
/* only D3DXLoadSurfaceFromSurface reaches the inner backend (it reads pixels the GPU drew: the GXM backend copies the back
 * buffer into a texture); the other d3dx entries reach it fully as resource create/update records, so they cost no fence */
static void w_on_d3dx(void *c, const sa2v_gfx_d3dx *k) {
    if (k->entry != SA2V_D3DX_LOAD_SURFACE) return;
    sa2v_gfx_thread *t = T_OF(c); lock(t); direct_fence(t); t->inner.on_d3dx(t->inner.ctx, k); unlock(t);
}

/* ----------------------------------------------------------------------------------------- lifecycle */
static sa2v_gfx_thread *s_active_gfx_thread;
sa2v_gfx_backend sa2v_gfx_thread_backend(const sa2v_gfx_backend *inner, const sa2v_gfx_thread_cfg *cfg, sa2v_gfx_thread **out) {
    if (out) *out = NULL;
    sa2v_gfx_thread_cfg c; if (cfg) c = *cfg; else sa2v_gfx_thread_cfg_default(&c);
    if (!c.batch) c.batch = 1;
    uint32_t size = 64u << 10;
    while (size < c.ring_kb * 1024u && size < (256u << 20)) size <<= 1;
    sa2v_gfx_thread *t = (sa2v_gfx_thread *)calloc(1, sizeof *t);
    if (!t) return *inner;
#ifdef __vita__
    {
        SceUID uid = sceKernelAllocMemBlock("sa2v_gxmq", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
        void *base = NULL;
        if (uid < 0 || sceKernelGetMemBlockBase(uid, &base) < 0) { if (uid >= 0) sceKernelFreeMemBlock(uid); free(t); return *inner; }
        t->ring = (uint8_t *)base; t->ring_uid = uid;
    }
#else
    t->ring = (uint8_t *)malloc(size);
    if (!t->ring) { free(t); return *inner; }
#endif
    t->inner = *inner; t->cfg = c; t->size = size; t->mask = size - 1u; t->need_full = 1;
    SET_PMODE(t, c.plock >= 0 && c.plock <= 2 ? c.plock : 0);
    if (c.verify) t->mirror = (sa2v_gfx_state *)calloc(1, sizeof *t->mirror);
    if (sa2v_plat_sem_init(&t->wsem) || sa2v_plat_sem_init(&t->psem) ||
        sa2v_plat_thread_create(worker, t, (c.stack_kb ? c.stack_kb : 512u) << 10, "sa2v_gxm_submit")) {
#ifdef __vita__
        sceKernelFreeMemBlock(t->ring_uid);
#else
        free(t->ring);
#endif
        free(t->mirror); free(t); return *inner;
    }
    t->alive = 1;
    __atomic_store_n(&s_active_gfx_thread, t, __ATOMIC_RELEASE);
    if (out) *out = t;
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "gxm-thread"; b.ctx = t;
    b.device_create = inner->device_create ? w_dev_create : NULL;
    b.device_reset = inner->device_reset ? w_dev_reset : NULL;
    b.device_destroy = inner->device_destroy ? w_dev_destroy : NULL;
    b.begin_scene = inner->begin_scene ? w_begin : NULL;
    b.end_scene = inner->end_scene ? w_end : NULL;
    b.clear = inner->clear ? w_clear : NULL;
    b.draw = inner->draw ? w_draw : NULL;
    b.draw_up = inner->draw_up ? w_draw_up : NULL;
    b.present = inner->present ? w_present : NULL;
    b.resource_create = inner->resource_create ? w_res_create : NULL;
    b.resource_update = inner->resource_update ? w_res_update : NULL;
    b.resource_destroy = inner->resource_destroy ? w_res_destroy : NULL;
    b.on_call = inner->on_call ? w_on_call : NULL;
    b.on_d3dx = inner->on_d3dx ? w_on_d3dx : NULL;
    if (inner->resource_update && !inner->on_call) { b.resource_update_borrowed = w_res_update_borrowed; b.upload_wait = w_upload_wait; }
    b.draw_packet = inner->draw_packet ? w_draw_packet : NULL;
    b.draw_up_fill = inner->draw_up ? w_draw_up_fill : NULL;
    b.draw_inst = inner->draw ? w_draw_inst : NULL;
    b.draw_grp = inner->draw ? w_draw_grp : NULL; b.draw_group = NULL;
    b.v2_def = inner->draw && inner->v2_reset ? w_v2_def : NULL; b.v2_batch = inner->draw && inner->v2_reset ? w_v2_batch : NULL; b.v2_batch_x = inner->draw && inner->v2_reset ? w_v2_batch_x : NULL; b.ar_v2_batch = inner->draw && inner->v2_reset ? w_ar_v2_batch : NULL; b.v2_reset = NULL; b.v2_land = inner->draw && inner->v2_reset ? w_v2_land : NULL;
    b.draw_ncx = inner->draw ? w_draw_ncx : NULL;
    return b;
}

/* ---- job sub-streams + splice (native-mt L1; contracts in sa2v_gfx_thread.h) ---- */
void sa2v_gfx_job_init(sa2v_gfx_job *j, void *buf, uint32_t cap) { memset(j, 0, sizeof *j); j->buf = (uint8_t *)buf; j->cap = cap & ~7u; }
int sa2v_gfx_job_idle(const sa2v_gfx_job *j) { return !LD(&j->pending) && LD(&j->state) != SA2V_GFX_JOB_BUILD; }
void sa2v_gfx_job_begin(sa2v_gfx_job *j, int delta_v2) {
    j->used = 0; j->records = 0; j->need_full = 1; j->delta_v2 = delta_v2 != 0; j->full_states = 0; j->delta_bytes = 0;
    j->up_dst = NULL; j->up_cap = 0; j->up_used = 0; j->up_np = j->up_bp = j->up_nc = j->up_bc = 0;
    ST(&j->state, (uint32_t)SA2V_GFX_JOB_BUILD);
}
int sa2v_gfx_job_draw(sa2v_gfx_job *j, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    if (j->state != SA2V_GFX_JOB_BUILD) return 0;
    const int small = j->delta_v2 && !(d->indexed | d->up) && !(d->base_vertex | d->min_vertex | d->start_index | d->stride | d->index_format);
    const uint32_t fixed = HDR + (small ? DRAW_S_BYTES : A8(sizeof *d));
    if (d->up || j->used + fixed + SA2V_GFX_DELTA_MAX > j->cap) { ST(&j->state, (uint32_t)SA2V_GFX_JOB_FAILED); return 0; }   /* UP draws carry data: not a job record */
    uint8_t *r = j->buf + j->used;
    if (small) { uint32_t *q = (uint32_t *)(r + HDR); q[0] = d->prim; q[1] = d->prim_count; q[2] = d->vertices; q[3] = d->start_vertex; }
    else memcpy(r + HDR, d, sizeof *d);
    const int full = j->need_full != 0; j->need_full = 0;
    const uint32_t n = j->delta_v2 ? sa2v_gfx_delta_enc2(st, full, (uint32_t *)(r + fixed)) : sa2v_gfx_delta_enc(st, full, (uint32_t *)(r + fixed));
    if (full) j->full_states++; else j->delta_bytes += n;
    rec_hdr *h = (rec_hdr *)r; h->type = small ? R_DRAW_S : R_DRAW; h->size = A8(fixed + n); h->delta_off = fixed; h->aux = 0;
    j->used += h->size; j->records++;
    return 1;
}
/* native-mt E: an UP draw in a job (contract in the header). Same record layouts as w_draw_up_i, so exec() replays them unchanged. */
int sa2v_gfx_job_draw_up(sa2v_gfx_job *j, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    if (j->state != SA2V_GFX_JOB_BUILD) return 0;
    const uint32_t vcopy = v ? vb : 0u, icopy = ix ? ib : 0u;
    uint8_t *r = j->buf + j->used;
    uint32_t fixed, type;
    if (j->up_dst && v && vb && d->prim != 3) {                      /* PLACED: written once, into the GPU-visible slice of the grant's frame */
        uint32_t mx = 0; const int idx = d->indexed ? (ix != NULL && ib) : 0;
        const uint32_t pos = (j->up_used + 15u) & ~15u, need = ((vb + 15u) & ~15u) + (idx ? ((ib + 15u) & ~15u) : 0u);
        if ((!d->indexed || idx) && (!idx || up_scan(d, ix, ib, &mx)) && need <= j->up_cap && pos <= j->up_cap - need) {
            const uint32_t ver = j->up_ver;
            fixed = HDR + A8(sizeof *d) + UPO_W * 4u + (ver ? A8(vb) + A8(idx ? ib : 0u) : 0u);
            if (j->used + fixed + SA2V_GFX_DELTA_MAX > j->cap) { ST(&j->state, (uint32_t)SA2V_GFX_JOB_FAILED); return 0; }
            uint8_t *dst = j->up_dst + pos;
            memcpy(dst, v, vb); if (idx) memcpy(dst + ((vb + 15u) & ~15u), ix, ib);   /* (the dsb before DONE: sa2v_gfx_job_finish) */
            memcpy(r + HDR, d, sizeof *d);
            uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
            u[0] = vb; u[1] = idx ? ib : 0u; u[2] = (uint32_t)idx; u[3] = j->up_off + pos; u[4] = u[3] + ((vb + 15u) & ~15u); u[5] = mx; u[6] = ver; u[7] = 0;
            if (ver) { memcpy((uint8_t *)u + UPO_W * 4u, v, vb); if (idx) memcpy((uint8_t *)u + UPO_W * 4u + A8(vb), ix, ib); }
            j->up_used = pos + need; j->up_np++; j->up_bp += vb + (idx ? ib : 0u);
            type = R_DRAW_UPO;
            goto state;
        }
    }
    fixed = HDR + A8(sizeof *d) + 16u + A8(vcopy) + A8(icopy);            /* COPY: the bytes travel in the job's buffer (R_DRAW_UP) */
    if (j->used + fixed + SA2V_GFX_DELTA_MAX > j->cap) { ST(&j->state, (uint32_t)SA2V_GFX_JOB_FAILED); return 0; }
    {
        memcpy(r + HDR, d, sizeof *d);
        uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
        u[0] = vb; u[1] = ib; u[2] = ix != NULL; u[3] = v != NULL;
        if (vcopy) memcpy((uint8_t *)u + 16, v, vcopy);
        if (icopy) memcpy((uint8_t *)u + 16 + A8(vcopy), ix, icopy);
        j->up_nc++; j->up_bc += vcopy + icopy;
        type = R_DRAW_UP;
    }
state:;
    const int full = j->need_full != 0; j->need_full = 0;
    const uint32_t n = j->delta_v2 ? sa2v_gfx_delta_enc2(st, full, (uint32_t *)(r + fixed)) : sa2v_gfx_delta_enc(st, full, (uint32_t *)(r + fixed));
    if (full) j->full_states++; else j->delta_bytes += n;
    rec_hdr *h = (rec_hdr *)r; h->type = type; h->size = A8(fixed + n); h->delta_off = fixed; h->aux = 0;
    j->used += h->size; j->records++;
    return 1;
}
uint32_t sa2v_gfx_job_up_arena(sa2v_gfx_thread *t, sa2v_gfx_job *j, uint32_t bytes) {
    j->up_dst = NULL; j->up_cap = 0; j->up_used = 0;
    if (!t || !t->alive || !bytes || bytes > (1u << 24) || LD(&j->state) != SA2V_GFX_JOB_BUILD) { sa2v_gfx_job_up_n[1]++; return 0; }
    bytes = (bytes + 15u) & ~15u;
    lock(t);
    uint32_t n = 0;                                                   /* forget the jobs that left BUILD (and this job's older use: it was idle) */
    for (uint32_t i = 0; i < t->up_njobs; i++) { sa2v_gfx_job *o = t->up_jobs[i]; if (o != j && LD(&o->state) == SA2V_GFX_JOB_BUILD) t->up_jobs[n++] = o; }
    t->up_njobs = n;
    uint32_t off = 0; uint8_t *dst = NULL; const uint32_t pos0 = t->up_pos;
    if ((t->up_mode & 16) && n < 8u) dst = up_alloc(t, bytes, &off);
    if (!dst) { sa2v_gfx_job_up_n[1]++; unlock(t); return 0; }
    j->up_dst = dst; j->up_off = off; j->up_cap = bytes; j->up_pos0 = t->up_pos - bytes;
    j->up_frame = t->presents_sent; j->up_epoch = t->up_epoch; j->up_ver = (t->up_mode & 4) != 0;
    if (sa2v_gfx_splice_mut == 5) t->up_pos = pos0;                   /* TEST ONLY: not reserved */
    t->up_jobs[t->up_njobs++] = j;
    sa2v_gfx_job_up_n[0]++;
    unlock(t);
    return bytes;
}
uint32_t sa2v_gfx_up_inplace_n[4];
int sa2v_gfx_job_up_live(sa2v_gfx_thread *t, const sa2v_gfx_job *j) {
    if (!t || !t->alive || !j->up_dst) return 0;
    lock(t);
    const int live = t->up_on && (t->up_mode & 16) && j->up_frame == t->presents_sent && j->up_epoch == t->up_epoch;
    unlock(t);
    return live;
}
uint8_t *sa2v_gfx_thread_up_alloc_inplace(sa2v_gfx_thread *t, uint32_t bytes) {
    if (!t || !t->alive || !bytes || bytes > (1u << 20)) return NULL;
    bytes = (bytes + 15u) & ~15u;
    lock(t);
    uint32_t off = 0;
    uint8_t *dst = (t->up_mode & 16) ? up_alloc(t, bytes, &off) : NULL;
    unlock(t);
    return dst;
}
void sa2v_gfx_thread_up_dsb(void) { up_dsb(); }
int sa2v_gfx_thread_ptcl_batch(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_ptcl_item *it, uint32_t n) { PRE();
    if (!t || !t->alive || t->mirror || !st || !it || n < 2u || n > 128u) return 0;
    if (!t->inner.draw_up_placed || !(t->up_mode & 16) || (t->up_mode & 4) || !t->up_on || !t->up_base) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    if ((int32_t)(LD(&t->presents_done) + 1u - t->presents_sent) < 0) { unlock(t); return 0; }
    const uint8_t *sb = t->up_base + (size_t)(t->presents_sent % t->up_ns) * t->up_slice;
    const uint32_t stride = it[0].stride;
    if (!stride) { unlock(t); return 0; }
    uint32_t total_vb = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = (const uint8_t *)it[i].alias;
        const uint32_t vb = it[i].nv * stride;
        if (!p || it[i].nv < 3u || it[i].stride != stride || p < sb || p >= sb + t->up_pos || vb > t->up_pos || (uint32_t)(p - sb) > t->up_pos - vb || ((uint32_t)(p - sb) & 15u)) {
            unlock(t); return 0;
        }
        total_vb += vb;
    }
    const uint32_t fixed = HDR + 8u + 16u * n;
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    uint32_t *hdr = (uint32_t *)(r + HDR);
    hdr[0] = n; hdr[1] = stride;
    uint32_t *dst = hdr + 2;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = (const uint8_t *)it[i].alias;
        dst[4u * i + 0u] = it[i].tex0;
        dst[4u * i + 1u] = (uint32_t)(p - t->up_base);
        dst[4u * i + 2u] = it[i].nv * stride;
        dst[4u * i + 3u] = it[i].nv;
    }
    const uint32_t dn = put_state(t, st, r + fixed);
    rcommit_aux(t, r, R_PTCL_BATCH, fixed + dn, fixed, 0u);
    sa2v_gfx_up_inplace_n[0] += n; sa2v_gfx_up_inplace_n[1] += total_vb;
    unlock(t);
    return 1;
}
int sa2v_gfx_thread_draw_up_fill_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_fill *f, const sa2v_gfx_inst *mtx) { PRE();
    if (!t || !t->alive || t->mirror || !sa2v_gfx_inst_mtx || !vb || d->prim == 3) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    if (!(t->up_mode & 1) || !t->up_on || (t->up_mode & 4)) { unlock(t); return 0; }
    uint32_t mx = 0, voff = 0; const int idx = d->indexed ? (ix != NULL && ib) : 0;
    if ((d->indexed && !idx) || (idx && !up_scan(d, ix, ib, &mx))) { unlock(t); return 0; }
    const uint32_t need = ((vb + 15u) & ~15u) + (idx ? ((ib + 15u) & ~15u) : 0u);
    uint8_t *dst = up_alloc(t, need, &voff);
    if (!dst) { unlock(t); return 0; }
    t->st.fills++;
    if (idx) memcpy(dst + ((vb + 15u) & ~15u), ix, ib);
    const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + A8(17u * 4u);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, d, sizeof *d);
    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
    u[0] = vb; u[1] = idx ? ib : 0u; u[2] = idx; u[3] = voff; u[4] = voff + ((vb + 15u) & ~15u); u[5] = mx; u[6] = 2u; u[7] = 1u;
    u[UPO_W] = mtx->flags; memcpy(u + UPO_W + 1u, mtx->m, 64);
    uint32_t ticket = f->post(f, dst);
    if (!f->wait) { u[7] = 0u; ticket = 0u; up_dsb(); }
    else if (ticket & 0x80000000u) { if (t->fill_wait2 != f->wait) t->fill_wait2 = f->wait; }
    else { if (t->fill_wait != f->wait) t->fill_wait = f->wait; }
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, ticket);
    sa2v_rq_up_n[14]++; sa2v_rq_up_n[15] += vb + (idx ? ib : 0u);
    unlock(t);
    return 1;
}
int sa2v_gfx_thread_draw_up_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_inst *mtx) { PRE();
    if (!t || !t->alive || t->mirror || !sa2v_gfx_inst_mtx || !v || !vb || d->prim == 3) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    if (!(t->up_mode & (2 | 16)) || !t->up_on || (t->up_mode & 4)) { unlock(t); return 0; }
    uint32_t mx = 0, voff = 0; const int idx = d->indexed ? (ix != NULL && ib) : 0;
    if ((d->indexed && !idx) || (idx && !up_scan(d, ix, ib, &mx))) { unlock(t); return 0; }
    /* Zero-copy in-place fast path when v already resides in the active UP ring slice (e.g. chao_up_alloc or particle alias) */
    if (!idx && t->up_base && (t->up_mode & 16)) {
        const uint8_t *sb = t->up_base + (size_t)(t->presents_sent % t->up_ns) * t->up_slice, *p = (const uint8_t *)v;
        if (p >= sb && p < sb + t->up_pos && vb <= t->up_pos && (uint32_t)(p - sb) <= t->up_pos - vb && !((uint32_t)(p - sb) & 15u) &&
            (int32_t)(LD(&t->presents_done) + 1u - t->presents_sent) >= 0) {
            voff = (uint32_t)(p - t->up_base);
            up_dsb();
            const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + A8(17u * 4u);
            uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
            memcpy(r + HDR, d, sizeof *d);
            uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
            u[0] = vb; u[1] = 0u; u[2] = 0u; u[3] = voff; u[4] = voff; u[5] = 0u; u[6] = 2u; u[7] = 0u;
            u[UPO_W] = mtx->flags; memcpy(u + UPO_W + 1u, mtx->m, 64);
            const uint32_t n = put_state(t, st, r + fixed);
            rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, 0u);
            sa2v_gfx_up_inplace_n[0]++; sa2v_gfx_up_inplace_n[1] += vb;
            unlock(t);
            return 1;
        }
    }
    if (!(t->up_mode & 2)) { unlock(t); return 0; }
    const uint32_t need = ((vb + 15u) & ~15u) + (idx ? ((ib + 15u) & ~15u) : 0u);
    uint8_t *dst = up_alloc(t, need, &voff);
    if (!dst) { unlock(t); return 0; }
    memcpy(dst, v, vb);
    if (idx) memcpy(dst + ((vb + 15u) & ~15u), ix, ib);
    up_dsb();
    const uint32_t fixed = HDR + A8(sizeof *d) + UPO_W * 4u + A8(17u * 4u);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, d, sizeof *d);
    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
    u[0] = vb; u[1] = idx ? ib : 0u; u[2] = idx; u[3] = voff; u[4] = voff + ((vb + 15u) & ~15u); u[5] = mx; u[6] = 2u; u[7] = 0u;
    u[UPO_W] = mtx->flags; memcpy(u + UPO_W + 1u, mtx->m, 64);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit_aux(t, r, R_DRAW_UPO, fixed + n, fixed, 0u);
    sa2v_rq_up_n[15] += vb + (idx ? ib : 0u);
    unlock(t);
    return 1;
}
int sa2v_gfx_thread_draw_bfly_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d,
                                  const sa2v_gfx_bfly_inst *insts, uint32_t n_inst, const sa2v_gfx_inst *mtx) { PRE();
    if (!t || !t->alive || t->mirror || !d || !insts || !n_inst || n_inst > 192u || d->vertices < 3u) return 0;
    if (mtx && !sa2v_gfx_inst_mtx) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    if (!(t->up_mode & 2) || !t->up_on || (t->up_mode & 4)) { unlock(t); return 0; }
    uint32_t voff = 0;
    const uint32_t vb = d->vertices * 24u;
    uint8_t *dst = up_alloc(t, (vb + 15u) & ~15u, &voff);
    if (!dst) { unlock(t); return 0; }
    const uint32_t has_mtx = mtx != NULL ? 1u : 0u;
    const uint32_t mbytes = has_mtx ? A8(17u * 4u) : 0u;
    const uint32_t ibytes = A8(n_inst * (uint32_t)sizeof(sa2v_gfx_bfly_inst));
    const uint32_t fixed = HDR + A8(sizeof *d) + 16u + mbytes + ibytes;
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    memcpy(r + HDR, d, sizeof *d);
    uint32_t *u = (uint32_t *)(r + HDR + A8(sizeof *d));
    u[0] = voff; u[1] = n_inst; u[2] = has_mtx; u[3] = 0u;
    uint8_t *cur = (uint8_t *)(u + 4);
    if (has_mtx) {
        uint32_t *mm = (uint32_t *)cur;
        mm[0] = mtx->flags; memcpy(mm + 1, mtx->m, 64);
        cur += mbytes;
    }
    memcpy(cur, insts, n_inst * sizeof(sa2v_gfx_bfly_inst));
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit_aux(t, r, R_BFLY_UP, fixed + n, fixed, 0u);
    sa2v_rq_up_n[15] += vb;
    unlock(t);
    return 1;
}
int sa2v_gfx_thread_draw_s_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const sa2v_gfx_inst *mtx) { PRE();
    if (!t || !t->alive || t->mirror || !sa2v_gfx_inst_mtx || !d || !mtx || d->indexed || d->up) return 0;
    if (NOD3D_DROP()) return 1;
    lock(t);
    const uint32_t fixed = HDR + DRAW_S_BYTES + A8(17u * 4u);
    uint8_t *r = rbegin(t, fixed + SA2V_GFX_DELTA_MAX);
    uint32_t *q = (uint32_t *)(r + HDR);
    q[0] = d->prim; q[1] = d->prim_count; q[2] = d->vertices; q[3] = d->start_vertex;
    q[4] = mtx->flags; memcpy(q + 5, mtx->m, 64);
    const uint32_t n = put_state(t, st, r + fixed);
    rcommit(t, r, R_DRAW_S_MTX, fixed + n, fixed);
    unlock(t);
    return 1;
}
void sa2v_gfx_job_finish(sa2v_gfx_job *j, int ok) {
    if (j->state == SA2V_GFX_JOB_BUILD) {
        if (j->up_np) up_dsb();                                       /* the uncached arena writes leave this core before DONE can be seen */
        if (j->up_np | j->up_nc) {
            __atomic_fetch_add(&sa2v_gfx_job_up_n[2], j->up_np, __ATOMIC_RELAXED); __atomic_fetch_add(&sa2v_gfx_job_up_n[3], j->up_bp, __ATOMIC_RELAXED);
            __atomic_fetch_add(&sa2v_gfx_job_up_n[4], j->up_nc, __ATOMIC_RELAXED); __atomic_fetch_add(&sa2v_gfx_job_up_n[5], j->up_bc, __ATOMIC_RELAXED);
        }
        ST(&j->state, (uint32_t)(ok ? SA2V_GFX_JOB_DONE : SA2V_GFX_JOB_FAILED));
    }
}
int sa2v_gfx_thread_splice(sa2v_gfx_thread *t, sa2v_gfx_job *j) { PRE();
    if (!t || !j) return 0;
    if (sa2v_gfx_splice_mut == 1) { sa2v_gfx_splice_n[0]++; return 1; }
    lock(t);
    if (j->up_dst && (j->up_frame != t->presents_sent || j->up_epoch != t->up_epoch) && sa2v_gfx_splice_mut != 4) {   /* C-J5 */
        sa2v_gfx_job_up_n[6]++; unlock(t); return 0;
    }
    if (j->up_dst && LD(&j->state) == SA2V_GFX_JOB_DONE && t->up_pos == j->up_pos0 + j->up_cap && j->up_frame == t->presents_sent) {
        t->up_pos = j->up_pos0 + ((j->up_used + 15u) & ~15u);         /* the arena's unused tail goes back to the producer */
        j->up_cap = (j->up_used + 15u) & ~15u;
    }
    sa2v_gfx_splice_n[0]++;
    ST(&j->pending, 1u);
    uint8_t *r = rbegin(t, HDR + 8u);
    memset(r + HDR, 0, 8); memcpy(r + HDR, &j, sizeof j);
    rcommit(t, r, R_SPLICE, HDR + 8u, 0);
    if (sa2v_gfx_splice_mut != 2) t->need_full = 1;      /* C-J2: the next main record carries the whole (all-dirty) main state */
    kick(t);
    unlock(t);
    return 1;
}

void sa2v_gfx_thread_fence(sa2v_gfx_thread *t) { PRE(); if (!t || !t->alive) return; lock(t); pwait(t, W_FENCE, 0); unlock(t); }
void sa2v_gfx_thread_fence_active(void) {
    sa2v_gfx_thread *t = __atomic_load_n(&s_active_gfx_thread, __ATOMIC_ACQUIRE);
    if (t) sa2v_gfx_thread_fence(t);
}
void sa2v_gfx_thread_flush_deferred_active(void) {
    sa2v_gfx_thread *t = __atomic_load_n(&s_active_gfx_thread, __ATOMIC_ACQUIRE);
    if (!t || !t->alive) {
        extern void sa2v_gxm_flush_deferred_worker(void) __attribute__((weak));
        if (&sa2v_gxm_flush_deferred_worker) sa2v_gxm_flush_deferred_worker();
        return;
    }
    PRE();
    lock(t);
    uint8_t *r = rbegin(t, HDR);
    rcommit(t, r, R_FLUSH_DEFERRED, HDR, 0);
    pwait(t, W_FENCE, 0);
    unlock(t);
}

void sa2v_gfx_thread_shutdown(sa2v_gfx_thread *t) { PRE();
    if (!t || !t->alive) return;
    if (__atomic_load_n(&s_active_gfx_thread, __ATOMIC_ACQUIRE) == t) __atomic_store_n(&s_active_gfx_thread, NULL, __ATOMIC_RELEASE);
    owner_release(t); SET_PMODE(t, 0);                       /* (gxm_plock: called by the owner; the plain lock from here on) */
    lock(t);
    uint8_t *r = rbegin(t, HDR);
    rcommit(t, r, R_QUIT, HDR, 0);
    kick(t);
    while (!__atomic_load_n(&t->quit_done, __ATOMIC_SEQ_CST)) sa2v_plat_sem_wait(&t->psem);   /* the worker posts once after QUIT */
    while (__atomic_load_n(&t->quit_done, __ATOMIC_ACQUIRE) != 2u) sa2v_plat_sleep_us(50);  /* its post has returned */
    t->alive = 0;
    unlock(t);
    sa2v_plat_sem_destroy(&t->wsem); sa2v_plat_sem_destroy(&t->psem);
#ifdef __vita__
    sceKernelFreeMemBlock(t->ring_uid);
#else
    free(t->ring);
#endif
    free(t->mirror); free(t);
}

/* Process exit (poc main.c finish, work/exit-hang/RESULT.md). Every wait is bounded by timeout_us: a worker stuck in a kernel
 * call (12:29: inside libshacccg) or a producer that never releases the lock must not keep the process from exiting.
 * Order: take the producer lock -> the worker drains what is queued -> it runs the inner device_destroy (GXM: end the open
 * scene, sceGxmFinish, sceGxmDisplayQueueFinish, free the deferred memory) -> it stops (R_QUIT). Nothing is freed here and the
 * lock stays held: a producer that is still running spins in lock() until the process ends instead of queueing records that
 * nobody executes. The wrapper backend must not be used afterwards (the process exits next).
 * Returns 0 = worker stopped after device_destroy returned, 1 = lock not free, 2 = queue not drained, 3 = device_destroy or
 * the stop not finished in time, -1 = no worker. */
int sa2v_gfx_thread_exit(sa2v_gfx_thread *t, uint32_t timeout_us) { PRE();
    if (!t || !t->alive) return -1;
    const uint64_t t0 = sa2v_plat_mono_us();
    owner_release(t);                                     /* gxm_plock=1: the exit runs on the owner itself */
    __atomic_fetch_add(&t->want, 1u, __ATOMIC_RELAXED);    /* gxm_plock=1: ask a running owner to hand the lock over */
    while (__atomic_exchange_n(&t->plock, 1u, __ATOMIC_ACQUIRE)) {
        if (sa2v_plat_mono_us() - t0 > timeout_us) return 1;
        sa2v_plat_sleep_us(100);
    }
    SET_PMODE(t, 0);                                      /* (the lock is kept from here on: nobody may produce any more) */
    kick(t);
    while (LD(&t->tail) != t->head_local) {               /* bounded fence (pwait would wait for ever) */
        if (sa2v_plat_mono_us() - t0 > timeout_us) return 2;
        kick(t); sa2v_plat_sleep_us(100);
    }
    t->tail_seen = LD(&t->tail);                         /* empty ring: rbegin below never waits */
    uint8_t *r;
    if (t->inner.device_destroy) { r = rbegin(t, HDR); rcommit(t, r, R_DEV_DESTROY, HDR, 0); }
    r = rbegin(t, HDR); rcommit(t, r, R_QUIT, HDR, 0);
    kick(t);
    while (__atomic_load_n(&t->quit_done, __ATOMIC_ACQUIRE) != 2u) {
        if (sa2v_plat_mono_us() - t0 > timeout_us) return 3;
        sa2v_plat_sleep_us(100);
    }
    t->alive = 0;
    return 0;
}

/* live A/B (run.cfg ab_live=gxm_delta=1/2): the encoding is chosen per record and the worker decodes v1 and v2 records in
 * any mix (sa2v_gfx_delta_apply; verify mode's mirror too), so switching between records is safe; under the producer lock. */
void sa2v_gfx_thread_set_spin(sa2v_gfx_thread *t, uint32_t spin) { if (t) __atomic_store_n(&t->cfg.spin, spin, __ATOMIC_RELAXED); }   /* per-stage spin (main.c gxm_spin_stages) */
void sa2v_gfx_thread_set_delta_v2(sa2v_gfx_thread *t, int on) { if (!t) return; lock(t); t->cfg.delta_v2 = on != 0; unlock(t); }
int sa2v_gfx_thread_set_plock(sa2v_gfx_thread *t, int mode) {
    if (!t) return -1;
    if (OWNER(t) && self_tp() != OWNER(t)) return -1;
    if (mode < 0 || mode > 2) return -1;
    owner_release(t);                                     /* leave mode 1 (or re-enter it) with the lock not kept */
    SET_PMODE(t, mode);                                   /* (only the owner reads it on its fast path; others re-read it per call) */
    return 0;
}
int sa2v_gfx_thread_lock_busy(const sa2v_gfx_thread *t) { return t && __atomic_load_n(&t->plock, __ATOMIC_ACQUIRE) != 0u; }   /* (tests) */
void sa2v_gfx_thread_owner_release(sa2v_gfx_thread *t) {   /* glue park hook + sched block hook (gxm_plock=1) */
    if (!t || !OWNER(t) || self_tp() != OWNER(t) || !t->held || t->incall) return;   /* (inside a call: pwait's own runtime-lock retake) */
    t->held = 0; raw_unlock(t); t->st.plock_block_rel++;
}
const sa2v_gfx_thread_stats *sa2v_gfx_thread_stats_get(const sa2v_gfx_thread *ct) {
    if (!ct) return NULL;
    sa2v_gfx_thread *t = (sa2v_gfx_thread *)ct;       /* refresh the worker-owned counters */
    t->st.worker_sleeps = __atomic_load_n(&t->w_sleeps, __ATOMIC_RELAXED);
    t->st.presents_done = __atomic_load_n(&t->presents_done, __ATOMIC_RELAXED);
    t->st.presents_sent = t->presents_sent;
    t->st.delta_bytes_avg = t->st.deltas ? (uint32_t)(t->delta_sum / t->st.deltas) : 0u;
    t->st.packet_rec_avg = t->st.packets ? (uint32_t)(t->pkt_sum / t->st.packets) : 0u;
    return &t->st;
}

int sa2v_gfx_thread_stats_line(const sa2v_gfx_thread *ct, char *buf, int cap) {
    const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(ct);
    if (!s) return snprintf(buf, (size_t)cap, "GXMTHREAD off");
    const unsigned long long bytes = (unsigned long long)s->bytes_hi << 32 | s->bytes_lo;
    return snprintf(buf, (size_t)cap,
        "GXMTHREAD records %u (%llu KB) kicks %u sleeps %u wraps %u peak %u KB | state full %u delta %u avg %u max %u B | direct %u | "
        "waits space %u/%.1f ms fence %u/%.1f ms present %u/%.1f ms | lent uploads %u, waits %u/%.1f ms | presents %u/%u | verify %u bad %u (word %u) | "
        "packets %u avg %u max %u B incoherent %u bad %u | fills %u | plock mode %d fast %u owner %u foreign %u handoffs %u id_bad %u block_rel %u | dfast %d fast %u verified %u bad %u | ncx %d %u/%u | arb %d %u/%u/%u",
        s->records, bytes >> 10, s->kicks, s->worker_sleeps, s->wraps, s->fill_peak >> 10, s->full_states, s->deltas,
        s->delta_bytes_avg, s->delta_bytes_max, s->direct_calls, s->waits_space, s->wait_us_space / 1000.0, s->waits_fence, s->wait_us_fence / 1000.0,
        s->waits_present, s->wait_us_present / 1000.0, s->lent, s->waits_lent, s->wait_us_lent / 1000.0, s->presents_done, s->presents_sent,
        s->verify_checks, s->verify_mismatch,
        s->verify_first_word, s->packets, s->packet_rec_avg, s->packet_rec_max, s->packet_incoherent, s->packet_bad,
        s->fills, PMODE((const sa2v_gfx_thread *)ct), s->plock_fast, s->plock_owner_acq, s->plock_foreign, s->plock_handoffs, s->plock_id_bad, s->plock_block_rel, sa2v_gfx_dfast, sa2v_gfx_dfast_n[0], sa2v_gfx_dfast_n[1], sa2v_gfx_dfast_n[2], sa2v_ncx_gxt, sa2v_gfx_ncx_n[0], sa2v_gfx_ncx_n[1], sa2v_ar_batch, sa2v_gfx_ar_n[0], sa2v_gfx_ar_n[1], sa2v_gfx_ar_n[2]);
}
