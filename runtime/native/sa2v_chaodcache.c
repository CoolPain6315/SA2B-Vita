/* sa2v_chaodcache.c: Chao display pose memo (run.cfg chao_dcache=, default 0; 1 = on, 2 = verify; chao-fps branch, 2026-11-05).
 *
 * What it removes (VERIFIED on the host, PERFORMANCE.md "chao-fps display pose"): the Chao display tree 0x53FCF0 calls 0x56EF80 once per node
 * (return address 0x53FD41) and so does the tick pose 0x56F5C0 (0x56F5FC). 0x56EF80 = the node's local transform: 0x56EA30 (keyframe interpolation
 * -> njTranslate 0x427470), 0x56ED40 (rotation keyframes -> njRotateZ/Y/X 0x427680 / 0x4275B0 / 0x4274E0), scale 0x426E40. It is a pure function of
 *   - the motion globals 0x1A276A8 (track cursor), AC (time), B0 (key count), B4 (second cursor), and when B4 != 0 also B8 / BC / C0 (blend),
 *   - the node words [0] (byte), 8 / C / 10, 14 / 18 / 1C, 20 / 24 / 28, 38 / 3C / 40 (+ the keyframe arrays the cursors point at: read-only motion data),
 *   - the x87 precision mode,
 * plus a fixed side effect on the globals (cursor += 0x10, 0x1A276C4 = cursor, B4 += 0x10 when non-zero). Host trace (mode 20 of tools/profile/chao_p0.c, 5 Chao):
 * every display call produced exactly the primitive-call list the last tick call of the same node produced (297,799 of 297,839, no difference), and
 * wherever the input words were equal the lists were equal (0 exceptions in 267,960).
 * So: on the LAST tick of a drawn frame ([0x1DEB510] + 1 >= [0x1DEB50C]) the pose call of 0x56EF80 records its primitive calls (translate args, rotation
 * angles, the scale block) in a memo keyed by the node; the display call builds the same input key and, when it matches, REPLAYS the recorded primitive
 * calls on its own matrix (the real natives, same arguments, same order = bit-identical matrix) instead of redoing the keyframe search and
 * interpolation. A key miss runs the original. Nothing else changes (the display still calls every other function).
 * chao_dcache=2 (verify): the replay runs first on a saved state, the state is restored and the original runs; matrix top, cursor globals and the
 * callee-saved registers are compared (counted in the CHAODC line).
 * Link: the Vita build wraps sub_56ef80, sub_56fc20 (in-pose flag), sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_426e40 (record hooks) with
 * ld --wrap; the host P0 build renames the originals (tools/profile/build_chao_dc.sh). */
#include "sa2v_relax.h"
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_chaodc.h"
#if defined(__arm__)
#  include "offsets_vita.h"
#  define DC_CW VITA_FPU_CW
#  define WRAPDEF(n) __wrap_##n
#  define REAL(n) __real_##n
#else
#  include "offsets_host.h"
#  define DC_CW HOST_FPU_CW
#  define WRAPDEF(n) n
#  define REAL_sub_56ef80 bpz_56ef80
#  define REAL_sub_56fc20 bpz_56fc20
#  define REAL_sub_427470 nat_427470
#  define REAL_sub_4274e0 nat_4274e0
#  define REAL_sub_4275b0 nat_4275b0
#  define REAL_sub_427680 nat_427680
#  define REAL_sub_426e40 nat_426e40
#  define REAL(n) REAL_##n
#endif
typedef void *(*dfn)(void *, uint32_t, void *);
void *REAL(sub_56ef80)(void *, uint32_t, void *);
void *REAL(sub_56fc20)(void *, uint32_t, void *);
void *REAL(sub_427470)(void *, uint32_t, void *);
void *REAL(sub_4274e0)(void *, uint32_t, void *);
void *REAL(sub_4275b0)(void *, uint32_t, void *);
void *REAL(sub_427680)(void *, uint32_t, void *);
void *REAL(sub_426e40)(void *, uint32_t, void *);

