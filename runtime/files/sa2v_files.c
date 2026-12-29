/* Win32 file API over the VFS: CreateFileA/W, ReadFile, WriteFile, SetFilePointer, GetFileSize, SetEndOfFile,
 * FlushFileBuffers, FindFirst/Next/Close, GetFileAttributesA, CreateDirectoryA, DeleteFileA, MoveFileA, SetFileTime,
 * PathFileExistsA. Ported in intent from OpenSA2 sa2_imports.c (file section); logic is in sa2v_vfs.c.
 * All bindings are SA2V_B_HOOK: without an attached VFS (sa2v_vfs_attach) they trap by name. */
#include "sa2v_vfs.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "sa2v_plat.h"
#include "sa2v_files_rt.h"

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)
#define INVALID_HANDLE_VALUE_ 0xFFFFFFFFu
#define INVALID_FILE_ATTRIBUTES_ 0xFFFFFFFFu
#define INVALID_SET_FILE_POINTER_ 0xFFFFFFFFu

/* lock_release bit 1 (sa2v_relock.h): while one thread runs a VFS open / probe without the runtime lock, every other VFS entry waits here (the VFS caches and
 * the slot table are shared and guarded only by the runtime lock). The releasing thread is not inside a handler then, so it never waits on itself. */
#include "../imports/sa2v_relock.h"
#include <unistd.h>
static volatile int g_vfs_busy;
volatile uint32_t sa2v_game_io_seq;           /* final1205c: game file opens + reads (the shader prefetch waits while these move) */
volatile int32_t sa2v_game_io_busy;            /* game file opens / backend reads in flight */
int sa2v_open_log_ms;                       /* run.cfg open_log=MS: OPENSLOW line for a CreateFile over MS ms (dips3) */
extern uint64_t sa2v_plat_mono_us(void);
static void vfs_gate(sa2v_rt *rt) {
    if (__builtin_expect(!__atomic_load_n(&g_vfs_busy, __ATOMIC_ACQUIRE), 1) || !rt->hooks.rt_exit || !rt->hooks.rt_enter) return;
    while (__atomic_load_n(&g_vfs_busy, __ATOMIC_ACQUIRE)) {
        const unsigned me = rt->cur; void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller; __typeof__(rt->mem) sv_mem = rt->mem;
        rt->hooks.rt_exit(rt, me); usleep(200); rt->hooks.rt_enter(rt, me);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; rt->mem = sv_mem;
    }
}
static sa2v_vfs *need_vfs(sa2v_rt *rt, const char *who) {
    sa2v_vfs *v = (sa2v_vfs *)rt->vfs;
    if (!v) sa2v_trap(rt, "%s: no virtual file system attached (sa2v_vfs_attach)", who);
    else vfs_gate(rt);
    return v;
}
int sa2v_vfs_is_save_path(const char *rel);

/* guest path -> root-relative path, with the loud/quiet failure policy. 1 = ok */
static int path_arg(sa2v_rt *rt, sa2v_vfs *v, const char *who, const char *guest, char *rel, size_t cap) {
    int st = sa2v_vfs_normalize(v, guest, rel, cap);
    if (st == SA2V_VFS_OK) return 1;
    switch (st) {
    case SA2V_VFS_ESCAPE:
        v->st.escapes++;
        if (v->escape_traps) sa2v_trap(rt, "%s: guest path \"%s\" leaves the installation (%s): refused", who, guest, v->guest_root);
        sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED);
        break;
    case SA2V_VFS_BAD: case SA2V_VFS_TOO_LONG:
        v->st.bad++;
        sa2v_set_error(rt, SA2V_ERR_INVALID_NAME);
        break;
    default: sa2v_set_error(rt, SA2V_ERR_INVALID_NAME);
    }
    return 0;
}

/* ---------------------------------------------------------------- CreateFile */
/* Host diagnostics: SA2V_FILE_TRACE=1 prints one line per CreateFile (thread, guest caller, path, result). */
#if !defined(__arm__)
#include <time.h>
static int g_ftrace = -1;
static double now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
#endif
/* ---------------------------------------------------------------- whole-file read cache for the frontend's SOC paks (2026-11-12)
 * The PC port's SOC texture loader reads a WHOLE pak for every texture it takes from it (task 0x428B60, LOADWAIT lines with names,
 * evidence/ov-20261112/cw2-menu-cw2 + mw9-menu-w3-1): soc\stagemapbg.pak twice at every Stage Select entry (184 ms each),
 * soc\leaderboards.pak four times (103 ms each) and soc\screeneffect_dlc_1.pak twice (494 ms each, 5.8 MB) between File Select and
 * the main menu. Those re-reads are most of what is left of the menu stutter. With run.cfg menu_resident=1 the content of these
 * three files is kept after its first complete read and later reads are served from memory (same bytes, same counts, same file
 * position rules). Memory: one physically-contiguous block per file on the Vita (18.4 MB of that pool is free in every stage and
 * menu log; only the movie player uses it), dropped at every texture bank reset and before a movie opens (sa2v_readcache_drop).
 * Lookups and fills run under the runtime lock, on the reading thread; only the frontend's loader thread reads these files. */
int sa2v_readcache_on;
unsigned sa2v_readcache_hits, sa2v_readcache_fills, sa2v_readcache_hit_kb;
#define RC_N 7
#define RC_PNG0 5   /* entries from here on live in soc\alphaTitle\, not directly under soc\ */
#define RC_MAX_BYTES (8u << 20)
static const char *const rc_names[RC_N] = { "stagemapbg.pak", "leaderboards.pak", "screeneffect_dlc_1.pak",
                                             "alphatitle.pak", "bonusmenu.pak",   /* + the two re-read on every return to the main menu (r9-menu-w5: 76 + 35 ms) */
                                             "dlc_title_menu_1.png", "dlc_title_menu_2.png" };
/* PT5c item 2 (Jast: Boss Select -> Back to 1P menu, pt5ctest MENUBACK 155.093: longest gap 258.6 ms at the 1P menu's first tick): with the decoded
 * pixels resident (sa2v_d3dx.c pngcache, menu_cache_keep=1) the two title PNG tasks 0x41D2A0 still took 47.3 + 49.1 ms (LOADWAIT 174 / 175; 260-271 ms
 * when decoded), the card read of the PNG files (HYPOTHESIS: ~8-11 MB/s card reads, LOADPROF lines). Their bytes are kept like the paks above. */
