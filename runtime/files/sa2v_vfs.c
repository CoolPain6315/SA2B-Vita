/* Virtual file system: see sa2v_vfs.h. Policy after OpenSA2 runtime/sa2_files.c (GPL-3.0, (C) 2026 kittycache). */
#include "sa2v_vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ------------------------------------------------------------------------------------ small helpers */
static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (lower((unsigned char)*a) != lower((unsigned char)*b)) return 0;
    return *a == *b;
}
static int ieqn(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) if (lower((unsigned char)a[i]) != lower((unsigned char)b[i])) return 0;
    return 1;
}
const char *sa2v_vfs_status_name(int s) {
    switch (s) {
    case SA2V_VFS_OK: return "ok";
    case SA2V_VFS_NOT_FOUND: return "not-found";
    case SA2V_VFS_ESCAPE: return "escape";
    case SA2V_VFS_BAD: return "bad-path";
    case SA2V_VFS_AMBIGUOUS: return "ambiguous-case";
    case SA2V_VFS_TOO_LONG: return "too-long";
    default: return "?";
    }
}

/* base + "/" + name into out; 0 when it does not fit */
static int join(char *out, size_t cap, const char *base, const char *name) {
    size_t b = strlen(base), n = strlen(name);
    int slash = b && base[b - 1] != '/' && base[b - 1] != ':';
    if (b + (size_t)slash + n + 1 > cap) return 0;
    memcpy(out, base, b);
    if (slash) out[b++] = '/';
    memcpy(out + b, name, n + 1);
    return 1;
}

static const sa2v_vfs *g_be_wrapped;      /* the VFS whose backend sa2v_vfs_be_wrap was applied to */
static void dc_clear(void);
static void cc_clear(void);
static void ko_forget(const sa2v_vfs *v);
void sa2v_vfs_init(sa2v_vfs *v, const sa2v_fsb *be, const char *guest_root, const char *game_root, const char *save_root) {
    sa2v_vfs_cache_clear(); dc_clear(); cc_clear();      /* lookups of a previous VFS (tests reuse the same object) */
    ko_forget(v);                                         /* kept .adx descriptors of a previous VFS in this object (its backend may be gone) */
    memset(v, 0, sizeof *v);
    g_be_wrapped = NULL;
    v->be = *be;
    snprintf(v->guest_root, sizeof v->guest_root, "%s", guest_root && *guest_root ? guest_root : "C:\\SA2");
    snprintf(v->game_root, sizeof v->game_root, "%s", game_root);
    snprintf(v->save_root, sizeof v->save_root, "%s", save_root);
    v->escape_traps = 1;
    for (unsigned i = 0; i < SA2V_VFS_FILES; i++) v->files[i].fd = -1;
}

/* ------------------------------------------------------------------------------------ lexical normalisation */
typedef struct { const char *p; size_t n; } comp_t;
#define COMP_MAX 64

static int is_device_name(const char *c, size_t n) {
    static const char *const dev[] = {"CON", "PRN", "AUX", "NUL", "CLOCK$", NULL};
    size_t base = n;
    for (size_t i = 0; i < n; i++) if (c[i] == '.') { base = i; break; }
    if (!base) return 0;
    for (const char *const *d = dev; *d; d++) if (strlen(*d) == base && ieqn(c, *d, base)) return 1;
    if (base == 4 && (ieqn(c, "COM", 3) || ieqn(c, "LPT", 3)) && c[3] >= '1' && c[3] <= '9') return 1;
    return 0;
}

static int split_norm(const char *path, comp_t *out, int cap, int *count) {
    int n = 0;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - s);
        if (len == 1 && s[0] == '.') continue;
        if (len == 2 && s[0] == '.' && s[1] == '.') { if (n == 0) return SA2V_VFS_ESCAPE; n--; continue; }
        for (size_t i = 0; i < len; i++) {
            unsigned char c = (unsigned char)s[i];
            if (c < 0x20 || c == ':' || c == '"' || c == '|' || c == '<' || c == '>' || c == '*' || c == '?') return SA2V_VFS_BAD;
        }
        while (len && (s[len - 1] == '.' || s[len - 1] == ' ')) len--;     /* Windows strips trailing dots and blanks */
        if (!len) return SA2V_VFS_BAD;
        if (len >= 255) return SA2V_VFS_TOO_LONG;
        if (is_device_name(s, len)) return SA2V_VFS_BAD;
        if (n >= cap) return SA2V_VFS_TOO_LONG;
        out[n].p = s; out[n].n = len; n++;
    }
    *count = n;
    return SA2V_VFS_OK;
}

/* ---------------------------------------------------------------------------------------- per-save Chao garden (S1, 2026-11-08)
 * The game keeps ONE Chao save, SAVEDATA/SONIC2B__ALF, whatever profile (SONIC2B__S01..) is loaded, so a new save reached the garden
 * of another save. With run.cfg chao_per_slot=1 the path is rewritten here (the one place every path op goes through) to
 * SONIC2B__ALF_SLOT<n>_G<m> for active profile slot n and generation m (<0: no profile loaded: SONIC2B__ALF_NOSLOT).
 * The generation is advanced by the per-slot shop record when a new save replaces that slot. Data rules, in order:
 *   1. the shared file SONIC2B__ALF is NEVER written, renamed or deleted by this feature: it is only ever read as a copy source;
 *   2. generation 0 is created from the shared file at most once, and only for the MAIN slot (run.cfg chao_main_slot=n; the slot the
 *      shared file belongs to cannot be detected, so it is configured, default -1 = none): copy-on-first-use;
 *   3. other slots and later generations start with no file = a fresh garden, written to their own file.
 * One line per slot says which file it uses (CHAOSLOT, via sa2v_chaoslot_log). Off by default (chao_per_slot=0): paths unchanged. */
int sa2v_chaoslot_on;                         /* run.cfg chao_per_slot */
int sa2v_chaoslot_main = -1;                  /* run.cfg chao_main_slot */
int sa2v_chaoslot_inherit = 0;                /* run.cfg chao_inherit: 1 = a new generation starts as a copy of the previous garden (default 0: a new save has its own EMPTY garden, Jast 2026-11-17) */
int (*sa2v_chaoslot_slot)(void);              /* the active profile, < 0 = none (set by native/sa2v_shop_game.c) */
uint32_t (*sa2v_chaoslot_generation)(void);     /* increments when a new save replaces the same numbered slot */
void (*sa2v_chaoslot_log)(const char *line);
void (*sa2v_vfs_profile_created)(int profile_slot);
static int chaoslot_copy(const sa2v_vfs *v, const char *from, const char *to) {
    int in = -1, out = -1, rc = -1;
    if (v->be.open(v->be.ctx, from, SA2V_FSB_RD, &in) != SA2V_FSB_OK) return -1;
    if (v->be.open(v->be.ctx, to, SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &out) == SA2V_FSB_OK) {
        static uint8_t buf[16384]; int32_t n; rc = 0;
        while ((n = v->be.read(v->be.ctx, in, buf, sizeof buf)) > 0) if (v->be.write(v->be.ctx, out, buf, (uint32_t)n) != n) { rc = -1; break; }
        if (n < 0) rc = -1;
        v->be.close(v->be.ctx, out);
    }
    v->be.close(v->be.ctx, in);
    return rc;
}
static int g_chaoslot_known = -1;               /* the last profile slot this run reported (a transient "none" does not switch gardens) */
static uint8_t g_hw_loaded[128]; static uint32_t g_hw[128];
void sa2v_chaoslot_forget(void) { g_chaoslot_known = -1; memset(g_hw_loaded, 0, sizeof g_hw_loaded); }   /* tests / a new run: nothing known, the high-water files are re-read */
/* generation high-water file per slot (SAVEDATA/SONIC2B__ALF_SLOT<n>_GEN, decimal text) */
static void chaoslot_hw_path(const sa2v_vfs *v, const char *rel, int dirlen, int slot, char *out, size_t cap) {
    snprintf(out, cap, "%s/%.*sSONIC2B__ALF_SLOT%d_GEN", v->save_root, dirlen, rel, slot);
}
static uint32_t chaoslot_hw_get(const sa2v_vfs *v, const char *rel, int dirlen, int slot) {
    if (slot < 0 || slot >= 128) return 0;
    if (!g_hw_loaded[slot]) {
        char hp[SA2V_VFS_PATH_MAX]; chaoslot_hw_path(v, rel, dirlen, slot, hp, sizeof hp);
        g_hw_loaded[slot] = 1; g_hw[slot] = 0;
        int fd = -1; char b[16]; int32_t got = 0;
        if (v->be.open(v->be.ctx, hp, SA2V_FSB_RD, &fd) == SA2V_FSB_OK) { got = v->be.read(v->be.ctx, fd, b, sizeof b - 1); v->be.close(v->be.ctx, fd); }
        if (got > 0) { b[got] = 0; g_hw[slot] = (uint32_t)strtoul(b, NULL, 10); }
    }
    return g_hw[slot];
}
static void chaoslot_hw_set(const sa2v_vfs *v, const char *rel, int dirlen, int slot, uint32_t gen) {
    if (slot < 0 || slot >= 128) return;
    char hp[SA2V_VFS_PATH_MAX], tmp[SA2V_VFS_PATH_MAX], b[16]; chaoslot_hw_path(v, rel, dirlen, slot, hp, sizeof hp);
    const int len = snprintf(b, sizeof b, "%u", (unsigned)gen);
    snprintf(tmp, sizeof tmp, "%s.sa2vtmp", hp);
    int fd = -1;
    g_hw_loaded[slot] = 1; g_hw[slot] = gen;
    if (v->be.open(v->be.ctx, tmp, SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &fd) != SA2V_FSB_OK) return;
    const int ok = v->be.write(v->be.ctx, fd, b, (uint32_t)len) == len;
    v->be.close(v->be.ctx, fd);
    if (!ok) { v->be.unlink(v->be.ctx, tmp); return; }
    v->be.unlink(v->be.ctx, hp);
    v->be.rename(v->be.ctx, tmp, hp);
}
/* A NEW save starts its own garden (Jast 2026-11-17: "new save to always start its own garden, but make it safe"). A replaced profile is recognised by the game's own file events, not by
 * play-time / emblem numbers (those misfired after crashes and threw gardens away): the game creating SAVEDATA/SONIC2B__S<nn> when that file does not exist (a new game in an empty slot, or after
 * the slot was deleted in the menu). If the slot already has a garden file the generation goes up by one: the new profile gets an EMPTY garden, every older garden file stays on the card. A slot with
 * no garden yet needs nothing. Ordinary saves rewrite an existing file and never trigger this. */
