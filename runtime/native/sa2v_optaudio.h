/* sa2v_optaudio.h: music + menu sounds for the pre-boot GAME SETTINGS screen (sa2v_optscreen.c).
 *
 * No game audio exists before boot, so the screen plays its own copy of the game's sounds from one card file,
 * ux0:data/sa2v/mods/ui/optscreen_audio.bin (baked by tools/ui/make_optscreen_audio.py from the user's own game files;
 * game-derived, never in git). Missing / bad file = silence, the screen works the same.
 *
 * What the game itself uses (VERIFIED by disassembly of sonic2app.exe):
 *   music  ADX/advsng_3.adx: the options menu init 0x66C7E0 (called from the main menu input 0x664A2D right before
 *          CurrentMenu [0x1D7BB10] = 6, the jump table 0x666598 case 6 = options handler 0x66C970) plays it via 0x442E10.
 *   SE     the options handlers 0x66CB5C..0x66DB9E call 0x437260 with ESI = 0x8000 (move), 0x8001 (select), 0x8009 (back),
 *          0x800A (refused). 0x435180 picks the bank from id & 0xF000 (0x8000 = MLT/menu/0.csb); the cue is CUE id N
 *          (HYPOTHESIS, strong: the CSB CUE table's id column is 0..37 in row order, id 4 = menu000004 does not exist,
 *          so id 9 = menu000010 and id 10 = menu000011, not menu000009 / menu000010 as AUDIT_UI_ASSETS.md guessed).
 *
 * File format (little endian): "SA2A", u32 version 1, u32 rate (Hz, the output rate = the music's), u32 count, then
 * count x {u32 kind (0 = ADX file, 1 = PCM s16 mono at rate), u32 tag (0 for the music, else the game sound id),
 * u32 offset, u32 size}. Data 4-byte aligned.
 *
 * Split: a platform-neutral core (file parse, ADX decoder with loop, mixer, fade) tested on the Mac
 * (runtime/tests/test_optaudio.c, `make -C runtime test-optaudio`), and the Vita driver (__vita__): one BGM port
 * (sceAudioOutOpenPort BGM, stereo, the file's rate) fed by one thread. sa2v_optaudio_stop() fades out, joins the
 * thread, releases the port and frees the file's memory block before it returns: nothing is left open for the game. */
#ifndef SA2V_OPTAUDIO_H
#define SA2V_OPTAUDIO_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_OA_VERSION 1
enum { SA2V_OA_KIND_ADX = 0, SA2V_OA_KIND_PCM = 1 };
enum { SA2V_OA_CLIP_MOVE = 0, SA2V_OA_CLIP_SELECT, SA2V_OA_CLIP_BACK, SA2V_OA_CLIP_REFUSED, SA2V_OA_NCLIP };
#define SA2V_OA_VOICES 4

/* ADX type 3, 4-bit, 18-byte frames, 1 or 2 channels, decoded with the game decoder's float model (0x854120 / 0x853A30):
 * scale = ((hdr & 0x1FFF) + 1) / 32768, k1 = (int)(2c*4096), k2 = (int)(-c*c*4096) from the cutoff, c1 = k1/4096,
 * y = p1*c1 + p2*c2 + nib*scale (float history, + 1.9e-6 after each frame), output y*32768 rounded and clamped */
typedef struct {
    const uint8_t *d; uint32_t len;
    uint32_t off, nch, rate, ns;
    int32_t k1, k2;
    float c1, c2;
    int loop; uint32_t loop_start, loop_end;    /* samples; loop_end exclusive */
    uint32_t pos;                               /* next sample */
    float h1[2], h2[2];
    float s1[2], s2[2]; int snap;             /* history at loop_start (taken on the first pass) */
} sa2v_adx;
int sa2v_adx_open(sa2v_adx *a, const uint8_t *d, uint32_t len);   /* 0 = ok, <0 = not a supported ADX */
/* `frames` stereo frames (mono is duplicated) into out; loops forever when the header loops; returns frames written
 * (< frames only at the end of a non-looping stream) */
int sa2v_adx_read(sa2v_adx *a, int16_t *out, int frames);

typedef struct { const int16_t *pcm; uint32_t n; } sa2v_oa_clip;
typedef struct {
    uint32_t rate;
    int have_music;
    sa2v_adx music;
    sa2v_oa_clip clip[SA2V_OA_NCLIP];
    struct { int clip; uint32_t pos; } voice[SA2V_OA_VOICES];   /* clip -1 = free */
    int music_q8, sfx_q8;                     /* gains, 256 = 1.0 */
    int32_t fade_len, fade_left;              /* frames; fade_left counts down once a fade was asked for */
    int fade_req;                             /* atomic: frames asked by sa2v_oa_fade_out (0 = none) */
    int pend[SA2V_OA_NCLIP];                  /* atomic: plays asked by the screen thread, taken by the mixer */
    int done;
} sa2v_oa_core;

/* parse the file buffer (kept by the caller while the core runs); returns the number of usable parts (0 = nothing) */
int  sa2v_oa_init(sa2v_oa_core *c, const uint8_t *buf, uint32_t len);
int  sa2v_oa_clip_for_tag(uint32_t tag);           /* 0x8000 -> MOVE ... -1 = not used */
int  sa2v_oa_clip_for_sound(int os_snd);           /* SA2V_OS_SND_* -> clip (CHANGE = the move tick), -1 = none */
void sa2v_oa_play(sa2v_oa_core *c, int clip);      /* any thread */
void sa2v_oa_fade_out(sa2v_oa_core *c, int frames);/* any thread: fade everything to silence, then done */
/* the mixer (audio thread): `frames` stereo frames; returns 1 while sound should continue, 0 once the fade ended */
int  sa2v_oa_mix(sa2v_oa_core *c, int16_t *out, int frames);

#ifdef __vita__
/* load the file and start the player (logs every step); 1 = playing, 0 = silent (no file, bad file or no port) */
int  sa2v_optaudio_start(const char *path, void (*log)(const char *line));
void sa2v_optaudio_sound(int os_snd);              /* SA2V_OS_SND_*; no-op when silent */
/* fade out (~0.3 s), join the thread, release the port, free the memory; logs each step; safe when not started */
void sa2v_optaudio_stop(void (*log)(const char *line));
#endif

#ifdef __cplusplus
}
#endif
#endif
