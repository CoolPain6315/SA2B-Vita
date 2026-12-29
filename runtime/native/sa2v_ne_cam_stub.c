/* sa2v_ne_cam_stub.c: native-int1 memory budget (docs/NATIVE_INT1.md section 8). The native camera driver (sa2v_ne_cam.c, ne_cam=) measured no gain on the Vita
 * (DL -1.03 % sig, round 10; lean twin -0.4..-0.6 % n.s.) and costs ~0.8 MB of RAM (generated body + verify / journal buffers). The Vita build links this stub
 * instead (CMake SA2V_NO_NECAM, default ON): ne_cam stays a valid key that refuses every value but 0. The host harnesses still build the real file. */
#include "sa2v_ne.h"
int sa2v_ne_cam;
int sa2v_ne_cam_sub(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark) { (void)c; (void)esp; (void)task; (void)ret; (void)mark; return 0; }
int sa2v_ne_set_cam(int v) { return v == 0 ? 0 : -1; }
void sa2v_ne_cam_report(void (*sink)(const char *)) { (void)sink; }
