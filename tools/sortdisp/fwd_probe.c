/* sortdisp helper: host-only probe for tools/sortdisp/build_probe.sh (the collision harness renames these translated
 * functions to tsx_*; here they are plain forwarders, nothing measured). Never in the Vita build. */
#include <stdint.h>
typedef void *gfn(void *, uint32_t, void *);
#define FWD(v) gfn tsx_##v; void *sub_##v(void *s, uint32_t pc, void *m) { return tsx_##v(s, pc, m); }
FWD(47ec50) FWD(485620) FWD(48be80) FWD(48b9f0) FWD(497560) FWD(483170) FWD(47f020)