static struct { uint8_t *buf; uint32_t size, filled; int uid; uint8_t valid; } rc[RC_N];
#if defined(__arm__)
#  include <psp2/kernel/sysmem.h>
static uint8_t *rc_alloc(uint32_t bytes, int *uid) {
    void *base = NULL;
    const SceUID u = sceKernelAllocMemBlock("sa2v_readcache", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, (int)((bytes + 0xFFFFFu) & ~0xFFFFFu), NULL);
    if (u < 0) return NULL;
    if (sceKernelGetMemBlockBase(u, &base) < 0) { sceKernelFreeMemBlock(u); return NULL; }
    *uid = u; return base;
}
static void rc_free(uint8_t *p, int uid) { (void)p; if (uid >= 0) sceKernelFreeMemBlock(uid); }
#else
static uint8_t *rc_alloc(uint32_t bytes, int *uid) { *uid = 0; return malloc(bytes); }
static void rc_free(uint8_t *p, int uid) { (void)uid; free(p); }
#endif
static int rc_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
/* entry + 1 when `rel` is one of the cached paks under a soc directory, opened read-only with a known size; else 0 */
static int rc_match(const char *rel, const sa2v_vfs_file *f) {
    if (!sa2v_readcache_on || !f->readable || f->writable || f->size <= 0 || f->size > (int64_t)RC_MAX_BYTES) return 0;
    const char *base = rel;
    for (const char *q = rel; *q; q++) if (*q == '/' || *q == '\\') base = q + 1;
    static const char png_dir[] = "alphatitle";   /* ...soc/alphatitle/<png> */
    const int pl = (int)sizeof png_dir - 1;
    int in_png_dir = base - rel >= pl + 1;
    for (int k = 0; in_png_dir && k < pl; k++) if (rc_lower(base[k - pl - 1]) != png_dir[k]) in_png_dir = 0;
    if (in_png_dir && base - rel > pl + 1 && base[-pl - 2] != '/' && base[-pl - 2] != '\\') in_png_dir = 0;   /* the whole directory name */
    if (in_png_dir) {
        for (int i = RC_PNG0; i < RC_N; i++) {
            const char *a = rc_names[i], *b = base;
            while (*a && rc_lower(*b) == *a) { a++; b++; }
            if (!*a && !*b) return i + 1;
        }
        return 0;
    }
    if (base - rel < 4) return 0;
    if (rc_lower(base[-4]) != 's' || rc_lower(base[-3]) != 'o' || rc_lower(base[-2]) != 'c') return 0;   /* ...soc/<name> */
    for (int i = 0; i < RC_PNG0; i++) {
        const char *a = rc_names[i], *b = base;
        while (*a && rc_lower(*b) == *a) { a++; b++; }
        if (!*a && !*b) return i + 1;
    }
    return 0;
}
void sa2v_readcache_drop(void) {
    for (int i = 0; i < RC_N; i++) {
        if (rc[i].buf) rc_free(rc[i].buf, rc[i].uid);
        rc[i].buf = NULL; rc[i].valid = 0; rc[i].filled = 0; rc[i].size = 0;
    }
}
/* under the runtime lock, before the backend read: 1 = served from the cache (*got set) */
static int rc_serve(const sa2v_vfs_file *f, int64_t start, uint8_t *dst, uint32_t n, uint32_t *got) {
    if (!f->rc_id || f->rc_id > RC_N) return 0;
    const unsigned i = f->rc_id - 1u;
    if (!rc[i].valid || rc[i].size != (uint32_t)f->size || start < 0 || start > (int64_t)rc[i].size) return 0;
    const uint32_t left = rc[i].size - (uint32_t)start, take = n < left ? n : left;
    if (take) memcpy(dst, rc[i].buf + start, take);
    *got = take; sa2v_readcache_hits++; sa2v_readcache_hit_kb += take >> 10;
    return 1;
}
/* under the runtime lock, after a backend read of `got` bytes at `start`: collect the file front to back */
static void rc_collect(const sa2v_vfs_file *f, int64_t start, const uint8_t *src, uint32_t got) {
    if (!f->rc_id || f->rc_id > RC_N || !sa2v_readcache_on) return;
    const unsigned i = f->rc_id - 1u;
    if (rc[i].valid) return;
    if (start == 0) {                                    /* a new pass from the start */
        if (rc[i].buf && rc[i].size != (uint32_t)f->size) { rc_free(rc[i].buf, rc[i].uid); rc[i].buf = NULL; }
        if (!rc[i].buf) { rc[i].buf = rc_alloc((uint32_t)f->size, &rc[i].uid); rc[i].size = (uint32_t)f->size; }
        rc[i].filled = 0;
    }
    if (!rc[i].buf || start != (int64_t)rc[i].filled || (uint64_t)start + got > rc[i].size) { rc[i].filled = 0; return; }   /* not sequential: give up this pass */
    memcpy(rc[i].buf + start, src, got);
    rc[i].filled += got;
    if (rc[i].filled == rc[i].size) { rc[i].valid = 1; sa2v_readcache_fills++; }
}

