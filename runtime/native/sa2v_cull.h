/* sa2v_cull.h: Phase 2 Stage 2f part 2, the exact mesh-set frustum cull of the native GC-model draw (helper, 2026-10-28;
 * docs/PHASE2F_CULLING.md section 3, work/phase2f/RESULT.md). Switch: chunkdraw bit CDW_CULL (524288), default off.
 *
 * sa2v_cull_test(d, prim, start, count) answers, from the D3D9 front end's state alone (d->st: the state the
 * DrawPrimitive(prim, start, count) about to be issued would draw with), whether that draw provably produces no pixel:
 * every vertex it fetches lies strictly outside one plane of the clip volume (x = +-w, y = +-w, or w < 0), with a
 * rounding margin far above float32's for the vertex program's position computation. 1 = no pixel can be produced
 * (the caller may skip the draw), 0 = draw it (anything not provable: other targets, viewports, programs, layouts).
 *
 * How a skip is done (exact for the front end and the game; sa2v_chunkdraw.c cdw_draw_vb and sa2v_packet.c pk_call_do):
 * the caller arms d->cull_req = 1 and issues the DrawPrimitive through its normal route (same dispatch, same guest
 * stack words, same COM counters, same return value 0); the front end's DrawPrimitive body (sa2v_d3d9_fe_draw) and the
 * packet draw (pk_draw_packet) then skip their backend draw, stats and dirty-bit clear, and set cull_req = 2, so the
 * recorder's `after` hook does not report the call; the caller clears cull_req after the call. The dirty bits stay set
 * (the next draw sends the union of changes: the backend resolves the same state for it).
 *
 * Proof conditions, all checked per draw (anything else: 0):
 *   - TRIANGLELIST / STRIP / FAN (no points or lines: their size could reach in), a vertex shader and a declaration;
 *   - render target 0 is the device's implicit back buffer and the viewport is exactly (0, 0, its width, its height):
 *     the GXM backend then maps clip x/w = +-1 onto the whole colour surface with the region clip NONE or a scissor
 *     inside it (runtime/gxm/sa2v_gfx_gxm.c), so a point outside |x| <= w cannot reach a pixel centre; scissor, depth
 *     range, user clip planes and depth / stencil tests only remove pixels;
 *   - the program's position output lanes x, y, w are an affine function of the POSITION input through mov / add /
 *     sub / mul / mad / dp3 / dp4 with negation only, constant operands from non-relative c registers or `def`
 *     literals, no flow control or predication anywhere in the program (straight-line: the last write defines a lane);
 *   - POSITION is FLOAT3 (w = 1) or FLOAT4 on stream 0 with frequency 1; the fetched byte range lies inside the vertex
 *     buffer; every fetched coordinate is finite.
 * Exactness of the test: for each plane q (affine in the vertex), max over the vertices' bounding box of q(v) is
 * computed exactly in form (per-lane min/max selection) in double precision; the GPU's float32 value of q(v) differs
 * from the exact one by at most gamma_n * M(|v|), M = the magnitude form of the computation (sum of |terms|, carried
 * through every operation), n = the rounding depth of the slice; the margin used is max(2^-12, n * 2^-21) * M (at
 * least 2^9 times gamma_n for the depths seen): cull iff max q + margin * max M < 0 for some plane. By convexity every
 * triangle is then outside that half-space, and a rasteriser (clipper or guard band) produces fragments only from
 * points with w > 0 and |x|, |y| <= w. Caches (exact: keyed on every input they summarise): the program analysis per
 * shader id and front-end res_gen; the declaration's POSITION element per id; the plane rows per program and the
 * bitwise values of the constant registers the slice reads; the box per (buffer id, its Unlock generation wgen, byte
 * offset, stride, vertex count, components) and res_gen. */
#ifndef SA2V_CULL_H
#define SA2V_CULL_H
#include <stdint.h>
struct sa2v_d3d9;
#define CDW_CULL 524288                 /* chunkdraw bit (sa2v_chunkdraw.h) */
int  sa2v_cull_test(struct sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count);
/* counters: 0 tests, 1 culled, 2 refused target/viewport, 3 refused program, 4 refused layout/buffer, 5 not culled
 * (box inside or crossing), 6 plane evaluations, 7 box builds, 8 culled vertices, 9 verify checks, 10 verify BAD (a
 * would-cull draw with a vertex inside every clip half-space in float32), 11 verify tight (culled, but not against a
 * 1 % enlarged frustum), 12 frames that ran a test (front end d->frames changes), 13 vertices read for boxes */
#define SA2V_CULL_NCOUNT 14
extern uint32_t sa2v_cull_counts[SA2V_CULL_NCOUNT];
/* mdraw 2026-12-12: run.cfg / ab_live cdw_cull=0|1|2 (poc main.c): 0 off, 1 cull (= chunkdraw bit CDW_CULL), 2 verify =
 * CDW_CULL set and sa2v_cull_verify = 1: sa2v_cull_test re-checks every draw it would cull per vertex in float32 from
 * fresh buffer bytes and constants (counters 9..11) and returns 0, so nothing is skipped. Live-switchable: every cache
 * here is keyed on the exact inputs it summarises (never on continuity) and a culled call still takes its normal
 * route (packet recordings, wrapper caches and COM counters see it), so turning the bit on or off between frames
 * leaves no state that assumes either setting. */
extern int sa2v_cull_verify;
/* mdraw 12-12b: cdw_cull=3 = 1 + sa2v_cull_timing (the CULLT cost line: test / evaluation / box time per frame and the
 * draw call time after a kept vs a culled test, i.e. what a cull saves on this core); cdw_cull_minv=N: draws fetching
 * fewer than N vertices are not tested (sa2v_cull_minv). Call sites report each tested draw with sa2v_cull_site(site
 * 0 COM / 1 packet / 2 l3, culled, t0 = sa2v_cull_clock() taken after the test, 0 when timing is off). */
extern int sa2v_cull_timing, sa2v_cull_minv;
uint64_t sa2v_cull_clock(void);
void sa2v_cull_site(int site, int culled, uint64_t t0);
void sa2v_cull_report(void (*sink)(const char *));
void sa2v_cull_reset(void);
#endif