static void chaoslot_profile_created(const sa2v_vfs *v, const char *rel) {
    if (!sa2v_chaoslot_on) return;
    const size_t n = strlen(rel);
    static const char pre[] = "SAVEDATA/SONIC2B__S";
    const size_t pl = sizeof pre - 1;
    if (n < pl + 2 || !ieqn(rel + n - pl - 2, pre, pl) || (n > pl + 2 && rel[n - pl - 3] != '/')) return;
    const char d1 = rel[n - 2], d2 = rel[n - 1];
    if (d1 < '0' || d1 > '9' || d2 < '0' || d2 > '9') return;
    const int file_no = (d1 - '0') * 10 + (d2 - '0');
    if (file_no < 1 || file_no > 100) return;
    const int slot = file_no - 1, dirlen = (int)(n - pl - 2) + 9;      /* the SAVEDATA/ directory prefix, trailing slash included */
    if (sa2v_vfs_profile_created) sa2v_vfs_profile_created(slot);
    uint32_t top = 0; int have = 0;
    for (int k = 0; k <= 64; k++) {
        char gp[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat so;
        if (k == 0) snprintf(gp, sizeof gp, "%s/%.*sSONIC2B__ALF_SLOT%d", v->save_root, dirlen, rel, slot);
        else snprintf(gp, sizeof gp, "%s/%.*sSONIC2B__ALF_SLOT%d_G%d", v->save_root, dirlen, rel, slot, k);
        if (v->be.stat(v->be.ctx, gp, &so) == 0) { have = 1; top = (uint32_t)k; }
    }
    const uint32_t hwv = chaoslot_hw_get(v, rel, dirlen, slot);
    if (!have && hwv == 0) return;                                      /* nothing to separate from */
    const uint32_t next = (top > hwv ? top : hwv) + 1u;
    chaoslot_hw_set(v, rel, dirlen, slot, next);
    if (sa2v_chaoslot_log) { char l[260]; snprintf(l, sizeof l, "CHAOSLOT new profile created in slot %d (SONIC2B__S%02d did not exist): garden generation %u -> %u, an EMPTY garden; older garden files stay on the card", slot, file_no, (unsigned)(top > hwv ? top : hwv), (unsigned)next); sa2v_chaoslot_log(l); }
}

static void chaoslot_apply(const sa2v_vfs *v, char *rel, size_t cap) {
    static const char tail[] = "SAVEDATA/SONIC2B__ALF";
    const size_t n = strlen(rel), t = sizeof tail - 1;
    if (n < t || !ieqn(rel + n - t, tail, t) || (n > t && rel[n - t - 1] != '/')) return;   /* exactly that file name (not _SLOTn) */
    int slot = sa2v_chaoslot_slot ? sa2v_chaoslot_slot() : -1;
    /* Jast 2026-11-16 (playtester: Chao gone after a Game Over crash and reload): the active profile is read from the game's save-path pointer, which can read as "none"
     * for a while around a reload. That used to switch to the empty SONIC2B__ALF_NOSLOT garden (starter eggs). Keep the last profile this run knew instead. */
    if (slot >= 0) g_chaoslot_known = slot;
    else if (g_chaoslot_known >= 0) {
        if (sa2v_chaoslot_log) { char l[160]; snprintf(l, sizeof l, "CHAOSLOT no profile reported: keeping slot %d (not the empty NOSLOT garden)", g_chaoslot_known); sa2v_chaoslot_log(l); }
        slot = g_chaoslot_known;
    }
    const uint32_t gen_shop = sa2v_chaoslot_generation ? sa2v_chaoslot_generation() : 0;
    /* The generation only ever goes UP and is owned by the file layer (see chaoslot_profile_created): a high-water file SONIC2B__ALF_SLOT<n>_GEN next to the gardens. The per-slot shop
     * record's garden_gen is only a floor (older builds raised it); if the shop record is lost or rebuilt the garden does not change. */
    uint32_t generation = gen_shop;
    if (slot >= 0 && slot < 128) {
        const int dirlen = (int)(n - 12);                       /* "resource/gd_PC/SAVEDATA/" (before SONIC2B__ALF) */
        const uint32_t hwv = chaoslot_hw_get(v, rel, dirlen, slot);
        if (gen_shop > hwv) chaoslot_hw_set(v, rel, dirlen, slot, gen_shop);
        if (hwv > generation) {
            if (sa2v_chaoslot_log) { char l[200]; snprintf(l, sizeof l, "CHAOSLOT slot %d: the shop record says generation %u but generation %u was used before: keeping %u (garden files are never abandoned)", slot, (unsigned)gen_shop, (unsigned)hwv, (unsigned)hwv); sa2v_chaoslot_log(l); }
            generation = hwv;
        }
    }
    char shared[SA2V_VFS_PATH_MAX], mine[SA2V_VFS_PATH_MAX], line[200];
    snprintf(shared, sizeof shared, "%s", rel);
    /* Preserve the deployed generation-0 filename. Only replacement saves need a suffixed generation path. */
    if (slot >= 0 && generation == 0) snprintf(rel + n, cap - n, "_SLOT%d", slot);
    else if (slot >= 0) snprintf(rel + n, cap - n, "_SLOT%d_G%u", slot, (unsigned)generation);
    else snprintf(rel + n, cap - n, "_NOSLOT");
    static int last = -99; static uint32_t last_generation = UINT32_MAX;  /* log once per profile generation */
    snprintf(mine, sizeof mine, "%s/%s", v->save_root, rel);
    char src[SA2V_VFS_PATH_MAX]; snprintf(src, sizeof src, "%s/%s", v->save_root, shared);
    sa2v_fsb_stat st; const int mine_exists = v->be.stat(v->be.ctx, mine, &st) == 0, shared_exists = v->be.stat(v->be.ctx, src, &st) == 0;
    const char *what = "fresh garden (no file yet)"; int inherited = 0;
    /* Jast 2026-11-16 (tester: Chao gone after a crash; the log shows "shop reset" at boot -> generation 0 -> 1 -> _SLOT0_G1 does not exist -> "fresh garden"): a NEW generation never starts empty
     * while an older garden file of the same slot exists. It starts as a COPY of the newest older one (the older file is left untouched), so a wrongly raised generation can not lose Chao.
     * Run with chao_inherit=0 for the old behaviour (a replaced save gets its own empty garden). */
    if (!mine_exists && slot >= 0 && generation > 0 && sa2v_chaoslot_inherit) {
        for (int k = (int)generation - 1; k >= 0; k--) {
            char old_rel[SA2V_VFS_PATH_MAX], old_host[SA2V_VFS_PATH_MAX];
            if (k == 0) snprintf(old_rel, sizeof old_rel, "%.*sSAVEDATA/SONIC2B__ALF_SLOT%d", (int)(n - t), rel, slot);
            else snprintf(old_rel, sizeof old_rel, "%.*sSAVEDATA/SONIC2B__ALF_SLOT%d_G%d", (int)(n - t), rel, slot, k);
            snprintf(old_host, sizeof old_host, "%s/%s", v->save_root, old_rel);
            sa2v_fsb_stat so;
            if (v->be.stat(v->be.ctx, old_host, &so) == 0 && so.size > 0) {
                what = chaoslot_copy(v, old_host, mine) == 0 ? "NEW generation started as a copy of the previous garden (the old file is untouched)" : "COPY FAILED, fresh garden";
                inherited = 1;
                break;
            }
        }
    }
    if (inherited) {}
    else if (mine_exists) what = "own file";
    else if (slot >= 0 && slot == sa2v_chaoslot_main && generation == 0 && shared_exists) {
        what = chaoslot_copy(v, src, mine) == 0 ? "copied from the shared file (main slot, first use); shared file untouched" : "COPY FAILED, fresh garden; shared file untouched";
    } else if (slot >= 0 && slot == sa2v_chaoslot_main) what = "main slot but no shared file: fresh garden";
    if (last != slot || last_generation != generation) {
        last = slot; last_generation = generation;
        if (sa2v_chaoslot_log) { snprintf(line, sizeof line, "CHAOSLOT slot %d generation %u (main slot %d): %s: %s", slot, (unsigned)generation, sa2v_chaoslot_main, rel, what); sa2v_chaoslot_log(line); }
    }
}

int sa2v_vfs_normalize(const sa2v_vfs *v, const char *guest, char *rel, size_t cap) {
    if (rel && cap) rel[0] = 0;
    if (!guest || !*guest) return SA2V_VFS_BAD;
    size_t n = strlen(guest);
    if (n + 1 >= SA2V_VFS_PATH_MAX) return SA2V_VFS_TOO_LONG;
    char buf[SA2V_VFS_PATH_MAX];
    for (size_t i = 0; i <= n; i++) buf[i] = guest[i] == '\\' ? '/' : guest[i];
    if (buf[0] == '/' && buf[1] == '/') {                 /* \\?\C:\...  is the long-path form of an absolute path */
        if (buf[2] == '?' && buf[3] == '/') memmove(buf, buf + 4, strlen(buf + 4) + 1);
        else return SA2V_VFS_ESCAPE;                      /* \\server\share */
    }
    const char *body = buf;
    int absolute = 0;
    if (((buf[0] >= 'A' && buf[0] <= 'Z') || (buf[0] >= 'a' && buf[0] <= 'z')) && buf[1] == ':') {
        if (!(v->guest_root[1] == ':' && lower((unsigned char)buf[0]) == lower((unsigned char)v->guest_root[0])))
            return SA2V_VFS_ESCAPE;                       /* another drive */
        body = buf + 2;
        absolute = body[0] == '/';
        if (absolute) body++;
    } else if (buf[0] == '/') { body = buf + 1; absolute = 1; }

    comp_t comps[COMP_MAX]; int nc = 0;
    int rc = split_norm(body, comps, COMP_MAX, &nc);
    if (rc != SA2V_VFS_OK) return rc;
    int first = 0;
    if (absolute) {                                       /* must start with the guest root's own components */
        char rbuf[260]; const char *rp = v->guest_root;
        if (rp[0] && rp[1] == ':') rp += 2;
        size_t rn = strlen(rp);
        for (size_t i = 0; i <= rn; i++) rbuf[i] = rp[i] == '\\' ? '/' : rp[i];
        comp_t rcs[COMP_MAX]; int rnc = 0;
        if (split_norm(rbuf, rcs, COMP_MAX, &rnc) != SA2V_VFS_OK) return SA2V_VFS_BAD;
        if (nc < rnc) return SA2V_VFS_ESCAPE;
        for (int i = 0; i < rnc; i++)
            if (comps[i].n != rcs[i].n || !ieqn(comps[i].p, rcs[i].p, comps[i].n)) return SA2V_VFS_ESCAPE;
        first = rnc;
    }
    size_t used = 0;
    for (int i = first; i < nc; i++) {
        if (!rel || used + comps[i].n + 2 > cap) return SA2V_VFS_TOO_LONG;
        if (used) rel[used++] = '/';
        memcpy(rel + used, comps[i].p, comps[i].n);
        used += comps[i].n;
    }
    if (!rel || used >= cap) return SA2V_VFS_TOO_LONG;
    rel[used] = 0;
    if (sa2v_chaoslot_on) chaoslot_apply(v, rel, cap);
    return SA2V_VFS_OK;
}

/* ------------------------------------------------------------------------------------ case-insensitive resolution */
typedef struct { const char *want; char hit[260]; int hits; } fold_t;
static int fold_cb(void *cookie, const char *name, int is_dir, int64_t size, int64_t mt) {
    fold_t *f = (fold_t *)cookie; (void)is_dir; (void)size; (void)mt;
    if (ieq(name, f->want)) { if (f->hits == 0) snprintf(f->hit, sizeof f->hit, "%s", name); f->hits++; }
    return f->hits > 1;       /* stop at the second */
}
/* Directory listings for the case-fold scan after a stat miss (a missing file: prs/<name>.pak before <name>.PRS,
 * stg13_light_gc.bin, ...): each directory is listed once instead of once per missing name (gd_PC: 1333 entries = 1333
 * sceIoDread). GAME-layer listings stay for the run (read-only, nothing changes it while the game runs); SAVE-layer
 * listings are dropped by sa2v_vfs_cache_clear, which runs before every change to that layer (as the lookup cache).
 * Names are packed NUL-separated; the budget bounds memory (over it: scan as before). */
#define DC_N 24
#define DC_BUDGET (192u * 1024u)
static struct { char dir[SA2V_VFS_PATH_MAX]; char *names; uint32_t n, bytes, cap; const sa2v_vfs *v; int used, nocache, save; } g_dc[DC_N];
static uint32_t g_dc_total;
static void dc_drop(unsigned i) {
    g_dc_total -= g_dc[i].cap; free(g_dc[i].names);
    g_dc[i].names = NULL; g_dc[i].n = g_dc[i].bytes = g_dc[i].cap = 0; g_dc[i].used = g_dc[i].nocache = g_dc[i].save = 0;
}
static void dc_clear(void) { for (unsigned i = 0; i < DC_N; i++) dc_drop(i); }
static void dc_clear_save(void) { for (unsigned i = 0; i < DC_N; i++) if (g_dc[i].used && g_dc[i].save) dc_drop(i); }
typedef struct { unsigned i; int failed; } dc_fill_t;
static int dc_fill_cb(void *cookie, const char *name, int is_dir, int64_t size, int64_t mt) {
    dc_fill_t *c = (dc_fill_t *)cookie; (void)is_dir; (void)size; (void)mt;
    size_t n = strlen(name) + 1;
    if (g_dc[c->i].bytes + n > g_dc[c->i].cap) {
        uint32_t nc = g_dc[c->i].cap ? g_dc[c->i].cap * 2 : 4096;
        while (nc < g_dc[c->i].bytes + n) nc *= 2;
        if (g_dc_total + (nc - g_dc[c->i].cap) > DC_BUDGET) { c->failed = 1; return 1; }
        char *nb = (char *)realloc(g_dc[c->i].names, nc);
        if (!nb) { c->failed = 1; return 1; }
        g_dc_total += nc - g_dc[c->i].cap;
        g_dc[c->i].names = nb; g_dc[c->i].cap = nc;
    }
    memcpy(g_dc[c->i].names + g_dc[c->i].bytes, name, n);
    g_dc[c->i].bytes += (uint32_t)n; g_dc[c->i].n++;
    return 0;
}
/* the cached listing of a game-layer directory, or -1 (not cacheable: budget, table full, list error) */
static int dc_get(sa2v_vfs *v, const char *dir, int save) {
    for (unsigned i = 0; i < DC_N; i++) if (g_dc[i].used && g_dc[i].v == v && !strcmp(g_dc[i].dir, dir)) {
        if (g_dc[i].nocache) return -1;
        v->st.dir_cache_hits++; return (int)i;
    }
    unsigned i = 0;
    while (i < DC_N && g_dc[i].used) i++;
    if (i == DC_N || strlen(dir) >= sizeof g_dc[i].dir) return -1;
    g_dc[i].names = NULL; g_dc[i].n = g_dc[i].bytes = g_dc[i].cap = 0;
    dc_fill_t c = { i, 0 };
    v->st.dir_lists++;
    int rc = v->be.list(v->be.ctx, dir, dc_fill_cb, &c);
    if (rc != 0 || c.failed) dc_drop(i);
    if (rc != 0) return -2;                                 /* not listable (not remembered: as before) */
    snprintf(g_dc[i].dir, sizeof g_dc[i].dir, "%s", dir);
    g_dc[i].v = v; g_dc[i].used = 1; g_dc[i].save = save;
    g_dc[i].nocache = c.failed;                             /* over the budget: this directory is scanned each time */
    if (c.failed) return -1;
    return (int)i;
}

/* Directory components recur across hundreds of different game asset paths. Successful components are cached for
 * either layer. Confirmed missing components are cached for SAVE (invalidated on every write) and GAME (read-only
 * for the lifetime of the VFS). Keep only compact names and directories. */
#define CC_N 128
static struct { char parent[160], comp[64], real[64]; sa2v_fsb_stat st; const sa2v_vfs *v; uint8_t layer, used, missing; } g_cc[CC_N];
static unsigned g_cc_next;
static void cc_clear(void) { memset(g_cc, 0, sizeof g_cc); g_cc_next = 0; }
static void cc_clear_vfs(const sa2v_vfs *v) { for (unsigned i = 0; i < CC_N; i++) if (g_cc[i].used && g_cc[i].v == v) g_cc[i].used = 0; }
static void cc_clear_save(void) { for (unsigned i = 0; i < CC_N; i++) if (g_cc[i].used && g_cc[i].layer == SA2V_LAYER_SAVE) g_cc[i].used = 0; }
static int cc_get(sa2v_vfs *v, const char *parent, const char *comp, int layer,
                  char *real, sa2v_fsb_stat *st) {
    if (!layer || strlen(parent) >= sizeof g_cc[0].parent || strlen(comp) >= sizeof g_cc[0].comp) return 0;
    for (unsigned i = 0; i < CC_N; i++) {
        /* Keep the requested spelling in the key. A case-insensitive hit could hide a second, ambiguous
         * directory when the VFS would otherwise fall back to its case-fold scan. */
        if (!g_cc[i].used || g_cc[i].v != v || g_cc[i].layer != layer || strcmp(g_cc[i].parent, parent) || strcmp(g_cc[i].comp, comp)) continue;
        if (g_cc[i].missing) return -1;
        strcpy(real, g_cc[i].real); *st = g_cc[i].st; return 1;
    }
    return 0;
}
static void cc_put(sa2v_vfs *v, const char *parent, const char *comp, const char *real,
                   int layer, const sa2v_fsb_stat *st) {
    if (!layer || !st->is_dir || strlen(parent) >= sizeof g_cc[0].parent || strlen(comp) >= sizeof g_cc[0].comp ||
        strlen(real) >= sizeof g_cc[0].real) return;
    unsigned i = 0;
    while (i < CC_N && g_cc[i].used &&
           (g_cc[i].v != v || g_cc[i].layer != layer || strcmp(g_cc[i].parent, parent) || strcmp(g_cc[i].comp, comp))) i++;
    if (i == CC_N) i = g_cc_next++ % CC_N;
    snprintf(g_cc[i].parent, sizeof g_cc[i].parent, "%s", parent);
    snprintf(g_cc[i].comp, sizeof g_cc[i].comp, "%s", comp);
    snprintf(g_cc[i].real, sizeof g_cc[i].real, "%s", real);
    g_cc[i].st = *st; g_cc[i].v = v; g_cc[i].layer = (uint8_t)layer; g_cc[i].used = 1; g_cc[i].missing = 0;
}
static void cc_put_missing(sa2v_vfs *v, const char *parent, const char *comp, int layer) {
    if (!layer || strlen(parent) >= sizeof g_cc[0].parent || strlen(comp) >= sizeof g_cc[0].comp) return;
    unsigned i = 0;
    while (i < CC_N && g_cc[i].used &&
           (g_cc[i].v != v || g_cc[i].layer != layer || strcmp(g_cc[i].parent, parent) || strcmp(g_cc[i].comp, comp))) i++;
    if (i == CC_N) i = g_cc_next++ % CC_N;
    snprintf(g_cc[i].parent, sizeof g_cc[i].parent, "%s", parent);
    snprintf(g_cc[i].comp, sizeof g_cc[i].comp, "%s", comp);
    g_cc[i].real[0] = 0;
    memset(&g_cc[i].st, 0, sizeof g_cc[i].st);
    g_cc[i].v = v; g_cc[i].layer = (uint8_t)layer; g_cc[i].used = 1; g_cc[i].missing = 1;
}

/* ---- game tree index (run.cfg vfs_index=DEPTH, dips4; vfs_index_persist / vfs_index_prio dips6) ---------------------------------------------------
 * OPENSLOW (elf-dips3, Chao): CreateFileA took 0.3-1.1 s whenever a directory had to be listed (soc 1046 ms: sceIoDread costs ~2.5 ms an entry) and
 * 5-140 ms per stat that waited behind the card's streaming reads (25 lists 1.5 s + 439 stats 2.9 s per run). The game layer never changes while the
 * game runs, so a host thread lists the tree (breadth first, down to DEPTH directory levels below the game root) once, right after boot, into
 * memory: per directory the entries (real name, is_dir, size, mtime). resolve_comp then answers a game-layer component from it (exact name, else the
 * case-fold scan with the same ambiguity rule) with no stat and no listing. A directory not listed yet / beyond DEPTH / over the budget is resolved the old way.
 * dips5 Vita: the listing took 9.7-17.3 s (4197 entries: ~2.3 ms an entry), so most early loads still ran before it was ready. dips6: persist = the finished
 * index is written to <data>/vfsindex.bin and loaded at the next boot in milliseconds (validated by the mtimes of the first directories); the thread then
 * lists again into a SECOND set in the background and rewrites the file if it differs (this session keeps the loaded set: sets never change once published).
 * Thread safety: fixed arrays allocated up front; a directory record is published with a release store into the hash table after its entries are
 * written, and never changes afterwards. The thread uses only a copy of the backend. */
extern int sa2v_plat_thread_create(void (*entry)(void *), void *arg, uint32_t stack_bytes, const char *name) __attribute__((weak));
extern void sa2v_plat_set_prio(int prio) __attribute__((weak));
extern void sa2v_plat_set_cores(unsigned core_mask) __attribute__((weak));
extern uint64_t sa2v_plat_thread_cpu_us(void) __attribute__((weak));
extern void sa2v_files_log(const char *) __attribute__((weak));
extern uint64_t sa2v_plat_mono_us(void);
#define GI_MAX_ENT 24000u
#define GI_POOL (2u * 1024u * 1024u)
#define GI_HT 4096u
#define GI_NSTAMP 12u
typedef struct { uint32_t name_off, size, mtime; uint8_t is_dir; } gi_ent;   /* 16 bytes: the C heap of the Vita build is only 4 MB, the tables live in memblocks */
typedef struct { uint32_t key_off, first, n; } gi_dir;
typedef struct { char *pool; gi_ent *e; gi_dir *d; uint32_t pool_n, e_n, d_n; volatile uint32_t ht[GI_HT]; } gi_set;
static gi_set GS[2];
static gi_set *volatile GI_live;                            /* what the readers use (NULL: nothing yet) */
static struct { const sa2v_vfs *v; sa2v_fsb be; char root[SA2V_VFS_PATH_MAX], file[SA2V_VFS_PATH_MAX]; int depth_max, persist, prio; uint32_t skipped; } GI;
volatile int sa2v_vfs_index_busy;   /* 1 while the index thread lists the card (the shader loader waits for it: card I/O contention, 2026-12-03) */
uint32_t sa2v_vfs_index_dirs, sa2v_vfs_index_entries, sa2v_vfs_index_skipped, sa2v_vfs_index_hits, sa2v_vfs_index_loaded; uint64_t sa2v_vfs_index_us, sa2v_vfs_index_cpu_us, sa2v_vfs_index_load_us;
static uint32_t gi_hash(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) { int c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ (uint32_t)c) * 16777619u; } return h; }
static void gi_ht_insert(gi_set *S, uint32_t idx) {          /* idx = 1-based directory number; its record is complete */
    for (uint32_t i = gi_hash(S->pool + S->d[idx - 1].key_off) & (GI_HT - 1u);; i = (i + 1u) & (GI_HT - 1u))
        if (!S->ht[i]) { __atomic_store_n(&S->ht[i], idx, __ATOMIC_RELEASE); return; }
}
static int gi_find_dir(const gi_set *S, const char *parent) {
    for (uint32_t k = 0, i = gi_hash(parent) & (GI_HT - 1u); k < GI_HT; k++, i = (i + 1u) & (GI_HT - 1u)) {
        const uint32_t x = __atomic_load_n(&S->ht[i], __ATOMIC_ACQUIRE);
        if (!x) return -1;
        if (!ieq(S->pool + S->d[x - 1].key_off, parent)) continue;
        return (int)(x - 1);
    }
    return -1;
}
/* pt1204: 1 while the loaded index was accepted on the directory-time check alone (vfs_index_refresh=1, nothing changed): a name the index does not
 * have is then confirmed with one stat (the miss is cached by cc_put_missing as before). A file found that way means the times missed a change
 * (a card whose directory times do not move): the saved index is deleted, so the next boot lists the tree again (as a first boot does). */
