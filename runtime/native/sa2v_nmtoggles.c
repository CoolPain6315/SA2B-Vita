/* sa2v_nmtoggles.c: Bumper Rail Switching (option better_rail) + Wave 22 rail AABB fast-reject. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_nmtoggles.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

#define NM_MAINCO1      0x01DEA6C0u
#define NM_CONTROLLERS  0x01DEFC00u
#define NM_JUMP_PRESSED 0x01DEFB80u
#define NM_INPUT_G      0x01DEFBA0u
#define NM_DIST         0x00490E40u
#define NM_BTN_L        0x00010000u
#define NM_BTN_R        0x00020000u
#define NM_ACT_GRIND    0x47
#define NM_ACT_GRIND2   0x49

#if defined(__arm__)
#  define NM_SW  VITA_FPU_SW
#  define NM_ST0 VITA_ST0
#  define NM_STS VITA_ST_STRIDE
#else
#  define NM_SW  HOST_FPU_SW
#  define NM_ST0 HOST_ST0
#  define NM_STS HOST_ST_STRIDE
#endif

static void (*nm_log)(const char *line);
static void nmlog(const char *s) { if (nm_log) nm_log(s); }

static inline uint8_t  rd8(const uint8_t *g, uint32_t va) { return g[va]; }
static inline uint16_t rd16(const uint8_t *g, uint32_t va) { return gc_rd16(g + va); }
static inline uint32_t rd32(const uint8_t *g, uint32_t va) { return gc_rd32(g + va); }
static inline float    rdf(const uint8_t *g, uint32_t va) { float f; memcpy(&f, g + va, 4); return f; }
static inline void     wrf(uint8_t *g, uint32_t va, float f) { memcpy(g + va, &f, 4); }
static inline uint32_t reg(void *state, int off) { return gc_rd32((uint8_t *)state + off); }
static inline int sane(uint32_t va) { return va >= 0x10000u && va < 0x10000000u; }

static double nm_st0_get(void *state) {
    const uint8_t *s = (const uint8_t *)state; double d;
    memcpy(&d, s + NM_ST0 + NM_STS * ((gc_rd16(s + NM_SW) >> 11) & 7u), 8);
    return d;
}
static void nm_st0_set(void *state, double d) {
    uint8_t *s = (uint8_t *)state;
    memcpy(s + NM_ST0 + NM_STS * ((gc_rd16(s + NM_SW) >> 11) & 7u), &d, 8);
}
static double nm_call_dist(void *state, uint32_t path, uint32_t pos, uint32_t out1, uint32_t out2) {
    uint8_t *s = (uint8_t *)state;
    const uint16_t sw0 = gc_rd16(s + NM_SW);
    const uint32_t args[4] = { path, pos, out1, out2 };
    gc_call(state, NM_DIST, NULL, 4, args);
    const double d = nm_st0_get(state);
    gc_wr16(s + NM_SW, sw0);
    return d;
}

typedef struct { float x, y, z; } nm_v3;
typedef struct { nm_v3 pos, prev; uint8_t prev_action, window; int grace; uint32_t target; nm_v3 tpt; } nm_rs_player;
static struct {
    uint32_t list[2][256]; unsigned n[2]; int cur;
    int last_p;
    nm_rs_player p[2];
} rs = { .last_p = 99 };

static inline int rail_mode(void) { return sa2v_opt.better_rail; }
static inline int rail_bumper(void) { const int m = rail_mode(); return m == 1 || m == 3; }

float sa2v_nm_rail_delta(float len) {
    const float lin = -800.0f * len + 12288.0f;
    float x = lin;
    if (len > 8.0f) {
        const float a = (float)asin((double)(4.0f / len)) * 10430.378f;
        x = fmaxf(a, lin);
    }
    return x;
}
int sa2v_nm_rail_fix(const float sp0[3], int32_t rot0, int32_t rot1, float x1, float y1, int32_t *rot_new, float *y_new) {
    int m = 0;
    const double len0 = sqrt((double)sp0[0] * sp0[0] + (double)sp0[1] * sp0[1] + (double)sp0[2] * sp0[2]);
    const double stock = 12288.0 - 800.0 * len0;
    const int32_t r_up = (int32_t)((double)rot0 + stock), r_dn = (int32_t)((double)rot0 - stock);
    if (rot1 != rot0 || stock == 0.0) {
        const float dm = sa2v_nm_rail_delta((float)len0);
        int s = 0;
        if (abs(rot1 - r_up) <= 2) s = 1; else if (abs(rot1 - r_dn) <= 2) s = -1;
        if (s) { *rot_new = (int32_t)((double)rot0 + (double)s * (double)dm); m |= 1; }
    }
    const double len2 = sqrt((double)x1 * x1 + (double)sp0[1] * sp0[1] + (double)sp0[2] * sp0[2]);
    const double ys = (double)sp0[1] + (0.44999998807907104 - 0.026000000536441803 * len2);
    if (fabs((double)y1 - ys) <= 1e-4 + 1e-6 * fabs(ys)) {
        const double lc = len2 < 10.0 ? len2 : 10.0;
        *y_new = (float)((double)sp0[1] + (0.44999998807907104 - 0.026000000536441803 * lc));
        m |= 2;
    }
    return m;
}
int32_t sa2v_nm_rail_jump_angle(int32_t rot, float px, float pz, float lastx, float lastz, float tx, float tz) {
    const float th = (float)rot * 9.58738019e-05f;
    const float dx = px - lastx, dz = pz - lastz;
    const float S = (float)sin((double)th), C = (float)cos((double)th);
    const float a1 = S * dx + C * dz, a2 = S * dx + (-(C * dz));
    const float ox = tx - px, oz = tz - pz;
    const float sel = a2 <= a1 ? oz : -oz;
    const float X = sel * S - ox * C;
    return (int32_t)((X > 0.0f ? 0x8000 : 0) + rot - 0x4000);
}

/* Wave 22 rail AABB fast-reject + bumper rail list collection */
void *__real_sub_497cb0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_497cb0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t esp0 = reg(state, GC_ESP);
    const uint32_t obj = rd32(g, esp0 + 4u);
    const uint32_t r = sane(obj) ? rd32(g, obj + 0x40u) : 0u;
    if (__builtin_expect(rail_bumper(), 0)) {
        if (sane(r) && rs.n[rs.cur] <= 0xFFu) rs.list[rs.cur][rs.n[rs.cur]++] = r;
    }
    if (__builtin_expect(sane(r), 1)) {
        const uint8_t att = rd8(g, r + 1u);
        if ((att & 3u) == 0u) {
            const float xmax = rdf(g, r + 0x14u), ymax = rdf(g, r + 0x18u), zmax = rdf(g, r + 0x1Cu);
            const float xmin = rdf(g, r + 0x20u), ymin = rdf(g, r + 0x24u), zmin = rdf(g, r + 0x28u);
            const uint32_t p0 = rd32(g, NM_MAINCO1), p1 = rd32(g, NM_MAINCO1 + 4u);
            int inside = 0;
            if (p0) {
                const float px = rdf(g, p0 + 0x14u), py = rdf(g, p0 + 0x18u), pz = rdf(g, p0 + 0x1Cu);
                if (!(px > xmax || py > ymax || pz > zmax || px < xmin || py < ymin || pz < zmin)) inside = 1;
            }
            if (!inside && p1) {
                const float px = rdf(g, p1 + 0x14u), py = rdf(g, p1 + 0x18u), pz = rdf(g, p1 + 0x1Cu);
                if (!(px > xmax || py > ymax || pz > zmax || px < xmin || py < ymin || pz < zmin)) inside = 1;
            }
            if (__builtin_expect(!inside, 1)) {
                int8_t st = (int8_t)rd8(g, r);
                if (st != 0) {
                    const float t0 = rdf(g, r + 0x30u) * rdf(g, 0x01DE94A4u);
                    const float t1 = rdf(g, r + 0x2Cu) * rdf(g, 0x01DE94A0u);
                    const float t2 = rdf(g, r + 0x34u) * rdf(g, 0x01DE94A8u);
                    const float dot = (t0 + t1) + t2;
                    double thr; memcpy(&thr, g + 0x00905030u, 8u);
                    st = ((double)dot > thr) ? 2 : 1;
                    g[r] = (uint8_t)st;
                }
                if (st == 1 || st == 2) {
                    const float z0 = rdf(g, 0x008AF004u);
                    for (unsigned edi = 0; edi < 2u; edi++) {
                        const uint32_t c = edi ? p1 : p0;
                        if (!c) continue;
                        if (st == 1) {
                            const uint32_t co2 = rd32(g, 0x01DE9600u + 4u * edi);
                            if ((int16_t)rd16(g, co2 + 0x14u) <= 0 && (z0 < rdf(g, co2 + 0x68u))) continue;
                        }
                        uint16_t cd = rd16(g, r + 4u + 2u * edi);
                        cd = ((int16_t)cd < 12) ? (uint16_t)(cd + 1u) : 12u;
                        memcpy(g + r + 4u + 2u * edi, &cd, 2u);
                    }
                }
                gc_wr32((uint8_t *)state + GC_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_497cb0(state, pc, memory);
}

static void rs_search(void *state, uint8_t *g, int p, uint32_t d1, uint32_t co2, float side) {
    const uint32_t esp = reg(state, GC_ESP);
    const int pl = 1 - rs.cur;
    if (!rs.n[pl]) return;
    const float px = rdf(g, d1 + 0x14u), py = rdf(g, d1 + 0x18u), pz = rdf(g, d1 + 0x1Cu);
    const float vx = px - rs.p[p].pos.x, vz = pz - rs.p[p].pos.z;
    const float len = sqrtf(vx * vx + vz * vz);
    if (0.1f > len) return;
    const uint32_t cur_path = rd32(g, co2 + 0xB8u);
    const float dirx = vx / len, dirz = vz / len;
    const uint32_t buf = (esp - 0x130u) & ~0xFu;
    const uint32_t o1 = buf, o2 = buf + 0x10u;
    float best = 200.0f; uint32_t best_path = 0; nm_v3 best_pt = { 0, 0, 0 };
    for (unsigned i = 0; i < rs.n[pl]; i++) {
        const uint32_t r = rs.list[pl][i];
        if (!sane(r) || rd8(g, r) != 1) continue;
        const uint32_t path = rd32(g, r + 0x38u);
        if (!path || path == cur_path) continue;
        nm_call_dist(state, path, d1 + 0x14u, o1, o2);
        const float ox = rdf(g, o1), oy = rdf(g, o1 + 4u), oz = rdf(g, o1 + 8u);
        const float dx = ox - px, dz = oz - pz;
        const float lat = ((dx * (-dirz)) + (dirx * dz)) * side;
        if (!(lat > 8.0f)) continue;
        if (!(best > lat)) continue;
        if (!(100.0f > fabsf(oy - py))) continue;
        if (!(150.0f > fabsf((dx * dirx) + (dz * dirz)))) continue;
        best = lat; best_path = path; best_pt.x = ox; best_pt.y = oy; best_pt.z = oz;
    }
    if (best_path) { rs.p[p].target = best_path; rs.p[p].tpt = best_pt; rs.p[p].window = 3; }
}

static void rs_step(void *state, uint8_t *g, int p, uint32_t d1, uint32_t co2) {
    nm_rs_player *rp = &rs.p[p];
    const uint8_t act = rd8(g, d1);
    const uint16_t status = rd16(g, d1 + 4u);
    if (rail_bumper()) {
        if (rp->window == 0) {
            if (act == NM_ACT_GRIND && (status & 0x6000u) == 0x2000u) {
                const uint32_t press = rd32(g, NM_CONTROLLERS + 0x34u * (uint32_t)p + 0x10u);
                if (press & NM_BTN_L) rs_search(state, g, p, d1, co2, 1.0f);
                else if (press & NM_BTN_R) rs_search(state, g, p, d1, co2, -1.0f);
            }
        } else rp->window--;
    }
    if (act == NM_ACT_GRIND || act == NM_ACT_GRIND2 || (status & 3u)) {
        rp->grace = 0;
        if (rp->window == 0) rp->target = 0;
    } else if (rp->prev_action == NM_ACT_GRIND2 || rp->prev_action == NM_ACT_GRIND) {
        rp->grace = 60;
    } else if (rp->grace > 0) {
        rp->grace--;
        if (rp->grace == 0 && rp->window == 0) rp->target = 0;
    } else if (rp->window == 0) rp->target = 0;
    rp->prev = rp->pos;
    rp->pos.x = rdf(g, d1 + 0x14u); rp->pos.y = rdf(g, d1 + 0x18u); rp->pos.z = rdf(g, d1 + 0x1Cu);
    rp->prev_action = act;
}

void *__real_sub_490e40(void *state, uint32_t pc, void *memory);
static __attribute__((noinline)) void *rs_dist_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t esp = reg(state, GC_ESP);
    const uint32_t ret = rd32(g, esp);
    void *r = __real_sub_490e40(state, pc, memory);
    if (ret != 0x00497FCAu) return r;
    const uint32_t path = rd32(g, esp + 4u), pos = rd32(g, esp + 8u), out1 = rd32(g, esp + 0xCu), out2 = rd32(g, esp + 0x10u);
    const uint32_t c0 = rd32(g, NM_MAINCO1), c1 = rd32(g, NM_MAINCO1 + 4u);
    int p = -1;
    if (c1 && pos == c1 + 0x14u) p = 1; else if (c0 && pos == c0 + 0x14u) p = 0;
    if (p < 0 || rs.p[p].grace <= 0) return r;
    double best = nm_st0_get(state);
    nm_v3 last = rs.p[p].pos;
    const float px = rdf(g, pos), py = rdf(g, pos + 4u), pz = rdf(g, pos + 8u);
    if (last.x == px && last.y == py && last.z == pz) last = rs.p[p].prev;
    const float dx = px - last.x, dy = py - last.y, dz = pz - last.z;
    const float len = sqrtf(dz * dz + (dx * dx + dy * dy));
    if (1000.0f > len) {
        int n = (int)(len * 0.5f);
        if (n > 0) {
            if (n > 0x40) n = 0x40;
            const float scale = (float)(n + 1);
            const uint32_t buf = (reg(state, GC_ESP) - 0x130u) & ~0xFu;
            const uint32_t smp = buf, t1 = buf + 0x10u, t2 = buf + 0x20u;
            for (int k = 1; k <= n; k++) {
                const float t = (float)k / scale;
                wrf(g, smp, t * dx + last.x); wrf(g, smp + 4u, t * dy + last.y); wrf(g, smp + 8u, (dz * t) + last.z);
                const double d = nm_call_dist(state, path, smp, t1, t2);
                if (best > d) {
                    memcpy(g + out1, g + t1, 12);
                    memcpy(g + out2, g + t2, 4);
                    best = d;
                }
            }
        }
    }
    const double scaled = best / 2.799999952316284;
    double res = scaled;
    if (path == rs.p[p].target && best < 28.0) res = 0.0;
    nm_st0_set(state, res);
    return r;
}
void *__wrap_sub_490e40(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!rail_mode(), 1)) return __real_sub_490e40(state, pc, memory);
    return rs_dist_on(state, pc, memory);
}

