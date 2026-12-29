/* sa2v_chaodw.c: native Chao display tree walker 0x53FCF0 (chao-dwalk, run.cfg chao_dw=, default 0; 1 = native, 2 = verify).
 *
 * 0x53FCF0(task, node) walks the Chao's 40-node tree: per node  push matrix; 0x56EF80 (pose); a decision tree on the node ordinal [0x1A259D8] and the Chao
 * block D2 = [[task+0x34]+0x5C] (fields +0x80 age class, +0xD5..+0xDB look flags); one of: nothing, an attached object (0x56E210), or the mesh draw
 * (0x56D470 material, 0x534E10 colour tables, 0x56E1E0 model); ordinal++; recurse to the child [node+0x2C]; pop matrix; next sibling [node+0x30].
 * (VERIFIED by disassembly 2026-11-06, docs/CHAO_DWALK.md.)
 * chao_dw=1 does that walk in C for the common nodes. Every node outside the proven set is handed to the original at that node (the original loops over
 * the REST of that sibling chain; its recursion stays translated): node[+0x98] != 0 (extra object), ordinals 0x10 / 1 / 0x23 when their look flag is set,
 * model draws of ordinals 0x12 / 0x13 / 0x15 / 0x16. Callees keep their own calls, arguments and return addresses (0x53FD41 for the pose, so chao_dcache
 * still sees a display call); guest globals and the matrix stack are written exactly as the original does.
 * chao_dw=2 (verify): for each top-level call the native runs "dry" (callees replaced by loggers cdc_X, no draws) and so does the translated copy cdt_53fcf0
 * (its callees renamed cdc_X): the logged calls (callee, the arguments it consumes) and the guest windows (matrix stack, the walker's globals) must be equal,
 * as well as ESP and the callee-saved registers; then the original runs for real. Mismatches are counted (CHAODW line, NATLOG for the first ones). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_guestcall.h"
#include "../d3d9/sa2v_d3d9.h"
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
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define NATLOG(...) do { char nl_[300]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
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
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif
typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
static inline uint32_t rd32(const u8 *p) { return gc_rd32(p); }
static inline void wr32(u8 *p, uint32_t v) { gc_wr32(p, v); }
static inline uint32_t rd16(const u8 *p) { return gc_rd16(p); }
static inline void wr16(u8 *p, uint32_t v) { gc_wr16(p, (uint16_t)v); }

int sa2v_chao_dw;
#if !defined(__arm__)
static int cd_mut;   /* host mutants (env SA2V_CD_MUT): 1 wrong state constant, 2 pop compare off by one, 3 material args swapped, 4 child ordinal not incremented */
#define CD_MUT(k) (cd_mut == (k))
#else
#define CD_MUT(k) 0
#endif
gfn tsx_53fcf0, cdt_53fcf0;
#define CD_M1() ((sa2v_chao_dw >= 5 && sa2v_chao_dw <= 8) || sa2v_chao_dw == 13 || sa2v_chao_dw == 14)   /* mode 14: CD_M1 + 56e550/56e240/41f4e0 WITHOUT CD_M2 (avoids black Chao) */
#define CD_M2() (sa2v_chao_dw == 7 || sa2v_chao_dw == 8 || sa2v_chao_dw == 13)     /* pass two and the material helpers */
gfn sub_56ef80, sub_56d470, sub_534e10, sub_56e1e0, sub_56e210, sub_427470, sub_427680, sub_4274e0;
extern volatile uint32_t sa2v_cur_fn;

enum { A_ORD = 0x1A259D8, A_MAT = 0x1A557FC, A_MLO = 0x267053C, A_MHI = 0x2670588, A_PTR = 0x2670544, A_MODE = 0x1AED2CC, A_MD = 0x1A27594, A_TBL = 0x1DBE560 };

/* ---- the callee loggers (dry runs and the translated copy) ---- */
enum { E_POSE, E_T470, E_T680, E_T5B0, E_T4E0, E_S40, E_0B0, E_F50, E_440, E_710, E_340, E_730, E_B30, E_E10, E_D470, E_D540, E_E1E0, E_E210, E_DEF0,
       E_D660, E_E240, E_E550, E_E4D0, E_E470, E_4480, E_5A57C0, E_5A5530, E_5A5050, E_5A52A0, E_5A4E20, E_5A5B10, E_FDE0, E_FE30, E_7040, E_7090, E_F640, E_D6D0, E_F4E0, E_C0A0, E_0480, E_D9F0, E_FF0, E_COM, E_FC00, E_FCA0, E_5A5DE0, E_FA60, E_D1F0, E_E3D0X, E_41E0, E_AE60, E_N };
static const struct { uint32_t va; uint16_t mask; } evi[E_N] = {   /* mask bits: 0 eax 1 ecx 2 esi 3 edi 4 ebx 5..8 stack words 1-4, 9 content hash */
    {0x56EF80, 1}, {0x427470, 1 | 0xE0}, {0x427680, 0x10 | 0x20}, {0x4275B0, 0x10 | 0x20}, {0x4274E0, 0x10 | 0x20}, {0x426E40, 1 | 2 | 0x200}, {0x56E0B0, 0}, {0x56DF50, 0x20},
    {0x420440, 2}, {0x429710, 0}, {0x42D340, 4}, {0x42E730, 0x20}, {0x42EB30, 0x60}, {0x534E10, 1 | 2}, {0x56D470, 8 | 0x1E0}, {0x56D540, 0x20}, {0x56E1E0, 0x20}, {0x56E210, 4}, {0x77DEF0, 0x20},
    {0x56D660, 2 | 0x20}, {0x56E240, 2 | 0x20}, {0x56E550, 1 | 2}, {0x56E4D0, 0}, {0x56E470, 0}, {0x424480, 0x10 | 0x20 | 0x200}, {0x5A57C0, 0xE0}, {0x5A5530, 1 | 0x60}, {0x5A5050, 1 | 0x60}, {0x5A52A0, 1 | 0x60},
    {0x5A4E20, 1 | 0x60}, {0x5A5B10, 1 | 0x60}, {0x41FDE0, 2 | 0x20}, {0x41FE30, 0x20}, {0x427040, 2}, {0x427090, 0}, {0x42F640, 4}, {0x56D6D0, 1}, {0x41F4E0, 1 | 0x20}, {0x42C0A0, 0}, {0x420480, 4 | 8 | 0x20}, {0x56D9F0, 0x60}, {0x426FF0, 0},
    {0x866DE0, 2 | 4 | 0x800}, {0x41FC00, 1}, {0x41FCA0, 0x60}, {0x5A5DE0, 1 | 0x60}, {0x41FA60, 8 | 0x20}, {0x56D1F0, 1}, {0x56E3D0, 1 | 0x10 | 0x20}, {0x4241E0, 1 | 0x800}, {0x41AE60, 0x20} };
typedef struct { uint8_t id; uint32_t v[11]; uint32_t x[20]; } cd_ev;
#define CD_EVN 1024
static cd_ev evs[2][CD_EVN]; static unsigned evn[2], ev_over; static int ev_cur;   /* ev_cur: 0 = native dry, 1 = translated copy */
static uint32_t fnv48(const u8 *p) { uint32_t h = 2166136261u; for (int i = 0; i < 48; i++) { h ^= p[i]; h *= 16777619u; } return h; }
static void cd_log(int id, u8 *s, u8 *g) {
    if (evn[ev_cur] >= CD_EVN) { ev_over++; return; }
    cd_ev *e = &evs[ev_cur][evn[ev_cur]++]; const uint32_t esp = rd32(s + N_ESP);
    e->id = (uint8_t)id; e->v[0] = rd32(s + N_EAX); e->v[1] = rd32(s + N_ECX); e->v[2] = rd32(s + N_ESI); e->v[3] = rd32(s + N_EDI); e->v[4] = rd32(s + N_EBX);
    for (int i = 0; i < 4; i++) e->v[5 + i] = rd32(g + esp + 4u + 4u * (uint32_t)i);
    e->v[9] = (id == E_S40 && e->v[1] >= 0x10000u) ? fnv48(g + e->v[1]) : (id == E_4480 && rd32(s + N_EDX) >= 0x10000u) ? fnv48(g + rd32(s + N_EDX)) ^ fnv48(g + rd32(s + N_EDX) + 16) : 0;
    e->v[10] = rd32(s + N_EDX);
    if (id == E_COM) { memset(e->x, 0, sizeof e->x); for (int i = 0; i < 4; i++) { uint32_t w = rd32(g + esp + 4u + 4u * (uint32_t)i); if (w >= esp && w < esp + 0x200u) { uint32_t h = 2166136261u; for (int k = 0; k < 16; k++) { h ^= g[w + (uint32_t)k]; h *= 16777619u; } w = 0xB0000000u ^ h; } e->x[i] = w; } }
    if (id == E_41E0) { memset(e->x, 0, sizeof e->x); for (int i = 0; i < 6; i++) { uint32_t w = rd32(g + esp + 4u + 4u * (uint32_t)i); if (w >= esp && w < esp + 0x200u) { uint32_t h = 2166136261u; for (int k = 0; k < 16; k++) { h ^= g[w + (uint32_t)k]; h *= 16777619u; } w = 0xB0000000u ^ h; } e->x[i] = w; } }
    if (id == E_FC00) e->v[0] &= 0xFFu;   /* the callee takes AL only */
}
#define CD_FAKE(va, id) void *cdc_##va(void *s, uint32_t pc, void *g) { (void)pc; cd_log(id, (u8 *)s, (u8 *)g); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
CD_FAKE(56ef80, E_POSE) CD_FAKE(427470, E_T470) CD_FAKE(427680, E_T680) CD_FAKE(4275b0, E_T5B0) CD_FAKE(4274e0, E_T4E0) CD_FAKE(426e40, E_S40) CD_FAKE(56e0b0, E_0B0)
CD_FAKE(56df50, E_F50) CD_FAKE(420440, E_440) CD_FAKE(429710, E_710) CD_FAKE(42d340, E_340) CD_FAKE(42e730, E_730) CD_FAKE(42eb30, E_B30) CD_FAKE(534e10, E_E10)
CD_FAKE(56d470, E_D470) CD_FAKE(56d540, E_D540) CD_FAKE(56e1e0, E_E1E0) CD_FAKE(56e210, E_E210)
gfn sub_77def0;
void *cdc_77def0(void *s, uint32_t pc, void *g) { cd_log(E_DEF0, (u8 *)s, (u8 *)g); return sub_77def0(s, pc, g); }   /* the resource-name lookup returns a pointer the translated body uses: the real one runs (no side effect) */
CD_FAKE(56d660, E_D660) CD_FAKE(56e240, E_E240) CD_FAKE(56e550, E_E550) CD_FAKE(56e4d0, E_E4D0) CD_FAKE(56e470, E_E470) void *cdc_424480(void *s, uint32_t pc, void *g) { (void)pc; cd_log(E_4480, (u8 *)s, (u8 *)g); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 8u); return g; }   /* ret 4: the callee pops its argument */
CD_FAKE(5a57c0, E_5A57C0) CD_FAKE(5a5530, E_5A5530) CD_FAKE(5a5050, E_5A5050) CD_FAKE(5a52a0, E_5A52A0) CD_FAKE(5a4e20, E_5A4E20) CD_FAKE(5a5b10, E_5A5B10)
CD_FAKE(41fde0, E_FDE0) CD_FAKE(41fe30, E_FE30) CD_FAKE(427040, E_7040) CD_FAKE(427090, E_7090) CD_FAKE(56d6d0, E_D6D0) CD_FAKE(41f4e0, E_F4E0) CD_FAKE(42c0a0, E_C0A0)
CD_FAKE(420480, E_0480) CD_FAKE(56d9f0, E_D9F0) CD_FAKE(426ff0, E_FF0)
void *cdc_4241e0(void *s, uint32_t pc, void *g) { (void)pc; cd_log(E_41E0, (u8 *)s, (u8 *)g);
#if !defined(__arm__)
    if (getenv("SA2V_CD_DUMP")) { static unsigned n_; if (n_++ < 4000) { const uint32_t esp = rd32((u8 *)s + N_ESP); fprintf(stderr, "DUMP4241E0 eax=%u:", rd32((u8 *)s + N_EAX)); for (int i = 0; i < 6; i++) fprintf(stderr, " %08x", rd32((u8 *)g + esp + 4u + 4u * (uint32_t)i)); fprintf(stderr, " | ptr words:"); for (int i = 0; i < 6; i++) { uint32_t w = rd32((u8 *)g + esp + 4u + 4u * (uint32_t)i); if (w >= esp && w < esp + 0x200u) { fprintf(stderr, " [%d]@+%x=", i, w - esp); for (int k = 0; k < 4; k++) fprintf(stderr, "%08x,", rd32((u8 *)g + w + 4u * (uint32_t)k)); } } fprintf(stderr, " ecx=%08x\n", rd32((u8 *)s + N_ECX)); } }
#endif
    wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 28u); return g; }   /* ret 0x18: the callee pops its six argument words */
CD_FAKE(41fc00, E_FC00) CD_FAKE(41fca0, E_FCA0) CD_FAKE(5a5de0, E_5A5DE0) CD_FAKE(41fa60, E_FA60) CD_FAKE(56e3d0, E_E3D0X)
gfn sub_56d1f0;
void *cdc_56d1f0(void *s, uint32_t pc, void *g) { cd_log(E_D1F0, (u8 *)s, (u8 *)g); return sub_56d1f0(s, pc, g); }   /* the chunk-list scan is pure: the real one runs */
void *__remill_missing_cdblk(void *s, uint32_t pc, void *g) {   /* a tail jump out of a verify copy: log the target as the callee and return from it */
    cd_log(pc == 0x41F4E0u ? E_F4E0 : E_FF0, (u8 *)s, (u8 *)g); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
static unsigned cd_cullctr;
void *cdc_42f640(void *s, uint32_t pc, void *g) { (void)pc; cd_log(E_F640, (u8 *)s, (u8 *)g); wr32((u8 *)s + N_EAX, (cd_cullctr++ % 5u) == 4u); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }   /* the cull answer: every fifth call culls (same on both sides: the sequence is identical) */
void *__remill_function_cdic(void *s, uint32_t pc, void *g) { cd_log(E_COM, (u8 *)s, (u8 *)g); if (evn[ev_cur] > 0 && evn[ev_cur] <= CD_EVN) { cd_ev *e = &evs[ev_cur][evn[ev_cur] - 1]; e->v[2] = pc; if (pc != 0x866E80u) e->x[3] = 0; } wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + (pc == 0x866E80u ? 20u : 16u)); return g; }   /* a COM wrapper method through the vtable: stdcall (3 arguments, 4 for 0x866E80); the target goes into the esi slot */

int sa2v_chaowalk_pose_disp(void *, void *, uint32_t) __attribute__((weak));   /* sa2v_chaowalk.c (host: only the chaowalk harness links it) */
static struct { uint64_t pose_nat, pose_decl, pose_vok, pose_vbad; } ps;
static struct { uint64_t calls, nodes, native_nodes, fb_nodes, fb_reason[8], draws, v_runs, v_bad_ev, v_bad_win, v_bad_reg, v_skip; } st;
enum { FB_X98, FB_O10, FB_O1, FB_O23, FB_DRAWSP, FB_N };

/* ---- one guest call from the native: frame at fp ([fp] = return address), arguments above, registers set as the real caller had them ---- */
static int cd_dry;
typedef struct { uint32_t eax, ecx, esi, edi; int a_n; uint32_t a[6]; int use_ebx; uint32_t ebx; } cd_args;
static void cd_call(u8 *s, u8 *g, uint32_t fp, uint32_t ret, int id, gfn *real, const cd_args *x) {
    wr32(g + fp, ret); for (int i = 0; i < x->a_n; i++) wr32(g + fp + 4u + 4u * (uint32_t)i, x->a[i]);
    wr32(s + N_ESP, fp); wr32(s + N_EAX, x->eax); wr32(s + N_ECX, x->ecx); wr32(s + N_ESI, x->esi); wr32(s + N_EDI, x->edi); if (x->use_ebx) wr32(s + N_EBX, x->ebx);
    if (cd_dry) { cd_log(id, s, g); return; }
    sa2v_cur_fn = evi[id].va; real(s, evi[id].va, g);
}