static uint32_t create_file_(sa2v_rt *rt, const char *who, const char *guest, const uint32_t *a);
static uint32_t create_file_io(sa2v_rt *rt, const char *who, const char *guest, const uint32_t *a);
static uint32_t create_file(sa2v_rt *rt, const char *who, const char *guest, const uint32_t *a) {
    __sync_fetch_and_add(&sa2v_game_io_busy, 1); sa2v_game_io_seq++;
    const uint32_t h = create_file_io(rt, who, guest, a);
    sa2v_game_io_seq++; __sync_fetch_and_sub(&sa2v_game_io_busy, 1);
    return h;
}
static uint32_t create_file_io(sa2v_rt *rt, const char *who, const char *guest, const uint32_t *a) {
#if !defined(__arm__)
    if (g_ftrace < 0) { const char *e = getenv("SA2V_FILE_TRACE"); g_ftrace = e ? atoi(e) : 0; }
    if (g_ftrace) {
        unsigned th = rt->cur; uint32_t caller = rt->cur_caller; double t0 = now_us();
        uint32_t h = create_file_(rt, who, guest, a);
        sa2v_vfs *v = (sa2v_vfs *)rt->vfs;
        fprintf(stderr, "FILES open t%u from 0x%x acc=%x disp=%u %s -> %s err=%u %.1f us | seeks %u skipped %u lists %u listhits %u rstats %u\n",
                th, caller, a[1], a[4], guest, h == INVALID_HANDLE_VALUE_ ? "FAIL" : "ok", rt->threads[rt->cur].last_error, now_us() - t0,
                v ? v->st.seeks : 0, v ? v->st.seeks_skipped : 0, v ? v->st.dir_lists : 0, v ? v->st.dir_cache_hits : 0, v ? v->st.redirect_stats : 0);
        return h;
    }
#endif
    return create_file_(rt, who, guest, a);
}
static uint32_t create_file_(sa2v_rt *rt, const char *who, const char *guest, const uint32_t *a) {
    sa2v_vfs *v = need_vfs(rt, who);
    char rel[SA2V_VFS_PATH_MAX];
    if (!v) return INVALID_HANDLE_VALUE_;
    if (!path_arg(rt, v, who, guest, rel, sizeof rel)) return INVALID_HANDLE_VALUE_;
    uint32_t err = 0;
    /* lock_release bit 1: a plain read-only open of an existing, non-save file (the asset loads) runs without the runtime lock */
    extern uint32_t sa2v_fsbtm_n[3] __attribute__((weak)); extern uint64_t sa2v_fsbtm_us[3] __attribute__((weak));
    extern void sa2v_files_log(const char *) __attribute__((weak));
    uint32_t pn[3] = {0, 0, 0}; uint64_t pu[3] = {0, 0, 0}, ot0 = 0; const int olog = sa2v_open_log_ms > 0 && &sa2v_fsbtm_n && sa2v_files_log;
    if (olog) { ot0 = sa2v_plat_mono_us(); for (int k = 0; k < 3; k++) { pn[k] = sa2v_fsbtm_n[k]; pu[k] = sa2v_fsbtm_us[k]; } }
    void *rel_tok = NULL;
    int left_baton = 0;
    unsigned sv_cur = 0; void *sv_state = NULL; uint32_t sv_slot = 0, sv_caller = 0; __typeof__(rt->mem) sv_mem = rt->mem;
    if (a[4] == 3u && !(a[1] & (0x40000000u | 0x10000000u | 2u | 4u)) && !sa2v_vfs_is_save_path(rel)) {
        __atomic_store_n(&g_vfs_busy, 1, __ATOMIC_RELEASE);
        if (rt->hooks.leave && rt->hooks.enter) {
            sv_cur = rt->cur; sv_state = rt->state; sv_slot = rt->cur_slot; sv_caller = rt->cur_caller; sv_mem = rt->mem;
            rt->hooks.leave(rt);
            left_baton = 1;
        } else {
            rel_tok = REL_BEGIN(SA2V_REL_VFS);
            if (!rel_tok) __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
        }
    }
    int slot = sa2v_vfs_open(v, rel, a[1], a[4], &err);
    if (left_baton) {
        __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
        rt->hooks.enter(rt, sv_cur);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; rt->mem = sv_mem;
    } else if (rel_tok) { __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE); REL_END(SA2V_REL_VFS, rel_tok); }
    if (olog) {
        const uint64_t tot = sa2v_plat_mono_us() - ot0;
        if (tot >= (uint64_t)sa2v_open_log_ms * 1000u) {
            char m[300]; snprintf(m, sizeof m, "OPENSLOW t%u from %#x %s: %.1f ms (released %d) | backend since the call: stat %u %.1f ms, open %u %.1f ms, list %u %.1f ms | result %s",
                                  rt->cur, rt->cur_caller, rel, tot / 1000.0, rel_tok != NULL, sa2v_fsbtm_n[0] - pn[0], (sa2v_fsbtm_us[0] - pu[0]) / 1000.0,
                                  sa2v_fsbtm_n[1] - pn[1], (sa2v_fsbtm_us[1] - pu[1]) / 1000.0, sa2v_fsbtm_n[2] - pn[2], (sa2v_fsbtm_us[2] - pu[2]) / 1000.0, slot < 0 ? "fail" : "ok");
            sa2v_files_log(m);
        }
    }
    if (slot < 0) { sa2v_set_error(rt, err); return INVALID_HANDLE_VALUE_; }
    uint32_t h = sa2v_handle_new(rt, SA2V_H_FILE, "file");
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) { sa2v_vfs_close_slot(v, slot); sa2v_set_error(rt, 4); return INVALID_HANDLE_VALUE_; }
    p->aux = (uint32_t)slot;
    v->files[slot].rc_id = (uint8_t)rc_match(rel, &v->files[slot]);
    sa2v_set_error(rt, err);
    return h;
}
H(h_CreateFileA) {
    char path[SA2V_VFS_PATH_MAX]; sa2v_rdstr(rt, a[0], path, sizeof path);
    return create_file(rt, "CreateFileA", path, a);
}
H(h_CreateFileW) {
    char path[SA2V_VFS_PATH_MAX]; sa2v_rdwstr(rt, a[0], path, sizeof path);
    return create_file(rt, "CreateFileW", path, a);
}

static sa2v_vfs_file *file_of(sa2v_rt *rt, sa2v_vfs *v, uint32_t h) {
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p || p->kind != SA2V_H_FILE || p->aux >= SA2V_VFS_FILES || !v->files[p->aux].used) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return NULL; }
    return &v->files[p->aux];
}

/* ---------------------------------------------------------------- ReadFile / WriteFile / SetFilePointer / sizes */
/* Per-read timing (diagnostic, run.cfg read_timing=MS, default 0 = off: no clock reads). Every ReadFile's wall time from
 * before the backend read to after the baton is back (= what the guest thread waited), by guest caller (first 12 callers),
 * plus the last SA2V_RT_SLOW reads that took >= MS ms. The Vita watchdog prints READT lines (poc/sa2v-vita/src/main.c);
 * written only by the reading thread, read racily by the printer (diagnostics). */
