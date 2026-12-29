/* Host-only stub for sa2v_pkt_42bed0 (the Phase 2a packet build, native/sa2v_packet.c). The host harnesses compile
 * sa2v_chunkdraw.c without SA2V_HAVE_CDX_41C150 (no renamed cdx_41c150 object), and sa2v_packet.c needs that define, so
 * the host links this stub instead. sub_42bed0 only calls it with chunkdraw bit CDW_PACKET set; the host never sets it. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
void sa2v_pkt_42bed0(uint8_t *s, uint8_t *g) {
    (void)s; (void)g;
    fprintf(stderr, "sa2v_pkt_42bed0: the packet build is not linked on the host (chunkdraw bit 65536 unsupported here)\n");
    abort();
}
/* ce60-mbake: the whole-call record needs the real packet build; without it the record is a no-op (the model bake then never classifies) */
__attribute__((weak)) const void *sa2v_pkt_whole_42bed0(uint8_t *s, uint8_t *g) { (void)s; (void)g; return NULL; }
uint32_t sa2v_pkt_guest_va __attribute__((weak));
