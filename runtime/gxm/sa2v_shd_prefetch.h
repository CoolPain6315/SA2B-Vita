/* shd_prefetch: shader-cache files the render thread will read after the first Present, read into RAM beforehand by a
 * low-priority background thread. Portable C (no Vita calls): the backend (sa2v_gfx_gxm.c) and the host test
 * (test_shd_prefetch.c) supply the raw file reader.
 *
 * Exactness: a hit returns a fresh copy of the bytes the background thread read (same layout as read_file: memalign 16,
 * one extra 0 byte, *size = bytes), or "absent" when the open failed then. Programs are created by the same code in the
 * same order; only where the bytes come from changes. Any miss (not listed, not read yet, invalidated) falls back to the
 * synchronous read. write_file() invalidates the entry first, so a file the backend writes (a compiled .gxp, a .bad
 * marker) is never served stale.
 *
 * Entry states: 0 pending (thread has not read it yet), 1 ready, 2 absent (open failed), 3 stale (invalidated).
 * Threads: the table (paths) is built by the prefetch thread before `published` is set; afterwards only `st`/`data`/`size`
 * change, through CAS on `st`, so lookups need no lock. */
#ifndef SA2V_SHD_PREFETCH_H
#define SA2V_SHD_PREFETCH_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifndef SPF_ALLOC16                     /* host tests (macOS has no memalign) define their own */
#include <malloc.h>
#define SPF_ALLOC16(n) memalign(16, (n))
#endif

#define SPF_PATH 160
typedef struct { volatile int st; uint32_t hash; unsigned size; uint8_t *data; char path[SPF_PATH]; } spf_ent;
typedef struct {
    spf_ent *e; int cap, n;            /* open-addressing table (cap = power of two >= 2n) */
    int *order; volatile int published;
    /* thread side */
    volatile uint32_t ready, absent, bytes, us; volatile int done;
    /* lookup side (any thread but the prefetch thread) */
    volatile uint32_t hits, hit_absent, late, stale, unlisted, early, hit_us;
} spf_tab;

static inline uint32_t spf_hash(const char *s) { uint32_t h = 2166136261u; while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; } return h ? h : 1u; }
static inline int spf_init(spf_tab *t, int expect) {
    int cap = 64; while (cap < 2 * expect) cap <<= 1;
    t->e = calloc((size_t)cap, sizeof *t->e); t->order = calloc((size_t)cap, sizeof *t->order);
    if (!t->e || !t->order) { free(t->e); free(t->order); t->e = NULL; t->order = NULL; return -1; }
    t->cap = cap; t->n = 0;
    return 0;
}
static inline spf_ent *spf_find(spf_tab *t, const char *path) {
    if (!t->e) return NULL;
    const uint32_t h = spf_hash(path);
    for (int i = (int)(h & (uint32_t)(t->cap - 1)), k = 0; k < t->cap; k++, i = (i + 1) & (t->cap - 1)) {
        spf_ent *e = &t->e[i];
        if (!e->hash) return NULL;
        if (e->hash == h && !strcmp(e->path, path)) return e;
    }
    return NULL;
}
/* before publishing only (one thread). 1 added, 0 duplicate / too long, -1 full */
static inline int spf_add(spf_tab *t, const char *path) {
    if (strlen(path) >= SPF_PATH) return 0;
    if (spf_find(t, path)) return 0;
    if (2 * (t->n + 1) > t->cap) return -1;
    const uint32_t h = spf_hash(path);
    int i = (int)(h & (uint32_t)(t->cap - 1));
    while (t->e[i].hash) i = (i + 1) & (t->cap - 1);
    t->e[i].hash = h; strcpy(t->e[i].path, path); t->e[i].st = 0;
    t->order[t->n++] = i;
    return 1;
}
static inline void spf_publish(spf_tab *t) { __sync_synchronize(); t->published = 1; }

/* the prefetch thread's body after publishing: read every entry in list order (first-use order). `rd` = the raw reader
 * (read_file's bytes, no accounting): returns the buffer or NULL (absent). `now` = microsecond clock (may be NULL). */
