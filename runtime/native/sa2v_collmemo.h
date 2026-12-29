/* ce40_memo (branch coll-cache, 2026-10-30): exact memo of the polygon FRAME block of the land query 0x48CE40
 * (native body_48ce40, sa2v_native_ninja2.c). run.cfg ce40_memo= (main.c) / host env SA2V_CE40_MEMO: 0 = unchanged
 * (one predicted branch per polygon), 1 = memo, 2 = verify (on every hit run the original block too and compare; the
 * CE40MEMO line counts mismatches). Live-switchable 0 <-> 1 (ab_live key ce40_memo): the table is a pure function memo
 * (every input is in the key), so it never needs invalidation.
 *
 * The block 0x48CFE7..0x48D18F (single entry, no exits but the fall-through: checked from the native's gotos) builds the
 * polygon frame: normal 0x48AF70 (Q, e1, e2 at 0x194A20C/18/24 -> [esp+24h..30h)), its length (_CIsqrt 0x8290A0),
 * normalise 0x77F3A0, the near-axis / flip tests, acos 0x86BF10 and atan2 0x859B6A through _ftol 0x8287C0 to two Ninja
 * angles, then the matrix at the stack top ([0x1A557FC], identity from 0x7ACDE0 just before) rotated by 0x4274E0 and
 * 0x4275B0. It reads no probe data (the probe enters with the four 0x426D50 transforms right after the block). Census
 * (host, City Escape boarding, tools/collcache): 95-98 % of the frames built repeat a frame built before with the same
 * key, 87-97 % within the same or the previous tick; the block is 35-51 % of Sonic's 0x48CE40 host time.
 *
 * Key (all inputs): esp, the matrix pointer mp and its 0x30 bytes, Q/e1/e2 (0x194A20C..0x194A230), [0x15F706C], the
 * state CW, the native's SW (swbase | TOP, C1 included: natives such as the sine lookup hand a status word composed from
 * it back in EAX) and all 32 x87 flag bytes (N_CW - 32: C0/C1/C2/C3 at 1/3/5/7, sticky PE..IE at 9..19). The condition
 * bytes are inputs too: a translated FNSTSW composes SW from them before any compare rewrote C1 (found by verify: a
 * poisoning attempt that treated them as outputs changed the result). Their variants of one frame share a 4-way set.
 * Verify mode checks every replayed field. Read-only image data
 * (constants 0x8AF004/0x905658/0x905760/0x905768/0x904DD0/0x904E00, the sine tables 0x8AAF88..0x8B0F88) is not keyed.
 * The x87 stack is empty at both ends (every CALL there passes 0 values); ebx/edi/ebp are not written by the block and
 * are callee-saved in every callee.
 * Replayed on a hit (the block's complete live write set, from its stores and the callees'): [esp-4] (the pushed rotation
 * argument), [esp+0Ch], [esp+14h..1Ch), [esp+24h..30h), the matrix top (0x30 bytes, wholesale: its old content is
 * keyed), CW and the 32 flag bytes (wholesale: keyed), swbase, fl_z/fl_s, EAX/ECX/EDX/ESI, ESP = esp - 4.
 * Not replayed (dead): the guest stack below esp - 4 (callee frames), the x87 register slots (stack empty: every later
 * read is preceded by a push), the state's register copies (the next CALL rewrites them).
 * Insert rule: only frames whose outputs show no CRT error path (angles != 80000000h = _ftol of a NaN, normal finite),
 * so a skipped acos can never have owed an errno write. atan2 (0x48D139) is reached only past the |nz| / |nx| >= [0x15F706C]
 * tests (0x48D094..0x48D0C4) or with a unit normal whose ny lies between the flip and up limits, so never with (0, 0).
 * Threads: 0x48CE40 is reached only from translated game logic (main thread); no native calls it. */
