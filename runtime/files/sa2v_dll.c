/* Guest DLLs loaded from the game's files: LoadLibraryA / GetProcAddress for the game's own data DLL
 * (resource/gd_PC/DLL/Win32/Data_DLL.dll: 488 exported tables of stage data, ~30 MB, a few hundred bytes of code).
 *
 * The DLL is mapped into the guest window at SA2V_DLL_BASE (its preferred base 0x10000000 is outside the window) and
 * its base relocations are applied, exactly what the Windows loader does. Imports are bound to the runtime's import
 * thunks by DLL and name (unknown ones are left 0 and reported). DllMain is NOT run: Data_DLL's code is only the
 * MSVC CRT start-up stub, and its exports are plain data. A call into the DLL's code would trap as an untranslated
 * address. GetProcAddress on the returned handle walks the export directory by name. */
#include "sa2v_vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { sa2v_vfs *vfs; uint32_t next; struct { char name[64]; uint32_t base, size; } mod[4]; unsigned n; } D;

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static void base_name(const char *path, char *out, size_t cap) {
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    size_t i = 0;
    for (; b[i] && i + 1 < cap; i++) out[i] = (char)((b[i] >= 'A' && b[i] <= 'Z') ? b[i] + 32 : b[i]);
    out[i] = 0;
}

#include "../imports/sa2v_relock.h"
extern int sa2v_plat_thread_create(void (*entry)(void *), void *arg, uint32_t stack_bytes, const char *name) __attribute__((weak));   /* absent in host tests = no preload */
#include <unistd.h>
typedef struct { uint32_t size, pref, unbound; const char *err; uint32_t err_a, err_b; } dll_info;
static uint32_t dll_map(sa2v_rt *rt, const char *host, uint32_t base, dll_info *out);
static void dll_commit(sa2v_rt *rt, const char *bn, uint32_t base, const dll_info *in) {
    if (in->err) { sa2v_trap(rt, "%s: %#x bytes do not fit the DLL area", bn, in->err_a); return; }
    snprintf(D.mod[D.n].name, sizeof D.mod[D.n].name, "%s", bn);
    D.mod[D.n].base = base; D.mod[D.n].size = in->size; D.n++;
    D.next = (base + in->size + 0xFFFFu) & ~0xFFFFu;
    if (rt->trace && rt->trace_fn) {
        char m[160]; snprintf(m, sizeof m, "dll: %s mapped at %#x (%#x bytes, preferred %#x), %u imports unbound", bn, base, in->size, in->pref, in->unbound);
        rt->trace_fn(rt->trace_ctx, m);
    }
}
/* dll_preload (run.cfg dll_preload=1, dips3): the game's LoadLibraryA of Data_DLL.dll costs 2.1 s on the loader thread (30 MB card read), once per run, right
 * at the start (freeze + audio underruns). A host thread maps it at boot instead, in parallel with the game's own start-up; the game's LoadLibraryA then
 * waits for it (runtime lock dropped) if it is still running and commits the result. State: 0 none, 1 mapping, 2 mapped (not committed), 3 committed. */