typedef uint8_t *(*spf_read_fn)(const char *path, unsigned *size);
/* spf_fill_gate (final1205c, 2026-12-05): called before each file; the Vita sets it so the prefetch reads only while the game's own
 * file I/O is idle. A 587-file list read at boot tripled every game open/read (opens 10.8 -> 37 ms, City Escape playable 20 -> 80 s,
 * Vita A/B stepH-final1205b-hr0-ce vs -shd0-ce). NULL = no gate (host tests). Served bytes are unchanged: a file not yet read is read
 * synchronously by read_file as before. */
static void (*spf_fill_gate)(void);
static inline void spf_fill(spf_tab *t, spf_read_fn rd, uint32_t (*now)(void)) {
    const uint32_t t0 = now ? now() : 0;
    for (int k = 0; k < t->n; k++) {
        spf_ent *e = &t->e[t->order[k]];
        if (e->st != 0) continue;                       /* invalidated before we got to it */
        if (spf_fill_gate) { spf_fill_gate(); if (e->st != 0) continue; }
        unsigned sz = 0;
        uint8_t *b = rd(e->path, &sz);
        e->data = b; e->size = b ? sz : 0;
        __sync_synchronize();
        if (!__sync_bool_compare_and_swap(&e->st, 0, b ? 1 : 2)) { e->data = NULL; free(b); continue; }   /* invalidated meanwhile */
        if (b) { t->ready++; t->bytes += sz; } else t->absent++;
    }
    if (now) t->us = now() - t0;
    __sync_synchronize();
    t->done = 1;
}

/* lookup (read_file). 1 = served: *out = copy (or NULL = the file was absent), *size set; 0 = miss (read it synchronously).
 * *listed (may be NULL) = 1 when the path is in the table (late or stale), so the caller learns only unlisted paths. */
static inline int spf_take(spf_tab *t, const char *path, uint8_t **out, unsigned *size, int *listed) {
    if (listed) *listed = 0;
    if (!t->published) { t->early++; return 0; }
    spf_ent *e = spf_find(t, path);
    if (!e) { t->unlisted++; return 0; }
    if (listed) *listed = 1;
    const int st = e->st;
    __sync_synchronize();
    if (st == 0) { t->late++; return 0; }
    if (st == 3) { t->stale++; return 0; }
    if (st == 2) { t->hit_absent++; *out = NULL; return 1; }
    uint8_t *b = SPF_ALLOC16((size_t)e->size + 1);
    if (!b) return 0;
    memcpy(b, e->data, e->size); b[e->size] = 0;
    if (size) *size = e->size;
    *out = b; t->hits++;
    return 1;
}
/* write_file: never serve the old bytes (or the old absence) of a file that is about to change */
static inline void spf_invalidate(spf_tab *t, const char *path) {
    if (!t->published) return;
    spf_ent *e = spf_find(t, path);
    if (!e) return;
    for (;;) {
        const int st = e->st;
        if (st == 3) return;
        if (__sync_bool_compare_and_swap(&e->st, st, 3)) return;   /* the buffer stays allocated: a reader may be copying it */
    }
}
/* the list file: one name per line, relative to the cache directory; joined as "<dir>/<name>". Returns entries added. */
static inline int spf_add_list(spf_tab *t, const char *dir, char *txt) {
    int added = 0;
    for (char *line = txt; line && *line;) {
        char *eol = strchr(line, '\n'); if (eol) *eol = 0;
        size_t L = strlen(line); while (L && (line[L - 1] == '\r' || line[L - 1] == ' ')) line[--L] = 0;
        if (L && !strchr(line, '/')) {
            char p[SPF_PATH + 8];
            if (strlen(dir) + 1 + L < SPF_PATH) { strcpy(p, dir); strcat(p, "/"); strcat(p, line); if (spf_add(t, p) > 0) added++; }
        }
        if (!eol) break;
        line = eol + 1;
    }
    return added;
}

/* shd_bundle (pt1205j, 2026-12-05): the prefetch list's files in ONE card file (<cache>/shd_bundle.bin), so a boot reads ~1 MB in one
 * go instead of opening ~590 small files. Why: on Vita 1 each open costs ~75-130 ms, so the per-file prefetch took 68-150 s
 * (stepH-final1205b/i-ce) and, with shd_prefetch=0 (final1205j), the render thread itself opened 153-258 files during play
 * (GXMIO 3.0 s inside one 3.3 s window at the City Escape first turn in Jast's playtest log) = the in-stage stutters.
 * Exactness: an entry holds the bytes (or the absence) a raw read returned when the bundle was written; the file on the card only
 * changes through write_file, which bumps spf_inval_seq for a listed path and removes the bundle (Vita glue), so a stale bundle
 * is never read again. Entries are applied only to listed paths still pending (st 0), exactly as if the fill thread had read
 * them. Layout (little-endian, no padding): u32 magic "SPB1", u32 count, then count x { u32 name_len, u32 size
 * (0xFFFFFFFF = absent), name (no 0), size data bytes }. */
