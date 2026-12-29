/* sa2v_plm_arena.h: arena used by the pl_mpeg implementation unit (sa2v_plm_impl.c). */
#ifndef SA2V_PLM_ARENA_H
#define SA2V_PLM_ARENA_H
#include <stddef.h>
void *sa2v_plm_alloc(size_t n);        /* NULL when the arena is closed or full */
int sa2v_plm_arena_open(size_t bytes); /* 0 = ok (also when already open) */
unsigned sa2v_plm_arena_type(void);    /* memblock type of the open arena */
int sa2v_plm_arena_err(int i);          /* last sceKernelAllocMemBlock error of pool i (0 USER_RW, 1 PHYCONT, 2 CDRAM) */
void sa2v_plm_arena_reset(void);
size_t sa2v_plm_arena_used(void);
size_t sa2v_plm_arena_size(void);
void sa2v_plm_arena_close(void);
#endif
