/* sa2v_musiclat.h: MUSICLAT, the music start latency probe (REGRESSIONS_LOG RG5, Jast final1205j O1 / O2 / O23), and the music_kick start aid.
 * See sa2v_musiclat.c for what each time means. Plain C99, host-testable (tests/test_musiclat.c); every event takes the time in microseconds. */
#ifndef SA2V_MUSICLAT_H
#define SA2V_MUSICLAT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern int sa2v_fmv_audio;       /* run.cfg fmv_audio=1 (default 1): the intro's event clock follows its song's first audio (sa2v_fmvsync.h); needs these events */
extern int sa2v_musiclat_on;     /* run.cfg music_lat=1: MUSICLAT lines (default 0) */
extern int sa2v_music_kick_ms;
extern int sa2v_music_early;     /* run.cfg music_early=1: open + read + keep the held stage song's .adx at its state-2 request (default 0) */   /* run.cfg music_kick=N: up to N ms per game frame of extra CRI server passes while a song is starting (default 0 = off) */
#define SA2V_MUSICLAT_MAX_LINES 50u
#define SA2V_MUSICLAT_DS 48u     /* mixer stream ids 0..47 = DirectSound buffers (the ADX music path) */

void sa2v_musiclat_set_log(void (*fn)(const char *line));
/* 1 = the probe or the kick wants events (the hooks return at once otherwise) */
int  sa2v_musiclat_wanted(void);

/* ---- events. Times are microseconds on one monotonic clock (sa2v_plat_mono_us on the Vita). */
/* main thread: the game (or our mod) asks for a song. fn "PlayMusic" / "Queue" / "Reset"; where e.g. "menu1.0" / "stage13" / "event"; name = file */
void sa2v_musiclat_req(uint64_t t, const char *fn, const char *where, const char *name);
/* VFS: a .adx file was opened (reused = from a kept descriptor), open_us = time the open itself took */
void sa2v_musiclat_open(uint64_t t, const char *path, int reused, uint32_t open_us);
/* ADX decoder (0x7D0A70): frames decoded in this call */
void sa2v_musiclat_decode(uint64_t t, uint32_t frames);
/* DirectSound Play on buffer id (the mixer stream id); looping = DSBPLAY_LOOPING (the music buffers loop, effects do not) */
void sa2v_musiclat_play(uint64_t t, uint32_t id, int looping);
/* mixer, guest side: `frames` source frames of DirectSound stream `id` (block_align bytes each) entered the ring at index wr_before */
void sa2v_musiclat_push(uint64_t t, uint32_t id, uint32_t rate, uint32_t block_align, const uint8_t *data, uint32_t frames, uint32_t wr_before);
/* mixer render (audio thread, right before sceAudioOutOutput): stream id has read its ring up to rd (monotonic) at gain vol */
void sa2v_musiclat_out(uint64_t t, uint32_t id, uint32_t rd, float vol);
/* main thread, once per game frame: frame gaps, emission */
void sa2v_musiclat_frame(uint64_t t);
/* music_kick: 1 = a song start is pending (requested, nothing decoded yet, < 5 s ago); kick_note adds the passes made this frame */
int  sa2v_musiclat_start_pending(uint64_t t);
void sa2v_musiclat_kick_note(uint32_t passes, uint32_t us);
/* the last song start, when it is the song `src`: 1 and its request / first-audio times (0 = not heard yet); else 0 */
int  sa2v_musiclat_audio(const char *src, uint64_t *t_req, uint64_t *t_out);
/* hot-path gate for the mixer render hook */
extern volatile int sa2v_musiclat_armed;
/* app glue (not in the host test build): hook install after run.cfg, the game-side request / frame calls */
void sa2v_musiclat_install(void);
void sa2v_musiclat_game_req(const uint8_t *g, const char *fn, uint32_t name_va);
void sa2v_musiclat_game_frame(void);
/* host tests */
void sa2v_musiclat_reset_all(void);
unsigned sa2v_musiclat_lines(void);
#ifdef __cplusplus
}
#endif
#endif
