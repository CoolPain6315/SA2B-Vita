/* sa2v_packet_engine.h: the data structures and the hot loops of the Phase 2 Stage 2a mesh-set packets (helper H-A,
 * 2026-10-28; runtime/native/sa2v_packet.c, work/phase2/ha/RESULT.md). Pure C on a guest-memory base pointer: no runtime,
 * no front end, so runtime/tests/test_pkt_engine.c tests it alone.
 *
 * What a packet is here. The census (work/phase2/ha/CENSUS.md) found that 99 % of the land table's mesh sets do exactly
 * the same thing as in the previous display pass: same state-list entries and diffs, same handler path, same COM calls
 * with the same arguments and the same constant bytes. A packet is the recorded effect of one run of a mesh set through
 * the COM path (the native 0x42BED0 body of sa2v_chunkdraw.c, compiled a second time with recording accessors):
 *   - INPUTS: every guest byte range the run read before writing it (address, size, value), the seven entry registers,
 *     the x87 control word when a handler read it. Equal inputs = equal run (the native is a function of guest memory,
 *     registers and the run-time switches; the host-side caches it consults are exact, see sa2v_packet.c).
 *   - OPS, in program order: every guest write (address, size, value), every COM call (method, arguments: replayed with
 *     guest memory exactly as it was at that point of the run, so a constant upload reads the same bytes from the same
 *     address), and the node frame stamp (the one LIVE value: the current frame counter at replay).
 *   - the exit registers.
 * Use = compare every input (one compare each; any mismatch = rebuild through the COM path in the same call), then
 * replay the ops and set the exit registers. Guest addresses are keys and replay targets only (P1: nothing is read
 * THROUGH a recorded pointer: an input is re-read at its recorded address and compared).
 */
#ifndef SA2V_PACKET_ENGINE_H
#define SA2V_PACKET_ENGINE_H
#include <stdint.h>
#include <string.h>
#include "sa2v_packet.h"

#define PK_ADDR_MASK 0x0FFFFFFFu          /* guest addresses are < 0x10000000 (image, stacks, heap: runtime/imports/sa2v_rt.h) */
enum { PK_W1 = 1, PK_W2 = 2, PK_W4 = 4, PK_CALL = 8, PK_STAMP = 9, PK_COPY = 10, PK_CREAD = 11 };   /* op kind = a >> 28; inputs use 1 / 2 / 4;
                                                                                      * PK_COPY: v = the source address (4 bytes, live) */
typedef struct { uint32_t a, v; } pk_word;
/* one recorded COM call (the native's com(): `this`, vtable byte offset, arguments as pushed, its return address and
 * stack pointer for the dispatcher route, the method's fast-table coordinates for the direct route) */
typedef struct { uint32_t vo, self, ret, esp, target, oi; uint32_t a[6]; uint8_t n, type, slot, unlocked; } pk_call;

enum { PKR_NONE = 0, PKR_GUEST, PKR_METHOD, PKR_MERGE, PKR_OVERFLOW, PKR_ADDR, PKR_FAILED, PKR_NORT, PKR_N };
static const char *const pkr_name[PKR_N] = {"none", "guest callee", "COM method outside the packet set", "merged-buffer build",
                                            "record overflow", "address >= 0x10000000", "COM call failed", "no runtime"};

#ifndef PK_MAXIN
#define PK_MAXIN    768u
#define PK_MAXOPS   1536u
#define PK_ND_MAX   16u   /* ce60-mbake: node-table entries per whole-call record (MH needed > 8) */
#define PK_MAXCALLS 64u
#endif
#define PK_MAPN     4096u                 /* capture map: dword address -> bytes written / bytes recorded as input */

