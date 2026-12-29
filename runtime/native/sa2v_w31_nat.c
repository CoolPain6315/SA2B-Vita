/* sa2v_w31_nat.c: Wave 31 Part 3 compact native C camera land-query & steady-state loop glue
 * (0x4EFDE0, 0x4EFF00, 0x4EC9A0, 0x4EC520, 0x4ECDF0, 0x4ECA50, 0x4EB650, 0x4EC840, 0x4EC770, 0x4ECC30, 0x4EC920). */
#include <stdint.h>
#include <string.h>
#include <math.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define W_EAX VITA_EAX
#  define W_ECX VITA_ECX
#  define W_EDX VITA_EDX
#  define W_EBX VITA_EBX
#  define W_EBP VITA_EBP
#  define W_ESI VITA_ESI
#  define W_EDI VITA_EDI
#  define W_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define W_EAX HOST_EAX
#  define W_ECX HOST_ECX
#  define W_EDX HOST_EDX
#  define W_EBX HOST_EBX
#  define W_EBP HOST_EBP
#  define W_ESI HOST_ESI
#  define W_EDI HOST_EDI
#  define W_ESP HOST_ESP
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef float    __attribute__((may_alias, aligned(4))) f32a;
typedef void *gfn(void *, uint32_t, void *);

static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void     wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline uint16_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline float    ldf(const u8 *p) { return *(const f32a *)p; }
static inline void     stf(u8 *p, float v) { *(f32a *)p = v; }

extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

extern gfn sub_48baf0, sub_48ce40, sub_4ef620, sub_4ef760, sub_4ef890, sub_4f0bc0;
extern gfn sub_4f02f0, sub_4ebd30, sub_4f04b0, sub_7a89d8, sub_4edc60, sub_4ebbe0, sub_4ebcd0;
extern gfn sub_4f3db0, sub_4f3d30, sub_4ebc50, sub_4ef300, sub_4f5aa0, sub_4f5950, sub_468e70;
extern void *__remill_function_call(void *, uint32_t, void *);

extern struct {
    uint32_t head, sc_gen, n_obj;
    uint32_t id[64];
    uint32_t obj[64];
} sa2v_baf0_snap __attribute__((weak));
extern uint32_t sa2v_sc_gen __attribute__((weak));
extern uint32_t sa2v_ce40_hint_id __attribute__((weak)), sa2v_ce40_hint_obj __attribute__((weak));

static inline void w31_call0(u8 *s, u8 *g, gfn *fn, uint32_t va, uint32_t ret, uint32_t self) {
    const uint32_t sp = rd32(s + W_ESP) - 4u;
    wr32(g + sp, ret);
    wr32(s + W_ESP, sp);
    fn(s, va, g);
    MARK(self);
}

/* ---- 0x4EFD50 inline (up to 3x sub_4ef890) ---- */
static uint32_t w31_4efd50(u8 *s, u8 *g, uint32_t esi, uint32_t esp_base, uint32_t self) {
    const uint32_t sp = esp_base - 0x28u;
    wr32(g + sp + 0x14u, rd32(g + esi + 0x00u));
    wr32(g + sp + 0x18u, rd32(g + esi + 0x04u));
    wr32(g + sp + 0x1Cu, rd32(g + esi + 0x08u));
    wr32(g + sp + 0x08u, rd32(g + esi + 0x0Cu));
    wr32(g + sp + 0x0Cu, rd32(g + esi + 0x10u));
    wr32(g + sp + 0x10u, rd32(g + esi + 0x14u));
    uint32_t hits = 0u;
    for (uint32_t it = 0u; it < 3u; it++) {
        const uint32_t csp = sp - 16u;
        wr32(g + csp + 0x0Cu, esi);
        wr32(g + csp + 0x08u, sp + 0x08u);
        wr32(g + csp + 0x04u, sp + 0x14u);
        wr32(g + csp + 0x00u, 0x004EFD94u);
        wr32(s + W_EAX, it);
        wr32(s + W_ESP, csp);
        sub_4ef890(s, 0x004EF890u, g);
        MARK(self);
        if (rd32(s + W_EAX) == 0u) {
            wr32(g + esi + 0x20u, rd32(g + sp + 0x08u));
            wr32(g + esi + 0x24u, rd32(g + sp + 0x0Cu));
            wr32(g + esi + 0x28u, rd32(g + sp + 0x10u));
            return hits;
        }
        wr32(g + sp + 0x08u, rd32(g + esi + 0x20u));
        wr32(g + sp + 0x0Cu, rd32(g + esi + 0x24u));
        wr32(g + sp + 0x10u, rd32(g + esi + 0x28u));
        hits++;
    }
    return hits;
}

/* ---- Shared body for 0x4EFDE0 (hit_cb=0x4EF620) and 0x4EFF00 (hit_cb=0x4EF760) ---- */
static __attribute__((hot)) uint32_t w31_cam_landquery(u8 *s, u8 *g, uint32_t esi, uint32_t esp0, int is_4eff00, uint32_t self) {
    wr32(g + 0x1DCFD24u, 0u);
    const float sx = ldf(g + esi + 0x00u), sy = ldf(g + esi + 0x04u), sz = ldf(g + esi + 0x08u);
    const float ex = ldf(g + esi + 0x0Cu), ey = ldf(g + esi + 0x10u), ez = ldf(g + esi + 0x14u);
    const float dx = ex - sx, dy = ey - sy, dz = ez - sz;
    stf(g + esi + 0x108u, dx); stf(g + esi + 0x10Cu, dy); stf(g + esi + 0x110u, dz);
    wr32(g + esi + 0x138u, 0xFFFFFFFFu);
    stf(g + esi + 0x20u, ex); stf(g + esi + 0x24u, ey); stf(g + esi + 0x28u, ez);

    const float d2 = (dy * dy + dx * dx) + dz * dz;
    if (!(d2 <= ldf(g + 0x906D8Cu))) return 0u; /* > 90000.0f: early-out */

    stf(g + 0x1DCFD5Cu, 0.0f); stf(g + 0x1DCFD60u, 1.0f); stf(g + 0x1DCFD64u, 0.0f);
    const float rad = ldf(g + 0x8AE6C0u); /* 10.0f */
    stf(g + 0x1DCFD40u, rad);
    stf(g + 0x1DCFD44u, sx); stf(g + 0x1DCFD48u, sy); stf(g + 0x1DCFD4Cu, sz);
    stf(g + 0x1DCFD50u, dx); stf(g + 0x1DCFD54u, dy); stf(g + 0x1DCFD58u, dz);

    const uint32_t sp_baf = esp0 - 16u;
    wr32(g + sp_baf + 4u, 0x01DCFD40u);
    wr32(g + sp_baf + 0u, 0x004EE9A2u);
    wr32(s + W_ESP, sp_baf);
    sub_48baf0(s, 0x0048BAF0u, g);
    MARK(self);

    const int32_t cnt = (int32_t)(int16_t)rd16z(g + 0x1DE9484u);
    if (cnt > 0) {
        const uint32_t mask = rd32(g + esi + 0x18u);
        const uint32_t arr  = rd32(g + 0x1A5A2DCu);
        const uint32_t hnow = rd32(g + 0x1A5A400u);
        const uint32_t gnow = (&sa2v_sc_gen != NULL) ? sa2v_sc_gen : 0u;
        const int use_snap = (&sa2v_baf0_snap != NULL && sa2v_baf0_snap.head == hnow && sa2v_baf0_snap.sc_gen == gnow);

        if (use_snap && sa2v_baf0_snap.n_obj == 0u) {
            for (int32_t i = 0; i < cnt; i++) {
                if ((rd32(g + arr + (uint32_t)i * 12u) & mask) == 0u) {
                    stf(g + 0x194A20Cu, 0.0f); stf(g + 0x194A210u, 0.0f); stf(g + 0x194A214u, 0.0f);
                    if (rad > 0.0f) wr32(g + 0x19471B0u, 0u);
                    break;
                }
            }
        } else {
            const uint32_t n_snap = use_snap ? sa2v_baf0_snap.n_obj : 0u;
            for (int32_t i = 0; i < cnt; i++) {
                const uint32_t e = arr + (uint32_t)i * 12u;
                if (rd32(g + e) & mask) continue;
                const uint32_t oid = rd32(g + e + 4u);
                stf(g + 0x194A20Cu, 0.0f); stf(g + 0x194A210u, 0.0f); stf(g + 0x194A214u, 0.0f);
                if (!(rad > 0.0f)) continue;
                if (use_snap) {
                    int found = 0;
                    uint32_t snap_obj = 0u;
                    for (uint32_t k = 0; k < n_snap; k++) {
                        if (sa2v_baf0_snap.id[k] == oid) { found = 1; snap_obj = sa2v_baf0_snap.obj[k]; break; }
                    }
                    if (!found) { wr32(g + 0x19471B0u, 0u); continue; }
                    if (&sa2v_ce40_hint_id && &sa2v_ce40_hint_obj) { sa2v_ce40_hint_id = oid; sa2v_ce40_hint_obj = snap_obj; }
                }
                const uint32_t sp_c = esp0 - 20u;
                wr32(g + sp_c + 8u, 1u);
                wr32(g + sp_c + 4u, 0x01DCFD40u);
                wr32(g + sp_c + 0u, is_4eff00 ? 0x004EFFCDu : 0x004EFEBDu);
                wr32(s + W_EAX, oid);
                wr32(s + W_ESP, sp_c);
                sub_48ce40(s, 0x0048CE40u, g);
                MARK(self);
                if (rd32(s + W_EAX) != 0u) {
                    wr32(s + W_ESI, esi);
                    wr32(s + W_ESP, esp0 - 8u);
                    if (is_4eff00) w31_call0(s, g, sub_4ef760, 0x004EF760u, 0x004EFFD9u, self);
                    else           w31_call0(s, g, sub_4ef620, 0x004EF620u, 0x004EFEC9u, self);
                }
            }
        }
    }
    return w31_4efd50(s, g, esi, esp0 - 8u, self);
}

__attribute__((used, retain, hot))
void *__wrap_sub_4efde0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EFDE0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t ret = w31_cam_landquery(s, g, rd32(s + W_EAX), esp0, 0, SELF);
    wr32(s + W_EAX, ret);
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4efef0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EFEF0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t ret = w31_cam_landquery(s, g, rd32(s + W_EAX), esp0, 1, SELF);
    wr32(s + W_EAX, ret);
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

