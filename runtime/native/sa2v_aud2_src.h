/* sa2v_aud2_src.h: audio-thread-owned source reader for CRI effect voices (docs/AUDIO_REDESIGN.md stage audio_native=2,
 * Helper 5). One reader = one effect voice's sample source, decoded as the CRI chain does it
 *   CriAcStreamControllerMemory 0x843D30 (voice-manager server thread: the waveform's @UTF record in bank memory ->
 *   0x843C20 segment table: up to 3 complete ADX files, e.g. intro + loop body; the loop segment re-queued forever)
 *   -> input SJ -> CriAcDecoderAdx 0x848DA0 (per segment: header 0x854810, core init 0x8540A0 / 0x8540C0 / 0x854120 /
 *   0x8540D0, frames 0x853A30 up to the header's sample count, footer 0x8547D0, next header) -> output SJ (float)
 *   -> CriSrSourceSj 0x849DF0 (format 0)
 * without the SJ rings, the server thread or any guest structure: the caller copies the descriptor (bank base pointer,
 * the segment table, loop flag / segment, the render's x87 control word) during the drain; afterwards only the reader's
 * own state and the immutable bank bytes are read. Samples are the guest's bit for bit (PC24 with the CW's rounding;
 * work/audio-redesign/h5/RESULT.md). Threads: audio thread only, except sa2v_aud2_src_init (once, before first use). */
#ifndef SA2V_AUD2_SRC_H
#define SA2V_AUD2_SRC_H
#include <stdint.h>

#define SA2V_AUD2_SRC_MAXCH 2u          /* channels handled natively (SA2's effects: mono) */
#define SA2V_AUD2_SRC_MAXSEG 3u         /* 0x843C20 keeps at most 3 rows */

typedef struct {
    const uint8_t *base;                /* the waveform record in bank memory (guest [M+B4h]), host pointer */
    uint32_t seg_off[SA2V_AUD2_SRC_MAXSEG], seg_len[SA2V_AUD2_SRC_MAXSEG];   /* [M+0Ch + 8i], [M+10h + 8i] */
    uint32_t nseg, loop, loop_seg;      /* [M+8], [M+24h] (byte), [M+26h] (word): segment loop_seg repeats */
    uint32_t seg, pos, seg_end;         /* current segment, byte offset in base, its end */
    uint32_t in_adx;                    /* a header was parsed in this segment (the decoder's [134h]) */
    uint32_t total, done;               /* this ADX's sample count (header), samples decoded of it ([30h], [44h]) */
    uint32_t rate;                      /* Hz (header) */
    uint8_t nch, ver, flags, ended;     /* ended: no more samples, ever */
    uint16_t cutoff, key, mult, add;    /* key/mult/add: the scale scrambler (0 for unencrypted files) */
    int16_t k1, k2;                     /* predictor coefficients as 0x854120 stores them (S+8 / S+0Ah) */
    float c1, c2;                       /* k1 / 4096, k2 / 4096 as 0x853A30 rounds them */
    float p1[SA2V_AUD2_SRC_MAXCH], p2[SA2V_AUD2_SRC_MAXCH];   /* history (S+2Ch / S+30h + 8ch) */
    float frame[SA2V_AUD2_SRC_MAXCH][32];/* the last decoded frame */
    uint32_t fpos, flen;                /* next sample in frame[], samples valid in it */
    uint16_t cw;                        /* x87 control word the render runs with (SA2: 0x0C3F = PC24, chop) */
    uint8_t p24, rc;                    /* derived from cw: PC24?, x87 RC field (0 near, 1 down, 2 up, 3 chop) */
    uint32_t nch0;                      /* channel count of the first ADX (the voice's; later ones must match) */
    uint8_t kf_ok;                      /* the anti-denormal constant is a float value (the fast path needs it) */
    uint32_t slow;                      /* channel frames decoded by the exact code (statistics) */
} sa2v_aud2_src;

extern int sa2v_aud2_src_fast;          /* 1 (default): PC24 frames in float with an exact fallback; 0: exact only */
/* once: copies the decoder's constants (nibble table, scale / coefficient / anti-denormal constants) from the guest
 * image (read-only data, never written by the game). memory = guest memory base. Returns 0. */
int sa2v_aud2_src_init(const void *memory);
/* a voice from its segment table (offsets relative to base). Returns 0 (the first segment's ADX header is checked
 * here), or -1 when the reader does not reproduce the file (not an 0x8000 ADX header, not 18-byte 4-bit frames,
 * more than SA2V_AUD2_SRC_MAXCH channels, encrypted (flags != 0), version >= 4 with a short header): keep that voice
 * on the CRI path. */
int sa2v_aud2_src_open(sa2v_aud2_src *s, const uint8_t *base, const uint32_t *seg_off, const uint32_t *seg_len,
                       uint32_t nseg, int loop, uint32_t loop_seg, uint16_t cw);
/* the same from the guest's CriAcStreamControllerMemory M (reads M only, during the drain): needs M's segment table,
 * i.e. [M+34h] == 2 (0x843D30's first pass parsed the @UTF record): returns 1 = not ready yet (try at the next drain;
 * the guest gets no samples before that pass either), 0 = open, -1 = not reproducible (CRI path). */
int sa2v_aud2_src_open_guest(sa2v_aud2_src *s, const void *memory, uint32_t M, uint16_t cw);
/* decode up to n samples per channel into out[ch][0..n) (ch < s->nch); returns the samples produced (< n only at the
 * end of the stream). Sets and restores the host rounding mode for s->rc. Never touches guest memory. */
uint32_t sa2v_aud2_src_read(sa2v_aud2_src *s, float *const out[], uint32_t n);
/* as CriSrSourceSj 0x849DF0 (format 0) fills a channel set: out[ch] gets min(n, left) samples and the rest of the n
 * zeroed, fl[ch] = 1; with no sample at all the buffers are left as they are and fl[ch] = 0. Returns the samples. */
uint32_t sa2v_aud2_src_fill(sa2v_aud2_src *s, float *const out[], uint8_t *fl, uint32_t n);
#endif