static volatile int gi_unverified, gi_check_clean;   /* check_clean: the times said "nothing changed" (a later find = blind times) */
static void gi_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void gi_stale(const char *path) {
    static int said;
    if (!gi_check_clean || said++) return;
    gi_say("VFSINDEX stale: %s is on the card but not in the saved index; vfsindex.bin deleted (the next boot lists the tree again)", path);
    if (GI.be.unlink) GI.be.unlink(GI.be.ctx, GI.file);
}
/* 1 found (out_name, st), 0 missing, -1 ambiguous, -3 this directory is not in the index */
static int gi_resolve(const sa2v_vfs *v, const char *parent, const char *comp, char *out_name, sa2v_fsb_stat *st) {
    const gi_set *S = __atomic_load_n(&GI_live, __ATOMIC_ACQUIRE);
    if (!S || GI.v != v) return -3;
    const int di = gi_find_dir(S, parent);
    if (di < 0) return -3;
    const gi_dir *d = &S->d[di]; const gi_ent *exact = NULL, *fold = NULL; unsigned hits = 0;
    for (uint32_t k = 0; k < d->n; k++) {
        const gi_ent *e = &S->e[d->first + k]; const char *nm = S->pool + e->name_off;
        if (!strcmp(nm, comp)) { exact = e; break; }
        if (ieq(nm, comp)) { if (!hits) fold = e; hits++; }
    }
    const gi_ent *r = exact ? exact : hits == 1 ? fold : NULL;
    if (!exact && hits > 1) return -1;
    if (!r) return 0;
    st->size = (int64_t)r->size; st->mtime_unix = (int64_t)r->mtime; st->is_dir = r->is_dir;
    snprintf(out_name, 260, "%s", S->pool + r->name_off);
    __atomic_add_fetch(&sa2v_vfs_index_hits, 1u, __ATOMIC_RELAXED);
    return 1;
}
typedef struct { uint32_t depth; int fail, bad; char dirpath[SA2V_VFS_PATH_MAX]; } gi_ctx;
#define GI_QMAX 4096u
static struct { uint32_t off; uint32_t depth; } gi_q[GI_QMAX]; static uint32_t gi_qn;
static gi_set *GB;                                           /* the set the thread is filling */
static int gi_cb(void *cookie, const char *name, int is_dir, int64_t size, int64_t mtime) {
    gi_ctx *c = (gi_ctx *)cookie; const size_t n = strlen(name) + 1;
    if (GB->e_n >= GI_MAX_ENT || GB->pool_n + n >= GI_POOL) { c->fail = 1; return 1; }
    if (size < 0 || size > 0xFFFFFFFFll || mtime < 0 || mtime > 0xFFFFFFFFll) c->bad = 1;   /* does not fit the compact record: this directory stays unindexed */
    gi_ent *e = &GB->e[GB->e_n++]; e->name_off = GB->pool_n; e->is_dir = (uint8_t)(is_dir != 0); e->size = (uint32_t)size; e->mtime = (uint32_t)mtime;
    memcpy(GB->pool + GB->pool_n, name, n); GB->pool_n += (uint32_t)n;
    if (is_dir && c->depth < (uint32_t)GI.depth_max && gi_qn < GI_QMAX) {
        char sub[SA2V_VFS_PATH_MAX]; const size_t sn = join(sub, sizeof sub, c->dirpath, name) ? strlen(sub) + 1 : 0;
        if (sn && GB->pool_n + sn < GI_POOL) { gi_q[gi_qn].off = GB->pool_n; gi_q[gi_qn].depth = c->depth + 1u; gi_qn++; memcpy(GB->pool + GB->pool_n, sub, sn); GB->pool_n += (uint32_t)sn; }
    }
    return 0;
}
static void gi_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void gi_say(const char *fmt, ...) { char b[300]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); if (sa2v_files_log) sa2v_files_log(b); }
/* list the whole tree into set S (publish: readers see each directory as soon as it is complete) */
static void gi_build(gi_set *S, int publish) {
    GB = S; S->pool_n = S->e_n = S->d_n = 0; memset((void *)S->ht, 0, sizeof S->ht);
    gi_q[0].off = 0; gi_q[0].depth = 0; gi_qn = 1; memcpy(S->pool, GI.root, strlen(GI.root) + 1); S->pool_n = (uint32_t)strlen(GI.root) + 1;
    uint64_t list_us = 0, slowest = 0; char slow_dir[96] = "";
    for (uint32_t qi = 0; qi < gi_qn; qi++) {
        gi_ctx c; memset(&c, 0, sizeof c); c.depth = gi_q[qi].depth; snprintf(c.dirpath, sizeof c.dirpath, "%s", S->pool + gi_q[qi].off);
        const uint32_t e0 = S->e_n, p0 = S->pool_n, qn0 = gi_qn;
        const uint64_t t0 = sa2v_plat_mono_us();
        const int rc = GI.be.list(GI.be.ctx, c.dirpath, gi_cb, &c);
        const uint64_t dt = sa2v_plat_mono_us() - t0; list_us += dt;
        if (dt > slowest) { slowest = dt; snprintf(slow_dir, sizeof slow_dir, "%s (%u entries)", c.dirpath, S->e_n - e0); }
        if (rc != 0 || c.fail || c.bad || S->d_n >= GI_HT / 2u) { S->e_n = e0; S->pool_n = p0; gi_qn = qn0; GI.skipped++; if (c.fail) break; continue; }   /* (its queued subdirs go with it: their path strings were above p0) */
        gi_dir *d = &S->d[S->d_n]; d->first = e0; d->n = S->e_n - e0; d->key_off = gi_q[qi].off;
        const uint32_t idx = ++S->d_n;
        gi_ht_insert(S, idx);
        if (publish) { if (!GI_live) __atomic_store_n(&GI_live, S, __ATOMIC_RELEASE); sa2v_vfs_index_dirs = idx; sa2v_vfs_index_entries = S->e_n; }
    }
    gi_say("VFSINDEX built %u dirs, %u entries: backend list calls %.1f ms of the thread's wall time; slowest %s %.1f ms", S->d_n, S->e_n, list_us / 1000.0, slow_dir, slowest / 1000.0);
}
/* ---- persistence: <data>/vfsindex.bin = header, stamp, pool, entries, dirs, trailer */
typedef struct { char magic[8]; uint32_t version, depth, pool_n, e_n, d_n, nstamp, root_len; char root[256]; uint32_t stamp_dir[GI_NSTAMP], stamp_mtime[GI_NSTAMP]; } gi_hdr;
static const char GI_MAGIC[8] = { 'S', 'A', '2', 'V', 'G', 'I', 'X', '1' };
static int gi_wr(int fd, const void *b, size_t n) { const uint8_t *p = (const uint8_t *)b; while (n) { const uint32_t c = n > (1u << 20) ? (1u << 20) : (uint32_t)n; const int32_t w = GI.be.write(GI.be.ctx, fd, p, c); if (w <= 0) return -1; p += w; n -= (size_t)w; } return 0; }
static int gi_rd(int fd, void *b, size_t n) { uint8_t *p = (uint8_t *)b; while (n) { const uint32_t c = n > (1u << 20) ? (1u << 20) : (uint32_t)n; const int32_t r = GI.be.read(GI.be.ctx, fd, p, c); if (r <= 0) return -1; p += r; n -= (size_t)r; } return 0; }
static void gi_save(const gi_set *S) {
    if (!GI.persist || !S->d_n) return;
    gi_hdr h; memset(&h, 0, sizeof h); memcpy(h.magic, GI_MAGIC, 8); h.version = 1; h.depth = (uint32_t)GI.depth_max; h.pool_n = S->pool_n; h.e_n = S->e_n; h.d_n = S->d_n;
    h.root_len = (uint32_t)strlen(GI.root); if (h.root_len >= sizeof h.root) return; memcpy(h.root, GI.root, h.root_len);
    for (uint32_t i = 0; i < GI_NSTAMP && i < S->d_n; i++) {
        sa2v_fsb_stat st; if (GI.be.stat(GI.be.ctx, S->pool + S->d[i].key_off, &st) != 0) return;
        h.stamp_dir[i] = i; h.stamp_mtime[i] = (uint32_t)st.mtime_unix; h.nstamp = i + 1u;
    }
    int fd = -1;
    if (GI.be.open(GI.be.ctx, GI.file, SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &fd) != 0) return;
    const int bad = gi_wr(fd, &h, sizeof h) || gi_wr(fd, S->pool, S->pool_n) || gi_wr(fd, S->e, sizeof(gi_ent) * S->e_n) || gi_wr(fd, S->d, sizeof(gi_dir) * S->d_n) || gi_wr(fd, "SA2VEND!", 8);
    GI.be.close(GI.be.ctx, fd);
    gi_say("VFSINDEX saved %s: %u dirs, %u entries%s", GI.file, S->d_n, S->e_n, bad ? " (WRITE FAILED)" : "");
}
/* 1 = set S now holds the persisted index and every stamp still matches */
static int gi_load(gi_set *S) {
    int fd = -1; if (!GI.persist || GI.be.open(GI.be.ctx, GI.file, SA2V_FSB_RD, &fd) != 0) return 0;
    gi_hdr h; int ok = 0;
    do {
        if (gi_rd(fd, &h, sizeof h) || memcmp(h.magic, GI_MAGIC, 8) || h.version != 1 || h.depth != (uint32_t)GI.depth_max || h.root_len != strlen(GI.root) || memcmp(h.root, GI.root, h.root_len)) break;
        if (h.pool_n > GI_POOL || h.e_n > GI_MAX_ENT || h.d_n > GI_HT / 2u || !h.d_n || h.nstamp > GI_NSTAMP) break;
        if (gi_rd(fd, S->pool, h.pool_n) || gi_rd(fd, S->e, sizeof(gi_ent) * h.e_n) || gi_rd(fd, S->d, sizeof(gi_dir) * h.d_n)) break;
        char end[8]; if (gi_rd(fd, end, 8) || memcmp(end, "SA2VEND!", 8)) break;
        int bad = 0;
        for (uint32_t i = 0; i < h.d_n && !bad; i++) if (S->d[i].key_off >= h.pool_n || S->d[i].first + S->d[i].n > h.e_n) bad = 1;
        for (uint32_t i = 0; i < h.e_n && !bad; i++) if (S->e[i].name_off >= h.pool_n) bad = 1;
        for (uint32_t i = 0; i < h.nstamp && !bad; i++) {          /* the first directories (root, level 1, level 2): same modification time as when the file was written */
            sa2v_fsb_stat st; if (h.stamp_dir[i] >= h.d_n || GI.be.stat(GI.be.ctx, S->pool + S->d[h.stamp_dir[i]].key_off, &st) != 0 || (uint32_t)st.mtime_unix != h.stamp_mtime[i]) bad = 1;
        }
        if (bad) break;
        S->pool_n = h.pool_n; S->e_n = h.e_n; S->d_n = h.d_n; memset((void *)S->ht, 0, sizeof S->ht);
        for (uint32_t i = 1; i <= h.d_n; i++) gi_ht_insert(S, i);
        ok = 1;
    } while (0);
    GI.be.close(GI.be.ctx, fd);
    return ok;
}
/* pt1204 (Jast: "takes ages to get past the first Now Loading screen; freezes briefly"): with a loaded index the thread used to list the whole
 * tree again at every boot (pu22 boot log: 59.3 s of sceIoDread, slowest gd_PC/event 24.2 s), right while the game, the shader prefetch (done at
 * 54 s) and the first Now Loading read the card: first load 10.1 s, boot_stage frame 2 waited 9.9 s. A file added to or removed from a directory
 * changes that directory's modification time, and every indexed directory except the root has its time in its parent's listing (the root's is
 * stamp 0), so one stat per directory (122 on the card) proves the saved index current. Mode (run.cfg vfs_index_refresh): 1 = stat check, the full
 * listing only when a directory changed (default); 2 = always list again (the pu22 behaviour); 0 = never refresh. Returns the directories whose
 * time differs or that cannot be checked (0 = the index is current). */
