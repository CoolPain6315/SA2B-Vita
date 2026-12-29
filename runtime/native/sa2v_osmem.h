/* sa2v_osmem.h: allocator of the Game Settings screen (sa2v_optscreen.c) and the art pack (sa2v_optpack.c).
 * Vita measurement 2026-11-04 (evidence/polish-20261104-0650/A.log.txt): 268 ms per redraw. The app's C heap is 4 MB
 * (_newlib_heap_size_user), too small for the pack + the 2 MB background copy + the sprite / glyph / text-layer caches, so the
 * caches failed to allocate and every frame took the uncached (per-pixel bilinear) paths. While the screen runs, the driver
 * gives these two files their own mspace on a private memory block (freed before the game starts); everywhere else, and on the
 * host, they use the C heap as before. Frees go to whichever allocator owns the pointer (address range check). */
#ifndef SA2V_OSMEM_H
#define SA2V_OSMEM_H
#include <stdlib.h>
#include <string.h>
#if defined(__vita__)
#include <psp2/kernel/clib.h>
extern SceClibMspace sa2v_osmem_space;
extern unsigned char *sa2v_osmem_lo, *sa2v_osmem_hi;
static inline int os_owns(const void *p) { return sa2v_osmem_space && (const unsigned char *)p >= sa2v_osmem_lo && (const unsigned char *)p < sa2v_osmem_hi; }
static inline void *os_malloc(size_t n) { if (sa2v_osmem_space) { void *p = sceClibMspaceMalloc(sa2v_osmem_space, n ? n : 1); if (p) return p; } return malloc(n); }
static inline void *os_calloc(size_t a, size_t b) { if (sa2v_osmem_space) { void *p = sceClibMspaceCalloc(sa2v_osmem_space, a ? a : 1, b ? b : 1); if (p) return p; } return calloc(a, b); }
static inline void os_free(void *p) { if (!p) return; if (os_owns(p)) sceClibMspaceFree(sa2v_osmem_space, p); else free(p); }
#else
static inline void *os_malloc(size_t n) { return malloc(n); }
static inline void *os_calloc(size_t a, size_t b) { return calloc(a, b); }
static inline void os_free(void *p) { free(p); }
#endif
#endif