typedef struct {
    int rs_on, forced, p; uint8_t act0; int32_t rot0; float sp0[3]; uint32_t d1, co2;
    uint8_t sv_jump; int32_t sv_ang; uint32_t sv_stroke; int sv_have;
} nm_ctx;

static int rs_special_rail(const uint8_t *g, uint32_t d1) {
    uint32_t v = rd32(g, d1 + 0x2Cu);
    if (!sane(v)) return 0;
    v = rd32(g, v + 0xA4u); if (!sane(v)) return 0;
    v = rd32(g, v + 0x9Cu); if (!sane(v)) return 0;
    v = rd32(g, v + 0x34u); if (!sane(v)) return 0;
    return rd8(g, v + 2u) == 0x14;
}
static void rs_pre(nm_ctx *c, void *state, uint8_t *g) {
    const int p = c->p;
    if (p <= rs.last_p) { rs.cur ^= 1; rs.n[rs.cur] = 0; }
    rs.last_p = p;
    rs_step(state, g, p, c->d1, c->co2);
    c->rs_on = 1; c->act0 = rd8(g, c->d1); c->rot0 = (int32_t)rd32(g, c->d1 + 0xCu);
    for (int i = 0; i < 3; i++) c->sp0[i] = rdf(g, c->co2 + 0x64u + 4u * (uint32_t)i);
    const uint16_t status = rd16(g, c->d1 + 4u);
    if (c->act0 != NM_ACT_GRIND || (status & 0x6000u) != 0x2000u) return;
    const uint32_t ang = NM_INPUT_G + 8u * (uint32_t)p;
    if (rs.p[p].window && rail_bumper() && !rs_special_rail(g, c->d1)) {
        c->sv_jump = g[NM_JUMP_PRESSED + (uint32_t)p]; c->sv_ang = (int32_t)rd32(g, ang); c->sv_stroke = rd32(g, ang + 4u); c->sv_have = 1;
        g[NM_JUMP_PRESSED + (uint32_t)p] = 1;
        const int32_t a = sa2v_nm_rail_jump_angle(c->rot0, rdf(g, c->d1 + 0x14u), rdf(g, c->d1 + 0x1Cu), rs.p[p].pos.x, rs.p[p].pos.z,
                                                  rs.p[p].tpt.x, rs.p[p].tpt.z);
        gc_wr32(g + ang, (uint32_t)a); wrf(g, ang + 4u, 1.0f);
        c->forced = 1;
    } else if (rail_mode() == 3) {
        c->sv_jump = g[NM_JUMP_PRESSED + (uint32_t)p]; c->sv_ang = (int32_t)rd32(g, ang); c->sv_stroke = rd32(g, ang + 4u); c->sv_have = 1;
        wrf(g, ang + 4u, 0.0f);
    }
}
static void rs_post(nm_ctx *c, uint8_t *g) {
    const int p = c->p;
    if (c->sv_have) {
        const uint32_t ang = NM_INPUT_G + 8u * (uint32_t)p;
        g[NM_JUMP_PRESSED + (uint32_t)p] = c->sv_jump; gc_wr32(g + ang, (uint32_t)c->sv_ang); gc_wr32(g + ang + 4u, c->sv_stroke);
    }
    const uint8_t act1 = rd8(g, c->d1);
    if (c->forced && act1 != NM_ACT_GRIND) rs.p[p].window = 0;
    if (c->act0 == NM_ACT_GRIND && act1 == 0x0A) {
        int32_t rn = 0; float yn = 0.0f;
        const int m = sa2v_nm_rail_fix(c->sp0, c->rot0, (int32_t)rd32(g, c->d1 + 0xCu), rdf(g, c->co2 + 0x64u), rdf(g, c->co2 + 0x68u), &rn, &yn);
        if (m & 1) gc_wr32(g + c->d1 + 0xCu, (uint32_t)rn);
        if (m & 2) wrf(g, c->co2 + 0x68u, yn);
    }
}

