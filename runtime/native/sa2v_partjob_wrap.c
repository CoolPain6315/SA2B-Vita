/* sa2v_partjob_wrap.c: the part_job join points in the particle module (sa2v_partjob.inc J_MOD). Every function of the exe that
 * references the particle list head 1A5A3B4h, the pool base 1A5A3BCh or the free list 1A5A3C0h (0x4920A0, 0x4925B0, 0x4925F0, the
 * spawner 0x492660 and its pool pop 0x492050; 0x492190 / 0x492390 are the task natives themselves) and the MemMan deferred-free
 * pair 0x425B50 (Deallocate: pushes on 1A557D4h) / 0x425B80 (the drain): a posted job is joined (and its Deallocate calls made)
 * before the original runs. Vita: -Wl,--wrap=sub_X (poc/sa2v-vita/CMakeLists.txt); host harness: tools/partjob/build_host.sh
 * compiles this file with __wrap_sub_X -> sub_X and __real_sub_X -> pjx_X (the lifted objects renamed). Off = one load and a
 * not-taken branch per call. */
#include <stdint.h>
extern volatile uint32_t sa2v_pj_ticket;
void sa2v_pj_join(void *state, void *memory, int why);
#define PJW(va) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (__builtin_expect(sa2v_pj_ticket != 0, 0)) sa2v_pj_join(s, g, 3 /* PJ_J_MOD */); \
        return __real_sub_##va(s, pc, g); \
    }
PJW(4920a0)
PJW(4925b0)
PJW(4925f0)
PJW(492660)
PJW(492050)
PJW(425b50)
PJW(425b80)