#ifndef SA2V_CE40MEMO_H
#define SA2V_CE40MEMO_H
#include <stdio.h>
#if !defined(__arm__)
#include <stdlib.h>
#endif
int sa2v_ce40_memo;   /* included once, by sa2v_native_ninja2.c */
#define CM_N 128      /* neon2: 128 entries (~35 KB vs 143 KB) keeps active polygon frames in L1D; DL has only ~238 unique frames in 200 s */
#define CM_WAYS 4
#define CM_SWF (N_CW - 32)
typedef struct {
    uint32_t esp, mp, k15, cw, sw, qe[9], mtx[12], swf[8];   /* sw = swbase | TOP; swf = the x87 flag bytes (N_CW - 32) as 8 dwords */
    uint32_t mtx_id;                                         /* 1 when mtx is the exact standard 3x4 identity matrix */
} cm_key;
typedef struct {
    cm_key k; uint32_t valid;
    uint32_t eax, ecx, edx, esi, swbase; int fl_z, fl_s;
    uint32_t stk[7];   /* [esp-4], [esp+0Ch], [esp+14h], [esp+18h], [esp+24h], [esp+28h], [esp+2Ch] */
    uint32_t mtx[12]; uint16_t cw; uint32_t swf[8];
} cm_ent;
static cm_ent cm_tab[CM_N];
static cm_key cm_pk;                          /* the key of the pending (recording) frame */
static uint32_t cm_pebx, cm_pedi, cm_pebp;     /* verify: the callee-saved registers at the block entry */
static uint8_t cm_way[CM_N / CM_WAYS];   /* round-robin victim per set */
uint32_t cm_n_pre, cm_n_hit, cm_n_ins, cm_n_rej, cm_n_ver, cm_n_mism, cm_n_mbits;
static const int cm_stk_off[7] = {-4, 0xc, 0x14, 0x18, 0x24, 0x28, 0x2c};
static inline __attribute__((always_inline)) uint32_t cm_is_id(const u8 *m) {
    return ((rd32(m + 0) ^ 0x3F800000u) | rd32(m + 4) | rd32(m + 8) | rd32(m + 12) |
            rd32(m + 16) | (rd32(m + 20) ^ 0x3F800000u) | rd32(m + 24) | rd32(m + 28) |
            rd32(m + 32) | rd32(m + 36) | (rd32(m + 40) ^ 0x3F800000u) | rd32(m + 44)) == 0u;
}
static inline __attribute__((always_inline)) uint32_t cm_idx(const cm_key *k) {
    uint32_t h = (k->mp * 0x9E3779B1u ^ k->esp) + k->sw;
    for (int i = 0; i < 9; i++) h = (h ^ k->qe[i]) * 0x85EBCA77u;
    return ((h ^ (h >> 15)) & (CM_N / CM_WAYS - 1)) * CM_WAYS;   /* first way of the set (the flag variants of one frame share it) */
}
int sa2v_ce40_fast = 1;
uint32_t cm_n_dis;
static inline __attribute__((always_inline)) void cm_fill(cm_key *k, const u8 *s, const u8 *g, uint32_t esp, uint32_t mp, uint32_t sw) {
    k->esp = esp; k->mp = mp; k->k15 = rd32(g + 0x15f706cu); k->cw = rd16z(s + N_CW); k->sw = sw;
    memcpy(k->qe, g + 0x194a20cu, 36); memcpy(k->mtx, g + mp, 48); memcpy(k->swf, s + CM_SWF, 32);
    k->mtx_id = cm_is_id(g + mp);
}
static inline __attribute__((always_inline)) int cm_same(const cm_ent *e, const u8 *g, uint32_t esp, uint32_t mp, uint32_t k15, uint32_t cw, uint32_t sw, const uint32_t *qe, uint32_t is_id, const uint32_t *swf) {
    if (e->k.esp != esp || e->k.mp != mp || e->k.k15 != k15 || e->k.cw != cw || e->k.sw != sw || e->k.mtx_id != is_id) return 0;
    uint32_t d = 0;
    for (int i = 1; i < 9; i++) d |= e->k.qe[i] ^ qe[i];
    if (d) return 0;
    for (int i = 0; i < 8; i++) d |= e->k.swf[i] ^ swf[i];
    if (d) return 0;
    if (!is_id) { for (int i = 0; i < 12; i++) d |= e->k.mtx[i] ^ rd32(g + mp + 4u * (uint32_t)i); }
    return !d;
}
static __attribute__((noinline, hot)) int cm_pre(u8 *s, const u8 *g, uint32_t esp, uint32_t sw, uint32_t ebx, uint32_t edi, uint32_t ebp, cm_ent **pe) {
    const uint32_t mp = rd32(g + 0x1a557fcu);
    if (!mp) return 0;
    cm_key *k = &cm_pk;
    cm_n_pre++;
#if !defined(__arm__)
    if (!(cm_n_pre & 8191)) { void cm_host_line(void); cm_host_line(); }   /* the harness ends with _exit: periodic lines */
    static int chk = -1; if (chk < 0) chk = getenv("SA2V_CM_CHECK") != NULL;
#else
    const int chk = 0;
#endif
    cm_pebx = ebx; cm_pedi = edi; cm_pebp = ebp;
    if (sa2v_ce40_fast) {
        uint32_t qe[9], swf[8];
        for (int i = 0; i < 9; i++) qe[i] = rd32(g + 0x194a20cu + 4u * (uint32_t)i);
        for (int i = 0; i < 8; i++) swf[i] = rd32(s + CM_SWF + 4u * (uint32_t)i);
        const uint32_t k15 = rd32(g + 0x15f706cu), cw = rd16z(s + N_CW);
        const uint32_t is_id = (sa2v_ce40_memo == 1 && !chk) ? 1u : cm_is_id(g + mp);
        uint32_t h = (mp * 0x9E3779B1u ^ esp) + sw;
        for (int i = 0; i < 9; i++) h = (h ^ qe[i]) * 0x85EBCA77u;
        const uint32_t set = ((h ^ (h >> 15)) & (CM_N / CM_WAYS - 1)) * CM_WAYS;
        cm_ent *hit = NULL;
        for (int w = 0; w < CM_WAYS; w++) { cm_ent *e = &cm_tab[set + w]; if (e->valid && e->k.qe[0] == qe[0] && cm_same(e, g, esp, mp, k15, cw, sw, qe, is_id, swf)) { hit = e; break; } }
        if (__builtin_expect(sa2v_ce40_memo == 2 || chk || !hit, 0)) {
            cm_fill(k, s, g, esp, mp, sw);
            if (sa2v_ce40_memo == 2 || chk) {   /* the old decision on the same inputs */
                cm_ent *old = NULL; const uint32_t set2 = cm_idx(k);
                for (int w = 0; w < CM_WAYS; w++) { cm_ent *e = &cm_tab[set2 + w]; if (e->valid && e->k.qe[0] == k->qe[0] && !memcmp(&e->k, k, sizeof *k)) { old = e; break; } }
                if (old != hit || set2 != set) cm_n_dis++;
            }
        }
        if (hit) { *pe = hit; cm_n_hit++; return sa2v_ce40_memo == 2 ? 2 : 1; }
        *pe = &cm_tab[set + (cm_way[set / CM_WAYS]++ & (CM_WAYS - 1))];
        return 3;
    }
    cm_fill(k, s, g, esp, mp, sw);
    const uint32_t set = cm_idx(k);
    for (int w = 0; w < CM_WAYS; w++) { cm_ent *e = &cm_tab[set + w];
        if (e->valid && e->k.qe[0] == k->qe[0] && !memcmp(&e->k, k, sizeof *k)) { *pe = e; cm_n_hit++; return sa2v_ce40_memo == 2 ? 2 : 1; } }
    *pe = &cm_tab[set + (cm_way[set / CM_WAYS]++ & (CM_WAYS - 1))];   /* the victim the record will fill */
    return 3;
}
/* mode 1 hit: the memory part of the replay (registers: by the macro) */
static inline __attribute__((always_inline)) void cm_replay(u8 *s, u8 *g, const cm_ent *e) {
    const uint32_t esp = e->k.esp;
    wr32(g + esp - 4u, e->stk[0]); wr32(g + esp + 0xcu, e->stk[1]); wr32(g + esp + 0x14u, e->stk[2]); wr32(g + esp + 0x18u, e->stk[3]);
    wr32(g + esp + 0x24u, e->stk[4]); wr32(g + esp + 0x28u, e->stk[5]); wr32(g + esp + 0x2cu, e->stk[6]);
    memcpy(g + e->k.mp, e->mtx, 48);
    memcpy(s + N_CW, &e->cw, 2);
    memcpy(s + CM_SWF, e->swf, 32);
#if !defined(__arm__)
    /* host-only mutants (env SA2V_CM_MUTANT, for the proof): 1 = leave the rotated matrix unreplayed, 2 = leave the normal
     * [esp+24h..30h) unreplayed, 3 = replay the second angle [esp+0Ch] off by one */
    static int mut = -1; if (mut < 0) { const char *m = getenv("SA2V_CM_MUTANT"); mut = m ? atoi(m) : 0; }
    if (mut == 1) memset(g + e->k.mp, 0, 48);
    if (mut == 2) for (int i = 4; i < 7; i++) wr32(g + (uint32_t)(esp + cm_stk_off[i]), 0);
    if (mut == 3) wr32(g + (uint32_t)(esp + 0xc), e->stk[1] + 1);
#endif
}
/* after 0x4275B0 returned (0x48D18F): record (pend 3) or compare (pend 2) */
static __attribute__((noinline)) void cm_post(u8 *s, const u8 *g, int pend, cm_ent *e, uint32_t eax, uint32_t ecx, uint32_t edx, uint32_t esi,
                                              uint32_t ebx, uint32_t edi, uint32_t ebp, uint32_t esp, uint32_t swbase, int fl_z, int fl_s) {
    const cm_key *k = &cm_pk; cm_ent o;
    o.eax = eax; o.ecx = ecx; o.edx = edx; o.esi = esi; o.swbase = swbase; o.fl_z = fl_z; o.fl_s = fl_s;
    for (int i = 0; i < 7; i++) o.stk[i] = rd32(g + (uint32_t)(k->esp + cm_stk_off[i]));
    memcpy(o.mtx, g + k->mp, 48); o.cw = rd16z(s + N_CW); memcpy(o.swf, s + CM_SWF, 32);
    if (pend == 2) {   /* verify: the replay's prediction from e and this entry's pass-through state, against the original */
        unsigned b = 0;
        if (o.eax != e->eax || o.ecx != e->ecx || o.edx != e->edx || o.esi != e->esi) b |= 1;
        if (ebx != cm_pebx || edi != cm_pedi || ebp != cm_pebp || esp != k->esp - 4u) b |= 2;
        const uint32_t psw = e->swbase;
        if (o.swbase != psw || o.fl_z != e->fl_z || o.fl_s != e->fl_s) b |= 4;
        if (memcmp(o.stk, e->stk, sizeof o.stk)) b |= 8;
        if (memcmp(o.mtx, e->mtx, 48)) b |= 16;
        if (o.cw != e->cw || memcmp(o.swf, e->swf, 32)) b |= 32;
        cm_n_ver++; if (b) { cm_n_mism++; cm_n_mbits |= b; }
#if !defined(__arm__)
        static int np; if (b && np < 20) { np++; fprintf(stderr, "CE40MEMO mismatch bits %x eax %x/%x ecx %x/%x edx %x/%x esi %x/%x sw %x/%x esp %x\n", b, o.eax, e->eax, o.ecx, e->ecx, o.edx, e->edx, o.esi, e->esi, o.swbase, psw, k->esp); }
#endif
        if (!b) return;
    }
    if (esp != k->esp - 4u || o.esi == 0x80000000u || o.stk[1] == 0x80000000u) { cm_n_rej++; return; }
    for (int i = 4; i < 7; i++) if ((o.stk[i] & 0x7F800000u) == 0x7F800000u) { cm_n_rej++; return; }
    o.k = *k; o.valid = 1; *e = o; cm_n_ins++;
}
#define CM_DECL int cm_pend = 0; cm_ent *cm_e = 0;
#define CM_PRE_48CE40 \
    if (__builtin_expect(sa2v_ce40_memo != 0, 0)) { \
        cm_pend = cm_pre(s, g, esp, swbase | (top0 << 11), ebx, edi, ebp, &cm_e); \
        if (cm_pend == 1) { \
            cm_replay(s, g, cm_e); cm_pend = 0; \
            eax = cm_e->eax; ecx = cm_e->ecx; edx = cm_e->edx; esi = cm_e->esi; esp -= 4u; \
            swbase = cm_e->swbase; fl_z = cm_e->fl_z; fl_s = cm_e->fl_s; \
            goto L_cm_48d18f; \
        } \
    }