gfn sub_77def0, sub_42d340, sub_42eb30;
static void cd_call77(u8 *s, u8 *g, uint32_t fp, uint32_t ret, const cd_args *x) {   /* the resource-name lookup 0x77DEF0 is pure: it runs for real in dry runs too */
    wr32(g + fp, ret); wr32(g + fp + 4u, x->a[0]); wr32(s + N_ESP, fp);
    if (cd_dry) cd_log(E_DEF0, s, g);
    sa2v_cur_fn = 0x77DEF0u; sub_77def0(s, 0x77DEF0u, g);
}
static inline int ord_in(uint32_t o, const uint8_t *l, int n) { for (int i = 0; i < n; i++) if (l[i] == o) return 1; return 0; }
static const uint8_t SKIP1[] = { 0x12, 0x15, 0x13, 0x16, 0x17, 0x19, 0x18, 0x1a, 0x1e, 0x1f, 0x1b, 0x1d };   /* skipped when D2[+0xD5] != 0 */
static const uint8_t SKIP2[] = { 0x25, 0x27, 0x06, 0x0d, 0x08 };                                                /* skipped when D2[+0xD6] != 0 and age < 0x14 */

enum { ACT_SKIP, ACT_ATTACH, ACT_DRAW1B, ACT_DRAW, ACT_FALLBACK, ACT_D12, ACT_D15, ACT_D13, ACT_D16, ACT_O1, ACT_O23 };
static int cd_classify(const u8 *g, uint32_t node, uint32_t ord, uint32_t D2, int *why) {
    const uint32_t model = rd32(g + node + 4u);
    if (rd32(g + node + 0x98u)) { *why = FB_X98; return ACT_FALLBACK; }
    if (ord == 0x10 && g[D2 + 0xD5u]) { *why = FB_O10; return ACT_FALLBACK; }
    if (ord == 1 && g[D2 + 0xD6u] && g[D2 + 0x80u] < 0x14u) return ACT_O1;
    if (ord == 0x23 && g[D2 + 0xD7u]) return ACT_O23;
    const uint32_t age = g[D2 + 0x80u];
    if (g[D2 + 0xD5u] && ord_in(ord, SKIP1, (int)sizeof SKIP1)) return ACT_SKIP;
    if (g[D2 + 0xD6u] && age < 0x14u && ord_in(ord, SKIP2, (int)sizeof SKIP2)) return ACT_SKIP;
    if (rd32(g + node + 0x94u) && age < 0x14u) return ACT_ATTACH;
    if (!model) return ACT_SKIP;
    if (ord == 0x13) return ACT_D13;
    if (ord == 0x16) return ACT_D16;
    if (ord == 0x12) return ACT_D12;
    if (ord == 0x15) return ACT_D15;
    return ord == 0x1B ? ACT_DRAW1B : ACT_DRAW;
}

/* the original (or its dry copy) from this node on: its own sibling loop and translated recursion */
static void cd_fallback(u8 *s, u8 *g, uint32_t fp, uint32_t task, uint32_t node) {
    wr32(g + fp, 0x54042Bu); wr32(g + fp + 4u, task); wr32(g + fp + 8u, node); wr32(s + N_ESP, fp);
    if (cd_dry) cdt_53fcf0(s, 0x53FCF0u, g); else tsx_53fcf0(s, 0x53FCF0u, g);
}

static uint32_t cd_walk_gen;
static uint32_t cd_534e10_gen, cd_0b0_gen;
static int cd_cull_depth, cd_cull_pend;
static uint32_t cd_f2d8;
static float cd_frust[8]; /* a560, a564, a568, a56c, a570, a574, k0, k4 */
static int cd_fr_ok;
extern int sa2v_r24x __attribute__((weak));
static inline void cd_n_534e10(u8 *g, uint32_t task, uint32_t arg) {
    if (__builtin_expect(cd_cull_depth > 0 && cd_534e10_gen == cd_walk_gen, 1)) return;
    const uint32_t d1 = rd32(g + task + 0x34u), d2 = rd32(g + d1 + 0x5Cu);
    const uint32_t t = (uint32_t)g[d2 + 0x80u] - 2u;
    if (t > 0x10u) { if (cd_cull_depth > 0) cd_534e10_gen = cd_walk_gen; return; }
    static const uint8_t sw[17] = { 0, 6, 6, 6, 1, 6, 6, 2, 6, 6, 3, 6, 6, 4, 6, 6, 5 };
    const uint32_t c = sw[t];
    if (c >= 6u) { if (cd_cull_depth > 0) cd_534e10_gen = cd_walk_gen; return; }
    const uint32_t tl = rd32(g + rd32(g + rd32(g + A_PTR) + 0x20u));
    const uint32_t base = arg * 3u;
    for (uint32_t k = 0; k < 3u; k++) {
        const uint32_t ti = rd32(g + 0x1365D30u + c * 12u + k * 4u);
        const uint32_t tex = rd32(g + tl + ti * 12u + 8u);
        wr32(g + tex + 8u, base + k);
    }
    if (cd_cull_depth > 0) cd_534e10_gen = cd_walk_gen;
}
static void cd_56d470_body(u8 *s, u8 *g, uint32_t fp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t model, uint32_t edi);
static void cd_56d660_body(u8 *s, u8 *g, uint32_t fp, uint32_t ecx, uint32_t a0);
static void cd_56e0b0_body(u8 *s, u8 *g, uint32_t fp);
static void cd_56d7c0_body(u8 *s, u8 *g, uint32_t fp, uint32_t loc, uint32_t lp, uint32_t vt);
static int cd_56ddd0_body(u8 *s, u8 *g, uint32_t fp, uint32_t sc, uint32_t model);
static void cd_56e1e0_body(u8 *s, u8 *g, uint32_t fp, uint32_t model);
extern gfn sub_420440;
static inline void cd_flush_cull(u8 *s, u8 *g, uint32_t fp, uint32_t ret) {
    if (cd_cull_pend) {
        cd_cull_pend = 0;
        cd_args z = { 0, 0, 0, 0, 0, { 0 } };
        cd_call(s, g, fp, ret, E_440, sub_420440, &z);
    }
}
static void cd_chain(u8 *s, u8 *g, uint32_t fp, uint32_t task, uint32_t node) {
    for (;;) {
        const uint32_t D = rd32(g + task + 0x34u), D2 = rd32(g + D + 0x5Cu), ord = rd16(g + A_ORD), model = rd32(g + node + 4u);
        int why = 0; const int act = cd_classify(g, node, ord, D2, &why);
        st.nodes++;
        if (act == ACT_FALLBACK) { cd_flush_cull(s, g, fp, 0x54042Bu); cd_534e10_gen = 0u; cd_0b0_gen = 0u; st.fb_nodes++; st.fb_reason[why]++; cd_fallback(s, g, fp, task, node); return; }
        st.native_nodes++;
        const uint32_t mat = rd32(g + A_MAT);                                   /* push the matrix */
        if (mat + 0x30u <= rd32(g + A_MHI)) { memcpy(g + mat + 0x30u, g + mat, 48); wr32(g + A_MAT, mat + 0x30u); }
        cd_args x = { node, 0, 0, 0, 0, { 0 } };
        if (!cd_dry && sa2v_chao_dw >= 3 && &sa2v_chaowalk_pose_disp) {                                        /* the pose in C (chaowalk's arithmetic on the guest matrix top) */
            if (sa2v_chao_dw == 4) {                                                /* verify: native first, state restored, the original pose runs for real */
                const uint32_t mt = rd32(g + A_MAT); u8 m0[48]; uint32_t c0[3];
                memcpy(m0, g + mt, 48); c0[0] = rd32(g + 0x1A276A8u); c0[1] = rd32(g + 0x1A276C4u); c0[2] = rd32(g + 0x1A276B4u);
                if (sa2v_chaowalk_pose_disp(s, g, node)) {
                    u8 m1[48]; uint32_t c1[3];
                    memcpy(m1, g + mt, 48); c1[0] = rd32(g + 0x1A276A8u); c1[1] = rd32(g + 0x1A276C4u); c1[2] = rd32(g + 0x1A276B4u);
                    memcpy(g + mt, m0, 48); wr32(g + 0x1A276A8u, c0[0]); wr32(g + 0x1A276C4u, c0[1]); wr32(g + 0x1A276B4u, c0[2]);
                    cd_call(s, g, fp, 0x53FD41u, E_POSE, sub_56ef80, &x);
                    if (memcmp(m1, g + mt, 48) || c1[0] != rd32(g + 0x1A276A8u) || c1[1] != rd32(g + 0x1A276C4u) || c1[2] != rd32(g + 0x1A276B4u)) {
                        ps.pose_vbad++; if (ps.pose_vbad <= 8) NATLOG("CHAODW POSE MISMATCH node %08x", node);
                    } else ps.pose_vok++;
                } else { ps.pose_decl++; cd_call(s, g, fp, 0x53FD41u, E_POSE, sub_56ef80, &x); }
            } else if (sa2v_chaowalk_pose_disp(s, g, node)) ps.pose_nat++;
            else { ps.pose_decl++; cd_call(s, g, fp, 0x53FD41u, E_POSE, sub_56ef80, &x); }
        } else
        cd_call(s, g, fp, 0x53FD41u, E_POSE, sub_56ef80, &x);                     /* the pose */
        const uint32_t P = rd32(g + A_PTR);
        uint32_t bx = ord;
        if (act == ACT_ATTACH) {
            cd_flush_cull(s, g, fp, 0x5402FAu);
            cd_0b0_gen = 0u;
            wr32(g + P + 0x20u, 0x1366AE4u);
            cd_args a = { 0, 0, rd32(g + node + 0x94u), 0, 0, { 0 } };
            cd_call(s, g, fp, 0x5402FAu, E_E210, sub_56e210, &a);
            bx = rd16(g + A_ORD);
        } else if (act == ACT_O23) {                                            /* ordinal 0x23 with the look flag D2[+0xD7]: a nested chunk model */
            cd_flush_cull(s, g, fp, 0x5401F7u);
            cd_0b0_gen = 0u;
            wr32(g + P + 0x20u, 0x1366AD4u);
            const uint32_t mdl = rd32(g + 0x12E58B8u + 4u * g[D2 + 0xD7u]);
            cd_args a = { 0, 0, mdl, 0, 0, { 0 } };
            cd_call(s, g, fp, 0x5401F7u, E_340, sub_42d340, &a);
            cd_args b = { 0, 0, 0, 0, 2, { mdl, 0x42D650u } };
            cd_call(s, g, fp, 0x540202u, E_B30, sub_42eb30, &b);
            bx = rd16(g + A_ORD);
        } else if (act == ACT_O1) {                                             /* ordinal 1 with the look flag D2[+0xD6]: texture patch + material + attachment */
            cd_flush_cull(s, g, fp, 0x54013Cu);
            cd_0b0_gen = 0u;
            const uint32_t a = 0x13669FCu; wr32(g + P + 0x20u, a);
            if (!cd_dry && sa2v_chao_dw == 14) cd_n_534e10(g, task, g[D + 3u]);
            else { cd_args c = { task, g[D + 3u], 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x54013Cu, E_E10, sub_534e10, &c); }
            const uint32_t m4 = rd32(g + model + 4u) + 4u;
            cd_args q1 = { 0, 0, 0, 0, 1, { 0x12F535Cu } };
            cd_call77(s, g, fp, 0x540150u, &q1);
            const uint32_t tbl1 = rd32(s + N_EAX), ent = rd32(g + tbl1 + 4u * g[D2 + 0x80u]);
            wr32(g + rd32(g + rd32(g + ent + 4u) + 4u) + 4u, rd32(g + m4));
            if (!cd_dry && sa2v_chao_dw == 14) cd_56d470_body(s, g, fp, g[D2 + 0xD8u], g[D2 + 0xDBu], g[D2 + 0xD9u], model, g[D2 + 0xDAu]);
            else { cd_args d = { 0, 0, 0, g[D2 + 0xDAu], 4, { g[D2 + 0xD8u], g[D2 + 0xDBu], g[D2 + 0xD9u], model } }; cd_call(s, g, fp, 0x54018Fu, E_D470, sub_56d470, &d); }
            cd_args q2 = { 0, 0, 0, 0, 1, { 0x12F5994u } };
            cd_call77(s, g, fp, 0x540199u, &q2);
            const uint32_t att = rd32(g + rd32(s + N_EAX) + 4u * g[D2 + 0x80u]);
            cd_args e = { 0, 0, att, 0, 0, { 0 } };
            cd_call(s, g, fp, 0x5401ABu, E_E210, sub_56e210, &e);
            { const uint32_t z = rd32(g + 0x8AF004u); wr32(g + 0x25EFFD0u, z); wr32(g + 0x25EFFD4u, z); wr32(g + 0x25EFFD8u, z); wr32(g + 0x25EFFDCu, z); }
            wr32(g + A_MODE, 0); wr32(g + A_MD, 0);
            bx = rd16(g + A_ORD);
        } else if (act == ACT_DRAW1B || act == ACT_DRAW || act == ACT_D12 || act == ACT_D15 || act == ACT_D13 || act == ACT_D16) {
            int skipdraw = 0;
            if (act == ACT_DRAW1B) wr32(g + P + 0x20u, 0x1366ADCu);
            else if (act == ACT_D12 || act == ACT_D15) {                       /* hand / foot nodes: translate by the held-item vector D+0x68C+0x14/0x18, then the mesh */
                wr32(g + P + 0x20u, 0x1366AC4u);
                const uint32_t v = D + 0x68Cu, x = rd32(g + v + 0x14u), y = rd32(g + v + 0x18u), z = rd32(g + 0x8AF004u);
                cd_args t = { rd32(g + A_MAT), 0, 0, 0, 3, { act == ACT_D15 ? (x ^ 0x80000000u) : x, y, z } };
                cd_call(s, g, fp, act == ACT_D12 ? 0x54056Au : 0x54057Cu, E_T470, sub_427470, &t);
            } else if (act == ACT_D13 || act == ACT_D16) {                     /* the two limb nodes with rotations from D+0x6E4 / D+0x6C8 + D+0x6D8 */
                const uint32_t r1 = rd32(g + D + 0x6E4u), sum = rd32(g + D + 0x6D8u) + rd32(g + D + 0x6C8u);
                wr32(g + P + 0x20u, 0x13669FCu);
                if (!cd_dry && sa2v_chao_dw == 14) cd_56d470_body(s, g, fp, g[D2 + 0xD8u], g[D2 + 0xDBu], g[D2 + 0xD9u], model, g[D2 + 0xDAu]);
                else { cd_args d = { 0, 0, 0, g[D2 + 0xDAu], 4, { g[D2 + 0xD8u], g[D2 + 0xDBu], g[D2 + 0xD9u], model } }; cd_call(s, g, fp, act == ACT_D13 ? 0x540375u : 0x54049Au, E_D470, sub_56d470, &d); }
                if (!cd_dry && sa2v_chao_dw == 14) cd_n_534e10(g, task, g[D + 3u]);
                else { cd_args c = { task, g[D + 3u], 0, 0, 0, { 0 } }; cd_call(s, g, fp, act == ACT_D13 ? 0x540389u : 0x5404AEu, E_E10, sub_534e10, &c); }
                const uint32_t ang = act == ACT_D16 ? (uint32_t)(-(int32_t)r1) : r1;
                if (ang) { cd_args r = { 0, 0, 0, 0, 1, { ang }, 1, rd32(g + A_MAT) }; cd_call(s, g, fp, 0x540399u, E_T680, sub_427680, &r); }
                const uint32_t ar = sum - 0x4000u;                            /* lea eax, [D+0x6D8 + D+0x6C8 - 0x4000] */
                if (ar) { cd_args r = { 0, 0, 0, 0, 1, { ar }, 1, rd32(g + A_MAT) }; cd_call(s, g, fp, 0x5403B0u, E_T4E0, sub_4274e0, &r); }
                if (sum == 0) skipdraw = 1;                                   /* 0x5403C6: lea eax, [ecx + edx - 0x4000] == -0x4000 */
            } else {
                wr32(g + P + 0x20u, 0x13669FCu ^ (CD_MUT(1) ? 1u : 0u));
                if (ord != 0x25 && ord != 0x27) {
                    if (!cd_dry && sa2v_chao_dw == 14) cd_56d470_body(s, g, fp, g[D2 + 0xD8u], CD_MUT(3) ? g[D2 + 0xD9u] : g[D2 + 0xDBu], CD_MUT(3) ? g[D2 + 0xDBu] : g[D2 + 0xD9u], model, g[D2 + 0xDAu]);
                    else { cd_args a = { 0, 0, 0, g[D2 + 0xDAu], 4, { g[D2 + 0xD8u], CD_MUT(3) ? g[D2 + 0xD9u] : g[D2 + 0xDBu], CD_MUT(3) ? g[D2 + 0xDBu] : g[D2 + 0xD9u], model } }; cd_call(s, g, fp, 0x54050Fu, E_D470, sub_56d470, &a); }
                }
                if (!cd_dry && sa2v_chao_dw == 14) cd_n_534e10(g, task, g[D + 3u]);
                else { cd_args c = { task, g[D + 3u], 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x54052Cu, E_E10, sub_534e10, &c); }
            }
            if (!skipdraw) {
                if (!cd_dry && sa2v_chao_dw == 14) cd_56e1e0_body(s, g, fp, model);
                else { cd_args m = { 0, 0, 0, 0, 1, { model } }; cd_call(s, g, fp, 0x5403F6u, E_E1E0, sub_56e1e0, &m); }
                st.draws++;
            }
            wr32(g + A_MODE, 0); wr32(g + A_MD, 0);
            bx = rd16(g + A_ORD);
        }
        const uint32_t child = rd32(g + node + 0x2Cu);                         /* 0x540410 */
        bx = (bx + (CD_MUT(4) ? 2u : 1u)) & 0xFFFFu; wr16(g + A_ORD, bx);
        if (child) cd_chain(s, g, fp, task, child);
        const uint32_t m2 = rd32(g + A_MAT) - 0x30u;                           /* pop */
        if (CD_MUT(2) ? m2 > rd32(g + A_MLO) : m2 >= rd32(g + A_MLO)) wr32(g + A_MAT, m2);
        const uint32_t sib = rd32(g + node + 0x30u);
        if (!sib) return;
        node = sib;
    }
}

