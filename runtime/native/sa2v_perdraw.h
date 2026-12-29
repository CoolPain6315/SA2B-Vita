/* sa2v_perdraw.h: run.cfg perdraw= (sa2v_perdraw.c). The natives' register-indirect calls go through SA2V_PD_CALL instead of
 * __remill_function_call: with perdraw=1 a call of one of the render device wrapper's methods runs that method's function
 * directly (the one the dispatcher's lookup returns for that address), without the dispatcher hop. */
#ifndef SA2V_PERDRAW_H
#define SA2V_PERDRAW_H
#include <stdint.h>
extern int sa2v_perdraw;
void *sa2v_pd_call(void *state, uint32_t pc, void *memory);
void *__remill_function_call(void *, uint32_t, void *);
#define SA2V_PD_CALL(s, pc, g) (__builtin_expect(sa2v_perdraw != 0, 1) ? sa2v_pd_call((s), (pc), (g)) : __remill_function_call((s), (pc), (g)))
#endif
