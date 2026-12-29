/* see sa2v_padring.h (host-tested by runtime/tests/test_padring.c, TSan clean) */
#include "sa2v_padring.h"
#include <string.h>
_Static_assert(sizeof(sa2v_ctrl_s) == 16, "sa2v_ctrl_s is copied as four relaxed words (no data race for a lapped slot)");
static void put(sa2v_ctrl_s *d, const sa2v_ctrl_s *s) { uint32_t w[4]; memcpy(w, s, 16); for (int i = 0; i < 4; i++) __atomic_store_n((uint32_t *)(void *)d + i, w[i], __ATOMIC_RELAXED); }
static void get(sa2v_ctrl_s *d, const sa2v_ctrl_s *s) { uint32_t w[4]; for (int i = 0; i < 4; i++) w[i] = __atomic_load_n((const uint32_t *)(const void *)s + i, __ATOMIC_RELAXED); memcpy(d, w, 16); }
void sa2v_padring_init(sa2v_padring *r) { memset(r, 0, sizeof *r); }
void sa2v_padring_push(sa2v_padring *r, const sa2v_ctrl_s *s) {
    const uint32_t q = __atomic_load_n(&r->seq, __ATOMIC_RELAXED);
    /* a consumer may be copying this slot (it held q - N): it detects that through seq after the copy */
    __atomic_store_n(&r->seq, q | 0u, __ATOMIC_RELAXED);
    const sa2v_ctrl_s *src = s; sa2v_ctrl_s *dst = &r->s[q % SA2V_PADRING_N];
    __atomic_thread_fence(__ATOMIC_RELEASE);
    put(dst, src);
    __atomic_store_n(&r->seq, q + 1u, __ATOMIC_RELEASE);
}
unsigned sa2v_padring_read(const sa2v_padring *r, uint32_t *cursor, sa2v_ctrl_s *out, unsigned max, uint32_t *skipped) {
    uint32_t seq = __atomic_load_n(&r->seq, __ATOMIC_ACQUIRE), from = *cursor;
    if (seq - from > SA2V_PADRING_N) { if (skipped) *skipped += seq - from - SA2V_PADRING_N; from = seq - SA2V_PADRING_N; }
    if (seq - from > max) { if (skipped) *skipped += seq - from - max; from = seq - max; }
    unsigned n = 0;
    for (uint32_t i = from; i != seq; i++) get(&out[n++], &r->s[i % SA2V_PADRING_N]);
    const uint32_t seq2 = __atomic_load_n(&r->seq, __ATOMIC_ACQUIRE);
    if (seq2 - from > SA2V_PADRING_N) {          /* the producer lapped us while copying: drop the entries it overwrote (the oldest ones) */
        const uint32_t lost = seq2 - from - SA2V_PADRING_N; if (lost >= n) { if (skipped) *skipped += n; n = 0; *cursor = seq; return 0; }
        memmove(out, out + lost, (n - lost) * sizeof out[0]); n -= lost; if (skipped) *skipped += lost;
    }
    *cursor = seq;
    return n;
}