int sa2v_vfs_index_refresh = 1;
static uint32_t gi_changed_dirs(const gi_set *S, char *first, size_t cap) {
    uint32_t bad = 0; first[0] = 0;
    for (uint32_t i = 1; i < S->d_n; i++) {                   /* d[0] = the root (checked by the stamps) */
        const char *path = S->pool + S->d[i].key_off; const char *sl = strrchr(path, '/');
        int ok = 0;
        if (sl && (size_t)(sl - path) < SA2V_VFS_PATH_MAX) {
            char parent[SA2V_VFS_PATH_MAX]; memcpy(parent, path, (size_t)(sl - path)); parent[sl - path] = 0;
            const int pi = gi_find_dir(S, parent);
            if (pi >= 0) {
                const gi_dir *pd = &S->d[pi]; const gi_ent *e = NULL;
                for (uint32_t k = 0; k < pd->n && !e; k++) if (!strcmp(S->pool + S->e[pd->first + k].name_off, sl + 1)) e = &S->e[pd->first + k];
                sa2v_fsb_stat st;
                ok = e && e->is_dir && GI.be.stat(GI.be.ctx, path, &st) == 0 && st.is_dir && (uint32_t)st.mtime_unix == e->mtime;
            }
        }
        if (!ok) { if (!bad++) snprintf(first, cap, "%s", path); }
    }
    return bad;
}
static int gi_second(void) {                                 /* the second set for a refresh listing (1 = ready) */
    extern void *sa2v_vfs_index_alloc(size_t); void *blk = sa2v_vfs_index_alloc(GI_POOL + sizeof(gi_ent) * GI_MAX_ENT + sizeof(gi_dir) * (GI_HT / 2u));
    if (!blk) { gi_say("VFSINDEX refresh skipped: no memory for a second set"); return 0; }
    GS[1].pool = (char *)blk; GS[1].e = (gi_ent *)((uint8_t *)blk + GI_POOL); GS[1].d = (gi_dir *)((uint8_t *)blk + GI_POOL + sizeof(gi_ent) * GI_MAX_ENT);
    return 1;
}
static void gi_thread(void *arg) {
    (void)arg;
    if (GI.prio > 0 && sa2v_plat_set_prio) sa2v_plat_set_prio(GI.prio);
    if (sa2v_plat_set_cores) sa2v_plat_set_cores(6u);   /* cores 1-2 only (core-0 audit Q1, 2026-12-11) */
    const uint64_t t0 = sa2v_plat_mono_us(), c0 = sa2v_plat_thread_cpu_us ? sa2v_plat_thread_cpu_us() : 0;
    int loaded = 0;
    { const uint64_t l0 = sa2v_plat_mono_us();
      if (gi_load(&GS[0])) { loaded = 1; sa2v_vfs_index_dirs = GS[0].d_n; sa2v_vfs_index_entries = GS[0].e_n; sa2v_vfs_index_loaded = 1; __atomic_store_n(&GI_live, &GS[0], __ATOMIC_RELEASE); }
      sa2v_vfs_index_load_us = sa2v_plat_mono_us() - l0;
      if (GI.persist) gi_say("VFSINDEX %s in %.1f ms (%u dirs, %u entries)", loaded ? "loaded from the card" : "no usable saved index", sa2v_vfs_index_load_us / 1000.0, GS[0].d_n, GS[0].e_n); }
    if (loaded && !GS[1].pool && sa2v_vfs_index_refresh == 2 && !gi_second()) goto done;   /* the full refresh needs a second set */
    if (!loaded) {
        gi_build(&GS[0], 1);
        sa2v_vfs_index_skipped = GI.skipped; gi_save(&GS[0]);
    } else if (sa2v_vfs_index_refresh != 2) {
        const uint64_t v0 = sa2v_plat_mono_us(); char first[96];
        if (sa2v_vfs_index_refresh) gi_unverified = 1;       /* from now on an index miss is confirmed with a stat (this session keeps the loaded set) */
        const uint32_t changed = sa2v_vfs_index_refresh ? gi_changed_dirs(&GS[0], first, sizeof first) : 0;
        gi_say("VFSINDEX refresh check (mode %d): %u of %u directories changed%s%s, %.1f ms", sa2v_vfs_index_refresh, changed, GS[0].d_n,
               changed ? ", first " : "", changed ? first : "", (sa2v_plat_mono_us() - v0) / 1000.0);
        if (!changed && sa2v_vfs_index_refresh) gi_check_clean = 1;
        if (changed && (GS[1].pool || gi_second())) {        /* as before: list into the second set, rewrite the file for the next boot */
            gi_build(&GS[1], 0);
            gi_say("VFSINDEX refresh listing done, saved for the next boot");
            gi_save(&GS[1]);
        }
        sa2v_vfs_index_skipped = GI.skipped;
    } else {
        gi_build(&GS[1], 0);
        const int same = GS[0].d_n == GS[1].d_n && GS[0].e_n == GS[1].e_n && GS[0].pool_n == GS[1].pool_n && !memcmp(GS[0].pool, GS[1].pool, GS[0].pool_n) &&
                         !memcmp(GS[0].e, GS[1].e, sizeof(gi_ent) * GS[0].e_n) && !memcmp(GS[0].d, GS[1].d, sizeof(gi_dir) * GS[0].d_n);
        gi_say("VFSINDEX refresh listing %s the saved index", same ? "matches" : "DIFFERS from");
        if (!same) gi_save(&GS[1]);
        sa2v_vfs_index_skipped = GI.skipped;
    }
done:
    sa2v_vfs_index_us = sa2v_plat_mono_us() - t0; sa2v_vfs_index_cpu_us = sa2v_plat_thread_cpu_us ? sa2v_plat_thread_cpu_us() - c0 : 0;
    gi_say("VFSINDEX thread done: wall %.1f ms, cpu %.1f ms", sa2v_vfs_index_us / 1000.0, sa2v_vfs_index_cpu_us / 1000.0);
    __sync_synchronize(); sa2v_vfs_index_busy = 0;
}
#if defined(__arm__)
#  include <psp2/kernel/sysmem.h>
void *sa2v_vfs_index_alloc(size_t n) {
    void *base = NULL; const SceUID u = sceKernelAllocMemBlock("sa2v_vfsidx", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (int)((n + 0xFFFu) & ~0xFFFu), NULL);
    if (u < 0) return NULL;
    if (sceKernelGetMemBlockBase(u, &base) < 0) { sceKernelFreeMemBlock(u); return NULL; }
    return base;
}
#else
void *sa2v_vfs_index_alloc(size_t n) { return malloc(n); }
#endif
/* boot thread, VFS attached: start the index thread (1 = started, <= 0 = not: -1 bad call, -2 no memory, -3 thread, -4 no thread support).
 * persist: the file <parent of the game root>/vfsindex.bin (ux0:data/sa2v/vfsindex.bin); prio > 0: the thread's Vita priority (lower = more urgent; game threads run at 160) */
