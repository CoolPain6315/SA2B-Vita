
/* ---- the ring native, the wrappers, the keys (hand-written; tools/ticknat/tail.c) ---- */
#include <stdio.h>
#include "sa2v_ne.h"   /* ne_clip_object (the verified native ClipObject), ne_ctx */
extern volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *state);
int sa2v_ring_nat, sa2v_fish_nat;   /* run.cfg ring_nat= / fish_nat= / tick_nat= (main.c); host env SA2V_RING_NAT / SA2V_FISH_NAT */
/* counters (TICKNAT line): ring native, ring native + clipped, ring translated by condition (mode, touched / no record, pull,
 * floor probe due, no ring state), fish native, fish translated (key off is not counted) */
enum { TN_RING, TN_RING_CLIP, TN_RING_MODE, TN_RING_TOUCH, TN_RING_PULL, TN_RING_FLOOR, TN_RING_NOST, TN_FISH, TN_N };
uint32_t sa2v_ticknat_n[TN_N];
#if !defined(__arm__)
static int tn_mut;   /* host mutants the difftest must catch (SA2V_TICKNAT_MUT): 1 ring spin 0x16D, 2 hit slot byte 0 = FE, 3 fish body in PC53, 4 acl hit slot byte FE, 5 coll ECX wrong, 6 4d8790 bit not cleared, 7 6d0ad0 +4C off by 1, 8 754df0 in PC53, 9 4da7a0 in PC53, 10 4d6ad0 no list, 11 6e7170 Data1+28 bit, 12 4da1e0 +6 by 2, 13 4d7670 Data2+14 bit, 14 633a40 Data1+14 bit, 15 6b9d60 no list, 16 62f950 Data1+14 bit */
#define TN_MUT(n) (tn_mut == (n))
int sa2v_ticknat_line(char *b, int n);
int sa2v_ticknatv_line(char *b, int n); int sa2v_ticknatc_line(char *b, int n); int sa2v_ticknata_line(char *b, int n); int sa2v_ticknatw_line(char *b, int n);
static void tn_exit_dump(void) { char b[400]; if (sa2v_ticknat_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); if (sa2v_ticknatv_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); if (sa2v_ticknatc_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); { char a[900]; if (sa2v_ticknata_line(a, sizeof a) > 0) fprintf(stderr, "%s\n", a); if (sa2v_ticknatw_line(a, sizeof a) > 0) fprintf(stderr, "%s\n", a); } }
__attribute__((constructor)) static void ticknat_env(void) {
    const char *e = getenv("SA2V_RING_NAT"); if (e) sa2v_ring_nat = atoi(e);
    e = getenv("SA2V_FISH_NAT"); if (e) sa2v_fish_nat = atoi(e);
    e = getenv("SA2V_TICKNAT_MUT"); if (e) tn_mut = atoi(e);
    { extern int sa2v_acl_nat; e = getenv("SA2V_ACL_NAT"); if (e) sa2v_acl_nat = atoi(e); }
    { extern int sa2v_am_nat, sa2v_ce_nat; e = getenv("SA2V_AM_NAT"); if (e) sa2v_am_nat = atoi(e); e = getenv("SA2V_CE_NAT"); if (e) sa2v_ce_nat = atoi(e); { extern int sa2v_dl_nat; e = getenv("SA2V_DL_NAT"); if (e) sa2v_dl_nat = atoi(e); } { extern int sa2v_wj_nat; e = getenv("SA2V_WJ_NAT"); if (e) sa2v_wj_nat = atoi(e); } }
    atexit(tn_exit_dump);
}
#define TN_HOST_TICK() do { if (((sa2v_ticknat_n[TN_RING] + sa2v_ticknat_n[TN_RING_MODE] + sa2v_ticknat_n[TN_FISH]) & 8191u) == 0) tn_exit_dump(); } while (0)   /* the harness ends with _exit */
#else
#define TN_HOST_TICK() ((void)0)
#define TN_MUT(n) 0
#endif
static inline __attribute__((always_inline)) uint16_t rd16_(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline __attribute__((always_inline)) void wr16_(u8 *p, uint16_t v) { memcpy(p, &v, 2); }
/* fld dword / fstp dword: the bits, a signalling NaN quieted (stf's rule) */
static inline __attribute__((always_inline)) void cpf(u8 *dst, const u8 *src) {
    uint32_t u = rd32(src);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(dst, u);
}
#define GA(a) (g + (uint32_t)(a))

/* 0x47E750 AddToCollisionList (usercall ESI = task) with its first call 0x47E6C0 (the record reset, EAX = task) inlined.
 * Guest: rec = Data1->+2C; none, or the record's owner task [rec+9C] already deleted ([owner+10] == DeleteObject 0x46F720): nothing.
 * Reset: +2 = 0, +4 &= FFC0, +A0 / +A2 = FFFF, +A4 = 0, bit 4 of byte 3 of each of the u16 [+6] items at [+C] (stride 30h)
 * cleared, the 16 hit slots +10..+8F (stride 8): +2 &= FFFC, +0 = +1 = FF, +4 = 0. Then by the record's u16 kind (0..9) the task
 * is appended to that kind's list while its u16 count is below the capacity. */
static const struct { uint32_t cnt, cap, arr; } coll_lists[10] = {
    {0x1946AB8u, 0x10u, 0x1946660u}, {0x1945E0Cu, 0x80u, 0x19466A0u}, {0x1DE8C2Au, 0x80u, 0x1DE4EE0u}, {0x1DE944Cu, 0x80u, 0x1DE6DA0u},
    {0x194665Cu, 0x1FFu, 0x1945E18u}, {0x1946AC0u, 0x80u, 0x19468B8u}, {0x19468B0u, 0x80u, 0x1946AC8u}, {0x1945E10u, 0x80u, 0x1946CC8u},
    {0x1946658u, 0x100u, 0x1945A08u}, {0x1946ABCu, 0x10u, 0x1946618u} };
static inline __attribute__((always_inline)) void coll_register(u8 *g, uint32_t task) {
    const uint32_t rec = rd32(GA(rd32(GA(task + 0x34)) + 0x2C));
    if (!rec) return;
    if (rd32(GA(rd32(GA(rec + 0x9C)) + 0x10)) == 0x46F720u) return;
    {   /* 0x47E6C0 */
        const uint32_t r = rd32(GA(rd32(GA(task + 0x34)) + 0x2C));
        uint16_t n = rd16_(GA(r + 6));
        wr16_(GA(r + 2), 0);
        wr16_(GA(r + 4), (uint16_t)(rd16_(GA(r + 4)) & 0xFFC0u));
        wr16_(GA(r + 0xA0), 0xFFFFu);
        wr16_(GA(r + 0xA2), 0xFFFFu);
        const uint32_t it = rd32(GA(r + 0xC));
        wr32(GA(r + 0xA4), 0);
        for (uint32_t p = it + 3; n; n--, p += 0x30) *GA(p) &= 0xEFu;
        for (uint32_t q = r + 0x10; q != r + 0x90; q += 8) {
            wr16_(GA(q + 2), (uint16_t)(rd16_(GA(q + 2)) & 0xFFFCu));
            *GA(q) = TN_MUT(2) ? 0xFE : 0xFF; *GA(q + 1) = 0xFF;
            wr32(GA(q + 4), 0);
        }
    }
    const unsigned kind = rd16_(GA(rec));
    if (kind > 9) return;
    const uint16_t c = rd16_(GA(coll_lists[kind].cnt));
    if (c >= coll_lists[kind].cap) return;
    wr16_(GA(coll_lists[kind].cnt), (uint16_t)(c + 1));
    wr32(GA(coll_lists[kind].arr + 4u * c), task);
}

/* 0x6C0F80 ring_step, steady state (see the head comment). task = [ESP+4] (cdecl, plain ret). */
static inline void *ring_step(void *state, uint32_t pc, void *memory);
static inline void *fish_step(void *state, uint32_t pc, void *memory);
#if !defined(__arm__)
/* host difftest aid (SA2V_TICKNAT_TRACE=1): after every call, translated or native, a running FNV hash of what the step owns is
 * folded and printed every 64 calls (TNTR lines; compare two runs' lines in order). Ring: the task header 0x50, Data1 0x30, the
 * draw entry 0x48, the collision record 0xA8, the 10 collision-list counts, ring_floor_phase. Fish: header, Data1, the school
 * array ([task+0x40]->+4 fish x 0x28 bytes at [task+0x38]), [task+0x40] 0x10 bytes. */
static int tn_trace = -1; static uint64_t tn_h[2]; static uint32_t tn_c[2];
static uint64_t tn_fnv(uint64_t h, const u8 *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
static int tn_ok(uint32_t a, uint32_t n) { return a >= 0x10000u && a + n > a && a + n <= 0x0C000000u; }
static void tn_fold(int k, const u8 *g, uint32_t task) {
    uint64_t h = tn_h[k] ? tn_h[k] : 1469598103934665603ull;
    if (tn_ok(task, 0x50)) {
        h = tn_fnv(h, g + task, 0x50);
        const uint32_t d1 = rd32(g + task + 0x34); if (tn_ok(d1, 0x30)) h = tn_fnv(h, g + d1, 0x30);
        if (k == 0) {
            const uint32_t e = rd32(g + task + 0x4C); if (tn_ok(e, 0x48)) h = tn_fnv(h, g + e, 0x48);
            const uint32_t r = tn_ok(d1, 0x30) ? rd32(g + d1 + 0x2C) : 0; if (tn_ok(r, 0xA8)) h = tn_fnv(h, g + r, 0xA8);
            for (int i = 0; i < 10; i++) h = tn_fnv(h, g + coll_lists[i].cnt, 2);
            h = tn_fnv(h, g + 0x1AEFD7Cu, 4);
        } else {
            const uint32_t sc = rd32(g + task + 0x40), fa = rd32(g + task + 0x38);
            if (tn_ok(sc, 0x10)) { h = tn_fnv(h, g + sc, 0x10); const uint32_t n = rd32(g + sc + 4); if (n < 4096 && tn_ok(fa, n * 0x28u)) h = tn_fnv(h, g + fa, n * 0x28u); }
        }
    }
    tn_h[k] = h;
    if ((++tn_c[k] & 63u) == 0) fprintf(stderr, "TNTR %s %u %016llx\n", k ? "fish" : "ring", tn_c[k], (unsigned long long)h);
}
static void *tn_traced(int k, void *(*fn)(void *, uint32_t, void *), void *state, uint32_t pc, void *memory) {
    if (tn_trace < 0) tn_trace = getenv("SA2V_TICKNAT_TRACE") ? 1 : 0;
    if (!tn_trace) return fn(state, pc, memory);
    const uint32_t task = rd32((const u8 *)memory + rd32((const u8 *)state + N_ESP) + 4);
    void *r = fn(state, pc, memory);
    tn_fold(k, (const u8 *)memory, task);
    return r;
}
void *sub_6c0f80(void *state, uint32_t pc, void *memory) { return tn_traced(0, ring_step, state, pc, memory); }
void *sub_63f450(void *state, uint32_t pc, void *memory) { return tn_traced(1, fish_step, state, pc, memory); }
#else
void *sub_6c0f80(void *state, uint32_t pc, void *memory) { return ring_step(state, pc, memory); }
void *sub_63f450(void *state, uint32_t pc, void *memory) { return fish_step(state, pc, memory); }
#endif
/* the ring's native-path conditions, all reads (0 = native; else the TN_RING_* reason the translated body runs) */
static inline __attribute__((always_inline)) int ring_cond(const u8 *g, uint32_t task, int *floor_test, int8_t *sm) {
    const uint32_t d1 = rd32(GA(task + 0x34)), st = rd32(GA(task + 0x3C));
    if (*GA(d1) != 1) return TN_RING_MODE;
    const uint32_t rec = rd32(GA(d1 + 0x2C));
    if (!rec || (*GA(rec + 4) & 1u)) return TN_RING_TOUCH;
    {   /* 0x6C27C0 ring_pull: a player with bit 1 of [[0x1DE9600 + 4i] + 0x10] (the ring barrier) pulls; none = returns 0, no stores */
        const uint32_t p0 = rd32(GA(0x1DE9600u)), p1 = rd32(GA(0x1DE9604u));
        if ((p0 && (*GA(p0 + 0x10) & 2u)) || (p1 && (*GA(p1 + 0x10) & 2u))) return TN_RING_PULL;
    }
    if (!st) return TN_RING_NOST;
    /* the floor test after the spin: scl.y (+24h) != [0x906480] (double compare; unordered = not equal), ring state flag bit 0
     * clear, submode (+1, signed) >= 0 and the decrement reaching -1 = the floor re-probe (camera distance, surface probe, maybe a
     * scattered ring): translated. Nothing on the native path before that test writes these fields. */
    *floor_test = !((double)ldf(GA(d1 + 0x24)) == ldd(GA(0x906480u))) && !(*GA(st + 0x10) & 1u);
    *sm = (int8_t)*GA(d1 + 1);
    if (*floor_test && *sm == 0) return TN_RING_FLOOR;
    return 0;
}
/* the ring's native path (ring_cond said 0) */
static inline __attribute__((always_inline)) void ring_native(u8 *s, u8 *g, uint32_t E, uint32_t task, int floor_test, int8_t sm) {
    const uint32_t d1 = rd32(GA(task + 0x34)), st = rd32(GA(task + 0x3C));
    /* ClipObject(task, ocp ? ocp->+C : [0x905BA0]) */
    {
        const uint32_t ocp = rd32(GA(task + 0x30));
        const float range = ldf(GA(ocp ? ocp + 0xC : 0x905BA0u));
        ne_ctx c; memset(&c, 0, sizeof c); c.s = s; c.g = g; c.sp = E - 0x40u;
        const int clipped = ne_clip_object(&c, task, range);
        MARK(0x6C0F80u);
        if (clipped) {   /* mode 1 != 0: the link leaves (RING_LEFT), motion cleared */
            TNC(sa2v_ticknat_n[TN_RING_CLIP]);
            const uint32_t link = rd32(GA(task + 0x38));
            if (link) { wr32(GA(link), rd32(GA(link)) | 1u); wr32(GA(rd32(GA(task + 0x38)) + 4), 0); wr32(GA(task + 0x38), 0); }
            wr32(GA(task + 0x38), 0);
            wr32(s + N_ESP, E + 4);
            return;
        }
    }
    /* the draw-entry mirror */
    if (rd32(GA(task + 0x4C))) {
        cpf(GA(rd32(GA(task + 0x4C)) + 0x8), GA(d1 + 0x14));
        cpf(GA(rd32(GA(task + 0x4C)) + 0xC), GA(d1 + 0x18));
        cpf(GA(rd32(GA(task + 0x4C)) + 0x10), GA(d1 + 0x1C));
        wr32(GA(rd32(GA(task + 0x4C)) + 0x18), rd32(GA(d1 + 0xC)));
        const uint32_t e = rd32(GA(task + 0x4C)) + 0x38;
        wr32(GA(e), rd32(GA(d1 + 0x8)));
        wr32(GA(e + 4), rd32(GA(d1 + 0xC)));
        wr32(GA(e + 8), rd32(GA(d1 + 0x10)));
        /* shadow y: scl.y while byte +3 < 50 and scl.y != [0x906480] (unordered = not equal), else [0x906344]; through a float slot */
        const uint32_t src = (*GA(d1 + 3) < 0x32u && !((double)ldf(GA(d1 + 0x24)) == ldd(GA(0x906480u)))) ? d1 + 0x24 : 0x906344u;
        cpf(GA(rd32(GA(task + 0x4C)) + 0x44), GA(src));
    }
    /* mode 1, not touched, not pulled: collision registration, spin, floor counter */
    coll_register(g, task);
    if (rd32(GA(st + 0xC)) != 0 || *GA(0x174AFF7u) == 0) wr32(GA(d1 + 0xC), rd32(GA(d1 + 0xC)) + (TN_MUT(1) ? 0x16Du : 0x16Cu));
    if (floor_test && sm >= 0) *GA(d1 + 1) = (u8)(sm - 1);   /* sm >= 1 here: the decrement does not reach -1 */
    wr32(s + N_ESP, E + 4);
}
static inline __attribute__((always_inline)) void fish_native(u8 *s, u8 *g) {
    const uint32_t SELF = 0x63F450u;
    if (pc24(s) && !TN_MUT(3)) body_63f450(s, g, SELF, 1); else body_63f450(s, g, SELF, 0);
}

/* ---- hardware verify (ring_nat=2 / fish_nat=2; tick_nat bit 4): each call the native runs on the real input, its write set is
 * recorded, the input restored, the translated body runs on the same input and is kept; mismatches counted (TICKNATV line).
 * Write sets (read off the bodies; dead stack below ESP not compared):
 *   ring  task 0x50, Data1 0x30, draw entry 0x48, collision record 0xA8 + its u16 [+6] items x 0x30, the link 8, the record kind's
 *         list count + the slot it appends to, ring_floor_phase; CPU EBX/EBP/ESI/EDI/ESP
 *   fish  task 0x50, Data1 0x30, [task+0x40] 0x10, the school's fish ([+0x40]->+4 x 0x28 at [task+0x38]), the CRT rand seed
 *         (per-thread block +0x14, sa2v_randnat_ptd), the Ninja matrix pointer [0x1A557FC] and 0x60 bytes from it (0x63F120 push /
 *         pop); CPU as above + the x87 TOP
 * Only the ring's native path is verified (its fallback IS the translated body); a call in a second thread / nested: skipped. */
int sa2v_randnat_ptd(void *s, void *g, uint32_t *ptd) __attribute__((weak));
enum { TV_NR = 14, TV_BUF = 16384 };
typedef struct { uint32_t a, n; } tv_reg;
static u8 tv_pre[TV_BUF], tv_nat[TV_BUF];
static volatile int tv_busy;
uint32_t sa2v_ticknat_v[2][5];   /* [ring, fish][calls, mismatching calls, bad regions, cpu mismatches, skipped] */
static int tv_ok(uint32_t a, uint32_t n) { return a >= 0x10000u && a + n > a && a + n <= 0x0C000000u; }
static void tv_add(tv_reg *r, unsigned *k, uint32_t a, uint32_t n) { if (*k < TV_NR && n && tv_ok(a, n)) { r[*k].a = a; r[*k].n = n; (*k)++; } }
static unsigned tv_get(const u8 *g, const tv_reg *r, unsigned k, u8 *buf) {
    unsigned o = 0;
    for (unsigned i = 0; i < k; i++) { if (o + r[i].n > TV_BUF) return 0; memcpy(buf + o, g + r[i].a, r[i].n); o += r[i].n; }
    return 1;
}
static void tv_put(u8 *g, const tv_reg *r, unsigned k, const u8 *buf) {
    unsigned o = 0;
    for (unsigned i = 0; i < k; i++) { memcpy(g + r[i].a, buf + o, r[i].n); o += r[i].n; }
}
static const unsigned tv_cpu_off[] = { N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
static void tv_cpu(const u8 *s, uint32_t *o) { for (unsigned i = 0; i < 5; i++) o[i] = rd32(s + tv_cpu_off[i]); uint16_t sw; memcpy(&sw, s + N_SW, 2); o[5] = (sw >> 11) & 7u; }
static void tv_cpu_set(u8 *s, const uint32_t *o) { for (unsigned i = 0; i < 5; i++) wr32(s + tv_cpu_off[i], o[i]); }
/* run: native(s, g) then translated; k regions; returns after the translated body (its result kept) */
static void tv_run(int w, u8 *s, u8 *g, uint32_t pc, const tv_reg *r, unsigned k, void (*nat)(u8 *, u8 *, void *), void *ctx, gfn *trn) {
    uint32_t c0[6], cn[6], ct[6]; uint8_t sw0[2], st0[8 * 16];
    if (!tv_get(g, r, k, tv_pre)) { sa2v_ticknat_v[w][4]++; trn(s, pc, g); return; }
    tv_cpu(s, c0); memcpy(sw0, s + N_SW, 2); memcpy(st0, s + N_ST0, sizeof st0 < (size_t)(8 * N_STS) ? sizeof st0 : (size_t)(8 * N_STS));
    const uint32_t ra[3] = { rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX) };
    nat(s, g, ctx);
    tv_cpu(s, cn); tv_get(g, r, k, tv_nat);
    tv_put(g, r, k, tv_pre); tv_cpu_set(s, c0); memcpy(s + N_SW, sw0, 2); memcpy(s + N_ST0, st0, sizeof st0 < (size_t)(8 * N_STS) ? sizeof st0 : (size_t)(8 * N_STS));
    wr32(s + N_EAX, ra[0]); wr32(s + N_ECX, ra[1]); wr32(s + N_EDX, ra[2]);
    trn(s, pc, g);
    tv_cpu(s, ct);
    sa2v_ticknat_v[w][0]++;
    unsigned bad = 0, o = 0;
    for (unsigned i = 0; i < k; i++) { if (memcmp(g + r[i].a, tv_nat + o, r[i].n)) bad++; o += r[i].n; }
    const int cb = memcmp(cn, ct, sizeof cn) != 0;
    if (bad || cb) { sa2v_ticknat_v[w][1]++; sa2v_ticknat_v[w][2] += bad; sa2v_ticknat_v[w][3] += (unsigned)cb; }
}
typedef struct { uint32_t E, task; int ft; int8_t sm; } tv_ring_ctx;
static void tv_ring_nat(u8 *s, u8 *g, void *ctx) { const tv_ring_ctx *c = (const tv_ring_ctx *)ctx; ring_native(s, g, c->E, c->task, c->ft, c->sm); }
static void tv_fish_nat(u8 *s, u8 *g, void *ctx) { (void)ctx; fish_native(s, g); }
static void ring_verify(u8 *s, u8 *g, uint32_t pc, uint32_t E, uint32_t task, int ft, int8_t sm) {
    tv_reg r[TV_NR]; unsigned k = 0;
    const uint32_t d1 = rd32(GA(task + 0x34)), rec = rd32(GA(d1 + 0x2C)), ent = rd32(GA(task + 0x4C)), link = rd32(GA(task + 0x38));
    tv_add(r, &k, task, 0x50); tv_add(r, &k, d1, 0x30); if (ent) tv_add(r, &k, ent, 0x48); tv_add(r, &k, rec, 0xA8);
    { const uint32_t n = rd16_(GA(rec + 6)), it = rd32(GA(rec + 0xC)); if (n) tv_add(r, &k, it, n * 0x30u < 8192u ? n * 0x30u : 8192u); }
    if (link) tv_add(r, &k, link, 8);
    { const unsigned kind = rd16_(GA(rec)); if (kind <= 9) { const uint16_t c = rd16_(GA(coll_lists[kind].cnt)); tv_add(r, &k, coll_lists[kind].cnt, 2); if (c < coll_lists[kind].cap) tv_add(r, &k, coll_lists[kind].arr + 4u * c, 4); } }
    tv_add(r, &k, 0x1AEFD7Cu, 4);
    tv_ring_ctx c = { E, task, ft, sm };
    tv_run(0, s, g, pc, r, k, tv_ring_nat, &c, tsx_6c0f80);
}
static void fish_verify(u8 *s, u8 *g, uint32_t pc, uint32_t task) {
    tv_reg r[TV_NR]; unsigned k = 0; uint32_t ptd = 0;
    if (!sa2v_randnat_ptd || !sa2v_randnat_ptd(s, g, &ptd)) { sa2v_ticknat_v[1][4]++; tsx_63f450(s, pc, g); return; }
    const uint32_t d1 = rd32(GA(task + 0x34)), sc = rd32(GA(task + 0x40)), fa = rd32(GA(task + 0x38)), mp = rd32(GA(0x1A557FCu));
    tv_add(r, &k, task, 0x50); tv_add(r, &k, d1, 0x30); tv_add(r, &k, sc, 0x10);
    { const uint32_t n = tv_ok(sc, 8) ? rd32(GA(sc + 4)) : 0; if (n && n < 256) tv_add(r, &k, fa, n * 0x28u); }
    tv_add(r, &k, ptd + 0x14, 4); tv_add(r, &k, 0x1A557FCu, 4); tv_add(r, &k, mp, 0x60);
    tv_run(1, s, g, pc, r, k, tv_fish_nat, NULL, tsx_63f450);
}

static inline void *ring_step(void *state, uint32_t pc, void *memory) {
    const int key = sa2v_ring_nat;
    if (__builtin_expect(!key, 1)) return tsx_6c0f80(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sa2v_preempt_flag != 0, 0)) sa2v_preempt(state);   /* the poll the translated entry makes */
    MARK(0x6C0F80u); TN_HOST_TICK();
    const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4));
    int ft = 0; int8_t sm = 0;
    const int why = ring_cond(g, task, &ft, &sm);   /* the conditions, before any store */
    if (why) { TNC(sa2v_ticknat_n[why]); return tsx_6c0f80(state, pc, memory); }
    TNC(sa2v_ticknat_n[TN_RING]);
    if (__builtin_expect(key & 2, 0)) {
        if (tv_busy) { sa2v_ticknat_v[0][4]++; return tsx_6c0f80(state, pc, memory); }
        tv_busy = 1; ring_verify(s, g, pc, E, task, ft, sm); tv_busy = 0; return memory;
    }
    ring_native(s, g, E, task, ft, sm);
    return memory;
}