/* Conservative whole-Chao view-frustum cull at root (ord == 0): top of matrix stack is already view * chao_world.
 * Tests sphere around Chao root (R = 14 * max_scale, 3x a Chao's size covering limbs/ball/hats) against SA2's 6 clip planes. */
static inline int cd_root_culled(const u8 *g) {
    if (!(rd32(g + 0x025F02D8u) & 0x100u)) return 0;
    const uint32_t mt = rd32(g + A_MAT);
    if (mt < 0x10000u || mt + 48u >= 0x0C000000u) return 0;
    float m[12]; memcpy(m, g + mt, 48);
    const float vx = m[3], vy = m[7], vz = m[11];
    const float s0 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float s1 = m[4] * m[4] + m[5] * m[5] + m[6] * m[6];
    const float s2 = m[8] * m[8] + m[9] * m[9] + m[10] * m[10];
    float smax = s0 > s1 ? s0 : s1; if (s2 > smax) smax = s2;
    if (!(smax > 0.0f && smax < 100.0f)) return 0;
    const float R = 14.0f * (smax > 1.0f ? smax : 1.0f);
    float a560, a564, a568, a56c, a570, a574, k0, k4;
    memcpy(&a560, g + 0x02670560u, 4); memcpy(&a564, g + 0x02670564u, 4);
    memcpy(&a568, g + 0x02670568u, 4); memcpy(&a56c, g + 0x0267056Cu, 4);
    memcpy(&a570, g + 0x02670570u, 4); memcpy(&a574, g + 0x02670574u, 4);
    memcpy(&k0, g + 0x02670300u, 4); memcpy(&k4, g + 0x02670304u, 4);
    if (!(a564 > 0.0f && a560 > a564 && k0 != 0.0f && k4 != 0.0f)) return 0;
    const float d = R - vz;
    if (a564 > d) return 1;
    if (-vz - R > a560) return 1;
    if (k0 * (vx - R) > a568 * d) return 1;
    if (a56c * d > k0 * (vx + R)) return 1;
    if (k4 * (vy + R) > a570 * d) return 1;
    if (a574 * d > k4 * (vy - R)) return 1;
    return 0;
}

/* the entry, as the guest call: [ESP] = return, [ESP+4] = task, [ESP+8] = node; cdecl, EBX ESI EDI EBP preserved */
static void cd_native(u8 *s, u8 *g, int dry) {
    const uint32_t esp0 = rd32(s + N_ESP), task = rd32(g + esp0 + 4u), node = rd32(g + esp0 + 8u);
    if (!dry && sa2v_chao_dw >= 14 && rd16(g + A_ORD) == 0u && cd_root_culled(g)) {
        wr32(s + N_ESP, esp0 + 4u);
        return;
    }
    const uint32_t sv[4] = { rd32(s + N_EBX), rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    const int defer_cull = (!dry && sa2v_chao_dw == 14);
    if (defer_cull) {
        cd_cull_depth++;
        if (cd_cull_depth == 1) {
            cd_walk_gen++;
            cd_f2d8 = rd32(g + 0x025F02D8u);
            memcpy(&cd_frust[0], g + 0x02670560u, 24);
            memcpy(&cd_frust[6], g + 0x02670300u, 8);
            cd_fr_ok = (cd_frust[1] > 0.0f && cd_frust[0] > cd_frust[1] && cd_frust[6] != 0.0f && cd_frust[7] != 0.0f);
        }
    }
    cd_dry = dry; cd_chain(s, g, esp0 - 0x200u, task, node); cd_dry = 0;
    if (defer_cull) {
        cd_cull_depth--;
        if (cd_cull_depth == 0) cd_flush_cull(s, g, esp0 - 0x200u, 0x56E1F9u);
    }
    wr32(s + N_EBX, sv[0]); wr32(s + N_ESI, sv[1]); wr32(s + N_EDI, sv[2]); wr32(s + N_EBP, sv[3]); wr32(s + N_ESP, esp0 + 4u);
}

/* ---- verify ---- */
typedef struct { uint32_t addr, len; } cd_win;
static unsigned cd_wins(const u8 *g, cd_win *w) {
    const uint32_t lo = rd32(g + A_MLO), hi = rd32(g + A_MHI), P = rd32(g + A_PTR); unsigned n = 0;
    if (hi > lo && hi - lo < 0x400u) { w[n].addr = lo; w[n++].len = hi - lo + 0x60u; }
    w[n].addr = 0x1A27590u; w[n++].len = 0x40u; w[n].addr = A_ORD; w[n++].len = 4u; w[n].addr = 0x1AED2C0u; w[n++].len = 0x20u; w[n].addr = 0x25EFFD0u; w[n++].len = 0x10u;
    w[n].addr = A_TBL; w[n++].len = 4u; w[n].addr = A_MAT; w[n++].len = 4u; w[n].addr = 0x1A276A8u; w[n++].len = 0x28u; if (P >= 0x10000u) { w[n].addr = P + 0x20u; w[n++].len = 4u; }
    return n;
}
#define CD_SNAP 2048u
#define CD_ARGS 0x40u
static u8 snapbuf[3][CD_SNAP];
static unsigned cd_save(const u8 *g, const cd_win *w, unsigned n, u8 *dst) { unsigned o = 0; for (unsigned i = 0; i < n; i++) { memcpy(dst + o, g + w[i].addr, w[i].len); o += w[i].len; } return o; }
static void cd_restore(u8 *g, const cd_win *w, unsigned n, const u8 *src) { unsigned o = 0; for (unsigned i = 0; i < n; i++) { memcpy(g + w[i].addr, src + o, w[i].len); o += w[i].len; } }
static void cd_verify(u8 *s, u8 *g) {
    cd_win w[16]; const unsigned nw = cd_wins(g, w);
    unsigned tot = 0; for (unsigned i = 0; i < nw; i++) tot += w[i].len;
    if (tot > CD_SNAP) { st.v_skip++; return; }
    static const int rr[] = { N_EAX, N_ECX, N_EDX, N_EBX, N_ESI, N_EDI, N_EBP, N_ESP };
    uint32_t r0[8]; for (int i = 0; i < 8; i++) r0[i] = rd32(s + rr[i]);
    const uint32_t esp0 = r0[7];
    u8 argsv[CD_ARGS]; memcpy(argsv, g + esp0, CD_ARGS);   /* the translated functions use their own argument slots as variables ([ebp+8] = the list / node pointer): restore the caller's frame */
    cd_save(g, w, nw, snapbuf[0]);
    ev_cur = 0; evn[0] = 0; cd_native(s, g, 1);                                   /* A: native, dry */
    uint32_t rA[8]; for (int i = 0; i < 8; i++) rA[i] = rd32(s + rr[i]);
    cd_save(g, w, nw, snapbuf[1]);
    cd_restore(g, w, nw, snapbuf[0]); for (int i = 0; i < 8; i++) wr32(s + rr[i], r0[i]);
    ev_cur = 1; evn[1] = 0; cd_dry = 1;                                           /* B: the translated copy with logging callees */
    wr32(s + N_ESP, esp0);
    cdt_53fcf0(s, 0x53FCF0u, g); cd_dry = 0;
    uint32_t rB[8]; for (int i = 0; i < 8; i++) rB[i] = rd32(s + rr[i]);
    cd_save(g, w, nw, snapbuf[2]);
    cd_restore(g, w, nw, snapbuf[0]); for (int i = 0; i < 8; i++) wr32(s + rr[i], r0[i]);
    memcpy(g + esp0, argsv, CD_ARGS);
    st.v_runs++;
    int bad_ev = 0, bad_win = 0, bad_reg = 0;
    if (evn[0] != evn[1]) bad_ev = 1;
    else for (unsigned i = 0; i < evn[0] && !bad_ev; i++) {
        const cd_ev *a = &evs[0][i], *b = &evs[1][i];
        if (a->id != b->id) { bad_ev = 1; break; }
        for (int k = 0; k < 11; k++) if (((evi[a->id].mask >> k & 1u) && a->v[k] != b->v[k]) || (k == 0 && (evi[a->id].mask & 0x800u) && memcmp(a->x, b->x, sizeof a->x))) { bad_ev = 1; if (st.v_bad_ev < 8) NATLOG("CHAODW EVENT %u id %u field %d: native %08x copy %08x", i, a->id, k, a->v[k], b->v[k]); break; }
    }
    if (memcmp(snapbuf[1], snapbuf[2], tot)) { bad_win = 1; if (st.v_bad_win < 6) for (unsigned i = 0, o = 0; i < nw; o += w[i].len, i++) if (memcmp(snapbuf[1] + o, snapbuf[2] + o, w[i].len)) NATLOG("CHAODW WINDOW %08x+%x differs", w[i].addr, w[i].len); }
    for (int i = 3; i < 8; i++) if (rA[i] != rB[i]) { bad_reg = 1; if (st.v_bad_reg < 6) NATLOG("CHAODW REG %d native %08x copy %08x", i, rA[i], rB[i]); }
    if (evn[0] != evn[1] && st.v_bad_ev < 8) NATLOG("CHAODW EVENTS native %u copy %u", evn[0], evn[1]);
    st.v_bad_ev += (uint64_t)bad_ev; st.v_bad_win += (uint64_t)bad_win; st.v_bad_reg += (uint64_t)bad_reg;
}


/* ============================================================================ the mesh path: 0x56E1E0 / 0x56E0B0 / 0x56DDD0 / 0x56D7C0 (chao_dw=5, 6 = verify) ============================================================================
 * 0x56E1E0(model): [0x1DBE560] = 0; 0x56E0B0; 0x56DDD0(model); tail 0x420440(ecx = 0).
 * 0x56E0B0: the render-state descriptor tables 0x174F604-0x174F678 and the markers, then 0x41F4E0 (only for the effect modes), 0x42C0A0, 0x420480(edi = 5, arg 1).
 * 0x56DDD0(model): cull (0x42F640 when [0x25F02D8]&0x100 and radius > 0), model header 0x56D6D0, the matrix leaves 0x41FDE0 / 0x427040 / 0x427090 / 0x41FE30,
 *   then 0x56D7C0(list, vertex type) in the plain case ([0x1AED2CC] == 0 and [0x1A27594]&4 == 0). The effect modes (extra matrix setup, 0x56D9F0) run the original at entry.
 * 0x56D7C0(list, type): the chunk-list interpreter: bits (skip), 0x56D660 (state words), 0x56E240 (colours), strips (0x56E550, 0x56E4D0 / 0x56E470, 0x424480, the strip drawers).
 * Every helper stays a call with its original arguments and registers. */
gfn tsx_56e1e0, tsx_56ddd0, tsx_56d7c0, tsx_56d9f0, tsx_56e0b0, cdt_56ddd0, cdt_56d7c0, cdt_56e0b0;
gfn sub_41fde0, sub_41fe30, sub_426e40, sub_426ff0, sub_427040, sub_427090, sub_42f640, sub_56d6d0, sub_420440, sub_41f4e0, sub_420480, sub_42c0a0, sub_56d660, sub_56e240, sub_56e550, sub_56e4d0, sub_56e470, sub_424480;
gfn sub_5a57c0, sub_5a5530, sub_5a5050, sub_5a52a0, sub_5a4e20, sub_5a5b10;
static struct { uint64_t m_0b0, m_ddd0, m_ddd0_fb, m_d7c0, m_e1e0, m_chunks, m_strips, v_runs, v_bad, v_skip, m_e550, m_e550_fb, m_e240, m_f4e0; } mh;

typedef struct { uint32_t esp0, sv[4]; } cd_fr;
static cd_fr cd_enter(u8 *s) { cd_fr f; f.esp0 = rd32(s + N_ESP); f.sv[0] = rd32(s + N_EBX); f.sv[1] = rd32(s + N_ESI); f.sv[2] = rd32(s + N_EDI); f.sv[3] = rd32(s + N_EBP); return f; }
static void cd_leave(u8 *s, const cd_fr *f) { wr32(s + N_EBX, f->sv[0]); wr32(s + N_ESI, f->sv[1]); wr32(s + N_EDI, f->sv[2]); wr32(s + N_EBP, f->sv[3]); wr32(s + N_ESP, f->esp0 + 4u); }

static inline uint32_t cd_blend_tab(const u8 *g, uint32_t key) {
    for (uint32_t o = 0; o < 80u; o += 8u) if (rd32(g + 0x0174BBF0u + o) == key) return rd32(g + 0x0174BBF4u + o);
    return 0u;
}
static inline int cd_420480_cached(const u8 *g, uint32_t esi, uint32_t edi, uint32_t en) {
    const uint32_t w = rd32(g + 0x01A557C0u);
    if (w < 0x10000u || !g[w + 0x374u]) return 0;
    const uint32_t vt = rd32(g + w);
    if (vt < 0x10000u || rd32(g + vt + 0x5Cu) != 0x00869070u) return 0;
    if (g[w + 0x35Cu + 7u] || g[w + 0x35Cu + 8u] || g[w + 0x35Cu + 9u]) return 0;
    return rd32(g + w + 0x300u + 28u) == (en == 1u ? 1u : 0u) &&
           rd32(g + w + 0x300u + 32u) == cd_blend_tab(g, esi) &&
           rd32(g + w + 0x300u + 36u) == cd_blend_tab(g, edi);
}
static void cd_n_41f4e0_direct(u8 *s, u8 *g, uint32_t idx, uint32_t a0);
static void cd_56e0b0_body(u8 *s, u8 *g, uint32_t fp) {
    mh.m_0b0++;
    wr16(g + 0x1A275A0u, 0xFFFFu); wr32(g + 0x1A2759Cu, 0xFFFFFFFFu);
    const uint32_t tbl = rd32(g + A_TBL);
    if (!(!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && cd_0b0_gen == cd_walk_gen && tbl == 0u)) {
        wr32(g + 0x174F604u, 0); wr32(g + 0x174F618u, 0); wr32(g + 0x174F61Cu, 0xA); wr32(g + 0x174F620u, 0); wr32(g + 0x174F60Cu, 1);
        if (tbl != 0) { wr32(g + 0x174F608u, 9); wr32(g + 0x174F610u, 3); g[0x174F614u] = 9; wr32(g + 0x174F624u, 3); g[0x174F628u] = 9; }
        else { wr32(g + 0x174F608u, 9); wr32(g + 0x174F610u, CD_MUT(7) ? 5u : 4u); g[0x174F614u] = 0; wr32(g + 0x174F624u, 4); g[0x174F628u] = 0; }
        wr32(g + 0x174F62Cu, 0); wr32(g + 0x174F630u, 0xB); wr32(g + 0x174F634u, 1); wr32(g + 0x174F638u, 5); g[0x174F63Cu] = 0;
        wr32(g + 0x174F654u, 0); wr32(g + 0x174F658u, 0xD); wr32(g + 0x174F65Cu, 1); wr32(g + 0x174F660u, 3); g[0x174F664u] = 8;
        wr32(g + 0x174F668u, 0); wr32(g + 0x174F66Cu, 0xE); wr32(g + 0x174F670u, 1); wr32(g + 0x174F674u, 3); g[0x174F678u] = 8;
    }
    if (rd32(g + A_MODE) != 0 && (g[A_MD] & 8u)) {
        if (!cd_dry && sa2v_chao_dw == 14) {
            cd_n_41f4e0_direct(s, g, 4u, rd32(g + 0x1A275A4u));
        } else {
            cd_args a = { 4, 0, 0, 0, 1, { rd32(g + 0x1A275A4u) } };
            cd_call(s, g, fp, 0x56E1C4u, E_F4E0, sub_41f4e0, &a);
        }
    }
    if (!(!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && cd_0b0_gen == cd_walk_gen && tbl == 0u)) {
        if (!(!cd_dry && sa2v_chao_dw == 14 && (g[0x1A55831u] == 1u || rd32(g + 0x25EFE50u) == 1u))) {
            cd_args b = { 0, 0, 0, 0, 0, { 0 } };
            cd_call(s, g, fp, 0x56E1CCu, E_C0A0, sub_42c0a0, &b);
        }
        if (!(!cd_dry && sa2v_chao_dw == 14 && cd_420480_cached(g, 4u, 5u, 1u))) {
            cd_args c = { 0, 0, 4, 5, 1, { 1 } };   /* 0x56E0BA: ESI = 4 (SRCBLEND), 0x56E1CD: EDI = 5 (DESTBLEND), arg0 = 1 */
            cd_call(s, g, fp, 0x56E1D7u, E_0480, sub_420480, &c);
        }
        if (!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && tbl == 0u) cd_0b0_gen = cd_walk_gen;
    }
}
static void cd_n_56e0b0(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u;
    cd_56e0b0_body(s, g, fp);
    cd_leave(s, &f);
}

#include "sa2v_chaocolour.h"
static const uint32_t cd_550_A[3][6];
static const uint32_t cd_550_B[3][6];
static int cd_550_combo(uint32_t raw, uint32_t vt);
extern int sa2v_d3d9_chao_4241e0(uint8_t *g, uint32_t slot, const uint32_t a[6], const uint32_t p4[4]) __attribute__((weak));
extern int sa2v_d3d9_chao_e470(uint8_t *g) __attribute__((weak));
extern int sa2v_d3d9_chao_e4d0(uint8_t *g) __attribute__((weak));
extern int sa2v_d3d9_chao_424480(uint8_t *g, uint32_t slot, uint32_t arg, uint32_t mtx_va) __attribute__((weak));
extern int sa2v_d3d9_chao_e4d0_4480(uint8_t *g, uint32_t walk_gen) __attribute__((weak));
extern int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]) __attribute__((weak));
extern int sa2v_cmvc_try_direct(void *state, void *memory, uint32_t sp0, int idx, uint32_t list, uint32_t cnt_raw, uint32_t flag) __attribute__((weak));
extern int sa2v_lst_fa_direct(void *state, void *memory, uint32_t fp, uint32_t w, uint32_t k1m, uint32_t k2m, uint32_t k3m, uint32_t k4m, uint32_t ti, uint32_t arg) __attribute__((weak));
extern sa2v_d3d9 *sa2v_d3d9_nce_dev __attribute__((weak));
extern uint32_t sa2v_d3d9_nce_lver __attribute__((weak));
extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak));
extern int sa2v_dlo_chk __attribute__((weak));
static int cd_550_try_direct(u8 *g, int c);

