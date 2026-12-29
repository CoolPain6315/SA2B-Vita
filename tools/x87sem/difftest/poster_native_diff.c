/* City Escape poster chain, native vs translated, on the host AND on the Vita (poc/difftest-vita-native).
 *
 * Part 1 = logic_native_diff.c unchanged (included below): the 24 natives of runtime/native/sa2v_native_logic.c
 * (0x427470 njTranslate, 0x4275B0 njRotateY with the inline njSin/njCos, 0x426BF0 / 0x424FB0 transposes, 0x424350 matrix
 * upload, 0x41BE30 UP flush, ...) against the translated guest objects on random inputs at PC24 / PC53.
 * Part 2 (this file): the poster display 0x5EB7F0 (translated on both sides; it has no native) run twice per case:
 *   side 0  sub_5eb7f0: every callee translated (0x427470, 0x4275B0, 0x41FDE0 -> 0x426BF0 -> 0x424350 -> 0x424FB0/0x424FF0)
 *   side 1  dsp_5eb7f0: the same object with its callees renamed to the natives (nat_427470, nat_4275b0, nat_41fde0 =
 *           the translated 0x41FDE0 whose callees are nat_426bf0 / nat_424350), i.e. the chain the Vita game runs.
 * Inputs: the SET records of the user's posters (519/752 Chaos Cola rotY 0, 7/550 Chao in Space rotY 90 deg), a camera
 * view matrix on the Ninja matrix stack, angle variants (0, 45, 90, 180, 270 deg, odd BAMS with a fraction), both
 * sub-type branches, then random cases. Compared between the sides: the matrix stack, the renderer copy (+328h), the
 * 0x1AF1160 slot, the whole guest stack frame area, and the log of every callee the chain reaches (registers, 8 stack
 * dwords, a hash of 40h bytes behind each stack pointer argument = the 4x4 uploaded as c0-c3). Each side's result is
 * also checked against a double-precision reference M = V * T(pos) * Ry(rot) (tolerance: PC24 rounding + the float sine
 * table), and printed: the 3x4 stack top, the 16 floats handed to the renderer (c0-c3) and the 4 vertices handed to
 * 0x781370 (x y z u v colour, 24 bytes each) as hex + decimal, so a Vita log is diffed against the host log line by
 * line (tools/x87sem/difftest/poster_native_diff.sh host; poc/difftest-vita-native/build.sh Vita).
 *
 * Fakes (logged, cdecl): 0x41B1F0 (logic's), 0x429170 / 0x4293B0 / 0x4292E0 render state, 0x781370 (the UP staging
 * draw: eax = 4 vertices, ecx = 4); the renderer method [0x1A557C0]->vtable+F0h = pseudo target 0x00E00130 (pops 3). */
/* Output goes through these handles (the Vita wrapper points them at files, unbuffered; NULL = stdout / stderr: on the
 * Vita a freopen'd stdout produced nothing, 2026-10-27). printf / fprintf of the included file are redirected by macro;
 * the poster part's lines also go to diff_poster (ux0:data/sa2vdiff/poster/poster.txt). */
#include <stdio.h>
#include <stdarg.h>
FILE *diff_out, *diff_err, *diff_poster;
static int fprintf_redir(FILE *f, const char *fmt, ...) {
    FILE *t = (f == stdout && diff_out) ? diff_out : (f == stderr && diff_err) ? diff_err : f;
    va_list ap; va_start(ap, fmt); const int r = vfprintf(t, fmt, ap); va_end(ap);
    return r;
}
static void pout(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); vfprintf(diff_out ? diff_out : stdout, fmt, ap); va_end(ap);
    if (diff_poster) { va_start(ap, fmt); vfprintf(diff_poster, fmt, ap); va_end(ap); }
}
#define fprintf(f, ...) fprintf_redir(f, __VA_ARGS__)
#define printf(...) fprintf_redir(stdout, __VA_ARGS__)
#define main logic_main
#include "logic_native_diff.c"
#undef main

#define ALIAS(v) void *nat_##v(void *s, uint32_t pc, void *m) { return native_##v(s, pc, m); }
ALIAS(427470) ALIAS(4275b0) ALIAS(426bf0) ALIAS(424350)
fn_t sub_5eb7f0, dsp_5eb7f0;
FAKE(429170) FAKE(4292e0) FAKE(4293b0) FAKE(781370)

