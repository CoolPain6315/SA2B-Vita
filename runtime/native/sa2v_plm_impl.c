/* sa2v_plm_impl.c: the one translation unit that holds the pl_mpeg implementation (third_party/pl_mpeg, MIT), plus the bump arena it allocates from.
 * The app's C heap is only 4 MB (_newlib_heap_size_user in main.c); a 640x480 decoder needs more, so pl_mpeg allocates from a user memblock that the
 * caller opens first (sa2v_plm_arena_open). free is a no-op; sa2v_plm_arena_reset frees everything at once (never while a decoder is running).
 * Allocation is atomic so two decoders (bench test C) can share the arena. Used by sa2v_plmbench.c and sa2v_movienative.c (branch video-fix). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/kernel/sysmem.h>
#include "sa2v_plm_arena.h"

static uint8_t *pa_base; static size_t pa_size, pa_used; static SceUID pa_mb = -1; static unsigned pa_type; static int pa_last_err[3];
void *sa2v_plm_alloc(size_t n) {
    n = (n + 63u) & ~(size_t)63u;
    const size_t off = __atomic_fetch_add(&pa_used, n, __ATOMIC_RELAXED);
    return (pa_base && off + n <= pa_size) ? pa_base + off : NULL;
}
static void *pa_realloc(void *old, size_t n) {
    void *p = sa2v_plm_alloc(n);
    if (p && old) { const size_t room = (size_t)((pa_base + pa_size) - (uint8_t *)old); memcpy(p, old, n < room ? n : room); }
    return p;
}
int sa2v_plm_arena_open(size_t bytes) {
    if (pa_base) return 0;
    bytes = (bytes + 0xFFFFFu) & ~(size_t)0xFFFFFu;           /* USER_RW blocks are 1 MB granular here */
    /* 2026-11-16 cutscene sweep: by the first full-screen event FMV the game's own blocks (vertex/packet/shader arenas, caches) leave USER_RW at 0 KB free
     * (TICK "free user 0 KB"), the 3 MB arena failed and e0524_m/e0411_m played no picture (pt16, both movie_native_async modes). Fall back to the
     * other CPU-readable pools: main physically-contiguous, then CDRAM (the hardware path only demuxes audio + the window through the arena). */
    static const unsigned types[] = { 0x0C20D060u /* USER_RW */, 0x0C80D060u /* USER_MAIN_PHYCONT_RW */, 0x09408060u /* USER_CDRAM_RW */ };
    void *b = NULL; pa_mb = -1;
    for (unsigned i = 0; i < sizeof types / sizeof types[0]; i++) {
        size_t sz = bytes; if (types[i] == 0x09408060u) sz = (bytes + 0x3FFFFu) & ~(size_t)0x3FFFFu;
        const SceUID u = sceKernelAllocMemBlock("plm_arena", (SceKernelMemBlockType)types[i], (int)sz, NULL);
        if (u < 0) { pa_last_err[i] = u; continue; }
        if (sceKernelGetMemBlockBase(u, &b) < 0) { sceKernelFreeMemBlock(u); pa_last_err[i] = -1; continue; }
        pa_mb = u; pa_type = types[i]; break;
    }
    if (pa_mb < 0) return -1;
    pa_base = (uint8_t *)b; pa_size = bytes; pa_used = 0; return 0;
}
unsigned sa2v_plm_arena_type(void) { return pa_type; }
int sa2v_plm_arena_err(int i) { return i >= 0 && i < 3 ? pa_last_err[i] : 0; }
void sa2v_plm_arena_reset(void) { pa_used = 0; }
size_t sa2v_plm_arena_used(void) { return pa_used; }
size_t sa2v_plm_arena_size(void) { return pa_size; }
void sa2v_plm_arena_close(void) { if (pa_mb >= 0) sceKernelFreeMemBlock(pa_mb); pa_mb = -1; pa_base = NULL; pa_size = pa_used = 0; }

#define PLM_MALLOC(sz) sa2v_plm_alloc(sz)
#define PLM_FREE(p) ((void)(p))
#define PLM_REALLOC(p, sz) pa_realloc(p, sz)
#define PL_MPEG_IMPLEMENTATION
#include "../../third_party/pl_mpeg/pl_mpeg.h"

/* accessor for the bench (the decoder structs are private to this unit): picture type of the last decoded picture, 1 I, 2 P, 3 B, 0 unknown */
int sa2v_plm_pic_type(plm_t *p) { return (p && p->video_decoder) ? p->video_decoder->picture_type : 0; }