int sa2v_chao_dcache;                       /* run.cfg chao_dcache: 0 off, 1 on, 2 verify */
int sa2v_chao_dcache_line(char *b, int cap);
typedef uint8_t u8;
typedef struct {
    uint32_t node, nk, n; uint32_t key[DC_MAXK]; dc_op op[DC_NOPS];
    uint32_t cur_before, b4_before, valid;   /* cursor model check: after = before + 0x10, B4 after = before + (before ? 0x10 : 0) */
} dc_entry;
#define DC_NENT 2048
static dc_entry ent[DC_NENT];
static struct {
    uint64_t disp_calls, hits, miss_key, miss_nocache, rec_calls, rec_stored, rec_bad_model, rec_bad_prim, rec_overflow, v_ok, v_bad, v_skip;
    uint64_t v_bad_matrix, v_bad_glob, v_bad_regs;
} S;
#if defined(__arm__)
extern uint64_t sa2v_plat_mono_us(void);
static inline uint64_t dc_now(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#include <time.h>
static inline uint64_t dc_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
#endif
static uint64_t t_replay_ns, t_real_ns, t_n;   /* verify mode: replay vs original time per call */
static int in_pose, rec_on, rec_bad, rec_n; static dc_op rec_ops[DC_NOPS + 2]; static uint32_t rec_mat;

#define G_CUR 0x01A276A8u
#define G_TIME 0x01A276ACu
#define G_NKEY 0x01A276B0u
#define G_CUR2 0x01A276B4u
#define G_B8 0x01A276B8u
#define G_BC 0x01A276BCu
#define G_C0 0x01A276C0u
#define G_C4 0x01A276C4u
#define G_MAT 0x01A557FCu
#define DC_TICKS 0x01DEB50Cu
#define DC_TICK 0x01DEB510u

static unsigned build_key(const u8 *s, const u8 *g, uint32_t node, uint32_t *k) {
    unsigned n = 0;
    k[n++] = gc_rd32(g + G_CUR); k[n++] = gc_rd32(g + G_TIME); k[n++] = gc_rd32(g + G_NKEY);
    const uint32_t c2 = gc_rd32(g + G_CUR2); k[n++] = c2;
    if (c2) { k[n++] = gc_rd32(g + G_B8); k[n++] = gc_rd32(g + G_BC); k[n++] = gc_rd32(g + G_C0); }
    k[n++] = (uint32_t)gc_rd16(s + DC_CW) & 0x300u;
    k[n++] = g[node];
    for (uint32_t o = 8; o <= 0x10; o += 4) k[n++] = gc_rd32(g + node + o);
    for (uint32_t o = 0x14; o <= 0x28; o += 4) k[n++] = gc_rd32(g + node + o);   /* 14 18 1C 20 24 28 */
    for (uint32_t o = 0x38; o <= 0x40; o += 4) k[n++] = gc_rd32(g + node + o);
    return n;
}
static dc_entry *find(uint32_t node, int create) {
    unsigned h = (node >> 4) * 2654435761u >> 21 & (DC_NENT - 1), i;
    for (i = 0; i < 16; i++, h = (h + 1) & (DC_NENT - 1)) {
        dc_entry *e = &ent[h];
        if (e->node == node) return e;
        if (!e->node) { if (!create) return 0; e->node = node; return e; }
    }
    return create ? &ent[(node >> 4) & (DC_NENT - 1)] : 0;   /* full probe window: overwrite the home slot */
}


int sa2v_chaodc_want_record(const uint8_t *g) { return sa2v_chao_dcache && gc_rd32(g + DC_TICK) + 1u >= gc_rd32(g + DC_TICKS); }
void sa2v_chaodc_record(uint32_t node, const uint32_t *key, unsigned nk, const dc_op *ops, unsigned nops, uint32_t cur_before, uint32_t b4_before) {
    if (nk > DC_MAXK || nops > DC_NOPS) { S.rec_overflow++; return; }
    dc_entry *e = find(node, 1);
    e->node = node; e->nk = nk; memcpy(e->key, key, nk * 4u); e->n = nops; memcpy(e->op, ops, nops * sizeof(dc_op)); e->cur_before = cur_before; e->b4_before = b4_before; e->valid = 1;
    S.rec_calls++; S.rec_stored++;
}

/* ---- record hooks (the five primitives 0x56EF80's subtree calls on the matrix) ---- */
static void rec_prim(void *state, void *memory, uint32_t id) {
    const u8 *s = (const u8 *)state, *g = (const u8 *)memory;
    if (rec_n >= DC_NOPS) { rec_bad = 2; return; }
    dc_op *o = &rec_ops[rec_n++]; memset(o, 0, sizeof *o); o->id = (uint8_t)id;
    const uint32_t esp = gc_rd32(s + GC_ESP);
    if (id == 1) { if (gc_rd32(s + GC_EAX) != rec_mat) rec_bad = 1; for (int i = 0; i < 3; i++) o->a[i] = gc_rd32(g + esp + 4 + 4 * i); }
    else if (id >= 2 && id <= 4) { if (gc_rd32(s + GC_EBX) != rec_mat) rec_bad = 1; o->a[0] = gc_rd32(g + esp + 4); }
    else { if (gc_rd32(s + GC_EAX) != rec_mat || gc_rd32(s + GC_EDX) != rec_mat) rec_bad = 1; const uint32_t b = gc_rd32(s + GC_ECX); if (b < 0x400000u || b > 0x9F00000u) rec_bad = 1; else memcpy(o->blk, g + b, 48); }
}
#ifdef SA2V_DISP_PROF_BUILD   /* chao-diag: sa2v_dispcount.c (DTIME) wraps the same functions; the dcache record hooks (chao_dcache, rejected, off) are not reachable in this diagnostic build */
#  define WRAPDEF_DC(n) dcdiag_##n
#else
#  define WRAPDEF_DC(n) WRAPDEF(n)
#endif
#define PRIM(va, id) void *WRAPDEF_DC(sub_##va)(void *s, uint32_t pc, void *g) { if (rec_on) rec_prim(s, g, id); return REAL(sub_##va)(s, pc, g); }
PRIM(427470, 1)
PRIM(4274e0, 2)
PRIM(4275b0, 3)
PRIM(427680, 4)
PRIM(426e40, 5)
extern int sa2v_chao_walker;   /* sa2v_chaowalk.c: unified pose walker (run.cfg chao_walker=0|1|2|3) */
void *sa2v_chaowalk_56fc20(void *, uint32_t, void *, void *(*)(void *, uint32_t, void *));
extern int sa2v_ne_chao;   /* sa2v_nchao.inc (included by sa2v_chaowalk.c) */
void *sa2v_nchao_56fc20(void *, uint32_t, void *, void *(*)(void *, uint32_t, void *));
extern volatile uint32_t sa2v_cmfill_inflight __attribute__((weak));
extern void sa2v_cmfill_sync(void) __attribute__((weak));
#ifdef SA2V_TICKPROF   /* diagnostic build (sa2v_tickprof.c): the walker's time is timed from outside */
#include "sa2v_tickprof.h"
static void *sub_56fc20_body(void *state, uint32_t pc, void *memory) {
#else
void *WRAPDEF(sub_56fc20)(void *state, uint32_t pc, void *memory) {
#endif
    if (&sa2v_cmfill_inflight && __builtin_expect(sa2v_cmfill_inflight != 0u, 0) && &sa2v_cmfill_sync) sa2v_cmfill_sync();
    if (__builtin_expect(sa2v_relax_chao_pose > 1, 0) && sa2v_relax_chao_skip((const uint8_t *)memory, gc_rd32((const uint8_t *)memory + gc_rd32((const uint8_t *)state + GC_ESP) + 4u))) {
        gc_wr32((uint8_t *)state + GC_ESP, gc_rd32((const uint8_t *)state + GC_ESP) + 4u);   /* ret (cdecl, the task is [ESP+4]) */
        return memory;
    }
    if (__builtin_expect(sa2v_ne_chao, 0)) { void *r_ = sa2v_nchao_56fc20(state, pc, memory, REAL(sub_56fc20)); if (r_) return r_; }   /* native Chao pose engine (ne_chao; NULL = declined, go on) */
    if (sa2v_chao_walker) return sa2v_chaowalk_56fc20(state, pc, memory, REAL(sub_56fc20));
    if (!sa2v_chao_dcache) return REAL(sub_56fc20)(state, pc, memory);
    in_pose++; void *r = REAL(sub_56fc20)(state, pc, memory); in_pose--; return r;
}
#ifdef SA2V_TICKPROF
void *WRAPDEF(sub_56fc20)(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_tickprof, 0)) return sa2v_tp_walk(sub_56fc20_body, state, pc, memory);
    return sub_56fc20_body(state, pc, memory);
}
#endif