#define P_STACK 0x00820000u     /* the Ninja matrix stack (base [0x267053C], limit [0x2670588], top [0x1A557FC]) */
#define P_OBJ   0x00860000u     /* the task's object: +34h entity, +4Ch colour */
#define P_ENT   0x00860100u     /* entity: +1 sub-type, +0Ch rotY, +14h pos, +20h/+24h half sizes */
#define P_TL    0x00870000u     /* texture list table [0x10919E0] -> entries of 12 bytes -> +8 -> +0Ch -> value */
#define P_G     0x00880000u     /* [0x2670544]: +8, +14h, +20h, +28h written */
#define P_OUT   0x00C00000u     /* [0x1A557BC]: +328h gets the 4x4 */
#define P_E     0x00F00000u     /* ESP at entry: [E] return address, [E+4] the object */
#define P_FRAME 0x400u          /* the chain's frames live in [E-400h, E) */

typedef struct { const char *name; uint32_t x, y, z, w, h; uint32_t rot; } prec;
/* set0013_u.bin records (big-endian floats as read by tools/set/dump_set.py; shown here as the float's bits) */
static const prec recs[4] = {
    {"rec519 Chaos Cola",     0xc4467fcfu, 0xc5c097feu, 0x4613a3f6u, 0x41100000u, 0x41400000u, 0x0000u},
    {"rec752 Chaos Cola",     0xc4467fcfu, 0xc5c177feu, 0x4613a3f6u, 0x41100000u, 0x41400000u, 0x0000u},
    {"rec7 Chao in Space 2",  0xc405ad19u, 0xc5c309f1u, 0x461b8d14u, 0x41980000u, 0x41a80000u, 0x4000u},
    {"rec550 Chao in Space 2", 0xc405ad19u, 0xc5c309f1u, 0x461d6b12u, 0x41980000u, 0x41a80000u, 0x4000u},
};
static float bits_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t f_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* a camera view matrix V (3x4 Ninja rows, translation in column 3): R = Rx(pitch) * Ry(yaw), t = -R * campos */
static void view_matrix(double v[12], double yaw_deg, double pitch_deg, double cx, double cy, double cz) {
    const double a = yaw_deg * 3.14159265358979323846 / 180.0, b = pitch_deg * 3.14159265358979323846 / 180.0;
    const double ry[9] = {cos(a), 0, sin(a), 0, 1, 0, -sin(a), 0, cos(a)};
    const double rx[9] = {1, 0, 0, 0, cos(b), -sin(b), 0, sin(b), cos(b)};
    double r[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { r[3 * i + j] = 0; for (int k = 0; k < 3; k++) r[3 * i + j] += rx[3 * i + k] * ry[3 * k + j]; }
    for (int i = 0; i < 3; i++) { v[4 * i] = r[3 * i]; v[4 * i + 1] = r[3 * i + 1]; v[4 * i + 2] = r[3 * i + 2]; v[4 * i + 3] = -(r[3 * i] * cx + r[3 * i + 1] * cy + r[3 * i + 2] * cz); }
}
/* reference: M = V * T(p) * Ry(rot), the guest's conventions (0x427470: t += R p; 0x4275B0: columns 0/2 mixed by c/s) */
static void reference(const float vf[12], float px, float py, float pz, uint32_t rot, double m[12]) {
    for (int i = 0; i < 12; i++) m[i] = vf[i];
    for (int i = 0; i < 3; i++) m[4 * i + 3] += m[4 * i] * px + m[4 * i + 1] * py + m[4 * i + 2] * pz;
    if (rot) {
        const double a = (double)(int32_t)(rot << 16 >> 16) * (3.14159265358979323846 / 32768.0), c = cos(a), s = sin(a);
        for (int i = 0; i < 3; i++) { const double m0 = m[4 * i], m2 = m[4 * i + 2]; m[4 * i] = m0 * c - m2 * s; m[4 * i + 2] = m0 * s + m2 * c; }
    }
}

static unsigned p_cases, p_side_diff, p_ref_bad[2], p_calls_bad, p_vtx_bad;

static void p_hex(const char *tag, const uint8_t *g, uint32_t a, unsigned n) {
    pout(" %s=", tag);
    for (unsigned i = 0; i < n; i++) { uint32_t u; memcpy(&u, g + a + 4 * i, 4); pout("%s%08x", i ? "," : "", u); }
}
static void p_dec(const char *tag, const uint8_t *g, uint32_t a, unsigned n) {
    pout(" %s=(", tag);
    for (unsigned i = 0; i < n; i++) { float f; memcpy(&f, g + a + 4 * i, 4); pout("%s%.7g", i ? "," : "", (double)f); }
    pout(")");
}
/* where this side's chain left its results: the pushed stack top, the c0-c3 upload pointer, the 0x781370 vertices */
static int p_find(int sd, uint32_t *mat, uint32_t *vtx) {
    *mat = *vtx = 0;
    for (unsigned q = 0; q < nlog[sd]; q++) {
        if (logv[sd][q].va == 0x00E00130u && !*mat) *mat = logv[sd][q].st[3];
        if (logv[sd][q].va == 0x781370u && !*vtx) *vtx = logv[sd][q].r[0];
    }
    return *mat && *vtx;
}
static int p_check_ref(const uint8_t *g, uint32_t top, uint32_t mat, const double ref[12]) {
    int bad = 0;
    for (int i = 0; i < 12; i++) {
        float f; memcpy(&f, g + top + 4 * i, 4);
        const double tol = 1e-5 * fabs(ref[i]) + 1e-2;
        if (!(fabs((double)f - ref[i]) <= tol)) bad |= 1;
    }
    /* c0-c3: rows of M then (0,0,0,1) */
    if (mat && mat < MEM - 0x40) {
        for (int i = 0; i < 16; i++) {
            float f; memcpy(&f, g + mat + 4 * i, 4);
            const double want = i < 12 ? ref[i] : (i == 15 ? 1.0 : 0.0);
            const double tol = 1e-5 * fabs(want) + 1e-2;
            if (!(fabs((double)f - want) <= tol)) bad |= 2;
        }
    } else bad |= 4;
    return bad;
}
static int p_check_vtx(const uint8_t *g, uint32_t vtx, float w, float h, float zc, uint32_t col) {
    if (!vtx || vtx >= MEM - 0x60) return 1;
    const float ex[4][6] = {{-w, -h, zc, 1, 1, 0}, {-w, h, zc, 1, 0, 0}, {w, -h, zc, 0, 1, 0}, {w, h, zc, 0, 0, 0}};
    for (int v = 0; v < 4; v++) for (int k = 0; k < 6; k++) {
        uint32_t u; memcpy(&u, g + vtx + 24 * v + 4 * k, 4);
        if (k == 5) { if (u != col) return 1; }
        else if (u != f_bits(ex[v][k])) return 1;
    }
    return 0;
}

/* one poster case: both sides from the same memory and registers, then compare and print */
static void poster_case(const char *name, const float vf[12], unsigned stackk, uint32_t px, uint32_t py, uint32_t pz,
                        uint32_t w, uint32_t h, uint32_t rot, unsigned subtype, uint32_t col, uint16_t cw, int print) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, P_E); put32(P_E, 0x401000); put32(P_E + 4, P_OBJ);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(P_E - P_FRAME, P_FRAME);                    /* stale frames below the entry ESP */
    fill_random(P_E + 8, 0x40);
    /* the object and its entity */
    fill_random(P_OBJ, 0x100); put32(P_OBJ + 0x34, P_ENT); put32(P_OBJ + 0x4C, col);
    fill_random(P_ENT, 0x40); put8(P_ENT + 1, (uint8_t)subtype); put32(P_ENT + 0xC, rot);
    put32(P_ENT + 0x14, px); put32(P_ENT + 0x18, py); put32(P_ENT + 0x1C, pz); put32(P_ENT + 0x20, w); put32(P_ENT + 0x24, h);
    /* texture list table: [0x10919E0] -> entries of 12 bytes; entry[subtype].+8 -> rec; rec+0Ch -> p; [p] = a texture id */
    fill_random(P_TL, 0x200); put32(0x010919E0u, P_TL);
    put32(P_TL + 12 * subtype + 8, P_TL + 0x100); put32(P_TL + 0x100 + 0xC, P_TL + 0x140); put32(P_TL + 0x140, 0x12345u + subtype);
    put32(0x02670544u, P_G); fill_random(P_G, 0x40);
    /* the matrix stack: V at the current top (stackk slots deep), the push copies it one slot up */
    fill_random(P_STACK, 0x200);
    const uint32_t cur = P_STACK + 0x30 * stackk;
    for (int i = 0; i < 12; i++) putf(cur + 4 * i, vf[i]);
    put32(0x01A557FCu, cur); put32(0x02670588u, P_STACK + 0x180); put32(0x0267053Cu, P_STACK);
    /* the renderer: [0x1A557BC] target object (+328h copy), [0x1A557C0] device whose vtable+F0h is the logged pseudo target */
    put32(0x01A557BCu, P_OUT); fill_random(P_OUT, 0x400);
    put32(0x01A557C0u, DEV); put32(DEV, VT); put32(VT + 0xf0, 0x00E00130u);
    fill_random(0x01AF1160u, 0x40);
    for (int i = 0; i < 16; i++) putf(0x01AF1A50u + 4 * i, (i % 5) == 0 ? 1.0f : 0.0f);   /* 0x424FF0's fallback: identity */
    putf(0x00E9923Cu, -0.5f); putf(0x008AF004u, 0.0f);                                   /* the quad's z, the zero */
    region(P_STACK, 0x200); region(0x01A557FCu, 4); region(P_G, 0x40); region(P_OUT, 0x400); region(0x01AF1160u, 0x40);
    region(P_E - P_FRAME, P_FRAME + 0x10);

    memcpy(s1 + HOST_FPU_CW, &cw, 2);
    memcpy(s2, s1, sizeof s1);
    for (int r = 0; r < nrg; r++) { memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n); }
    nlog[0] = nlog[1] = 0;
    side = 0; sub_5eb7f0(s1, 0x5eb7f0u, g1);
    side = 1; sa2v_cur_fn = 0; dsp_5eb7f0(s2, 0x5eb7f0u, g2);
    fesetround(FE_TONEAREST);
    p_cases++;

    int diff = 0;
    for (int r = 0; r < nrg; r++) if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) diff |= 1;
    const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
    for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff |= 2;
    {
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800) diff |= 4;
    }
    if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) { diff |= 8; p_calls_bad++; }
    if (diff) p_side_diff++;

    double ref[12];
    reference(vf, bits_f(px), bits_f(py), bits_f(pz), rot, ref);
    const uint32_t top = cur + 0x30;
    uint32_t mat[2], vtx[2]; int rb[2], vb[2];
    for (int sd = 0; sd < 2; sd++) {
        const uint8_t *g = sd ? g2 : g1;
        p_find(sd, &mat[sd], &vtx[sd]);
        rb[sd] = p_check_ref(g, top, mat[sd], ref);
        vb[sd] = p_check_vtx(g, vtx[sd], bits_f(w), bits_f(h), -0.5f, col);
        if (rb[sd]) p_ref_bad[sd]++;
        if (vb[sd]) p_vtx_bad++;
    }
    if (print || diff || rb[0] || rb[1] || vb[0] || vb[1]) {
        pout("POSTER %s cw %04x stack %u rot %04x sub %u pos (%.9g,%.9g,%.9g) size %gx%g: %s%s%s%s%s\n", name, cw, stackk, rot, subtype,
               (double)bits_f(px), (double)bits_f(py), (double)bits_f(pz), (double)bits_f(w), (double)bits_f(h),
               diff ? "SIDES DIFFER " : "sides equal ", rb[0] ? "REF-MISMATCH(translated) " : "", rb[1] ? "REF-MISMATCH(native) " : "",
               vb[0] || vb[1] ? "VERTICES-WRONG " : "", diff & 8 ? "(call logs differ) " : "");
        pout("  ref  top=(");
        for (int i = 0; i < 12; i++) pout("%s%.7g", i ? "," : "", ref[i]);
        pout(")\n");
        for (int sd = 0; sd < 2; sd++) {
            const uint8_t *g = sd ? g2 : g1;
            pout("  %s top", sd ? "native    " : "translated"); p_hex("hex", g, top, 12); p_dec("dec", g, top, 12); pout("\n");
            if (mat[sd] && mat[sd] < MEM - 0x40) { pout("  %s c0-3", sd ? "native    " : "translated"); p_hex("hex", g, mat[sd], 16); p_dec("dec", g, mat[sd], 16); pout("\n"); }
            else pout("  %s c0-3: no renderer upload logged\n", sd ? "native    " : "translated");
            if (vtx[sd] && vtx[sd] < MEM - 0x60) { pout("  %s vtx", sd ? "native    " : "translated"); p_hex("hex", g, vtx[sd], 24); p_dec("dec", g, vtx[sd], 24); pout("\n"); }
            else pout("  %s vtx: no 0x781370 call logged\n", sd ? "native    " : "translated");
        }
        if (diff & 1) for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
            if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4); pout("  first memory difference [%08x] translated %08x native %08x\n", rg[r].a + o, a, b); r = nrg; break; }
        if (diff & 2) for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4); if (a != b) pout("  reg%d translated %08x native %08x\n", i, a, b); }
        if (diff & 8) {
            pout("  call logs: %u / %u calls\n", nlog[0], nlog[1]);
            for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; pout("  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->st[3], k->argmem); }
                break;
            }
        }
    }
}

