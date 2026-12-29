/* The fast COM paths as inline functions (sa2v_com.c and the translator glue include this; the glue inlines the unlocked
 * path into its thunk route, saving a call and its register save/restore on ~70 % of all COM calls). */
#ifndef SA2V_COM_FAST_H
#define SA2V_COM_FAST_H
#include "sa2v_com.h"
#include "sa2v_state.h"
#include <string.h>
#include "../d3d9/sa2v_fet.h"
extern uint32_t sa2v_com_trace_target;
extern __thread uint32_t sa2v_com_guest_return;
extern __thread uint32_t sa2v_com_guest_stack;
#define FAST_ENTRY(com, idx) (&(com)->fast[0][0] + (idx) / SA2V_COM_STRIDE)
static inline sa2v_com_obj *sa2v_com_fast_obj(const sa2v_rt *rt, sa2v_com *com, unsigned type, uint32_t self) {
    const uint32_t off = self - com->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;   /* self < obj_base wraps: oi >= nobjs */
    if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= com->nobjs) return NULL;
    sa2v_com_obj *o = &com->objs[oi];
    uint32_t tg; memcpy(&tg, rt->mem + self + 4u, 4);
    return o->live && o->type == type && tg == SA2V_COM_TAG ? o : NULL;
}
static inline uint32_t sa2v_com_call_unlocked_inl(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target) {
    (void)memory;                                  /* rt->mem is the one guest memory (the glue passes the same pointer) */
    sa2v_com *com = (sa2v_com *)rt->com;
    const uint32_t idx = target - SA2V_COM_BASE;
    if (!com || idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u))) return 0;
    const struct sa2v_com_fast *f = FAST_ENTRY(com, idx);
    if (!f->unlocked || !f->fn) return 0;         /* same cache line */
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS;
    if (rt->trapped | rt->trace | sa2v_com_unlocked_off || com->after[type]) return 0;
    const uint32_t esp = sa2v_state_get(state, SA2V_OFF_ESP);
    if (esp < rt->lo || esp >= rt->hi || f->span > rt->hi - esp) return 0;
    const uint8_t *sp = rt->mem + esp;
    uint32_t ret, self; memcpy(&ret, sp, 4);
    const int trace_return = target == sa2v_com_trace_target;
    const uint32_t saved_guest_return = trace_return ? sa2v_com_guest_return : 0;
    const uint32_t saved_guest_stack = trace_return ? sa2v_com_guest_stack : 0;
    if (f->argoff == 8u) memcpy(&self, sp + 4, 4); else self = sa2v_state_get(state, SA2V_OFF_ECX);
    sa2v_com_obj *o;
    uint32_t tg;                                   /* the tag is read only for the cached object (inside the window) */
    if (self && self == com->last_self[type] && (memcpy(&tg, rt->mem + self + 4u, 4), tg == SA2V_COM_TAG))
        o = com->last_obj[type];                   /* still live: sa2v_com_free resets the cache */
    else {
        o = sa2v_com_fast_obj(rt, com, type, self);
        if (!o) return 0;
        com->last_self[type] = self; com->last_obj[type] = o;
    }
    uint32_t r;
    if (trace_return) { sa2v_com_guest_return = ret; sa2v_com_guest_stack = esp; }
    if (__builtin_expect(((uintptr_t)sp & 3u) == 0, 1)) {
        FET_COM(idx / SA2V_COM_STRIDE, r = f->fn(rt, o, (const uint32_t *)(const void *)(sp + f->argoff)));   /* the dwords in place */
    } else {
        uint32_t args[SA2V_MAX_ARGS];
        for (unsigned i = 0; i < f->argc; i++) memcpy(&args[i], sp + f->argoff + 4u * i, 4);
        FET_COM(idx / SA2V_COM_STRIDE, r = f->fn(rt, o, args));
    }
    if (trace_return) { sa2v_com_guest_return = saved_guest_return; sa2v_com_guest_stack = saved_guest_stack; }
    if (rt->trapped) return 0;                     /* the glue stops the program with the trap message */
    sa2v_state_set(state, SA2V_OFF_EAX, r);
    sa2v_state_set(state, SA2V_OFF_ESP, sa2v_state_get(state, SA2V_OFF_ESP) + f->pop);
    return ret;
}

#endif