/* 0x56D7C0: [esp+4] = chunk list pointer, [esp+8] = vertex type word */
static void cd_56d7c0_body(u8 *s, u8 *g, uint32_t fp, uint32_t loc, uint32_t lp, uint32_t vt) {
    mh.m_d7c0++;
    for (;;) {
        const uint32_t w = rd16(g + lp);
        if ((uint16_t)w == 0xFFu) break;
        const uint32_t hdr = w, bx = hdr & 0xFFu; const int32_t cx = (int16_t)(uint16_t)hdr;
        uint32_t p = lp + 2u; mh.m_chunks++;
        if (bx < 8u) { lp = p + 2u; continue; }
        if (bx < 0x10u) {
            if (!cd_dry && sa2v_chao_dw == 14) {
                cd_56d660_body(s, g, fp, (uint32_t)cx, (uint32_t)(int32_t)(int16_t)rd16(g + p));
            } else {
                cd_args a = { 0, (uint32_t)cx, 0, 0, 1, { (uint32_t)(int32_t)(int16_t)rd16(g + p) } };
                cd_call(s, g, fp, 0x56D81Au, E_D660, sub_56d660, &a);
            }
            lp = p + 2u; continue;
        }
        if (bx < 0x20u) {
            const int32_t len = (int16_t)rd16(g + p); p += 2u;
            if (!cd_dry && sa2v_chao_dw == 14) {
                const uint32_t dl = (((uint32_t)cx & 0xFFu) - 0x10u) & 0xFFu;
                float alpha; memcpy(&alpha, g + 0x1AED2D0u, 4);
                uint32_t cp = p;
                mh.m_e240++;
                if (dl & 1u) { wr32(g + 0x1A27590u, cd_colour(g, rd16(g + cp), rd16(g + cp + 2u), alpha)); cp += 4u; }
                if (dl & 2u) wr32(g + 0x1A27598u, cd_colour(g, rd16(g + cp), rd16(g + cp + 2u), alpha));
                cd_n_41f4e0_direct(s, g, 4u, rd32(g + 0x1A27590u));
            } else {
                cd_args a = { 0, p, 0, 0, 1, { (uint32_t)cx } };
                cd_call(s, g, fp, 0x56D83Cu, E_E240, sub_56e240, &a);
            }
            lp = p + 2u * (uint32_t)len; continue;
        }
        if (bx < 0x40u) { lp = p; continue; }
        /* a strip chunk */
        const uint32_t L = rd16(g + p), cnt = (uint32_t)(int32_t)(int16_t)rd16(g + p + 2u); p += 4u;
        const int16_t F16 = (int16_t)((int16_t)hdr >> 8); const int32_t F = F16; const uint32_t edi = (uint32_t)F & 0x10u, flag40 = (uint32_t)F & 0x40u;
        float src; memcpy(&src, g + 0x1AED2D0u, 4);
        wr32(g + 0x1DBE564u, CD_MUT(8) ? 1u : ((src < 0.0f) ? 1u : 0u));
        if (!cd_dry && sa2v_chao_dw == 14) {
            const int c550 = cd_550_combo((uint32_t)F, vt);
            if (c550 >= 0 && &sa2v_d3d9_chao_4241e0) {
                mh.m_e550++;
                if (!cd_550_try_direct(g, c550)) {
                    cd_args a = { (uint32_t)F, vt, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D8B3u, E_E550, sub_56e550, &a);
                }
            } else {
                cd_args a = { (uint32_t)F, vt, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D8B3u, E_E550, sub_56e550, &a);
            }
        } else {
            cd_args a = { (uint32_t)F, vt, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D8B3u, E_E550, sub_56e550, &a);
        }
        mh.m_strips++;
        const uint32_t next = (p - 2u) + 2u * L;   /* 0x56D9BA: esi + 2*L - 2 with esi = the strip data */
        cd_args d = { p, 0, 0, edi, 2, { cnt, CD_MUT(5) ? flag40 : edi } };   /* drawers with the list in EAX: [esp+4] = count, [esp+8] = flag */
        if (bx == 0x40u) {
            if (flag40) {
                int dir_ok = 0;
                if (!cd_dry && sa2v_chao_dw == 14 && &sa2v_d3d9_chao_e4d0 && &sa2v_d3d9_chao_424480) {
                    const uint32_t self = rd32(g + 0x1A557C0u);
                    const uint32_t vt_ = self >= 0x10000u ? rd32(g + self) : 0u;
                    if (vt_ >= 0x10000u && rd32(g + vt_ + 0xF0u) == 0x866DE0u && rd32(g + vt_ + 0xF8u) == 0x866E80u &&
                        sa2v_d3d9_chao_e4d0(g) && sa2v_d3d9_chao_424480(g, 0u, 1u, 0x1AF1620u)) dir_ok = 1;
                }
                if (!dir_ok) {
                    cd_args e0 = { 0, 0, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D940u, E_E4D0, sub_56e4d0, &e0);
                    memcpy(g + loc, g + 0x1AF1620u, 64);
                    cd_args e1 = { 0, 0, 0, 0, 1, { 1 } }; e1.use_ebx = 1; e1.ebx = 0; e1.ecx = 0; e1.eax = 0; wr32(s + N_EDX, loc);
                    cd_call(s, g, fp, 0x56D95Du, E_4480, sub_424480, &e1);
                }
                d.eax = p; cd_call(s, g, fp, 0x56D96Fu, E_5A5050, sub_5a5050, &d);
            } else {
                int e470_done = 0;
                if (!cd_dry && sa2v_chao_dw == 14 && &sa2v_d3d9_chao_e470) {
                    const uint32_t self = rd32(g + 0x1A557C0u);
                    if (self >= 0x10000u && rd32(g + rd32(g + self) + 0xF8u) == 0x866E80u && sa2v_d3d9_chao_e470(g)) e470_done = 1;
                }
                if (!e470_done) { cd_args e0 = { 0, 0, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D979u, E_E470, sub_56e470, &e0); }
                d.eax = p;
                if (vt == 0x23u) cd_call(s, g, fp, 0x56D9B7u, E_5A4E20, sub_5a4e20, &d);
                else if (vt == 0x29u) cd_call(s, g, fp, 0x56D9ADu, E_5A5050, sub_5a5050, &d);
                else if (vt == 0x2Au) cd_call(s, g, fp, 0x56D999u, E_5A52A0, sub_5a52a0, &d);
            }
        } else if (bx == 0x41u || bx == 0x42u) {
            if (!flag40) {
                int dir_ok = 0;
                if (!cd_dry && sa2v_chao_dw == 14) {
                    const uint32_t self = rd32(g + 0x1A557C0u);
                    const uint32_t vt_ = self >= 0x10000u ? rd32(g + self) : 0u;
                    if (vt_ >= 0x10000u && rd32(g + vt_ + 0xF0u) == 0x866DE0u && rd32(g + vt_ + 0xF8u) == 0x866E80u) {
                        if (&sa2v_d3d9_chao_e4d0_4480 && sa2v_d3d9_chao_e4d0_4480(g, cd_walk_gen)) dir_ok = 1;
                        else if (&sa2v_d3d9_chao_e4d0 && &sa2v_d3d9_chao_424480 && sa2v_d3d9_chao_e4d0(g) && sa2v_d3d9_chao_424480(g, 0u, 2u, 0x1AF1A10u)) dir_ok = 1;
                    }
                }
                if (!dir_ok) {
                    cd_args e0 = { 0, 0, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56D8D7u, E_E4D0, sub_56e4d0, &e0);
                    cd_args e1 = { 0, 0, 0, 0, 1, { 2 } }; e1.use_ebx = 1; e1.ebx = 0; wr32(s + N_EDX, 0x1AF1A10u);
                    cd_call(s, g, fp, 0x56D8E5u, E_4480, sub_424480, &e1);
                }
                d.eax = p;
                if (vt == 0x23u) {
                    if (!(!cd_dry && sa2v_chao_dw == 14 && &sa2v_cmvc_try_direct && sa2v_cmvc_try_direct(s, g, fp, 2, p, cnt, edi)))
                        cd_call(s, g, fp, 0x56D92Fu, E_5A5530, sub_5a5530, &d);
                } else if (vt == 0x29u) {
                    if (!(!cd_dry && sa2v_chao_dw == 14 && !CD_MUT(6) && &sa2v_cmvc_try_direct && sa2v_cmvc_try_direct(s, g, fp, 0, p, cnt, edi))) {
                        cd_args d3 = { 0, 0, 0, 0, 3, { p, cnt, edi } };
                        if (CD_MUT(6)) cd_call(s, g, fp, 0x56D91Au, E_5A5050, sub_5a5050, &d);
                        else cd_call(s, g, fp, 0x56D91Au, E_5A57C0, sub_5a57c0, &d3);
                    }
                } else if (vt == 0x2Au) cd_call(s, g, fp, 0x56D909u, E_5A5B10, sub_5a5b10, &d);
            }
        }
        lp = next;
    }
}
static void cd_n_56d7c0(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, loc = f.esp0 - 0x500u;
    cd_56d7c0_body(s, g, fp, loc, rd32(g + f.esp0 + 4u), rd32(g + f.esp0 + 8u) & 0xFFFFu);
    cd_leave(s, &f);
}


/* ============================================================================ pass two and the material helpers (chao_dw=7, 8 = verify) ============================================================================
 * 0x56D9F0 = the effect-mode interpreter (same chunk loop as 0x56D7C0; the strip chunks 0x41 / 0x42 first set the effect render state: 0x41FC00, 0x41FCA0, the wrapper's constant
 * upload through the device vtable (+0xF0, ret 0xC) and 0x424480, then draw with 0x5A5DE0 / 0x5A57C0). 0x56D470 = the material setter (inlines the pure chunk scan 0x56D1F0),
 * 0x56E3D0 = the colour table lookup, 0x56D660 = the state-word handler. 0x56E240 and 0x56E550 stay calls. */
gfn tsx_56d470, tsx_56d660, tsx_56e3d0, cdt_56d9f0, cdt_56d470, cdt_56d660, cdt_56e3d0;
gfn sub_41fc00, sub_41fca0, sub_5a5de0, sub_41fa60, sub_56e3d0;
void *__remill_function_call(void *, uint32_t, void *);
static struct { uint64_t m_d9f0, m_d470, m_d660, m_e3d0, m_com, v_runs, v_bad, v_skip; } m2;
static uint64_t mh_e550_n, mh_e550_fb;

