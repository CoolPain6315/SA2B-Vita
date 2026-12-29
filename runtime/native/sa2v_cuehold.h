/* sa2v_cuehold.h: one UI sound cue held until it can really be heard (pure, header-only; host test runtime/tests/test_cuehold.c).
 *
 * Why (playtest 2026-11-14, "the equip sound sometimes does not play"): the Costumes menu queued its confirm cue 0x8001 BEFORE the
 * live swap, and a swap to or from a costume that ships voice banks reloads the character's voice / SE banks on the next frame
 * (sa2v_skins.c sk_reload_voice), which first stops every sound channel (0x437E90): the cue was cut after about one frame. Costumes
 * without voice banks kept the sound, hence "sometimes".
 * Rule: the cue is queued after the swap; while a deferred bank reload is still pending it waits (at most SA2V_CUEHOLD_WAIT frames),
 * and a cue the game refuses (no free slot, slot -1) is retried on the next frames (at most SA2V_CUEHOLD_RETRY times). */
#ifndef SA2V_CUEHOLD_H
#define SA2V_CUEHOLD_H
#include <stdint.h>

#define SA2V_CUEHOLD_WAIT  30   /* frames a cue waits for a pending bank reload (the reload runs on the frame after the swap) */
#define SA2V_CUEHOLD_RETRY 8    /* refused queue attempts before the cue is dropped */

typedef struct { int id; uint16_t age; uint8_t refused; } sa2v_cuehold;

/* a new cue replaces a held one (one confirm per press; the newest press is the one to hear) */
static inline void sa2v_cuehold_set(sa2v_cuehold *h, int id) { h->id = id; h->age = 0; h->refused = 0; }
static inline void sa2v_cuehold_drop(sa2v_cuehold *h) { h->id = 0; }
/* once per attempt: the id to queue now, or 0 (nothing held, or still waiting while busy = a bank reload is pending) */
static inline int sa2v_cuehold_due(sa2v_cuehold *h, int busy) {
    if (!h->id) return 0;
    if (busy && h->age < SA2V_CUEHOLD_WAIT) { h->age++; return 0; }
    return h->id;
}
/* the queue result of the id due() returned: a slot (>= 0) ends it, a refusal (< 0) keeps it for a retry until RETRY is spent.
 * Returns 1 when the cue is finished (played or given up). */
static inline int sa2v_cuehold_result(sa2v_cuehold *h, int rc) {
    if (rc >= 0 || ++h->refused >= SA2V_CUEHOLD_RETRY) { h->id = 0; return 1; }
    return 0;
}
#endif
