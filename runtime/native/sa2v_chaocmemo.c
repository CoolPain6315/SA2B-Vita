/* sa2v_chaocmemo.c: Chao colour-texture memo, guest 0x00534670 (chao-draw, 2026-11-05; run.cfg chao_cmemo=0/1/2, default 0 = off).
 *
 * What 0x534670 is (VERIFIED by disassembly of the unpacked Steam exe + the DTIME logs evidence/chaodtime-1105-2201): called at the start of
 * every Chao display (0x54FF80 -> call 0x54FFBE; also 0x5A4D18 / 0x5A4D56) with EAX = the Chao data block D, ECX = the task, one cdecl
 * stack argument (byte [twp+3], the texture-set number) and a plain `ret`. It computes three rows of 16 RGB565 colours (the Chao's skin /
 * eye colour gradients: x87 blends of D[0x80] (type), D[0xA8], D[0xAC], D[0xB0], D[0xC0] with seven colour tables at 0x1A13BD8..0x1A142B8,
 * FLDCW/FISTP truncation, three 0x420F10 packs per colour) into the 96-byte buffer at [[task+0x34]+0x670], then calls 0x41AB40 once per row
 * to copy the row into a dynamic texture (texture index = row + 3 * argument, 16 pixels, lock / per-pixel pointer calls / unlock) and leaves
 * [0x1DBED80] = buffer + 0x40, [0x1DBED84] = 1, [0x1DBED88] = 0x10 behind (read only by 0x41AB40). DTIME (neutral, per steady frame ~2.1x the
 * printed values, timers included): 0x534670 330 us/call and 0x41AB40 215 us/call, about 5 + 9 calls per frame = ~3.6 ms (profile build).
 * It does this every frame for every Chao although the colours only change when the Chao's colour state does.
 *
 * Memo: the function is a pure function of (D[0x80..0xC8), the argument, the buffer pointer, the 1760 bytes of colour tables, the texture
 * table pointer [0x1A55790] and its three texture objects, the texture creation counter [0x1AF195C] (0x41AB40 creates a texture when its slot is
 * empty), compile-time constants). The memo snapshots exactly those bytes before a real run and the outputs (the 96-byte buffer and the three
 * globals) after it. A later call whose snapshot is byte-identical (memcmp: exact, no hash) AND whose buffer still holds the recorded output is
 * answered without running anything: the three globals are rewritten, ESP += 4. Skipped: the colour maths and the three texture updates, which
 * would rewrite the same pixels (the texture content only ever changes through this function). 16 buffers are tracked.
 * chao_cmemo=2 (verify): the translated function always runs; on every call that the memo would have skipped, its buffer and globals are
 * compared with the recorded ones (CHAOCMEMO line: calls, would-skip, mismatches). Mode 1 = live. The translated body is linked as tsx_534670.
 * Not reproduced on a hit: the dead registers EAX / ECX / EDX and the dead stack words (all callers reload them), the D3D lock / unlock calls
 * and the per-pixel wrapper calls of the texture update (their only effect is the texture content, unchanged). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_ESP VITA_ESP
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#else
#  include "offsets_host.h"
#  define N_ESP HOST_ESP
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#endif
#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define NATLOG(...) do { char nl_[400]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
#else
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }

void *tsx_534670(void *, uint32_t, void *);
int sa2v_chao_cmemo;   /* run.cfg chao_cmemo= */

#define CM_D_OFF   0x80u
#define CM_D_LEN   0x48u        /* D[0x80..0xC8) */
#define CM_TAB     0x01A13BD8u  /* the colour tables */
#define CM_TAB_LEN 0x6E0u
#define CM_BUF_LEN 96u
#define CM_N       16u
#define CM_DW_LEN  0x200u       /* D[0..0x200) */
#define CM_TW_LEN  0xA00u       /* 0x1A13A00..0x1A14400 */
#define CM_TW_BASE 0x01A13A00u
typedef struct {
    int valid; uint32_t buf;                      /* buffer pointer (the key of the slot) */
    uint32_t scal[12];                            /* argument, buffer ptr, [0x1A55790], 3 texture objects, x87 control word, [0x1AF195C], the constants the maths loads ([0xB087CC], [0x905598], [0x8AF004]) */
    u8 dwide[CM_DW_LEN], twide[CM_TW_LEN];       /* verify only: wider copies of D and of the table area, to name a hidden input after a mismatch */
    u8 din[CM_D_LEN], tab[CM_TAB_LEN];            /* the inputs */
    u8 out[CM_BUF_LEN]; uint32_t g80, g84, g88; int wrote;   /* the outputs; wrote = 0: the early exit for colour types outside the table (0x534693) leaves the three globals untouched */
} cm_entry;
static cm_entry cm[CM_N];
static unsigned cm_next;
static uint32_t st_calls, st_hit, st_miss, st_unusable, st_vcalls, st_vwould, st_vbad;

