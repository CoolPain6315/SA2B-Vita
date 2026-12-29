/* sa2v_chunkdraw.h: switch of the native GC-model draw (runtime/native/sa2v_chunkdraw.c, tools/chunkdraw/README.md).
 * The app sets sa2v_chunkdraw_mode from run.cfg chunkdraw=N before the game starts: 0 (default) = the x86c body of
 * guest 0x42BED0 (renamed cdx_42bed0); a bitmask: 1 the native GC-model draw, 2 + native vertex-declaration
 * rebuild, 4 + display-list lookup memo (only with the renamed cdx_41c150, SA2V_HAVE_CDX_41C150), 8 reserved (chunk
 * path), 16 direct COM calls through the runtime's method table, 32 prefetch, 64 TEST ONLY (skip object trees),
 * 128 direct front-end calls (per-slot cache, no guest frame) + native blend 0x420480 / matrix 0x424480 leaves,
 * 256 one draw per two-element node, 512 unchanged constants not sent, 1024 256 for translucent sets too, 2048 the
 * per-node side table (the hit path reads a node's element words from a table filled at its first replay in a cache
 * epoch; needs 1 and the 0x41C150 hook; README 17), 4096 direct front-end entries for the native's hot COM calls (needs
 * 128; README 18), 8192 CDW_KEYTAB, 16384 CDW_TEXPF, 32768 CDW_DLNAT (README 15), 65536 CDW_PACKET (Phase 2 stage 2a
 * compiled mesh-set packets, native/sa2v_packet.h; needs 1 | 4 | 2048 | 8192 and the 0x41C150 hook), 131072 CDW_CHUNKPKT (Phase 2
 * stage 2c compact chunk-strip draw, native/sa2v_chunkpkt.h; read by the 0x42E1E0 hook sa2v_chunkpkt_hook.c, needs nothing
 * else), 262144 CDW_WALK (Phase 2 stage 2f part 1: native display-list walk 0x470010, native/sa2v_walknat.c; needs the
 * translated body linked as tsx_470010), 524288 CDW_CULL (stage 2f part 2: exact frustum cull of the native GC-model draw's
 * DrawPrimitive calls, native/sa2v_cull.h; COM path and packet replay alike). Play setting 391; A/B candidates 2439 (391 + 2048), 6535 (2439 + 4096). sa2v_chunkdraw_counts: per-run counters (see sa2v_chunkdraw.c).
 * run.cfg chunkdraw_prof=N (0 off): time 1 in N mesh sets by phase (lookup, own bookkeeping, each COM call class, guest
 * callees, merge build); sa2v_chunkdraw_prof_dump prints the CHUNKDRAW PROF lines (main.c at exit), _reset restarts the
 * counts (main.c at the prof_from reset). Diagnostic builds only: CMake -DSA2V_CHUNKDRAW_PROF=ON (default OFF: the
 * timing code is compiled out and the dump prints a hint). tools/chunkdraw/README.md 12-18. */
#ifndef SA2V_CHUNKDRAW_H
#define SA2V_CHUNKDRAW_H
#include <stdint.h>
extern int sa2v_chunkdraw_mode;
extern uint32_t sa2v_chunkdraw_counts[10];
extern int sa2v_chunkdraw_prof;
void sa2v_chunkdraw_prof_reset(void);
void sa2v_chunkdraw_prof_dump(void (*sink)(const char *));
#endif
