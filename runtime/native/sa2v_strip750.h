/* sa2v_strip750.h: the entry loop of the native 0x42E750 (sa2v_native_ninja2.c), literal and fast, and the strip_fast switch (chao-disp
 * 2026-11-06). Included by sa2v_native_ninja2.c after its rd32 / wr32 / rd16s / rd16z / stf / x87_quiet / regs definitions, and by
 * tools/stripfast_test.c (host unit test with random data, mutants) which supplies the same definitions. */
#ifndef SA2V_STRIP750_H
#define SA2V_STRIP750_H
/* ---- strip_fast (chao-disp 2026-11-06; run.cfg strip_fast=, default 0): the entry loop of 0x42E750 -------------------------------
 * strip750_ref is the guest's loop (its stores in its order: the buffer base [0x1933EF8], the write offset [0x1933F0C] and the frame cells
 * E-10h / E-0Ch go through guest memory three times an entry). strip750_fast keeps base and offset in locals (as the 0x42E1E0 loop does
 * since 2026-10-27), writes the offset back once and leaves the last py / sv in the two frame cells and the registers as the literal loop
 * does; per entry the reads and writes of the vertex array / list / buffer happen in the literal order, so aliasing between them gives
 * the same bytes. Taken only when the destination range cannot touch the globals [0x1933EF0, +40h) or the frame [E-30h, E+10h) (else the
 * literal loop) and the entry count is non-zero. strip_fast=2: every call runs both from the same state (snapshot / restore) and compares
 * registers, the offset, the frame cells and every byte written (STRIPFAST line, NATLOG on a mismatch); the literal result is kept.
 * Host: SA2V_STRIP_FAST=0/1/2 (ninja2_native_diff.sh compares the fast loop with the translated code under SA2V_STRIP_FAST=1). */