/* ---- replay ---- */
static void replay(void *state, void *memory, const dc_entry *e, uint32_t esp0) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t mat = gc_rd32(g + G_MAT);
    const uint32_t sv_ebx = gc_rd32(s + GC_EBX), sv_esi = gc_rd32(s + GC_ESI), sv_edi = gc_rd32(s + GC_EDI), sv_ebp = gc_rd32(s + GC_EBP);   /* the original preserves these */
    const uint32_t esp = (esp0 - 0x40u) & ~0xFu, scratch = esp0 - 0x100u;
    for (uint32_t i = 0; i < e->n; i++) {
        const dc_op *o = &e->op[i];
        gc_wr32(g + esp, 0);   /* return address slot */
        gc_wr32(s + GC_ESP, esp);
        switch (o->id) {
        case 1: gc_wr32(s + GC_EAX, mat); for (int k = 0; k < 3; k++) gc_wr32(g + esp + 4 + 4 * k, o->a[k]); REAL(sub_427470)(state, 0x427470u, memory); break;
        case 2: gc_wr32(s + GC_EBX, mat); gc_wr32(g + esp + 4, o->a[0]); REAL(sub_4274e0)(state, 0x4274E0u, memory); break;
        case 3: gc_wr32(s + GC_EBX, mat); gc_wr32(g + esp + 4, o->a[0]); REAL(sub_4275b0)(state, 0x4275B0u, memory); break;
        case 4: gc_wr32(s + GC_EBX, mat); gc_wr32(g + esp + 4, o->a[0]); REAL(sub_427680)(state, 0x427680u, memory); break;
        default: memcpy(g + scratch, o->blk, 48); gc_wr32(s + GC_EAX, mat); gc_wr32(s + GC_EDX, mat); gc_wr32(s + GC_ECX, scratch); REAL(sub_426e40)(state, 0x426E40u, memory); break;
        }
    }
    const uint32_t cur = gc_rd32(g + G_CUR) + 0x10u, c2 = gc_rd32(g + G_CUR2);
    gc_wr32(g + G_C4, cur); gc_wr32(g + G_CUR, cur); if (c2) gc_wr32(g + G_CUR2, c2 + 0x10u);
    gc_wr32(s + GC_EBX, sv_ebx); gc_wr32(s + GC_ESI, sv_esi); gc_wr32(s + GC_EDI, sv_edi); gc_wr32(s + GC_EBP, sv_ebp);
    gc_wr32(s + GC_ESP, esp0 + 4u);
}