int sa2v_read_timing_ms;
sa2v_read_timing sa2v_read_timing_st;
static void read_timing_note(uint32_t caller, unsigned slot, uint32_t bytes, uint64_t read_us, uint64_t total_us) {
    sa2v_read_timing *r = &sa2v_read_timing_st;
    sa2v_read_timing_caller *c = NULL;
    for (unsigned i = 0; i < SA2V_RT_CALLERS; i++) {
        if (r->c[i].n && r->c[i].caller == caller) { c = &r->c[i]; break; }
        if (!r->c[i].n) { c = &r->c[i]; c->caller = caller; break; }
    }
    if (!c) { r->other_n++; r->other_us += total_us; }
    else {
        c->n++; c->bytes += bytes; c->us += total_us; c->read_us += read_us;
        if (total_us > c->max_us) c->max_us = total_us;
        c->last_slot = (uint8_t)slot;
    }
    r->n++;
    if (total_us >= (uint64_t)sa2v_read_timing_ms * 1000u) {
        sa2v_read_timing_slow *w = &r->slow[r->slow_n % SA2V_RT_SLOW];
        w->caller = caller; w->slot = (uint8_t)slot; w->bytes = bytes; w->read_us = (uint32_t)read_us; w->total_us = (uint32_t)total_us;
        w->at_ms = (uint32_t)(sa2v_plat_mono_us() / 1000u);
        __atomic_store_n(&r->slow_n, r->slow_n + 1u, __ATOMIC_RELEASE);
    }
}

/* LOADPROF (native/sa2v_menu.c, always-on lines "LOADPROF <pak>: ..."): while a menu texture load runs (sa2v_loadprof_on) every ReadFile's backend time is summed,
 * so the log says how much of a load is the card (read), how much the texture creation (D3DX counters in sa2v_d3dx.c) and what is left. Weak: absent in tests. */
#include "../imports/sa2v_loadprof.h"
/* cpk_cache (native/sa2v_chunkpkt.c sa2v_cpk_wr_range): the destination of every ReadFile is reported before and after the read (other guest
 * threads may run during it), so sealed strip-list topology entries there die. Set while cpk_cache != 0 (NULL otherwise: one load per read). */
void (*volatile sa2v_files_cpk_hook)(uint32_t lo, uint32_t hi);
/* mbake_split (native/sa2v_mbake.c sa2v_mbake_ms_range): shared input-table words in the destination become per-call words. NULL unless mbake_split. */
void (*volatile sa2v_files_mbk_hook)(uint32_t lo, uint32_t hi);
H(h_ReadFile) {      /* (h, buf, n, *read, overlapped) */
    sa2v_vfs *v = need_vfs(rt, "ReadFile"); if (!v) return 0;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return 0;
    if (a[4]) { sa2v_trap(rt, "ReadFile: overlapped I/O is not modelled"); return 0; }
    if (!f->readable) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    uint8_t *dst = a[2] ? sa2v_gp(rt, a[1], a[2]) : NULL;
    if (a[2] && !dst) return 0;
    uint32_t got = 0; int err = 0;
    const int64_t start = f->pos; const int64_t want_os = f->os_pos; const int fd = f->fd;
    void (*const cpk_h)(uint32_t, uint32_t) = sa2v_files_cpk_hook;
    if (__builtin_expect(cpk_h != 0, 0) && a[2]) cpk_h(a[1], a[1] + a[2]);
    { void (*const mbk_h)(uint32_t, uint32_t) = sa2v_files_mbk_hook; if (__builtin_expect(mbk_h != 0, 0) && a[2]) mbk_h(a[1], a[1] + a[2]); }
    if (f->fd <= -2 && sa2v_vfs_save_rc_read(f->fd, start, dst, a[2], &got)) {
        f->pos = start + got;
        v->st.reads++; v->st.read_bytes += got;
        if (a[3]) sa2v_wr32(rt, a[3], got);
        return 1;
    }
    if (f->rc_id && a[2] && rc_serve(f, start, dst, a[2], &got)) {      /* read cache: the pak's bytes are in memory */
        f->pos = start + got;                                           /* os_pos is left: the next backend read seeks if it must */
        v->st.reads++; v->st.read_bytes += got;
        if (a[3]) sa2v_wr32(rt, a[3], got);
        return 1;
    }
    /* Wave 44: run both seek (if needed) and read baton-free so SD card seeks never stall Core 0 */
    const int need_seek = (fd > -2 && want_os != start);
    if (need_seek) v->st.seeks++; else if (fd > -2) v->st.seeks_skipped++;
    unsigned slot = rt->cur; void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller;
    const int lprof = sa2v_loadprof_on;
    const int timing = sa2v_read_timing_ms > 0;
    const uint64_t t0 = timing || lprof ? sa2v_plat_mono_us() : 0;
    __sync_fetch_and_add(&sa2v_game_io_busy, 1); sa2v_game_io_seq++;
    if (rt->hooks.leave && rt->hooks.enter) rt->hooks.leave(rt);
    if (need_seek && v->be.seek(v->be.ctx, fd, start, 0) < 0) err = 1;
    while (!err && got < a[2]) {
        int32_t n = v->be.read(v->be.ctx, fd, dst + got, a[2] - got);
        if (n < 0) { err = 1; break; }
        if (n == 0) break;
        got += (uint32_t)n;
    }
    sa2v_game_io_seq++; __sync_fetch_and_sub(&sa2v_game_io_busy, 1);
    const uint64_t t1 = timing || lprof ? sa2v_plat_mono_us() : 0;
    if (lprof) { sa2v_loadprof_read_us += t1 - t0; sa2v_loadprof_read_n++; sa2v_loadprof_read_bytes += got; }
    if (rt->hooks.leave && rt->hooks.enter) { rt->hooks.enter(rt, slot); rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; }
    if (__builtin_expect(cpk_h != 0, 0) && got) cpk_h(a[1], a[1] + got);   /* (after: a draw may have re-sealed a list there during the read) */
    if (timing) read_timing_note(sv_caller, slot, got, t1 - t0, sa2v_plat_mono_us() - t0);
    if (f->used && f->fd == fd) { f->pos = start + got; f->os_pos = err ? -1 : f->pos; }   /* (still the same open file) */
    if (err) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); if (a[3]) sa2v_wr32(rt, a[3], got); return 0; }
    if (f->used && f->fd == fd && f->rc_id && got) rc_collect(f, start, dst, got);
    v->st.reads++; v->st.read_bytes += got;
#if !defined(__arm__)
    if (g_ftrace > 1) fprintf(stderr, "FILES read t%u from 0x%x h=%x n=%u got=%u\n", rt->cur, rt->cur_caller, a[0], a[2], got);
