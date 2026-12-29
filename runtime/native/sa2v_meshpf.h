/* sa2v_meshpf.h: software prefetch for the land-mesh polygon walks (branch shnext, 2026-11-16; PERFORMANCE.md "shnext").
 *
 * Why (VERIFIED, Vita pt5 PC samples evidence/ov-20261112/pf5-sh, tools/ov/ov_prof_insn.py): Security Hall's largest main-thread
 * function is 0x48C290 (4.35 % of core 0, ~1.7 ms per drawn frame), 89 % of it in fastnat's polygon pre-test scan, and ~65 % of
 * the scan's samples sit on the first use of the two node loads (+18h, +1Ch): the scan waits for memory. Host chain census
 * (SA2V_FN_CHAIN=1, sa2v_fastnat.h; SH 8/5, 1,500 frames): ~915 distinct polygon nodes per tick (~58 KB, more than the 32 KB L1),
 * each visited ~2x a tick; nodes are 64-byte records, all at address 30h mod 40h, and 70 % of the next pointers are node - 40h
 * (the rest mostly node - 0C0h .. - 3C0h or a jump up): a chain walks DOWN a contiguous array.
 *
 * What: while a walk visits node v, prefetch the 64-byte records below v down to v - D * 40h (each record once per walk: a
 * frontier pointer), two cache lines per record (v and v + 20h; with the 30h alignment those are the lines holding +00h..+2Fh,
 * and v + 30h..+3Fh is the next-higher record's first line, already fetched). A jump outside the window restarts it at the new
 * node. Prefetch has no architectural effect (ARMv7 PLD and x86 PREFETCH never fault, never change memory, registers or flags),
 * so the walks compute exactly what they computed before; only timing can change.
 *
 * Keys: run.cfg mesh_pf= (host env SA2V_MESH_PF), bits: 1 prefetch, 2 coverage counters (MESHPF line: nodes visited, visited
 * nodes that were inside an earlier prefetch window, record prefetches issued, window restarts), 4 chain record (below). 0 off
 * (default); useful values 1, 3, 5, 7.
 * mesh_pf_d= (SA2V_MESH_PF_D): records ahead, 1..16 (default 4). Live A/B: ab_live=mesh_pf=0/1/5 and mesh_pf_d. Host mutant
 * SA2V_MESHPF_MUT=1 (proof only, compiled out on ARM): the fastnat scan cuts a chain after 8 polygons when the 8th node was
 * prefetched, to show the A/B hashes see this path. Memory: 24 bytes of counters + 16.6 KB chain record (.bss). Walks: the 0x48C290
 * fastnat scan (sa2v_fastnat.h), 0x48C5E0's f48_run and the coll_memo digest walk (sa2v_native_logic2.c). */
#ifndef SA2V_MESHPF_H
#define SA2V_MESHPF_H
#include <stdint.h>
#include <stdio.h>
__attribute__((weak)) int sa2v_mesh_pf;
__attribute__((weak)) int sa2v_mesh_pf_d = 4;
__attribute__((weak)) int sa2v_meshpf_mut;
__attribute__((weak)) uint32_t sa2v_mpf_stat[4];   /* nodes visited, covered, records prefetched, restarts (mode 2 only) */
typedef struct { uint32_t f, top, span; int mode; } mpf_t;
static inline __attribute__((always_inline)) void mpf_init(mpf_t *p, uint32_t v) {
    int d = sa2v_mesh_pf_d; if (d < 1) d = 1; if (d > 16) d = 16;
    p->mode = sa2v_mesh_pf; p->span = (uint32_t)d * 0x40u; p->f = v; p->top = v;
}
/* call before the walk reads node v (any guest address; nothing is read here) */
static inline __attribute__((always_inline)) uint32_t mpf_node(const uint8_t *g, mpf_t *p, uint32_t v) {
    uint32_t cov = 0;
    if (v > p->top || v < p->f) { p->f = p->top = v; if (p->mode & 2) sa2v_mpf_stat[3]++; }
    else if (v != p->top) cov = 1;
    const uint32_t lo = v - p->span;
    uint32_t f = p->f, n = 0;
    while ((int32_t)(f - lo) > 0) {
        f -= 0x40u; n++;
        __builtin_prefetch(g + f, 0, 3);
        __builtin_prefetch(g + f + 0x20u, 0, 3);
    }
    p->f = f;
    if (p->mode & 2) { sa2v_mpf_stat[0]++; sa2v_mpf_stat[1] += cov; sa2v_mpf_stat[2] += n; }
    return cov;
}
/* mesh_pf bit 2 (values 5 / 7; all three walks, keyed by the start node): chain record. A scan's node addresses are recorded per start node (64 slots
 * x 64 nodes, 16.6 KB); the next scan from the same start prefetches the recorded nodes D ahead while it stays in sync (node i ==
 * record[i]); out of sync (or no record) it uses the window above. Host census: 61-72 % of scans repeat the last chain from
 * their start exactly. The record is only ever used as prefetch addresses. */
