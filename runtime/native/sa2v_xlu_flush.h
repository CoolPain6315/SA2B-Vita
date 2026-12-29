/* sa2v_xlu_flush.h: Phase 2 Stage 2b, the queued translucent flush (helper H-F, 2026-10-28; docs/PHASE2_RENDER_PLAN.md
 * section 5 "2b", rules section 8; packet contract runtime/native/sa2v_packet.h; report work/phase2/hf/RESULT.md).
 *
 * What the flush is (VERIFIED, disassembly 0x493A90-0x493E71, PERFORMANCE.md 2026-10-28 00:50): guest 0x493A90 runs
 * after the display walk 0x470010. Its queue ([0x1A5A3C8] = entry pointer array, [0x1A5A3CC] = count) holds the
 * translucent / depth-sorted parts the task callbacks queued (City Escape: ~30 entries, ~48-64 draws per frame).
 *   1. cocktail sort of the pointer array by the float at entry+0 (x87 FCOMPP; a swap only on "greater", so the order
 *      of equal or unordered (NaN) keys is the queue order: the sort is stable as the guest writes it);
 *   2. 0x487060(eax = 2) (queue lighting);
 *   3. per entry, in sorted order: [[0x2670544] + 20h] = entry+5Ch; fog toggle 0x420510 when entry+70h bit 0 changes
 *      the fog flag [0x25EFFCC]; then a queued function (entry+8 == 0: push the matrix stack, copy the entry's matrix,
 *      call entry+4(entry+8) or (entry+68h == 0) the task's display through 0x493A50, pop) or a queued MODEL
 *      (entry+8 != 0: push + matrix copy, light 0x426E40 / 0x495EB0 / 0x496270 when entry+70h bit 1, then
 *      0x42B5A0(ebx = model) for a plain model (the GC model draw: 0x42BED0, chunkdraw), 0x494890 / 0x494980 for the
 *      deformed kinds, light restore, pop);
 *   4. fog back on, count = 0.
 * Every draw of the flush is a COM draw issued from inside those callees, in the entries' sorted order; within an entry
 * the mesh sets' order is 0x42BED0's (opaque list, then translucent list, each in model order).
 *
 * ---------------------------------------------------------------------------------------------- switches
 * run.cfg xlu_flush=N (host env SA2V_XLU_FLUSH=N), bitmask, default 0 = the translated 0x493A90, unchanged:
 *   1  native 0x493A90 (sa2v_xlu_flush.c, x86c-generated, exact: tools/x87sem/difftest/xlu_flush_native_diff.sh): the
 *      sort and the dispatch loop run as C; every callee (0x42B5A0 and the draws below it) is called exactly as the
 *      guest calls it (same frame, registers, x87 state, order). The packets of the entries' mesh sets are H-A's
 *      (chunkdraw bit CDW_PACKET): the flush needs NO new packet field (below).
 * The translated body stays linked as tsx_493a90 (objcopy --redefine-sym, work/phase2/hf/RESULT.md) and runs when the
 * bit is clear: cost when off = one load + branch per flush (one call per frame).
 *
 * ---------------------------------------------------------------------------------------------- 2b with packets
 * Order is preserved BY CONSTRUCTION: a packet (H-A, sa2v_packet.c) is replayed at the position of its mesh set inside
 * 0x42BED0's loop, inside the same 0x42B5A0 call of the same flush entry, so the stream order of a packet run equals the
 * COM run's for any sort result. Packets are keyed on (mesh-set address | pass, 0x42BED0's frame base): the flush's
 * frame base differs from the land table's, so a model drawn both ways has separate packets. No field is added to
 * sa2v_pkt / sa2v_pkt_record for 2b. Invalidation rows the 2b flip tests add to docs/PHASE2_2A_CONTRACT.md table V
 * (proposed; the lead owns the table):
 * | Source of change (flush only)                      | Packet field(s)            | Rule                                   | Validity | Flip test |
 * | sort order changes (depths move; the previous set  | rs_post / ss_post (the     | the 0x42BDB0 state-cache words the set | V3 input | X1 swap two entries' depths: the stream follows the new
 * |   drawn before a set is another entry's)           |   diff against the cache)  |   reads are inputs: a new predecessor  |  words   |    order, identical to the COM path's for both orders
 * |                                                    |                            |   = rebuild, never a stale diff        |          |
 * | entry+5Ch -> [[0x2670544]+20h] (per entry)          | STATIC lanes / rs_post     | an input word when the set reads it    | V3       | X2 change entry+5Ch between two frames
 * | fog toggle 0x420510 between entries (entry+70h b0)  | none (set outside the set) | the fog render states are front-end    | — (C1)   | X3 flip entry+70h bit 0: resolved fog state per draw
 * |                                                    |                            |   state the packet neither sets nor    |          |    equals the COM path's (H-B: the backend resolves
 * |                                                    |                            |   reads; the backend resolves it from  |          |    fog from `st` at apply, never from the packet)
 * |                                                    |                            |   `st` at apply                        |          |
 * | per-entry light 0x495EB0 / 0x496270 (+70h bit 1)   | FRAME lanes (here per      | lane values are re-read live at every  | — (lane) | X4 flip entry+70h bit 1 / move the light point: the
 * |                                                    |   ENTRY, not per frame)    |   use (FRAME = DRAW for the flush)     |          |    uploaded lanes equal the COM path's
 * | entry matrix (0x42B5A0 writes 0x1AF1160/0x1AF14E0) | DRAW lanes                 | re-read live                           | —        | X5 move a queued car between frames
 * | entry kind (+8 / +68h / +6Ch / +6Eh)                | none (another callee)      | 0x494890 / 0x494980 (deformed, UP via  | —        | X6 switch an entry's kind: refused sets counted, stream
 * |                                                    |                            |   0x41C9B0 flag 0) are not 0x42BED0    |          |    identical
 * The bit-for-bit requirements of the task: SORT = the native's sort is the translated one (difftest: the pointer
 * array, every callee call and its arguments in order, compared per case, NaN / equal keys included); BLENDING = the
 * blend render states are set by the set's own handler 4 (0x420480) inside 0x42BED0 and are part of the packet record
 * (H-A) and of H-C's resolved-state hash; the flush itself sets no blend state.
 *
 * Hook for H-A / H-C (optional, research builds): sa2v_xlu_in_flush is 1 while 0x493A90 runs (native or translated:
 * the wrapper sets it around both, two stores per frame), so the packet census can report the flush's sets apart from
 * the land table's (the X1 row predicts rebuilds when the sort order changes). */
#ifndef SA2V_XLU_FLUSH_H
#define SA2V_XLU_FLUSH_H
#include <stdint.h>

#define SA2V_XLU_NATIVE 1          /* xlu_flush bit: native 0x493A90 */

extern int sa2v_xlu_flush;              /* run.cfg xlu_flush= (main.c) / host env SA2V_XLU_FLUSH */
extern volatile int sa2v_xlu_in_flush;  /* 1 while 0x493A90 runs (either body) */
extern uint32_t sa2v_xlu_flush_calls[2]; /* 0 native flushes, 1 translated flushes (diagnostics) */

#endif