typedef struct pk {
    sa2v_pkt_valid v;                     /* the contract's validity block (sa2v_packet.h): V1 V2 V5 V6 compared directly,
                                           * V3 = hash of the input words (they are compared one by one), V7 = the node */
    uint32_t key, fb, rt_key, flags;      /* key = mesh-set address | pass; fb = 0x42BED0's frame base (stack addresses) */
    uint32_t nin, nops, ncalls, bytes;
    uint32_t retry;                       /* refused stub: the frame counter value from which a capture is tried again */
    uint32_t uses, built_frame, last_use, num;   /* num: the backend's pipe_cache (sa2v_pkt_record) */
    uint32_t rin[7], rout[7];             /* eax ecx edx ebx ebp esi edi at entry / exit */
    uint16_t cw; uint8_t has_cw, refused; /* refused: PKR_* (a stub: no ops, the set runs the COM path uncaptured) */
    pk_word *in, *ops; pk_call *calls;
} pk;

/* ----------------------------------------------------------------------------------------------- capture */
typedef struct { uint32_t key, gen; uint8_t w, r; } pkc_ent_t;   /* bytes written by the run / recorded as input (bit per byte) */
typedef struct {
    uint8_t *g;                           /* guest base: guest address A is g + A */
    uint32_t lo, hi;                      /* the guest window (accesses outside it are not guest memory: the register state) */
    int on, in_com, refused;
    uint32_t gen;
    pkc_ent_t map[PK_MAPN];
    pk_word in[PK_MAXIN];   uint32_t nin;
    pk_word ops[PK_MAXOPS]; uint32_t nops;
    pk_call calls[PK_MAXCALLS]; uint32_t ncalls;
    uint16_t cw; int has_cw;
    uint32_t nnd, nd_i[PK_ND_MAX], nd_sig[PK_ND_MAX];     /* ce60-mbake whole-call records: the chunkdraw node-table entries the call's draws came from (index, state word) */
    uint32_t cread_lo, cread_hi;          /* ce60-mbake whole-call records: every read in [lo, hi) is also an op PK_CREAD (v = the value read), in program order */
} pk_cap;

static inline void pkc_refuse(pk_cap *c, int why) { if (c->on && !c->refused) c->refused = why; }
static inline void pkc_begin(pk_cap *c, uint8_t *g, uint32_t lo, uint32_t hi) {
    c->g = g; c->lo = lo; c->hi = hi; c->on = 1; c->in_com = 0; c->refused = 0; c->nin = c->nops = c->ncalls = 0; c->has_cw = 0; c->nnd = 0;
    if (++c->gen == 0) { memset(c->map, 0, sizeof c->map); c->gen = 1; }
}
static inline int pkc_is_guest(const pk_cap *c, const uint8_t *p) {
    const uintptr_t off = (uintptr_t)(p - c->g);
    return off >= c->lo && off < c->hi;
}
static inline uint32_t pkc_slot(uint32_t dw) { return (dw * 2654435761u) >> 20; }   /* 12 bits */
/* the map entry of a dword address (taken when absent); NULL = full (the capture is refused) */
static inline pkc_ent_t *pkc_ent(pk_cap *c, uint32_t dw) {
    uint32_t i = pkc_slot(dw);
    for (unsigned t = 0; t < 64u; t++, i = (i + 1u) & (PK_MAPN - 1u)) {
        if (c->map[i].gen != c->gen) { c->map[i].gen = c->gen; c->map[i].key = dw; c->map[i].w = c->map[i].r = 0; return &c->map[i]; }
        if (c->map[i].key == dw) return &c->map[i];
    }
    return NULL;
}
static inline void pkc_add_in(pk_cap *c, uint32_t a, uint32_t n, uint32_t v) {
    if (c->nin >= PK_MAXIN) { pkc_refuse(c, PKR_OVERFLOW); return; }
    c->in[c->nin].a = a | (n << 28); c->in[c->nin].v = v; c->nin++;
}
/* a read of n (1, 2, 4) bytes at guest address a that returned v: an input unless every byte was written by this run
 * before (internal) or is already recorded */