void *sa2v_nm_719920(void *state, uint32_t pc, void *memory, sa2v_nm_fn inner) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t esp = reg(state, GC_ESP), d1 = rd32(g, esp + 4u), co2 = rd32(g, esp + 0xCu);
    nm_ctx c; memset(&c, 0, sizeof c);
    if (sane(d1) && sane(co2)) {
        const int p = (int8_t)rd8(g, co2);
        if (p >= 0 && p <= 1) {
            c.p = p; c.d1 = d1; c.co2 = co2;
            if (rail_mode()) rs_pre(&c, state, g);
        }
    }
    void *r = inner(state, pc, memory);
    g = (uint8_t *)r;
    if (c.rs_on) rs_post(&c, g);
    return r;
}

void *__real_sub_719920(void *state, uint32_t pc, void *memory);
void *__wrap_sub_719920(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!rail_mode(), 1)) return __real_sub_719920(state, pc, memory);
    return sa2v_nm_719920(state, pc, memory, __real_sub_719920);
}

#ifdef SA2V_NM_TESTHOOKS
void sa2v_nm_test_reset(void) { memset(&rs, 0, sizeof rs); rs.last_p = 99; }
#endif

void sa2v_nmtoggles_init(void (*log)(const char *line)) {
    nm_log = log;
    if (!sa2v_opt.better_rail) return;
    static const char *const rn[4] = { "off", "default+bumper (L / R)", "default only", "bumper only (L / R)" };
    char msg[128];
    snprintf(msg, sizeof msg, "[railswitch] mode=%s", rn[sa2v_opt.better_rail & 3]);
    nmlog(msg);
}