/* a wrapper-method call through the device vtable: this = [0x1A557C0], target = [[this] + 0xF0], three stdcall arguments */
static void cd_comN(u8 *s, u8 *g, uint32_t fp, uint32_t ret, uint32_t off, int n, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    const uint32_t self = rd32(g + 0x1A557C0u), target = rd32(g + rd32(g + self) + off);
    wr32(g + fp, ret); wr32(g + fp + 4u, a0); wr32(g + fp + 8u, a1); wr32(g + fp + 12u, a2); if (n > 3) wr32(g + fp + 16u, a3);
    wr32(s + N_ESP, fp); wr32(s + N_ECX, self);
    m2.m_com++;
    if (cd_dry) { cd_log(E_COM, s, g); if (evn[ev_cur] > 0 && evn[ev_cur] <= CD_EVN) { cd_ev *e = &evs[ev_cur][evn[ev_cur] - 1]; e->v[2] = target; if (n < 4) e->x[3] = 0; } return; }
    sa2v_cur_fn = target; __remill_function_call(s, target, g);
}
#define cd_com3(s, g, fp, ret, a0, a1, a2) cd_comN(s, g, fp, ret, 0xF0u, 3, a0, a1, a2, 0)
static void cd_n_56e3d0(u8 *s, u8 *g) {   /* eax = index, [esp+4] = arg, ebx = input */
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u;
    const uint32_t idx = rd32(s + N_EAX), a0 = rd32(g + f.esp0 + 4u), ebx = rd32(s + N_EBX);
    m2.m_e3d0++;
    const uint32_t P = rd32(g + A_PTR), esi = rd32(g + P + 0x20u), edx = rd32(g + esi), ecx = idx * 12u;
    uint32_t eax = rd32(g + rd32(g + edx + ecx + 8u) + 0xCu) + 4u;
    const uint32_t edi = rd32(g + eax + 0x18u), top = edi >> 31;
    if (edi & 0x8000u) {
        const uint32_t e1 = rd32(g + rd32(g + esi) + ecx + 8u), c1 = rd32(g + e1 + 8u);
        wr32(g + 0x1A275A8u, rd32(g + eax + 0x1Cu)); wr32(g + 0x1A275C0u, c1);
    } else { wr32(g + 0x1A275A8u, rd32(g + eax + 0x1Cu)); wr32(g + 0x1A275C0u, 0xFFFFFFFFu); }
    wr32(g + 0x1A275B4u, 1); wr32(g + 0x1A275B8u, 1);
    wr32(g + 0x1A275B0u, ebx); wr32(g + 0x1A275ACu, a0); wr32(g + 0x1A275BCu, (top != 0) != CD_MUT(11) ? 1u : 0u);
    cd_args x = { 0, 0, 0, 0x1A275A8u, 1, { 0 } };
    cd_call(s, g, fp, 0x56E463u, E_FA60, sub_41fa60, &x);
    cd_leave(s, &f);
}
static void cd_call3d0(u8 *s, u8 *g, uint32_t fp, uint32_t ret, uint32_t idx, uint32_t a0, uint32_t ebx) {   /* the 0x56E3D0 call with a stack argument and EBX */
    if (!cd_dry && sa2v_chao_dw == 14) {
        m2.m_e3d0++;
        const uint32_t P = rd32(g + A_PTR), esi = rd32(g + P + 0x20u), edx = rd32(g + esi), ecx = idx * 12u;
        const uint32_t eax = rd32(g + rd32(g + edx + ecx + 8u) + 0xCu) + 4u;
        const uint32_t edi = rd32(g + eax + 0x18u), top = edi >> 31;
        const uint32_t w = rd32(g + eax + 0x1Cu);
        const uint32_t ti = (edi & 0x8000u) ? rd32(g + rd32(g + rd32(g + esi) + ecx + 8u) + 8u) : 0xFFFFFFFFu;
        wr32(g + 0x1A275A8u, w); wr32(g + 0x1A275C0u, ti);
        wr32(g + 0x1A275B4u, 1u); wr32(g + 0x1A275B8u, 1u);
        wr32(g + 0x1A275B0u, ebx); wr32(g + 0x1A275ACu, a0); wr32(g + 0x1A275BCu, (top != 0) != CD_MUT(11) ? 1u : 0u);
        if (!(&sa2v_lst_fa_direct && sa2v_lst_fa_direct(s, g, fp, w, a0, ebx, 1u, 1u, ti, 0u))) {
            cd_args x = { 0, 0, 0, 0x1A275A8u, 1, { 0 } };
            cd_call(s, g, fp, 0x56E463u, E_FA60, sub_41fa60, &x);
        }
        return;
    }
    cd_args x = { idx, 0, 0, 0, 1, { a0 }, 1, ebx };
    cd_call(s, g, fp, ret, E_E3D0X, sub_56e3d0, &x);
}
static void cd_56d660_body(u8 *s, u8 *g, uint32_t fp, uint32_t ecx, uint32_t a0) {
    m2.m_d660++;
    uint32_t ebx = 1, eax = ebx;
    if (ecx & 0x2000u) eax = 0; else if (ecx & 0x8000u) eax = 2;
    if (ecx & 0x1000u) { cd_call3d0(s, g, fp, 0x56D69Bu, a0 & 0x1FFFu, eax, 0); }
    else { if (ecx & 0x4000u) ebx = 2; cd_call3d0(s, g, fp, 0x56D6BDu, a0 & 0x1FFFu, eax, ebx); }
}
static void cd_n_56d660(u8 *s, u8 *g) {   /* ecx = the header word (sign-extended), [esp+4] = the data word */
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, ecx = rd32(s + N_ECX), a0 = rd32(g + f.esp0 + 4u);
    cd_56d660_body(s, g, fp, ecx, a0);
    cd_leave(s, &f);
}
typedef struct { uint32_t model, plist, scene, p0_w, hit_addr, hit_w, val; } cd_d1f0_ent;
static cd_d1f0_ent cd_d1f0_cache[64];
static uint32_t cd_scan_56d1f0(const u8 *g, uint32_t model) {   /* 0x56D1F0, pure */
    static const uint8_t ex[7] = { 4, 4, 8, 4, 8, 8, 12 };
    if (!model) return 0u;
    const uint32_t plist = rd32(g + model + 4u);
    if (!plist) return 0u;
    const uint32_t sc = rd32(g + 0x0174B040u);
    cd_d1f0_ent *ce = &cd_d1f0_cache[((model * 2654435761u) >> 26) & 63u];
    const uint32_t p0_w = rd32(g + plist);
    if (ce->hit_addr && ce->model == model && ce->plist == plist && ce->scene == sc &&
        ce->p0_w == p0_w && rd32(g + ce->hit_addr) == ce->hit_w)
        return ce->val;
    uint32_t a = plist;
    for (unsigned guard = 0; guard < 1000000u; guard++) {
        const uint32_t cl = g[a];
        if (cl < 8u) { a += 2u; continue; }
        if (cl < 0x10u) {
            if (cl == 8u) {
                const uint32_t val = (uint32_t)((int32_t)(int16_t)rd16(g + a + 2u) & (int32_t)0xFFFF1FFF);
                ce->model = model; ce->plist = plist; ce->scene = sc; ce->p0_w = p0_w;
                ce->hit_addr = a; ce->hit_w = rd32(g + a); ce->val = val;
                return val;
            }
            a += 4u; continue;
        }
        if (cl < 0x20u) { const uint32_t i = cl - 0x11u; a += 4u; if (i <= 6u) a += ex[i]; continue; }
        if (cl < 0x40u) return 0u;   /* the original spins here (never reached by real data) */
        if (cl == 0xFFu) return 0u;
        { uint16_t cx = (uint16_t)rd16(g + a + 2u); a += 2u; cx = (uint16_t)(cx + 1u); a += 2u * cx; }
    }
    return 0u;
}
static void cd_56d470_body(u8 *s, u8 *g, uint32_t fp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t model, uint32_t edi) {
    m2.m_d470++;
    if (!model) return;
    uint32_t esi = 0, ebx = 1, eax; int go_tail = 0;
    if (a1 != 0) {
        esi = 6;
        { cd_args q = { model, 0, 0, 0, 0, { 0 } }; if (cd_dry) { wr32(g + fp, 0x56D495u); wr32(s + N_ESP, fp); wr32(s + N_EAX, model); cd_log(E_D1F0, s, g); } (void)q; }
        eax = cd_scan_56d1f0(g, model) & 0xFFFFu;
        cd_call3d0(s, g, fp, 0x56D49Du, eax, 1, 1);
        eax = ebx + 0x21u; go_tail = 1;
    } else if ((int32_t)edi > 0) {
        wr32(g + 0x1A275A4u, 0xFFFFFFFFu); esi = 0xC; eax = edi + 0x11u; go_tail = 1;
    }
    if (go_tail) { cd_call3d0(s, g, fp, 0x56D4D2u, eax, 1, 1); }
    if ((go_tail && edi == 0) || (!go_tail && edi == 0)) {   /* 0x56D4D7: edi != 0 skips to 0x56D50F */
        if ((int32_t)a0 > 0) { esi |= CD_MUT(12) ? 4u : 8u; wr32(g + 0x1A275A4u, rd32(g + 0x1298448u + 4u * a0)); }
        if (a2 != 0) esi |= ebx;
        else {
            { if (cd_dry) { wr32(g + fp, 0x56D504u); wr32(s + N_ESP, fp); wr32(s + N_EAX, model); cd_log(E_D1F0, s, g); } }
            eax = cd_scan_56d1f0(g, model) & 0xFFFFu;
            cd_call3d0(s, g, fp, 0x56D50Cu, eax, 1, 1);
        }
    }
    if (esi == 0) { wr32(g + A_MODE, 0); wr32(g + A_MD, 0); }
    else { wr32(g + A_MODE, ebx); wr32(g + A_MD, esi); }
}
static void cd_n_56d470(u8 *s, u8 *g) {   /* [esp+4..+16] = a0 a1 a2 a3(model), edi = input */
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u;
    const uint32_t a0 = rd32(g + f.esp0 + 4u), a1 = rd32(g + f.esp0 + 8u), a2 = rd32(g + f.esp0 + 12u), model = rd32(g + f.esp0 + 16u), edi = rd32(s + N_EDI);
    cd_56d470_body(s, g, fp, a0, a1, a2, model, edi);
    cd_leave(s, &f);
}


/* 0x56D9F0: [esp+4] = chunk list, [esp+8] = vertex type; the effect mode md = [0x1A27594] is read once at entry */
static void cd_n_56d9f0(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, loc = f.esp0 - 0x500u;
    uint32_t lp = rd32(g + f.esp0 + 4u); const uint32_t vt = rd32(g + f.esp0 + 8u) & 0xFFFFu, md = rd32(g + A_MD);
    m2.m_d9f0++;
    for (;;) {
        const uint32_t w = rd16(g + lp);
        if ((uint16_t)w == 0xFFu) break;
        const uint32_t hdr = w, bx = hdr & 0xFFu; const int32_t cx = (int16_t)(uint16_t)hdr;
        uint32_t p = lp + 2u;
        if (bx < 8u) { lp = p + 2u; continue; }
        if (bx < 0x10u) {
            if (!(md == 0xCu || (md & 1u))) { cd_args a = { 0, (uint32_t)cx, 0, 0, 1, { (uint32_t)(int32_t)(int16_t)rd16(g + p) } }; cd_call(s, g, fp, 0x56DA68u, E_D660, sub_56d660, &a); }
            lp = p + 2u; continue;
        }
        if (bx < 0x20u) {
            const int32_t len = (int16_t)rd16(g + p); p += 2u;
            if (!(md & 8u)) { cd_args a = { 0, p, 0, 0, 1, { (uint32_t)cx } }; cd_call(s, g, fp, 0x56DA8Fu, E_E240, sub_56e240, &a); }
            lp = p + 2u * (uint32_t)len; continue;
        }
        if (bx < 0x40u) { lp = p; continue; }
        const uint32_t L = rd16(g + p), cnt = (uint32_t)(int32_t)(int16_t)rd16(g + p + 2u); p += 4u;
        const int16_t F16 = (int16_t)((int16_t)hdr >> 8); const int32_t F = F16; const uint32_t edi = (uint32_t)F & 0x10u, flag40 = (uint32_t)F & 0x40u;
        float src; memcpy(&src, g + 0x1AED2D0u, 4);
        wr32(g + 0x1DBE564u, (src < 0.0f) ? 1u : 0u);
        { cd_args a = { (uint32_t)F, vt, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DB06u, E_E550, sub_56e550, &a); }
        const uint32_t next = (p - 2u) + 2u * L;
        cd_args d = { p, 0, 0, edi, 2, { cnt, edi } };
        const uint32_t objA = rd32(g + 0x1A557BCu);
        if (bx == 0x40u) {
            if (!flag40) {
                cd_args e0 = { 0, 0, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DD53u, E_E470, sub_56e470, &e0);
                if (vt == 0x23u) cd_call(s, g, fp, 0x56DD91u, E_5A4E20, sub_5a4e20, &d);
                else if (vt == 0x29u) cd_call(s, g, fp, 0x56DD82u, E_5A5050, sub_5a5050, &d);
                else if (vt == 0x2Au) cd_call(s, g, fp, 0x56DD73u, E_5A52A0, sub_5a52a0, &d);
            }
        } else if (bx == 0x41u || bx == 0x42u) {
            cd_args fc = { 0, 0, 0, 0, 0, { 0 } };
            if (md & 1u) {
                if (md & 4u) {
                    fc.eax = 1; cd_call(s, g, fp, 0x56DB35u, E_FC00, sub_41fc00, &fc);
                    { cd_args a = { 0, 0, 0, 0, 2, { 0, 7 } }; cd_call(s, g, fp, 0x56DB3Eu, E_FCA0, sub_41fca0, &a); }
                    wr32(g + objA + 0x5E8u, 0); cd_com3(s, g, fp, 0x56DB6Du, 0, CD_MUT(10) ? 0xA4u : 0xA0u, objA + 0x3E8u);
                    memcpy(g + loc, g + 0x1AF1620u, 64);
                    cd_args e1 = { 0, 0, 0, 0, 1, { 1 }, 1, 0 }; wr32(s + N_EDX, loc); cd_call(s, g, fp, 0x56DB88u, E_4480, sub_424480, &e1);
                    d.eax = p; cd_call(s, g, fp, 0x56DB9Au, E_5A5DE0, sub_5a5de0, &d);
                } else {
                    fc.eax = CD_MUT(13) ? 3u : 0u; cd_call(s, g, fp, 0x56DBA9u, E_FC00, sub_41fc00, &fc);
                    { cd_args a = { 0, 0, 0, 0, 2, { 0, 4 } }; cd_call(s, g, fp, 0x56DBB2u, E_FCA0, sub_41fca0, &a); }
                    d.eax = p; cd_call(s, g, fp, 0x56DBBFu, E_5A5DE0, sub_5a5de0, &d);
                }
            } else if (md & 2u) {
                if (md & 4u) {
                    fc.eax = 2; cd_call(s, g, fp, 0x56DBDEu, E_FC00, sub_41fc00, &fc);
                    { cd_args a = { 0, 0, 0, 0, 2, { 0, 0 } }; cd_call(s, g, fp, 0x56DBE7u, E_FCA0, sub_41fca0, &a); }
                    wr32(g + objA + 0x5E8u, 0); cd_com3(s, g, fp, 0x56DC16u, 0, 0xA0u, objA + 0x3E8u);
                    { cd_args a = { 0, 0, 0, 0, 2, { 0, 7 } }; cd_call(s, g, fp, 0x56DC1Fu, E_FCA0, sub_41fca0, &a); }
                    wr32(g + objA + 0x5ECu, 1); cd_com3(s, g, fp, 0x56DC4Eu, 0, 0xA4u, objA + 0x428u);
                    cd_args e0 = { 0, 0, 0, 0, 1, { 2 }, 1, 0 }; wr32(s + N_EDX, 0x1AF1A10u); cd_call(s, g, fp, 0x56DC5Cu, E_4480, sub_424480, &e0);
                    memcpy(g + loc, g + 0x1AF1620u, 64);
                    cd_args e1 = { 0, 0, 0, 0, 1, { 1 }, 1, 1 }; wr32(s + N_EDX, loc); cd_call(s, g, fp, 0x56DC7Cu, E_4480, sub_424480, &e1);
                    cd_args d3 = { 0, 0, 0, 0, 3, { p, cnt, edi } }; cd_call(s, g, fp, 0x56DC8Fu, E_5A57C0, sub_5a57c0, &d3);
                }
            } else {
                fc.eax = 1; cd_call(s, g, fp, md & 4u ? 0x56DCAEu : 0x56DCF9u, E_FC00, sub_41fc00, &fc);
                { cd_args a = { 0, 0, 0, 0, 2, { 0, 0 } }; cd_call(s, g, fp, md & 4u ? 0x56DCAEu : 0x56DCF9u, E_FCA0, sub_41fca0, &a); }
                wr32(g + objA + 0x5E8u, 0); cd_com3(s, g, fp, md & 4u ? 0x56DCDDu : 0x56DD28u, 0, 0xA0u, objA + 0x3E8u);
                if (md & 4u) {
                    memcpy(g + loc, g + 0x1AF1620u, 64);
                    cd_args e1 = { 0, 0, 0, 0, 1, { 1 }, 1, 0 }; wr32(s + N_EDX, loc); cd_call(s, g, fp, 0x56DB88u, E_4480, sub_424480, &e1);
                    d.eax = p; cd_call(s, g, fp, 0x56DB9Au, E_5A5DE0, sub_5a5de0, &d);
                } else {
                    cd_args e0 = { 0, 0, 0, 0, 1, { 2 }, 1, 0 }; wr32(s + N_EDX, 0x1AF1A10u); cd_call(s, g, fp, 0x56DD36u, E_4480, sub_424480, &e0);
                    cd_args d3 = { 0, 0, 0, 0, 3, { p, cnt, edi } }; cd_call(s, g, fp, 0x56DD42u, E_5A57C0, sub_5a57c0, &d3);
                }
            }
        }
        lp = next;
    }
    cd_leave(s, &f);
}

/* ============================================================================ colour and light math (chao_dw=9, 10 = verify): 0x56E240 ============================================================================
 * 0x56E240(ecx = colour words, [esp+4] = header): up to two colours (bits 0 / 1 of header - 0x10): byte3 = trunc(clamp(I + alpha * 255.0, 0, 255)) with I the high byte of the second
 * word and alpha = [0x1AED2D0] (PC24 x87: the product and the sum are each rounded to float), the other bytes from the words; stored to [0x1A27590] / [0x1A27598]; then
 * tail 0x41F4E0(eax = 4, arg = [0x1A27590]). */
