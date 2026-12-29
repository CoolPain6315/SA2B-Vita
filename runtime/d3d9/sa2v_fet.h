/* sa2v_fet.h (ce60-offload, 2026-12-05): HOST-ONLY per-call core-0 cycle census of the draw-submission side (D3D9 COM methods,
 * the native front-end seams, the GXM-thread producer pieces). Compiled in only with -DSA2V_FE_TSC (x86 hosts); otherwise every
 * macro is empty. Counts only on the thread that ran the first Present (the game's main thread) and only from frame
 * SA2V_FET_FROM (env, default 300). Report: sa2v_fet_report() at exit to SA2V_FET_OUT (env) or stderr.
 *   FET_COM(fast_index, stmt)  time a COM method body (outermost only; marks the depth so nested seams are not counted twice)
 *   FET_SCOPE(k)               time a front-end seam called from native code (outermost only)
 *   FET_SUB(k)                 time a piece (any depth), e.g. the producer wrapper inside a draw: a breakdown, not additive */
#ifndef SA2V_FET_H
#define SA2V_FET_H
#include <stdint.h>
enum { FET_SET_RS = 0, FET_SET_SS, FET_SET_TEX, FET_SET_STREAM, FET_SET_DECL, FET_SET_SHADER, FET_SET_CONSTS, FET_SET_CONSTS_HOST, FET_DRAW,
       FET_DRAW_UP, FET_DRAW_IUP, FET_TEX_ID, FET_VB_ID, FET_DECL_ID, FET_OTHER_SEAM,
       FET_SUB_W_DRAW = 32, FET_SUB_W_DRAW_UP, FET_SUB_W_CLEAR, FET_SUB_W_OTHER, FET_SUB_CLEAR_DIRTY, FET_SUB_SET_CONSTS_SRC, FET_SUB_DELTA_ENC,
       FET_SUB_COM_DISPATCH, FET_SUB_HUD_ADJ, FET_N = 64 };
#if defined(SA2V_FE_TSC) && (defined(__x86_64__) || defined(__i386__))
#include <x86intrin.h>
extern uint64_t sa2v_fet_cyc[FET_N], sa2v_fet_n[FET_N], sa2v_fet_com_cyc[4096], sa2v_fet_com_n[4096];
extern int sa2v_fet_on, sa2v_fet_subs;                    /* 1 = counting (main thread, frame >= from) */
extern __thread int sa2v_fet_main, sa2v_fet_depth;
extern uint64_t sa2v_fet_dpat[16384], sa2v_fet_dpat_bytes[16384], sa2v_fet_dent[16];   /* put_state census: records per dirty pattern, delta bytes, entries per category bit */
void sa2v_fet_frame(void);                 /* call once per Present on the presenting thread */
void sa2v_fet_report(void);
typedef struct { uint64_t t0; int k; } sa2v_fet_t;
static inline sa2v_fet_t sa2v_fet_begin(int k) { sa2v_fet_t s = { 0, -1 }; if (sa2v_fet_on && sa2v_fet_main && sa2v_fet_depth++ == 0) { s.k = k; s.t0 = __rdtsc(); } else if (sa2v_fet_on && sa2v_fet_main) s.k = -2; return s; }
static inline void sa2v_fet_end(sa2v_fet_t *s) { if (s->k >= 0) { sa2v_fet_cyc[s->k] += __rdtsc() - s->t0; sa2v_fet_n[s->k]++; } if (s->k != -1) sa2v_fet_depth--; }
static inline sa2v_fet_t sa2v_fet_sub_begin(int k) { sa2v_fet_t s = { 0, -1 }; if (sa2v_fet_on && sa2v_fet_main && (sa2v_fet_subs || k == FET_SUB_COM_DISPATCH)) { s.k = k; s.t0 = __rdtsc(); } return s; }
static inline void sa2v_fet_sub_end(sa2v_fet_t *s) { if (s->k >= 0) { sa2v_fet_cyc[s->k] += __rdtsc() - s->t0; sa2v_fet_n[s->k]++; } }
#define FET_SCOPE(k) sa2v_fet_t fet_s_ __attribute__((cleanup(sa2v_fet_end))) = sa2v_fet_begin(k)
#define FET_SUB(k) sa2v_fet_t fet_u_ __attribute__((cleanup(sa2v_fet_sub_end))) = sa2v_fet_sub_begin(k)
#define FET_COM(fi, stmt) do { if (sa2v_fet_on && sa2v_fet_main) { const int fet_out_ = sa2v_fet_depth++ == 0; const uint64_t fet_t0_ = __rdtsc(); stmt; \
        if (fet_out_) { sa2v_fet_com_cyc[(fi) & 4095u] += __rdtsc() - fet_t0_; sa2v_fet_com_n[(fi) & 4095u]++; } sa2v_fet_depth--; } else { stmt; } } while (0)
#define FET_FRAME() sa2v_fet_frame()
#else
#define FET_SCOPE(k) ((void)0)
#define FET_SUB(k) ((void)0)
#define FET_COM(fi, stmt) do { stmt; } while (0)
#define FET_FRAME() ((void)0)
#endif
#endif