#define CM_POST_48CE40 \
    if (__builtin_expect(cm_pend != 0, 0)) { \
        cm_post(s, g, cm_pend, cm_e, eax, ecx, edx, esi, ebx, edi, ebp, esp, swbase, fl_z, fl_s); cm_pend = 0; \
    } \
    L_cm_48d18f: ;
void sa2v_ce40memo_line(char *b, int n) {
    snprintf(b, (size_t)n, "CE40MEMO mode %d frames %u hit %u (%.1f %%) ins %u rej %u verify %u mism %u bits %x | ce40_fast %d lookup disagree %u",
             sa2v_ce40_memo, cm_n_pre, cm_n_hit, cm_n_pre ? 100.0 * cm_n_hit / cm_n_pre : 0.0, cm_n_ins, cm_n_rej, cm_n_ver, cm_n_mism, cm_n_mbits, sa2v_ce40_fast, cm_n_dis);
}
#if !defined(__arm__)
#include <stdlib.h>
void cm_host_line(void) { char b[256]; sa2v_ce40memo_line(b, sizeof b); fprintf(stderr, "%s\n", b); }
static void cm_host_exit(void) { if (sa2v_ce40_memo || cm_n_pre) { char b[256]; sa2v_ce40memo_line(b, sizeof b); fprintf(stderr, "%s\n", b); } }
__attribute__((constructor)) static void cm_host_init(void) { const char *e = getenv("SA2V_CE40_MEMO"); if (e) sa2v_ce40_memo = atoi(e); e = getenv("SA2V_CE40_FAST"); if (e) sa2v_ce40_fast = atoi(e); atexit(cm_host_exit); }
#endif
#endif
