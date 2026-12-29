/* sa2v_rpk.h: RENDER PACKET GROUPS (branch ov26-packet, 2026-11-26). The contract native drawers are written against.
 * (Not sa2v_packet.h: that name is the Phase 2 Stage 2a mesh-set packet, unrelated.)
 *
 * WHAT IT IS. A display group (the butterflies, the land, a foliage type ...) is drawn by a DRAWER on the packet thread (core 2) instead of by guest code on the main thread.
 * The main thread only CAPTURES fixed-size entries at the group's place in the display pass and SUBMITS them; its draws appear at exactly that place of the frame's draw order.
 *
 * WHAT IT STANDS ON (already in the tree, docs/NATIVE_MT.md s.7-9, 11; tests runtime/tests/test_fe_job.c, test_gfx_thread.c):
 *   - the front-end JOB (runtime/d3d9/sa2v_d3d9.h "front-end job context"): a private front-end state shadow + record buffer; while a thread is bound to a job its
 *     sa2v_d3d9_fe_* calls act on the job only;
 *   - the SPLICE record of the backend ring (sa2v_gfx_thread.c): the GXM thread plays the job's records at the splice position and waits for a job that is still being built.
 *     The main thread never waits.
 * This layer adds: the packet thread, the per-group entry buffers, the capture / submit calls, the re-sync of the main thread after a splice, the fallbacks and the counters.
 *
 * ---- THE THREE RULES A DRAWER MUST KEEP (each one was a measured failure of the earlier land job, NATIVE_MT.md s.10.5-10.6) ----
 * R1 (inputs)   The drawer reads ONLY: its entries, the group header, and stage-constant guest data (models, motions, shapes, texlists, vertex data the game never rewrites
 *               while the stage is loaded). It never reads guest scratch (matrix stack [0x1A557FC], render-state struct [0x1A557BC], 0x1934xxx caches, task memory, camera):
 *               the main thread is already running the next display callbacks or the next ticks. Whatever it needs from those is copied into the entry / header at capture.
 * R2 (outputs)  The drawer writes NO guest memory and calls only the front-end seam listed below. A scaled draw carries the scaled radius in the entry (no model write).
 *               Anything the stock display wrote that play code reads (land_blocks, record nodes, sound, task fields) is written by the CAPTURE code on the main thread.
 * R3 (exit state) Later draws inherit device state and guest render caches from the group (VERIFIED: without them 351 of 352 frames differ). The main thread cannot take
 *               them from the job (that is a wait). Rule: after a successful submit the capture code draws the group's LAST entries inline through the stock path
 *               (tail_inline of sa2v_rpk_submit; the drawer gets the entries before them). The main front-end shadow and the guest render caches were not touched by the
 *               packet, so they still agree with each other; the inline tail then sets, relative to the state before the group, what those entries set. For a group whose
 *               entries all set the same KINDS of state (and the tail covers every kind) that is exactly where the stock group left the main thread. A group whose
 *               entries set different kinds of state (several model kinds, lights on some pieces only) needs a tail with one entry of each kind in stock order, or an
 *               explicit exit-state step, named in exit_note, and the frame-hash proof below. Nothing is forced or invalidated: the splice only marks the main
 *               front-end state all dirty, because the backend's copy is the job's end state from there on.
 *               MEASURED for the butterflies on the host (tools/rpk, probe sa2v_rpk_r3.c, DL 18/5, 452 passes, per-draw resolved-state hashes, PS c0 / VS c155 dead lanes
 *               masked): every butterfly skipped except the last one that DRAWS (a clipped node draws nothing and leaves no device state) + the list's last node run for its
 *               guest write: 318,511 remaining draws, 1 differs (the tail butterfly's own VS constants, one pass: a second model kind, see exit_note); with no tail 149
 *               differ in 75 passes; with "the last node" instead of "the last node that draws" 147 differ. So: capture culls, tail = the last DRAWN entry.
 *               The stock butterfly draw also writes the current texlist word [[0x2670544]+0x20] and byte [0x1A55832] for every node, drawn or not: that is R2 work.
 * Proof per drawer (host): resolved-state hash of EVERY draw of the frame (NLH / SA2V_DRAW_HASH=4) equal to the stock run, rpk on and off; the record stream itself is
 * not byte-identical (state is re-sent after a splice). Hardware: sa2v_rpk verify mode (group drawn inline AND by the drawer into a compare buffer) before any A/B.
 *
 * ---- FRONT-END SEAM usable inside a drawer (thread is bound to the job by this layer; the device pointer is sa2v_rpk_dev()) ----
 *   sa2v_d3d9_fe_set_rs / _set_sampler / _set_texture_id / _set_stream_id / _set_decl_id / _set_consts_host / _fe_set_shader / _fe_draw / _fe_draw_up / _fe_draw_indexed_up
 *   lookups (read the resource tables only): sa2v_d3d9_fe_tex_id / _fe_vb_id / _fe_decl_id.   State reads: sa2v_d3d9_fe_job_state(dev), never dev->st.
 * Resource lifetime: a create / destroy of a texture, buffer, declaration or shader between submit and the end of the drawer cancels the job (the group is then drawn
 * inline by the main thread for that frame: no texture can be freed under a drawer). Uploads do not cancel. Lazy PNG textures fail a job: resolve them at capture.
 */
