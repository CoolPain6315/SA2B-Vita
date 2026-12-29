/* sa2v_bootpause.h: per-step timing of the first frames of sa2v_mods_frame (final-bootpause, 2026-12-05).
 * The first 3 calls of sa2v_mods_frame (the first GameModeHandler frames after the boot loads) time each step and the
 * chaoprize / chaoext sub-steps; a step over SA2V_BOOTPAUSE_MS ms writes one "BOOTPAUSE step=<name> ms=<n>" line to the
 * app log. Diagnostic only: no game state is read or written. Defined in sa2v_mods.c (SA2V_BOOTPAUSE_IMPL); the other files
 * get weak fallbacks (timing off), so builds and host tests without sa2v_mods.c still link. */
#ifndef SA2V_BOOTPAUSE_H
#define SA2V_BOOTPAUSE_H
#include <stdint.h>

#define SA2V_BOOTPAUSE_MS 50u
#if defined(SA2V_BOOTPAUSE_IMPL)   /* sa2v_mods.c: the definitions (strong symbols) */
extern int sa2v_bootpause_on;
uint64_t sa2v_bootpause_now_us(void);
void sa2v_bootpause_note(const char *step, uint64_t t0_us);
#define SA2V_BP_ON() (sa2v_bootpause_on)
#else   /* every other file: weak fallbacks (timing off) when sa2v_mods.c is not linked (host tests); its strong definitions win */
__attribute__((weak)) int sa2v_bootpause_on;
__attribute__((weak)) uint64_t sa2v_bootpause_now_us(void) { return 0; }
__attribute__((weak)) void sa2v_bootpause_note(const char *step, uint64_t t0_us) { (void)step; (void)t0_us; }
#define SA2V_BP_ON() (sa2v_bootpause_on)
#endif
/* run `stmt`; while timing is on, note how long it took under `name` */
#define SA2V_BP_STEP(name, stmt) do { \
        if (SA2V_BP_ON()) { const uint64_t bp_t0_ = sa2v_bootpause_now_us(); stmt; sa2v_bootpause_note((name), bp_t0_); } \
        else { stmt; } \
    } while (0)
#endif