int sa2v_vfs_index_start(sa2v_vfs *v, int depth, int persist, int prio) {
    if (depth <= 0 || GI.v) return -1;
    if (!sa2v_plat_thread_create) return -4;
    const size_t bytes = GI_POOL + sizeof(gi_ent) * GI_MAX_ENT + sizeof(gi_dir) * (GI_HT / 2u);
    uint8_t *blk = (uint8_t *)sa2v_vfs_index_alloc(bytes);
    if (!blk) return -2;
    GS[0].pool = (char *)blk; GS[0].e = (gi_ent *)(blk + GI_POOL); GS[0].d = (gi_dir *)(blk + GI_POOL + sizeof(gi_ent) * GI_MAX_ENT);
    GI.be = v->be; GI.depth_max = depth; GI.persist = persist; GI.prio = prio; snprintf(GI.root, sizeof GI.root, "%s", v->game_root);
    { char *sl = strrchr(GI.root, '/'); const size_t pl = sl ? (size_t)(sl - GI.root) : 0; snprintf(GI.file, sizeof GI.file, "%.*s/vfsindex.bin", (int)pl, GI.root); }
    GI.v = v;                                               /* (readers see no directory until the first one is published) */
    sa2v_vfs_index_busy = 1;
    if (sa2v_plat_thread_create(gi_thread, NULL, 64u * 1024u, "sa2v_vfsidx") != 0) { GI.v = NULL; sa2v_vfs_index_busy = 0; return -3; }
    return 1;
}

/* list-cache peek: the cached listing of `dir` or -1 (never lists) */
static int dc_peek(const sa2v_vfs *v, const char *dir) {
    for (unsigned i = 0; i < DC_N; i++) if (g_dc[i].used && g_dc[i].v == v && !g_dc[i].nocache && !strcmp(g_dc[i].dir, dir)) return (int)i;
    return -1;
}
/* 1 found (out_name = real spelling, st filled), 0 missing, -1 ambiguous, -2 path too long. layer = the parent's layer
 * (SA2V_LAYER_GAME / _SAVE: its listing may be cached; 0: never). */
static int resolve_comp(sa2v_vfs *v, const char *parent, const char *comp, char *out_name, sa2v_fsb_stat *st, int layer) {
    int gi_miss = 0;
    if (layer == SA2V_LAYER_GAME) { const int gr = gi_resolve(v, parent, comp, out_name, st); if (gr != -3 && !(gr == 0 && gi_unverified)) return gr; gi_miss = gr == 0; }   /* the game tree index: no stat, no listing */
    int cached = cc_get(v, parent, comp, layer, out_name, st);
    if (cached) return cached > 0 ? 1 : 0;
    char path[SA2V_VFS_PATH_MAX];
    if (!join(path, sizeof path, parent, comp)) return -2;
    {   /* a cached listing of this directory already says "no such name" (the save layer: nearly every probe misses): no stat */
        const int d0 = layer ? dc_peek(v, parent) : -1;
        if (d0 >= 0) { const char *q = g_dc[d0].names; int any = 0; for (uint32_t k = 0; k < g_dc[d0].n && !any; k++, q += strlen(q) + 1) any = ieq(q, comp);
                       if (!any) { cc_put_missing(v, parent, comp, layer); return 0; } }
    }
    if (v->be.stat(v->be.ctx, path, st) == 0) { if (gi_miss) gi_stale(path); snprintf(out_name, 260, "%s", comp); cc_put(v, parent, comp, out_name, layer, st); return 1; }
    if (gi_miss) { cc_put_missing(v, parent, comp, layer); return 0; }   /* the index already did the case-fold scan: no listing for an index miss */
    fold_t f; f.want = comp; f.hits = 0;
    int d = layer ? dc_get(v, parent, layer == SA2V_LAYER_SAVE) : -1;
    if (d == -2) return 0;                                  /* the parent cannot be listed: as be.list failing below */
    int listed = d >= 0;
    if (d >= 0) {
        const char *q = g_dc[d].names;
        for (uint32_t k = 0; k < g_dc[d].n; k++, q += strlen(q) + 1) if (fold_cb(&f, q, 0, 0, 0)) break;
    } else {
        v->st.dir_lists++;
        if (v->be.list(v->be.ctx, parent, fold_cb, &f) != 0) return 0;
        listed = 1;
    }
    if (f.hits > 1) return -1;
    if (f.hits == 0) { if (listed) cc_put_missing(v, parent, comp, layer); return 0; }
    if (!join(path, sizeof path, parent, f.hit) || v->be.stat(v->be.ctx, path, st) != 0) return 0;
    snprintf(out_name, 260, "%s", f.hit); cc_put(v, parent, comp, out_name, layer, st);
    return 1;
}

/* Walk rel under root. OK: host = real path, st = stat of the target. NOT_FOUND: host = best literal path. */
static int resolve_under(sa2v_vfs *v, const char *root, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st) {
    const int layer = root == v->game_root ? SA2V_LAYER_GAME : root == v->save_root ? SA2V_LAYER_SAVE : 0;
    if (strlen(root) + 1 >= cap) return SA2V_VFS_TOO_LONG;
    strcpy(host, root);
    if (!*rel) return v->be.stat(v->be.ctx, root, st) == 0 ? SA2V_VFS_OK : SA2V_VFS_NOT_FOUND;
    const char *p = rel;
    while (*p) {
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - s);
        if (*p == '/') p++;
        if (!len) continue;
        char comp[260], real[260];
        if (len >= sizeof comp) return SA2V_VFS_TOO_LONG;
        memcpy(comp, s, len); comp[len] = 0;
        int r = resolve_comp(v, host, comp, real, st, layer);
        if (r == -1) return SA2V_VFS_AMBIGUOUS;
        if (r == -2) return SA2V_VFS_TOO_LONG;
        if (r == 0 || (*p && !st->is_dir)) {
            char tmp[SA2V_VFS_PATH_MAX];
            if (!join(tmp, sizeof tmp, host, r == 0 ? comp : real)) return SA2V_VFS_TOO_LONG;
            strcpy(host, tmp);
            if (*p && strlen(host) + 1 + strlen(p) + 1 < cap) { strcat(host, "/"); strcat(host, p); }
            return SA2V_VFS_NOT_FOUND;
        }
        char tmp[SA2V_VFS_PATH_MAX];
        if (!join(tmp, sizeof tmp, host, real)) return SA2V_VFS_TOO_LONG;
        strcpy(host, tmp);
    }
    return SA2V_VFS_OK;
}