int sa2v_strip_fast;   /* run.cfg strip_fast= / host env SA2V_STRIP_FAST: 0 literal, 1 fast, 2 verify */
static struct { uint64_t fast, ref, verts, vcalls, vbad, vskip, guard_rej; uint32_t logged, fields; } sf_cnt;
static int sf_mut;     /* host mutants (env SA2V_STRIP_MUT): 1 u/v swapped, 2 colour dword from +14h, 3 z not quieted, 4 offset + 4, 5 last py not stored, 6 ESI short, 7 skip first entry's uv */
static void strip750_ref(u8 *g, regs *r, uint32_t E, uint32_t cnt, uint32_t vb, uint32_t skip, float K) {
    do {
        const u8 *e = g + r->esi;
        const uint32_t idx = rd16s(e), u = rd16z(e + 2), v = rd16z(e + 4);
        const uint32_t va = (idx << 5) + vb;
        const u8 *vs = g + va;
        const uint32_t py = x87_quiet(rd32(vs + 4)), pz = x87_quiet(rd32(vs + 8));
        const uint32_t dst = rd32(g + 0x01933EF8u) + rd32(g + 0x01933F0Cu);
        wr32(g + E - 0x10, py); wr32(g + E - 0x0C, pz);
        wr32(g + dst, x87_quiet(rd32(vs))); wr32(g + dst + 4, py); wr32(g + dst + 8, pz);
        uint32_t off = rd32(g + 0x01933F0Cu) + 0x0C;
        r->ebp = rd32(g + 0x01933EF8u);
        wr32(g + 0x01933F0Cu, off);
        wr32(g + off + r->ebp, rd32(vs + 0x18));
        off = rd32(g + 0x01933F0Cu) + 4;
        wr32(g + 0x01933F0Cu, off);
        r->eax = off + rd32(g + 0x01933EF8u);
        int32_t su, sv;
        if (r->ebx) { su = (int16_t)u >> 4; sv = (int16_t)v >> 4; } else { su = (int16_t)u; sv = (int16_t)v; }
        r->edx = (uint32_t)su; r->ecx = (uint32_t)sv;
        wr32(g + E - 0x0C, r->ecx);
        stf(g + r->eax, (float)su * K);
        r->esi += 6 + skip;
        stf(g + r->eax + 4, (float)sv * K);
        r->edi = 1;
        wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + 8);
        cnt -= 1;
    } while (cnt != 0);
}
static void strip750_fast(u8 *g, regs *r, uint32_t E, uint32_t cnt, uint32_t vb, uint32_t skip, float K) {
    const uint32_t base = rd32(g + 0x01933EF8u);
    uint32_t off = rd32(g + 0x01933F0Cu), py = 0, sv_l = 0, su_l = 0, esi = r->esi;
    const uint32_t step = 6 + skip; const int ubits = r->ebx != 0;
    wpf_strip(g, base + off, cnt * 24u, esi, step, vb, cnt);
    for (uint32_t n = cnt; n != 0; n--) {
        const u8 *e = g + esi;
        const uint32_t idx = rd16s(e), u = rd16z(e + 2), v = rd16z(e + 4);
        const u8 *vs = g + ((idx << 5) + vb);
        py = x87_quiet(rd32(vs + 4));
        const uint32_t pz = x87_quiet(rd32(vs + 8));
        u8 *o = g + base + off;
        wr32(o, x87_quiet(rd32(vs))); wr32(o + 4, py); wr32(o + 8, pz);
        wr32(o + 0x0C, rd32(vs + 0x18));
        int32_t su, sv;
        if (ubits) { su = (int16_t)u >> 4; sv = (int16_t)v >> 4; } else { su = (int16_t)u; sv = (int16_t)v; }
        su_l = (uint32_t)su; sv_l = (uint32_t)sv;
        stf(o + 0x10, (float)su * K);
        stf(o + 0x14, (float)sv * K);
#if !defined(__arm__)
        if (sf_mut == 1) { stf(o + 0x10, (float)sv * K); }
        if (sf_mut == 2) { wr32(o + 0x0C, rd32(vs + 0x14)); }
        if (sf_mut == 3) { wr32(o + 8, rd32(vs + 8)); }
        if (sf_mut == 7 && n == cnt) { stf(o + 0x14, 0.0f); }
#endif
        off += 0x18u; esi += step;
    }
#if !defined(__arm__)
    if (sf_mut == 4) off += 4u;
    if (sf_mut == 6) esi -= 2u;
#endif
    wr32(g + E - 0x10, sf_mut == 5 ? 0u : py); wr32(g + E - 0x0C, sv_l);
    r->ebp = base; r->eax = (off - 8u) + base; r->edx = su_l; r->ecx = sv_l; r->edi = 1; r->esi = esi;
    wr32(g + 0x01933F0Cu, off);
}
#define SF_SCR 0x10000u
static u8 sf_pre[SF_SCR], sf_fa[SF_SCR];
#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define SFLOG(...) do { char b_[300]; snprintf(b_, sizeof b_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(b_); } while (0)
#else
#define SFLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif
#if !defined(__arm__)
#include <mach/mach_time.h>
static uint64_t sf_tns[2], sf_tn[2], sf_tv[2];   /* host timing: [0] literal, [1] fast (ns, calls, vertices) */
static inline uint64_t sf_now(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return mach_absolute_time() * tb.numer / tb.denom; }
#endif
void sa2v_stripfast_dump(void (*out)(const char *));
#if !defined(__arm__)
static void sf_out_host(const char *l);
static uint64_t sf_calls;
#endif
static void strip750_loop(u8 *g, regs *r, uint32_t E, uint32_t cnt, uint32_t vb, uint32_t skip, float K) {
    const int mode = sa2v_strip_fast;
#if !defined(__arm__)
    if ((++sf_calls & 0xFFFu) == 0xFFFu) sa2v_stripfast_dump(sf_out_host);   /* the harness leaves with _exit: a periodic line */
    if (mode == 0 && cnt) { const uint64_t t0 = sf_now(); strip750_ref(g, r, E, cnt, vb, skip, K); sf_tns[0] += sf_now() - t0; sf_tn[0]++; sf_tv[0] += cnt; return; }
#endif
    if (mode == 0 || cnt == 0) { strip750_ref(g, r, E, cnt, vb, skip, K); return; }
    const uint32_t base = rd32(g + 0x01933EF8u), off0 = rd32(g + 0x01933F0Cu);
    const uint64_t bytes = (uint64_t)cnt * 24u, dst0 = (uint64_t)base + off0;
    const uint32_t d = (uint32_t)dst0;
    if (!base || bytes > 0x1000000u || dst0 + bytes < dst0 ||
        !(dst0 + bytes <= 0x1933EF0u || dst0 >= 0x1933F30u) || !(dst0 + bytes <= (uint64_t)(E - 0x30u) || dst0 >= (uint64_t)E + 0x10u)) {
        sf_cnt.guard_rej++; strip750_ref(g, r, E, cnt, vb, skip, K); return;
    }
    if (mode == 1) {
        sf_cnt.fast++; sf_cnt.verts += cnt;
#if !defined(__arm__)
        const uint64_t t0 = sf_now(); strip750_fast(g, r, E, cnt, vb, skip, K); sf_tns[1] += sf_now() - t0; sf_tn[1]++; sf_tv[1] += cnt; return;
#else
        strip750_fast(g, r, E, cnt, vb, skip, K); return;
#endif
    }
    /* verify: fast from the snapshot, record, restore, literal, compare */
    if (bytes > SF_SCR) { sf_cnt.vskip++; strip750_ref(g, r, E, cnt, vb, skip, K); return; }
    const regs r0 = *r; regs rf, rr;
    const uint32_t c0 = rd32(g + E - 0x10), c1 = rd32(g + E - 0x0C);
    memcpy(sf_pre, g + d, (size_t)bytes);
    rf = r0; strip750_fast(g, &rf, E, cnt, vb, skip, K);
    const uint32_t off_f = rd32(g + 0x01933F0Cu), cf0 = rd32(g + E - 0x10), cf1 = rd32(g + E - 0x0C);
    memcpy(sf_fa, g + d, (size_t)bytes);
    memcpy(g + d, sf_pre, (size_t)bytes); wr32(g + 0x01933F0Cu, off0); wr32(g + E - 0x10, c0); wr32(g + E - 0x0C, c1);
    rr = r0; strip750_ref(g, &rr, E, cnt, vb, skip, K);
    int bad = 0; unsigned f = 0;
    if (rr.esi != rf.esi) { bad = 1; f |= 1; } if (rr.edi != rf.edi) { bad = 1; f |= 2; } if (rr.ebp != rf.ebp) { bad = 1; f |= 4; }
    if (rr.eax != rf.eax) { bad = 1; f |= 8; } if (rr.ecx != rf.ecx) { bad = 1; f |= 16; } if (rr.edx != rf.edx) { bad = 1; f |= 32; }
    if (rd32(g + 0x01933F0Cu) != off_f) { bad = 1; f |= 64; }
    if (rd32(g + E - 0x10) != cf0 || rd32(g + E - 0x0C) != cf1) { bad = 1; f |= 128; }
    if (memcmp(sf_fa, g + d, (size_t)bytes)) { bad = 1; f |= 256; }
    sf_cnt.vcalls++; sf_cnt.verts += cnt; sf_cnt.vbad += (uint64_t)bad; sf_cnt.fields |= f;
    if (bad && sf_cnt.logged < 8) { sf_cnt.logged++; SFLOG("STRIPFAST MISMATCH fields 0x%x cnt %u (call %llu)", f, (unsigned)cnt, (unsigned long long)sf_cnt.vcalls); }
    *r = rr;
}
void sa2v_stripfast_dump(void (*out)(const char *)) {
#if !defined(__arm__)
    if (sf_tn[0] || sf_tn[1]) { char t[300]; snprintf(t, sizeof t, "STRIPFAST host timing: literal %llu loops %.2f us/loop %.1f ns/vertex | fast %llu loops %.2f us/loop %.1f ns/vertex",
        (unsigned long long)sf_tn[0], sf_tn[0] ? sf_tns[0] / 1000.0 / sf_tn[0] : 0.0, sf_tv[0] ? (double)sf_tns[0] / sf_tv[0] : 0.0,
        (unsigned long long)sf_tn[1], sf_tn[1] ? sf_tns[1] / 1000.0 / sf_tn[1] : 0.0, sf_tv[1] ? (double)sf_tns[1] / sf_tv[1] : 0.0); out(t); }
#endif
    if (!sa2v_strip_fast && !sf_cnt.fast && !sf_cnt.vcalls) return;
    char b[300];
    snprintf(b, sizeof b, "STRIPFAST mode %d fast %llu vertices %llu guard_rej %llu | verify %llu mism %llu skip %llu fields 0x%x",
             sa2v_strip_fast, (unsigned long long)sf_cnt.fast, (unsigned long long)sf_cnt.verts, (unsigned long long)sf_cnt.guard_rej,
             (unsigned long long)sf_cnt.vcalls, (unsigned long long)sf_cnt.vbad, (unsigned long long)sf_cnt.vskip, (unsigned)sf_cnt.fields);
    out(b);
}
#if !defined(__arm__)
#include <stdlib.h>
#include <stdio.h>
static void sf_out_host(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((constructor)) static void sf_env(void) {
    const char *e = getenv("SA2V_STRIP_FAST"); if (e) sa2v_strip_fast = atoi(e);
    e = getenv("SA2V_STRIP_MUT"); if (e) sf_mut = atoi(e);
}
__attribute__((destructor)) static void sf_dtor(void) { sa2v_stripfast_dump(sf_out_host); }
#endif
#endif
