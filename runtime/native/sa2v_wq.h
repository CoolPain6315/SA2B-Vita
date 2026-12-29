/* sa2v_wq.h: world-query service (branch world-query, 2026-11-21; docs/WORLD_QUERY.md).
 *
 * Run.cfg key `wq=<mask>` (host env SA2V_WQ), live-switchable with ab_live=wq=a/b:
 *   bit 1  lean ClipObject 0x488C80 (+ its sphere test 0x488340 inlined): plain float C on the guest structures instead of the
 *          x87-in-C translation; the guest result (EAX, [task+10h] = DeleteObject) is the same, only the dead stack frame is not written.
 *   bit 2  lean CheckDistance 0x77FBD0 (njDistanceP2P).
 *   bit 16 verify (with bit 1 / 2): both paths run on every call, results compared (ClipObject: EAX, [task+10h], and the guest stack
 *          bytes the original would have left are NOT compared; everything gameplay reads is); mismatches counted and logged.
 * Census (host only, -DSA2V_WQ_CENSUS): per-function call / repeat statistics, printed as WQ lines.
 */
#ifndef SA2V_WQ_H
#define SA2V_WQ_H
#include <stdint.h>

extern int sa2v_wq;   /* run.cfg wq= / host env SA2V_WQ; default 0 = the unchanged translated functions */
#define WQ_CLIP  1
#define WQ_DIST  2
#define WQ_VERIFY 16

#ifdef SA2V_WQ_CENSUS
enum { WQC_CLIP, WQC_SPHERE, WQC_DIST, WQC_LAND_CE40, WQC_SENSOR_C290, WQC_BAF0, WQC_CD60, WQC_D160, WQC_C5E0, WQC_SETSWEEP, WQC_N };
void wq_c_enter(int id, const uint8_t *s, const uint8_t *g);
void wq_c_leave(int id, const uint8_t *s, const uint8_t *g);
/* define sub_<va> as a census wrapper of the function renamed wq_real_<va> (the definition above is wrapped by #define sub_<va> wq_real_<va>) */
#define WQ_WRAPPER(va, id) \
    void *wq_real_##va(void *, uint32_t, void *); \
    void *sub_##va(void *s_, uint32_t pc_, void *g_) { wq_c_enter(id, (const uint8_t *)s_, (const uint8_t *)g_); void *r_ = wq_real_##va(s_, pc_, g_); wq_c_leave(id, (const uint8_t *)s_, (const uint8_t *)g_); return r_; }
#endif
#endif