void *WRAPDEF_DC(sub_56ef80)(void *state, uint32_t pc, void *memory) {
    if (!sa2v_chao_dcache) return REAL(sub_56ef80)(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = gc_rd32(s + GC_ESP), ret = gc_rd32(g + esp0), node = gc_rd32(s + GC_EAX);
    if (in_pose) {   /* a tick call: record on the last tick of the frame only */
        if (gc_rd32(g + DC_TICK) + 1u < gc_rd32(g + DC_TICKS)) return REAL(sub_56ef80)(state, pc, memory);
        uint32_t k[DC_MAXK]; const unsigned nk = build_key(s, g, node, k);
        const uint32_t cur0 = gc_rd32(g + G_CUR), c20 = gc_rd32(g + G_CUR2);
        const uint32_t ebx = gc_rd32(s + GC_EBX), esi = gc_rd32(s + GC_ESI), edi = gc_rd32(s + GC_EDI), ebp = gc_rd32(s + GC_EBP);
        rec_n = 0; rec_bad = 0; rec_mat = gc_rd32(g + G_MAT); rec_on = 1;
        void *r = REAL(sub_56ef80)(state, pc, memory);
        rec_on = 0; S.rec_calls++;
        if (rec_bad) { if (rec_bad == 2) S.rec_overflow++; else S.rec_bad_prim++; return r; }
        const uint32_t cur1 = gc_rd32(g + G_CUR), c21 = gc_rd32(g + G_CUR2);
        if (cur1 != cur0 + 0x10u || gc_rd32(g + G_C4) != cur1 || c21 != c20 + (c20 ? 0x10u : 0u) || gc_rd32(s + GC_EBX) != ebx || gc_rd32(s + GC_ESI) != esi
            || gc_rd32(s + GC_EDI) != edi || gc_rd32(s + GC_EBP) != ebp || gc_rd32(s + GC_ESP) != esp0 + 4u) { S.rec_bad_model++; return r; }
        dc_entry *e = find(node, 1);
        e->node = node; e->nk = nk; memcpy(e->key, k, nk * 4); e->n = (uint32_t)rec_n; memcpy(e->op, rec_ops, rec_n * sizeof(dc_op)); e->valid = 1; S.rec_stored++;
        return r;
    }
    if (ret != 0x53FD41u) return REAL(sub_56ef80)(state, pc, memory);
    S.disp_calls++;
#if !defined(__arm__)
    if ((S.disp_calls & 8191u) == 0) { char b[600]; if (sa2v_chao_dcache_line(b, sizeof b)) fprintf(stderr, "%s\n", b); }
#endif
    dc_entry *e = find(node, 0);
    if (!e || !e->valid) { S.miss_nocache++; return REAL(sub_56ef80)(state, pc, memory); }
    uint32_t k[DC_MAXK]; const unsigned nk = build_key(s, g, node, k);
    if (nk != e->nk || memcmp(k, e->key, nk * 4)) { S.miss_key++; return REAL(sub_56ef80)(state, pc, memory); }
    if (sa2v_chao_dcache == 2) {   /* verify: replay on a saved state, restore, original, compare */
        uint32_t sv_regs[8], mat_sv[12], glob_sv[8]; static const int rr[] = {GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP};
        static u8 stack_sv[0x140]; static uint16_t sw_sv; static u8 st_sv[8 * 16];
        for (int i = 0; i < 8; i++) sv_regs[i] = gc_rd32(s + rr[i]);
        const uint32_t mat = gc_rd32(g + G_MAT); memcpy(mat_sv, g + mat, 48);
        for (int i = 0; i < 8; i++) glob_sv[i] = gc_rd32(g + G_CUR + 4u * (uint32_t)i);
        memcpy(stack_sv, g + esp0 - 0x140u, 0x140); (void)sw_sv; (void)st_sv;
        const uint64_t tv0 = dc_now();
        replay(state, memory, e, esp0);
        const uint64_t tv1 = dc_now();
        uint32_t r_regs[8], r_mat[12], r_glob[8];
        for (int i = 0; i < 8; i++) r_regs[i] = gc_rd32(s + rr[i]);
        memcpy(r_mat, g + mat, 48); for (int i = 0; i < 8; i++) r_glob[i] = gc_rd32(g + G_CUR + 4u * (uint32_t)i);
        for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], sv_regs[i]);
        memcpy(g + mat, mat_sv, 48); for (int i = 0; i < 8; i++) gc_wr32(g + G_CUR + 4u * (uint32_t)i, glob_sv[i]);
        memcpy(g + esp0 - 0x140u, stack_sv, 0x140);
        const uint64_t tv2 = dc_now();
        void *r = REAL(sub_56ef80)(state, pc, memory);
        const uint64_t tv3 = dc_now(); t_replay_ns += tv1 - tv0; t_real_ns += tv3 - tv2; t_n++;
        const int bm = memcmp(r_mat, g + mat, 48) != 0; int bg = 0, br = 0;
        for (int i = 0; i < 8; i++) if (r_glob[i] != gc_rd32(g + G_CUR + 4u * (uint32_t)i)) bg = 1;
        for (int i = 3; i < 8; i++) if (r_regs[i] != gc_rd32(s + rr[i])) br = 1;   /* EBX ESI EDI EBP ESP */
        S.v_bad_matrix += (uint64_t)bm; S.v_bad_glob += (uint64_t)bg; S.v_bad_regs += (uint64_t)br;
        if (bm | bg | br) S.v_bad++; else S.v_ok++;
        S.hits++;
        return r;
    }
    replay(state, memory, e, esp0);
    S.hits++;
    return memory;
}

