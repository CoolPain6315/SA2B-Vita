/* Host WAV backend: the mixer's output goes to a 48 kHz stereo S16 .wav file and/or a memory capture. Driven by the caller
 * (`sa2v_wav_render`), so tests are deterministic: render as many frames as the virtual clock has advanced. */
#include "sa2v_mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wav_header(FILE *f, uint32_t rate, uint32_t frames) {
    uint8_t h[44]; uint32_t data = frames * 4u;
    memcpy(h, "RIFF", 4); le32(h + 4, 36 + data); memcpy(h + 8, "WAVEfmt ", 8); le32(h + 16, 16);
    h[20] = 1; h[21] = 0; h[22] = 2; h[23] = 0; le32(h + 24, rate); le32(h + 28, rate * 4u); h[32] = 4; h[33] = 0; h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4); le32(h + 40, data);
    fwrite(h, 1, 44, f);
}
int sa2v_wav_backend_init(sa2v_wav_backend *w, sa2v_audio_backend *be, const char *path, uint32_t capture_frames) {
    memset(w, 0, sizeof *w);
    sa2v_mixer_init(&w->m, 48000);
    w->block = 256;
    if (path) { w->fp = fopen(path, "wb"); if (!w->fp) return -1; wav_header((FILE *)w->fp, 48000, 0); }
    if (capture_frames) { w->cap = (int16_t *)calloc(capture_frames, 4); if (!w->cap) return -1; w->cap_frames = capture_frames; }
    sa2v_mixer_backend(&w->m, be);
    be->name = "wav";
    return 0;
}
void sa2v_wav_render(sa2v_wav_backend *w, uint32_t frames) {
    int16_t buf[256 * 2];
    while (frames) {
        uint32_t n = frames < w->block ? frames : w->block;
        sa2v_mixer_render(&w->m, buf, n);
        if (w->fp) fwrite(buf, 4, n, (FILE *)w->fp);
        if (w->cap && w->cap_used < w->cap_frames) {
            uint32_t k = w->cap_frames - w->cap_used; if (k > n) k = n;
            memcpy(w->cap + (size_t)w->cap_used * 2, buf, (size_t)k * 4); w->cap_used += k;
        }
        w->frames_written += n; frames -= n;
    }
}
void sa2v_wav_backend_finish(sa2v_wav_backend *w) {
    if (w->fp) { FILE *f = (FILE *)w->fp; fseek(f, 0, SEEK_SET); wav_header(f, 48000, w->frames_written); fclose(f); w->fp = NULL; }
    free(w->cap); w->cap = NULL;
    sa2v_mixer_destroy(&w->m);
}
