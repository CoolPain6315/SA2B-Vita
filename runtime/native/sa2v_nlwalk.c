/* sa2v_nlwalk.c: native LandManager walk 0x47C2E0 (branch native-land, 2026-11-23; docs/NATIVE_LAND.md section 10).
 *
 * run.cfg nl_walk= (host env SA2V_NL_WALK), live-switchable at a frame boundary (ab_live key `nl_walk`):
 *   0 stock (the translated 0x47C2E0);
 *   1 the same walk in C: every guest call of 0x47C2E0 (0x487060, 0x427470 / 0x427680 / 0x4275B0 / 0x4274E0, 0x420510, 0x495EB0,
 *     0x496160, 0x42B5A0, 0x496310, 0x42E6C0) with the same arguments / registers in the same order, the same guest writes
 *     ([0x25F02D8] |= 2400h / &= ~2400h, [rctx+20h], [0x25EFFCC], the matrix stack push / pop copies and [0x1A557FC]); floats are
 *     copied bit for bit (an x87 fld/fstp pair quiets a signalling NaN: done here too);
 *   2 = 1 + in the delayed (translucent-only) pass, entries whose GC model has NO translucent mesh set are not walked at all
 *     (translate / rotate / lights / 0x42B5A0 / 0x496310 / fog calls skipped: they draw nothing), EXCEPT the last entry of each
 *     side-effect class (flags & 0x408000) in the pass, which runs, so every word such an entry writes ends with the value the
 *     stock pass leaves (last writer). Entries with translucent sets always run. Proof: host resolved-state draw hash of every draw
 *     + an end-of-pass hash of the render-state guest memory and the front-end state (tools/nland, NLM line), stock vs 2.
 * Validity: per pass, from the guest's own list ([0x1A5A2E4], count [0x1945A00]); the per-model translucent count [model+12h] is
 * read live (a load per entry), so no cache and no invalidation. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_nltime.h"
extern int sa2v_land_mt __attribute__((weak));
extern int sa2v_lmt_lm_pass1(void *s, uint8_t *g, uint32_t list, int32_t n, uint16_t *stock_i, int32_t stock_cap) __attribute__((weak));
extern int sa2v_lmt_lm_p2_begin(void *s, uint8_t *g, uint32_t list, int32_t n) __attribute__((weak));
extern int sa2v_lmt_lm_p2_entry(uint8_t *g, uint32_t col, int32_t i, int32_t n) __attribute__((weak));
extern void sa2v_lmt_lm_p2_end(void) __attribute__((weak));

int sa2v_nl_walk;
/* land bake (sa2v_landbake.c): pass hook (phase 0 = after the walk's prologue with the visible list, 1 = before its epilogue) and entry hook (1 = the entry was
 * drawn from the bake: the stock entry is not walked; 0 = walk it). NULL = off. */
extern void (*sa2v_nlw_pass_hook)(void *s, uint8_t *g, int phase, uint32_t list, int32_t n);   /* defined in sa2v_landbake.c */
extern int sa2v_land_hide_test __attribute__((weak)); extern int sa2v_lht_core0(uint8_t *g, uint32_t centre, uint32_t flags, int kind) __attribute__((weak)); extern void sa2v_lht_end(void) __attribute__((weak));
extern int (*sa2v_nlw_entry_hook)(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n);
extern void (*sa2v_nlw_mid_hook)(uint8_t *g, uint32_t col, int where);   /* census: 0 entry begins (after the transform), 1 after the first two light calls, 2 after 0x42B5A0, 3 after 0x496310 */
#define MID(w) do { if (__builtin_expect(sa2v_nlw_mid_hook != NULL, 0)) sa2v_nlw_mid_hook(g, col, (w)); } while (0)
uint32_t sa2v_nlw_n[6];   /* 0 walks native, 1 entries walked, 2 entries skipped (mode 2), 3 last-of-class kept, 4 chunk-path entries, 5 walks refused (stack) */