int sa2v_chao_dcache_line(char *b, int cap) {
    if (!sa2v_chao_dcache && !S.disp_calls) return 0;
    return snprintf(b, (size_t)cap, "CHAODC mode %d display calls %llu hits %llu (%.1f%%) miss: key %llu nocache %llu | recorded %llu of %llu tick calls (bad prim %llu, bad model %llu, overflow %llu) | verify ok %llu bad %llu (matrix %llu globals %llu regs %llu) | per call: replay %.2f us, original %.2f us (%llu timed)",
        sa2v_chao_dcache, (unsigned long long)S.disp_calls, (unsigned long long)S.hits, S.disp_calls ? 100.0 * (double)S.hits / (double)S.disp_calls : 0.0,
        (unsigned long long)S.miss_key, (unsigned long long)S.miss_nocache, (unsigned long long)S.rec_stored, (unsigned long long)S.rec_calls,
        (unsigned long long)S.rec_bad_prim, (unsigned long long)S.rec_bad_model, (unsigned long long)S.rec_overflow, (unsigned long long)S.v_ok, (unsigned long long)S.v_bad,
        (unsigned long long)S.v_bad_matrix, (unsigned long long)S.v_bad_glob, (unsigned long long)S.v_bad_regs, t_n ? (double)t_replay_ns / 1e3 / (double)t_n : 0.0, t_n ? (double)t_real_ns / 1e3 / (double)t_n : 0.0, (unsigned long long)t_n);
}