/* 0x63F450 the fish school step: the x86c body (PC24 exact R(), PC53 plain doubles) */
static inline void *fish_step(void *state, uint32_t pc, void *memory) {
    const int key = sa2v_fish_nat;
    if (__builtin_expect(!key, 1)) return tsx_63f450(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sa2v_preempt_flag != 0, 0)) sa2v_preempt(state);
    MARK(0x63F450u);
    TNC(sa2v_ticknat_n[TN_FISH]); TN_HOST_TICK();
    { uint16_t cw; memcpy(&cw, s + N_CW, 2);
      if (__builtin_expect((cw & 0xC00u) != 0, 0)) return tsx_63f450(state, pc, memory); }   /* rounding control other than nearest: translated */
    if (__builtin_expect(key & 2, 0)) {
        if (tv_busy) { sa2v_ticknat_v[1][4]++; return tsx_63f450(state, pc, memory); }
        tv_busy = 1; fish_verify(s, g, pc, rd32(GA(rd32(s + N_ESP) + 4))); tv_busy = 0; return memory;
    }
    fish_native(s, g);
    return memory;
}

int sa2v_ticknatv_line(char *b, int n) {
    const uint32_t (*v)[5] = sa2v_ticknat_v;
    if (!v[0][0] && !v[1][0] && !v[0][4] && !v[1][4]) return 0;
    return snprintf(b, (size_t)n, "TICKNATV ring verified %u mismatch %u (regions %u cpu %u) skipped %u | fish verified %u mismatch %u (regions %u cpu %u) skipped %u",
                    v[0][0], v[0][1], v[0][2], v[0][3], v[0][4], v[1][0], v[1][1], v[1][2], v[1][3], v[1][4]);
}
int sa2v_ticknat_line(char *b, int n) {
    const uint32_t *c = sa2v_ticknat_n;
    return snprintf(b, (size_t)n, "TICKNAT ring_nat=%d fish_nat=%d | ring native %u (clipped %u) translated: mode %u touched %u pull %u floor %u nostate %u | fish native %u (ftol inline %u called %u)%s",
                    sa2v_ring_nat, sa2v_fish_nat, c[TN_RING], c[TN_RING_CLIP], c[TN_RING_MODE], c[TN_RING_TOUCH], c[TN_RING_PULL], c[TN_RING_FLOOR], c[TN_RING_NOST], c[TN_FISH], sa2v_ticknat_ftol[0], sa2v_ticknat_ftol[1],
"");
}