static inline uint32_t q32(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
static inline void push_mtx(uint8_t *g) {   /* mov esi,[1A557FC]; lea eax,[esi+30h]; cmp eax,[2670588]; ja skip; rep movsd 12; mov [1A557FC],eax */
    const uint32_t t = GM32(g, 0x01A557FCu), n = t + 0x30u;
    if (n > GM32(g, 0x02670588u)) return;
    memmove(g + n, g + t, 0x30); gc_wr32(g + 0x01A557FCu, n);
}
static inline void pop_push_mtx(uint8_t *g) {   /* 0x47C65B..0x47C68C: pop (if above the floor), then push a copy */
    uint32_t b = GM32(g, 0x01A557FCu);
    if (b - 0x30u >= GM32(g, 0x0267053Cu)) { b -= 0x30u; gc_wr32(g + 0x01A557FCu, b); }
    const uint32_t n = b + 0x30u;
    if (n > GM32(g, 0x02670588u)) return;
    memmove(g + n, g + b, 0x30); gc_wr32(g + 0x01A557FCu, n);
}
static void fog_call(void *s, uint8_t *g, uint32_t a0) {   /* 0x420510(a0, [0x19341C4], [0x19341C8], [0x19341C0]) */
    const uint32_t a[4] = { a0, q32(GM32(g, 0x019341C4u)), q32(GM32(g, 0x019341C8u)), GM32(g, 0x019341C0u) };
    gc_call(s, 0x00420510u, NULL, 4, a);
}
/* one entry, exactly as 0x47C35D..0x47C4DD / 0x47C50C..0x47C68C */
static void walk_entry(void *s, uint8_t *g, uint32_t col, int nolights) {
    const uint32_t obj = GM32(g, col + 0x10u), mtx = GM32(g, 0x01A557FCu), fl = GM32(g, col + 0x1Cu);
    uint8_t *st = (uint8_t *)s;
    gc_wr32(st + GC_EBP, obj);                                    /* the loop's callee-saved registers, as 0x47C35D.. leaves them */
    { NLT_T0();
      const uint32_t xyz[3] = { q32(GM32(g, obj + 8u)), q32(GM32(g, obj + 0x0Cu)), q32(GM32(g, obj + 0x10u)) };
      gc_regs r = { GC_SET_EAX | GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, mtx, 0, 0, mtx, obj + 8u, col };
      gc_call(s, 0x00427470u, &r, 3, xyz);                       /* translate: eax = matrix */
      const uint32_t rz = GM32(g, obj + 0x1Cu), ry = GM32(g, obj + 0x18u), rx = GM32(g, obj + 0x14u);
      if (rz) gc_call(s, 0x00427680u, &r, 1, &rz);
      if (ry) gc_call(s, 0x004275B0u, &r, 1, &ry);
      if (rx) gc_call(s, 0x004274E0u, &r, 1, &rx);
      NLT_T1(NLT_XFORM); }
    gc_wr32(st + GC_EBP, obj + 0x14u);
    MID(0);
    if (fl & 0x400000u) { g[0x025EFFCCu] = 0; if (!GM32(g, 0x01A55808u)) { NLT_T0(); fog_call(s, g, 0); NLT_T1(NLT_FOG); } }
    if (GM32(g, 0x01A5A2D8u)) {
        if (!(fl & 0x8000u) && !nolights) {
            NLT_T0();
            const uint32_t a1[2] = { col, q32(GM32(g, col + 0x0Cu)) };
            gc_regs rl = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, mtx, obj + 8u, col };
            gc_call(s, 0x00495EB0u, &rl, 2, a1);                    /* push float [edi+0Ch]; push edi */
            const uint32_t a2[2] = { obj + 8u, obj + 0x14u };
            gc_call(s, 0x00496160u, &rl, 2, a2);                    /* push ebp(obj+14h); push esi(obj+8) */
            NLT_T1(NLT_LIGHT);
        }
        MID(1);
        const uint32_t model = GM32(g, obj + 4u);
        { NLT_T0(); gc_regs r = { GC_SET_EBX | GC_SET_ECX | GC_SET_ESI | GC_SET_EDI, 0, obj, 0, model, obj + 8u, col }; gc_call(s, 0x0042B5A0u, &r, 0, NULL); NLT_T1(NLT_CHAIN); }
        MID(2);
        if (!(fl & 0x8000u) && !nolights) { NLT_T0(); gc_regs r = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, model, obj + 8u, col }; gc_call(s, 0x00496310u, &r, 0, NULL); NLT_T1(NLT_LIGHT); }
        MID(3);
    } else {
        sa2v_nlw_n[4]++;
        gc_regs r = { GC_SET_EAX | GC_SET_ESI | GC_SET_EDI, GM32(g, obj + 4u), 0, 0, 0, obj + 8u, col }; gc_call(s, 0x0042E6C0u, &r, 0, NULL);
    }
    if (fl & 0x400000u) { g[0x025EFFCCu] = 1; if (!GM32(g, 0x01A55808u)) { NLT_T0(); fog_call(s, g, GM32(g, 0x0193411Cu)); NLT_T1(NLT_FOG); } }
    pop_push_mtx(g);
}
/* the whole 0x47C2E0; returns EAX as the guest leaves it (lea eax,[ebx-30h]) */
uint32_t sa2v_nlw_47c2e0(void *s, uint8_t *g) {
    sa2v_nlw_n[0]++;
    const uint32_t ebp0 = gc_rd32((uint8_t *)s + GC_EBP);
    gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) | 0x2400u);
    push_mtx(g);
    gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, GM32(g, GM32(g, 0x019459DCu) + 0x1Cu));
    gc_call_eax(s, 0x00487060u, 2u);
    const uint32_t list = GM32(g, 0x01A5A2E4u);
    const int32_t n = (int16_t)gc_rd16(g + 0x01945A00u);
    /* Wave 27: Core 2 LANDMT offload for PC/DC LandManager (0x47C2E0 / 0x47C270) */
    const unsigned pass_now = g[0x025EFEE0u] & 3u;
    if (pass_now == 1u && &sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_lmt_lm_pass1 && sa2v_nlw_pass_hook && sa2v_nlw_entry_hook &&
        !(&sa2v_land_hide_test && sa2v_land_hide_test == 9) && GM32(g, 0x01A5A2D8u) && n > 0 && n <= 1024) {
        uint16_t stock_i[1024];
        const int n_stock = sa2v_lmt_lm_pass1(s, g, list, n, stock_i, 1024);
        if (n_stock >= 0) {
            for (int k = 0; k < n_stock; k++) {
                const int32_t i = (int32_t)stock_i[k];
                const uint32_t col = GM32(g, list + 4u * (uint32_t)i);
                if (sa2v_nlw_entry_hook(s, g, col, i, n)) continue;
                sa2v_nlw_n[1]++;
                walk_entry(s, g, col, 0);
                sa2v_nlw_entry_hook(s, g, 0, i, n);
            }
            sa2v_nlw_pass_hook(s, g, 1, list, n);
            gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) & 0xFFFFDBFFu);
            const uint32_t b = GM32(g, 0x01A557FCu);
            if (b - 0x30u >= GM32(g, 0x0267053Cu)) gc_wr32(g + 0x01A557FCu, b - 0x30u);
            gc_wr32((uint8_t *)s + GC_EBP, ebp0);
            return b - 0x30u;
        }
    }
    if (pass_now == 2u && &sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_lmt_lm_p2_begin && sa2v_nlw_pass_hook && sa2v_nlw_entry_hook &&
        !(&sa2v_land_hide_test && sa2v_land_hide_test == 9) && GM32(g, 0x01A5A2D8u) && n > 1 && n <= 1024 &&
        sa2v_lmt_lm_p2_begin(s, g, list, n)) {
        for (int32_t i = 0; i < n; i++) {
            const uint32_t col = GM32(g, list + 4u * (uint32_t)i);
            if (sa2v_lmt_lm_p2_entry(g, col, i, n)) continue;
            if (sa2v_nlw_entry_hook(s, g, col, i, n)) continue;
            sa2v_nlw_n[1]++;
            walk_entry(s, g, col, 0);
            sa2v_nlw_entry_hook(s, g, 0, i, n);
        }
        sa2v_lmt_lm_p2_end();
        sa2v_nlw_pass_hook(s, g, 1, list, n);
        gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) & 0xFFFFDBFFu);
        const uint32_t b = GM32(g, 0x01A557FCu);
        if (b - 0x30u >= GM32(g, 0x0267053Cu)) gc_wr32(g + 0x01A557FCu, b - 0x30u);
        gc_wr32((uint8_t *)s + GC_EBP, ebp0);
        return b - 0x30u;
    }
    /* mode 2: the delayed translucent-only pass; the last entry of each side-effect class always runs */
    const int skip_on = sa2v_nl_walk >= 2 && g[0x025EFEE0u] == 2u && GM32(g, 0x01A5A2D8u) && n > 1;
    int32_t last[4] = { -1, -1, -1, -1 };
    if (skip_on) for (int32_t i = 0; i < n; i++) { const uint32_t f = GM32(g, GM32(g, list + 4u * (uint32_t)i) + 0x1Cu); last[((f >> 15) & 1u) | ((f >> 21) & 2u)] = i; }
    if (__builtin_expect(sa2v_nlw_pass_hook != NULL, 0)) sa2v_nlw_pass_hook(s, g, 0, list, n);
    for (int32_t i = 0; i < n; i++) {
        const uint32_t col = GM32(g, list + 4u * (uint32_t)i);
        int nolights = 0;
        if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test == 9, 0)) sa2v_lht_core0(g, col, GM32(g, col + 0x1Cu), 0);   /* host census log only (sa2v_landmt.c) */
        if (__builtin_expect(sa2v_nlw_entry_hook != NULL, 0) && sa2v_nlw_entry_hook(s, g, col, i, n)) continue;
        if (skip_on) {
            const uint32_t f = GM32(g, col + 0x1Cu), model = GM32(g, GM32(g, col + 0x10u) + 4u);
            const int lastk = i == last[((f >> 15) & 1u) | ((f >> 21) & 2u)];
            if (lastk) sa2v_nlw_n[3]++;
            else if (model && !gc_rd16(g + model + 0x12u)) {
                if (sa2v_nl_walk == 2) { sa2v_nlw_n[2]++; continue; }   /* 2: the whole entry (NOT exact) */
                nolights = 1; sa2v_nlw_n[2]++;                         /* 3: only its lights 0x495EB0 / 0x496160 / 0x496310 */
            }
        }
        sa2v_nlw_n[1]++;
        walk_entry(s, g, col, nolights);
        if (__builtin_expect(sa2v_nlw_entry_hook != NULL, 0)) sa2v_nlw_entry_hook(s, g, 0, i, n);   /* (col 0: the stock entry i has ended) */
    }
    if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test == 9, 0)) sa2v_lht_end();
    if (__builtin_expect(sa2v_nlw_pass_hook != NULL, 0)) sa2v_nlw_pass_hook(s, g, 1, list, n);
    gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) & 0xFFFFDBFFu);
    const uint32_t b = GM32(g, 0x01A557FCu);
    if (b - 0x30u >= GM32(g, 0x0267053Cu)) gc_wr32(g + 0x01A557FCu, b - 0x30u);
    gc_wr32((uint8_t *)s + GC_EBP, ebp0);
    return b - 0x30u;
}
int sa2v_nlw_line(char *b, int n) {
    return snprintf(b, (size_t)n, "NLW nl_walk %d: walks native %u, entries walked %u, skipped %u (last-of-class kept %u), chunk-path entries %u",
                    sa2v_nl_walk, sa2v_nlw_n[0], sa2v_nlw_n[1], sa2v_nlw_n[2], sa2v_nlw_n[3], sa2v_nlw_n[4]);
}