gfn tsx_56e240, cdt_56e240, tsx_56e550, cdt_56e550, sub_4241e0;
static void cd_n_56e550(u8 *s, u8 *g);
static void cd_n_56e240(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, ret = rd32(g + f.esp0);
    uint32_t ecx = rd32(s + N_ECX); const uint32_t dl = ((rd32(g + f.esp0 + 4u) & 0xFFu) - 0x10u) & 0xFFu;
    float alpha; memcpy(&alpha, g + 0x1AED2D0u, 4);
    if (dl & 1u) { uint32_t c1 = cd_colour(g, rd16(g + ecx), rd16(g + ecx + 2u), alpha); if (CD_MUT(15)) c1 ^= 0x01000000u; wr32(g + 0x1A27590u, c1); ecx += 4u; }
    if (dl & 2u) wr32(g + 0x1A27598u, cd_colour(g, rd16(g + ecx), rd16(g + ecx + 2u), alpha));
    if (!cd_dry && sa2v_chao_dw >= 11) {
        cd_n_41f4e0_direct(s, g, 4u, rd32(g + 0x1A27590u));
        cd_leave(s, &f);
        return;
    }
    cd_args x = { 4, 0, 0, 0, 1, { rd32(g + 0x1A27590u) } };
    cd_call(s, g, fp, ret, E_F4E0, sub_41f4e0, &x);
    cd_leave(s, &f);
}

/* 0x56E550(eax = flags, ecx = vertex type): the light setup of a strip chunk, three variants by vertex type (0x23, 0x29, 0x2A); each calls 0x4241E0 (ret 0x18) one to three times with a frame of
 * constants (0.0 / 1.0 chosen by ~eax & 1). The frames are built here from templates captured from the translated function (CHAODW verify compares every frame word and the floats the pointer words reach). */
static const uint32_t cd_550_A[3][6] = {   /* first call (eax = 0): w0 w1 w2 (ptr) w4 w5, indexed by combo */
    { 0x3F800000u, 0x3F800000u, 0x3F800000u, 0, 0x3F800000u, 0x3F800000u },   /* raw flag 0, type 0x29 */
    { 0,           0x3F800000u, 0,           0, 0x3F800000u, 0x3F800000u },   /* raw flag 0, type 0x23 */
    { 0,           0x3F800000u, 0x3F800000u, 0, 0x3F800000u, 0x3F800000u } }; /* raw flag 1, type 0x29 */
static const uint32_t cd_550_B[3][6] = {   /* second call (eax = 2) */
    { 0, 0x3F800000u, 0x3F800000u, 0, 0, 0x3F800000u },
    { 0, 0x3F800000u, 0,           0, 0, 0x3F800000u },
    { 0, 0x3F800000u, 0x3F800000u, 0, 0, 0x3F800000u } };
static int cd_550_combo(uint32_t raw, uint32_t vt) { raw &= 1u; if (!raw && vt == 0x29u) return 0; if (!raw && vt == 0x23u) return 1; if (raw && vt == 0x29u) return 2; return -1; }
extern int sa2v_d3d9_chao_4241e0(uint8_t *g, uint32_t slot, const uint32_t a[6], const uint32_t p4[4]) __attribute__((weak));
extern int sa2v_d3d9_chao_e470(uint8_t *g) __attribute__((weak));
static struct {
    int valid, combo;
    uint32_t rs, xdfd4, self, lver, presents;
    uint32_t rs_snap[27];
    uint32_t walk_gen;
} cd_550_m;
static int cd_550_try_direct(u8 *g, int c) {
    if (c < 0 || !&sa2v_d3d9_chao_4241e0) return 0;
    const uint32_t self = rd32(g + 0x1A557C0u);
    if (self < 0x10000u || rd32(g + rd32(g + self) + 0xF8u) != 0x866E80u) { cd_550_m.valid = 0; return 0; }
    const uint32_t rs = rd32(g + 0x1A557BCu);
    const uint32_t xdfd4 = rd32(g + 0x0165DFD4u);
    sa2v_d3d9 *d = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
    if (cd_550_m.valid && d && &sa2v_d3d9_nce_lver &&
        cd_550_m.combo == c && cd_550_m.rs == rs && cd_550_m.xdfd4 == xdfd4 &&
        cd_550_m.self == self && cd_550_m.lver == sa2v_d3d9_nce_lver &&
        cd_550_m.presents == d->stats.presents &&
        !sa2v_fe_cap.on && !(&sa2v_dlo_chk && sa2v_dlo_chk) &&
        !(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap) &&
        !d->rt->trace && !d->rt->trapped &&
        rs >= 0x10000u &&
        ((cd_cull_depth > 0 && cd_550_m.walk_gen == cd_walk_gen) ||
         memcmp(g + rs + 0x258u, cd_550_m.rs_snap, sizeof cd_550_m.rs_snap) == 0)) {
        if (cd_cull_depth > 0) cd_550_m.walk_gen = cd_walk_gen;
        return 1;
    }
    static const uint32_t p4[4] = { 0x3F800000u, 0u, 0u, 0u };
    if (sa2v_d3d9_chao_4241e0(g, 0u, cd_550_A[c], p4) &&
        sa2v_d3d9_chao_4241e0(g, 2u, cd_550_B[c], p4)) {
        if (d && &sa2v_d3d9_nce_lver && rs >= 0x10000u) {
            cd_550_m.combo = c; cd_550_m.rs = rs; cd_550_m.xdfd4 = xdfd4;
            cd_550_m.self = self; cd_550_m.lver = sa2v_d3d9_nce_lver;
            cd_550_m.presents = d->stats.presents;
            cd_550_m.walk_gen = cd_walk_gen;
            memcpy(cd_550_m.rs_snap, g + rs + 0x258u, sizeof cd_550_m.rs_snap);
            cd_550_m.valid = 1;
        }
        return 1;
    }
    cd_550_m.valid = 0;
    return 0;
}
static void cd_n_56e550(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, ptrbuf = fp + 0x40u, raw = rd32(s + N_EAX), vt = rd32(s + N_ECX);
    const int c = cd_550_combo(raw, vt);
    mh.m_e550++;
    if (c < 0) { cd_leave(s, &f); return; }     /* (the exported entry never gets here for combos outside the table) */
    if (!cd_dry && !CD_MUT(14) && !CD_MUT(16) && cd_550_try_direct(g, c)) {
        wr32(s + N_EAX, 0u);
        cd_leave(s, &f);
        return;
    }
    wr32(g + ptrbuf, CD_MUT(16) ? 0x40000000u : 0x3F800000u); wr32(g + ptrbuf + 4u, 0); wr32(g + ptrbuf + 8u, 0); wr32(g + ptrbuf + 12u, 0);
    cd_args a = { 0, 0, 0, 0, 6, { cd_550_A[c][0], cd_550_A[c][1], cd_550_A[c][2], ptrbuf, CD_MUT(14) ? 0u : cd_550_A[c][4], cd_550_A[c][5] } };
    cd_call(s, g, fp, 0x56E64Du, E_41E0, sub_4241e0, &a);
    cd_args b = { 2, 0, 0, 0, 6, { cd_550_B[c][0], cd_550_B[c][1], cd_550_B[c][2], ptrbuf, cd_550_B[c][4], cd_550_B[c][5] } };
    cd_call(s, g, fp, 0x56E70Au, E_41E0, sub_4241e0, &b);
    cd_leave(s, &f);
}

/* ============================================================================ chao_dw=11 / 12: 0x41F4E0 (light colour setter) ============================================================================
 * 0x41F4E0(eax = index, [esp+4] = packed colour): the four bytes become floats (byte / 255.0, PC24 division = float division); slot = (index == 1) ? 1 : 0 of the 16-byte table
 * at [0x1A557BC] + 0x308; slot 0 takes all four floats, slot 1 takes three and keeps its old fourth word; then the wrapper method at [vtable + 0xF4] is called with
 * (0, slot + 0x42, &entry) (stdcall, 3 arguments). 0x41AE60 is the pure unpack. */
gfn tsx_41f4e0, cdt_41f4e0, sub_41ae60;
void *cdc_41ae60(void *s, uint32_t pc, void *g) { cd_log(E_AE60, (u8 *)s, (u8 *)g); return sub_41ae60(s, pc, g); }   /* pure: the real one runs */
extern int sa2v_d3d9_chao_vsf1(uint32_t reg, uint32_t n0, uint32_t n1, uint32_t n2, uint32_t n3) __attribute__((weak));
static uint32_t cd_u8_f255[256];
static int cd_u8_f255_ok;
static inline void cd_u8_f255_init(void) {
    if (__builtin_expect(!cd_u8_f255_ok, 0)) {
        for (unsigned i = 0; i < 256u; i++) { const float f = (float)i / 255.0f; memcpy(&cd_u8_f255[i], &f, 4); }
        cd_u8_f255_ok = 1;
    }
}
static struct {
    uint32_t a0, A, self, cgen, presents;
    uint32_t w[4];
    uint8_t valid;
} cd_f4e0_m[2];
static void cd_n_41f4e0_direct(u8 *s, u8 *g, uint32_t idx, uint32_t a0) {
    const uint32_t A = rd32(g + 0x1A557BCu);
    const uint32_t slot = idx == 1u ? 1u : 0u, ent = A + slot * 16u + 0x308u;
    const uint32_t self = rd32(g + 0x1A557C0u);
    mh.m_f4e0++;
    sa2v_d3d9 *d = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
    if (!CD_MUT(17) && cd_f4e0_m[slot].valid && d &&
        cd_f4e0_m[slot].a0 == a0 && cd_f4e0_m[slot].A == A &&
        cd_f4e0_m[slot].self == self && cd_f4e0_m[slot].cgen == d->cgen[0][slot + 0x42u] &&
        cd_f4e0_m[slot].presents == d->stats.presents &&
        self >= 0x10000u && rd32(g + rd32(g + self) + 0xF4u) == 0x866E30u &&
        !sa2v_fe_cap.on && !(&sa2v_dlo_chk && sa2v_dlo_chk) &&
        !(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap) &&
        !d->rt->trace && !d->rt->trapped &&
        rd32(g + ent) == cd_f4e0_m[slot].w[0] && rd32(g + ent + 4u) == cd_f4e0_m[slot].w[1] &&
        rd32(g + ent + 8u) == cd_f4e0_m[slot].w[2] && rd32(g + ent + 12u) == cd_f4e0_m[slot].w[3]) {
        wr32(s + N_EAX, 0u);
        return;
    }
    cd_u8_f255_init();
    const uint32_t n0 = cd_u8_f255[a0 & 0xFFu], n1 = cd_u8_f255[(a0 >> 8) & 0xFFu], n2 = cd_u8_f255[(a0 >> 16) & 0xFFu];
    uint32_t n3 = cd_u8_f255[a0 >> 24];
    const uint32_t old3 = rd32(g + A + idx * 16u + 0x314u);
    if (idx == 1u) n3 = old3;
    wr32(g + ent, CD_MUT(17) ? n1 : n0); wr32(g + ent + 4u, n1); wr32(g + ent + 8u, n2); wr32(g + ent + 12u, n3);
    if (&sa2v_d3d9_chao_vsf1 && self >= 0x10000u && rd32(g + rd32(g + self) + 0xF4u) == 0x866E30u && sa2v_d3d9_chao_vsf1(slot + 0x42u, n0, n1, n2, n3)) {
        if (d) {
            cd_f4e0_m[slot].a0 = a0; cd_f4e0_m[slot].A = A; cd_f4e0_m[slot].self = self;
            cd_f4e0_m[slot].cgen = d->cgen[0][slot + 0x42u]; cd_f4e0_m[slot].presents = d->stats.presents;
            cd_f4e0_m[slot].w[0] = n0; cd_f4e0_m[slot].w[1] = n1; cd_f4e0_m[slot].w[2] = n2; cd_f4e0_m[slot].w[3] = n3;
            cd_f4e0_m[slot].valid = 1;
        }
        wr32(s + N_EAX, 0u);
        return;
    }
    cd_f4e0_m[slot].valid = 0;
    const uint32_t fp = rd32(s + N_ESP) - 0x200u;
    cd_comN(s, g, fp, 0x41F5ACu, 0xF4u, 3, 0, slot + 0x42u, ent, 0);
}
static void cd_n_41f4e0(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, idx = rd32(s + N_EAX), a0 = rd32(g + f.esp0 + 4u), A = rd32(g + 0x1A557BCu);
    mh.m_f4e0++;
    if (cd_dry) { wr32(g + fp, 0x41F526u); wr32(g + fp + 4u, a0); wr32(s + N_ESP, fp); wr32(s + N_EAX, fp + 0x40u); cd_log(E_AE60, s, g); }
    cd_u8_f255_init();
    const uint32_t n0 = cd_u8_f255[a0 & 0xFFu], n1 = cd_u8_f255[(a0 >> 8) & 0xFFu], n2 = cd_u8_f255[(a0 >> 16) & 0xFFu];
    uint32_t n3 = cd_u8_f255[a0 >> 24];
    const uint32_t old3 = rd32(g + A + idx * 16u + 0x314u);
    const uint32_t slot = idx == 1u ? 1u : 0u, ent = A + slot * 16u + 0x308u;
    if (idx == 1u) n3 = old3;
    wr32(g + ent, CD_MUT(17) ? n1 : n0); wr32(g + ent + 4u, n1); wr32(g + ent + 8u, n2); wr32(g + ent + 12u, n3);
    if (!cd_dry && &sa2v_d3d9_chao_vsf1) {
        const uint32_t self = rd32(g + 0x1A557C0u);
        if (self >= 0x10000u && rd32(g + rd32(g + self) + 0xF4u) == 0x866E30u && sa2v_d3d9_chao_vsf1(slot + 0x42u, n0, n1, n2, n3)) {
            wr32(s + N_EAX, 0u);
            cd_leave(s, &f);
            return;
        }
    }
    cd_comN(s, g, fp, 0x41F5ACu, 0xF4u, 3, 0, slot + 0x42u, ent, 0);
    cd_leave(s, &f);
}