#ifndef SA2V_RPK_H
#define SA2V_RPK_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#include "sa2v_d3d9.h"

/* The frame header every submit carries (filled by sa2v_rpk_begin on the main thread). Drawers get it read-only. */
typedef struct sa2v_rpk_hdr {
    float    m0[12];        /* the top of the guest matrix stack ([0x1A557FC], 3x4) when the group began */
    uint32_t pass;          /* [0x25EFEE0] pass flags */
    uint32_t ctrl;          /* [0x25F02D8] control flags (the 0x80000 bit selects the lit variants) */
    uint32_t frame;         /* [0x1A5578C] frame counter */
    uint32_t steps;         /* [0x174B03C] game steps (animation phase) */
    uint32_t n;             /* entries in this submit */
    uint32_t user[8];       /* group-defined words set by the capture code before submit (fog, light slot, texlist id ...) */
} sa2v_rpk_hdr;

/* A drawer: runs on the packet thread, bound to the group's front-end job. `entries` = n * entry_bytes, as captured. `g` = guest memory for STAGE-CONSTANT reads only (R1).
 * Return 0 = drawn; nonzero = give up (the job fails; the main thread already drew the last entry, so the frame loses the other entries: count it, never return nonzero
 * for a condition the capture code could have tested). */
typedef int (*sa2v_rpk_draw_fn)(struct sa2v_d3d9 *dev, const uint8_t *g, const sa2v_rpk_hdr *h, const void *entries);

typedef struct sa2v_rpk_desc {
    const char *name;           /* log name ("butterflies") */
    sa2v_rpk_draw_fn draw;
    uint32_t entry_bytes;       /* fixed entry size (multiple of 4) */
    uint32_t max_entries;       /* per submit; the buffer is allocated once at registration (USER_RW memblock on the Vita) */
    uint32_t rec_bytes;         /* record buffer for the job: about 200 B a draw + 12 KB (one whole state) + UP vertex bytes if up_bytes is 0 */
    uint32_t up_bytes;          /* UP arena asked for at each post (0 = UP data copied into the record buffer) */
    const char *exit_note;      /* R3: what the last-entry rule does not cover for this group, or NULL */
    uint32_t max_reps;          /* chunk replay: representatives recorded per submit (0 = the group does not use it); about 12.7 KB each */
} sa2v_rpk_desc;

/* Registration: once, at boot or stage load, main thread. Returns a group id >= 0, or -1 (no memory / too many groups: the caller keeps the stock path). */
int sa2v_rpk_register(const sa2v_rpk_desc *d);

/* ---- capture, main thread, at the group's place in the display pass ----
 * begin: NULL = draw the whole group inline through the stock path this frame (rpk off, the group's previous job still running, device not ready). Otherwise the header
 *        (m0 / pass / ctrl / frame / steps filled from guest memory `g`; set user[] yourself).
 * add:   the next entry slot (entry_bytes, not cleared), or NULL when max_entries is reached (stop adding: draw the remaining entries inline AFTER submit, in order).
 * submit: tail_inline = R3's rule: the caller will draw the LAST tail_inline captured entries inline right after this call (in order), so the drawer is given
 *        entries 0 .. n - tail_inline - 1 (hdr.n).
 *        Returns 1 = spliced at this position (the main front-end state is all dirty now; nothing else changed);
 *                0 = not spliced, nothing changed: draw every captured entry inline through the stock path. */
sa2v_rpk_hdr *sa2v_rpk_begin(int gid, const uint8_t *g);
void *sa2v_rpk_add(int gid);
int   sa2v_rpk_submit(int gid, uint8_t *g, uint32_t tail_inline);
void  sa2v_rpk_abandon(int gid);            /* after a begin that will not be submitted */
void  sa2v_rpk_end(int gid);                /* REQUIRED after the group's inline draws: the tail after a submit that returned 1, the whole group after one that returned 0
                                               (verify mode stops listening to the stock draws here). Harmless after a begin that returned NULL. */