static struct { volatile int state; sa2v_rt *rt; char bn[64], host[SA2V_VFS_PATH_MAX]; uint32_t base; dll_info info; uint32_t ok; uint64_t us; } P;
uint32_t sa2v_dll_preload_hit, sa2v_dll_preload_waited_us; uint64_t sa2v_dll_preload_map_us;
extern uint64_t sa2v_plat_mono_us(void);
extern void sa2v_plat_set_cores(unsigned core_mask) __attribute__((weak));
static void dll_preload_thread(void *arg) {
    (void)arg;
    if (sa2v_plat_set_cores) sa2v_plat_set_cores(6u);   /* cores 1-2 only (core-0 audit Q1, 2026-12-11): the 30 MB card read stays off the game core */
    const uint64_t t0 = sa2v_plat_mono_us();
    P.ok = dll_map(P.rt, P.host, P.base, &P.info) != 0 && !P.info.err;
    P.us = sa2v_plat_mono_us() - t0; sa2v_dll_preload_map_us = P.us;
    __atomic_store_n(&P.state, 2, __ATOMIC_RELEASE);
}
/* boot thread, VFS attached, guest not started: locate the file here (the VFS is not thread safe), map it on a host thread */
int sa2v_dll_preload(sa2v_rt *rt, const char *rel_path) {
    if (!D.vfs || P.state || D.n) return 0;
    char host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    if (sa2v_vfs_locate(D.vfs, rel_path, host, sizeof host, &st, &status) == 0) return 0;
    P.rt = rt; snprintf(P.host, sizeof P.host, "%s", host); P.base = D.next;
    base_name(rel_path, P.bn, sizeof P.bn);
    P.state = 1;
    if (!sa2v_plat_thread_create || sa2v_plat_thread_create(dll_preload_thread, NULL, 64u * 1024u, "sa2v_dllpre") != 0) { P.state = 0; return 0; }
    return 1;
}
/* under the runtime lock: wait for / commit the preloaded DLL when `bn` is it (or while it is still mapping: D.next is not final) */
static void dll_preload_settle(sa2v_rt *rt, const char *bn) {
    if (!P.state || P.state == 3) return;
    const uint64_t t0 = sa2v_plat_mono_us();
    while (__atomic_load_n(&P.state, __ATOMIC_ACQUIRE) == 1) {
        if (rt->hooks.rt_exit && rt->hooks.rt_enter) { const unsigned me = rt->cur; void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller; __typeof__(rt->mem) sv_mem = rt->mem;
            rt->hooks.rt_exit(rt, me); usleep(1000); rt->hooks.rt_enter(rt, me);
            rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; rt->mem = sv_mem; }
        else usleep(1000);
    }
    sa2v_dll_preload_waited_us += (uint32_t)(sa2v_plat_mono_us() - t0);
    { extern void sa2v_files_log(const char *) __attribute__((weak));
      if (sa2v_files_log && P.state == 2) { char m[160]; snprintf(m, sizeof m, "DLLPRE settle: %s, ok %u, mapped in %.1f ms, game waited %.1f ms", bn, P.ok, P.us / 1000.0, (sa2v_plat_mono_us() - t0) / 1000.0); sa2v_files_log(m); } }
    if (P.state == 2) { if (P.ok) { dll_commit(rt, P.bn, P.base, &P.info); if (!strcmp(P.bn, bn)) sa2v_dll_preload_hit++; } P.state = 3; }
}
static uint32_t dll_load(sa2v_rt *rt, const char *guest_path) {
    char bn[64]; base_name(guest_path, bn, sizeof bn);
    dll_preload_settle(rt, bn);
    for (unsigned i = 0; i < D.n; i++) if (!strcmp(D.mod[i].name, bn)) return D.mod[i].base;
    if (D.n >= 4 || !D.vfs) return 0;
    char rel[SA2V_VFS_PATH_MAX], host[SA2V_VFS_PATH_MAX]; sa2v_fsb_stat st; int status;
    int ns = sa2v_vfs_normalize(D.vfs, guest_path, rel, sizeof rel), ls = -1;
    if (ns == SA2V_VFS_OK) { ls = sa2v_vfs_locate(D.vfs, rel, host, sizeof host, &st, &status); }
    if (ns != SA2V_VFS_OK || ls == 0) {          /* locate returns the layer, 0 = not found */
        if (rt->trace && rt->trace_fn) {
            char m[400]; snprintf(m, sizeof m, "dll: %s not found (normalize %s, rel %s, locate %d)", guest_path,
                                  sa2v_vfs_status_name(ns), ns == SA2V_VFS_OK ? rel : "-", ls);
            rt->trace_fn(rt->trace_ctx, m);
        }
        return 0;
    }
    /* lock_release bit 2 (sa2v_relock.h): the 30 MB read, the zero fill and the relocations touch only the new DLL window and the backend file, so they run
     * without the runtime lock (RLHOLD elf-dips1: t9 LoadLibraryA held it 2.08 s once per run: the audio underruns of the first loads). */
    const uint32_t base = D.next; dll_info info; memset(&info, 0, sizeof info);
    void *rel_tok = REL_BEGIN(SA2V_REL_DLL);
    const uint32_t r0 = dll_map(rt, host, base, &info);
    REL_END(SA2V_REL_DLL, rel_tok);
    if (!r0) { if (info.err) dll_commit(rt, bn, base, &info); return 0; }
    dll_commit(rt, bn, base, &info);
    return base;
}
/* the mapping itself (everything after the file was located): the guest window, the backend file and the import table only; writes no module state */
static uint32_t dll_map(sa2v_rt *rt, const char *host, uint32_t base, dll_info *out) {
    /* read only the headers and then each section straight into the guest window: no host copy of the ~31 MB file
     * (the Vita's C heap is 24 MB) */
    const sa2v_fsb *be = &D.vfs->be; int fd;
    if (be->open(be->ctx, host, 0, &fd) != 0) return 0;
    uint8_t h[4096];
    int32_t hn = be->read(be->ctx, fd, h, sizeof h);
    if (hn < 0x200 || h[0] != 'M' || h[1] != 'Z' || u32(h + 0x3C) > (uint32_t)hn - 0x200) { be->close(be->ctx, fd); return 0; }
    const uint8_t *nt = h + u32(h + 0x3C), *opt = nt + 24;
    const uint32_t pref = u32(opt + 28), size = u32(opt + 56), hdrs = u32(opt + 60), nsec = u16(nt + 6);
    out->size = size; out->pref = pref;
    if (base + size > SA2V_DLL_END || hdrs > (uint32_t)hn) { out->err = "does not fit"; out->err_a = size; be->close(be->ctx, fd); return 0; }
    uint8_t *g = rt->mem;
    memset(g + base, 0, size);
    memcpy(g + base, h, hdrs);
    const uint8_t *s = opt + u16(nt + 20);
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), ptr = u32(s + 20);
        uint32_t cp = raw < vsize || !vsize ? raw : vsize, got = 0;
        if (va + cp > size || be->seek(be->ctx, fd, ptr, 0) < 0) continue;
        while (got < cp) { int32_t r = be->read(be->ctx, fd, g + base + va + got, cp - got > (1u << 20) ? (1u << 20) : cp - got); if (r <= 0) break; got += (uint32_t)r; }
    }
    be->close(be->ctx, fd);
    /* base relocations (IMAGE_REL_BASED_HIGHLOW): add base - preferred base */
    const uint32_t delta = base - pref, rr = u32(opt + 96 + 5 * 8), rs = u32(opt + 96 + 5 * 8 + 4);
    for (uint32_t r = rr; r + 8 <= rr + rs;) {
        uint32_t page = u32(g + base + r), blk = u32(g + base + r + 4);
        if (blk < 8) break;
        for (uint32_t k = 8; k + 2 <= blk; k += 2) {
            uint16_t e = u16(g + base + r + k);
            if (e >> 12 == 3) { uint32_t a = base + page + (e & 0xFFFu), v = u32(g + a) + delta; memcpy(g + a, &v, 4); }
        }
        r += blk;
    }
    /* imports: the runtime's thunks, by DLL and name */
    unsigned unbound = 0;
    for (uint32_t d = u32(opt + 96 + 8); d && u32(g + base + d + 12); d += 20) {
        const char *dll = (const char *)(g + base + u32(g + base + d + 12));
        uint32_t ilt = u32(g + base + d), iat = u32(g + base + d + 16);
        for (uint32_t k = 0;; k++) {
            uint32_t e = u32(g + base + (ilt ? ilt : iat) + 4 * k);
            if (!e) break;
            int slot = (e & 0x80000000u) ? -1 : sa2v_find_import(dll, (const char *)(g + base + e + 2));
            uint32_t v = slot >= 0 ? sa2v_thunk_addr((uint32_t)slot) : 0;
            if (slot < 0) unbound++;
            memcpy(g + base + iat + 4 * k, &v, 4);
        }
    }
    out->unbound = unbound;
    return base;
}