#endif
    if (a[3]) sa2v_wr32(rt, a[3], got);
    return 1;
}
H(h_WriteFile) {     /* (h, buf, n, *written, overlapped) */
    sa2v_vfs *v = need_vfs(rt, "WriteFile"); if (!v) return 0;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return 0;
    if (a[4]) { sa2v_trap(rt, "WriteFile: overlapped I/O is not modelled"); return 0; }
    sa2v_vfs_cache_clear();                       /* cached sizes of save files go stale */
    if (!f->writable || f->layer != SA2V_LAYER_SAVE) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    const uint8_t *src = a[2] ? sa2v_gp(rt, a[1], a[2]) : NULL;
    if (a[2] && !src) return 0;
    uint32_t put = 0;
    if (sa2v_vfs_sync_pos(v, f) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); if (a[3]) sa2v_wr32(rt, a[3], 0); return 0; }
    while (put < a[2]) {
        int32_t n = v->be.write(v->be.ctx, f->fd, src + put, a[2] - put);
        if (n <= 0) { f->pos += put; f->os_pos = -1; sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); if (a[3]) sa2v_wr32(rt, a[3], put); return 0; }
        put += (uint32_t)n;
    }
    f->pos += put; f->os_pos = f->pos;
    v->st.writes++; v->st.write_bytes += put;
    if (a[3]) sa2v_wr32(rt, a[3], put);
    return 1;
}
H(h_SetFilePointer) {   /* (h, lo, *hi, method) -> new low */
    sa2v_vfs *v = need_vfs(rt, "SetFilePointer"); if (!v) return INVALID_SET_FILE_POINTER_;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return INVALID_SET_FILE_POINTER_;
    if (a[3] > 2) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return INVALID_SET_FILE_POINTER_; }
    int64_t off = a[2] ? (int64_t)(((uint64_t)sa2v_rd32(rt, a[2]) << 32) | a[1]) : (int64_t)(int32_t)a[1];
    /* the new position is computed here; the backend descriptor follows lazily at the next read/write (sync_pos).
     * FILE_END with an unknown size: one real seek as before (its answer gives the size of a read-only game file). */
    int64_t np;
    if (a[3] == 2 && f->size < 0) {
        v->st.seeks++;
        np = v->be.seek(v->be.ctx, f->fd, off, 2);
        if (np >= 0) {
            f->pos = f->os_pos = np;
            if (!f->writable && f->layer == SA2V_LAYER_GAME) f->size = np - off;   /* read-only game / mod file: fixed */
        }
    } else {
        np = (a[3] == 0 ? 0 : a[3] == 1 ? f->pos : f->size) + off;
        if (np >= 0) { f->pos = np; v->st.seeks_skipped++; }
        else np = -1;
    }
#if !defined(__arm__)
    if (g_ftrace > 1) fprintf(stderr, "FILES seek t%u from 0x%x h=%x off=%lld wh=%u -> %lld\n", rt->cur, rt->cur_caller, a[0], (long long)off, a[3], (long long)np);
