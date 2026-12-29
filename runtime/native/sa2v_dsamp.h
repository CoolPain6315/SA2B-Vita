#ifndef SA2V_DSAMP_H
#define SA2V_DSAMP_H
#include <stdint.h>
typedef struct {
    double wall_us, frames; uint32_t all_samples;   /* window wall time, drawn frames, all sampler ticks in the window */
    const char *(*phase_name)(unsigned ph);
    int (*root_info)(unsigned i, uint32_t *target, const char **slot, uint32_t *main_sub);
    int (*fn_index)(uint32_t va);
    uint32_t (*phase_count)(unsigned ph, unsigned fn);
    uint32_t (*root_count)(unsigned root, unsigned fn);
} sa2v_dsamp_env;
void sa2v_dsamp_record(uint32_t fn, unsigned ph, uint32_t root, unsigned tag);
uint32_t sa2v_dsamp_total(void);
void sa2v_dsamp_report(const sa2v_dsamp_env *e, void (*sink)(const char *), const char *tag);
#endif