static inline void pkc_add_op(pk_cap *c, uint32_t a, uint32_t v);
static inline void pkc_read(pk_cap *c, uint32_t a, uint32_t n, uint32_t v) {
    if (!c->on || c->refused) return;
    if (a > PK_ADDR_MASK - 4u) { pkc_refuse(c, PKR_ADDR); return; }
    if (__builtin_expect(c->cread_hi != 0u, 0) && a - c->cread_lo < c->cread_hi - c->cread_lo) pkc_add_op(c, a | ((uint32_t)PK_CREAD << 28), v);
    uint32_t wm = 0, rm = 0;              /* per byte of the read: written / already recorded */
    pkc_ent_t *e0 = pkc_ent(c, a >> 2), *e1 = ((a + n - 1u) >> 2) != (a >> 2) ? pkc_ent(c, (a >> 2) + 1u) : e0;
    if (!e0 || !e1) { pkc_refuse(c, PKR_OVERFLOW); return; }
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t b = a + i; pkc_ent_t *e = (b >> 2) == (a >> 2) ? e0 : e1; const uint8_t bit = (uint8_t)(1u << (b & 3u));
        if (e->w & bit) wm |= 1u << i;
        if (e->r & bit) rm |= 1u << i;
    }
    const uint32_t all = (1u << n) - 1u;
    if ((wm | rm) == all) return;                         /* internal or known */
    if (!wm && !rm) pkc_add_in(c, a, n, n == 4 ? v : n == 2 ? (v & 0xFFFFu) : (v & 0xFFu));
    else for (uint32_t i = 0; i < n; i++) if (!((wm | rm) >> i & 1u)) pkc_add_in(c, a + i, 1, (v >> (8u * i)) & 0xFFu);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t b = a + i; pkc_ent_t *e = (b >> 2) == (a >> 2) ? e0 : e1;
        if (!(wm >> i & 1u)) e->r |= (uint8_t)(1u << (b & 3u));
    }
}
static inline void pkc_mark_written(pk_cap *c, uint32_t a, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        pkc_ent_t *e = pkc_ent(c, (a + i) >> 2);
        if (!e) { pkc_refuse(c, PKR_OVERFLOW); return; }
        e->w |= (uint8_t)(1u << ((a + i) & 3u));
    }
}
static inline void pkc_add_op(pk_cap *c, uint32_t a, uint32_t v) {
    if (c->nops >= PK_MAXOPS) { pkc_refuse(c, PKR_OVERFLOW); return; }
    c->ops[c->nops].a = a; c->ops[c->nops].v = v; c->nops++;
}
static inline void pkc_write(pk_cap *c, uint32_t a, uint32_t n, uint32_t v) {
    if (!c->on || c->refused) return;
    if (a > PK_ADDR_MASK - 4u) { pkc_refuse(c, PKR_ADDR); return; }
    pkc_add_op(c, a | (n << 28), n == 4 ? v : n == 2 ? (v & 0xFFFFu) : (v & 0xFFu));
    pkc_mark_written(c, a, n);
}
/* a 4-byte copy dst <- src: when every source byte is external, a copy op (the replay re-reads the source live: a value
 * that only passes through, e.g. into dead frame slots); when some were written by this run, an ordinary write of v */
static inline void pkc_copy(pk_cap *c, uint32_t dst, uint32_t src, uint32_t v) {
    if (!c->on || c->refused) return;
    if (dst > PK_ADDR_MASK - 4u || src > PK_ADDR_MASK - 4u) { pkc_refuse(c, PKR_ADDR); return; }
    int any = 0;
    for (uint32_t i = 0; i < 4u; i++) { const pkc_ent_t *e = pkc_ent(c, (src + i) >> 2); if (!e) { pkc_refuse(c, PKR_OVERFLOW); return; } any |= e->w >> ((src + i) & 3u) & 1u; }
    if (any) { pkc_write(c, dst, 4, v); return; }
    pkc_add_op(c, dst | ((uint32_t)PK_COPY << 28), src);
    pkc_mark_written(c, dst, 4);
}
static inline void pkc_stamp(pk_cap *c, uint32_t a) {   /* guest a = node + 2Ch gets the live frame counter */
    if (!c->on || c->refused) return;
    if (a > PK_ADDR_MASK - 4u) { pkc_refuse(c, PKR_ADDR); return; }
    pkc_add_op(c, a | ((uint32_t)PK_STAMP << 28), 0);
    pkc_mark_written(c, a, 4);
}