/* 0x56DDD0 direct body: returns 1 if handled natively (out_drawn = 0/1), 0 = caller runs tsx_56ddd0 */
static int cd_56ddd0_core(u8 *s, u8 *g, uint32_t fp, uint32_t sc, uint32_t model, int *out_drawn) {
    if (!model) { *out_drawn = 0; return 1; }
    if (rd32(g + A_MODE) != 0) { mh.m_ddd0_fb++; return 0; }          /* 56d9f0 effect modes: the original */
    mh.m_ddd0++;
    const uint32_t mt = rd32(g + A_MAT);
    float raw_f[12];
    int have_m = 0;
    const uint32_t f2d8 = (!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0) ? cd_f2d8 : rd32(g + 0x25F02D8u);
    if (f2d8 & 0x100u) {
        float rad; memcpy(&rad, g + model + 0x14u, 4);
        if (CD_MUT(9) ? rad >= 0.0f : rad > 0.0f) {
            if (!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && cd_fr_ok && &sa2v_r24x && sa2v_r24x == 3 && mt >= 0x10000u) {
                memcpy(raw_f, g + mt, 48); have_m = 1;
                float c[3]; memcpy(c, g + model + 8u, 12);
                const float vx = raw_f[0] * c[0] + raw_f[1] * c[1] + raw_f[2] * c[2] + raw_f[3];
                const float vy = raw_f[4] * c[0] + raw_f[5] * c[1] + raw_f[6] * c[2] + raw_f[7];
                const float vz = raw_f[8] * c[0] + raw_f[9] * c[1] + raw_f[10] * c[2] + raw_f[11];
                const float d = rad - vz;
                if (!(cd_frust[1] < d) || (-vz - rad > cd_frust[0]) ||
                    (cd_frust[6] * (vx - rad) > cd_frust[2] * d) || (cd_frust[3] * d > cd_frust[6] * (vx + rad)) ||
                    (cd_frust[7] * (vy + rad) > cd_frust[4] * d) || (cd_frust[5] * d > cd_frust[7] * (vy - rad))) {
                    *out_drawn = 0; return 1;
                }
            } else {
                cd_args a = { 0, 0, model, 0, 0, { 0 } };
                cd_call(s, g, fp, 0x56DE0Bu, E_F640, sub_42f640, &a);
                if (rd32(s + N_EAX)) { *out_drawn = 0; return 1; }
            }
        }
    }
    const uint32_t m0 = rd32(g + model);
    if (!m0) { *out_drawn = 0; return 1; }
    const uint32_t ebx = rd16(g + m0);
    if (!cd_dry && sa2v_chao_dw == 14) {
        const uint32_t vcnt = rd16(g + m0 + 6u), vp = m0 + 8u;
        if (ebx == 0x29u) {
            wr32(g + 0x1933F18u, vp); wr32(g + 0x1933F1Cu, 0x18u); wr32(g + 0x1933F20u, vcnt);
            wr32(g + 0x1933F24u, vp + 0xCu); wr32(g + 0x1933F28u, 0x18u); wr32(g + 0x1933F2Cu, vcnt);
        } else if (ebx == 0x23u) {
            wr32(g + 0x1933F18u, vp); wr32(g + 0x1933F1Cu, 0x10u); wr32(g + 0x1933F20u, vcnt);
            wr32(g + 0x1933F30u, vp + 0xCu); wr32(g + 0x1933F34u, 0x10u); wr32(g + 0x1933F38u, vcnt);
        } else if (ebx == 0x2Au) {
            wr32(g + 0x1933F18u, vp); wr32(g + 0x1933F1Cu, 0x1Cu); wr32(g + 0x1933F20u, vcnt);
            wr32(g + 0x1933F24u, vp + 0xCu); wr32(g + 0x1933F28u, 0x1Cu); wr32(g + 0x1933F2Cu, vcnt);
            wr32(g + 0x1933F30u, vp + 0x18u); wr32(g + 0x1933F34u, 0x1Cu); wr32(g + 0x1933F38u, vcnt);
        } else if (ebx == 0x22u) {
            wr32(g + 0x1933F18u, vp); wr32(g + 0x1933F1Cu, 0xCu); wr32(g + 0x1933F20u, vcnt);
        }
    } else {
        cd_args a = { m0, 0, model, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DE25u, E_D6D0, sub_56d6d0, &a);
    }
    const uint32_t list = rd32(g + model + 4u);
    if (!list) { *out_drawn = 0; return 1; }
    {
        int fde0_done = 0;
        if (!cd_dry && sa2v_chao_dw == 14 && &sa2v_dlo_set) {
            const uint32_t rs = rd32(g + 0x1A557BCu);
            if (mt >= 0x10000u && rs >= 0x10000u) {
                uint32_t raw[12], m4[16];
                if (have_m) memcpy(raw, raw_f, 48); else memcpy(raw, g + mt, 48);
                if (!(&sa2v_r24x && sa2v_r24x == 3)) {
                    for (unsigned i = 0; i < 12u; i++) if ((raw[i] & 0x7F800000u) == 0x7F800000u && (raw[i] & 0x007FFFFFu)) raw[i] |= 0x00400000u;
                }
                m4[0] = raw[0]; m4[1] = raw[4]; m4[2]  = raw[8];  m4[3]  = 0u;
                m4[4] = raw[1]; m4[5] = raw[5]; m4[6]  = raw[9];  m4[7]  = 0u;
                m4[8] = raw[2]; m4[9] = raw[6]; m4[10] = raw[10]; m4[11] = 0u;
                m4[12] = raw[3]; m4[13] = raw[7]; m4[14] = raw[11]; m4[15] = 0x3F800000u;
                if (sa2v_dlo_set(s, g, rs, m4)) fde0_done = 1;
                else memcpy(g + 0x1AF1160u, m4, 64);
            }
        }
        if (!fde0_done) { cd_args a = { 0, mt, 0, 0, 1, { 0 } }; cd_call(s, g, fp, 0x56DE3Du, E_FDE0, sub_41fde0, &a); }
    }
    if (!cd_dry && sa2v_chao_dw == 14) {
        if (g[A_MD] & 4u) {
            /* Wave 21: native two-tone/shiny texgen upload (0x56DE3D..0x56DF0A) — kills 18,558 tsx_56ddd0 fallbacks! */
            const uint32_t mt_now = rd32(g + A_MAT);
            { cd_args a = { 0, mt_now, 0, 0, 1, { sc } }; cd_call(s, g, fp, 0x56DE50u, E_7040, sub_427040, &a); }
            { cd_args a = { sc + 0x30u, sc, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DE60u, E_7090, sub_427090, &a); }
            { cd_args a = { 0, sc + 0x30u, 0, 0, 1, { 0 } }; cd_call(s, g, fp, 0x56DE69u, E_FE30, sub_41fe30, &a); }
            memset(g + sc, 0, 0x30);
            const uint32_t sc_f = rd32(g + 0x00E9923Cu);
            wr32(g + sc, sc_f); wr32(g + sc + 0x14u, sc_f);
            const uint32_t tr_f = rd32(g + 0x0165DFD4u);
            { cd_args a = { sc + 0x60u, 0, 0, 0, 3, { tr_f, tr_f, 0x3F800000u } }; cd_call(s, g, fp, 0x56DEDE, E_FF0, sub_426ff0, &a); }
            { cd_args a = { sc, sc + 0x30u, sc + 0x30u, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DEF0u, E_S40, sub_426e40, &a); }
            { cd_args a = { sc + 0x60u, sc + 0x30u, sc + 0x30u, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DEFFu, E_S40, sub_426e40, &a); }
            { cd_args a = { 0, sc + 0x30u, 0, 0, 1, { 0x39u } }; cd_call(s, g, fp, 0x56DF0Au, E_FE30, sub_41fe30, &a); }
        }
        cd_56d7c0_body(s, g, fp - 0x200u, fp - 0x500u, list, ebx);
    } else {
        { cd_args a = { 0, rd32(g + A_MAT), 0, 0, 1, { sc } }; cd_call(s, g, fp, 0x56DE50u, E_7040, sub_427040, &a); }
        { cd_args a = { sc + 0x30u, sc, 0, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DE60u, E_7090, sub_427090, &a); }
        { cd_args a = { 0, sc + 0x30u, 0, 0, 1, { 0 } }; cd_call(s, g, fp, 0x56DE69u, E_FE30, sub_41fe30, &a); }
        if (g[A_MD] & 4u) {
            memset(g + sc, 0, 0x30);
            const uint32_t sc_f = rd32(g + 0x00E9923Cu);
            wr32(g + sc, sc_f); wr32(g + sc + 0x14u, sc_f);
            const uint32_t tr_f = rd32(g + 0x0165DFD4u);
            { cd_args a = { sc + 0x60u, 0, 0, 0, 3, { tr_f, tr_f, 0x3F800000u } }; cd_call(s, g, fp, 0x56DEDE, E_FF0, sub_426ff0, &a); }
            { cd_args a = { sc, sc + 0x30u, sc + 0x30u, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DEF0u, E_S40, sub_426e40, &a); }
            { cd_args a = { sc + 0x60u, sc + 0x30u, sc + 0x30u, 0, 0, { 0 } }; cd_call(s, g, fp, 0x56DEFFu, E_S40, sub_426e40, &a); }
            { cd_args a = { 0, sc + 0x30u, 0, 0, 1, { 0x39u } }; cd_call(s, g, fp, 0x56DF0Au, E_FE30, sub_41fe30, &a); }
        }
        wr32(g + fp, 0x56DF2Eu); wr32(g + fp + 4u, list); wr32(g + fp + 8u, ebx); wr32(s + N_ESP, fp);
        cd_n_56d7c0(s, g);
    }
    *out_drawn = 1;
    return 1;
}
static int cd_56ddd0_body(u8 *s, u8 *g, uint32_t fp, uint32_t sc, uint32_t model) {
    int drawn = 0;
    return cd_56ddd0_core(s, g, fp, sc, model, &drawn);
}
static int cd_n_56ddd0(u8 *s, u8 *g) {
    const uint32_t esp0 = rd32(s + N_ESP), model = rd32(g + esp0 + 4u);
    if (!model) { wr32(s + N_EAX, 0); wr32(s + N_ESP, esp0 + 4u); return 1; }
    if (rd32(g + A_MODE) != 0) { mh.m_ddd0_fb++; return 0; }
    const cd_fr f = cd_enter(s);
    int drawn = 0;
    const int ok = cd_56ddd0_core(s, g, esp0 - 0x200u, esp0 - 0x400u, model, &drawn);
    if (!ok) { cd_leave(s, &f); return 0; }
    cd_leave(s, &f); wr32(s + N_EAX, (uint32_t)drawn);
    return 1;
}

/* ---- mesh path verify: the native (dry, logging callees) against the translated copy (dry), same rules as the tree walker's ---- */
static void cd_56e1e0_body(u8 *s, u8 *g, uint32_t fp, uint32_t model) {
    mh.m_e1e0++;
    wr32(g + A_TBL, 0);
    cd_56e0b0_body(s, g, fp - 0x200u);
    const int ddd0_ok = cd_56ddd0_body(s, g, fp - 0x200u, fp - 0x400u, model);
    if (!ddd0_ok) {
        cd_flush_cull(s, g, fp, 0x56E1F9u);
        cd_0b0_gen = 0u;
        wr32(g + fp, 0x56E1F9u); wr32(g + fp + 4u, model); wr32(s + N_ESP, fp);
        tsx_56ddd0(s, 0x56DDD0u, g);
    }
    if (!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && ddd0_ok) {
        cd_cull_pend = 1;
    } else {
        cd_args z = { 0, 0, 0, 0, 0, { 0 } };
        cd_call(s, g, fp, 0x56E20Au, E_440, sub_420440, &z);
    }
}
static void cd_n_56e1e0(u8 *s, u8 *g) {
    const cd_fr f = cd_enter(s); const uint32_t fp = f.esp0 - 0x200u, ret = rd32(g + f.esp0), model = rd32(g + f.esp0 + 4u);
    if (!cd_dry && sa2v_chao_dw == 14) {
        cd_56e1e0_body(s, g, fp, model);
        cd_leave(s, &f);
        (void)ret;
        return;
    }
    mh.m_e1e0++;
    wr32(g + A_TBL, 0);
    wr32(g + fp, 0x56E1EFu); wr32(s + N_ESP, fp); cd_n_56e0b0(s, g);
    wr32(g + fp, 0x56E1F9u); wr32(g + fp + 4u, model); wr32(s + N_ESP, fp);
    const int ddd0_ok = cd_n_56ddd0(s, g);
    if (!ddd0_ok) {
        cd_flush_cull(s, g, fp, 0x56E1F9u);
        wr32(g + fp, 0x56E1F9u); wr32(g + fp + 4u, model); wr32(s + N_ESP, fp);
        tsx_56ddd0(s, 0x56DDD0u, g);
    }
    if (!cd_dry && sa2v_chao_dw == 14 && cd_cull_depth > 0 && ddd0_ok) {
        cd_cull_pend = 1;
    } else {
        cd_args z = { 0, 0, 0, 0, 0, { 0 } };
        cd_call(s, g, fp, ret, E_440, sub_420440, &z);
    }
    cd_leave(s, &f);
}
static void cd_vmesh(u8 *s, u8 *g, int which) {
    cd_win w[20]; unsigned nw = cd_wins(g, w);
    w[nw].addr = 0x174F5D0u; w[nw++].len = 0xB0u; w[nw].addr = 0x1DBE560u; w[nw++].len = 8u;
    { const uint32_t A = rd32(g + 0x1A557BCu); if (A >= 0x10000u) { w[nw].addr = A + 0x2E0u; w[nw++].len = 0x60u; w[nw].addr = A + 0x5E0u; w[nw++].len = 0x20u; } }
    unsigned tot = 0; for (unsigned i = 0; i < nw; i++) tot += w[i].len;
    if (tot > CD_SNAP) { mh.v_skip++; return; }
    static const int rr[] = { N_EAX, N_ECX, N_EDX, N_EBX, N_ESI, N_EDI, N_EBP, N_ESP };
    uint32_t r0[8]; for (int i = 0; i < 8; i++) r0[i] = rd32(s + rr[i]);
    u8 argsv[CD_ARGS]; memcpy(argsv, g + r0[7], CD_ARGS);   /* the caller's frame: the translated copy updates its own argument slots */
    cd_save(g, w, nw, snapbuf[0]);
    ev_cur = 0; evn[0] = 0; cd_dry = 1; cd_cullctr = 0;
    if (mh.v_runs < 24) NATLOG("CHAODW MESH begin entry %d run %llu", which, (unsigned long long)mh.v_runs);
    int handled = 1;
    if (which == 0) cd_n_56e0b0(s, g); else if (which == 1) handled = cd_n_56ddd0(s, g); else if (which == 2) cd_n_56d7c0(s, g);
    else if (which == 3) cd_n_56d9f0(s, g); else if (which == 4) cd_n_56d470(s, g); else if (which == 5) cd_n_56d660(s, g); else if (which == 6) cd_n_56e3d0(s, g); else if (which == 7) cd_n_56e240(s, g); else if (which == 8) cd_n_56e550(s, g); else cd_n_41f4e0(s, g);
    cd_dry = 0;
    if (mh.v_runs < 24) NATLOG("CHAODW MESH native done events %u handled %d", evn[0], handled);
    if (!handled) { mh.v_skip++; cd_restore(g, w, nw, snapbuf[0]); for (int i = 0; i < 8; i++) wr32(s + rr[i], r0[i]); memcpy(g + r0[7], argsv, CD_ARGS); return; }
    uint32_t rA[8]; for (int i = 0; i < 8; i++) rA[i] = rd32(s + rr[i]);
    cd_save(g, w, nw, snapbuf[1]);
    cd_restore(g, w, nw, snapbuf[0]); for (int i = 0; i < 8; i++) wr32(s + rr[i], r0[i]);
    ev_cur = 1; evn[1] = 0; cd_dry = 1; cd_cullctr = 0;
    { static gfn *const cp[10] = { cdt_56e0b0, cdt_56ddd0, cdt_56d7c0, cdt_56d9f0, cdt_56d470, cdt_56d660, cdt_56e3d0, cdt_56e240, cdt_56e550, cdt_41f4e0 }; static const uint32_t va[10] = { 0x56E0B0u, 0x56DDD0u, 0x56D7C0u, 0x56D9F0u, 0x56D470u, 0x56D660u, 0x56E3D0u, 0x56E240u, 0x56E550u, 0x41F4E0u }; cp[which](s, va[which], g); }
    cd_dry = 0;
    uint32_t rB[8]; for (int i = 0; i < 8; i++) rB[i] = rd32(s + rr[i]);
    cd_save(g, w, nw, snapbuf[2]);
    cd_restore(g, w, nw, snapbuf[0]); for (int i = 0; i < 8; i++) wr32(s + rr[i], r0[i]);
    memcpy(g + r0[7], argsv, CD_ARGS);
    mh.v_runs++;
    if ((mh.v_runs & (mh.v_runs - 1)) == 0) NATLOG("CHAODW MESH verify runs %llu bad %llu skipped %llu (entry %d, native events %u)", (unsigned long long)mh.v_runs, (unsigned long long)mh.v_bad, (unsigned long long)mh.v_skip, which, evn[0]);
    int bad = 0;
    if (evn[0] != evn[1]) { bad = 1; if (mh.v_bad < 8) { char b_[400]; int o_ = snprintf(b_, sizeof b_, "CHAODW MESH EVENTS native %u copy %u (entry %d) ids n:", evn[0], evn[1], which); for (unsigned q = 0; q < evn[0] && q < 14; q++) o_ += snprintf(b_ + o_, sizeof b_ - (size_t)o_, " %02x", evs[0][q].id); o_ += snprintf(b_ + o_, sizeof b_ - (size_t)o_, " c:"); for (unsigned q = 0; q < evn[1] && q < 14; q++) o_ += snprintf(b_ + o_, sizeof b_ - (size_t)o_, " %02x", evs[1][q].id); NATLOG("%s", b_); } }
    else for (unsigned i = 0; i < evn[0] && !bad; i++) {
        const cd_ev *a = &evs[0][i], *b = &evs[1][i];
        if (a->id != b->id) { bad = 1; if (mh.v_bad < 8) NATLOG("CHAODW MESH EVENT %u native id %u copy id %u (entry %d)", i, a->id, b->id, which); break; }
        for (int k = 0; k < 11; k++) if (((evi[a->id].mask >> k & 1u) && a->v[k] != b->v[k]) || (k == 0 && (evi[a->id].mask & 0x800u) && memcmp(a->x, b->x, sizeof a->x))) { bad = 1; if (mh.v_bad < 8) { NATLOG("CHAODW MESH EVENT %u id %u field %d: native %08x copy %08x (entry %d)", i, a->id, k, a->v[k], b->v[k], which); if (a->id == E_41E0) NATLOG("  x native %08x %08x %08x %08x %08x %08x | copy %08x %08x %08x %08x %08x %08x", a->x[0], a->x[1], a->x[2], a->x[3], a->x[4], a->x[5], b->x[0], b->x[1], b->x[2], b->x[3], b->x[4], b->x[5]); } break; }
    }
    if (memcmp(snapbuf[1], snapbuf[2], tot)) { bad = 1; if (mh.v_bad < 8) for (unsigned i = 0, o = 0; i < nw; o += w[i].len, i++) if (memcmp(snapbuf[1] + o, snapbuf[2] + o, w[i].len)) NATLOG("CHAODW MESH WINDOW %08x+%x differs (entry %d)", w[i].addr, w[i].len, which); }
    for (int i = 3; i < 8; i++) if (rA[i] != rB[i]) { bad = 1; if (mh.v_bad < 8) NATLOG("CHAODW MESH REG %d native %08x copy %08x (entry %d)", i, rA[i], rB[i], which); }
    if (which == 1 && rA[0] != rB[0]) { bad = 1; if (mh.v_bad < 8) NATLOG("CHAODW MESH EAX native %08x copy %08x", rA[0], rB[0]); }
    mh.v_bad += (uint64_t)bad;
}
/* the exported entries (the translated callers reach these through the link) */
void *sub_56e0b0(void *state, uint32_t pc, void *memory) {
    if (!CD_M1() || pc != 0x56E0B0u) return tsx_56e0b0(state, pc, memory);
    if (sa2v_chao_dw == 6 || sa2v_chao_dw == 8) { cd_vmesh((u8 *)state, (u8 *)memory, 0); return tsx_56e0b0(state, pc, memory); }
    cd_n_56e0b0((u8 *)state, (u8 *)memory); return memory;
}
void *sub_56e1e0(void *state, uint32_t pc, void *memory) {
    if ((sa2v_chao_dw != 5 && sa2v_chao_dw != 7 && sa2v_chao_dw != 13 && sa2v_chao_dw != 14) || pc != 0x56E1E0u) return tsx_56e1e0(state, pc, memory);
    cd_n_56e1e0((u8 *)state, (u8 *)memory); return memory;
}
void *sub_56ddd0(void *state, uint32_t pc, void *memory) {
    if (!CD_M1() || pc != 0x56DDD0u) return tsx_56ddd0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (sa2v_chao_dw == 6 || sa2v_chao_dw == 8) { if (rd32(g + rd32(s + N_ESP) + 4u) && !rd32(g + A_MODE) && !(g[A_MD] & 4u)) cd_vmesh(s, g, 1); return tsx_56ddd0(state, pc, memory); }
    if (cd_n_56ddd0(s, g)) return memory;
    return tsx_56ddd0(state, pc, memory);
}
void *sub_56d7c0(void *state, uint32_t pc, void *memory) {
    if (!CD_M1() || pc != 0x56D7C0u) return tsx_56d7c0(state, pc, memory);
    if (sa2v_chao_dw == 6 || sa2v_chao_dw == 8) { cd_vmesh((u8 *)state, (u8 *)memory, 2); return tsx_56d7c0(state, pc, memory); }
    cd_n_56d7c0((u8 *)state, (u8 *)memory); return memory;
}
#define CD_MESH2_EXPORT(NAME, VA, WHICH, NATIVE) \
void *sub_##NAME(void *state, uint32_t pc, void *memory) { \
    if (!CD_M2() || pc != VA) return tsx_##NAME(state, pc, memory); \
    if (sa2v_chao_dw == 8) { cd_vmesh((u8 *)state, (u8 *)memory, WHICH); return tsx_##NAME(state, pc, memory); } \
    NATIVE((u8 *)state, (u8 *)memory); return memory; }