/* GetProcAddress override for one export of a mapped DLL: guest address, 0 = not overridden. Set by the custom stage
 * loader (native/sa2v_stageload.c: "objLandTable%04d" while a custom stage is pending); NULL = no override. A function
 * pointer (not a weak symbol) so host links on macOS need no -U flags. */
uint32_t (*sa2v_dll_export_hook)(void *state, uint8_t *g, uint32_t guest_hi, uint32_t dll_base, const char *name);

static uint32_t dll_proc(sa2v_rt *rt, uint32_t h, const char *name) {
    for (unsigned i = 0; i < D.n; i++) {
        if (D.mod[i].base != h) continue;
        if (sa2v_dll_export_hook) {
            const uint32_t o = sa2v_dll_export_hook(rt->state, rt->mem, rt->hi, h, name);
            if (o) return o;
        }
        uint8_t *g = rt->mem; const uint32_t b = h;
        const uint8_t *opt = g + b + u32(g + b + 0x3C) + 24;
        uint32_t ed = u32(opt + 96);
        if (!ed) return 0;
        uint32_t nn = u32(g + b + ed + 24), funcs = u32(g + b + ed + 28), names = u32(g + b + ed + 32), ords = u32(g + b + ed + 36);
        uint32_t lo = 0, hi = nn;                       /* export names are sorted */
        while (lo < hi) {
            uint32_t mid = (lo + hi) / 2;
            int c = strcmp((const char *)(g + b + u32(g + b + names + 4 * mid)), name);
            if (!c) return b + u32(g + b + funcs + 4 * u16(g + b + ords + 2 * mid));
            if (c < 0) lo = mid + 1; else hi = mid;
        }
        return 0;
    }
    return 0;
}

void sa2v_dll_attach(sa2v_rt *rt, sa2v_vfs *v) {
    D.vfs = v; D.next = SA2V_DLL_BASE; D.n = 0;
    rt->hooks.load_library = dll_load;
    rt->hooks.get_proc = dll_proc;
}
