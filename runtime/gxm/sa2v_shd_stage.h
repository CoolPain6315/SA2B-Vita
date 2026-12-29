/* shd_stage (pt1205j, run.cfg shd_stage=1, default 0): a per-level list of the shader-cache files the render thread read during play, read
 * into RAM inside the NEXT load of that level (loading screen), so play opens none of them. Portable C (no Vita calls): the backend
 * (sa2v_gfx_gxm.c) does the card I/O; the host test (test_shd_stage.c) checks the list logic.
 *
 * Why: with shd_prefetch=0 the render thread opened 33 variants x 3 files (.map/.cg/.gxp) = 99 reads during City Escape play,
 * ~100-200 ms each, 44 of them at frames 450-499 (the first turn): /Users/jamal/sa2v-cri-clean/evidence/stutter-ab-pt1205ja/JE3/gxm.log
 * (GXMIOR lines). The boot-wide shd_prefetch fought the game's own loads (CE load 80 s); this reads only one level's ~100 files, only
 * inside that level's load, and the load end waits for them (sa2v_gxm_shd_stage_hook).
 *
 * List file <cache>/shd_stage.txt: append-only text, one "<level> <name>\n" per file (name relative to the cache dir, no '/').
 * New names of a level are appended at the start of the next stage load (one write, inside the loading screen; never during play or in
 * the menus). Exactness: served bytes come from the same raw reader as read_file (sa2v_shd_prefetch.h spf_tab); write_file invalidates. */
#ifndef SA2V_SHD_STAGE_H
#define SA2V_SHD_STAGE_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SST_MAX_LEARN 512
#define SST_NAME 96
typedef struct {
    int level;                                   /* the level the names belong to (-1 = none) */
    int n, flushed;                              /* names learned / already written to the list file */
    uint32_t hash[SST_MAX_LEARN];
    char name[SST_MAX_LEARN][SST_NAME];
    uint32_t dropped;                            /* names that did not fit */
} sst_learn;

static inline uint32_t sst_hash(const char *s) { uint32_t h = 2166136261u; while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; } return h ? h : 1u; }
static inline void sst_learn_reset(sst_learn *l, int level) { l->level = level; l->n = 0; l->flushed = 0; l->dropped = 0; }

/* 1 = new name recorded, 0 = known / unusable (contains '/', too long, list full) */
static inline int sst_learn_add(sst_learn *l, const char *name) {
    if (l->level < 0 || !name[0] || strchr(name, '/') || strchr(name, ' ') || strlen(name) >= SST_NAME) return 0;
    const uint32_t h = sst_hash(name);
    for (int i = 0; i < l->n; i++) if (l->hash[i] == h && !strcmp(l->name[i], name)) return 0;
    if (l->n >= SST_MAX_LEARN) { l->dropped++; return 0; }
    l->hash[l->n] = h; strcpy(l->name[l->n], name); l->n++;
    return 1;
}

/* walk the list text: calls fn(level, name, ctx) for every well-formed line; returns lines seen */
typedef void (*sst_line_fn)(int level, const char *name, void *ctx);
static inline int sst_walk(const char *txt, unsigned len, sst_line_fn fn, void *ctx) {
    int lines = 0;
    unsigned i = 0;
    while (i < len) {
        unsigned j = i; while (j < len && txt[j] != '\n') j++;
        char line[SST_NAME + 16];
        unsigned L = j - i; while (L && (txt[i + L - 1] == '\r' || txt[i + L - 1] == ' ')) L--;
        if (L && L < sizeof line) {
            memcpy(line, txt + i, L); line[L] = 0;
            char *sp = strchr(line, ' ');
            int lv = 0, ok = sp && sp != line;
            for (char *p = line; ok && p < sp; p++) { if (*p < '0' || *p > '9') ok = 0; else lv = lv * 10 + (*p - '0'); }
            if (ok && sp[1] && !strchr(sp + 1, '/') && !strchr(sp + 1, ' ') && strlen(sp + 1) < SST_NAME) { fn(lv, sp + 1, ctx); lines++; }
        }
        i = j + 1;
    }
    return lines;
}

/* the level's names in the list text, deduplicated, into `out` (learn struct used as a set). Returns the count. */
typedef struct { sst_learn *out; int level; } sst_pick_ctx;
static inline void sst_pick_cb(int level, const char *name, void *c) { sst_pick_ctx *k = c; if (level == k->level) sst_learn_add(k->out, name); }
static inline int sst_names_for(const char *txt, unsigned len, int level, sst_learn *out) {
    sst_learn_reset(out, level);
    sst_pick_ctx k = { out, level };
    sst_walk(txt, len, sst_pick_cb, &k);
    return out->n;
}

/* the lines to append for the names learned since the last flush that the list text does not have for that level yet.
 * Writes "<level> <name>\n" lines into buf (NUL-terminated), returns the bytes; marks them flushed. */
typedef struct { const sst_learn *l; uint8_t *have; } sst_have_ctx;
static inline void sst_have_cb(int level, const char *name, void *c) {
    sst_have_ctx *k = c;
    if (level != k->l->level) return;
    const uint32_t h = sst_hash(name);
    for (int i = k->l->flushed; i < k->l->n; i++) if (k->l->hash[i] == h && !strcmp(k->l->name[i], name)) k->have[i] = 1;
}
static inline unsigned sst_flush_lines(sst_learn *l, const char *txt, unsigned len, char *buf, unsigned cap) {
    unsigned n = 0;
    if (cap) buf[0] = 0;
    if (l->level < 0 || l->flushed >= l->n) return 0;
    uint8_t have[SST_MAX_LEARN]; memset(have, 0, sizeof have);
    sst_have_ctx k = { l, have };
    if (txt) sst_walk(txt, len, sst_have_cb, &k);
    int i = l->flushed;
    for (; i < l->n; i++) {
        if (have[i]) continue;
        const int w = snprintf(buf + n, cap - n, "%d %s\n", l->level, l->name[i]);
        if (w < 0 || (unsigned)w >= cap - n) { if (cap) buf[n] = 0; break; }   /* no room: the rest stays for the next flush */
        n += (unsigned)w;
    }
    l->flushed = i;
    return n;
}
#endif