#endif
    if (np < 0) { sa2v_set_error(rt, 131); return INVALID_SET_FILE_POINTER_; }   /* ERROR_NEGATIVE_SEEK */
    if (a[2]) sa2v_wr32(rt, a[2], (uint32_t)((uint64_t)np >> 32));
    sa2v_set_error(rt, 0);
    return (uint32_t)np;
}
H(h_GetFileSize) {      /* (h, *hi) */
    sa2v_vfs *v = need_vfs(rt, "GetFileSize"); if (!v) return INVALID_SET_FILE_POINTER_;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return INVALID_SET_FILE_POINTER_;
    int64_t sz = f->size >= 0 ? f->size : v->be.size(v->be.ctx, f->fd);
    if (sz < 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return INVALID_SET_FILE_POINTER_; }
    if (!f->writable && f->layer == SA2V_LAYER_GAME) f->size = sz;     /* read-only game / mod file: fixed while open */
    if (a[1]) sa2v_wr32(rt, a[1], (uint32_t)((uint64_t)sz >> 32));
    sa2v_set_error(rt, 0);
    return (uint32_t)sz;
}
H(h_SetEndOfFile) {
    sa2v_vfs *v = need_vfs(rt, "SetEndOfFile"); if (!v) return 0;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return 0;
    if (!f->writable || sa2v_vfs_sync_pos(v, f) != 0 || v->be.truncate(v->be.ctx, f->fd) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    return 1;
}
H(h_FlushFileBuffers) {
    sa2v_vfs *v = need_vfs(rt, "FlushFileBuffers"); if (!v) return 0;
    sa2v_vfs_file *f = file_of(rt, v, a[0]); if (!f) return 0;
    if (f->writable) v->be.flush(v->be.ctx, f->fd);
    return 1;
}
H(h_SetFileTime) {      /* (h, created*, accessed*, written*): accepted, not stored */
    sa2v_vfs *v = need_vfs(rt, "SetFileTime"); if (!v) return 0;
    return file_of(rt, v, a[0]) ? 1u : 0u;
}

/* ---------------------------------------------------------------- attributes, directories, delete, move */
#define FA_DIR 0x10u
#define FA_ARCHIVE 0x20u
static uint32_t attrs_of(sa2v_vfs *v, const char *rel, sa2v_fsb_stat *st, int *layer_out) {
    char host[SA2V_VFS_PATH_MAX]; int status;
    int layer = sa2v_vfs_locate(v, rel, host, sizeof host, st, &status);
    if (layer_out) *layer_out = layer;
    if (!layer) return INVALID_FILE_ATTRIBUTES_;
    return st->is_dir ? FA_DIR : FA_ARCHIVE;
}
H(h_GetFileAttributesA) {
    sa2v_vfs *v = need_vfs(rt, "GetFileAttributesA"); if (!v) return INVALID_FILE_ATTRIBUTES_;
    char path[SA2V_VFS_PATH_MAX], rel[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st;
    sa2v_rdstr(rt, a[0], path, sizeof path);
    if (!path_arg(rt, v, "GetFileAttributesA", path, rel, sizeof rel)) return INVALID_FILE_ATTRIBUTES_;
    __atomic_store_n(&g_vfs_busy, 1, __ATOMIC_RELEASE);
    void *rel_tok = NULL;
    int left_baton = 0;
    unsigned sv_cur = 0; void *sv_state = NULL; uint32_t sv_slot = 0, sv_caller = 0; __typeof__(rt->mem) sv_mem = rt->mem;
    if (rt->hooks.leave && rt->hooks.enter) {
        sv_cur = rt->cur; sv_state = rt->state; sv_slot = rt->cur_slot; sv_caller = rt->cur_caller; sv_mem = rt->mem;
        rt->hooks.leave(rt);
        left_baton = 1;
    } else {
        rel_tok = REL_BEGIN(SA2V_REL_VFS);
        if (!rel_tok) __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
    }
    uint32_t r = attrs_of(v, rel, &st, NULL);
    if (left_baton) {
        __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
        rt->hooks.enter(rt, sv_cur);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; rt->mem = sv_mem;
    } else if (rel_tok) { __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE); REL_END(SA2V_REL_VFS, rel_tok); }
    if (r == INVALID_FILE_ATTRIBUTES_) sa2v_set_error(rt, SA2V_ERR_FILE_NOT_FOUND);
    return r;
}
H(h_PathFileExistsA) {
    sa2v_vfs *v = need_vfs(rt, "PathFileExistsA"); if (!v) return 0;
    char path[SA2V_VFS_PATH_MAX], rel[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st;
    sa2v_rdstr(rt, a[0], path, sizeof path);
    if (!path_arg(rt, v, "PathFileExistsA", path, rel, sizeof rel)) return 0;
    return attrs_of(v, rel, &st, NULL) != INVALID_FILE_ATTRIBUTES_;
}
H(h_CreateDirectoryA) {
    sa2v_vfs *v = need_vfs(rt, "CreateDirectoryA"); if (!v) return 0;
    char path[SA2V_VFS_PATH_MAX], rel[SA2V_VFS_PATH_MAX], shost[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st;
    sa2v_rdstr(rt, a[0], path, sizeof path);
    if (!path_arg(rt, v, "CreateDirectoryA", path, rel, sizeof rel)) return 0;
    if (!*rel || attrs_of(v, rel, &st, NULL) != INVALID_FILE_ATTRIBUTES_) { sa2v_set_error(rt, SA2V_ERR_ALREADY_EXISTS); return 0; }
    /* the parent must exist in one of the layers (Windows does not create parents) */
    char parent[SA2V_VFS_PATH_MAX]; snprintf(parent, sizeof parent, "%s", rel);
    char *sl = strrchr(parent, '/');
    if (sl) { *sl = 0; if (attrs_of(v, parent, &st, NULL) != FA_DIR) { sa2v_set_error(rt, SA2V_ERR_PATH_NOT_FOUND); return 0; } }
    if (sa2v_vfs_prepare_write(v, rel, shost, sizeof shost) != SA2V_VFS_OK) { sa2v_set_error(rt, SA2V_ERR_PATH_NOT_FOUND); return 0; }
    if (v->be.mkdir(v->be.ctx, shost) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    return 1;
}
H(h_DeleteFileA) {
    sa2v_vfs *v = need_vfs(rt, "DeleteFileA"); if (!v) return 0;
    char path[SA2V_VFS_PATH_MAX], rel[SA2V_VFS_PATH_MAX], host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    sa2v_rdstr(rt, a[0], path, sizeof path);
    if (!path_arg(rt, v, "DeleteFileA", path, rel, sizeof rel)) return 0;
    int layer = sa2v_vfs_locate(v, rel, host, sizeof host, &st, &status);
    if (!layer) { sa2v_set_error(rt, SA2V_ERR_FILE_NOT_FOUND); return 0; }
    if (layer != SA2V_LAYER_SAVE || st.is_dir) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }   /* the game root is read-only */
    sa2v_vfs_cache_clear();
    if (v->be.unlink(v->be.ctx, host) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    return 1;
}
H(h_MoveFileA) {
    sa2v_vfs *v = need_vfs(rt, "MoveFileA"); if (!v) return 0;
    char p1[SA2V_VFS_PATH_MAX], p2[SA2V_VFS_PATH_MAX], r1[SA2V_VFS_PATH_MAX], r2[SA2V_VFS_PATH_MAX];
    char h1[SA2V_VFS_PATH_MAX], h2[SA2V_VFS_PATH_MAX], dst[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    sa2v_rdstr(rt, a[0], p1, sizeof p1); sa2v_rdstr(rt, a[1], p2, sizeof p2);
    if (!path_arg(rt, v, "MoveFileA", p1, r1, sizeof r1) || !path_arg(rt, v, "MoveFileA", p2, r2, sizeof r2)) return 0;
    int l1 = sa2v_vfs_locate(v, r1, h1, sizeof h1, &st, &status);
    if (!l1) { sa2v_set_error(rt, SA2V_ERR_FILE_NOT_FOUND); return 0; }
    int src_dir = st.is_dir;
    if (sa2v_vfs_locate(v, r2, h2, sizeof h2, &st, &status) || !*r2) { sa2v_set_error(rt, SA2V_ERR_ALREADY_EXISTS); return 0; }
    if (sa2v_vfs_prepare_write(v, r2, dst, sizeof dst) != SA2V_VFS_OK) { sa2v_set_error(rt, SA2V_ERR_PATH_NOT_FOUND); return 0; }
    if (l1 == SA2V_LAYER_SAVE) {
        if (v->be.rename(v->be.ctx, h1, dst) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    } else {                                   /* a game file cannot move: it is copied to the new name in the save root */
        if (src_dir || sa2v_vfs_copy(v, h1, dst) != 0) { sa2v_set_error(rt, SA2V_ERR_ACCESS_DENIED); return 0; }
    }
    return 1;
}

/* ---------------------------------------------------------------- FindFirstFileA / FindNextFileA / FindClose */
static int lower_eq(int a, int b) {
    if (a >= 'A' && a <= 'Z') a += 32;
    if (b >= 'A' && b <= 'Z') b += 32;
    return a == b;
}
static int mask_match(const char *m, const char *s) {       /* '*' and '?', ASCII case-blind, Windows "*.*" = everything */
    if (!strcmp(m, "*.*")) return 1;
    const char *star = NULL, *ss = s;
    while (*s) {
        if (*m == '*') { star = m++; ss = s; }
        else if (*m == '?' || (*m && lower_eq(*m, *s))) { m++; s++; }
        else if (star) { m = star + 1; s = ++ss; }
        else return 0;
    }
    while (*m == '*') m++;
    return *m == 0;
}

typedef struct { sa2v_vfs_find *f; const char *mask; int overlay_pass; uint32_t cap; int failed; } collect_t;
static int strcasecmp_ascii(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (!lower_eq(*a, *b)) return 1;
    return *a != *b;
}
static int collect_cb(void *cookie, const char *name, int is_dir, int64_t size, int64_t mtime) {
    collect_t *c = (collect_t *)cookie;
    if (!mask_match(c->mask, name) || strlen(name) >= 260) return 0;
    for (uint32_t i = 0; i < c->f->n; i++) if (!strcasecmp_ascii(c->f->e[i].name, name)) return 0;   /* the save root already listed it */
    if (c->f->n >= SA2V_VFS_FIND_MAX) return 1;
    if (c->f->n == c->cap) {
        uint32_t nc = c->cap ? c->cap * 2 : 8;
        sa2v_vfs_entry *ne = (sa2v_vfs_entry *)realloc(c->f->e, nc * sizeof *ne);
        if (!ne) { c->failed = 1; return 1; }
        c->f->e = ne; c->cap = nc;
    }
    sa2v_vfs_entry *e = &c->f->e[c->f->n++];
    snprintf(e->name, sizeof e->name, "%s", name);
    e->dir = (uint8_t)(is_dir != 0); e->size = size; e->mtime = mtime;
    return 0;
}

static int entry_cmp(const void *x, const void *y) {
    const char *a = ((const sa2v_vfs_entry *)x)->name, *b = ((const sa2v_vfs_entry *)y)->name;
    for (; *a && *b; a++, b++) {
        int ca = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, cb = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (ca != cb) return ca - cb;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

#define UNIX_TO_FILETIME 116444736000000000ull
static void fill_find_data(sa2v_rt *rt, uint32_t at, const sa2v_vfs_entry *e) {
    sa2v_fill(rt, at, 0, 320);
    sa2v_wr32(rt, at, e->dir ? FA_DIR : FA_ARCHIVE);
    uint64_t ft = (uint64_t)(e->mtime > 0 ? e->mtime : 0) * 10000000ull + UNIX_TO_FILETIME;
    for (unsigned k = 0; k < 3; k++) { sa2v_wr32(rt, at + 4 + 8 * k, (uint32_t)ft); sa2v_wr32(rt, at + 8 + 8 * k, (uint32_t)(ft >> 32)); }
    sa2v_wr32(rt, at + 28, e->dir ? 0 : (uint32_t)((uint64_t)e->size >> 32));
    sa2v_wr32(rt, at + 32, e->dir ? 0 : (uint32_t)e->size);
    sa2v_wr(rt, at + 44, e->name, (uint32_t)strlen(e->name) + 1);          /* cFileName[260] */
}

H(h_FindFirstFileA) {     /* (pattern, WIN32_FIND_DATAA*) */
    sa2v_vfs *v = need_vfs(rt, "FindFirstFileA"); if (!v) return INVALID_HANDLE_VALUE_;
    char pat[SA2V_VFS_PATH_MAX], rel[SA2V_VFS_PATH_MAX], host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    sa2v_rdstr(rt, a[0], pat, sizeof pat);
    char *cut = pat + strlen(pat);
    while (cut > pat && cut[-1] != '\\' && cut[-1] != '/' && cut[-1] != ':') cut--;
    char mask[260]; snprintf(mask, sizeof mask, "%s", cut);
    if (!*mask) { sa2v_set_error(rt, SA2V_ERR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE_; }
    char dirpart[SA2V_VFS_PATH_MAX]; size_t dl = (size_t)(cut - pat);
    if (dl == 0) strcpy(dirpart, ".");
    else { memcpy(dirpart, pat, dl); dirpart[dl] = 0; }
    if (!path_arg(rt, v, "FindFirstFileA", dirpart, rel, sizeof rel)) return INVALID_HANDLE_VALUE_;
    int slot = -1;
    for (int i = 0; i < SA2V_VFS_FINDS; i++) if (!v->finds[i].used) { slot = i; break; }
    if (slot < 0) { sa2v_set_error(rt, 4); return INVALID_HANDLE_VALUE_; }
    sa2v_vfs_find *f = &v->finds[slot];
    memset(f, 0, sizeof *f);
    collect_t c; c.f = f; c.mask = mask; c.cap = 0; c.failed = 0; c.overlay_pass = 0;
    int dirs_found = 0;
    /* both layers, save root first so that its entry wins a name clash */
    char hs[SA2V_VFS_PATH_MAX];
    if (strlen(v->save_root) + 1 < sizeof hs) {
        int rs = 0;
        rs = sa2v_vfs_resolve_in(v, SA2V_LAYER_SAVE, rel, hs, sizeof hs, &st);
        if (rs == SA2V_VFS_OK && st.is_dir) { dirs_found++; v->be.list(v->be.ctx, hs, collect_cb, &c); }
        rs = sa2v_vfs_resolve_in(v, SA2V_LAYER_GAME, rel, hs, sizeof hs, &st);
        if (rs == SA2V_VFS_OK && st.is_dir) { dirs_found++; v->be.list(v->be.ctx, hs, collect_cb, &c); }
    }
    (void)host; (void)status;
    if (c.failed) { free(f->e); f->e = NULL; sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return INVALID_HANDLE_VALUE_; }
    if (!dirs_found) { free(f->e); f->e = NULL; sa2v_set_error(rt, SA2V_ERR_PATH_NOT_FOUND); return INVALID_HANDLE_VALUE_; }
    if (f->n > 1) qsort(f->e, f->n, sizeof *f->e, entry_cmp);
    /* "." and ".." come first in a listing of a directory that is not the root */
    if (*rel) {
        static const char *const dots[2] = { ".", ".." };
        for (int d = 1; d >= 0; d--) {
            if (!mask_match(mask, dots[d])) continue;
            sa2v_vfs_entry *ne = (sa2v_vfs_entry *)realloc(f->e, (f->n + 1) * sizeof *ne);
            if (!ne) break;
            f->e = ne;
            memmove(ne + 1, ne, f->n * sizeof *ne);
            memset(ne, 0, sizeof *ne);
            snprintf(ne->name, sizeof ne->name, "%s", dots[d]); ne->dir = 1;
            f->n++;
        }
    }
    if (f->n == 0) { free(f->e); f->e = NULL; sa2v_set_error(rt, SA2V_ERR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE_; }
    uint32_t h = sa2v_handle_new(rt, SA2V_H_FIND, "find");
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) { free(f->e); f->e = NULL; sa2v_set_error(rt, 4); return INVALID_HANDLE_VALUE_; }
    p->aux = (uint32_t)slot;
    f->used = 1; f->pos = 1;
    fill_find_data(rt, a[1], &f->e[0]);
    sa2v_set_error(rt, 0);
    return h;
}
H(h_FindNextFileA) {      /* (h, WIN32_FIND_DATAA*) */
    sa2v_vfs *v = need_vfs(rt, "FindNextFileA"); if (!v) return 0;
    sa2v_handle *p = sa2v_handle_get(rt, a[0]);
    if (!p || p->kind != SA2V_H_FIND || p->aux >= SA2V_VFS_FINDS || !v->finds[p->aux].used) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    sa2v_vfs_find *f = &v->finds[p->aux];
    if (f->pos >= f->n) { sa2v_set_error(rt, SA2V_ERR_NO_MORE_FILES); return 0; }
    fill_find_data(rt, a[1], &f->e[f->pos++]);
    return 1;
}
H(h_FindClose) {
    sa2v_handle *p = sa2v_handle_get(rt, a[0]);
    if (!p || p->kind != SA2V_H_FIND) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    sa2v_handle_close(rt, a[0]);      /* the close hook frees the list */
    return 1;
}

/* ---------------------------------------------------------------- attach, close hook, bindings */
static void vfs_close_handle(sa2v_rt *rt, struct sa2v_handle *h) {
    sa2v_vfs *v = (sa2v_vfs *)rt->vfs;
    if (!v) return;
    vfs_gate(rt);
    if (h->kind == SA2V_H_FILE) {
        /* final-menuret r5: CLOSESLOW line for a file close over open_log ms (the reward UI's StopMusic took ~93 ms with no slow open or read) */
        extern void sa2v_files_log(const char *) __attribute__((weak));
        const int clog = sa2v_open_log_ms > 0 && sa2v_files_log;
        const uint32_t kept0 = sa2v_vfs_keep_stats.kept;
        const uint64_t c0 = clog ? sa2v_plat_mono_us() : 0;
        const int fslot = (int)h->aux;
        if (rt->hooks.leave && rt->hooks.enter) {
            const unsigned sv_cur = rt->cur; void *sv_state = rt->state; const uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller; const __typeof__(rt->mem) sv_mem = rt->mem;
            __atomic_store_n(&g_vfs_busy, 1, __ATOMIC_RELEASE);
            rt->hooks.leave(rt);
            sa2v_vfs_close_slot(v, fslot);
            __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
            rt->hooks.enter(rt, sv_cur);
            rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; rt->mem = sv_mem;
        } else {
            sa2v_vfs_close_slot(v, fslot);
        }
        if (clog) {
            const uint64_t dt = sa2v_plat_mono_us() - c0;
            if (dt >= (uint64_t)sa2v_open_log_ms * 1000u) {
                char m[160]; snprintf(m, sizeof m, "CLOSESLOW t%u from %#x slot %u: %.1f ms (descriptor %s)", rt->cur, rt->cur_caller, h->aux,
                                      dt / 1000.0, sa2v_vfs_keep_stats.kept != kept0 ? "kept open" : "closed");
                sa2v_files_log(m);
            }
        }
    }
    else if (h->kind == SA2V_H_FIND && h->aux < SA2V_VFS_FINDS) {
        free(v->finds[h->aux].e); v->finds[h->aux].e = NULL; v->finds[h->aux].used = 0;
    }
}
static sa2v_rt *g_files_rt;
/* RG5 music_early: prewarm resource/gd_PC/ADX/<name> (sa2v_vfs_adx_prewarm) from a native hook on a guest thread, through the same gate and
 * runtime-lock release as a read-only CreateFile. Returns the prewarm result, or < -9 when the VFS is not there / the name is bad. */
int sa2v_files_adx_prewarm(const char *name, uint32_t read_bytes) {
    sa2v_rt *rt = g_files_rt;
    if (!rt || !name || !*name) return -10;
    sa2v_vfs *v = need_vfs(rt, "adx_prewarm");
    if (!v) return -10;
    char guest[160], rel[SA2V_VFS_PATH_MAX];
    snprintf(guest, sizeof guest, "resource\\gd_PC\\ADX\\%s", name);
    if (sa2v_vfs_normalize(v, guest, rel, sizeof rel) != SA2V_VFS_OK) return -11;
    __atomic_store_n(&g_vfs_busy, 1, __ATOMIC_RELEASE);
    void *rel_tok = REL_BEGIN(SA2V_REL_VFS);
    if (!rel_tok) __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE);
    const int r = sa2v_vfs_adx_prewarm(v, rel, read_bytes);
    if (rel_tok) { __atomic_store_n(&g_vfs_busy, 0, __ATOMIC_RELEASE); REL_END(SA2V_REL_VFS, rel_tok); }
    return r;
}
void sa2v_vfs_attach(sa2v_vfs *v, sa2v_rt *rt) {
    g_files_rt = rt;
    v->rt = rt;
    rt->vfs = v;
    rt->hooks.close_handle = vfs_close_handle;
    snprintf(rt->cwd, sizeof rt->cwd, "%s", v->guest_root);
    snprintf(rt->exe_path, sizeof rt->exe_path, "%.240s\\sonic2app.exe", v->guest_root);
}

#define K "kernel32.dll"
const sa2v_binding sa2v_bind_files[] = {
    {K, "CreateFileA", h_CreateFileA, SA2V_B_HOOK}, {K, "CreateFileW", h_CreateFileW, SA2V_B_HOOK},
    {K, "ReadFile", h_ReadFile, SA2V_B_HOOK}, {K, "WriteFile", h_WriteFile, SA2V_B_HOOK},
    {K, "SetFilePointer", h_SetFilePointer, SA2V_B_HOOK}, {K, "GetFileSize", h_GetFileSize, SA2V_B_HOOK},
    {K, "SetEndOfFile", h_SetEndOfFile, SA2V_B_HOOK}, {K, "FlushFileBuffers", h_FlushFileBuffers, SA2V_B_HOOK},
    {K, "SetFileTime", h_SetFileTime, SA2V_B_HOOK},
    {K, "FindFirstFileA", h_FindFirstFileA, SA2V_B_HOOK}, {K, "FindNextFileA", h_FindNextFileA, SA2V_B_HOOK},
    {K, "FindClose", h_FindClose, SA2V_B_HOOK},
    {K, "GetFileAttributesA", h_GetFileAttributesA, SA2V_B_HOOK}, {K, "CreateDirectoryA", h_CreateDirectoryA, SA2V_B_HOOK},
    {K, "DeleteFileA", h_DeleteFileA, SA2V_B_HOOK}, {K, "MoveFileA", h_MoveFileA, SA2V_B_HOOK},
    {"shlwapi.dll", "PathFileExistsA", h_PathFileExistsA, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};