/* ---- 0x4EC9A0 (Cam_Collision: 2x 0x4F0BC0 + 0x4EFDE0) ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ec9a0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EC9A0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t cam = rd32(g + 0x1DD92A0u);
    const uint32_t cbase = cam * 0x24D8u;
    const uint32_t esi = cbase + 0x1DCFF58u;
    wr32(g + cam * 4u + 0x1DCFD08u, 0u);
    {
        const uint32_t sp = esp0 - 16u;
        wr32(g + sp + 4u, cam); wr32(g + sp, 0x004EC9CAu);
        wr32(s + W_ECX, 0u); wr32(s + W_ESP, sp);
        sub_4f0bc0(s, 0x004F0BC0u, g); MARK(SELF);
        wr32(g + sp + 4u, cam); wr32(g + sp, 0x004EC9D6u);
        wr32(s + W_ECX, cam + 1u); wr32(s + W_ESP, sp);
        sub_4f0bc0(s, 0x004F0BC0u, g); MARK(SELF);
    }
    wr32(g + esi + 0x18u, 0x00802002u);
    wr32(g + esi + 0x1Cu, rd32(g + 0x1286DD4u));
    wr32(g + esi + 0x00u, rd32(g + cbase + 0x1DD00D4u));
    wr32(g + esi + 0x04u, rd32(g + cbase + 0x1DD00D8u));
    wr32(g + esi + 0x08u, rd32(g + cbase + 0x1DD00DCu));
    wr32(g + esi + 0x0Cu, rd32(g + 0x1DCFF0Cu));
    wr32(g + esi + 0x10u, rd32(g + 0x1DCFF10u));
    wr32(g + esi + 0x14u, rd32(g + 0x1DCFF14u));
    const uint32_t hit = w31_cam_landquery(s, g, esi, esp0 - 8u, 0, SELF);
    wr32(g + 0x1DCFF00u, 0u);
    if (hit) {
        wr32(g + 0x1DCFF0Cu, rd32(g + esi + 0x20u));
        wr32(g + 0x1DCFF10u, rd32(g + esi + 0x24u));
        wr32(g + 0x1DCFF14u, rd32(g + esi + 0x28u));
    }
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

/* ---- 0x4EC520 (called 3x/tick in Camera_Main; inlines 0x4F07C0 & 0x4F0900) ---- */
static inline void w31_4f07c0(u8 *g, uint32_t v_va, uint32_t out_x_va, uint32_t out_y_va) {
    const float vx = ldf(g + v_va), vy = ldf(g + v_va + 4u), vz = ldf(g + v_va + 8u);
    const float a_y = (float)atan2((double)(-vx), (double)(-vz));
    wr32(g + out_y_va, (uint32_t)(int32_t)((double)a_y * 10430.38043493439));
    const float h2 = vx * vx + vz * vz;
    const float h = (h2 > 0.0f) ? __builtin_sqrtf(h2) : 0.0f;
    const float a_x = (float)atan2((double)vy, (double)h);
    wr32(g + out_x_va, (uint32_t)(int32_t)((double)a_x * 10430.38043493439));
}

static inline void w31_4f0900(u8 *g, uint32_t ang_va, uint32_t dst_va) {
    const int32_t ax = (int32_t)rd32(g + ang_va), ay = (int32_t)rd32(g + ang_va + 4u);
    const double k = 9.587379924285257e-5; /* 2*pi / 65536 */
    const float sx = (ax == 0) ? 0.0f : __builtin_sinf((float)((double)(ax & 0xFFFF) * k));
    const float cx = (ax == 0) ? 1.0f : __builtin_cosf((float)((double)(ax & 0xFFFF) * k));
    const float sy = (ay == 0) ? 0.0f : __builtin_sinf((float)((double)(ay & 0xFFFF) * k));
    const float cy = (ay == 0) ? 1.0f : __builtin_cosf((float)((double)(ay & 0xFFFF) * k));
    stf(g + dst_va + 0u, -sy * cx);
    stf(g + dst_va + 4u,  sx);
    stf(g + dst_va + 8u, -cy * cx);
}

