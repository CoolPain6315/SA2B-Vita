/* sa2v_aud_diag.h: lightweight lock-free audio/voice/SFX diagnostic ring (run.cfg aud_diag=1).
 * Zero malloc, zero I/O on audio/CRI/mixer threads; drained periodically by the watchdog even when log_quiet=1. */
#ifndef SA2V_AUD_DIAG_H
#define SA2V_AUD_DIAG_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern int sa2v_aud_diag;   /* 0 = off (default), 1 = voices + slow CRI I/O + all drops/rollbacks/underruns, 2 = verbose SFX */

/* Guest memory pointer for [f=<FrameCount> lv=<level> gs=<GameState>] context (set once at boot). */
void sa2v_aud_diag_set_mem(const uint8_t *g);
uint64_t sa2v_aud_diag_now_us(void);

/* Shared voice-request correlation stamps (updated by PlayVoice 0x443130 -> VOX_READ -> VOX_DEC -> DS_EVT). */
extern volatile uint64_t sa2v_aud_diag_vox_t0_us;
extern volatile uint64_t sa2v_aud_diag_vox_read_us;
extern volatile int32_t  sa2v_aud_diag_vox_entry;
extern volatile uint32_t sa2v_aud_diag_vox_gen;
extern volatile uint32_t sa2v_aud_diag_vox_dec_gen;
extern volatile uint32_t sa2v_aud_diag_vox_ds_gen;

/* Lock-free MPSC log push (safe from any thread; drops cleanly if ring full, counting drops). */
void sa2v_aud_diag_log(const char *tag, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Drain all ready lines to `sink` (called from watchdog thread every ~0.5 s). */
void sa2v_aud_diag_drain(void (*sink)(const char *line));

#ifdef __cplusplus
}
#endif
#endif
