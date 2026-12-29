/* sa2v_plmbench.c: boot-time benchmark of pl_mpeg video decode (third_party/pl_mpeg, MIT) on the Vita and a check of the ADX audio inside SFD movies
 * (cmake -DSA2V_PLM_BENCH=ON, run.cfg plm_bench=<sfd path> [plm_frames=N]; diagnostic build only, branch video-fix). Runs before the game starts and ends the process.
 * Tests (each prints one PLMBENCH line): A decode N frames on the calling thread; B the same on a worker pinned to user core 1, 2 and 3 (one at a time); C two workers at
 * once on cores 1 and 2 (shared L2 / memory contention); D demux the file's audio packets (0xC0), read the ADX header and decode up to 8 s of ADX with a plain C decoder
 * (speed only, plus peak / RMS as a sanity check: no reference decoder here). Reads the file only. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <stdarg.h>
#include "sa2v_plm_arena.h"

#include <psp2/io/fcntl.h>
/* crash-proof step log: one open/append/close per line (the app log is asynchronous, lines written just before a crash are lost) */
static void pbl(const char *fmt, ...) {
    char b[200]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 2, fmt, ap); va_end(ap);
    if (n < 0) return; if (n > (int)sizeof b - 2) n = (int)sizeof b - 2; b[n++] = '\n';
    SceUID fd = sceIoOpen("ux0:data/sa2v/plmbench.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd >= 0) { sceIoWrite(fd, b, (SceSize)n); sceIoClose(fd); }
}
static void (*pb_sink)(const char *);
#define pb_alloc sa2v_plm_alloc

#include "../../third_party/pl_mpeg/pl_mpeg.h"

