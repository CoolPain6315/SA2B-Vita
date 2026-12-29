/* sa2v_relax_blob.c: relax_shadow_blob=1 (docs/RELAX_OPTIONS.md). The players' shadow callbacks (disp_shad, [task+0x2C]) re-draw the whole
 * skinned character through the motion drawer 0x780870 into a 512x512 mask (2.55 ms/frame on the Vita in Security Hall). With the key set,
 * runtime/native/sa2v_gfxdiag.c's shadow walk marks such a callback "blob active" (sa2v_relax_blob_enter .. _leave) and the 0x780870 wrapper
 * (runtime/native/sa2v_wssky.c) asks sa2v_relax_blob_draw(): the FIRST call inside the callback draws a flat 16-gon disc (hand-built chunk model,
 * sa2v_blob_model.h) with the game's own node draw 0x42E660 at the current matrix (the player's position / tilt that the callback just set up);
 * every other 0x780870 call of that callback is skipped. All the rest of the callback runs unchanged: mask scene begin 0x495A90, matrices, state,
 * scene end, registration 0x495D20 -- so the game's receiver pipeline samples the blob mask exactly as it samples the character mask.
 * Players' callbacks (VERIFIED by capstone scan of every `mov [reg+0x2C], imm` in 0x600000..0x800000 and by their call lists: 0x495A90 +
 * 0x780870 + 0x495D20): see fam[] below. Other objects' shadows are not touched. Everything is created once, at the first shadow pass with the
 * key on (one CRT malloc of the model slots, never freed); nothing is allocated or built per frame. */
#include "sa2v_relax.h"
#include "sa2v_guestcall.h"
#include "sa2v_blob_model.h"
#include <stdio.h>

int sa2v_relax_shadow_blob;               /* relax_shadow_blob= (live) */
int sa2v_relax_shadow_blob_scale = 100;   /* relax_shadow_blob_scale= percent of the family radius (live) */
int sa2v_relax_blob_active;               /* 1 while a player's shadow callback runs in blob mode */

#define GUEST_MALLOC 0x0077DFA0u          /* CRT malloc(size), cdecl (as sa2v_boardanim.h) */
#define NODE_DRAW    0x0042E660u          /* node draw callback of the tree walk: cdecl (model), cull test only for radius > 0 */

/* shadow callback -> disc radius (model units; Sonic is ~10 units tall, shoulders ~8 wide) */
static const struct { uint32_t fn; float r; const char *name; } fam[] = {
    { 0x0071E520u, 4.5f, "sonic/shadow/amy" },
    { 0x0072DCE0u, 5.5f, "knuckles" },
    { 0x0072E390u, 4.5f, "rouge" },
    { 0x0073E8B0u, 8.0f, "mech-73e8b0" },
    { 0x00745910u, 9.0f, "mech-745910" },
    { 0x0074FF20u, 9.0f, "mech-74ff20" },
};
#define NFAM ((unsigned)(sizeof fam / sizeof fam[0]))

static uint32_t b_va;                     /* guest address of the slot block, 0 = not created */
static int b_failed, b_scale_built;
static uint32_t b_cur;                    /* model of the callback in flight */
static int b_drawn;                       /* the blob of the callback in flight is drawn */
static uint64_t c_cast, c_draw, c_extra, c_unknown, c_nodraw; static uint32_t c_unknown_fn;

int sa2v_relax_blob_family(uint32_t fn) {
    for (unsigned i = 0; i < NFAM; i++) if (fam[i].fn == fn) return (int)i + 1;
    return 0;
}
void sa2v_relax_blob_unknown(uint32_t fn) {   /* a player's disp_shad that is not in fam[]: drawn normally; counted */
    if (!c_unknown++) c_unknown_fn = fn;
}

static void blob_apply_scale(uint8_t *g) {
    for (unsigned i = 0; i < NFAM; i++)
        sa2v_blob_set_radius(g + b_va + i * SA2V_BLOB_SLOT, fam[i].r * (float)sa2v_relax_shadow_blob_scale * 0.01f);
    b_scale_built = sa2v_relax_shadow_blob_scale;
}

/* shadow walk: a player's callback `fam_idx` (sa2v_relax_blob_family result) starts. Returns 1 = blob mode active (call _leave afterwards). */
int sa2v_relax_blob_enter(void *state, uint8_t *g, int fam_idx) {
    if (b_failed) return 0;
    if (!b_va) {
        const uint32_t size = NFAM * SA2V_BLOB_SLOT + 16u;
        const uint32_t blk = gc_call1(state, GUEST_MALLOC, size);
        if (blk < 0x10000u || blk + size >= 0x0C000000u) { b_failed = 1; return 0; }
        const uint32_t base = (blk + 15u) & ~15u;
        for (unsigned i = 0; i < NFAM; i++) sa2v_blob_build(g + base + i * SA2V_BLOB_SLOT, base + i * SA2V_BLOB_SLOT, fam[i].r * (float)sa2v_relax_shadow_blob_scale * 0.01f);
        b_va = base; b_scale_built = sa2v_relax_shadow_blob_scale;
    } else if (b_scale_built != sa2v_relax_shadow_blob_scale) blob_apply_scale(g);
    b_cur = b_va + (uint32_t)(fam_idx - 1) * SA2V_BLOB_SLOT;
    b_drawn = 0; c_cast++;
    sa2v_relax_blob_active = 1;
    return 1;
}
void sa2v_relax_blob_leave(void) {
    sa2v_relax_blob_active = 0;
    if (!b_drawn) c_nodraw++;   /* the callback never reached 0x780870 (it draws nothing for this player this frame) */
}
/* called by the 0x780870 wrapper while sa2v_relax_blob_active: 1 = handled (the wrapper pops the return address and returns) */
int sa2v_relax_blob_draw(void *state) {
    if (b_drawn) { c_extra++; return 1; }
    b_drawn = 1; c_draw++;
    gc_call1(state, NODE_DRAW, b_cur);
    return 1;
}

void sa2v_relax_blob_boot_log(void (*sink)(const char *)) {
    char b[200];
    snprintf(b, sizeof b, "RELAX shadow_blob=%d scale=%d%% (callbacks: sonic 71e520 knuckles 72dce0 rouge 72e390 mechs 73e8b0 745910 74ff20)", sa2v_relax_shadow_blob, sa2v_relax_shadow_blob_scale);
    sink(b);
}
void sa2v_relax_blob_report(void (*sink)(const char *), double nf) {
    if (!sa2v_relax_shadow_blob && !c_cast && !c_unknown) return;
    char b[300];
    snprintf(b, sizeof b, "RELAX shadow_blob=%d scale=%d%%: player shadow casts %llu (%.2f/frame) blobs drawn %llu extra 0x780870 skipped %llu casts without a draw %llu unknown player shadow fns %llu (first %08x)%s",
             sa2v_relax_shadow_blob, sa2v_relax_shadow_blob_scale, (unsigned long long)c_cast, c_cast / nf, (unsigned long long)c_draw, (unsigned long long)c_extra,
             (unsigned long long)c_nodraw, (unsigned long long)c_unknown, c_unknown_fn, b_failed ? " ALLOC FAILED" : "");
    sink(b);
}
