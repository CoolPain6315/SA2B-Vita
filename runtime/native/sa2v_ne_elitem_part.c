/* sa2v_ne_elitem_part.c (#included by sa2v_ne_obj.c, not compiled on its own): the enemy-light items, ne_obj bits 8 and 9
 * (branch ce60-skelwalk, docs/SKELWALK_20261205.md section 6). Default off: the play cfgs carry ne_obj=0xEF.
 *
 * Why: Prison Lane runs ~77 of these per tick. Vita DTIME root 1 (evidence/ov-20261112/ov1203-m-pl-disp): display 0x510EC0
 * 0.334 ms/frame inclusive at 84 calls (~4 us per call, almost all guest-call overhead: the body appends one 16-byte entry to the
 * list that 0x510A00 / elight_run draws). Host NEPROF PL: main 0x510FF0 13.6 us/tick for 77 calls, display 24.4 us/frame.
 *
 * Guest 0x510FF0 (MainSub, cdecl task; disassembly of the unpacked exe):
 *   if ([task+8] == 0 && ClipObject(task, ocp ? ocp->+0xC : [0x905BA0])) return;
 *   if (byte [0x174AFF7]) return;
 *   K = [0x8AF004]; f = Data1->+0x20;
 *   if (!(K < f)) { [task+0x10] = DeleteObject 0x46F720; return; }          (fld K / fcom / test ah,1: unordered also takes the fade path)
 *   t = (float)(f - Data1->+0x24); Data1->+0x20 = t; ++(u16)Data1->+6;       (fsub, fstp to a float temporary, fst)
 *   if (t < K) Data1->+0x20 = K;                                              (fcomp / test ah,5 / jp: only "less" falls through to fstp K)
 * x87 precision: (float)(a - b) of two floats is the same whether the FPU rounds to 24, 53 or 64 bits first (double rounding of a
 * float sum through a wider format is innocuous); rounding control must be nearest. The native runs only when both inputs are
 * finite and zero or >= 2^-102 in magnitude, so a nonzero difference is a normal float (no denormal flush on the Vita), and K is
 * finite; anything else runs the translated sub.
 *
 * Guest 0x510EC0 (DisplaySub, cdecl task): a = (int64)trunc(Data1->+0x20 * double [0x905028]) (fmul at the FPU's precision, fistp
 * with the CW forced to truncate); then 0x510E20(&Data1->+0x14, a << 24) with EAX = (int8)Data1->+1. 0x510E20: if the list task
 * [0x1A5AD8C] exists and the count [0x1A5AD90] < 0x200, entry [0x19F3E98 + 16 n] = { (a << 24) | type byte, x, y, z }, count n + 1,
 * return 1, and 0x510EC0 returns. The native takes only that path; when the list task is missing or the list is full (0x510E20
 * would create the task, or the item draws itself) the translated 0x510EC0 runs. Precision: double [0x905028] must be an integer
 * below 2^29, so f * D is exact in a double; PC24 rounds it to float (the x87 keeps a wide exponent; a result that overflows a float
 * is >= 2^63 and gives the integer indefinite either way), PC53 / PC64 keep it exact. |v| >= 2^63 or NaN: indefinite 0x8000000000000000,
 * whose low dword is 0. Rounding control must be nearest.
 *
 * Verify: bit 8 through the registry's ne_verify (write set task+0x10, Data1+6..+0x23). Bit 9 (its write is at a list index):
 * host env SA2V_ELITEM_CHK=1 (or the keyfile below) runs the translated sub after computing the native entry and compares entry + count (ELITEM line).
 * Mutants (SA2V_NE_MUTANTS builds, SA2V_NE_MUT=n): 20 no clamp to K at the fade end, 21 no counter increment, 22 alpha + 1, 23 y / z swapped. */

#ifndef __arm__
#include <stdio.h>
#include <stdlib.h>
#endif
#define EI_LIST_TASK 0x01A5AD8Cu
#define EI_LIST_N    0x01A5AD90u
#define EI_LIST      0x019F3E98u
uint32_t sa2v_ne_eitem[6];   /* main native, main fallback, disp native, disp fallback, chk ok, chk bad */
#ifndef __arm__
/* host A/B (docs/HOST_AB_PITFALLS_20261205.md pitfall 1: env values leak into the hash): SA2V_ELITEM_KEYFILE=FILE holding
 * "ne_obj 0x3ef chk 0" sets ne_obj (and the check) from a file, so A and B runs keep byte-identical environments. Read lazily by
 * the registry's first lookup (after ne_host has applied SA2V_NE_OBJ). */
static int ei_chk;
static void ei_keyfile(void) {
    const char *e = getenv("SA2V_ELITEM_CHK"); if (e) ei_chk = atoi(e);
    const char *p = getenv("SA2V_ELITEM_KEYFILE"); if (!p) return;
    FILE *f = fopen(p, "r"); if (!f) return;
    unsigned v = 0; int ck = 0;
    const int n = fscanf(f, "ne_obj %x chk %d", &v, &ck);
    fclose(f);
    if (n >= 1) { extern int sa2v_ne_set_obj(unsigned); sa2v_ne_set_obj(v); }
    if (n >= 2) ei_chk = ck;
    fprintf(stderr, "ELITEM keyfile %s: ne_obj 0x%x chk %d\n", p, v, ei_chk);
}
#endif