typedef struct { uint32_t scal[12]; u8 din[CM_D_LEN]; } cm_in;
extern uint32_t sa2v_d3d9_frame_count(void) __attribute__((weak));
static u8 cm_tab_snap[CM_TAB_LEN];
static uint32_t cm_tab_fr = ~0u, cm_tab_gen = 0u;
static int cm_tab_init = 0;
static inline uint32_t cm_tab_check(const u8 *g) {
    const uint32_t fr = &sa2v_d3d9_frame_count ? sa2v_d3d9_frame_count() : ~0u;
    if (cm_tab_init && fr != ~0u && fr == cm_tab_fr) return cm_tab_gen;
    if (!cm_tab_init || memcmp(cm_tab_snap, g + CM_TAB, CM_TAB_LEN) != 0) {
        memcpy(cm_tab_snap, g + CM_TAB, CM_TAB_LEN);
        cm_tab_init = 1;
        cm_tab_gen++;
    }
    cm_tab_fr = fr;
    return cm_tab_gen;
}
/* gather the inputs; returns 0 when a pointer is outside the guest space (then the real function decides) */
static int cm_gather(const u8 *g, const u8 *s, uint32_t eax, uint32_t ecx, uint32_t esp, cm_in *in, uint32_t *buf) {
    const uint32_t twp = rd32(g + ecx + 0x34u);
    if (twp < 0x10000u || twp > 0x0BFF0000u || eax < 0x10000u || eax > 0x0BFF0000u) return 0;
    const uint32_t b = rd32(g + twp + 0x670u);
    if (b < 0x10000u || b > 0x0BFF0000u) return 0;
    const uint32_t arg = rd32(g + esp + 4u), tabp = rd32(g + 0x01A55790u);
    memset(in->scal, 0, sizeof in->scal);
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); in->scal[6] = cw; }   /* the x87 control word (precision / rounding): the maths depends on it (the translated code honours it) */
    in->scal[0] = arg; in->scal[1] = b; in->scal[2] = tabp; in->scal[7] = rd32(g + 0x01AF195Cu);
    in->scal[8] = rd32(g + 0x00B087CCu); in->scal[9] = rd32(g + 0x00905598u); in->scal[10] = rd32(g + 0x008AF004u);   /* loaded as constants; keyed anyway */
    in->scal[11] = cm_tab_check(g);
    if (tabp) {
        if (tabp < 0x10000u || tabp > 0x0BFF0000u - 0x400u || (arg & 0xFFu) > 0x50u) return 0;
        for (unsigned r = 0; r < 3; r++) in->scal[3 + r] = rd32(g + tabp + 4u * (r + 3u * (arg & 0xFFu)));
    }
    memcpy(in->din, g + eax + CM_D_OFF, CM_D_LEN);
    *buf = b; return 1;
}
static cm_entry *cm_find(uint32_t buf) { for (unsigned i = 0; i < CM_N; i++) if (cm[i].valid && cm[i].buf == buf) return &cm[i]; return NULL; }
static int cm_same_in(const cm_entry *e, const cm_in *in) { return !memcmp(e->scal, in->scal, sizeof in->scal) && !memcmp(e->din, in->din, CM_D_LEN); }

