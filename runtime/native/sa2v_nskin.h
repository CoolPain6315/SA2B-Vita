/* sa2v_nskin.h: ne_skin, a NEON kernel for the playable characters' weighted (skinned) vertex loops (branch native-char2, 2026-11-23,
 * docs/NATIVE_CHAR.md section 5). run.cfg ne_skin=0/1/2 (host env SA2V_NE_SKIN), default 0 = the natives' own scalar loops, unchanged.
 *
 * What it replaces: the per-entry arithmetic of the three copies of the weighted loop
 *   0x42ED60 (main pass, position + normal; inline: sa2v_native_ninja2.c sub_42ed60; on the vertex worker: sa2v_vtxjob.c k_xf2c)
 *   0x42EF90 (shadow pass, position only; sa2v_shadownat.c sub_42ef90)
 * in the transform mode at PC24 with mode 0 (store) / 1 (add) / 2 (add + -1 at +18h). Four entries per step in NEON registers instead of one
 * entry with six double-precision weight products (mul24: double multiply, range test, float conversion) per step.
 *
 * Exactness (VERIFIED by construction + verify mode; see the doc):
 *   E1 same expressions in the same association as the natives (calc_f / norm_f: (a*b + c*d) + e*f, then the translation added; the
 *      weight w = (float)(word >> 16) * (1/255.f); each temporary times w; slot + temporary). Float addition and multiplication are
 *      commutative bit for bit (NaN excluded by E3), so only the association matters.
 *   E2 the only difference between NEON and the VFP code is NEON's flush-to-zero (denormal inputs and results) and default NaN. A float
 *      product mul24(t, w) equals the plain float product whenever it does not underflow inexactly. Every flush raises a sticky flag
 *      (IDC for a flushed input, UFC for a flushed / underflowing result), an overflow raises OFC, an invalid operation IOC: the
 *      FPSCR cumulative flags are cleared at the start of the op and read after every group of four entries; a group with any of
 *      IDC / UFC / OFC / IOC is not written and runs the natives' scalar code (verbatim copy below) instead.
 *   E3 a quiet NaN raises no flag: every group's results are tested for NaN (vceq); a NaN group runs the scalar code.
 *   E4 the four entries of a group must have strictly increasing slot indices (else scalar); groups are written in order, so slots
 *      shared between groups see the sequential order. The source entries and the matrix must not overlap the slot array (op refused).
 *   E5 RMode must be round-to-nearest (NEON ignores FPSCR.RMode): checked per op; the FPSCR flags the op leaves are the ones the
 *      scalar code would leave (saved flags | flags of the clean groups (IXC) | flags of the scalar groups).
 *   A boot self-test (sa2v_nskin_selftest) checks E2 / E3 on the device: a denormal-producing group and a NaN group must fall back and
 *   a normal group must be served bit-exact; on failure ne_skin is forced to 0.
 * ne_skin=2 (verify, hardware-capable): the scalar reference runs, then the NEON path on the restored slots; slots and last-entry outputs
 * are compared (NSKIN line: verify ok / bad); the reference result is kept.
 * nskin_prof=1: every op through this file is timed (with ne_skin=0 the file's scalar reference copy runs), NSKIN prof lines per pass. */
#ifndef SA2V_NSKIN_H
#define SA2V_NSKIN_H
#include <stdint.h>
extern int sa2v_nskin;          /* run.cfg ne_skin= : 0 off, 1 NEON, 2 verify */
extern int sa2v_nskin_prof;     /* run.cfg nskin_prof= : 1 = per-pass kernel timers (all arms) */
extern volatile int sa2v_nskin_any;   /* ne_skin || nskin_prof || census: the call sites test only this */
#define NSKIN_PASS_MAIN 0       /* 0x42ED60 inline on the main thread */
#define NSKIN_PASS_JOB  1       /* 0x42ED60 on the vertex worker (k_xf2c) */
#define NSKIN_PASS_SHD  2       /* 0x42EF90 (shadow pass) */
#define NSKIN_MIN 4
/* 0x42ED60 transform op, PC24, mode <= 2: n entries (stride 1Ch) from guest address src -> ob + index * 20h (ob a host pointer to the
 * destination base). out (NULL = not needed): t[0..5] (normal, position, scaled), w, word of the last entry. 1 = done (every slot
 * written exactly as the native loop writes it), 0 = refused (nothing written: run the native loop). */
int sa2v_nskin_2c(const uint8_t *g, uint8_t *ob, uint32_t src, int32_t n, uint32_t mode, const uint8_t *m,
                  float *tout, float *wout, uint32_t *wordout, int pass);
/* 0x42EF90 transform op (positions only): the same contract, t[0..2] position */
int sa2v_nskin_ef90(const uint8_t *g, uint8_t *ob, uint32_t src, int32_t n, uint32_t mode, const uint8_t *m,
                    float *tout, float *wout, uint32_t *wordout, int flags);
/* pass / flags: low 2 bits the pass; | 4 = copy mode (no transform), | 8 = PC53: refused and counted (census) */
int  sa2v_nskin_selftest(char *buf, int cap);     /* boot: 1 = pass; on failure ne_skin is forced to 0 */
void sa2v_nskin_dump(void (*sink)(const char *)); /* NSKIN lines (counts, verify, prof) */
void sa2v_nskin_set(int v);                       /* ne_skin (also recomputes sa2v_nskin_any) */
void sa2v_nskin_set_prof(int v);
#endif