static int ei_float_ok(float f) {   /* finite, and zero or biased exponent >= 25 */
    uint32_t b; memcpy(&b, &f, 4);
    const uint32_t ex = (b >> 23) & 0xFFu;
    return ex != 0xFFu && ((b & 0x7FFFFFFFu) == 0 || ex >= 25u);
}

static void nat_510ff0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    if (ne_rd32(g + task + 8) == 0 && ne_clip_object(c, task, clip_range(g, task))) return;
    if (g[0x0174AFF7u]) return;
    const uint32_t d1 = ne_rd32(g + task + 0x34);
    const uint16_t cw = ne_rd16((const uint8_t *)c->s + NE_CW);
    const float K = ne_rdf(g + 0x008AF004u), f = ne_rdf(g + d1 + 0x20), s = ne_rdf(g + d1 + 0x24);
    if (__builtin_expect((cw & 0xC00u) != 0 || !ei_float_ok(K) || !ei_float_ok(f) || !ei_float_ok(s), 0)) {
        sa2v_ne_eitem[1]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x510FF0u, 1, &task);
        return;
    }
    sa2v_ne_eitem[0]++;
    if (!(K < f)) { ne_wr32(g + task + 0x10, DELETE_OBJ); return; }
    const float t = f - s;
    ne_wrf(g + d1 + 0x20, t);
    ne_wr16(g + d1 + 6, (uint16_t)(ne_rd16(g + d1 + 6) + (MUT(21) ? 0u : 1u)));
    if (t < K && !MUT(20)) ne_wrf(g + d1 + 0x20, K);
}

static uint32_t ei_alpha(double v, unsigned pc) {
    if (pc == 0) v = (double)(float)v;
    if (!(v > -9223372036854775808.0 && v < 9223372036854775808.0)) return 0;   /* indefinite (also NaN): low dword 0 */
    return (uint32_t)(uint64_t)(int64_t)v;
}
static void nat_510ec0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34), n = ne_rd32(g + EI_LIST_N);
    const uint16_t cw = ne_rd16((const uint8_t *)c->s + NE_CW);
    const unsigned pc = (cw >> 8) & 3u;
    const double D = ne_rdd(g + 0x00905028u);
    if (__builtin_expect(ne_rd32(g + EI_LIST_TASK) == 0 || n >= 0x200u || (cw & 0xC00u) != 0 || pc == 1
                         || !(D < 536870912.0 && D > -536870912.0) || D != (double)(int32_t)D, 0)) {
        sa2v_ne_eitem[3]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x510EC0u, 1, &task);
        return;
    }
    sa2v_ne_eitem[2]++;
    const float f = ne_rdf(g + d1 + 0x20);
    const uint32_t a = (ei_alpha((double)f * D, pc) + (MUT(22) ? 1u : 0u)) << 24;
    const uint32_t w0 = a | g[d1 + 1];
    const uint32_t x = ne_rd32(g + d1 + 0x14), y = ne_rd32(g + d1 + (MUT(23) ? 0x1C : 0x18)), z = ne_rd32(g + d1 + (MUT(23) ? 0x18 : 0x1C));
#ifndef __arm__
    if (ei_chk && !c->dry) {
        ne_call_cdecl(c, 0x510EC0u, 1, &task);
        const uint32_t *p = (const uint32_t *)(g + EI_LIST + n * 16u);
        const int ok = ne_rd32(g + EI_LIST_N) == n + 1 && p[0] == w0 && p[1] == x && p[2] == y && p[3] == z;
        sa2v_ne_eitem[ok ? 4 : 5]++;
        if (!ok) { static int shown; if (shown++ < 8) fprintf(stderr, "ELITEM bad n %u translated %08x %08x %08x %08x count %u | native %08x %08x %08x %08x f %08x pc %u\n",
                                                             n, p[0], p[1], p[2], p[3], ne_rd32(g + EI_LIST_N), w0, x, y, z, ne_rd32(g + d1 + 0x20), pc); }
        if (((sa2v_ne_eitem[4] + sa2v_ne_eitem[5]) & 0x3FFFu) == 0)
            fprintf(stderr, "ELITEM main native %u fallback %u | disp native %u fallback %u | chk ok %u bad %u\n",
                    sa2v_ne_eitem[0], sa2v_ne_eitem[1], sa2v_ne_eitem[2], sa2v_ne_eitem[3], sa2v_ne_eitem[4], sa2v_ne_eitem[5]);
        return;
    }
#endif
    uint32_t *p = (uint32_t *)(g + EI_LIST + n * 16u);
    p[0] = w0; p[1] = x; p[2] = y; p[3] = z;
    ne_wr32(g + EI_LIST_N, n + 1);
}
