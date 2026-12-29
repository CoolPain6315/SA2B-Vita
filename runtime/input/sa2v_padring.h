/* sa2v_padring: single-producer single-consumer ring of raw Vita pad samples (pad_thread=1, branch gap-split 2026-11-07).
 * Why: gap3 (evidence/chaogap3-1107-2228) measured sceCtrlPeekBufferPositive(0, d, 16) at 115-140 us per call, once per pad poll (1.6 City, 3.2 garden per frame): 0.2-0.43 ms/frame
 * of the main thread. A background thread peeks every few ms and pushes the samples it has not pushed yet (deduplicated by timestamp); the 0x77E780 wrapper reads the ring instead of
 * the syscall. Overwrite ring (the producer never waits): the consumer keeps a cursor, reads the newest `max` samples after it, and detects a slot the producer overwrote while copying. */
#ifndef SA2V_PADRING_H
#define SA2V_PADRING_H
#include <stdint.h>
#define SA2V_PADRING_N 64u
typedef struct { uint64_t ts; uint32_t buttons; uint8_t lx, ly, rx, ry; } sa2v_ctrl_s;
typedef struct { sa2v_ctrl_s s[SA2V_PADRING_N]; volatile uint32_t seq; uint32_t overwritten; } sa2v_padring;
void sa2v_padring_init(sa2v_padring *r);
void sa2v_padring_push(sa2v_padring *r, const sa2v_ctrl_s *s);                       /* producer */
/* consumer: samples pushed after *cursor, oldest first, at most `max` (the newest ones when more are pending; the skipped older ones are counted in *skipped). *cursor advances. */
unsigned sa2v_padring_read(const sa2v_padring *r, uint32_t *cursor, sa2v_ctrl_s *out, unsigned max, uint32_t *skipped);
#endif