__attribute__((used, retain, hot))
void *__wrap_sub_4ec520(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EC520u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t mode = rd32(g + 0x1DCFF00u);
    if (mode == 0u) {
        const float dx = ldf(g + 0x1DCFF30u) - ldf(g + 0x1DCFF0Cu);
        const float dy = ldf(g + 0x1DCFF34u) - ldf(g + 0x1DCFF10u);
        const float dz = ldf(g + 0x1DCFF38u) - ldf(g + 0x1DCFF14u);
        stf(g + 0x1DCFF24u, dx); stf(g + 0x1DCFF28u, dy); stf(g + 0x1DCFF2Cu, dz);
        const float l2 = (dy * dy + dx * dx) + dz * dz;
        stf(g + 0x1DCFF3Cu, (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f);
        w31_4f07c0(g, 0x1DCFF24u, 0x1DCFF18u, 0x1DCFF1Cu);
    } else if (mode == 1u) {
        w31_4f0900(g, 0x1DCFF18u, 0x1DCFF24u);
        const float d = ldf(g + 0x1DCFF3Cu);
        const float vx = ldf(g + 0x1DCFF24u) * d, vy = ldf(g + 0x1DCFF28u) * d, vz = ldf(g + 0x1DCFF2Cu) * d;
        stf(g + 0x1DCFF24u, vx); stf(g + 0x1DCFF28u, vy); stf(g + 0x1DCFF2Cu, vz);
        stf(g + 0x1DCFF30u, ldf(g + 0x1DCFF0Cu) + vx);
        stf(g + 0x1DCFF34u, ldf(g + 0x1DCFF10u) + vy);
        stf(g + 0x1DCFF38u, ldf(g + 0x1DCFF14u) + vz);
    } else if (mode == 2u) {
        w31_4f07c0(g, 0x1DCFF24u, 0x1DCFF18u, 0x1DCFF1Cu);
        const float vx = ldf(g + 0x1DCFF24u), vy = ldf(g + 0x1DCFF28u), vz = ldf(g + 0x1DCFF2Cu);
        const float l2 = (vy * vy + vx * vx) + vz * vz;
        stf(g + 0x1DCFF3Cu, (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f);
        stf(g + 0x1DCFF30u, ldf(g + 0x1DCFF0Cu) + vx);
        stf(g + 0x1DCFF34u, ldf(g + 0x1DCFF10u) + vy);
        stf(g + 0x1DCFF38u, ldf(g + 0x1DCFF14u) + vz);
    } else if (mode == 3u) {
        w31_4f0900(g, 0x1DCFF18u, 0x1DCFF24u);
        const float d = ldf(g + 0x1DCFF3Cu);
        const float vx = ldf(g + 0x1DCFF24u) * d, vy = ldf(g + 0x1DCFF28u) * d, vz = ldf(g + 0x1DCFF2Cu) * d;
        stf(g + 0x1DCFF24u, vx); stf(g + 0x1DCFF28u, vy); stf(g + 0x1DCFF2Cu, vz);
        stf(g + 0x1DCFF0Cu, ldf(g + 0x1DCFF30u) - vx);
        stf(g + 0x1DCFF10u, ldf(g + 0x1DCFF34u) - vy);
        stf(g + 0x1DCFF14u, ldf(g + 0x1DCFF38u) - vz);
    } else if (mode == 4u) {
        w31_4f07c0(g, 0x1DCFF24u, 0x1DCFF18u, 0x1DCFF1Cu);
        const float vx = ldf(g + 0x1DCFF24u), vy = ldf(g + 0x1DCFF28u), vz = ldf(g + 0x1DCFF2Cu);
        const float l2 = (vy * vy + vx * vx) + vz * vz;
        stf(g + 0x1DCFF3Cu, (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f);
        stf(g + 0x1DCFF0Cu, ldf(g + 0x1DCFF30u) - vx);
        stf(g + 0x1DCFF10u, ldf(g + 0x1DCFF34u) - vy);
        stf(g + 0x1DCFF14u, ldf(g + 0x1DCFF38u) - vz);
    }
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

/* ---- 0x4ECDF0: record player position/rotation ring history ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ecdf0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004ECDF0u);
    g[0x19F173Cu] = (u8)(g[0x19F173Cu] + 1u);
    const uint32_t p0 = rd32(g + 0x1DEA6C0u);
    if (p0) {
        const uint32_t off = (uint32_t)g[0x19F173Cu] * 12u;
        memcpy(g + 0x19F1740u + off, g + p0 + 0x14u, 12);
        memcpy(g + 0x19EFF38u + off, g + p0 + 0x08u, 12);
    }
    g[0x19F173Du] = (u8)(g[0x19F173Du] + 1u);
    const uint32_t p1 = rd32(g + 0x1DEA6C4u);
    if (p1) {
        const uint32_t off = (uint32_t)g[0x19F173Du] * 12u;
        memcpy(g + 0x19F2340u + off, g + p1 + 0x14u, 12);
        memcpy(g + 0x19F0B38u + off, g + p1 + 0x08u, 12);
    }
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4ECA50: player moving/standing flag ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4eca50(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004ECA50u);
    const uint32_t idx = rd32(s + W_EAX);
    const uint32_t p = rd32(g + idx * 4u + 0x1DEA6C0u);
    if (p) {
        const int32_t lv = (int32_t)(int16_t)rd16z(g + 0x1934B70u);
        if ((uint32_t)(lv - 0x46) > 1u) {
            const uint32_t prev = (uint32_t)(u8)(g[idx + 0x1945910u] - 1u);
            const uint32_t hist = rd32(g + 0x1A5A234u) + (((idx << 8) + prev) * 12u);
            const float dx = ldf(g + hist + 0u) - ldf(g + p + 0x14u);
            const float dy = ldf(g + hist + 4u) - ldf(g + p + 0x18u);
            const float dz = ldf(g + hist + 8u) - ldf(g + p + 0x1Cu);
            const float l2 = (dy * dy + dx * dx) + dz * dz;
            const float len = (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f;
            const uint32_t stand = ((double)len < 0.10000000149011612 && (g[p + 4u] & 1u)) ? 1u : 0u;
            wr32(g + idx * 0x24D8u + 0x1DCFF50u, stand);
        }
    }
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4EB650: load active camera work struct ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4eb650(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EB650u);
    const uint32_t base = rd32(g + 0x1DD92A0u) * 0x24D8u + 0x1DD00D4u;
    memcpy(g + 0x1DCFF0Cu, g + base, 0x30u);
    wr32(g + 0x1DCFF3Cu, rd32(g + base + 0x3Cu));
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4EC840: save pre-collision camera state + delta ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ec840(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EC840u);
    const uint32_t dst = rd32(g + 0x1DD92A0u) * 0x24D8u + 0x1DD0154u;
    const float ox = ldf(g + dst + 0u), oy = ldf(g + dst + 4u), oz = ldf(g + dst + 8u);
    memcpy(g + dst, g + 0x1DCFF0Cu, 0x30u);
    wr32(g + dst + 0x3Cu, rd32(g + 0x1DCFF3Cu));
    stf(g + dst + 0x30u, ldf(g + dst + 0u) - ox);
    stf(g + dst + 0x34u, ldf(g + dst + 4u) - oy);
    stf(g + dst + 0x38u, ldf(g + dst + 8u) - oz);
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4EC770: commit camera state + previous snapshot + velocity ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ec770(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EC770u);
    const uint32_t cbase = rd32(s + W_ECX) * 0x24D8u;
    const uint32_t cur = cbase + 0x1DD00D4u, prev = cbase + 0x1DD0114u;
    memcpy(g + prev, g + cur, 0x40u);
    memcpy(g + cur, g + 0x1DCFF0Cu, 0x30u);
    wr32(g + cur + 0x3Cu, rd32(g + 0x1DCFF3Cu));
    stf(g + cur + 0x30u, ldf(g + cur + 0u) - ldf(g + prev + 0u));
    stf(g + cur + 0x34u, ldf(g + cur + 4u) - ldf(g + prev + 4u));
    stf(g + cur + 0x38u, ldf(g + cur + 8u) - ldf(g + prev + 8u));
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4ECC30: trail breadcrumb recorder + sign-extended int32 action history at 0x19EFE38 (Capstone-verified) ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ecc30(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004ECC30u);
    const uint32_t cam = rd32(g + 0x1DD92A0u);
    const uint32_t p = rd32(g + cam * 4u + 0x1DEA6C0u);
    if (p) {
        const int32_t lv = (int32_t)(int16_t)rd16z(g + 0x1934B70u);
        if ((uint32_t)(lv - 0x46) > 1u) {
            const uint32_t idx = rd32(g + cam * 4u + 0x19EF4C8u);
            const uint32_t prev = (idx == 0u) ? 0x31u : (idx - 1u);
            const uint32_t cw = rd32(g + cam * 4u + 0x1DE9600u);
            const float yoff = ldf(g + cw + 0x13Cu);
            const uint32_t base_i = cam * 0x32u;
            const uint32_t prev_off = (base_i + prev) * 12u;
            const float px = ldf(g + p + 0x14u);
            const float py = ldf(g + p + 0x18u) + yoff;
            const float pz = ldf(g + p + 0x1Cu);
            const float dx = px - ldf(g + 0x19EF4D8u + prev_off);
            const float dy = py - ldf(g + 0x19EF4DCu + prev_off);
            const float dz = pz - ldf(g + 0x19EF4E0u + prev_off);
            const float l2 = (dy * dy + dx * dx) + dz * dz;
            const float len = (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f;
            if (len > ldf(g + 0x1283704u)) {
                wr32(g + 0x19F1738u, rd32(g + 0x19F1738u) + 1u);
                const uint32_t cur_off = (base_i + idx) * 12u;
                stf(g + 0x19EF4D8u + cur_off, px);
                stf(g + 0x19EF4DCu + cur_off, py);
                stf(g + 0x19EF4E0u + cur_off, pz);
                const uint32_t nxt = idx + 1u;
                wr32(g + cam * 4u + 0x19EF4C8u, (nxt < 0x32u) ? nxt : 0u);
            }
            const uint32_t fslot = (rd32(g + 0x174B03Cu) & 0xFu) + (cam << 4);
            wr32(g + 0x19EFE38u + fslot * 4u, (uint32_t)(int32_t)(int8_t)g[p]);
        }
    }
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ---- 0x4EC920: smooth FOV BAMS step ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_4ec920(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EC920u);
    const uint32_t base = rd32(g + 0x1DD92A0u) * 0x24D8u;
    const uint32_t target = rd32(g + base + 0x1DCFF44u) & 0xFFFFu;
    const uint32_t cur    = rd32(g + base + 0x1DCFF40u) & 0xFFFFu;
    const int32_t  step   = (int32_t)rd32(g + base + 0x1DCFF48u);
    const uint16_t d16    = (uint16_t)(target - cur);
    const int32_t  diff   = (int32_t)(int16_t)d16;
    uint32_t out;
    if (diff <= step && diff >= -step) out = target;
    else if (d16 & 0x8000u)            out = (uint32_t)(uint16_t)(cur - (uint32_t)step);
    else                               out = (uint32_t)(uint16_t)(cur + (uint32_t)step);
    wr32(g + base + 0x1DCFF40u, out);
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

/* ============================================================================
 * Wave 32C Part 1: 2D projected point-in-triangle tests
 *   0x4EEC30 (XZ: u=+0, v=+8, inlines 0x4EEA90 + 0x4EEBC0)
 *   0x4EED50 (XY: u=+0, v=+4, inlines 0x4EEAF0 + 0x4EEBC0)
 *   0x4EEE70 (ZY: u=+8, v=+4, inlines 0x4EEB50 + 0x4EEBC0)
 * ============================================================================ */
static inline __attribute__((always_inline)) uint32_t
w32_tri2d(u8 *g, uint32_t v0, uint32_t v1, uint32_t v2, uint32_t pt, uint32_t off_u, uint32_t off_v) {
    float u0[3], u1[3], sl[3], ic[3];
    const uint32_t p_from[3] = { v0, v1, v2 };
    const uint32_t p_to[3]   = { v1, v2, v0 };

    for (int i = 0; i < 3; i++) {
        float a0 = ldf(g + p_from[i] + off_u), b0 = ldf(g + p_from[i] + off_v);
        float a1 = ldf(g + p_to[i]   + off_u), b1 = ldf(g + p_to[i]   + off_v);
        if (a1 < a0) {
            float tu = a0; a0 = a1; a1 = tu;
            float tv = b0; b0 = b1; b1 = tv;
        }
        const float s = (b0 - b1) / (a0 - a1);
        u0[i] = a0;
        u1[i] = a1;
        sl[i] = s;
        ic[i] = b0 - s * a0;
    }

    const float eps = ldf(g + 0x109E000u);
    const uint32_t col = (__builtin_fabsf(sl[0] - sl[1]) < eps &&
                          __builtin_fabsf(sl[1] - sl[2]) < eps &&
                          __builtin_fabsf(sl[0] - sl[2]) < eps) ? 1u : 0u;
    wr32(g + 0x19F3178u, col);

    const float pu = ldf(g + pt + off_u);
    int i0 = -1, i1 = -1;
    for (int i = 0; i < 3; i++) {
        if (u0[i] <= pu && u1[i] > pu) {
            if (i0 >= 0) { i1 = i; break; }
            i0 = i;
        }
    }
    if (i1 < 0) return 0u;

    const float y0 = sl[i0] * pu + ic[i0];
    const float y1 = sl[i1] * pu + ic[i1];
    const float pv = ldf(g + pt + off_v);
    if (y1 > y0) return (pv >= y0 && pv < y1) ? 1u : 0u;
    return (pv >= y1 && pv < y0) ? 1u : 0u;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4eec30(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EEC30u);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t ret = w32_tri2d(g, rd32(s + W_EBX), rd32(g + esp0 + 4u),
                                   rd32(s + W_EDI), rd32(s + W_ESI), 0u, 8u);
    wr32(s + W_EAX, ret);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4eed50(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EED50u);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t ret = w32_tri2d(g, rd32(s + W_EBX), rd32(g + esp0 + 4u),
                                   rd32(s + W_EDI), rd32(s + W_ESI), 0u, 4u);
    wr32(s + W_EAX, ret);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4eee70(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004EEE70u);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t ret = w32_tri2d(g, rd32(s + W_EBX), rd32(g + esp0 + 4u),
                                   rd32(s + W_EDI), rd32(s + W_ESI), 8u, 4u);
    wr32(s + W_EAX, ret);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

/* ============================================================================
 * Wave 32C Part 2: Per-tick camera helpers (0x4F0680, 0x4F0730, 0x4EB6E0, 0x4F1FB0, 0x4EE490)
 * ============================================================================ */
__attribute__((used, retain, hot))
void *__wrap_sub_4f0680(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004F0680u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t cam = rd32(s + W_EDI);
    const uint32_t cbase = cam * 0x24D8u;

    uint32_t slot = rd32(g + cbase + 0x1DD0194u);
    if (slot != 0u) {
        const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP),
                       sv_esi = rd32(s + W_ESI), sv_edi = cam;
        for (;;) {
            const uint32_t entry = slot * 0x114u + cbase;
            const uint32_t mode = rd32(g + entry + 0x1DD019Cu);
            uint32_t inside;
            if (mode == 1u) {
                const uint32_t vol = rd32(g + entry + 0x1DD01A8u);
                const uint32_t pl  = rd32(g + cam * 4u + 0x1DEA6C0u);
                const float dx = ldf(g + pl + 0x14u) - ldf(g + vol + 0x10u);
                const float dy = ldf(g + pl + 0x18u) - ldf(g + vol + 0x14u);
                const float dz = ldf(g + pl + 0x1Cu) - ldf(g + vol + 0x18u);
                const float d2 = (dy * dy + dx * dx) + dz * dz;
                inside = (ldf(g + vol + 0x30u) > d2) ? 1u : 0u;
            } else if (mode == 3u) {
                const uint32_t vol = rd32(g + entry + 0x1DD01A8u);
                const uint32_t pl  = rd32(g + cam * 4u + 0x1DEA6C0u);
                const uint32_t st  = esp0 - 0x18u;
                wr32(g + st + 0x0u, vol + 0x10u);
                wr32(g + st + 0x4u, vol + 0x28u);
                wr32(g + st + 0x8u, vol + 0x1Cu);
                wr32(g + st + 0xCu, pl  + 0x14u);
                wr32(g + st - 4u, 0x004F06EBu);
                wr32(s + W_EAX, st);
                wr32(s + W_ESP, st - 4u);
                sub_4f02f0(s, 0x004F02F0u, g);
                MARK(SELF);
                inside = rd32(s + W_EAX);
            } else {
                break;
            }
            if (inside != 0u) break;
            const uint32_t sp = esp0 - 0x20u;
            wr32(g + sp, 0x004F0725u);
            wr32(s + W_EAX, slot);
            wr32(s + W_ECX, cam);
            wr32(s + W_ESP, sp);
            sub_4ebd30(s, 0x004EBD30u, g);
            MARK(SELF);
            slot = rd32(g + cbase + 0x1DD0194u);
            if (slot == 0u) break;
        }
        wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp);
        wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    }
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4f0730(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004F0730u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    if ((int32_t)rd32(g + 0x1DD946Cu) > 0) {
        const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP),
                       sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
        const uint32_t sp = esp0 - 0x10u;
        int32_t b = 0;
        do {
            wr32(g + sp, 0x004F0747u);
            wr32(s + W_EBX, (uint32_t)b);
            wr32(s + W_EAX, 0u);
            wr32(s + W_ESP, sp);
            sub_4f04b0(s, 0x004F04B0u, g);
            MARK(SELF);

            const int32_t nxt = b + 1;
            wr32(g + sp, 0x004F0751u);
            wr32(s + W_EBX, (uint32_t)b);
            wr32(s + W_EAX, (uint32_t)nxt);
            wr32(s + W_ESP, sp);
            sub_4f04b0(s, 0x004F04B0u, g);
            MARK(SELF);
            b = nxt;
        } while (b < (int32_t)rd32(g + 0x1DD946Cu));
        wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp);
        wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    }
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

static inline int32_t w32_rand(u8 *s, u8 *g, uint32_t sp, uint32_t ret, uint32_t self) {
    wr32(g + sp, ret);
    wr32(s + W_ESP, sp);
    sub_7a89d8(s, 0x007A89D8u, g);
    MARK(self);
    return (int32_t)rd32(s + W_EAX);
}

__attribute__((used, retain, hot))
void *__wrap_sub_4eb6e0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EB6E0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t cbase = rd32(g + 0x1DD92A0u) * 0x24D8u;
    const uint32_t mode = rd32(g + cbase + 0x1DD00A0u);
    if (mode == 1u || mode == 2u) {
        const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP),
                       sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
        const uint32_t sp = esp0 - 0x1Cu;
        const float amp = ldf(g + cbase + 0x1DD00A8u);
        if (mode == 1u) {
            const int32_t r0 = w32_rand(s, g, sp, 0x004EB7DFu, SELF);
            const int32_t r1 = w32_rand(s, g, sp, 0x004EB802u, SELF);
            const int32_t r2 = w32_rand(s, g, sp, 0x004EB825u, SELF);
            const float ox = ((float)r0 * (1.0f / 32768.0f) - 0.5f) * amp;
            const float oy = ((float)r1 * (1.0f / 32768.0f) - 0.5f) * amp;
            const float oz = ((float)r2 * (1.0f / 32768.0f) - 0.5f) * amp;
            const int32_t t = (int32_t)rd32(g + cbase + 0x1DD00A4u);
            if (t > 0) {
                wr32(g + cbase + 0x1DD00A4u, (uint32_t)(t - 1));
            } else if (t < 0) {
                wr32(g + cbase + 0x1DD00A4u, 0xFFFFFFFFu);
            } else {
                wr32(g + cbase + 0x1DD00A0u, 2u);
                wr32(g + cbase + 0x1DD00A4u, 0x3Cu);
            }
            stf(g + cbase + 0x1DD0094u, ox);
            stf(g + cbase + 0x1DD0098u, oy);
            stf(g + cbase + 0x1DD009Cu, oz);
        } else {
            const int32_t t0 = (int32_t)rd32(g + cbase + 0x1DD00A4u);
            const float scale = (amp * (float)t0) / 60.0f;
            const int32_t r0 = w32_rand(s, g, sp, 0x004EB723u, SELF);
            const int32_t r1 = w32_rand(s, g, sp, 0x004EB744u, SELF);
            const int32_t r2 = w32_rand(s, g, sp, 0x004EB765u, SELF);
            const int32_t t1 = (int32_t)rd32(g + cbase + 0x1DD00A4u) - 1;
            wr32(g + cbase + 0x1DD00A4u, (uint32_t)t1);
            if (t1 <= 0) {
                wr32(g + cbase + 0x1DD00A0u, 0u);
                stf(g + cbase + 0x1DD0094u, 0.0f);
                stf(g + cbase + 0x1DD0098u, 0.0f);
                stf(g + cbase + 0x1DD009Cu, 0.0f);
            } else {
                stf(g + cbase + 0x1DD0094u, ((float)r0 * (1.0f / 32768.0f) - 0.5f) * scale);
                stf(g + cbase + 0x1DD0098u, ((float)r1 * (1.0f / 32768.0f) - 0.5f) * scale);
                stf(g + cbase + 0x1DD009Cu, ((float)r2 * (1.0f / 32768.0f) - 0.5f) * scale);
            }
        }
        wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp);
        wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    }
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4f1fb0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x004F1FB0u);
    const uint32_t cam = rd32(g + 0x1DD92A0u);
    const uint32_t pl  = rd32(g + cam * 4u + 0x1DEA6C0u);
    const float dx = ldf(g + 0x19F31D0u) - ldf(g + pl + 0x14u);
    const float dz = ldf(g + 0x19F31D8u) - ldf(g + pl + 0x1Cu);
    const float a_y = (float)atan2((double)dx, (double)dz);
    wr32(g + 0x19F3214u, (uint32_t)(int32_t)((double)a_y * 10430.38043493439));
    const float h2 = dz * dz + dx * dx;
    const float h  = (h2 > 0.0f) ? __builtin_sqrtf(h2) : 0.0f;
    const float dy = ldf(g + pl + 0x18u) - ldf(g + 0x19F31D4u);
    const float a_x = (float)atan2((double)dy, (double)h);
    wr32(g + 0x19F3210u, (uint32_t)(int32_t)((double)a_x * 10430.38043493439));
    wr32(s + W_ESP, rd32(s + W_ESP) + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4ee490(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EE490u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP),
                   sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t sp_call = esp0 - 0x18u;

    uint32_t cam = rd32(g + 0x1DD92A0u);
    uint32_t cbase = cam * 0x24D8u;
    uint32_t slot = rd32(g + cbase + 0x1DD0194u);
    const uint32_t ctype = rd32(g + slot * 0x114u + cbase + 0x1DD0198u);

    if (ctype == 3u || ctype == 7u || ctype == 8u || ctype == 13u) {
        if ((int32_t)(int16_t)rd16z(g + 0x1934B70u) < 0x3C) {
            const uint32_t p34 = cam * 0x34u;
            if ((int32_t)rd16z(g + p34 + 0x1DEFC1Au) <= 0x1E &&
                (int32_t)rd16z(g + p34 + 0x1DEFC18u) <= 0x1E) {
                wr32(g + sp_call, 0x004EE4FDu);
                wr32(s + W_ECX, cam);
                wr32(s + W_ESP, sp_call);
                sub_4edc60(s, 0x004EDC60u, g);
                MARK(SELF);
                if (rd32(s + W_EAX) != 0u) {
                    wr32(g + sp_call, 0x004EE50Du);
                    wr32(s + W_EDX, 0x16u);
                    wr32(s + W_EAX, cam);
                    wr32(s + W_ESP, sp_call);
                    sub_4ebbe0(s, 0x004EBBE0u, g);
                    MARK(SELF);

                    const uint32_t nslot = rd32(g + cbase + 0x1DD0194u);
                    wr32(g + sp_call, 0x004EE51Cu);
                    wr32(s + W_EAX, nslot);
                    wr32(s + W_EDI, 0u);
                    wr32(s + W_ECX, cam);
                    wr32(s + W_ESP, sp_call);
                    sub_4ebcd0(s, 0x004EBCD0u, g);
                    MARK(SELF);
                }
            }
        }
    }

    slot = rd32(g + cbase + 0x1DD0194u);
    const uint32_t slot_va = slot * 0x114u + cbase + 0x1DD0198u;
    const uint32_t fn_va   = rd32(g + slot_va + 0x0Cu);
    if (fn_va != 0u) {
        const uint32_t csp = esp0 - 0x20u;
        wr32(g + csp + 8u, slot_va);
        wr32(g + csp + 4u, cbase + 0x1DCFF40u);
        wr32(g + csp + 0u, 0x004EE548u);
        wr32(s + W_ESP, csp);
        __remill_function_call(s, fn_va, g);
        MARK(SELF);

        wr32(g + slot_va + 8u, rd32(g + slot_va + 8u) + 1u);

        if (g[0x174AFE2u] == 0u && rd32(g + 0x1DD946Cu) == 2u && g[0x174AFEAu] == 0u) {
            wr32(g + cbase + 0x1DCFF44u, 0x1B70u);
            wr32(g + cbase + 0x1DCFF48u, 0x4000u);
        } else {
            const uint32_t cslot = rd32(g + cbase + 0x1DD0194u);
            if (rd32(g + cslot * 0x114u + cbase + 0x1DD0198u) != 9u) {
                wr32(g + cbase + 0x1DCFF44u, 0x31C7u);
                wr32(g + cbase + 0x1DCFF48u, 0x4000u);
            }
        }
    }

    /* Tail-inlined 0x4EE3C0 */
    cam = rd32(g + 0x1DD92A0u);
    cbase = cam * 0x24D8u;
    if (rd32(g + cbase + 0x1DCFF4Cu) != 0u) {
        if (rd32(g + cbase + 0x1DCFF50u) == 0u) {
            uint32_t sl = rd32(g + cbase + 0x1DD0194u);
            wr32(g + sp_call, 0x004EE3F4u);
            wr32(s + W_EAX, sl);
            wr32(s + W_ECX, cam);
            wr32(s + W_ESP, sp_call);
            sub_4ebd30(s, 0x004EBD30u, g);
            MARK(SELF);

            sl = rd32(g + cbase + 0x1DD0194u);
            wr32(g + sp_call, 0x004EE406u);
            wr32(s + W_EAX, sl);
            wr32(s + W_EDI, 8u);
            wr32(s + W_ECX, cam);
            wr32(s + W_ESP, sp_call);
            sub_4ebcd0(s, 0x004EBCD0u, g);
            MARK(SELF);

            wr32(g + cbase + 0x1DCFF4Cu, 0u);
        }
    } else if (rd32(g + 0x1DCFF08u) != 0u &&
               g[cam + 0x174AFFFu] != 0u &&
               (int32_t)rd32(g + 0x1DD94ACu) > 0x12C &&
               rd32(g + cbase + 0x1DCFF50u) == 1u) {
        const uint32_t p34 = cam * 0x34u;
        if ((int32_t)rd16z(g + p34 + 0x1DEFC1Au) > 0x1E ||
            (int32_t)rd16z(g + p34 + 0x1DEFC18u) > 0x1E) {
            wr32(g + sp_call, 0x004EE468u);
            wr32(s + W_EDX, 3u);
            wr32(s + W_EAX, cam);
            wr32(s + W_ESP, sp_call);
            sub_4ebbe0(s, 0x004EBBE0u, g);
            MARK(SELF);

            const uint32_t sl = rd32(g + cbase + 0x1DD0194u);
            wr32(g + sp_call, 0x004EE47Au);
            wr32(s + W_EAX, sl);
            wr32(s + W_EDI, 8u);
            wr32(s + W_ECX, cam);
            wr32(s + W_ESP, sp_call);
            sub_4ebcd0(s, 0x004EBCD0u, g);
            MARK(SELF);

            wr32(g + cbase + 0x1DCFF4Cu, 1u);
        }
    }

    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp);
    wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