static int poster_main(unsigned random_cases) {
    static const double cams[3][5] = {   /* yaw, pitch, camera position: the passage of the stacked Chaos Cola, then two others */
        {180.0, 11.0, -1100.0, -6180.0, 9375.0}, {-45.0, -5.0, -600.0, -6150.0, 9900.0}, {0.0, 0.0, 0.0, 0.0, 0.0}};
    static const uint32_t angles[7] = {0x0000u, 0x4000u, 0x8000u, 0xC000u, 0x2000u, 0x4001u, 0x3FFFu};
    static const uint16_t cws[2] = {0x007F, 0x027F};
    pout("POSTER display 0x5EB7F0 chain: translated callees (side 0) vs the natives (side 1)\n");
    /* the user's four posters, every camera, both control words, the second sub-type branch now and then */
    for (int c = 0; c < 3; c++) {
        double v[12]; float vf[12];
        view_matrix(v, cams[c][0], cams[c][1], cams[c][2], cams[c][3], cams[c][4]);
        for (int i = 0; i < 12; i++) vf[i] = (float)v[i];
        for (int r = 0; r < 4; r++) for (int k = 0; k < 2; k++) {
            char name[64]; snprintf(name, sizeof name, "%s cam%d", recs[r].name, c);
            poster_case(name, vf, (unsigned)(r % 3), recs[r].x, recs[r].y, recs[r].z, recs[r].w, recs[r].h, recs[r].rot, (r & 1) ? 8 : 0, 0xffd0d0d0u, cws[k], c == 0 && k == 0);
        }
        /* angle variants on record 7's position (90 deg exact table entry, 180, 270, 45, odd BAMS with a fraction) */
        for (unsigned a = 0; a < 7; a++) {
            char name[64]; snprintf(name, sizeof name, "rec7 angle cam%d", c);
            poster_case(name, vf, 1, recs[2].x, recs[2].y, recs[2].z, recs[2].w, recs[2].h, angles[a], 0, 0xffffffffu, 0x007F, c == 0);
        }
    }
    /* random cameras, positions, sizes, angles, stack depths */
    for (unsigned n = 0; n < random_cases; n++) {
        double v[12]; float vf[12];
        view_matrix(v, fr(-180.0f, 180.0f), fr(-60.0f, 60.0f), fr(-12000.0f, 12000.0f), fr(-8000.0f, 1000.0f), fr(-12000.0f, 12000.0f));
        for (int i = 0; i < 12; i++) vf[i] = (float)v[i];
        poster_case("random", vf, rnd() % 4, f_bits(fr(-12000.0f, 12000.0f)), f_bits(fr(-8000.0f, 1000.0f)), f_bits(fr(-12000.0f, 12000.0f)),
                    f_bits(fr(1.0f, 60.0f)), f_bits(fr(1.0f, 60.0f)), rnd() % 3 ? angle() & 0xFFFFu : 0, rnd() % 2 ? 8 : rnd() % 8, rnd32(), cws[n & 1], 0);
    }
    pout("POSTER summary: %u cases; sides differ %u (call logs %u); reference mismatch translated %u, native %u; vertices wrong %u\n",
           p_cases, p_side_diff, p_calls_bad, p_ref_bad[0], p_ref_bad[1], p_vtx_bad);
    pout(p_side_diff || p_ref_bad[0] || p_ref_bad[1] || p_vtx_bad ? "POSTER FAIL\n" : "POSTER PASS\n");
    return p_side_diff || p_ref_bad[0] || p_ref_bad[1] || p_vtx_bad;
}

#ifndef POSTER_MAIN
#define POSTER_MAIN main      /* the Vita wrapper (poc/difftest-vita-native/src/main.c) builds it as poster_diff_main */
#endif
int POSTER_MAIN(int argc, char **argv) {
    const int rc = logic_main(argc, argv);                  /* part 1: the 24 natives on random cases (exit 1 also when a label is unreached) */
    const unsigned n = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    int rp = 1;
    if (g1 && g2) rp = poster_main(n);                      /* part 2: the poster chain (always, whatever part 1 said) */
    else pout("POSTER part skipped: the exe image was not loaded (logic part exit %d)\n", rc);
    pout("logic part %s, poster part %s\n", rc ? "FAIL (see above: differences, or labels unreached with few cases)" : "PASS", rp ? "FAIL" : "PASS");
    return rc || rp;
}