#define SPB_MAGIC 0x31425053u
#define SPB_ABSENT 0xFFFFFFFFu
static volatile uint32_t spf_inval_seq;            /* bumped by write_file for a listed path (any thread) */
static inline uint32_t spb_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void spb_wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
/* apply a bundle read into `buf` (the caller keeps buf alive for the whole run: ready entries point into it). Returns entries
 * applied, -1 = bad header or truncated (entries applied before the bad one stay: each is exact on its own). */
static inline int spf_bundle_apply(spf_tab *t, const char *dir, uint8_t *buf, unsigned n) {
    if (!buf || n < 8 || spb_rd32(buf) != SPB_MAGIC) return -1;
    const uint32_t cnt = spb_rd32(buf + 4);
    unsigned off = 8; int applied = 0;
    const size_t dl = strlen(dir);
    for (uint32_t k = 0; k < cnt; k++) {
        if (n - off < 8) return -1;
        const uint32_t nl = spb_rd32(buf + off), sz = spb_rd32(buf + off + 4);
        off += 8;
        const uint32_t dsz = sz == SPB_ABSENT ? 0 : sz;
        if (nl == 0 || nl >= SPF_PATH || n - off < nl || n - off - nl < dsz) return -1;
        if (dl + 1 + nl >= SPF_PATH) { off += nl + dsz; continue; }
        char p[SPF_PATH + 8];
        memcpy(p, dir, dl); p[dl] = '/'; memcpy(p + dl + 1, buf + off, nl); p[dl + 1 + nl] = 0;
        off += nl;
        spf_ent *e = spf_find(t, p);
        if (e && e->st == 0) {
            e->data = sz == SPB_ABSENT ? NULL : buf + off; e->size = dsz;
            __sync_synchronize();
            if (__sync_bool_compare_and_swap(&e->st, 0, sz == SPB_ABSENT ? 2 : 1)) {
                applied++;
                if (sz == SPB_ABSENT) t->absent++; else { t->ready++; t->bytes += dsz; }
            } else e->data = NULL;                      /* invalidated meanwhile */
        }
        off += dsz;
    }
    return applied;
}
/* the bundle bytes of every ready / absent entry, list order. malloc'd; *len = bytes; NULL = nothing to write or no memory.
 * Call after spf_fill (no entry changes state 0 -> 1/2 then; 1/2 -> 3 is fine: spf_inval_seq tells the caller). */
static inline uint8_t *spf_bundle_build(const spf_tab *t, const char *dir, unsigned *len) {
    const size_t dl = strlen(dir);
    size_t total = 8; uint32_t cnt = 0;
    for (int k = 0; k < t->n; k++) {
        const spf_ent *e = &t->e[t->order[k]];
        const int st = e->st;
        if (st != 1 && st != 2) continue;
        total += 8 + strlen(e->path) - dl - 1 + (st == 1 ? e->size : 0); cnt++;
    }
    if (!cnt) return NULL;
    uint8_t *b = malloc(total);
    if (!b) return NULL;
    spb_wr32(b, SPB_MAGIC);
    size_t off = 8; uint32_t w = 0;
    for (int k = 0; k < t->n; k++) {
        const spf_ent *e = &t->e[t->order[k]];
        const int st = e->st;
        if (st != 1 && st != 2) continue;
        const char *nm = e->path + dl + 1; const uint32_t nl = (uint32_t)strlen(nm);
        const uint32_t ds = st == 1 ? e->size : 0;
        if (off + 8 + nl + ds > total) break;
        spb_wr32(b + off, nl); spb_wr32(b + off + 4, st == 1 ? e->size : SPB_ABSENT);
        memcpy(b + off + 8, nm, nl);
        if (ds) memcpy(b + off + 8 + nl, e->data, ds);
        off += 8 + nl + ds; w++;
    }
    spb_wr32(b + 4, w);
    *len = (unsigned)off;
    return b;
}
#endif
