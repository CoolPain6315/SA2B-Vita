/* sa2v_landcull.c: see sa2v_landcull.h. Transcribed from sa2v_native_ninja2.c (body_492970, cull_4926d0, r24 / r24_wide, cmpcc) and
 * sa2v_leafdirect.h (lfd_426cc0); every frame store of the guest that changes a value (a float store and reload) is kept as a float local. */
#include <string.h>
#include "sa2v_landcull.h"

static inline uint32_t lc_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float lc_ldf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* PC24 rounding exactly as sa2v_native_ninja2.c's r24 / r24_wide */
static __attribute__((noinline, cold)) double lc_r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double lc_r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return lc_r24_wide(v);
}
static inline unsigned lc_cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
#define R(x) (p24 ? lc_r24(x) : (x))

void sa2v_lc_snapshot(sa2v_lc_snap *o, const uint8_t *g, uint32_t table, int p24) {
    memset(o, 0, sizeof *o);
    const uint32_t top = lc_rd32(g + 0x01A557FCu);
    memcpy(o->m, g + top, sizeof o->m);
    o->sx = lc_ldf(g + 0x02670300u); o->sy = lc_ldf(g + 0x02670304u);
    o->c560 = lc_ldf(g + 0x02670560u); o->c564 = lc_ldf(g + 0x02670564u);
    o->c568 = lc_ldf(g + 0x02670568u); o->c56c = lc_ldf(g + 0x0267056Cu); o->c570 = lc_ldf(g + 0x02670570u); o->c574 = lc_ldf(g + 0x02670574u);
    o->dist = lc_ldf(g + table + 0xCu);
    const uint32_t sel = lc_rd32(g + 0x01DD92A0u);
    o->mask = lc_rd32(g + (sel ? 0x0174B06Cu : 0x0174B068u));
    o->mode = lc_rd32(g + 0x01AF1960u);
    o->table = table;
    const uint32_t alt = lc_rd32(g + 0x01A5A3E4u);
    o->kind = alt != 0;
    o->base = alt ? alt : lc_rd32(g + table + 0x10u);
    o->count = (int32_t)(int16_t)(uint16_t)(g[table] | (g[table + 1] << 8));
    o->p24 = p24 != 0;
    const uint8_t pass = g[0x0174AFFDu];   /* 493E80 / 4941C0: pass 1 needs sel != 0, pass 2 needs sel != 1, pass 3 never draws */
    o->active = pass == 1 ? sel != 0 : pass == 2 ? sel != 1 : pass != 3;
}

void sa2v_lc_entry_get(sa2v_lc_entry *e, const uint8_t *g, const sa2v_lc_snap *s, uint32_t i) {
    memset(e, 0, sizeof *e);
    if (s->kind == 0) {
        const uint32_t a = s->base + 0x20u * i;
        memcpy(e->c, g + a, 12); e->r = lc_ldf(g + a + 0xCu);
        e->obj = lc_rd32(g + a + 0x10u); e->mask = lc_rd32(g + a + 0x18u); e->flags = lc_rd32(g + a + 0x1Cu); e->addr = a;
    } else {
        const uint32_t a = s->base + 0x40u + 0x54u * i;
        memcpy(e->c, g + a - 0xCu, 12); e->r = lc_ldf(g + a);
        e->obj = lc_rd32(g + a - 0x10u); e->mask = lc_rd32(g + a + 4u); e->flags = lc_rd32(g + a + 8u); e->addr = a;
    }
    e->model = e->obj ? lc_rd32(g + e->obj + 4u) : 0u;
    e->bake_shape = e->model && !lc_rd32(g + e->model + 0xCu) && lc_rd32(g + e->model + 8u);
}

/* guest 0x4926D0 as the loop calls it (ESI != 0): njCalcPoint (point form) then the view-volume test; returns the guest's EAX
 * (non-zero = culled) and the view-space z the guest stores at [ESI] for the depth test */