/* ---- W33C: Camera Callees (0x4ee640, 0x4f47f0, 0x4f2070) & Hunter Hitbox (0x7358a0) ---- */
static inline float w31_nj_sin(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000u: a =  ldf(g + 0x008ACF88u + 4u * idx); b =  ldf(g + 0x008ACF8Cu + 4u * idx); break;
    case 0x400u: a =  ldf(g + 0x008AEF88u - 4u * idx); b =  ldf(g + 0x008AEF84u - 4u * idx); break;
    case 0x800u: a = -ldf(g + 0x008AAF88u + 4u * idx); b = -ldf(g + 0x008AAF8Cu + 4u * idx); break;
    default:     a = -ldf(g + 0x008B0F88u - 4u * idx); b = -ldf(g + 0x008B0F84u - 4u * idx); break;
    }
    return fr ? (a + (b - a) * ((float)fr * 0.0625f)) : a;
}
static inline float w31_nj_cos(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000u: a =  ldf(g + 0x008ADF88u - 4u * idx); b =  ldf(g + 0x008ADF84u - 4u * idx); break;
    case 0x400u: a = -ldf(g + 0x008ABF88u + 4u * idx); b = -ldf(g + 0x008ABF8Cu + 4u * idx); break;
    case 0x800u: a = -ldf(g + 0x008AFF88u - 4u * idx); b = -ldf(g + 0x008AFF84u - 4u * idx); break;
    default:     a =  ldf(g + 0x008A9F88u + 4u * idx); b =  ldf(g + 0x008A9F8Cu + 4u * idx); break;
    }
    return fr ? (a + (b - a) * ((float)fr * 0.0625f)) : a;
}
static inline float w31_len3(float x, float y, float z) {
    const float s = (y * y + x * x) + z * z;
    return (s > 0.0f) ? __builtin_sqrtf(s) : 0.0f;
}
static inline void w31_norm3(float *x, float *y, float *z) {
    const float l = w31_len3(*x, *y, *z);
    if (l > 0.0f) { const float inv = 1.0f / l; *x *= inv; *y *= inv; *z *= inv; }
}
static inline uint32_t w31_446960(uint32_t target, uint32_t cur, int32_t step) {
    const uint16_t du = (uint16_t)((target & 0xFFFFu) - (cur & 0xFFFFu));
    const int32_t d = (int32_t)(int16_t)du;
    if (d <= step && d >= -step) return target & 0xFFFFu;
    return ((du & 0x8000u) ? (cur - (uint32_t)step) : (cur + (uint32_t)step)) & 0xFFFFu;
}
static inline uint32_t w31_4ecd40(const u8 *g, int32_t back) {
    const uint32_t cam = rd32(g + 0x1DD92A0u);
    int32_t idx = (int32_t)rd32(g + cam * 4u + 0x19EF4C8u) - back;
    if (idx < 0) idx += 0x32;
    return 0x019EF4D8u + (uint32_t)((int32_t)cam * 0x32 + idx) * 12u;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4ee640(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004EE640u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t esi = sv_esi;

    wr32(g + 0x1DCFD24u, 0u);
    const float sx = ldf(g + esi + 0x00u), sy = ldf(g + esi + 0x04u), sz = ldf(g + esi + 0x08u);
    const float ex = ldf(g + esi + 0x0Cu), ey = ldf(g + esi + 0x10u), ez = ldf(g + esi + 0x14u);
    const float dx = ex - sx, dy = ey - sy, dz = ez - sz;
    stf(g + esi + 0x108u, dx); stf(g + esi + 0x10Cu, dy); stf(g + esi + 0x110u, dz);
    wr32(g + esi + 0x138u, 0xFFFFFFFFu);
    stf(g + esi + 0x20u, ex); stf(g + esi + 0x24u, ey); stf(g + esi + 0x28u, ez);

    uint32_t ret = 0u;
    const float d2 = (dy * dy + dx * dx) + dz * dz;
    if (!(d2 > ldf(g + 0x906D8Cu))) {
        stf(g + 0x1DCFD5Cu, 0.0f); stf(g + 0x1DCFD60u, 1.0f); stf(g + 0x1DCFD64u, 0.0f);
        const float rad = ldf(g + 0x8AE6C0u);
        stf(g + 0x1DCFD40u, rad);
        stf(g + 0x1DCFD44u, sx); stf(g + 0x1DCFD48u, sy); stf(g + 0x1DCFD4Cu, sz);
        stf(g + 0x1DCFD50u, dx); stf(g + 0x1DCFD54u, dy); stf(g + 0x1DCFD58u, dz);

        const uint32_t sp_baf = esp0 - 0x40u;
        wr32(g + sp_baf + 4u, 0x01DCFD40u);
        wr32(g + sp_baf + 0u, 0x004EE9A2u);
        wr32(s + W_ESP, sp_baf);
        sub_48baf0(s, 0x0048BAF0u, g); MARK(SELF);

        const int32_t cnt = (int32_t)(int16_t)rd16z(g + 0x1DE9484u);
        if (cnt > 0) {
            const uint32_t mask = rd32(g + esi + 0x18u);
            const uint32_t arr  = rd32(g + 0x1A5A2DCu);
            const uint32_t hnow = rd32(g + 0x1A5A400u);
            const uint32_t gnow = (&sa2v_sc_gen != NULL) ? sa2v_sc_gen : 0u;
            const int use_snap = (&sa2v_baf0_snap != NULL && sa2v_baf0_snap.head == hnow && sa2v_baf0_snap.sc_gen == gnow);

            if (use_snap && sa2v_baf0_snap.n_obj == 0u) {
                for (int32_t i = 0; i < cnt; i++) {
                    if ((rd32(g + arr + (uint32_t)i * 12u) & mask) == 0u) {
                        stf(g + 0x194A20Cu, 0.0f); stf(g + 0x194A210u, 0.0f); stf(g + 0x194A214u, 0.0f);
                        if (rad > 0.0f) wr32(g + 0x19471B0u, 0u);
                        break;
                    }
                }
            } else {
                float best = ldf(g + 0x905664u);
                uint32_t r300 = 0u;
                const uint32_t n_snap = use_snap ? sa2v_baf0_snap.n_obj : 0u;
                const uint32_t buf_va = esp0 - 0x48u;
                for (int32_t i = 0; i < cnt; i++) {
                    const uint32_t off = (uint32_t)i * 12u;
                    const uint32_t cur_arr = rd32(g + 0x1A5A2DCu);
                    if (rd32(g + cur_arr + off) & mask) continue;
                    const uint32_t oid = rd32(g + cur_arr + off + 4u);
                    stf(g + 0x194A20Cu, 0.0f); stf(g + 0x194A210u, 0.0f); stf(g + 0x194A214u, 0.0f);
                    if (!(rad > 0.0f)) continue;
                    if (use_snap) {
                        int found = 0; uint32_t snap_obj = 0u;
                        for (uint32_t k = 0; k < n_snap; k++) {
                            if (sa2v_baf0_snap.id[k] == oid) { found = 1; snap_obj = sa2v_baf0_snap.obj[k]; break; }
                        }
                        if (!found) { wr32(g + 0x19471B0u, 0u); continue; }
                        if (&sa2v_ce40_hint_id && &sa2v_ce40_hint_obj) { sa2v_ce40_hint_id = oid; sa2v_ce40_hint_obj = snap_obj; }
                    }
                    const uint32_t sp_c = esp0 - 0x60u;
                    wr32(g + sp_c + 8u, 0u);
                    wr32(g + sp_c + 4u, 0x01DCFD40u);
                    wr32(g + sp_c + 0u, 0x004EE73Cu);
                    wr32(s + W_EAX, oid);
                    wr32(s + W_ESP, sp_c);
                    sub_48ce40(s, 0x0048CE40u, g); MARK(SELF);
                    if (rd32(s + W_EAX) == 0u) continue;

                    const uint32_t obj = rd32(g + rd32(g + 0x1A5A2DCu) + off + 8u);
                    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
                    if (obj) {
                        const uint32_t d2p = rd32(g + obj + 0x3Cu);
                        if (d2p) { vx = ldf(g + d2p + 0x10u); vy = ldf(g + d2p + 0x14u); vz = ldf(g + d2p + 0x18u); }
                    }
                    stf(g + buf_va + 0u, vx + vx); stf(g + buf_va + 4u, vy + vy); stf(g + buf_va + 8u, vz + vz);
                    if (rd16z(g + 0x1DCFD68u) > 0u) {
                        wr32(g + sp_c + 8u, buf_va);
                        wr32(g + sp_c + 4u, esi);
                        wr32(g + sp_c + 0u, 0x004EE7C8u);
                        wr32(s + W_ESP, sp_c);
                        sub_4ef300(s, 0x004EF300u, g); MARK(SELF);
                        r300 = rd32(s + W_EAX);
                    }
                    const float hx = ldf(g + buf_va + 0u), hy = ldf(g + buf_va + 4u), hz = ldf(g + buf_va + 8u);
                    const float dist = w31_len3(hx - sx, hy - sy, hz - sz);
                    if (best > dist) {
                        best = dist;
                        stf(g + esi + 0x20u, hx); stf(g + esi + 0x24u, hy); stf(g + esi + 0x28u, hz);
                        wr32(g + esi + 0x2Cu, rd32(g + buf_va + 0x0Cu));
                        wr32(g + esi + 0x30u, rd32(g + buf_va + 0x10u));
                        wr32(g + esi + 0x34u, rd32(g + buf_va + 0x14u));
                        wr32(g + esi + 0x38u, rd32(g + buf_va + 0x18u));
                        wr32(g + esi + 0x3Cu, rd32(g + buf_va + 0x1Cu));
                        wr32(g + esi + 0x40u, rd32(g + buf_va + 0x20u));
                        wr32(g + esi + 0x50u, rd32(g + rd32(g + 0x1A5A2DCu) + off));
                        if (r300 != 0u) ret = 1u;
                    }
                }
            }
        }
    }
    wr32(s + W_EAX, ret);
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

static void w31_4f47f0_body(u8 *s, u8 *g, uint32_t arg0, uint32_t ebx, uint32_t esp0, uint32_t self) {
    {
        const uint32_t cam = rd32(g + 0x1DD92A0u);
        const uint32_t p2  = rd32(g + cam * 4u + 0x1DE9600u);
        if (p2) {
            const int32_t cid = (int8_t)g[p2 + 1u];
            if ((uint32_t)(cid - 4) <= 1u) {
                const int8_t act = (int8_t)g[rd32(g + cam * 4u + 0x1DEA6C0u)];
                if (act == 0x45 || (act >= 0x41 && act <= 0x44) || rd32(g + 0x1DEA6C4u) != 0u) {
                    const uint32_t sp = esp0 - 16u;
                    wr32(g + sp + 8u, ebx); wr32(g + sp + 4u, arg0); wr32(g + sp, 0x004F4812u);
                    wr32(s + W_ESP, sp);
                    sub_4f3db0(s, 0x004F3DB0u, g); MARK(self);
                    return;
                }
            }
        }
    }
    if (rd32(g + ebx + 8u) == 0u) {
        const float big = ldf(g + 0x905060u);
        g[ebx + 0x18u] = 0u; g[ebx + 0x19u] = 0u; g[ebx + 0x1Au] = 0u; g[ebx + 0x1Bu] = 0u;
        stf(g + ebx + 0x1Cu, big); stf(g + ebx + 0x20u, big); stf(g + ebx + 0x24u, big);
        wr32(g + ebx + 0x28u, 0u);
    }
    if ((int32_t)rd32(g + ebx + 0x28u) < 0) wr32(g + ebx + 0x28u, 0u);

    uint32_t cam = rd32(g + 0x1DD92A0u);
    uint32_t cam4 = cam * 4u;
    const uint32_t d1 = rd32(g + cam4 + 0x1DEA6C0u);
    const uint32_t p2 = rd32(g + cam4 + 0x1DE9600u);
    const float ph = ldf(g + p2 + 0x13Cu);
    stf(g + 0x19F3B54u, ph);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float dl = w31_len3(px - ldf(g + ebx + 0x1Cu), py - ldf(g + ebx + 0x20u), pz - ldf(g + ebx + 0x24u));
    const float thresh = ldf(g + 0x12848D4u);
    if (g[ebx + 0x19u] != 0u) {
        if (dl > thresh) {
            stf(g + ebx + 0x1Cu, px); stf(g + ebx + 0x20u, py); stf(g + ebx + 0x24u, pz);
            g[ebx + 0x1Au] = 0u; g[ebx + 0x19u] = 0u;
        }
    } else {
        if (dl < thresh) {
            g[ebx + 0x1Au]++;
            if (g[ebx + 0x1Au] > 0x3Cu) g[ebx + 0x19u] = 1u;
        } else {
            stf(g + ebx + 0x1Cu, px); stf(g + ebx + 0x20u, py); stf(g + ebx + 0x24u, pz);
        }
    }

    float tx, ty, tz;
    if (g[ebx + 0x19u] == 0u) {
        const uint32_t d1b = rd32(g + cam4 + 0x1DEA6C0u);
        tx = ldf(g + d1b + 0x14u); ty = ldf(g + d1b + 0x18u) + ph; tz = ldf(g + d1b + 0x1Cu);
        const uint32_t fc = rd32(g + 0x174B03Cu);
        const uint32_t hidx = ((fc - 5u) & 0xFu) + (cam << 4);
        if (rd32(g + hidx * 4u + 0x19EFE38u) != 0x28u) {
            const uint8_t hi = (uint8_t)(g[cam + 0x1945910u] - 5u);
            const uint32_t pbuf = rd32(g + 0x1A5A234u) + ((cam << 8) + hi) * 12u;
            const float hx = ldf(g + pbuf), hy = ldf(g + pbuf + 4u) + ph, hz = ldf(g + pbuf + 8u);
            float vx = (float)((double)(tx - hx) / 5.0);
            float vy = (float)((double)(ty - hy) / 5.0);
            float vz = (float)((double)(tz - hz) / 5.0);
            const float vl = w31_len3(vx, vy, vz);
            if (vl < 1.0f) {
                if (vl < ldf(g + 0x165DFD4u)) {
                    vx = vy = vz = 0.0f;
                } else {
                    const double sc = ((double)vl - 0.5) * 2.0;
                    vx = (float)((double)vx * sc); vy = (float)((double)vy * sc); vz = (float)((double)vz * sc);
                }
            }
            tx = (float)((double)vx * 12.0 + (double)tx);
            ty = (float)((double)vy * 12.0 + (double)ty);
            tz = (float)((double)vz * 12.0 + (double)tz);
        }
    } else {
        tx = ldf(g + arg0 + 0x1B8u); ty = ldf(g + arg0 + 0x1BCu); tz = ldf(g + arg0 + 0x1C0u);
    }

    const int32_t tmr = (int32_t)rd32(g + 0x1DD94ACu);
    if (tmr < 5) {
        stf(g + 0x1DCFF30u, tx); stf(g + 0x1DCFF34u, ty); stf(g + 0x1DCFF38u, tz);
    } else {
        const float bx = ldf(g + arg0 + 0x1B8u), by = ldf(g + arg0 + 0x1BCu), bz = ldf(g + arg0 + 0x1C0u);
        stf(g + 0x1DCFF30u, (float)((double)(tx - bx) * 0.10000000149011612 + (double)bx));
        stf(g + 0x1DCFF34u, (float)((double)(ty - by) * 0.10000000149011612 + (double)by));
        stf(g + 0x1DCFF38u, (float)((double)(tz - bz) * 0.10000000149011612 + (double)bz));
    }
    wr32(g + 0x1DCFF0Cu, rd32(g + arg0 + 0x194u));
    wr32(g + 0x1DCFF10u, rd32(g + arg0 + 0x198u));
    wr32(g + 0x1DCFF14u, rd32(g + arg0 + 0x19Cu));

    if (tmr < 5) {
        const uint32_t d1c = rd32(g + cam4 + 0x1DEA6C0u);
        const uint32_t sp = esp0 - 0x30u;
        const uint32_t ang_va = sp + 0x10u, vec_va = sp + 0x1Cu;
        wr32(g + ang_va + 0u, 0xFFFFF1C8u);
        wr32(g + ang_va + 4u, (uint32_t)(-(int32_t)rd32(g + d1c + 0x0Cu)));
        wr32(g + ang_va + 8u, 0u);
        stf(g + vec_va + 0u, 0.0f); stf(g + vec_va + 4u, 0.0f); stf(g + vec_va + 8u, ldf(g + 0x906838u));
        wr32(g + sp + 4u, vec_va); wr32(g + sp, 0x004F4BB9u);
        wr32(s + W_EDI, ang_va); wr32(s + W_ESP, sp);
        sub_4f3d30(s, 0x004F3D30u, g); MARK(self);
        cam = rd32(g + 0x1DD92A0u); cam4 = cam * 4u;
        const uint32_t d1d = rd32(g + cam4 + 0x1DEA6C0u);
        stf(g + 0x1DCFF0Cu, ldf(g + d1d + 0x14u) + ldf(g + vec_va + 0u));
        stf(g + 0x1DCFF10u, ldf(g + d1d + 0x18u) - ldf(g + vec_va + 4u));
        stf(g + 0x1DCFF14u, ldf(g + d1d + 0x1Cu) + ldf(g + vec_va + 8u));
    }

    if (g[ebx + 0x1Bu] == 0u) {
        const uint32_t rot = rd32(g + arg0 + 0x1A0u);
        uint16_t dx16 = (uint16_t)(rot + 0xE38u);
        const uint32_t p2b = rd32(g + cam4 + 0x1DE9600u);
        float step = 1.0f;
        if (p2b && (uint32_t)((int32_t)(int8_t)g[p2b + 1u] - 6) <= 1u) step = ldf(g + 0xB5D210u);
        if ((int16_t)dx16 < 0) dx16 = (uint16_t)(-(int32_t)dx16);
        if ((int16_t)dx16 > 0x71C) {
            const uint32_t nrot = w31_446960(0xFFFFF1C8u, rot, 0xB6);
            wr32(g + arg0 + 0x1A0u, nrot);
            uint16_t cx16 = (uint16_t)(nrot + 0xE38u);
            if ((int16_t)cx16 < 0) cx16 = (uint16_t)(-(int32_t)cx16);
            if (cx16 < 0x71Cu) step = 1.0f;
            stf(g + 0x1DCFF10u, w31_nj_sin(g, nrot + 0xE38u) * step + ldf(g + 0x1DCFF10u));
        }
    }

    if (rd32(g + cam4 + 0x1DCFD08u) == 0u) {
        const uint32_t d1e = rd32(g + cam4 + 0x1DEA6C0u);
        const float cx0 = ldf(g + 0x1DCFF0Cu), cy0 = ldf(g + 0x1DCFF10u), cz0 = ldf(g + 0x1DCFF14u);
        const float dist = w31_len3(cx0 - ldf(g + d1e + 0x14u), cy0 - ldf(g + d1e + 0x18u), cz0 - ldf(g + d1e + 0x1Cu));
        int32_t ang;
        if (g[ebx + 0x18u] != 0u) {
            ang = (int32_t)rd32(g + ebx + 0x14u);
        } else {
            const float a = (float)atan2((double)(cz0 - ldf(g + d1e + 0x1Cu)), (double)(cx0 - ldf(g + d1e + 0x14u)));
            ang = (int32_t)((double)a * 10430.38043493439);
        }
        const uint32_t cam_now = rd32(g + 0x1DD92A0u);
        const uint32_t pad = rd32(g + cam_now * 0x34u + 0x1DEFC08u);
        g[ebx + 0x18u] = 0u;
        const uint32_t sp_cd = esp0 - 0x10u;
        if (pad & 0x20000u) {
            ang += 0x222;
            wr32(g + ebx + 0x14u, (uint32_t)ang); g[ebx + 0x18u] = 1u;
            const uint32_t c2 = rd32(g + 0x1DD92A0u);
            wr32(g + sp_cd, 0x004F4D7Du);
            wr32(s + W_EAX, rd32(g + c2 * 0x24D8u + 0x1DD0194u));
            wr32(s + W_ECX, c2); wr32(s + W_EDI, 0u); wr32(s + W_ESP, sp_cd);
            sub_4ebcd0(s, 0x004EBCD0u, g); MARK(self);
        }
        if (pad & 0x10000u) {
            ang -= 0x222;
            wr32(g + ebx + 0x14u, (uint32_t)ang); g[ebx + 0x18u] = 1u;
            const uint32_t c2 = rd32(g + 0x1DD92A0u);
            wr32(g + sp_cd, 0x004F4DB4u);
            wr32(s + W_EAX, rd32(g + c2 * 0x24D8u + 0x1DD0194u));
            wr32(s + W_ECX, c2); wr32(s + W_EDI, 0u); wr32(s + W_ESP, sp_cd);
            sub_4ebcd0(s, 0x004EBCD0u, g); MARK(self);
        }
        if (g[ebx + 0x18u] != 0u) {
            const uint32_t d1f = rd32(g + cam4 + 0x1DEA6C0u);
            const float by = ldf(g + arg0 + 0x1BCu);
            stf(g + 0x1DCFF34u, (float)((double)(ldf(g + d1f + 0x18u) + ldf(g + 0x19F3B54u) - by) * 0.10000000149011612 + (double)by));
            stf(g + 0x1DCFF0Cu, w31_nj_cos(g, (uint32_t)ang) * dist + ldf(g + d1f + 0x14u));
            stf(g + 0x1DCFF14u, w31_nj_sin(g, (uint32_t)ang) * dist + ldf(g + d1f + 0x1Cu));
        }
    }

    const uint32_t d1g = rd32(g + cam4 + 0x1DEA6C0u);
    float rx = ldf(g + d1g + 0x14u) - ldf(g + 0x1DCFF0Cu);
    float ry = ldf(g + d1g + 0x18u) - ldf(g + 0x1DCFF10u);
    float rz = ldf(g + d1g + 0x1Cu) - ldf(g + 0x1DCFF14u);
    if (rx == 0.0f && ry == 0.0f && rz == 0.0f) rx = (float)((double)rx + 0.009999999776482582);
    float rdist = w31_len3(rx, ry, rz);
    w31_norm3(&rx, &ry, &rz);
    if (rdist > 50.0f) {
        rdist = (float)(((double)rdist - 50.0) * 0.8999999761581421 + 50.0);
        if (rd32(g + ebx + 0x28u) == 0u && rdist > 70.0f) rdist = 70.0f;
        g[ebx + 0x1Bu] = 0u;
    } else if (rdist < 35.0f) {
        rdist = (float)((double)rdist * 1.059999942779541);
        if (g[ebx + 0x18u] == 0u && rd32(g + ebx + 0x28u) == 0u && rdist < 20.0f) rdist = 20.0f;
    }

    const float npx = ldf(g + d1g + 0x14u), npy = ldf(g + d1g + 0x18u), npz = ldf(g + d1g + 0x1Cu);
    float cx1 = npx - rdist * rx, cy1 = npy - rdist * ry, cz1 = npz - rdist * rz;
    stf(g + 0x1DCFF0Cu, cx1); stf(g + 0x1DCFF10u, cy1); stf(g + 0x1DCFF14u, cz1);

    float hdx = cx1 - npx, hdz = cz1 - npz;
    if (hdx * hdx + hdz * hdz < 900.0f) {
        float hdy = 0.0f;
        if (hdx == 0.0f && hdz == 0.0f) hdx = (float)((double)hdx + 0.009999999776482582);
        w31_norm3(&hdx, &hdy, &hdz);
        stf(g + 0x1DCFF0Cu, (float)((double)hdx * 30.0 + (double)npx));
        stf(g + 0x1DCFF14u, (float)((double)hdz * 30.0 + (double)npz));
    }

    wr32(g + 0x1DCFF20u, 0u);
    wr32(g + 0x1DCFF00u, 0u);
    wr32(g + 0x1DCFF08u, 0u);
    wr32(g + 0x1DCFF04u, ((int32_t)rd32(g + 0x1DD94ACu) >= 5) ? 1u : 0u);

    if (g[d1g] == 0x28u) {
        const uint32_t c3 = rd32(g + 0x1DD92A0u);
        const uint32_t cb3 = c3 * 0x24D8u;
        const uint32_t sl3 = rd32(g + cb3 + 0x1DD0194u);
        wr32(g + 0x19F3B58u, rd32(g + sl3 * 0x114u + cb3 + 0x1DD0198u));
        const uint32_t sp = esp0 - 0x18u;
        wr32(g + sp + 4u, 0x004F50B0u); wr32(g + sp, 0x004F5075u);
        wr32(s + W_EAX, c3); wr32(s + W_ESI, sl3); wr32(s + W_ESP, sp);
        sub_4ebc50(s, 0x004EBC50u, g); MARK(self);

        const uint32_t c4 = rd32(g + 0x1DD92A0u);
        wr32(g + sp, 0x004F5092u);
        wr32(s + W_EAX, rd32(g + cb3 + 0x1DD0194u));
        wr32(s + W_ECX, c4); wr32(s + W_EDI, 8u); wr32(s + W_ESP, sp);
        sub_4ebcd0(s, 0x004EBCD0u, g); MARK(self);

        wr32(g + cam4 + 0x19F2F64u, 0xB4u);
        wr32(g + ebx + 8u, 0xFFFFFFFFu);
    }
}

__attribute__((used, retain, hot))
void *__wrap_sub_4f47f0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004F47F0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    w31_4f47f0_body(s, g, rd32(g + esp0 + 4u), rd32(g + esp0 + 8u), esp0, SELF);
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4f2070(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004F2070u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
    const uint32_t arg0 = rd32(g + esp0 + 4u), edi = rd32(g + esp0 + 8u);
    uint32_t cam = rd32(g + 0x1DD92A0u);
    if (rd32(g + cam * 4u + 0x1DEA6C0u) == 0u) goto done_4f2070;
    {
        const int32_t stg = (int32_t)(int16_t)rd16z(g + 0x1934B70u);
        if ((uint32_t)(stg - 0x46) <= 1u) goto done_4f2070;
    }
    stf(g + 0x19F323Cu, ldf(g + rd32(g + cam * 4u + 0x1DE9600u) + 0x13Cu));
    if (rd32(g + edi + 8u) == 0u) wr32(g + edi + 0x2Cu, 2u);
    const uint32_t st = rd32(g + edi + 0x2Cu);
    if (st > 5u) goto done_4f2070;
    const uint32_t g738 = rd32(g + 0x19F1738u);

    switch (st) {
    case 0u: {
        g[edi + 0x1Bu] = 1u;
        const int32_t diff = (int32_t)(g738 - rd32(g + edi + 0x34u));
        if (__builtin_fabsf((float)diff) > 50.0f) {
            wr32(g + edi + 0x2Cu, 1u);
            wr32(g + edi + 0x28u, 0x78u);
            goto case_1;
        }
        wr32(g + edi + 0x2Cu, 3u);
    } /* fallthrough */
    case 3u: {
        const uint32_t d1 = rd32(g + cam * 4u + 0x1DEA6C0u);
        const float px = ldf(g + d1 + 0x14u);
        const float py = ldf(g + d1 + 0x18u) + ldf(g + rd32(g + cam * 4u + 0x1DE9600u) + 0x13Cu);
        const float pz = ldf(g + d1 + 0x1Cu);
        stf(g + edi + 0x6Cu, 35.0f);
        stf(g + edi + 0x48u, ldf(g + 0x1DCFF0Cu) - px);
        stf(g + edi + 0x4Cu, ldf(g + 0x1DCFF10u) - py);
        stf(g + edi + 0x50u, ldf(g + 0x1DCFF14u) - pz);
        w31_4f07c0(g, edi + 0x48u, edi + 0x54u, edi + 0x58u);
        wr32(g + edi + 0x54u, (uint32_t)(-(int32_t)rd32(g + edi + 0x54u)));
        wr32(g + edi + 0x5Cu, 0u);
        wr32(g + edi + 0x60u, 0u);
        wr32(g + edi + 0x2Cu, 4u);
    } /* fallthrough */
    case 4u: {
        const uint32_t sp = esp0 - 0x18u;
        wr32(g + sp + 4u, edi + 0x70u); wr32(g + sp, 0x004F2173u);
        wr32(s + W_ESI, edi + 0x38u); wr32(s + W_ESP, sp);
        sub_4f5aa0(s, 0x004F5AA0u, g); MARK(SELF);
        if (rd32(s + W_EAX) == 0u) {
            const uint32_t c2 = rd32(g + 0x1DD92A0u);
            const uint32_t d1 = rd32(g + c2 * 4u + 0x1DEA6C0u);
            stf(g + 0x1DCFF30u, ldf(g + d1 + 0x14u));
            stf(g + 0x1DCFF34u, ldf(g + d1 + 0x18u) + ldf(g + 0x19F323Cu));
            stf(g + 0x1DCFF38u, ldf(g + d1 + 0x1Cu));
            goto done_4f2070;
        }
        cam = rd32(g + 0x1DD92A0u);
        wr32(g + edi + 0x2Cu, 5u);
        wr32(g + edi + 0x64u, 0u);
    } /* fallthrough */
    case 5u: {
        const uint32_t cb = cam * 0x24D8u;
        const int32_t it = (int32_t)rd32(g + edi + 0x64u);
        const float sx = ldf(g + cb + 0x1DD00D4u), sy = ldf(g + cb + 0x1DD00D8u), sz = ldf(g + cb + 0x1DD00DCu);
        stf(g + 0x1DCFF0Cu, (float)(((double)(ldf(g + edi + 0x70u) - sx) * (double)it) / 60.0 + (double)sx));
        stf(g + 0x1DCFF10u, (float)(((double)(ldf(g + edi + 0x74u) - sy) * (double)it) / 60.0 + (double)sy));
        stf(g + 0x1DCFF14u, (float)(((double)(ldf(g + edi + 0x78u) - sz) * (double)it) / 60.0 + (double)sz));
        const uint32_t d1 = rd32(g + cam * 4u + 0x1DEA6C0u);
        stf(g + 0x1DCFF30u, ldf(g + d1 + 0x14u));
        stf(g + 0x1DCFF34u, ldf(g + d1 + 0x18u) + ldf(g + 0x19F323Cu));
        stf(g + 0x1DCFF38u, ldf(g + d1 + 0x1Cu));
        wr32(g + edi + 0x64u, (uint32_t)(it + 1));
        if (it + 1 >= 0x1E) wr32(g + edi + 0x2Cu, 2u);
        goto done_4f2070;
    }
    case 1u:
    case_1: {
        wr32(g + edi + 0x34u, g738);
        const float t = (float)((double)(int32_t)rd32(g + edi + 0x30u) * 0.011111111380159855);
        const float u = (float)(32.0 - (double)t * 32.0);
        const int32_t idx = (int32_t)((float)floor((double)u) + 1.0f);
        const uint32_t p0 = w31_4ecd40(g, idx), p1 = w31_4ecd40(g, idx + 1);
        const float alpha = u - (float)idx;
        const float ix = ldf(g + p0)      + (ldf(g + p1)      - ldf(g + p0))      * alpha;
        const float iy = ldf(g + p0 + 4u) + (ldf(g + p1 + 4u) - ldf(g + p0 + 4u)) * alpha;
        const float iz = ldf(g + p0 + 8u) + (ldf(g + p1 + 8u) - ldf(g + p0 + 8u)) * alpha;
        const uint32_t cpos = rd32(g + cam * 4u + 0x1DD92B0u);
        float cx = ldf(g + cpos)      + (ix - ldf(g + cpos))      * t;
        float cy = ldf(g + cpos + 4u) + (iy - ldf(g + cpos + 4u)) * t;
        float cz = ldf(g + cpos + 8u) + (iz - ldf(g + cpos + 8u)) * t;
        stf(g + 0x1DCFF0Cu, cx); stf(g + 0x1DCFF10u, cy); stf(g + 0x1DCFF14u, cz);
        const uint32_t d1 = rd32(g + cam * 4u + 0x1DEA6C0u);
        const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
        float dx = cx - px, dz = cz - pz;
        if (dx * dx + dz * dz < 1.0f) {
            float dy = 0.0f;
            if (dx == 0.0f && dz == 0.0f) dx = (float)((double)dx + 0.009999999776482582);
            w31_norm3(&dx, &dy, &dz);
            cx = px + dx; cz = pz + dz;
            stf(g + 0x1DCFF0Cu, cx); stf(g + 0x1DCFF14u, cz);
            cam = rd32(g + 0x1DD92A0u);
        }
        const float ph = ldf(g + 0x19F323Cu);
        stf(g + 0x1DCFF30u, px); stf(g + 0x1DCFF34u, py + ph); stf(g + 0x1DCFF38u, pz);
        if (w31_len3(cx - px, cy - (py + ph), cz - pz) < 35.0f) wr32(g + edi + 0x2Cu, 2u);
        const int32_t n30 = (int32_t)rd32(g + edi + 0x30u) + 1;
        wr32(g + edi + 0x30u, (uint32_t)n30);
        if (n30 >= 0x5A) wr32(g + edi + 0x2Cu, 2u);
        wr32(g + 0x1DCFF00u, 0u); wr32(g + 0x1DCFF04u, 0u); wr32(g + 0x1DCFF08u, 0u);
        if (rd32(g + edi + 0x2Cu) == 2u) {
            const uint32_t sp = esp0 - 0x10u;
            wr32(g + sp, 0x004F245Cu);
            wr32(s + W_ECX, 0x01DCFF0Cu); wr32(s + W_EDX, cam); wr32(s + W_ESP, sp);
            sub_4f5950(s, 0x004F5950u, g); MARK(SELF);
            if (rd32(s + W_EAX) != 0u) wr32(g + edi + 0x2Cu, 3u);
        }
        goto done_4f2070;
    }
    case 2u: {
        wr32(g + edi + 0x30u, 0u);
        w31_4f47f0_body(s, g, arg0, edi, esp0 - 0x10u, SELF);
        cam = rd32(g + 0x1DD92A0u);
        const uint32_t p2 = rd32(g + cam * 4u + 0x1DE9600u);
        const int32_t cid = p2 ? (int32_t)(int8_t)g[p2 + 1u] : -1;
        if ((uint32_t)(cid - 4) <= 1u && g[edi + 0x18u] == 0u && rd32(g + cam * 4u + 0x19F321Cu) != 0x45u) {
            const int8_t act = (int8_t)g[rd32(g + cam * 4u + 0x1DEA6C0u)];
            if (act != 0x45 && !(act >= 0x41 && act <= 0x44)) {
                const uint32_t sp = esp0 - 0x10u;
                wr32(g + sp, 0x004F24F8u);
                wr32(s + W_ECX, arg0 + 0x194u); wr32(s + W_EDX, cam); wr32(s + W_ESP, sp);
                sub_4f5950(s, 0x004F5950u, g); MARK(SELF);
                cam = rd32(g + 0x1DD92A0u);
                if (rd32(s + W_EAX) != 0u) {
                    wr32(g + edi + 0x2Cu, 0u);
                    wr32(g + sp, 0x004F251Cu);
                    wr32(s + W_EAX, rd32(g + cam * 0x24D8u + 0x1DD0194u));
                    wr32(s + W_EDI, 0u); wr32(s + W_ECX, cam); wr32(s + W_ESP, sp);
                    sub_4ebcd0(s, 0x004EBCD0u, g); MARK(SELF);
                }
            }
        }
        const int32_t act_now = (int32_t)(int8_t)g[rd32(g + cam * 4u + 0x1DEA6C0u)];
        wr32(g + cam * 4u + 0x19F321Cu, (uint32_t)act_now);
        goto done_4f2070;
    }
    }
done_4f2070:
    wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_7358a0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x007358A0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + W_ESP);
    const uint32_t p2 = rd32(s + W_EAX), d1 = rd32(s + W_ECX);
    const uint32_t col = rd32(g + d1 + 0x2Cu);
    if (!col) { wr32(s + W_ESP, esp0 + 4u); return memory; }

    const uint32_t arr = rd32(g + col + 0x0Cu);
    wr32(g + arr + 0x34u, rd32(g + arr + 0x34u) | 0x10u);
    wr32(g + arr + 0x64u, rd32(g + arr + 0x64u) | 0x10u);
    wr32(g + arr + 0x94u, rd32(g + arr + 0x94u) | 0x10u);
    wr32(g + arr + 0xC4u, rd32(g + arr + 0xC4u) | 0x10u);
    uint32_t f0 = rd32(g + arr + 4u) & ~0x4000u;
    wr32(g + arr + 4u, f0);

    uint32_t al, cl;
    const uint8_t act = g[d1];
    if (rd16z(g + p2 + 0x10u) & 0x8000u) {
        al = 3u; cl = 3u;
        if (act == 0x4Eu || act == 0x4Du) wr32(g + arr + 4u, f0 | 0x4000u);
    } else if (act == 0x4Du) {
        cl = 1u; al = 3u;
    } else if (act == 0x4Cu) {
        cl = 1u; al = 1u;
    } else if (act == 0x4Eu) {
        cl = 2u; al = 1u; wr32(g + arr + 4u, f0 | 0x4000u);
    } else if (rd16z(g + d1 + 4u) & 0x500u) {
        cl = 1u; al = 1u;
    } else {
        cl = 0u; al = 0u;
    }
    uint8_t b3 = (uint8_t)((g[arr + 3u] & 0xF0u) | ((al & 3u) << 2) | (cl & 3u));
    g[arr + 3u] = b3;

    const int32_t cid = (int32_t)(int8_t)g[p2 + 3u];
    float sc = 1.0f;
    if (cid == 15) sc = ldf(g + 0x00C71F38u);
    else if (cid == 16) sc = ldf(g + 0x01708AA4u);

    const int32_t anim = (int32_t)(int16_t)rd16z(g + p2 + 0x176u);
    if (anim == 0x69) {
        g[arr + 3u] = (uint8_t)((b3 & 0xFCu) | 0x0Cu);
        wr32(g + arr + 0x64u, rd32(g + arr + 0x64u) & ~0x10u);
        wr32(g + arr + 0x94u, rd32(g + arr + 0x94u) & ~0x10u);
        const uint32_t ry = rd32(g + d1 + 0x0Cu);
        const float cs = w31_nj_cos(g, ry), sn = w31_nj_sin(g, ry);
        const float bx = ldf(g + arr + 8u), by = ldf(g + arr + 0x0Cu), bz = ldf(g + arr + 0x10u);
        stf(g + arr + 0x68u, cs + cs + bx);
        stf(g + arr + 0x6Cu, by);
        stf(g + arr + 0x70u, sn + sn + bz);
        stf(g + arr + 0x98u, (float)((double)bx - (double)cs * 4.75));
        stf(g + arr + 0x9Cu, (float)((double)by - 0.75));
        stf(g + arr + 0xA0u, (float)((double)bz - (double)sn * 4.75));
        stf(g + arr + 0x74u, (float)((double)sc * 4.5));
    } else if (anim == 0x6D || anim == 0x6F || anim == 0x70 || anim == 0x72) {
        wr32(g + arr + 0x34u, rd32(g + arr + 0x34u) & ~0x10u);
        if (cid != 5) {
            wr32(g + arr + 0x38u, rd32(g + p2 + 0x1E8u));
            wr32(g + arr + 0x3Cu, rd32(g + p2 + 0x1ECu));
            wr32(g + arr + 0x40u, rd32(g + p2 + 0x1F0u));
        } else {
            const double h = (double)ldf(g + p2 + 0x134u) * 0.5;
            stf(g + arr + 0x38u, ldf(g + p2 + 0x20Cu) + (float)((double)ldf(g + p2 + 0x2A8u) * h));
            stf(g + arr + 0x3Cu, ldf(g + p2 + 0x210u) + (float)((double)ldf(g + p2 + 0x2ACu) * h));
            stf(g + arr + 0x40u, ldf(g + p2 + 0x214u) + (float)((double)ldf(g + p2 + 0x2B0u) * h));
        }
        stf(g + arr + 0x44u, (float)((double)sc * 8.0));
    } else if (anim == 0x6E || anim == 0x71) {
        wr32(g + arr + 0x34u, rd32(g + arr + 0x34u) & ~0x10u);
        if (cid != 5) {
            wr32(g + arr + 0x38u, rd32(g + p2 + 0x1F4u));
            wr32(g + arr + 0x3Cu, rd32(g + p2 + 0x1F8u));
            wr32(g + arr + 0x40u, rd32(g + p2 + 0x1FCu));
        } else {
            const double h = (double)ldf(g + p2 + 0x134u) * 0.5;
            stf(g + arr + 0x38u, ldf(g + p2 + 0x200u) + (float)((double)ldf(g + p2 + 0x29Cu) * h));
            stf(g + arr + 0x3Cu, ldf(g + p2 + 0x204u) + (float)((double)ldf(g + p2 + 0x2A0u) * h));
            stf(g + arr + 0x40u, ldf(g + p2 + 0x208u) + (float)((double)ldf(g + p2 + 0x2A4u) * h));
        }
        stf(g + arr + 0x44u, (float)((double)sc * 8.0));
    } else if (anim == 0x7F) {
        const uint32_t sv_ebx = rd32(s + W_EBX), sv_ebp = rd32(s + W_EBP), sv_esi = rd32(s + W_ESI), sv_edi = rd32(s + W_EDI);
        wr32(g + arr + 0xC4u, rd32(g + arr + 0xC4u) & ~0x10u);
        const uint32_t vva = esp0 - 0x18u;
        stf(g + vva + 0u, 0.0f); stf(g + vva + 4u, 1.0f); stf(g + vva + 8u, 0.0f);
        wr32(g + vva - 4u, 0x00735C41u);
        wr32(s + W_ESI, vva); wr32(s + W_EDI, d1); wr32(s + W_ESP, vva - 4u);
        sub_468e70(s, 0x00468E70u, g); MARK(SELF);
        wr32(s + W_EBX, sv_ebx); wr32(s + W_EBP, sv_ebp); wr32(s + W_ESI, sv_esi); wr32(s + W_EDI, sv_edi);
        stf(g + arr + 0xC8u, ldf(g + d1 + 0x14u) + (float)((double)ldf(g + vva + 0u) * 15.0));
        stf(g + arr + 0xCCu, ldf(g + d1 + 0x18u) + (float)((double)ldf(g + vva + 4u) * 15.0));
        stf(g + arr + 0xD0u, ldf(g + d1 + 0x1Cu) + (float)((double)ldf(g + vva + 8u) * 15.0));
        stf(g + arr + 0xD4u, 15.0f);
    }

    const uint32_t cnt = rd16z(g + col + 6u);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    float max_r = 0.0f;
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint32_t e = arr + i * 0x30u;
        const float q0 = ldf(g + e + 0x14u), q1 = ldf(g + e + 0x18u), q2 = ldf(g + e + 0x1Cu);
        const float cx = ldf(g + e + 0x08u), cy = ldf(g + e + 0x0Cu), cz = ldf(g + e + 0x10u);
        float dist;
        if (g[e + 4u] & 0x20u) {
            const float dx = px - cx, dy = py - cy, dz = pz - cz;
            const float d2 = (dy * dy + dx * dx) + dz * dz;
            dist = ((double)d2 < 0.02500000037252903) ? 0.0f : __builtin_sqrtf(d2);
        } else {
            dist = w31_len3(cx, cy, cz);
        }
        float rad;
        switch (g[e + 1u]) {
        case 0u: rad = dist + q0; break;
        case 1u: case 2u: {
            const float s2 = q1 * q1 + q0 * q0;
            rad = ((s2 > 0.0f) ? __builtin_sqrtf(s2) : 0.0f) + dist;
            break;
        }
        case 6u: rad = (q1 + q0) + dist; break;
        default: {
            const float s2 = (q1 * q1 + q0 * q0) + q2 * q2;
            rad = ((s2 > 0.0f) ? __builtin_sqrtf(s2) : 0.0f) + dist;
            break;
        }
        }
        if (max_r < rad) max_r = rad;
    }
    stf(g + col + 8u, (float)((double)max_r * 1.0099999904632568));
    wr32(s + W_ESP, esp0 + 4u);
    return memory;
}