typedef struct { const char *path; int frames; int core_mask; double ms_total, ms_max, ms_p95; int decoded; unsigned w, h; double fps; int err; } pb_job;
int sa2v_plm_pic_type(plm_t *p);
static volatile int pb_progress = -1; static volatile unsigned pb_last_us;
static int cmp_d(const void *a, const void *b) { const double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double now_ms(void) { return (double)sceKernelGetProcessTimeWide() / 1000.0; }
static int run_decode(pb_job *j) {
    pbl("run_decode core_mask %x frames %d", j->core_mask, j->frames);
    plm_t *plm = plm_create_with_filename(j->path); pbl("created %p", (void *)plm);
    if (j->core_mask == 0 && pb_sink) pb_sink("PLMBENCH step: created");
    if (!plm) { j->err = 1; return 0; }
    pbl("probing"); plm_probe(plm, 5 * 1024 * 1024);
    if (j->core_mask == 0 && pb_sink) pb_sink("PLMBENCH step: probed"); /* 640x480 sequence header sits at byte ~10270; width/height are 0 until probed */
    pbl("probed, arena used %u KB", (unsigned)(sa2v_plm_arena_used() >> 10));
    plm_set_audio_enabled(plm, 0); plm_set_video_enabled(plm, 1);
    pbl("video enabled");
    j->w = (unsigned)plm_get_width(plm); j->h = (unsigned)plm_get_height(plm); j->fps = plm_get_framerate(plm); pbl("header %ux%u %.3f fps, arena used %u KB", j->w, j->h, j->fps, (unsigned)(sa2v_plm_arena_used() >> 10));
    double *t = (double *)pb_alloc(sizeof(double) * (size_t)j->frames);
    if (!t) { j->err = 2; return 0; }
    uint8_t *ptype = (uint8_t *)pb_alloc((size_t)j->frames); double *t2 = t; int n = 0; double sum = 0, mx = 0; (void)t2;
    if (!ptype) { j->err = 3; return 0; }
    while (n < j->frames) {
        const double a = now_ms(); plm_frame_t *f = plm_decode_video(plm); const double b = now_ms();
        if (!f) { pbl("loop ended at frame %d: decode returned NULL (end of stream or error)", n); break; }
        pb_progress = n; ptype[n] = (uint8_t)sa2v_plm_pic_type(plm);
        if (n < 3 || n % 50 == 0) pbl("core %d frame %d %.2f ms", j->core_mask, n, b - a);
        t[n++] = b - a; sum += b - a; if (b - a > mx) mx = b - a;
    }
    pbl("loop done: %d frames, %.1f ms total", n, sum);
    { double ts[4] = {0}, tm[4] = {0}; int tc[4] = {0}, slow = 0; for (int k = 0; k < n; k++) { int ty = ptype[k] & 3; ts[ty] += t[k]; tc[ty]++; if (t[k] > tm[ty]) tm[ty] = t[k]; if (t[k] > 40.0) slow++; }
      pbl("by type: I n %d mean %.2f max %.2f | P n %d mean %.2f max %.2f | B n %d mean %.2f max %.2f | other n %d | frames over 40 ms: %d", tc[1], tc[1] ? ts[1] / tc[1] : 0.0, tm[1], tc[2], tc[2] ? ts[2] / tc[2] : 0.0, tm[2], tc[3], tc[3] ? ts[3] / tc[3] : 0.0, tm[3], tc[0], slow);
      for (int k = 0; k + 20 <= n; k += 20) { char tb[160]; int o = snprintf(tb, sizeof tb, "ms %3d..:", k); for (int q = 0; q < 20; q++) o += snprintf(tb + o, sizeof tb - (size_t)o, " %c%.0f", " IPB"[ptype[k + q] & 3], t[k + q]); pbl("%s", tb); } }
    j->decoded = n; j->ms_total = sum; j->ms_max = mx;
    if (n) { qsort(t, (size_t)n, sizeof(double), cmp_d); j->ms_p95 = t[(size_t)(n * 95 / 100)]; }
    plm_destroy(plm); return 0;
}
static int progress_thread(SceSize a, void *p) { (void)a; (void)p; int last = -2; for (;;) { sceKernelDelayThread(1000000); if (pb_progress != last) { pbl("progress: frame %d", pb_progress); last = pb_progress; } else pbl("progress: STALLED at frame %d", pb_progress); } return 0; }
static int worker(SceSize args, void *argp) { (void)args; run_decode(*(pb_job **)argp); return 0; }
static void line(void (*sink)(const char *), const char *name, const pb_job *j) {
    char b[300];
    if (j->err) snprintf(b, sizeof b, "PLMBENCH %s: error %d (file %s)", name, j->err, j->path);
    else snprintf(b, sizeof b, "PLMBENCH %s: %ux%u @ %.2f fps, %d frames: mean %.2f ms, p95 %.2f ms, max %.2f ms (budget %.1f ms) -> %.1f fps decode-only", name, j->w, j->h, j->fps, j->decoded,
                  j->decoded ? j->ms_total / j->decoded : 0.0, j->ms_p95, j->ms_max, j->fps > 0 ? 1000.0 / j->fps : 0.0, j->ms_total > 0 ? j->decoded * 1000.0 / j->ms_total : 0.0);
    sink(b);
}
/* ---- ADX (type 3, standard coefficient filter): speed and sanity only ---- */
static int adx_decode(const uint8_t *d, size_t len, unsigned *rate_out, unsigned *ch_out, double *peak, double *rms, unsigned *samples_out, unsigned max_seconds) {
    if (len < 0x20 || d[0] != 0x80 || d[1] != 0x00) return -1;
    const unsigned off = ((unsigned)d[2] << 8) | d[3], enc = d[4], bs = d[5], bits = d[6], ch = d[7];
    const unsigned rate = ((unsigned)d[8] << 24) | ((unsigned)d[9] << 16) | ((unsigned)d[10] << 8) | d[11], cutoff = ((unsigned)d[16] << 8) | d[17];
    if (enc != 3 || bs != 18 || bits != 4 || ch < 1 || ch > 2 || off + 4 > len) return -2;
    *rate_out = rate; *ch_out = ch;
    const double a = sqrt(2.0) - cos(2.0 * 3.14159265358979 * cutoff / rate), b = sqrt(2.0) - 1.0, c = (a - sqrt((a + b) * (a - b))) / b;
    const int c0 = (int)(c * 2.0 * 4096.0), c1 = (int)(-(c * c) * 4096.0);
    int h1[2] = {0, 0}, h2[2] = {0, 0};
    const uint8_t *p = d + off + 4, *end = d + len; unsigned n = 0; double pk = 0, e2 = 0; const unsigned maxs = rate * max_seconds;
    while (p + 18u * ch <= end && n < maxs) {
        for (unsigned k = 0; k < ch; k++) {
            const uint8_t *blk = p + 18u * k; const int scale = (((int)blk[0] << 8) | blk[1]) + 1;
            for (int i = 0; i < 32; i++) {
                int nib = (i & 1) ? (blk[2 + i / 2] & 15) : (blk[2 + i / 2] >> 4); if (nib >= 8) nib -= 16;
                int s = nib * scale + ((c0 * h1[k] + c1 * h2[k]) >> 12); if (s > 32767) s = 32767; if (s < -32768) s = -32768;
                h2[k] = h1[k]; h1[k] = s; const double fs = (double)s; if (fabs(fs) > pk) pk = fabs(fs); e2 += fs * fs;
            }
        }
        n += 32; p += 18u * ch;
    }
    *peak = pk; *rms = n ? sqrt(e2 / (n * (double)ch)) : 0; *samples_out = n; return 0;
}
static void adx_check(const char *path, void (*sink)(const char *)) {
    char b[300];
    plm_buffer_t *buf = plm_buffer_create_with_filename(path);
    if (!buf) { snprintf(b, sizeof b, "PLMBENCH adx: cannot open %s", path); sink(b); return; }
    plm_demux_t *dm = plm_demux_create(buf, 1);
    const size_t cap = 4u << 20; uint8_t *a = (uint8_t *)pb_alloc(cap), *a2 = (uint8_t *)pb_alloc(cap);
    if (!a || !a2) { sink("PLMBENCH adx: arena too small"); return; } size_t n1 = 0, n2 = 0;
    plm_packet_t *pkt; unsigned npk = 0;
    while ((pkt = plm_demux_decode(dm)) && npk < 4000u && (n1 < cap - 4096 || n2 < cap - 4096)) {
        if (pkt->type == PLM_DEMUX_PACKET_AUDIO_1 && n1 + pkt->length <= cap) { memcpy(a + n1, pkt->data, pkt->length); n1 += pkt->length; npk++; }
        else if (pkt->type == PLM_DEMUX_PACKET_AUDIO_1 + 1 && n2 + pkt->length <= cap) { memcpy(a2 + n2, pkt->data, pkt->length); n2 += pkt->length; }
        else if (pkt->type == PLM_DEMUX_PACKET_VIDEO_1 && npk > 400u) break;
    }
    for (int s = 0; s < 2; s++) {
        const uint8_t *d = s ? a2 : a; const size_t len = s ? n2 : n1; unsigned rate = 0, ch = 0, ns = 0; double peak = 0, rms = 0;
        if (!len) { snprintf(b, sizeof b, "PLMBENCH adx stream %d: no packets (stream type 0x%02x)", s, 0xC0 + s); sink(b); continue; }
        const double t0 = now_ms(); const int r = adx_decode(d, len, &rate, &ch, &peak, &rms, &ns, 8); const double t1 = now_ms();
        if (r) { snprintf(b, sizeof b, "PLMBENCH adx stream %d: %zu bytes, header check failed (%d); first bytes %02x %02x %02x %02x %02x %02x %02x %02x", s, len, r, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]); sink(b); continue; }
        snprintf(b, sizeof b, "PLMBENCH adx stream %d: %zu bytes demuxed, %u ch %u Hz, decoded %.2f s of audio in %.2f ms (%.1fx realtime); peak %.0f rms %.0f", s, len, ch, rate, ns / (double)rate, t1 - t0,
                 (ns / (double)rate) * 1000.0 / (t1 - t0 > 0 ? t1 - t0 : 1), peak, rms); sink(b);
    }
    plm_demux_destroy(dm);
}
void sa2v_plm_bench_run(const char *path, int frames, void (*sink)(const char *)) {
    char b[200]; snprintf(b, sizeof b, "PLMBENCH start: %s, %d frames", path, frames); sink(b);
    if (sa2v_plm_arena_open(16u << 20) < 0) { snprintf(b, sizeof b, "PLMBENCH arena alloc failed"); sink(b); return; }
    pb_sink = sink; sink("PLMBENCH arena 16 MB ok");
    { SceUID pt = sceKernelCreateThread("plm_prog", progress_thread, 0x10000100, 0x4000, 0, 0, NULL); if (pt >= 0) sceKernelStartThread(pt, 0, NULL); }
    pb_job a = { path, frames, 0 }; run_decode(&a); if (sa2v_plm_arena_used() > sa2v_plm_arena_size()) sink("PLMBENCH arena exhausted"); { char m[80]; snprintf(m, sizeof m, "PLMBENCH arena used by one decoder: %u KB", (unsigned)(sa2v_plm_arena_used() >> 10)); sink(m); } sa2v_plm_arena_reset(); line(sink, "A main thread", &a);
    const int masks[3] = { 0x20000, 0x40000, 0x80000 };
    for (int i = 0; i < 3; i++) {
        pb_job j = { path, frames, masks[i] }, *pj = &j; char nm[40]; snprintf(nm, sizeof nm, "B worker core %d", i + 1);
        SceUID t = sceKernelCreateThread("plm_b", worker, 0x10000100, 0x20000, 0, masks[i], NULL);
        if (t < 0) { snprintf(b, sizeof b, "PLMBENCH %s: thread create %d", nm, t); sink(b); continue; }
        sceKernelStartThread(t, sizeof pj, &pj); sceKernelWaitThreadEnd(t, NULL, NULL); sceKernelDeleteThread(t); line(sink, nm, &j); sa2v_plm_arena_reset();
    }
    { pb_job j1 = { path, frames, 0x20000 }, j2 = { path, frames, 0x40000 }, *p1 = &j1, *p2 = &j2;
      SceUID t1 = sceKernelCreateThread("plm_c1", worker, 0x10000100, 0x20000, 0, 0x20000, NULL), t2 = sceKernelCreateThread("plm_c2", worker, 0x10000100, 0x20000, 0, 0x40000, NULL);
      if (t1 >= 0 && t2 >= 0) { sceKernelStartThread(t1, sizeof p1, &p1); sceKernelStartThread(t2, sizeof p2, &p2); sceKernelWaitThreadEnd(t1, NULL, NULL); sceKernelWaitThreadEnd(t2, NULL, NULL);
          line(sink, "C two workers, core 1", &j1); line(sink, "C two workers, core 2", &j2); }
      if (t1 >= 0) { sceKernelDeleteThread(t1); }
      if (t2 >= 0) { sceKernelDeleteThread(t2); } }
    sa2v_plm_arena_reset(); adx_check(path, sink);
    sink("PLMBENCH done");
}