/* ---- 0x47E750 AddToCollisionList (usercall ESI = task, plain ret): every caller (m109 Vita profile: ~100 calls/tick from non-ring
 * objects, 0.17 ms/tick translated). run.cfg acl_nat= (host SA2V_ACL_NAT; not coll_nat, which is sa2v_collnat.c): 0 translated (tsx_47e750), 1 native, 2 verify (native,
 * undo, translated kept, compared: record 0xA8 + its items, the kind's count + slot, EAX / ECX / EDX / EDI / ESP: CVERIFY in TICKNATV).
 * Registers as the guest leaves them (read off 0x47E750 / 0x47E6C0): no record: EAX 0; owner deleted: EAX 0, ECX = [rec+9C];
 * after the reset 0x47E6C0: ECX = rec+90h, EDX = FFFCh; kind > 9 or list full: EAX 0 (ECX = the kind's cap for kinds 1-3, 5-7 and
 * 4 (1FFh), 8 (100h); rec+90h for 0 / 9); appended: EAX 1, EDX = the old count (kind 9: ECX = the old count, EDX FFFCh). EDI kept. */
int sa2v_acl_nat;
gfn tsx_47e750;
uint32_t sa2v_ticknat_c[6];   /* native calls, verify calls, verify mismatches (memory), (registers), skipped, appended */
static inline __attribute__((always_inline)) void coll_nat_body(u8 *s, u8 *g) {
    const uint32_t task = rd32(s + N_ESI), E = rd32(s + N_ESP);
    uint32_t eax, ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX);
    const uint32_t rec = rd32(GA(rd32(GA(task + 0x34)) + 0x2C));
    if (!rec) { eax = 0; goto out; }
    ecx = rd32(GA(rec + 0x9C));
    if (rd32(GA(ecx + 0x10)) == 0x46F720u) { eax = 0; goto out; }
    {   /* 0x47E6C0 (EAX = task) */
        const uint32_t r = rd32(GA(rd32(GA(task + 0x34)) + 0x2C));
        uint16_t n = rd16_(GA(r + 6));
        wr16_(GA(r + 2), 0);
        wr16_(GA(r + 4), (uint16_t)(rd16_(GA(r + 4)) & 0xFFC0u));
        wr16_(GA(r + 0xA0), 0xFFFFu);
        wr16_(GA(r + 0xA2), 0xFFFFu);
        const uint32_t it = rd32(GA(r + 0xC));
        wr32(GA(r + 0xA4), 0);
        for (uint32_t p = it + 3; n; n--, p += 0x30) *GA(p) &= 0xEFu;
        for (uint32_t q = r + 0x10; q != r + 0x90; q += 8) {
            wr16_(GA(q + 2), (uint16_t)(rd16_(GA(q + 2)) & 0xFFFCu));
            *GA(q) = TN_MUT(4) ? 0xFE : 0xFF; *GA(q + 1) = 0xFF;
            wr32(GA(q + 4), 0);
        }
        ecx = r + 0x90; edx = 0xFFFCu;
    }
    {
        const unsigned kind = rd16_(GA(rec));
        if (kind > 9) { eax = 0; goto out; }
        const uint32_t cap = coll_lists[kind].cap;
        if (kind != 0 && kind != 9) ecx = TN_MUT(5) ? cap + 1 : cap;
        const uint16_t c = rd16_(GA(coll_lists[kind].cnt));
        if (c >= cap) { eax = 0; goto out; }
        wr16_(GA(coll_lists[kind].cnt), (uint16_t)(c + 1));
        wr32(GA(coll_lists[kind].arr + 4u * c), task);
        eax = 1;
        if (kind == 9) ecx = c; else edx = c;
        TNC(sa2v_ticknat_c[5]);
    }