#define MPR_SLOTS 64u
#define MPR_LEN 64u
__attribute__((weak)) uint32_t sa2v_mpr_key[MPR_SLOTS];
__attribute__((weak)) uint8_t sa2v_mpr_len[MPR_SLOTS];
__attribute__((weak)) uint32_t sa2v_mpr_ad[MPR_SLOTS][MPR_LEN];
__attribute__((weak)) uint32_t sa2v_mpr_stat[2];   /* nodes handled by the record, of them covered (mode bit 1 only) */
typedef struct { uint32_t *ad; uint32_t len, rp, w, slot; } mpr_t;
static inline __attribute__((always_inline)) void mpr_begin(mpr_t *r, uint32_t start) {
    const uint32_t sl = (start * 0x9E3779B1u) >> 26;
    r->slot = sl; r->ad = sa2v_mpr_ad[sl]; r->rp = 1; r->w = 0;
    if (sa2v_mpr_key[sl] == start) r->len = sa2v_mpr_len[sl]; else { sa2v_mpr_key[sl] = start; r->len = 0; }
}
/* node i of the scan is v (before it is read); 1 = the record prefetched for it, 0 = use the window */
static inline __attribute__((always_inline)) int mpr_node(const uint8_t *g, mpr_t *r, const mpf_t *p, uint32_t i, uint32_t v) {
    const int sync = i < r->len && r->ad[i] == v;
    if (i < MPR_LEN) { r->ad[i] = v; r->w = i + 1; }
    if (!sync) { r->len = 0; return 0; }
    const uint32_t ahead = i + (p->span >> 6);
    const uint32_t c = i < r->rp && i, rp0 = r->rp;
    while (r->rp <= ahead && r->rp < r->len) {
        const uint32_t a = r->ad[r->rp++];
        __builtin_prefetch(g + a, 0, 3);
        __builtin_prefetch(g + a + 0x20u, 0, 3);
    }
    if (p->mode & 2) { sa2v_mpr_stat[0]++; sa2v_mpr_stat[1] += c; sa2v_mpf_stat[0]++; sa2v_mpf_stat[1] += c; sa2v_mpf_stat[2] += r->rp - rp0; }
    return 1;
}
static inline __attribute__((always_inline)) void mpr_end(const mpr_t *r) { sa2v_mpr_len[r->slot] = (uint8_t)r->w; }
__attribute__((weak)) void sa2v_meshpf_dump(void (*out)(const char *)) {
    if (!sa2v_mesh_pf) return;
    char b[200];
    const uint32_t *s = sa2v_mpf_stat;
    snprintf(b, sizeof b, "MESHPF mode %d d %d mut %d | nodes %u covered %u (%.1f %%) records prefetched %u (%.2f per node) restarts %u",
             sa2v_mesh_pf, sa2v_mesh_pf_d, sa2v_meshpf_mut, (unsigned)s[0], (unsigned)s[1], s[0] ? 100.0 * s[1] / s[0] : 0.0,
             (unsigned)s[2], s[0] ? (double)s[2] / s[0] : 0.0, (unsigned)s[3]);
    out(b);
    if (sa2v_mesh_pf & 4) {
        snprintf(b, sizeof b, "MESHPF record: nodes %u covered %u (%.1f %%)", (unsigned)sa2v_mpr_stat[0], (unsigned)sa2v_mpr_stat[1],
                 sa2v_mpr_stat[0] ? 100.0 * sa2v_mpr_stat[1] / sa2v_mpr_stat[0] : 0.0);
        out(b);
    }
}
#endif