int sa2v_vfs_resolve_in(sa2v_vfs *v, int layer, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st) {
    return resolve_under(v, layer == SA2V_LAYER_SAVE ? v->save_root : v->game_root, rel, host, cap, st);
}

/* Lookup cache. Each open resolved every path component in both layers (a stat per component, a directory listing
 * on a case miss): ~70 ms per CreateFileA on the Vita (PROF, evidence/sa2v-vita-03). The game layer never changes;
 * the save layer changes only through this module and sa2v_files.c, which clear the cache (sa2v_vfs_cache_clear). */
#define LC_N 512
static struct { char rel[160]; char host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int layer, status, used; const sa2v_vfs *v; } g_lc[LC_N];
static unsigned lc_hash(const char *s) { unsigned h = 2166136261u; for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u; return h % LC_N; }
static void rc_clear(void);
static void save_rc_clear(void);
void sa2v_vfs_cache_clear(void) { for (unsigned i = 0; i < LC_N; i++) g_lc[i].used = 0; rc_clear(); save_rc_clear(); dc_clear_save(); cc_clear_save(); }
static int locate_uncached(sa2v_vfs *v, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st, int *status);
/* mods overlay (native/sa2v_skins.c): a read-only redirect consulted before both layers and the cache */
int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
/* optional backend wrapper (native/sa2v_voiceover.c): applied once per VFS at its first open; sa2v_vfs_vsize answers the
 * virtual size of a descriptor it serves (-1 = a plain file) so the cached size is the virtual one */
void (*sa2v_vfs_be_wrap)(sa2v_fsb *be);
int64_t (*sa2v_vfs_vsize)(int fd);
/* stat results of redirect targets (skin / UI / preview files on the card: read-only while the game runs). The redirect
 * itself is asked on every lookup (its table changes when a skin is chosen); only the existence check of its answer is
 * remembered, so a redirected open costs one backend call (the open) instead of two. Cleared with the lookup cache. */
#define RC_N 64
static struct { char host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int rc, used; const sa2v_vfs *v; } g_rc[RC_N];
static int redirect_stat(sa2v_vfs *v, const char *host, sa2v_fsb_stat *st) {
    unsigned i = lc_hash(host) % RC_N;
    if (g_rc[i].used && g_rc[i].v == v && !strcmp(g_rc[i].host, host)) { *st = g_rc[i].st; return g_rc[i].rc; }
    v->st.redirect_stats++;
    int rc = v->be.stat(v->be.ctx, host, st);
    if (strlen(host) < sizeof g_rc[i].host) { strcpy(g_rc[i].host, host); g_rc[i].st = *st; g_rc[i].rc = rc; g_rc[i].v = v; g_rc[i].used = 1; }
    return rc;
}
static void rc_clear(void) { for (unsigned i = 0; i < RC_N; i++) g_rc[i].used = 0; }
int sa2v_vfs_locate(sa2v_vfs *v, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st, int *status) {
    if (sa2v_vfs_redirect && sa2v_vfs_redirect(rel, host, cap)) {
        sa2v_fsb_stat st3;
        if (redirect_stat(v, host, &st3) == 0 && !st3.is_dir) {
            if (st) *st = st3; if (status) *status = SA2V_VFS_OK;
            return SA2V_LAYER_GAME;                         /* read-only like the game layer: writes copy up */
        }
    }
    unsigned i = lc_hash(rel);
    if (strlen(rel) < sizeof g_lc[i].rel && g_lc[i].used && g_lc[i].v == v && !strcmp(g_lc[i].rel, rel) && strlen(g_lc[i].host) < cap) {
        strcpy(host, g_lc[i].host); if (st) *st = g_lc[i].st; if (status) *status = g_lc[i].status;
        return g_lc[i].layer;
    }
    sa2v_fsb_stat st2; int status2 = 0;
    int layer = locate_uncached(v, rel, host, cap, &st2, &status2);
    if (st) *st = st2; if (status) *status = status2;
    if (strlen(rel) < sizeof g_lc[i].rel && strlen(host) < sizeof g_lc[i].host) {
        strcpy(g_lc[i].rel, rel); strcpy(g_lc[i].host, host); g_lc[i].st = st2; g_lc[i].layer = layer; g_lc[i].status = status2;
        g_lc[i].v = v; g_lc[i].used = 1;
    }
    return layer;
}
static int locate_uncached(sa2v_vfs *v, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st, int *status) {
    char h2[SA2V_VFS_PATH_MAX];
    int rs = resolve_under(v, v->save_root, rel, host, cap, st);
    if (rs == SA2V_VFS_OK) { if (status) *status = rs; return SA2V_LAYER_SAVE; }
    if (rs == SA2V_VFS_AMBIGUOUS || rs == SA2V_VFS_TOO_LONG) { if (status) *status = rs; return SA2V_LAYER_NONE; }
    int rg = resolve_under(v, v->game_root, rel, h2, sizeof h2, st);
    if (rg == SA2V_VFS_OK) { snprintf(host, cap, "%s", h2); if (status) *status = rg; return SA2V_LAYER_GAME; }
    if (status) *status = rg;
    if (rg == SA2V_VFS_NOT_FOUND) snprintf(host, cap, "%s", h2);
    return SA2V_LAYER_NONE;
}

int sa2v_vfs_prepare_write(sa2v_vfs *v, const char *rel, char *save_host, size_t cap) {
    sa2v_vfs_cache_clear();                                 /* the save layer is about to change */
    cc_clear_vfs(v);                                         /* directory components in either layer may be created below */
    char comps[COMP_MAX][260]; int n = 0;
    for (const char *p = rel; *p;) {
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - s);
        if (*p == '/') p++;
        if (!len) continue;
        if (n >= COMP_MAX || len >= 260) return SA2V_VFS_TOO_LONG;
        memcpy(comps[n], s, len); comps[n][len] = 0; n++;
    }
    if (!n) return SA2V_VFS_BAD;
    char save_cur[SA2V_VFS_PATH_MAX], game_cur[SA2V_VFS_PATH_MAX], tmp[SA2V_VFS_PATH_MAX], sn[260], gn[260];
    sa2v_fsb_stat sst, gst;
    snprintf(save_cur, sizeof save_cur, "%s", v->save_root);
    snprintf(game_cur, sizeof game_cur, "%s", v->game_root);
    int game_ok = 1;
    v->be.mkdir(v->be.ctx, save_cur);                     /* the save root itself is created on demand */
    for (int i = 0; i < n; i++) {
        int rs = resolve_comp(v, save_cur, comps[i], sn, &sst, 0);   /* (the save layer is changing here) */
        int rg = game_ok ? resolve_comp(v, game_cur, comps[i], gn, &gst, SA2V_LAYER_GAME) : 0;
        if (rs == -1 || rg == -1) return SA2V_VFS_AMBIGUOUS;
        if (rs == -2 || rg == -2) return SA2V_VFS_TOO_LONG;
        const char *name = rs == 1 ? sn : (rg == 1 ? gn : comps[i]);
        if (!join(tmp, sizeof tmp, save_cur, name)) return SA2V_VFS_TOO_LONG;
        if (i < n - 1) {
            if (rs == 1) { if (!sst.is_dir) return SA2V_VFS_BAD; }
            else v->be.mkdir(v->be.ctx, tmp);             /* spelling taken from the game root when it has the directory */
            strcpy(save_cur, tmp);
            if (rg == 1 && gst.is_dir) { if (!join(tmp, sizeof tmp, game_cur, gn)) return SA2V_VFS_TOO_LONG; strcpy(game_cur, tmp); }
            else game_ok = 0;
        } else {
            if (strlen(tmp) >= cap) return SA2V_VFS_TOO_LONG;
            strcpy(save_host, tmp);
        }
    }
    return SA2V_VFS_OK;
}

/* ------------------------------------------------------------------------------------ open / close / copy */
int sa2v_vfs_copy(sa2v_vfs *v, const char *from, const char *to) {
    int a = -1, b = -1, rc = 0;
    if (v->be.open(v->be.ctx, from, SA2V_FSB_RD, &a) != 0) return -1;
    if (v->be.open(v->be.ctx, to, SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &b) != 0) { v->be.close(v->be.ctx, a); return -1; }
    char buf[4096];
    for (;;) {
        int32_t n = v->be.read(v->be.ctx, a, buf, sizeof buf);
        if (n < 0) { rc = -1; break; }
        if (n == 0) break;
        int32_t w = 0;
        while (w < n) { int32_t k = v->be.write(v->be.ctx, b, buf + w, (uint32_t)(n - w)); if (k <= 0) { rc = -1; break; } w += k; }
        if (rc) break;
    }
    v->be.close(v->be.ctx, a); v->be.close(v->be.ctx, b);
    v->st.copyups++;
    return rc;
}

int sa2v_vfs_sync_pos(sa2v_vfs *v, sa2v_vfs_file *f) {
    if (f->fd <= -2) return 0;
    if (f->os_pos == f->pos) { v->st.seeks_skipped++; return 0; }
    v->st.seeks++;
    int64_t np = v->be.seek(v->be.ctx, f->fd, f->pos, 0);
    if (np < 0) { f->os_pos = -1; return (int)np; }
    f->os_pos = np;
    return 0;
}

/* Wave 39: tiny RAM read cache for read-only SAVEDATA opens (e.g. File Select polling SONIC2B__S00..S10 every 10 frames).
 * Eliminates 35-100 ms synchronous SD card open/read/close spikes on File Select; invalidated by sa2v_vfs_cache_clear() on every write/delete/rename. */
#define SAVE_RC_N   16
#define SAVE_RC_MAX 65536u
static struct {
    char host[SA2V_VFS_PATH_MAX];
    const sa2v_vfs *v;
    uint8_t *buf;
    uint32_t size, cap, age;
    uint16_t refs;
    uint8_t valid;
} g_save_rc[SAVE_RC_N];
static uint32_t g_save_rc_age;
static void save_rc_clear(void) {
    for (int i = 0; i < SAVE_RC_N; i++) g_save_rc[i].valid = 0;
}
static int save_rc_open(sa2v_vfs *v, const char *host, int64_t sz_hint, uint32_t *out_sz) {
    if (sz_hint <= 0 || sz_hint > (int64_t)SAVE_RC_MAX) return -1;
    for (int i = 0; i < SAVE_RC_N; i++) {
        if (g_save_rc[i].valid && g_save_rc[i].v == v && !strcmp(g_save_rc[i].host, host)) {
            g_save_rc[i].age = ++g_save_rc_age;
            g_save_rc[i].refs++;
            *out_sz = g_save_rc[i].size;
            return -2 - i;
        }
    }
    int w = -1;
    for (int i = 0; i < SAVE_RC_N; i++) if (!g_save_rc[i].valid && g_save_rc[i].refs == 0) { w = i; break; }
    if (w < 0) {
        for (int i = 0; i < SAVE_RC_N; i++) if (g_save_rc[i].refs == 0 && (w < 0 || g_save_rc[i].age < g_save_rc[w].age)) w = i;
    }
    if (w < 0) return -1;
    int rfd = -1;
    if (v->be.open(v->be.ctx, host, SA2V_FSB_RD, &rfd) != 0) return -1;
    uint32_t cap = (uint32_t)sz_hint;
    if (cap < 4096u) cap = 4096u;
    if (g_save_rc[w].cap < cap) {
        uint8_t *nb = realloc(g_save_rc[w].buf, cap);
        if (!nb) { v->be.close(v->be.ctx, rfd); return -1; }
        g_save_rc[w].buf = nb; g_save_rc[w].cap = cap;
    }
    uint32_t got = 0; int err = 0;
    while (got < g_save_rc[w].cap) {
        int32_t n = v->be.read(v->be.ctx, rfd, g_save_rc[w].buf + got, g_save_rc[w].cap - got);
        if (n < 0) { err = 1; break; }
        if (n == 0) break;
        got += (uint32_t)n;
    }
    if (!err && got == g_save_rc[w].cap) {
        uint8_t extra;
        if (v->be.read(v->be.ctx, rfd, &extra, 1) > 0) err = 1;   /* larger than hint/cap: fall back to normal fd */
    }
    v->be.close(v->be.ctx, rfd);
    if (err) { g_save_rc[w].valid = 0; return -1; }
    snprintf(g_save_rc[w].host, sizeof g_save_rc[w].host, "%s", host);
    g_save_rc[w].v = v; g_save_rc[w].size = got; g_save_rc[w].valid = 1;
    g_save_rc[w].age = ++g_save_rc_age; g_save_rc[w].refs = 1;
    *out_sz = got;
    return -2 - w;
}
int sa2v_vfs_save_rc_read(int fd, int64_t start, uint8_t *dst, uint32_t n, uint32_t *got) {
    if (fd > -2) return 0;
    const int idx = -2 - fd;
    if (idx < 0 || idx >= SAVE_RC_N || !g_save_rc[idx].buf) return 0;
    const uint32_t sz = g_save_rc[idx].size;
    if (start < 0 || start >= (int64_t)sz) { *got = 0; return 1; }
    const uint32_t left = sz - (uint32_t)start, take = n < left ? n : left;
    if (take) memcpy(dst, g_save_rc[idx].buf + start, take);
    *got = take;
    return 1;
}