/* ----------------------------------------------------------------------------------------------- use */
static inline uint32_t pk_rdn(const uint8_t *g, uint32_t a, uint32_t n) {
    if (n == 4) { uint32_t v; memcpy(&v, g + a, 4); return v; }
    if (n == 2) { uint16_t v; memcpy(&v, g + a, 2); return v; }
    return g[a];
}
/* -1 = every input holds; else the index of the first that does not */
static inline int pk_inputs_check(const uint8_t *g, const pk_word *in, uint32_t nin) {
    for (uint32_t i = 0; i < nin; i++) {
        const uint32_t a = in[i].a & PK_ADDR_MASK, n = in[i].a >> 28;
        if (pk_rdn(g, a, n) != in[i].v) return (int)i;
    }
    return -1;
}
/* replays write / stamp ops [from, to) (calls are the caller's: they need the runtime); returns the index it stopped at
 * (a call, or `to`) */
static inline uint32_t pk_replay_writes(uint8_t *g, const pk_word *ops, uint32_t from, uint32_t to, uint32_t frame_counter_addr) {
    uint32_t i = from;
    for (; i < to; i++) {
        const uint32_t a = ops[i].a & PK_ADDR_MASK, k = ops[i].a >> 28, v = ops[i].v;
        switch (k) {
        case PK_W4: memcpy(g + a, &v, 4); break;
        case PK_W1: g[a] = (uint8_t)v; break;
        case PK_W2: { const uint16_t h = (uint16_t)v; memcpy(g + a, &h, 2); break; }
        case PK_STAMP: memcpy(g + a, g + frame_counter_addr, 4); break;
        case PK_COPY: memmove(g + a, g + v, 4); break;
        default: return i;                 /* PK_CALL */
        }
    }
    return i;
}
/* dead stores, removed at build (exact): during a replay only the recorded calls (Set*ShaderConstantF reads its data
 * range) and the copy ops (their source) read guest memory, so a write whose every byte is written again later with no
 * such read in between can never be observed. Backwards over the ops: W = bytes written later and not read since. */
typedef struct { uint32_t key, gen; uint8_t m; } pk_dse_ent;
static inline pk_dse_ent *pk_dse_find(pk_dse_ent *t, uint32_t gen, uint32_t dw, int make) {
    uint32_t i = pkc_slot(dw);
    for (unsigned k = 0; k < 64u; k++, i = (i + 1u) & (PK_MAPN - 1u)) {
        if (t[i].gen != gen) { if (!make) return NULL; t[i].gen = gen; t[i].key = dw; t[i].m = 0; return &t[i]; }
        if (t[i].key == dw) return &t[i];
    }
    return NULL;
}
static inline void pk_dse_read(pk_dse_ent *t, uint32_t gen, uint32_t a, uint32_t n) {   /* bytes read here: earlier writes live */
    for (uint32_t b = a; b < a + n; b++) { pk_dse_ent *e = pk_dse_find(t, gen, b >> 2, 0); if (e) e->m &= (uint8_t)~(1u << (b & 3u)); }
}
static inline uint32_t pk_dse(pk_word *ops, uint32_t n, const pk_call *calls, pk_dse_ent *t, uint32_t gen) {
    uint8_t *keep = (uint8_t *)__builtin_alloca(n ? n : 1);
    for (uint32_t i = n; i-- > 0; ) {
        const uint32_t k = ops[i].a >> 28, a = ops[i].a & PK_ADDR_MASK;
        keep[i] = 1;
        if (k == PK_CREAD) continue;
        if (k == PK_CALL) {
            const pk_call *c = &calls[ops[i].v];
            if ((c->vo == 0x178u || c->vo == 0x1B4u) && c->n == 3u) pk_dse_read(t, gen, c->a[1], 16u * c->a[2]);
            continue;
        }
        const uint32_t sz = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u;    /* W4, STAMP, COPY write 4 bytes */
        int dead = 1; pk_dse_ent *e[2] = {NULL, NULL};
        for (uint32_t b = a; b < a + sz; b++) {
            pk_dse_ent *x = pk_dse_find(t, gen, b >> 2, 1);
            if (!x) return n;                                   /* table full: keep everything (no elimination) */
            if (!(x->m >> (b & 3u) & 1u)) dead = 0;
        }
        (void)e;
        if (dead) { keep[i] = 0; continue; }
        for (uint32_t b = a; b < a + sz; b++) pk_dse_find(t, gen, b >> 2, 1)->m |= (uint8_t)(1u << (b & 3u));
        if (k == PK_COPY) pk_dse_read(t, gen, ops[i].v, 4);     /* its source is read here (after its own write is accounted) */
    }
    uint32_t j = 0;
    for (uint32_t i = 0; i < n; i++) if (keep[i]) ops[j++] = ops[i];
    return j;
}
static inline uint32_t pk_hash_words(const pk_word *w, uint32_t n) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) { h = (h ^ w[i].a) * 16777619u; h = (h ^ w[i].v) * 16777619u; }
    return h;
}