#define CD_MESH2_SAFE_EXPORT(NAME, VA, WHICH, NATIVE) \
void *sub_##NAME(void *state, uint32_t pc, void *memory) { \
    if ((!CD_M2() && sa2v_chao_dw != 14) || pc != VA) return tsx_##NAME(state, pc, memory); \
    if (sa2v_chao_dw == 8) { cd_vmesh((u8 *)state, (u8 *)memory, WHICH); return tsx_##NAME(state, pc, memory); } \
    NATIVE((u8 *)state, (u8 *)memory); return memory; }
CD_MESH2_EXPORT(56d9f0, 0x56D9F0u, 3, cd_n_56d9f0)
CD_MESH2_SAFE_EXPORT(56d470, 0x56D470u, 4, cd_n_56d470)
CD_MESH2_SAFE_EXPORT(56d660, 0x56D660u, 5, cd_n_56d660)
CD_MESH2_SAFE_EXPORT(56e3d0, 0x56E3D0u, 6, cd_n_56e3d0)
void *sub_56e550(void *state, uint32_t pc, void *memory) {
    if (sa2v_chao_dw < 9 || pc != 0x56E550u) return tsx_56e550(state, pc, memory);
    if (cd_550_combo(rd32((u8 *)state + N_EAX), rd32((u8 *)state + N_ECX)) < 0) { mh.m_e550_fb++; return tsx_56e550(state, pc, memory); }   /* a flag / type combination without a captured template */
    if (sa2v_chao_dw == 10) { cd_vmesh((u8 *)state, (u8 *)memory, 8); return tsx_56e550(state, pc, memory); }
    cd_n_56e550((u8 *)state, (u8 *)memory); return memory;
}
void *sub_41f4e0(void *state, uint32_t pc, void *memory) {   /* chao_dw 11 / 12 */
    if (sa2v_chao_dw < 11 || pc != 0x41F4E0u) return tsx_41f4e0(state, pc, memory);
    if (sa2v_chao_dw == 12) { cd_vmesh((u8 *)state, (u8 *)memory, 9); return tsx_41f4e0(state, pc, memory); }
    cd_n_41f4e0((u8 *)state, (u8 *)memory); return memory;
}
void *sub_56e240(void *state, uint32_t pc, void *memory) {   /* chao_dw 9 / 10 */
    if (sa2v_chao_dw < 9 || pc != 0x56E240u) return tsx_56e240(state, pc, memory);
    if (sa2v_chao_dw == 10) { cd_vmesh((u8 *)state, (u8 *)memory, 7); return tsx_56e240(state, pc, memory); }
    mh.m_e240++; cd_n_56e240((u8 *)state, (u8 *)memory); return memory;
}

/* ============================================================================ diag_chao_parade (TEST ONLY, run.cfg diag_chao_parade=1; needs diag_freeze=S) ============================================================================
 * From the freeze on, every Chao is placed at a fixed spot in front of the camera (a grid in the camera's ground-plane frame, 5 to 9 units out, rows overlapping in depth, alternating
 * profile / front view) and its animation time is offset per slot (different poses), by writing the Chao task data (position D+0x14..0x1C, yaw D+0x0C, animation time D+0xC8) before
 * 0x540B60 draws it. Nothing changes while the key is 0. The shadows, which read the same fields, follow. CHAOLOOK lines list the look fields of each Chao (age, kind, D2+0xD5..0xDB, colour). */
gfn tsx_540b60;
unsigned sa2v_diag_parade;
#if defined(__arm__)
extern unsigned sa2v_diag_freeze_s;   /* sa2v_cpu_sections.c */
#else
unsigned sa2v_diag_freeze_s;          /* host: env SA2V_DIAG_FREEZE (seconds of host time) */
#endif
uint64_t sa2v_plat_mono_us(void);
static struct { uint32_t task; uint32_t base_t; int have; uint32_t lastlog; } par[16]; static unsigned par_n;
static float f32r(const u8 *g, uint32_t a) { float f; memcpy(&f, g + a, 4); return f; }
static void f32w(u8 *g, uint32_t a, float f) { memcpy(g + a, &f, 4); }
#include <math.h>
static void cd_parade(u8 *g, uint32_t task) {
    if (!sa2v_diag_parade || !sa2v_diag_freeze_s) return;
    const uint64_t now = sa2v_plat_mono_us();
    if (now < (uint64_t)sa2v_diag_freeze_s * 1000000ull) return;
    unsigned i = 0; while (i < par_n && par[i].task != task) i++;
    if (i == par_n) { if (par_n >= 16) return; par[par_n].task = task; par[par_n].have = 0; par_n++; }
    const uint32_t D = rd32(g + task + 0x34u), D2 = rd32(g + D + 0x5Cu);
    if (D < 0x10000u) return;
    float cam[3], tgt[3];
    for (int k = 0; k < 3; k++) { cam[k] = f32r(g, 0x1DCFF0Cu + 4u * (uint32_t)k); tgt[k] = f32r(g, 0x1DCFF30u + 4u * (uint32_t)k); }
    float fx = tgt[0] - cam[0], fz = tgt[2] - cam[2]; const float fl = sqrtf(fx * fx + fz * fz);
    if (fl < 1e-3f) { fx = 0.0f; fz = 1.0f; } else { fx /= fl; fz /= fl; }
    const float rx = fz, rz = -fx;                                   /* the ground-plane right vector */
    const unsigned row = i / 4u, col = i % 4u;
    const float dist = 3.5f + 1.0f * (float)row + 0.3f * (float)col, side = ((float)col - 1.5f) * 1.2f + (row & 1u ? 0.6f : 0.0f);
    const float px = cam[0] + fx * dist + rx * side, pz = cam[2] + fz * dist + rz * side, py = tgt[1];
    f32w(g, D + 0x14u, px); f32w(g, D + 0x18u, py); f32w(g, D + 0x1Cu, pz);
    const float dx = cam[0] - px, dz = cam[2] - pz; float yaw = atan2f(dx, dz);   /* face the camera; odd slots turned by 90 degrees */
    int32_t bams = (int32_t)(yaw * (65536.0f / 6.28318530718f)) + ((i & 1u) ? 0x4000 : 0);
    wr32(g + D + 0x0Cu, (uint32_t)bams);
    if (!par[i].have) { par[i].base_t = rd32(g + D + 0xC8u); par[i].have = 1; }
    { const uint32_t tab = rd32(g + D + 0xD8u); const uint32_t cnt = tab >= 0x10000u ? rd32(g + tab + 4u) : 0u;
      if (cnt > 2u) { float t; memcpy(&t, &par[i].base_t, 4); t = fmodf(t + 7.0f * (float)i, (float)(cnt - 1u)); if (t < 0.0f) t = 0.0f; wr32(g + D + 0xC8u, 0); f32w(g, D + 0xC8u, t); } }
    { const uint32_t sec = (uint32_t)(now / 1000000ull);
      if (sec >= par[i].lastlog + 5u || par[i].lastlog == 0) {
          par[i].lastlog = sec;
          NATLOG("CHAOLOOK slot %u task %08x age %u kind %u look d5..db %u %u %u %u %u %u %u colour(D+3) %u | spot %.1f %.1f %.1f cam %.1f %.1f %.1f tgt %.1f %.1f %.1f motion keys %u",
                 i, task, g[D2 + 0x80u], g[D2 + 0xDDu], g[D2 + 0xD5u], g[D2 + 0xD6u], g[D2 + 0xD7u], g[D2 + 0xD8u], g[D2 + 0xD9u], g[D2 + 0xDAu], g[D2 + 0xDBu], g[D + 3u], px, py, pz,
                 cam[0], cam[1], cam[2], tgt[0], tgt[1], tgt[2], rd32(g + rd32(g + D + 0xD8u) + 4u)); } }
}
extern volatile uint32_t sa2v_nchao_inflight __attribute__((weak));
extern void sa2v_nchao_sync(void) __attribute__((weak));
static inline void cd_nchao_sync(void) {
    if (&sa2v_nchao_inflight && __builtin_expect(sa2v_nchao_inflight != 0u, 0) && &sa2v_nchao_sync) sa2v_nchao_sync();
}
void *sub_540b60(void *state, uint32_t pc, void *memory) {
    cd_nchao_sync();
    if (!sa2v_diag_parade || pc != 0x540B60u) return tsx_540b60(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cd_parade(g, rd32(g + rd32(s + N_ESP) + 4u));
    return tsx_540b60(state, pc, memory);
}

void sa2v_chaodw_dump(void (*out)(const char *));
#if !defined(__arm__)
static void cd_out_host(const char *l) { printf("%s\n", l); fflush(stdout); }
#endif
void *sub_53fcf0(void *state, uint32_t pc, void *memory) {
    cd_nchao_sync();
    if (!sa2v_chao_dw || pc != 0x53FCF0u) return tsx_53fcf0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; st.calls++;
#if !defined(__arm__)
    if ((st.calls & 2047u) == 0) sa2v_chaodw_dump(cd_out_host);
#endif
    if (sa2v_chao_dw == 2) { cd_verify(s, g); return tsx_53fcf0(state, pc, memory); }
    cd_native(s, g, 0);
    return memory;
}

void sa2v_chaodw_dump(void (*out)(const char *)) {
    if (!sa2v_chao_dw) return;
    char l[480];
    snprintf(l, sizeof l, "CHAODW key %d: calls %llu nodes %llu native %llu (%.1f%%) draws %llu | fallback nodes %llu (extra98 %llu ord10 %llu ord1 %llu ord23 %llu drawspecial %llu) | pose native %llu declined %llu verify ok %llu bad %llu | mesh: 56e1e0 %llu 56e0b0 %llu 56ddd0 %llu (original for effect modes %llu) 56d7c0 %llu chunks %llu strips %llu verify %llu bad %llu skipped %llu | 41f4e0 %llu | light/colour: 56e240 %llu 56e550 %llu (original for other combos %llu) | pass2+helpers: 56d9f0 %llu 56d470 %llu 56d660 %llu 56e3d0 %llu com %llu | verify runs %llu bad events %llu windows %llu regs %llu skipped %llu overflow %u",
        sa2v_chao_dw, (unsigned long long)st.calls, (unsigned long long)st.nodes, (unsigned long long)st.native_nodes, st.nodes ? 100.0 * (double)st.native_nodes / (double)st.nodes : 0.0, (unsigned long long)st.draws,
        (unsigned long long)st.fb_nodes, (unsigned long long)st.fb_reason[0], (unsigned long long)st.fb_reason[1], (unsigned long long)st.fb_reason[2], (unsigned long long)st.fb_reason[3], (unsigned long long)st.fb_reason[4],
        (unsigned long long)ps.pose_nat, (unsigned long long)ps.pose_decl, (unsigned long long)ps.pose_vok, (unsigned long long)ps.pose_vbad, (unsigned long long)mh.m_e1e0, (unsigned long long)mh.m_0b0, (unsigned long long)mh.m_ddd0, (unsigned long long)mh.m_ddd0_fb, (unsigned long long)mh.m_d7c0, (unsigned long long)mh.m_chunks, (unsigned long long)mh.m_strips, (unsigned long long)mh.v_runs, (unsigned long long)mh.v_bad, (unsigned long long)mh.v_skip, (unsigned long long)mh.m_f4e0, (unsigned long long)mh.m_e240, (unsigned long long)mh.m_e550, (unsigned long long)mh.m_e550_fb, (unsigned long long)m2.m_d9f0, (unsigned long long)m2.m_d470, (unsigned long long)m2.m_d660, (unsigned long long)m2.m_e3d0, (unsigned long long)m2.m_com, (unsigned long long)st.v_runs, (unsigned long long)st.v_bad_ev, (unsigned long long)st.v_bad_win, (unsigned long long)st.v_bad_reg, (unsigned long long)st.v_skip, ev_over);
    out(l);
}
#if !defined(__arm__)
static void cd_out(const char *l) { printf("%s\n", l); fflush(stdout); }
static void cd_dump_atexit(void) { sa2v_chaodw_dump(cd_out); }
__attribute__((constructor)) static void cd_init(void) { const char *e = getenv("SA2V_CHAO_DW"); if (e) sa2v_chao_dw = atoi(e); e = getenv("SA2V_CD_MUT"); if (e) cd_mut = atoi(e); e = getenv("SA2V_DIAG_PARADE"); if (e) sa2v_diag_parade = (unsigned)atoi(e); e = getenv("SA2V_DIAG_FREEZE"); if (e) sa2v_diag_freeze_s = (unsigned)atoi(e); atexit(cd_dump_atexit); }
#endif