void *sub_534670(void *state, uint32_t pc, void *memory) {
    if (!sa2v_chao_cmemo) return tsx_534670(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp = rd32(s + N_ESP), eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX);
    st_calls++;
    static cm_in in;   /* static: the guest thread's stack is small */
    uint32_t buf = 0;
    if (!cm_gather(g, s, eax, ecx, esp, &in, &buf)) { st_unusable++; return tsx_534670(state, pc, memory); }
    cm_entry *e = cm_find(buf);
    const int same = e && cm_same_in(e, &in) && !memcmp(e->out, g + buf, CM_BUF_LEN);
    if (same && sa2v_chao_cmemo == 1) {
        if (e->wrote) { wr32(g + 0x01DBED80u, e->g80); wr32(g + 0x01DBED84u, e->g84); wr32(g + 0x01DBED88u, e->g88); }
        wr32(s + N_ESP, esp + 4u);   /* the plain `ret` */
        st_hit++;
        return memory;
    }
    const uint32_t pre80 = rd32(g + 0x01DBED80u), pre84 = rd32(g + 0x01DBED84u), pre88 = rd32(g + 0x01DBED88u);
    void *r = tsx_534670(state, pc, memory);
    const int wrote = rd32(g + 0x01DBED80u) == buf + 0x40u;
    if (same) {   /* verify: the memo would have skipped this call: the real result must be the recorded one */
        st_vwould++;
        const int bd = memcmp(e->out, g + buf, CM_BUF_LEN) != 0, gd = wrote != e->wrote || (wrote ? (rd32(g + 0x01DBED80u) != e->g80 || rd32(g + 0x01DBED84u) != e->g84 || rd32(g + 0x01DBED88u) != e->g88)
                                                                         : (rd32(g + 0x01DBED80u) != pre80 || rd32(g + 0x01DBED84u) != pre84 || rd32(g + 0x01DBED88u) != pre88));
        if (bd || gd) {
            st_vbad++;
            if (st_vbad <= 8) {   /* name the hidden input: what differs between the recorded run and this one outside the key */
                char dd[200] = "", tt[200] = ""; int o1 = 0, o2 = 0; unsigned nd = 0, nt = 0, nb = 0, first = 0xFFFFu;
                for (unsigned i = 0; i < CM_DW_LEN; i++) if (g[eax + i] != e->dwide[i]) { if (nd++ < 12) o1 += snprintf(dd + o1, sizeof dd - (size_t)o1, " %x:%02x>%02x", i, e->dwide[i], g[eax + i]); }
                for (unsigned i = 0; i < CM_TW_LEN; i++) if (g[CM_TW_BASE + i] != e->twide[i]) { if (nt++ < 8) o2 += snprintf(tt + o2, sizeof tt - (size_t)o2, " %x:%02x>%02x", CM_TW_BASE + i, e->twide[i], g[CM_TW_BASE + i]); }
                for (unsigned i = 0; i < CM_BUF_LEN; i++) if (e->out[i] != g[buf + i]) { if (first == 0xFFFFu) first = i; nb++; }
                uint16_t sw; memcpy(&sw, s + N_SW, 2);
                NATLOG("CHAOCMEMO globals recorded %08x %08x %08x real %08x %08x %08x", e->g80, e->g84, e->g88, rd32(g + 0x01DBED80u), rd32(g + 0x01DBED84u), rd32(g + 0x01DBED88u));
                NATLOG("CHAOCMEMO MISMATCH #%u buf %08x arg %u: buffer bytes differ %u (first %u) globals differ %d cw %04x sw %04x | D changed outside the key since the record (%u):%s | tables changed (%u):%s", st_vbad, buf, in.scal[0], nb, first, gd, (unsigned)in.scal[6], sw, nd, dd, nt, tt);
            }
        }
    }
    st_vcalls += sa2v_chao_cmemo == 2;
    st_miss++;
    if (!e) { e = &cm[cm_next++ % CM_N]; }
    if (sa2v_chao_cmemo == 2) { memcpy(e->dwide, g + eax, CM_DW_LEN); memcpy(e->twide, g + CM_TW_BASE, CM_TW_LEN); }
    memcpy(e->scal, in.scal, sizeof e->scal); memcpy(e->din, in.din, CM_D_LEN); memcpy(e->tab, cm_tab_snap, CM_TAB_LEN);
    memcpy(e->out, g + buf, CM_BUF_LEN); e->g80 = rd32(g + 0x01DBED80u); e->g84 = rd32(g + 0x01DBED84u); e->g88 = rd32(g + 0x01DBED88u); e->wrote = wrote;
    e->buf = buf; e->valid = 1;
    return r;
}

void sa2v_chaocmemo_dump(void (*sink)(const char *)) {
    if (!sa2v_chao_cmemo) return;
    char line[300];
    snprintf(line, sizeof line, "CHAOCMEMO mode %d: calls %u, skipped %u, real runs %u, unusable %u; verify: runs %u would-skip %u mismatches %u", sa2v_chao_cmemo,
             st_calls, st_hit, st_miss, st_unusable, st_vcalls, st_vwould, st_vbad);
    sink(line);
}