#if defined(__arm__)
/* neon24: Chao World font atlas dirty-skip (Black Market Shopping 16 -> 60 FPS!).
 * 0x5441C0 (alMsgFontSetString) unconditionally calls 0x41FCD0 on every string rebuild (6x/frame in Black Market),
 * locking [0x1A25A48] (1024x256 A8R8G8B8 = 1 MB), copying 576 KB from 0x1A5D208..0x1AED208 via 192 row memcpys,
 * and uploading 1 MB to GXM — even when zero glyphs changed. The ONLY writers to 0x1A5D208 in the entire binary
 * are 0x543A30 (init/clear) and 0x543BD0 (rasterize 24x24 glyph). Track their generation + texture handle [0x1A25A48]. */
void *__real_sub_41fcd0(void *state, uint32_t pc, void *memory);
void *__real_sub_543bd0(void *state, uint32_t pc, void *memory);
void *__real_sub_543a30(void *state, uint32_t pc, void *memory);
static uint32_t g_bmf_gen = 1u, g_bmf_last_gen, g_bmf_last_tex;
static uint64_t g_bmf_calls, g_bmf_skipped, g_bmf_uploads;
void *__wrap_sub_543a30(void *state, uint32_t pc, void *memory) {
    g_bmf_gen++; g_bmf_last_tex = 0u;
    return __real_sub_543a30(state, pc, memory);
}
void *__wrap_sub_543bd0(void *state, uint32_t pc, void *memory) {
    g_bmf_gen++;
    return __real_sub_543bd0(state, pc, memory);
}
void *__wrap_sub_41fcd0(void *state, uint32_t pc, void *memory) {
    const uint32_t tex = gc_rd32((const uint8_t *)memory + 0x01A25A48u);
    g_bmf_calls++;
    if (__builtin_expect(tex != 0u && tex == g_bmf_last_tex && g_bmf_gen == g_bmf_last_gen, 1)) {
        g_bmf_skipped++;
        return gc_return(state, memory, 0u);
    }
    const uint32_t gen = g_bmf_gen;
    g_bmf_uploads++;
    void *r = __real_sub_41fcd0(state, pc, memory);
    if (tex != 0u && gc_rd32((const uint8_t *)memory + 0x01A25A48u) == tex && g_bmf_gen == gen) {
        g_bmf_last_tex = tex; g_bmf_last_gen = gen;
    }
    return r;
}
#endif

void sa2v_chao_dcache_dump(void (*sink)(const char *)) {
    char b[700];
    if (sink && sa2v_chao_dcache_line(b, sizeof b)) sink(b);
#if defined(__arm__)
    if (sink && g_bmf_calls) {
        snprintf(b, sizeof b, "CHAOFONT 41fcd0: calls %llu skipped %llu uploaded %llu (gen %u)",
            (unsigned long long)g_bmf_calls, (unsigned long long)g_bmf_skipped, (unsigned long long)g_bmf_uploads, g_bmf_gen);
        sink(b);
    }
#endif
}   /* CHAODC line (app log) */
#if !defined(__arm__)
#include <stdlib.h>
static void dc_atexit(void) { char b[600]; if (sa2v_chao_dcache_line(b, sizeof b)) fprintf(stderr, "%s\n", b); }
__attribute__((constructor)) static void dc_env(void) { const char *e = getenv("SA2V_CHAO_DCACHE"); if (e) sa2v_chao_dcache = atoi(e); atexit(dc_atexit); }
/* host: a periodic line from the display root hook is not available here; the exit line (and the one every 2000 display calls below) is enough */
void sa2v_chaodc_tick_report(void) { static unsigned n; if (++n % 2000 == 0) { char b[600]; if (sa2v_chao_dcache_line(b, sizeof b)) fprintf(stderr, "%s\n", b); } }
#endif