/* ----------------------------------------------------------------------------------------------- table and arena */
#define PK_TAB_N   4096u                  /* slots of 2 ways (key = mesh-set address | pass) */
typedef struct {
    pk *tab[PK_TAB_N][2];
    uint8_t *arena; uint32_t arena_bytes, arena_used;
    uint32_t flushes;
} pk_store;
static inline uint32_t pk_tab_slot(uint32_t key) { return (((key >> 3) ^ (key >> 28) * 0x9E37u) * 2654435761u) >> 20; }   /* 12 bits */
static inline void pk_store_flush(pk_store *s) { memset(s->tab, 0, sizeof s->tab); s->arena_used = 0; s->flushes++; }
/* room for a packet of the given sizes; when the arena is full everything is dropped (a flush: the next uses rebuild) */
static inline pk *pk_alloc(pk_store *s, uint32_t nin, uint32_t nops, uint32_t ncalls) {
    const uint32_t need = (uint32_t)(sizeof(pk) + nin * sizeof(pk_word) + nops * sizeof(pk_word) + ncalls * sizeof(pk_call) + 15u) & ~15u;
    if (!s->arena || need > s->arena_bytes) return NULL;
    if (s->arena_used + need > s->arena_bytes) pk_store_flush(s);
    pk *p = (pk *)(void *)(s->arena + s->arena_used);
    s->arena_used += need;
    memset(p, 0, sizeof *p);
    p->in = (pk_word *)(void *)(p + 1); p->ops = p->in + nin; p->calls = (pk_call *)(void *)(p->ops + nops);
    p->nin = nin; p->nops = nops; p->ncalls = ncalls; p->bytes = need;
    return p;
}
/* a rebuild reuses the old packet's memory when the new one fits (no arena growth for the per-frame rebuilds) */
static inline pk *pk_alloc_reuse(pk_store *s, pk *old, uint32_t nin, uint32_t nops, uint32_t ncalls) {
    const uint32_t need = (uint32_t)(sizeof(pk) + nin * sizeof(pk_word) + nops * sizeof(pk_word) + ncalls * sizeof(pk_call) + 15u) & ~15u;
    if (!old || old->bytes < need) return pk_alloc(s, nin, nops, ncalls);
    const uint32_t have = old->bytes;
    memset(old, 0, sizeof *old);
    old->in = (pk_word *)(void *)(old + 1); old->ops = old->in + nin; old->calls = (pk_call *)(void *)(old->ops + nops);
    old->nin = nin; old->nops = nops; old->ncalls = ncalls; old->bytes = have;
    return old;
}
/* insert: replaces `old` (the packet of this key that failed its check) if it is in the slot, else an empty way, else
 * the less recently used one (two variants per key: a mesh set drawn twice per pass with different inputs) */
static inline void pk_insert(pk_store *s, pk *p, const pk *old) {
    pk **w = s->tab[pk_tab_slot(p->key)];
    int k = -1;
    if (old) for (int i = 0; i < 2; i++) if (w[i] == old) { k = i; break; }
    if (k < 0) for (int i = 0; i < 2; i++) if (!w[i]) { k = i; break; }
    if (k < 0) k = w[0]->last_use <= w[1]->last_use ? 0 : 1;
    w[k] = p;
}
#endif
