/* test_rvskip.c (host): audio_rvskip=1 is exact. Two reverb units with the same random coefficients and rings: A runs every
 * chunk (audio_rvskip=0), B with the skip. Input: bursts of noise with silent gaps long enough for the tail to decay to zero
 * (the Vita flushes denormals: here FTZ is emulated by the reverb's own TOWARDZERO + decay to 0 within the run). PASS: every
 * output sample equal as 16-bit PCM and as float up to the sign of zero, rings/states equal up to the sign of zero, and B skipped
 * some chunks. Build/run: cc -O2 -I runtime/imports -I runtime -I runtime/native -o /tmp/t_rvs tools/audio/test_rvskip.c -lm && /tmp/t_rvs */
#include "../../runtime/native/sa2v_aud2_mix.c"
#include <stdio.h>
static uint32_t rs = 12345; static float rnd(void) { rs = rs * 1664525u + 1013904223u; return (float)((int32_t)rs >> 8) / 8388608.0f; }
static void mk(aud2m_mixer *X, float *pool) {
    memset(X, 0, sizeof *X); aud2m_reverb *R = &X->rev; R->on = 1; R->pre = 0.5f; R->kp = 0.8f;
    uint32_t sizes[15] = { 256, 128, 256, 512, 256, 128, 1024, 1024, 2048, 1024, 512, 1024, 2048, 1024, 512 }; float *p = pool;
    for (int j = 0; j < 15; j++) { const uint32_t L = sizes[j];
        if (j < 6) { R->sr[j] = p; R->sm[j] = L - 1; R->sd[j] = L / 2 + 3; R->sw[j] = 7; R->sg[j] = 0.5f; R->sh[j] = 0.75f; }
        else { R->cring[j - 6] = p; R->cmask[j - 6] = L - 1; R->cdel[j - 6] = L - 5; R->cwi[j - 6] = 3; }
        p += L; }
    rs = 999;
    for (int k = 0; k < 12; k++) { R->gain[k] = 0.6f; R->og[k] = 0.7f; R->f0[k] = 0.3f + 0.01f * k; R->f1[k] = 0.2f; R->f2[k] = -0.1f; R->a1[k] = -0.5f; R->a2[k] = 0.2f; }
}
static int same(float a, float b) { uint32_t x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4); return (x & 0x7FFFFFFFu) || (y & 0x7FFFFFFFu) ? x == y : 1; }
static int16_t pcm(float f) { float v = f * 32767.0f; if (v > 32767.0f) v = 32767.0f; if (v < -32768.0f) v = -32768.0f; return (int16_t)v; }
int main(void) {
    static aud2m_mixer A, B; static float pa[20000], pb[20000];
    aud2m_fast = 1; aud2m_rvskip = 1; mk(&A, pa); mk(&B, pb);
    float a[4][AUD2M_N], b[4][AUD2M_N]; uint32_t bad = 0, badpcm = 0, chunks = 0;
    for (int c = 0; c < 60000; c++) {
        const int loud = (c % 6000) < 400;   /* 400 chunks of noise, then 5600 silent (~15 s at 48 kHz) */
        for (uint32_t i = 0; i < AUD2M_N; i++) a[0][i] = b[0][i] = loud ? rnd() * 0.5f : 0.0f;
        { const int rm = fegetround(); fesetround(FE_TOWARDZERO); reverb_block_fast(&A.rev, a[0], a[1], a[2], a[3], AUD2M_N, 0); fesetround(rm); }   /* reference: the full block (not through the skip's shared state) */
        aud2m_reverb_run(&B, b[0], b[1], b[2], b[3], AUD2M_N, 0);
        for (int ch = 0; ch < 4; ch++) for (uint32_t i = 0; i < AUD2M_N; i++) { if (!same(a[ch][i], b[ch][i])) bad++; if (pcm(a[ch][i]) != pcm(b[ch][i])) badpcm++; }
        chunks++;
    }
    uint32_t sbad = 0;
    for (int j = 0; j < 6; j++) { if (A.rev.sw[j] != B.rev.sw[j]) sbad++; for (uint32_t i = 0; i <= A.rev.sm[j]; i++) if (!same(A.rev.sr[j][i], B.rev.sr[j][i])) sbad++; }
    for (int j = 0; j < 9; j++) { if (A.rev.cwi[j] != B.rev.cwi[j]) sbad++; for (uint32_t i = 0; i <= A.rev.cmask[j]; i++) if (!same(A.rev.cring[j][i], B.rev.cring[j][i])) sbad++; }
    for (int k = 0; k < 12; k++) if (!same(A.rev.y1[k], B.rev.y1[k]) || !same(A.rev.y2[k], B.rev.y2[k]) || !same(A.rev.x1[k], B.rev.x1[k]) || !same(A.rev.x2[k], B.rev.x2[k])) sbad++;
    printf("chunks %u | zero-input %u, skipped %u (%.1f %% of all) | output float mismatches %u, pcm mismatches %u | state mismatches %u\n",
           chunks, aud2m_rvs[1], aud2m_rvs[2], 100.0 * aud2m_rvs[2] / aud2m_rvs[0], bad, badpcm, sbad);
    const int ok = !bad && !badpcm && !sbad && aud2m_rvs[2] > 0;
    printf("%s\n", ok ? "PASS" : "FAIL"); return !ok;
}