/* ------------------------------------------------------------------------------------ atomic save writes (Jast 2026-11-16: playtester lost a Chao garden after a crash)
 * A truncating write-open of a SAVEDATA file used to truncate the real file at once, so a crash before the game finished writing left a short or empty save
 * and the game started a fresh garden / profile. Now such an open writes to <file>.sa2vtmp and the close commits it:
 *   1. the first commit of a file in a boot copies the file as it was into a chain of boot snapshots <file>.sa2vboot1 .. 3 (newest first);
 *   2. every commit moves the previous file to <file>.sa2vbak (only when it is not empty), then renames the temp file onto the real name;
 *   3. a read or write open of a save file that is missing or EMPTY while a .sa2vbak exists restores the backup first (a crash between the two renames,
 *      or a truncated file written by an older build).
 * Nothing is ever deleted except the previous backups being replaced. The guest sees the same file semantics (size 0 after the truncating open, the data after the close). */
static int save_data_path(const char *rel) {
    for (const char *q = rel; *q; q++)
        if ((q == rel || q[-1] == '/') && (q[0] == 'S' || q[0] == 's') && ieqn(q, "SAVEDATA/", 9)) return 1;
    return 0;
}
int sa2v_vfs_is_save_path(const char *rel) { return save_data_path(rel); }
static char g_atomic_final[SA2V_VFS_FILES][SA2V_VFS_PATH_MAX];
#define SAVE_BOOT_KEEP 3
static char g_boot_done[64][SA2V_VFS_PATH_MAX]; static int g_boot_done_n;
static void save_snapshot_boot(sa2v_vfs *v, const char *fin, const sa2v_fsb_stat *st) {
    if (st->size <= 0) return;
    for (int i = 0; i < g_boot_done_n; i++) if (!strcmp(g_boot_done[i], fin)) return;
    if (g_boot_done_n < 64) snprintf(g_boot_done[g_boot_done_n++], SA2V_VFS_PATH_MAX, "%s", fin);
    char a[SA2V_VFS_PATH_MAX], b[SA2V_VFS_PATH_MAX];
    snprintf(a, sizeof a, "%s.sa2vboot%d", fin, SAVE_BOOT_KEEP); v->be.unlink(v->be.ctx, a);
    for (int k = SAVE_BOOT_KEEP - 1; k >= 1; k--) {
        snprintf(a, sizeof a, "%s.sa2vboot%d", fin, k); snprintf(b, sizeof b, "%s.sa2vboot%d", fin, k + 1);
        v->be.rename(v->be.ctx, a, b);
    }
    snprintf(a, sizeof a, "%s.sa2vboot1", fin);
    { const uint32_t cu = v->st.copyups; sa2v_vfs_copy(v, fin, a); v->st.copyups = cu; }   /* not a game-layer copy-up */
}
static void save_commit(sa2v_vfs *v, const char *tmp, const char *fin) {
    sa2v_fsb_stat st;
    if (v->be.stat(v->be.ctx, fin, &st) == 0) {
        save_snapshot_boot(v, fin, &st);
        if (st.size > 0) {
            char bak[SA2V_VFS_PATH_MAX]; snprintf(bak, sizeof bak, "%s.sa2vbak", fin);
            v->be.unlink(v->be.ctx, bak);
            v->be.rename(v->be.ctx, fin, bak);
        } else v->be.unlink(v->be.ctx, fin);
    }
    if (v->be.rename(v->be.ctx, tmp, fin) != 0) {          /* a backend that cannot replace: the destination is gone already (moved to the backup) */
        v->be.unlink(v->be.ctx, fin);
        v->be.rename(v->be.ctx, tmp, fin);
    }
}
/* A read or write open of a save that is missing or EMPTY while <file>.sa2vbak exists restores the backup first. Returns 1 when it moved a backup into place.
 * COST RULE (freeze-repro 2026-11-17): this runs for every SAVEDATA open whose file is missing or empty (the menus probe SONIC2B__S00..S10 and poll the file select),
 * so it must stay read-only on the common path: one stat of the backup, NO sa2v_vfs_prepare_write (it clears every lookup / directory cache and mkdirs the save root
 * on each call: ~40 extra backend stats and a cold path cache per probe, 7x the stats of a menu boot on the host). The healthy case (file present, size > 0) never gets here. */