/* ---- CHUNK REPLAY: the drawer primitive for chunk-model draws (and any draw whose state is "the same as its neighbour's except the matrix") ----
 * Nothing of the game's state code is copied: the stock path draws ONE instance of each model inline on the main thread and its draws are recorded with their whole
 * resolved state (the representatives); the drawer replays a representative for every other instance, replacing texture 0 and the model-matrix registers
 * (VS c0-3, VS c12-15, PS c100-103), which it computes from the entry. MEASURED on the host (probe SA2V_RPK_SELFTEST=4, DL 18/5, 462 passes): 14,699 butterfly draws
 * replayed from a neighbour's state + their own texture and matrix registers: 0 resolved-state mismatches (and 1010 of 1011 group-first draws).
 * Why this is not the two record/replay losses: Stage 2a recorded and replayed guest writes + COM calls per mesh set ON THE MAIN THREAD (1.46x slower); S4a copied
 * every front-end call on the main thread for another thread to run (capture cost = the call's own cost). Here the main thread runs neither the state code nor the
 * front end for a packet instance: it writes one small entry; one stock draw per model per group pays for the recording (a 12 KB copy); the replay runs on core 2.
 * Use, main thread, inside begin .. submit:
 *   k = sa2v_rpk_rec_begin(gid);  ... draw the head instance(s) through the stock path ...  n = sa2v_rpk_rec_end(gid);   -> representatives k .. n-1 (one per stock draw)
 *   entries then name their representative index. Record an instance that is NOT the first draw of the group when there is a choice (the first draw after another
 *   kind of draw differed from the later ones in VS c40 / c52 once in 1011 groups).
 * Drawer: reps = sa2v_rpk_reps(gid, &n);  sa2v_rpk_replay(&reps[k], tex0, vs_c0_3, vs_c12_15, ps_c100_103).  Culling and the matrix registers are the drawer's own
 * (pure functions of the entry and the header; they must be bit-exact: verify mode rpk=2 checks every draw). */
typedef struct sa2v_rpk_rep { sa2v_gfx_state st; sa2v_gfx_draw g; uint8_t v[1024], ix[256]; uint32_t vb, ib; } sa2v_rpk_rep;
/* Capture through the stock call chain (chunk models: 0x716520 -> 0x42E6C0 -> cull -> 0x42D340 -> 0x42D500): while sa2v_rpk_cap is set, the native 0x42D500 calls
 * it where it would walk the polygon list; returning 1 means "captured" and the list is not walked (no state leaf, no strip, no draw on this thread). The hook reads
 * the instance matrix with sa2v_dlo_peek (sa2v_dlobj.c) and adds its entry; the drawer turns it into the 12 registers with sa2v_dlo_regs. Culled instances never
 * reach the hook. Set it around ONE instance's chain only. */
extern int (*sa2v_rpk_cap)(const uint8_t *g, uint32_t model);
void sa2v_rpk_pop(int gid);                 /* drop the last added entry (the tail instance, which is drawn inline instead) */
uint32_t sa2v_rpk_count(int gid);
int  sa2v_rpk_rec_begin(int gid);
int  sa2v_rpk_rec_end(int gid);
const sa2v_rpk_rep *sa2v_rpk_reps(int gid, uint32_t *n);
/* Representatives in the capture code's own table (kept across the packets of a frame): MEASURED on the host oracle, a representative recorded in an EARLIER callback
 * of the same frame counter and pass is exact (5,285 draws, 0 mismatches); one from the PREVIOUS frame is not (VS c20 moves with the camera: 2,130 of 7,835), and one
 * state for every model is not either (VS c40-43 / c49, render / sampler states differ between models: 340 of 16,294). So: one representative per model per frame + pass.
 * The table must stay untouched while a drawer that was given pointers into it may still run (sa2v_rpk_idle of every group that used it). */
int  sa2v_rpk_rec_begin_to(sa2v_rpk_rep *dst, uint32_t cap);
uint32_t sa2v_rpk_rec_end_to(void);
int  sa2v_rpk_idle(int gid);
uint32_t sa2v_rpk_replay(const sa2v_rpk_rep *r, uint32_t tex0, const float *vs_c0_3, const float *vs_c12_15, const float *ps_c100_103);

/* Line RPKT at stop (every mode, rpk=0 too when the capture code calls begin / end): main-thread microseconds between begin and end per group and per frame, split
 * stock inline / packet path: the first Vita run shows whether the main thread got cheaper. */

/* Inside a drawer */
struct sa2v_d3d9 *sa2v_rpk_dev(void);

/* run.cfg rpk=0|1|2 (host env SA2V_RPK): 0 off (begin returns NULL: stock), 1 on, 2 VERIFY: submit returns 0 (the caller draws the whole group inline as stock), the drawer
 * still runs into a job that is never spliced, and every drawer draw is compared with the stock draw of the same index by resolved state (line RPKV: MISMATCH must be 0).
 * The capture code needs nothing special for it except calling sa2v_rpk_end.
 * rpk_mask=bits: groups allowed (bit = gid). rpk_core=0..2 (default 2). Line "RPK" at stop: per group submits, spliced, inline fallbacks by reason, entries, drawer us,
 * GXM-thread waits at splices. */
extern int sa2v_rpk, sa2v_rpk_core; extern uint32_t sa2v_rpk_mask;
void sa2v_rpk_report(void (*sink)(const char *));
void sa2v_rpk_boot(void);                   /* starts the packet thread (optional: the first begin does it) */

#ifdef __cplusplus
}
#endif
#endif
