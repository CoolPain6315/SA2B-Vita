/* sa2v_pgo.c: PGO profile stream writer (branch chao-pgo, 2026-11-06). Compiled to a stub unless the build is the
 * instrumented one (cmake -DSA2V_PGO=generate defines SA2V_PGO_GENERATE and instruments runtime/native, d3d9, gxm and com with
 * -fprofile-generate -fno-profile-values -fprofile-update=single -fprofile-info-section=gcov_info).
 *
 * vitasdk's libgcov.a is the freestanding flavour (no __gcov_exit, no file I/O), so counters leave the process through the
 * stream API: every instrumented object puts a pointer to its gcov_info in section "gcov_info" (ld brackets it with
 * __start_gcov_info / __stop_gcov_info) and __gcov_info_to_gcda serialises each one through the callbacks below into ONE file,
 * ux0:/data/sa2v/pgo.stream (the format `gcov-tool merge-stream` reads; tools/pgo_merge.sh).
 *
 * run.cfg pgo_dump=1 turns the dump on; main.c's finish() calls sa2v_pgo_dump() after the guest is parked and the GXM/audio
 * threads have stopped (exit_seq), never on a hot path. Prototypes are declared here (vitasdk installs no gcov.h). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int sa2v_pgo_dump_key;   /* run.cfg pgo_dump= (main.c) */

#if defined(SA2V_PGO_GENERATE)
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>

struct gcov_info;
extern void __gcov_info_to_gcda(const struct gcov_info *, void (*)(const char *, void *), void (*)(const void *, unsigned, void *),
                                void *(*)(unsigned, void *), void *);
extern void __gcov_filename_to_gcfn(const char *, void (*)(const void *, unsigned, void *), void *);
extern const struct gcov_info *const __start_gcov_info[];
extern const struct gcov_info *const __stop_gcov_info[];

#define PGO_BUF (16u * 1024u)
static uint8_t pgo_sbuf[PGO_BUF];
static uint8_t pgo_pool[65536u] __attribute__((aligned(8)));
typedef struct { int fd; int ok; unsigned fill; unsigned long long bytes; unsigned nalloc; unsigned pool_pos; void *al[8]; uint8_t *buf; } pgo_ctx;

static void pgo_flush(pgo_ctx *c) {
    if (c->fill && c->ok && sceIoWrite(c->fd, c->buf, c->fill) != (int)c->fill) c->ok = 0;
    c->bytes += c->fill; c->fill = 0;
}
static void pgo_write(const void *d, unsigned n, void *arg) {
    pgo_ctx *c = (pgo_ctx *)arg; const uint8_t *p = (const uint8_t *)d;
    while (n) {
        unsigned k = PGO_BUF - c->fill; if (k > n) k = n;
        memcpy(c->buf + c->fill, p, k); c->fill += k; p += k; n -= k;
        if (c->fill == PGO_BUF) pgo_flush(c);
    }
}
static void pgo_name(const char *name, void *arg) { __gcov_filename_to_gcfn(name, pgo_write, arg); }
static void *pgo_alloc(unsigned n, void *arg) {
    pgo_ctx *c = (pgo_ctx *)arg;
    const unsigned sz = n ? n : 1u;
    const unsigned a = (sz + 7u) & ~7u;
    if (c->pool_pos + a <= sizeof(pgo_pool)) {
        void *p = pgo_pool + c->pool_pos;
        c->pool_pos += a;
        return p;
    }
    void *p = malloc(sz);
    if (p && c->nalloc < 8) c->al[c->nalloc++] = p;
    return p;
}

int sa2v_pgo_dump(void (*sink)(const char *)) {
    char line[200];
    if (!sa2v_pgo_dump_key) return 0;
    const struct gcov_info *const *it = __start_gcov_info, *const *const end = __stop_gcov_info;
    __asm__("" : "+r"(it));   /* the compiler must not reason about the linker's symbols */
    pgo_ctx c; memset(&c, 0, sizeof c);
    c.buf = pgo_sbuf; c.ok = 1;
    c.fd = sceIoOpen("ux0:/data/sa2v/pgo.stream", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (c.fd < 0) c.ok = 0;
    unsigned objs = 0;
    for (; it != end && c.ok; ++it) {
        if (!*it) continue;
        c.pool_pos = 0;
        __gcov_info_to_gcda(*it, pgo_name, pgo_write, pgo_alloc, &c);
        for (unsigned i = 0; i < c.nalloc; i++) free(c.al[i]);
        c.nalloc = 0; objs++;
    }
    if (c.ok) pgo_flush(&c);
    if (c.fd >= 0) sceIoClose(c.fd);
    snprintf(line, sizeof line, "PGO   stream %s: %u objects (%ld in section), %llu bytes (fd=%d) -> ux0:/data/sa2v/pgo.stream", c.ok ? "written" : "FAILED",
             objs, (long)(end - __start_gcov_info), c.bytes, c.fd);
    if (sink) sink(line);
    return c.ok;
}
#else
int sa2v_pgo_dump(void (*sink)(const char *)) { (void)sink; return 0; }
#endif