static inline __attribute__((always_inline)) uint32_t lc_cull(const sa2v_lc_snap *s, const sa2v_lc_entry *e, const int p24, float *z_out) {
    const float *m = s->m, *v = e->c;
    float vx, vy, vz;
    if (p24) {   /* lfd_426cc0, PC24: float operations */
        float x = m[1] * v[1] + m[0] * v[0]; x = x + m[2] * v[2];
        float y = m[4] * v[0] + m[5] * v[1]; y = y + m[6] * v[2];
        float z = m[8] * v[0] + m[9] * v[1]; z = z + m[10] * v[2];
        x = m[3] + x; y = m[7] + y; z = m[11] + z;
        vx = x; vy = y; vz = z;
    } else {     /* PC53: double sums, one float store, then the translation in double */
        double x = (double)m[1] * v[1] + (double)m[0] * v[0]; x = x + (double)m[2] * v[2];
        double y = (double)m[4] * v[0] + (double)m[5] * v[1]; y = y + (double)m[6] * v[2];
        double z = (double)m[8] * v[0] + (double)m[9] * v[1]; z = z + (double)m[10] * v[2];
        float fx = (float)x, fy = (float)y, fz = (float)z;
        fx = (float)((double)m[3] + fx); fy = (float)((double)m[7] + fy); fz = (float)((double)m[11] + fz);
        vx = fx; vy = fy; vz = fz;
    }
    /* cull_4926d0, the ESI != 0 path (t-numbers as there) */
    const double t0 = (double)vz;
    *z_out = (float)t0;
    const double t38 = (double)e->r;
    const double t39 = R(t38 - t0);
    const double t40 = (double)s->c564;
    const unsigned cc41 = lc_cmpcc(t40, t39);
    if (((cc41 >> 8) & 0x1) == 0) return 1;
    const double t42 = -t0;
    const double t43 = R(t42 - t38);
    const double t44 = (double)s->c560;
    const unsigned cc45 = lc_cmpcc(t44, t43);
    if (!(!__builtin_parity((cc45 >> 8) & 0x5))) return 1;
    const float f_e16 = (float)t39;                    /* fstp [E-10h] */
    const double t46 = (double)vx;
    const double t47 = R(t46 - t38);
    const double t48 = (double)s->sx;
    const double t49 = R(t47 * t48);
    float f_e4 = (float)t49;                           /* fstp [E+4] */
    const double t50 = (double)f_e4;
    const double t51 = (double)s->c568;
    const double t52 = (double)f_e16;
    const double t53 = R(t51 * t52);
    const unsigned cc54 = lc_cmpcc(t50, t53);
    if (!(((cc54 >> 8) & 0x41) == 0)) {
        const double t55 = R(t46 + t38);
        const double t56 = R(t48 * t55);
        f_e4 = (float)t56;
        const double t57 = (double)f_e4;
        const double t58 = (double)s->c56c;
        const double t59 = R(t58 * t52);
        const unsigned cc60 = lc_cmpcc(t59, t57);
        if (!(((cc60 >> 8) & 0x41) == 0)) {
            const double t61 = (double)vy;
            const double t62 = R(t61 + t38);
            const double t63 = (double)s->sy;
            const double t64 = R(t62 * t63);
            f_e4 = (float)t64;
            const double t65 = (double)f_e4;
            const double t66 = (double)s->c570;
            const double t67 = R(t66 * t52);
            const unsigned cc68 = lc_cmpcc(t67, t65);
            if (!__builtin_parity((cc68 >> 8) & 0x5)) {
                const double t69 = R(t61 - t38);
                const double t70 = R(t69 * t63);
                f_e4 = (float)t70;
                const double t71 = (double)f_e4;
                const double t72 = (double)s->c574;
                const double t73 = R(t52 * t72);
                const unsigned cc74 = lc_cmpcc(t71, t73);
                if (!(!__builtin_parity((cc74 >> 8) & 0x5))) return 1;
                return 0;
            }
            return 1;
        }
        return 1;
    }
    return 1;
}

static inline __attribute__((always_inline)) int lc_classify(const sa2v_lc_snap *s, const sa2v_lc_entry *e, const int p24) {
    if (!((int32_t)e->flags < 0)) return SA2V_LC_SKIP_FLAG;             /* 493F20 / 494278 */
    if (e->mask && !(s->mask & e->mask)) return SA2V_LC_SKIP_MASK;      /* 493F28 / 494280 */
    float z;
    if (lc_cull(s, e, p24, &z)) return SA2V_LC_CULL_FRUSTUM;            /* 493F48 / 4942A1 */
    if (e->flags & 0x800000u) return SA2V_LC_VISIBLE;                   /* 493F5C / 4942B5 */
    double lim;
    if (s->kind == 0) {                                                 /* 493F64: fld r; fadd st0, st0; fadd [table+0Ch] */
        const double t118 = (double)e->r;
        const double t119 = R(t118 + t118);
        lim = R(t119 + (double)s->dist);
    } else {                                                            /* 4942C1: fld [table+0Ch]; fadd r */
        const double t130 = (double)s->dist;
        lim = R(t130 + (double)e->r);
    }
    const unsigned cc = lc_cmpcc(-lim, (double)z);                      /* fchs; fcomp st(1); test ah, 5; jp culled */
    return __builtin_parity((cc >> 8) & 0x5u) ? SA2V_LC_VISIBLE : SA2V_LC_CULL_DEPTH;
}

int sa2v_lc_classify(const sa2v_lc_snap *s, const sa2v_lc_entry *e) {
    return s->p24 ? lc_classify(s, e, 1) : lc_classify(s, e, 0);
}

uint32_t sa2v_lc_classify_n(const sa2v_lc_snap *s, const sa2v_lc_entry *e, uint32_t n, uint8_t *out) {
    uint32_t vis = 0;
    if (s->p24) for (uint32_t i = 0; i < n; i++) { const int c = lc_classify(s, e + i, 1); out[i] = (uint8_t)c; vis += c == SA2V_LC_VISIBLE; }
    else        for (uint32_t i = 0; i < n; i++) { const int c = lc_classify(s, e + i, 0); out[i] = (uint8_t)c; vis += c == SA2V_LC_VISIBLE; }
    return vis;
}