static int save_recover(sa2v_vfs *v, const char *rel) {
    char shost[SA2V_VFS_PATH_MAX], bak_rel[SA2V_VFS_PATH_MAX], bak[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st, sb;
    const int rs = sa2v_vfs_resolve_in(v, SA2V_LAYER_SAVE, rel, shost, sizeof shost, &st);   /* NOT_FOUND: shost = the literal path */
    if (rs != SA2V_VFS_OK && rs != SA2V_VFS_NOT_FOUND) return 0;
    if (rs == SA2V_VFS_OK && (st.is_dir || st.size > 0)) return 0;
    if (snprintf(bak_rel, sizeof bak_rel, "%s.sa2vbak", rel) >= (int)sizeof bak_rel) return 0;
    /* Wave 39: check .sa2vbak through the cached save directory listing (0 SD syscalls when absent on File Select!) */
    const int rb = sa2v_vfs_resolve_in(v, SA2V_LAYER_SAVE, bak_rel, bak, sizeof bak, &sb);
    if (rb != SA2V_VFS_OK || sb.is_dir || sb.size <= 0) return 0;
    if (rs == SA2V_VFS_OK) v->be.unlink(v->be.ctx, shost);
    if (v->be.rename(v->be.ctx, bak, shost) != 0) { const uint32_t cu = v->st.copyups; const int rc = sa2v_vfs_copy(v, bak, shost); v->st.copyups = cu; if (rc != 0) return 0; }
    return 1;
}

/* final-menuret r5 (Vita final1205h, open_log=20): a menu song's backend open on the CRI file thread took 107-124 ms (MT_riders_1.ADX at 120.621
 * and 135.903), and the main thread stood still for that time (Kart return: no main-menu tick from 135.768 to 135.909). The thread holds the CRI
 * file-system lock (EnterCriticalSection [0x1763C04], 0x7DA420) around the open (0x7D3780 -> 0x7D3440 -> CreateFileA at 0x7D381C, VERIFIED by
 * disassembly), so every main-thread CRI call waits for the card. Keep the descriptors of closed .adx music files open (run.cfg adx_keep=N,
 * default 8, max 16, 0 = off): a read-only game file cannot change while the game runs, so reopening the same host path reuses the descriptor (the
 * position is unknown: os_pos -1 makes the first read seek). LRU; an evicted descriptor is closed then. Virtual files (sa2v_vfs_vsize) are
 * never kept. All VFS entries are serialised (runtime lock, vfs_gate in sa2v_files.c). */
void (*sa2v_vfs_lat_open)(const char *host, int reused, uint32_t open_us);   /* MUSICLAT (runtime/native/sa2v_musiclat.c, run.cfg music_lat): NULL = off */
uint64_t (*sa2v_vfs_lat_clock)(void);
int sa2v_vfs_adx_keep = 8;   /* r6: 8 (final1205i: 4 evicted one at the shop close, and that eviction's close waited 114.9 ms on the card) */
#define KO_N 16
static struct { char host[SA2V_VFS_PATH_MAX]; int fd; uint32_t age; const sa2v_vfs *v; } g_ko[KO_N];
static uint32_t g_ko_age;
static char g_slot_adx[SA2V_VFS_FILES][SA2V_VFS_PATH_MAX];   /* host path of an open, keepable .adx file ("" = not keepable) */
sa2v_vfs_keep_st sa2v_vfs_keep_stats;
static void ko_forget(const sa2v_vfs *v) {
    for (int i = 0; i < KO_N; i++) if (g_ko[i].v == v) { g_ko[i].v = NULL; g_ko[i].fd = -1; }
    memset(g_slot_adx, 0, sizeof g_slot_adx);
}
static int ko_keepable(const char *host) {
    const size_t n = strlen(host);
    return n > 4 && host[n - 4] == '.' && lower(host[n - 3]) == 'a' && lower(host[n - 2]) == 'd' && lower(host[n - 1]) == 'x';
}
static int ko_take(const sa2v_vfs *v, const char *host) {     /* a kept descriptor of this host path, or -1 */
    for (int i = 0; i < KO_N; i++) if (g_ko[i].v == v && g_ko[i].fd >= 0 && !strcmp(g_ko[i].host, host)) {
        const int fd = g_ko[i].fd; g_ko[i].fd = -1; g_ko[i].v = NULL; return fd;
    }
    return -1;
}
static int ko_put(sa2v_vfs *v, const char *host, int fd) {     /* 1 = kept (the caller must not close fd) */
    const int n = sa2v_vfs_adx_keep < 0 ? 0 : sa2v_vfs_adx_keep > KO_N ? KO_N : sa2v_vfs_adx_keep;
    if (!n) return 0;
    int w = -1;
    for (int i = 0; i < n; i++) if (!g_ko[i].v || g_ko[i].fd < 0) { w = i; break; }
    if (w < 0) {                                               /* full: evict the oldest */
        w = 0;
        for (int i = 1; i < n; i++) if (g_ko[i].age < g_ko[w].age) w = i;
        g_ko[w].v->be.close(g_ko[w].v->be.ctx, g_ko[w].fd);    /* (be is the same table the descriptor came from) */
        sa2v_vfs_keep_stats.evicted++;
    }
    snprintf(g_ko[w].host, sizeof g_ko[w].host, "%s", host);
    g_ko[w].fd = fd; g_ko[w].v = v; g_ko[w].age = ++g_ko_age;
    sa2v_vfs_keep_stats.kept++;
    return 1;
}

/* RG5 music_early (run.cfg music_early=1): open a song's .adx now and keep the descriptor (adx_keep pool) after reading its first read_bytes,
 * so the game's own open of the same host path later is a reuse (no card open) and its first blocks come from the card cache.
 * Vita pt1205jf MUSICLAT: the held stage song's open took 161 ms of card time (kept 0) at state 7. 1 = kept now, 0 = already kept, < 0 = not done. */
int sa2v_vfs_adx_prewarm(sa2v_vfs *v, const char *rel, uint32_t read_bytes) {
    char host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    if (sa2v_vfs_adx_keep <= 0) return -1;
    const int layer = sa2v_vfs_locate(v, rel, host, sizeof host, &st, &status);
    if (!layer || st.is_dir || !ko_keepable(host)) return -2;
    for (int i = 0; i < KO_N; i++) if (g_ko[i].v == v && g_ko[i].fd >= 0 && !strcmp(g_ko[i].host, host)) return 0;
    int fd = -1;
    if (v->be.open(v->be.ctx, host, SA2V_FSB_RD, &fd)) return -3;
    static uint8_t buf[32768];
    for (uint32_t got = 0; got < read_bytes; ) { const int32_t n = v->be.read(v->be.ctx, fd, buf, sizeof buf); if (n <= 0) break; got += (uint32_t)n; }
    if (!ko_put(v, host, fd)) { v->be.close(v->be.ctx, fd); return -4; }
    return 1;
}
void sa2v_vfs_close_slot(sa2v_vfs *v, int slot) {
    if (slot < 0 || slot >= SA2V_VFS_FILES || !v->files[slot].used) return;
    if (v->files[slot].fd <= -2) {
        const int idx = -2 - v->files[slot].fd;
        if (idx >= 0 && idx < SAVE_RC_N && g_save_rc[idx].refs > 0) g_save_rc[idx].refs--;
        g_slot_adx[slot][0] = 0; g_atomic_final[slot][0] = 0;
        v->files[slot].used = 0; v->files[slot].fd = -1;
        return;
    }
    if (g_slot_adx[slot][0]) {
        const int kept = !v->files[slot].writable && ko_put(v, g_slot_adx[slot], v->files[slot].fd);
        g_slot_adx[slot][0] = 0;
        if (kept) { v->files[slot].used = 0; v->files[slot].fd = -1; return; }
    }
    if (g_atomic_final[slot][0]) {
        if (v->be.flush) v->be.flush(v->be.ctx, v->files[slot].fd);
        v->be.close(v->be.ctx, v->files[slot].fd);
        char tmp[SA2V_VFS_PATH_MAX]; snprintf(tmp, sizeof tmp, "%s.sa2vtmp", g_atomic_final[slot]);
        save_commit(v, tmp, g_atomic_final[slot]);
        g_atomic_final[slot][0] = 0;
        v->files[slot].used = 0; v->files[slot].fd = -1;
        return;
    }
    v->be.close(v->be.ctx, v->files[slot].fd);
    v->files[slot].used = 0; v->files[slot].fd = -1;
}

#define GENERIC_READ_  0x80000000u
#define GENERIC_WRITE_ 0x40000000u
#define GENERIC_ALL_   0x10000000u
enum { CREATE_NEW = 1, CREATE_ALWAYS, OPEN_EXISTING, OPEN_ALWAYS, TRUNCATE_EXISTING };

static int map_err(int e) {
    switch (e) {
    case SA2V_FSB_E_NOENT: return SA2V_ERR_FILE_NOT_FOUND;
    case SA2V_FSB_E_EXIST: return SA2V_ERR_FILE_EXISTS;
    case SA2V_FSB_E_NOTDIR: return SA2V_ERR_PATH_NOT_FOUND;
    default: return SA2V_ERR_ACCESS_DENIED;
    }
}

/* ERROR_FILE_NOT_FOUND when the parent directory exists, else ERROR_PATH_NOT_FOUND */
static uint32_t missing_err(sa2v_vfs *v, const char *rel) {
    char parent[SA2V_VFS_PATH_MAX], host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    snprintf(parent, sizeof parent, "%s", rel);
    char *sl = strrchr(parent, '/');
    if (!sl) return SA2V_ERR_FILE_NOT_FOUND;               /* directly in the root */
    *sl = 0;
    int layer = sa2v_vfs_locate(v, parent, host, sizeof host, &st, &status);
    return layer && st.is_dir ? SA2V_ERR_FILE_NOT_FOUND : SA2V_ERR_PATH_NOT_FOUND;
}

int sa2v_vfs_open(sa2v_vfs *v, const char *rel, uint32_t access, uint32_t disp, uint32_t *err) {
    char host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    *err = 0;
    if (sa2v_vfs_be_wrap && g_be_wrapped != v) { g_be_wrapped = v; sa2v_vfs_be_wrap(&v->be); }
    if (disp < CREATE_NEW || disp > TRUNCATE_EXISTING || !*rel) { *err = SA2V_ERR_INVALID_PARAMETER; return -1; }
    int slot = -1;
    for (int i = 0; i < SA2V_VFS_FILES; i++) if (!v->files[i].used) { slot = i; break; }
    if (slot < 0) { *err = 4; return -1; }                  /* ERROR_TOO_MANY_OPEN_FILES */
    const int is_save = save_data_path(rel);
    int layer = sa2v_vfs_locate(v, rel, host, sizeof host, &st, &status);
    if (status == SA2V_VFS_AMBIGUOUS || status == SA2V_VFS_TOO_LONG) { *err = SA2V_ERR_INVALID_NAME; v->st.ambiguous += status == SA2V_VFS_AMBIGUOUS; return -1; }
    if (is_save && (layer != SA2V_LAYER_SAVE || st.size <= 0) && !(layer && st.is_dir) && save_recover(v, rel)) {   /* a missing / empty save with a backup: the backup first */
        sa2v_vfs_cache_clear();
        layer = sa2v_vfs_locate(v, rel, host, sizeof host, &st, &status);
        if (status == SA2V_VFS_AMBIGUOUS || status == SA2V_VFS_TOO_LONG) { *err = SA2V_ERR_INVALID_NAME; v->st.ambiguous += status == SA2V_VFS_AMBIGUOUS; return -1; }
    }
    if (layer && st.is_dir) { *err = SA2V_ERR_ACCESS_DENIED; return -1; }
    const int want_read = (access & (GENERIC_READ_ | GENERIC_ALL_ | 1u)) != 0;
    const int want_write = (access & (GENERIC_WRITE_ | GENERIC_ALL_ | 2u | 4u)) != 0;
    const int creates = disp == CREATE_NEW || disp == CREATE_ALWAYS || (disp == OPEN_ALWAYS && !layer);
    const int trunc = disp == CREATE_ALWAYS || disp == TRUNCATE_EXISTING;
    int fd = -1, rc;
    if (is_save && !layer && creates && want_write) chaoslot_profile_created(v, rel);   /* the game creates a profile file that did not exist: a new save */
    uint32_t last = 0;

    if (disp == CREATE_NEW && layer) { *err = SA2V_ERR_FILE_EXISTS; return -1; }
    if (!layer && !creates) { *err = missing_err(v, rel); v->st.not_found++; return -1; }
    if (layer && (disp == CREATE_ALWAYS || disp == OPEN_ALWAYS)) last = SA2V_ERR_ALREADY_EXISTS;

    if (!want_write && !creates && !trunc) {                /* plain read of an existing file, either layer */
        if (is_save && layer == SA2V_LAYER_SAVE && st.size > 0 && st.size <= (int64_t)SAVE_RC_MAX) {
            uint32_t csz = 0;
            const int cfd = save_rc_open(v, host, st.size, &csz);
            if (cfd <= -2) {
                v->files[slot] = (sa2v_vfs_file){ cfd, 1, (uint8_t)want_read, 0, (uint8_t)layer, 0, 0, (int64_t)csz };
                g_slot_adx[slot][0] = 0;
                v->st.opens++; *err = last;
                return slot;
            }
        }
        const int keepable = sa2v_vfs_adx_keep > 0 && ko_keepable(host);
        const int lat = sa2v_vfs_lat_open && sa2v_vfs_lat_clock && ko_keepable(host);   /* MUSICLAT: .adx opens */
        const uint64_t lat_t0 = lat ? sa2v_vfs_lat_clock() : 0;
        const int kfd = keepable ? ko_take(v, host) : -1;
        if (kfd >= 0) { fd = kfd; sa2v_vfs_keep_stats.reused++; }
        else {
            rc = v->be.open(v->be.ctx, host, SA2V_FSB_RD, &fd);
            if (rc) { *err = (uint32_t)map_err(rc); return -1; }
        }
        if (lat) sa2v_vfs_lat_open(host, kfd >= 0, (uint32_t)(sa2v_vfs_lat_clock() - lat_t0));
        /* a read-only game / mod file cannot change while the game runs, but it can have been replaced in place since the saved index was written: that
         * changes no directory time, so the index's size can be old (Jast 2026-12-07: every replaced song stopped at the old file's end and never reached
         * its loop). The open descriptor's own size is right. */
        const int64_t vsz = sa2v_vfs_vsize ? sa2v_vfs_vsize(fd) : -1;     /* a virtual file (voice overlay) has its own size */
        if (vsz < 0 && layer == SA2V_LAYER_GAME) {
            const int64_t real = v->be.size(v->be.ctx, fd);
            if (real >= 0 && real != st.size) {
                static unsigned said;
                if (said < 40u) { said++; gi_say("VFSINDEX old size: %s is %lld bytes, the index says %lld (real size used)", host, (long long)real, (long long)st.size); }
                st.size = real;
            }
        }
        v->files[slot] = (sa2v_vfs_file){ fd, 1, (uint8_t)want_read, 0, (uint8_t)layer, 0, kfd >= 0 ? -1 : 0, vsz >= 0 ? vsz : layer == SA2V_LAYER_GAME ? st.size : -1 };
        if (keepable && vsz < 0) snprintf(g_slot_adx[slot], sizeof g_slot_adx[slot], "%s", host); else g_slot_adx[slot][0] = 0;
        v->st.opens++; *err = last;
        return slot;
    }
    /* anything that can change the file goes to the save root */
    char shost[SA2V_VFS_PATH_MAX];
    int pr = sa2v_vfs_prepare_write(v, rel, shost, sizeof shost);
    if (pr != SA2V_VFS_OK) { *err = pr == SA2V_VFS_AMBIGUOUS || pr == SA2V_VFS_TOO_LONG ? SA2V_ERR_INVALID_NAME : SA2V_ERR_PATH_NOT_FOUND; return -1; }
    int flags = SA2V_FSB_RD | SA2V_FSB_WR;
    if (layer == SA2V_LAYER_GAME && !trunc) {
        if (sa2v_vfs_copy(v, host, shost) != 0) { *err = SA2V_ERR_ACCESS_DENIED; return -1; }   /* copy-up */
    } else if (layer != SA2V_LAYER_SAVE || trunc) {
        flags |= SA2V_FSB_CREAT;
    }
    if (trunc) flags |= SA2V_FSB_TRUNC;
    if (is_save && trunc && want_write && strlen(shost) + 10 < SA2V_VFS_PATH_MAX) {   /* atomic: write the temp file, the close commits it */
        char tmp[SA2V_VFS_PATH_MAX]; snprintf(tmp, sizeof tmp, "%s.sa2vtmp", shost);
        rc = v->be.open(v->be.ctx, tmp, SA2V_FSB_RD | SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &fd);
        if (rc == 0) {
            snprintf(g_atomic_final[slot], sizeof g_atomic_final[slot], "%s", shost);
            v->files[slot] = (sa2v_vfs_file){ fd, 1, (uint8_t)want_read, (uint8_t)want_write, SA2V_LAYER_SAVE, 0, 0, -1 };
            v->st.opens++; *err = last;
            return slot;
        }
    }
    rc = v->be.open(v->be.ctx, shost, flags, &fd);
    if (rc) { *err = (uint32_t)map_err(rc); return -1; }
    v->files[slot] = (sa2v_vfs_file){ fd, 1, (uint8_t)want_read, (uint8_t)want_write, SA2V_LAYER_SAVE, 0, 0, -1 };
    v->st.opens++; *err = last;
    return slot;
}

void sa2v_vfs_shutdown(sa2v_vfs *v) {
    const int keep = sa2v_vfs_adx_keep; sa2v_vfs_adx_keep = 0;   /* nothing is kept at shutdown */
    for (int i = 0; i < SA2V_VFS_FILES; i++) sa2v_vfs_close_slot(v, i);
    sa2v_vfs_adx_keep = keep;
    for (int i = 0; i < KO_N; i++) if (g_ko[i].v == v && g_ko[i].fd >= 0) { v->be.close(v->be.ctx, g_ko[i].fd); g_ko[i].fd = -1; g_ko[i].v = NULL; }
    for (int i = 0; i < SA2V_VFS_FINDS; i++) if (v->finds[i].used) { free(v->finds[i].e); v->finds[i].e = NULL; v->finds[i].used = 0; }
    for (int i = 0; i < SAVE_RC_N; i++) if (g_save_rc[i].v == v) { free(g_save_rc[i].buf); g_save_rc[i].buf = NULL; g_save_rc[i].cap = 0; g_save_rc[i].size = 0; g_save_rc[i].valid = 0; g_save_rc[i].refs = 0; g_save_rc[i].v = NULL; }
}
