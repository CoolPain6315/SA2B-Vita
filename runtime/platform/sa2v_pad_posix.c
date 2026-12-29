/* Host pad source: none (tests use sa2v_pad_script_read). */
#include "sa2v_input.h"
int sa2v_pad_platform_read(void *ctx, unsigned index, sa2v_pad *out) { (void)ctx; (void)index; out->connected = 0; return 0; }
void sa2v_pad_platform_init(void) {}
