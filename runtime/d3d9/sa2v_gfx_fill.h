/* sa2v_gfx_fill.h: a deferred UP vertex payload (deferred vertex jobs, runtime/native/sa2v_vtxjob.h; 2026-10-28).
 * The caller of a backend's draw_up_fill does not have the vertex bytes yet: a job on another thread writes them.
 * post(f, dst) queues that job with its destination (dst stays valid and untouched by anyone else until the job is done)
 * and returns a ticket; wait(ticket) returns once the job finished writing dst (bounded waits inside, never a spin at high
 * priority). A backend that consumes dst later (the GXM submission thread) calls wait(ticket) first, on its own thread. */
#ifndef SA2V_GFX_FILL_H
#define SA2V_GFX_FILL_H
#include <stdint.h>

typedef struct sa2v_gfx_fill {
    uint32_t (*post)(const struct sa2v_gfx_fill *f, void *dst);   /* never returns 0 */
    void (*wait)(uint32_t ticket);
    const void *arg;                                              /* the job's inputs (valid until post returns) */
} sa2v_gfx_fill;

#endif
