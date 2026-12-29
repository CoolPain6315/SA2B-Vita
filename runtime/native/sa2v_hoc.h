/* sa2v_hoc.h: hunt-obj host census hooks (branch hunt-obj 2026-12-10, docs/HUNT_OBJPASS_20261210.md).
 * HOST ONLY: every macro is empty on the Vita (no code, no data). On the host the hooks cost one load + branch unless
 * tools/huntobj/hoc.c is linked AND env SA2V_HOC=1 (it then sets sa2v_hoc_ops). Weak definitions here, so host builds without
 * hoc.c link unchanged.
 *   HOC_TASK(target, task)   sa2v_ne.c run_sub: the task callback running now (restored on scope exit)
 *   HOC_Q(va, s, g)          a world query wrapper: calls + host ns per (query, current task callback)
 *   HOC_TICK(s, g)           sub_486190: one logic tick; pass time
 *   HOC_C4(s, g) / HOC_PAIR(hit) / HOC_RESP(ia, ib) / HOC_RT0 / HOC_RT1 / HOC_PAIRSKIP(g, a, b): the pair pass census */
#ifndef SA2V_HOC_H
#define SA2V_HOC_H
#if !defined(__arm__)
#include <stdint.h>
typedef struct { uint32_t va, key; uint64_t t0; } hoc_q_t;
typedef struct hoc_ops {
    void (*q_enter)(hoc_q_t *, uint32_t va, const void *s, const void *g);
    void (*q_leave)(hoc_q_t *);
    void (*tick_enter)(hoc_q_t *, const void *s, const void *g);
    void (*tick_leave)(hoc_q_t *);
    void (*c4_enter)(hoc_q_t *, const void *s, const void *g);
    void (*c4_leave)(hoc_q_t *);
    void (*pair)(uint32_t hit);
    void (*resp)(const void *g, uint32_t ia, uint32_t ib);
    void (*rt)(int end);
    void (*pairskip)(const void *g, uint32_t a, uint32_t b);
} hoc_ops;
#ifndef SA2V_HOC_IMPL
__attribute__((weak)) const hoc_ops *sa2v_hoc_ops = 0;
__attribute__((weak)) uint32_t sa2v_hoc_cur = 0, sa2v_hoc_curtask = 0;
#else
extern const hoc_ops *sa2v_hoc_ops; extern uint32_t sa2v_hoc_cur, sa2v_hoc_curtask;
#endif
static inline void hoc_task_restore_(uint32_t (*p)[2]) { sa2v_hoc_cur = (*p)[0]; sa2v_hoc_curtask = (*p)[1]; }
static inline void hoc_q_leave_(hoc_q_t *q) { if (__builtin_expect(q->va != 0, 0) && sa2v_hoc_ops) sa2v_hoc_ops->q_leave(q); }
static inline void hoc_t_leave_(hoc_q_t *q) { if (__builtin_expect(q->va != 0, 0) && sa2v_hoc_ops) sa2v_hoc_ops->tick_leave(q); }
static inline void hoc_c_leave_(hoc_q_t *q) { if (__builtin_expect(q->va != 0, 0) && sa2v_hoc_ops) sa2v_hoc_ops->c4_leave(q); }
#define HOC_TASK(target, task) uint32_t hoc_sv_[2] __attribute__((cleanup(hoc_task_restore_))) = { sa2v_hoc_cur, sa2v_hoc_curtask }; sa2v_hoc_cur = (target); sa2v_hoc_curtask = (task)
#define HOC_Q(va, s, g) hoc_q_t hoc_q_ __attribute__((cleanup(hoc_q_leave_))) = { 0, 0, 0 }; if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->q_enter(&hoc_q_, (va), (s), (g))
#define HOC_TICK(s, g) hoc_q_t hoc_t_ __attribute__((cleanup(hoc_t_leave_))) = { 0, 0, 0 }; if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->tick_enter(&hoc_t_, (s), (g))
#define HOC_C4(s, g) hoc_q_t hoc_c_ __attribute__((cleanup(hoc_c_leave_))) = { 0, 0, 0 }; if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->c4_enter(&hoc_c_, (s), (g))
#define HOC_PAIR(hit) do { if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->pair(hit); } while (0)
#define HOC_RESP(g, ia, ib) do { if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->resp((g), (ia), (ib)); } while (0)
#define HOC_RT(e) do { if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->rt(e); } while (0)
#define HOC_PAIRSKIP(g, a, b) do { if (__builtin_expect(sa2v_hoc_ops != 0, 0)) sa2v_hoc_ops->pairskip((g), (a), (b)); } while (0)
#else
#define HOC_TASK(target, task) ((void)0)
#define HOC_Q(va, s, g) ((void)0)
#define HOC_TICK(s, g) ((void)0)
#define HOC_C4(s, g) ((void)0)
#define HOC_PAIR(hit) ((void)0)
#define HOC_RESP(g, ia, ib) ((void)0)
#define HOC_RT(e) ((void)0)
#define HOC_PAIRSKIP(g, a, b) ((void)0)
#endif
#endif