out:
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
}
static void coll_verify(u8 *s, u8 *g, uint32_t pc) {
    const uint32_t task = rd32(s + N_ESI);
    const uint32_t rec = rd32(GA(rd32(GA(task + 0x34)) + 0x2C));
    tv_reg r[TV_NR]; unsigned k = 0;
    if (rec && tv_ok(rec, 0xA8)) {
        tv_add(r, &k, rec, 0xA8);
        const uint32_t n = rd16_(GA(rec + 6)), it = rd32(GA(rec + 0xC)); if (n) tv_add(r, &k, it, n * 0x30u < 8192u ? n * 0x30u : 8192u);
        const unsigned kind = rd16_(GA(rec));
        if (kind <= 9) { const uint16_t c = rd16_(GA(coll_lists[kind].cnt)); tv_add(r, &k, coll_lists[kind].cnt, 2); if (c < coll_lists[kind].cap) tv_add(r, &k, coll_lists[kind].arr + 4u * c, 4); }
    }
    if (!tv_get(g, r, k, tv_pre)) { sa2v_ticknat_c[4]++; tsx_47e750(s, pc, g); return; }
    static const unsigned ro[5] = { N_EAX, N_ECX, N_EDX, N_EDI, N_ESP };
    uint32_t r0[5], rn[5], rt[5];
    for (int i = 0; i < 5; i++) r0[i] = rd32(s + ro[i]);
    coll_nat_body(s, g);
    for (int i = 0; i < 5; i++) rn[i] = rd32(s + ro[i]);
    tv_get(g, r, k, tv_nat); tv_put(g, r, k, tv_pre);
    for (int i = 0; i < 5; i++) wr32(s + ro[i], r0[i]);
    tsx_47e750(s, pc, g);
    for (int i = 0; i < 5; i++) rt[i] = rd32(s + ro[i]);
    sa2v_ticknat_c[1]++;
    unsigned o = 0, bad = 0;
    for (unsigned i = 0; i < k; i++) { if (memcmp(g + r[i].a, tv_nat + o, r[i].n)) bad++; o += r[i].n; }
    if (bad) sa2v_ticknat_c[2]++;
    if (memcmp(rn, rt, sizeof rn)) sa2v_ticknat_c[3]++;
}
#if !defined(__arm__)
static uint64_t tn_ch; static uint32_t tn_cc;   /* host TNTR coll: the write set + EAX..EDX after every call (SA2V_TICKNAT_TRACE=1) */
#endif
void *sub_47e750(void *state, uint32_t pc, void *memory) {
    const int key = sa2v_acl_nat;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
#if !defined(__arm__)
    const uint32_t task_ = rd32(s + N_ESI);
#endif
    if (__builtin_expect(!key, 1)) tsx_47e750(state, pc, memory);
    else {
        if (__builtin_expect(sa2v_preempt_flag != 0, 0)) sa2v_preempt(state);
        MARK(0x47E750u);
        if (key & 2) { if (tv_busy) { sa2v_ticknat_c[4]++; tsx_47e750(state, pc, memory); } else { tv_busy = 1; coll_verify(s, g, pc); tv_busy = 0; } }
        else { TNC(sa2v_ticknat_c[0]); coll_nat_body(s, g); }
#if !defined(__arm__)
        if (((sa2v_ticknat_c[0] + sa2v_ticknat_c[1]) & 16383u) == 0) tn_exit_dump();   /* the harness ends with _exit */
#endif
    }
#if !defined(__arm__)
    if (tn_trace < 0) tn_trace = getenv("SA2V_TICKNAT_TRACE") ? 1 : 0;
    if (tn_trace) {
        uint64_t h = tn_ch ? tn_ch : 1469598103934665603ull;
        const uint32_t d1 = tn_ok(task_, 0x38) ? rd32(g + task_ + 0x34) : 0, rec = tn_ok(d1, 0x30) ? rd32(g + d1 + 0x2C) : 0;
        if (tn_ok(rec, 0xA8)) { h = tn_fnv(h, g + rec, 0xA8); const uint32_t n = rd16_(g + rec + 6), it = rd32(g + rec + 0xC); if (n < 256 && tn_ok(it, n * 0x30u)) h = tn_fnv(h, g + it, n * 0x30u); }
        for (int i = 0; i < 10; i++) { h = tn_fnv(h, g + coll_lists[i].cnt, 2); const uint16_t c = rd16_(g + coll_lists[i].cnt); if (c && c <= coll_lists[i].cap) h = tn_fnv(h, g + coll_lists[i].arr + 4u * (c - 1u), 4); }
        h = tn_fnv(h, s + N_EAX, 4); h = tn_fnv(h, s + N_ECX, 4); h = tn_fnv(h, s + N_EDX, 4); h = tn_fnv(h, s + N_EDI, 4);
        tn_ch = h;
        if ((++tn_cc & 255u) == 0) fprintf(stderr, "TNTR coll %u %016llx\n", tn_cc, (unsigned long long)h);
    }
#endif
    return memory;
}
int sa2v_ticknatc_line(char *b, int n) {
    const uint32_t *c = sa2v_ticknat_c;
    if (!c[0] && !c[1] && !c[4]) return 0;
    return snprintf(b, (size_t)n, "TICKNATC acl_nat=%d native %u (appended %u) | verify %u mismatch memory %u regs %u skipped %u", sa2v_acl_nat, c[0], c[5], c[1], c[2], c[3], c[4]);
}
