/* sa2v_trophies.h: native PS Vita trophies for SA2 (option `trophies`, default on in every game version).
 *
 * How it works (docs/features/TROPHIES.md has the format, sources, install steps and the Vita test plan):
 *  - The set is a homebrew trophy pack sce_sys/trophy/<TITLEID>_00/TROPHY.TRP inside the app (tools/trophies/make_trp.py;
 *    game-derived art, never in git). The NoTrpDrm plugin (Rinnegatamante) makes sceNpTrophy accept it unsigned.
 *  - No pack or no plugin: the worker thread logs one line and ends; every other call is a cheap no-op. Nothing blocks the
 *    game's main thread: all sceNpTrophy* calls run on one low-priority worker thread.
 *  - Triggers (sa2v_trophy_eval): read-only reads of the game's own save state, once per 30 frames from sa2v_mods_frame; a
 *    trophy is queued when its condition held in two consecutive polls (debounce against half-loaded save data).
 *  - The system's one-time "set up trophies" dialog needs the app to call sceCommonDialogUpdate while it runs: the GXM
 *    present (sa2v_gfx_gxm.c be_present) calls sa2v_trophy_dialog_update only while sa2v_trophy_dialog_active != 0; the dialog's
 *    Init/Update/GetStatus/Term all run in that hook (render thread), the worker only requests and waits.
 * Trophy numbers 0..14 are the rows of the PS3 list in tools/trophies (trophies.tsv). */
#ifndef SA2V_TROPHIES_H
#define SA2V_TROPHIES_H
#include <stddef.h>
#include <stdint.h>

#define SA2V_TROPHY_COUNT 15

extern int sa2v_trophies;                     /* option value (sa2v_opt.trophies); set before sa2v_trophies_init */
extern volatile int sa2v_trophy_dialog_active; /* SA2V_TROPHY_DLG_ST_*: nonzero while the present must call sa2v_trophy_dialog_update */
enum { SA2V_TROPHY_DLG_ST_IDLE = 0, SA2V_TROPHY_DLG_ST_BEGIN = 1, SA2V_TROPHY_DLG_ST_RUN = 2, SA2V_TROPHY_DLG_ST_DONE = 3 };
enum { SA2V_TROPHY_DLG_CONTINUE = 0, SA2V_TROPHY_DLG_FINISH = 1, SA2V_TROPHY_DLG_ABORT = 2, SA2V_TROPHY_DLG_GIVEUP = 3 };
#define SA2V_TROPHY_DLG_CAP_MS 30000u          /* abort the dialog after this (a first install takes a few s; an error popup
                                                  * waits for OK with status RUNNING forever: the abort + GetResult logs its code) */
#define SA2V_TROPHY_DLG_GRACE_MS 5000u         /* then wait this long for it to end before giving up */
#define SA2V_TROPHY_DLG_REPORT_MS 5000u        /* log the update count once, this long after Init */
/* pure per-frame decision (host-tested): status = sceNpTrophySetupDialogGetStatus() */
int sa2v_trophy_dlg_decide(int status, unsigned elapsed_ms, int abort_sent);
int sa2v_trophy_dlg_report_due(unsigned elapsed_ms, int already_reported);

/* ---- pack checks before any system call (pure, host-tested) ---- */
/* 1 when s is a 9-character id of A-Z / 0-9 (title id / comm id base) */
int sa2v_trophy_id_valid(const char *s);
/* TRP header + entry table in hdr (n bytes available): find file `name`. 0 found (off/size set), -1 not a TRP / truncated, -2 absent */
int sa2v_trophy_trp_find(const uint8_t *hdr, size_t n, const char *name, uint64_t *off, uint64_t *size);
/* TROPCONF.SFM text: 0 when <npcommid> == want ("SAVP00011_00"), -1 no npcommid, -2 different id; *platinum = a ttype="P" trophy */
int sa2v_trophy_sfm_check(const char *sfm, size_t n, const char *want, int *platinum, char *found, size_t found_cap);
/* first system trophy id of trophy 0 (SA2V_TROPHY_ID_BASE, set to 1 at run time when the installed pack has a Platinum) */
extern int sa2v_trophy_id_base;

/* ---- pure logic (host-tested) ---- */
/* Bit i = trophy i's condition holds right now in guest memory g (read only; g must cover the save area, >= 0x1DF0000
 * bytes). Trophies 12 and 13 have no known game state yet: their bits are never set. */
uint32_t sa2v_trophy_eval(const uint8_t *g);
/* short internal tag of a trophy (own words, not the PS3 text), "?" out of range */
const char *sa2v_trophy_tag(int id);
/* bit mask of trophies that have a working trigger */
uint32_t sa2v_trophy_implemented(void);

/* ---- unlock queue (thread safe) ---- */
void sa2v_trophy_unlock(int id);              /* queue trophy id (0..14) once; ignored when known unlocked / already queued */
void sa2v_trophy_mark_unlocked(uint32_t mask);/* trophies the system already holds (bit = trophy number): never queued again */
int  sa2v_trophy_pending(void);               /* queued and not yet delivered */
/* Deliver everything queued at the call: fn(system trophy id) returns >= 0 on success (an optional out value is the
 * platinum id the system reports, -1 none). A failed id is queued again until it failed 3 times, then dropped. Returns
 * the number of successes. Used by the worker thread; tests pass a fake. */
int  sa2v_trophy_pump(int (*fn)(int sys_id, int *platinum_id));
uint32_t sa2v_trophy_dropped(void);           /* bit mask of trophies dropped after 3 failures */
void sa2v_trophy_reset(void);                 /* tests */

/* ---- frame poll (main thread) ---- */
/* Call once per game frame with guest memory. Polls every 30th call when the feature is alive. */
void sa2v_trophies_frame(const uint8_t *g);
/* Test hook: poll now, ignoring the 30-frame cadence. */
void sa2v_trophies_poll_now(const uint8_t *g);

/* ---- Vita backend (sa2v_trophies.c, __vita__ only; no-ops on the host) ---- */
void sa2v_trophies_init(void (*log)(const char *line));   /* starts the worker thread when the option is on */
/* called by the GXM present while sa2v_trophy_dialog_active: color/depth/sync of the buffer being presented */
void sa2v_trophy_dialog_update(void *color, void *depth, void *sync, unsigned w, unsigned h, unsigned stride);
int  sa2v_trophies_state(void);               /* SA2V_TROPHY_ST_* */
enum { SA2V_TROPHY_ST_OFF = 0, SA2V_TROPHY_ST_WAIT = 1, SA2V_TROPHY_ST_SETUP = 2, SA2V_TROPHY_ST_READY = 3,
       SA2V_TROPHY_ST_NOPACK = 4, SA2V_TROPHY_ST_FAILED = 5 };
#endif
