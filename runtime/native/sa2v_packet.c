/* sa2v_packet.c: Phase 2 Stage 2a compiled mesh-set packets for the native GC-model draw 0x42BED0 (helper H-A,
 * 2026-10-28). Contract: runtime/native/sa2v_packet.h, docs/PHASE2_2A_CONTRACT.md; design, evidence and integration:
 * work/phase2/ha/RESULT.md; the census that shaped it: work/phase2/ha/CENSUS.md.
 *
 * Switch: chunkdraw bit CDW_PACKET (65536 until the header's value is decided: HEADER_PROPOSALS.md P1) on top of
 * CDW_GC. sub_42bed0 (sa2v_chunkdraw.c) tests it once per model and calls sa2v_pkt_42bed0 below, which is the SAME
 * 0x42BED0 body: this file compiles sa2v_chunkdraw.c a second time (#include, -DCDW_CAPTURE) with recording guest
 * accessors and two hooks in the mesh-set loop:
 *   - at the start of a set (CDW_PK_SET_BEGIN): a packet of this set whose every check holds is replayed (its guest
 *     writes, COM calls and node stamp in program order, then its exit registers) and the loop moves to the next set;
 *   - otherwise the set runs through the unchanged COM path with the recorder on, and at its end (CDW_PK_SET_END) the
 *     record becomes the set's new packet (or a refused stub, retried after 120 frames).
 * The checks (all on every use, any mismatch = the COM path in the same call): V1 front-end res_gen (a destroy of any
 * resource kind), V2 the converted-list map epoch (0x41C150 clear: the node words the host table holds), V5 the bound
 * render targets, V6 the bound shaders, the frame base and entry registers, the x87 control word when read, and every
 * input word of the record (state-list entries and the state cache words, the handlers' globals and tables, the texture
 * chain, the device wrapper's caches and vtable, the node's elements as the hit path read them).
 *
 * What the record cannot see, and why that is exact: host-side caches the native consults (memo, node / key tables, the
 * texture prefetch table, com_fast's slot cache, bit 4096's id cache) are exact caches of guest memory or front-end
 * state (sa2v_chunkdraw.c and tools/chunkdraw/README.md 11-20 give each one's proof); the node table's words are covered
 * by V2. The run-time bits that make the native depend on front-end state are masked here: CDW_CSKIP (512, reads the
 * front end's constants), CDW_PREF / CDW_TEXPF (32 / 16384, prefetch reads only), CDW_DLNAT (32768, the cache-miss path:
 * guest callees, never packeted anyway). Anything the record cannot replay refuses the set (P5): a guest callee, a COM
 * method other than the eight state / draw methods, a merged-buffer build, a failed call, an overflow.
 */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_packet_engine.h"

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;

/* ---------------------------------------------------------------------------------------- the recording accessors */
static pk_cap pk_c;
static int pk_whole;   /* ce60-mbake: a whole-call record (sa2v_pkt_whole_42bed0) is running: no packets, no per-set capture */
static void pk_cap_com(u8 *g, uint32_t self, uint32_t vo, uint32_t ret, uint32_t esp, const uint32_t *a, unsigned n);
static int pk_set_begin(u8 *s, u8 *g, void *r, uint32_t fb, uint32_t ms, int pass);
static void pk_set_end(u8 *s, u8 *g, void *r);
#define PK_ON(p) (pk_c.on && pkc_is_guest(&pk_c, (const uint8_t *)(p)))
#define PK_A(p) ((uint32_t)((const uint8_t *)(p) - pk_c.g))
#if defined(CDW_CAPTURE_HOSTRT)
/* host harness only: SA2V_PKT_TRACE=ADDR prints who reads that guest dword while a set is recorded (once per call site) */
#include <execinfo.h>
static uint32_t pk_trace_addr;
static void pk_trace(const u8 *p) {
    if (PK_A(p) >> 2 != pk_trace_addr >> 2) return;
    static void *seen[64]; static int ns;
    void *bt[4]; const int n = backtrace(bt, 4); if (n < 2) return;
    for (int i = 0; i < ns; i++) if (seen[i] == bt[1]) return;
    if (ns < 64) seen[ns++] = bt[1];
    extern void sa2v_pkt_42bed0(u8 *, u8 *);
    for (int i = 1; i < n; i++) fprintf(stderr, "CHUNKDRAW PKT TRACE read of %08x: frame %d rel %lx\n", PK_A(p), i, (long)((char *)bt[i] - (char *)(void *)sa2v_pkt_42bed0));
}
#define PK_TRACE(p) do { if (pk_trace_addr) pk_trace(p); } while (0)
#else
#define PK_TRACE(p) do { } while (0)
#endif
static inline uint32_t rd32(const u8 *p) { const uint32_t v = *(const u32u *)p; if (PK_ON(p)) { PK_TRACE(p); pkc_read(&pk_c, PK_A(p), 4, v); } return v; }
static inline uint32_t rd16(const u8 *p) { const uint32_t v = *(const u16u *)p; if (PK_ON(p)) pkc_read(&pk_c, PK_A(p), 2, v); return v; }
static inline uint8_t rd8(const u8 *p) { const uint8_t v = *p; if (PK_ON(p)) pkc_read(&pk_c, PK_A(p), 1, v); return v; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; if (PK_ON(p)) pkc_write(&pk_c, PK_A(p), 4, v); }
static inline void wr8(u8 *p, uint8_t v) { *p = v; if (PK_ON(p)) pkc_write(&pk_c, PK_A(p), 1, v); }
static inline uint32_t pk_rd32_raw(const u8 *p) { return *(const u32u *)p; }
/* sa2v_chunkdraw_amb.h's accessors (CDWA_ACCESSORS: the header then defines none) */
#define CDWA_ACCESSORS 1
static inline uint32_t cdwa_rd32(const uint8_t *p) { return rd32(p); }
static inline void cdwa_wr32(uint8_t *p, uint32_t v) { wr32(p, v); }
static inline double cdwa_ldd(const uint8_t *p) { const uint32_t lo = rd32(p), hi = rd32(p + 4); uint64_t b = (uint64_t)hi << 32 | lo; double d; memcpy(&d, &b, 8); return d; }
static inline float cdwa_ldf(const uint8_t *p) { const uint32_t b = rd32(p); float f; memcpy(&f, &b, 4); return f; }
static inline void cdwa_stf(uint8_t *p, float v) { uint32_t b; memcpy(&b, &v, 4); wr32(p, b); }
static inline uint8_t cdwa_rd8(const uint8_t *p) { return rd8(p); }
static inline void cdwa_wr8(uint8_t *p, uint8_t v) { wr8(p, v); }

/* the hooks sa2v_chunkdraw.c leaves empty in its own build */
#define CDW_CAPTURE 1
#define CDW_CAP_COM(g, self, vo, ret, esp, a, n) do { if (pk_c.on) pk_cap_com(g, self, vo, ret, esp, a, n); } while (0)
#define CDW_CAP_COM_END(r) do { if (pk_c.on) { pk_c.in_com = 0; if ((r)->eax != 0u) pkc_refuse(&pk_c, PKR_FAILED); } } while (0)
#define CDW_CAP_GUEST() do { if (pk_c.on && !pk_c.in_com) pkc_refuse(&pk_c, PKR_GUEST); } while (0)
uint32_t sa2v_pkt_guest_va;   /* ce60-mbake diagnostics: the guest callee that refused the last record */
#define CDW_CAP_GUEST_VA(va) do { if (pk_c.on && !pk_c.in_com && pk_c.refused == PKR_GUEST && !sa2v_pkt_guest_va) sa2v_pkt_guest_va = (va); } while (0)
#define CDW_CAP_REFUSE(why) do { if (pk_c.on) pkc_refuse(&pk_c, (why)); } while (0)
#define CDW_CAP_CW(cw) do { if (pk_c.on && !pk_c.has_cw) { pk_c.has_cw = 1; pk_c.cw = (cw); } } while (0)
uint32_t sa2v_pkt_nd_n[4];   /* ce60-mbake diagnostics: node entries recorded, open (refused), overflow, hook calls */
static void pk_cap_nd(uint32_t i, uint32_t sig, int open) {
    sa2v_pkt_nd_n[3]++; if (open) sa2v_pkt_nd_n[1]++;   /* a held node-table entry gave this call's draws: an input of the whole-call record */
    if (open) { pkc_refuse(&pk_c, PKR_MERGE); return; }        /* (its merged buffer is not decided yet: built later, maybe this frame) */
    for (uint32_t k = 0; k < pk_c.nnd; k++) if (pk_c.nd_i[k] == i) { pk_c.nd_sig[k] = sig; return; }
    if (pk_c.nnd >= PK_ND_MAX) { sa2v_pkt_nd_n[2]++; pkc_refuse(&pk_c, PKR_OVERFLOW); return; }
    pk_c.nd_i[pk_c.nnd] = i; pk_c.nd_sig[pk_c.nnd] = sig; pk_c.nnd++; sa2v_pkt_nd_n[0]++;
}
#define CDW_CAP_ND(nd, open) do { if (pk_c.on && pk_whole) pk_cap_nd((uint32_t)((nd) - cdw_nd), cdw_nd_sig(nd), (open)); } while (0)
#define CDW_STAMP(g, node) do { uint32_t fc_; memcpy(&fc_, (g) + CDW_FRAME_COUNTER, 4); memcpy((g) + (node) + 0x2Cu, &fc_, 4); \
                                if (pk_c.on) pkc_stamp(&pk_c, (node) + 0x2Cu); } while (0)
#define CDW_PK_SET_BEGIN(s, g, r, fb, ms, pass) if (pk_set_begin((s), (g), (r), (fb), (ms), (pass))) continue
#define CDW_PK_SET_END(s, g, r) pk_set_end((s), (g), (r))
#define CDW_GLOBAL extern
#define CDW_COPY32(g, dst, src) do { uint32_t cv_; memcpy(&cv_, (g) + (src), 4); memcpy((g) + (dst), &cv_, 4); \
                                     if (pk_c.on) pkc_copy(&pk_c, (dst), (src), cv_); } while (0)
#define CDW_RDX32(p, dead) ((dead) ? pk_rd32_raw(p) : rd32(p))
/* the switches as the packet build sees them (see the top comment) */
extern int sa2v_chunkdraw_mode;
static inline int pk_mode_real(void) { return sa2v_chunkdraw_mode; }
int cdwc_mode;
#define sa2v_chunkdraw_mode cdwc_mode

#include "sa2v_chunkdraw.c"

#undef sa2v_chunkdraw_mode
#define PK_MASKED (CDW_PREF | CDW_CSKIP | CDW_TEXPF | CDW_DLNAT | CDW_PACKET)

/* ---------------------------------------------------------------------------------------------- state and stats */
sa2v_pkt_stats sa2v_pkt_stats_g;
int sa2v_pkt_check;                     /* research / diagnostic: a valid packet is NOT used; the set runs the COM path
                                         * recorded and the record is compared with the packet (coherence_checks / _bad) */
uint32_t sa2v_pkt_arena_kb = 4096;      /* packet memory (main-thread heap, allocated at the first use) */
static pk_store pk_s;
/* The arena lives outside the C heap on the Vita: newlib's heap is 4 MB in total (main.c _newlib_heap_size_user), so a
 * 4 MB malloc always failed there (Vita 2a run 2026-10-28 14:10: arena 0/0 KB, 454k sets refused, 4.7 fps). A user
 * memory block from the ~14 MB of free user memory instead. */
static int pk_arena_failed;
#if defined(__arm__)
#include <psp2/kernel/sysmem.h>
static uint8_t *pk_arena_alloc(uint32_t bytes) {
    SceUID b = sceKernelAllocMemBlock("sa2v_pkt_arena", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, NULL);
    void *p = NULL;
    if (b < 0 || sceKernelGetMemBlockBase(b, &p) < 0) return NULL;
    return (uint8_t *)p;
}
#else
static uint8_t *pk_arena_alloc(uint32_t bytes) { return (uint8_t *)malloc(bytes); }
#endif
static void sa2v_chunkdraw_mode_real_clear(int bits) { extern int sa2v_chunkdraw_mode; sa2v_chunkdraw_mode &= ~bits; }
static uint32_t pk_num;
static struct { uint32_t ms, frame, n; } pk_occ[4096];   /* occurrences of a mesh set in the current frame (direct-mapped by address) */
static struct { uint32_t dse_dropped, v6_moved, refused[PKR_N], refused_skip, replays, ops, inputs, calls, draws, slow_calls; uint64_t in_words, op_words; } pk_x;
static struct { pk *failed; int why; uint32_t key, fb, res_gen, map_epoch, shader_gen, rt_key; uint32_t rin[7]; pk *check; } pk_b;   /* the set being recorded */

static sa2v_rt *pk_rt(void) { return cdw_rt_of(); }
#if defined(CDW_CAPTURE_HOSTRT) && defined(PKT_TIMERS)   /* host harness: where the packet path's time goes (thread CPU ns) */
#include <time.h>
static uint64_t pk_ns[4], pk_t0; static uint32_t pk_nn[4];   /* 0 validate (hits + misses), 1 replay, 2 recorded sets, 3 stub sets */
static inline uint64_t pk_now(void) { return clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID); }
#define PKT_T0() (pk_t0 = pk_now())
#define PKT_T(k) do { const uint64_t n_ = pk_now(); pk_ns[k] += n_ - pk_t0; pk_nn[k]++; pk_t0 = n_; } while (0)
static int pk_stub_run; static uint64_t pk_stub_t0;
#else
#define PKT_T0() do { } while (0)
#define PKT_T(k) do { } while (0)
#endif
/* diagnostics of V3 rebuilds: which input address failed (the 16 most frequent), for the report */
static struct { uint32_t a, n, was, now, idx; } pk_fail[16];
static void pk_fail_note(uint32_t a, int n, uint32_t was, uint32_t now, int idx) {
    for (int k = 0; k < 16; k++) { if (pk_fail[k].a == a && pk_fail[k].n) { pk_fail[k].n++; pk_fail[k].was = was; pk_fail[k].now = now; return; }
                                   if (!pk_fail[k].n) { pk_fail[k].a = a; pk_fail[k].n = 1; pk_fail[k].was = was; pk_fail[k].now = now; pk_fail[k].idx = (uint32_t)idx; (void)n; return; } }
}
static inline uint32_t pk_frame(const u8 *g) { uint32_t f; memcpy(&f, g + CDW_FRAME_COUNTER, 4); return f; }
static inline uint32_t pk_shader_gen(const sa2v_d3d9 *d) { return d->st.vs ^ (d->st.ps << 16); }
static inline uint32_t pk_rt_key(const sa2v_d3d9 *d) { return d->rt_epoch; }   /* V5: the targets' identity (P-C1) */
static void pk_regs_out(const regs *r, uint32_t *w) { w[0] = r->eax; w[1] = r->ecx; w[2] = r->edx; w[3] = r->ebx; w[4] = r->ebp; w[5] = r->esi; w[6] = r->edi; }
static void pk_regs_in(regs *r, const uint32_t *w) { r->eax = w[0]; r->ecx = w[1]; r->edx = w[2]; r->ebx = w[3]; r->ebp = w[4]; r->esi = w[5]; r->edi = w[6]; }

/* 0 = every check holds, else the validity field that failed (1..7 as sa2v_pkt_stats.rebuilt[]: 3 = an input word,
 * 7 = entry registers / frame base / control word) */
static int pk_valid(const pk *p, const u8 *g, const u8 *s, const regs *r, sa2v_d3d9 *d, uint32_t fb) {
    if (p->v.res_gen != d->res_gen) return 1;
    if (p->v.map_epoch != cdw_map_epoch) return 2;
    /* V6 (bound shaders) is NOT a reason to rebuild: the set never sets a shader (its calls are the eight state / draw
     * methods), so its replay does not depend on them, and the backend's slot key holds vs / ps itself (H-B). Counted
     * only (HEADER_PROPOSALS.md P4): with it as a rebuild reason 30 % of the uses rebuilt (host, City Escape). */
    if (p->v.shader_gen != pk_shader_gen(d)) pk_x.v6_moved++;
    if (p->v.rt_epoch != pk_rt_key(d)) return 5;
    uint32_t w[7]; pk_regs_out(r, w);
    if (p->fb != fb || memcmp(w, p->rin, sizeof w)) return 7;
    if (p->has_cw) { uint16_t cw; memcpy(&cw, s + N_CW, 2); if (cw != p->cw) return 7; }
    const int i = pk_inputs_check(g, p->in, p->nin);
    if (i < 0) return 0;
    pk_fail_note(p->in[i].a & PK_ADDR_MASK, (int)(p->in[i].a >> 28), p->in[i].v, pk_rdn(g, p->in[i].a & PK_ADDR_MASK, p->in[i].a >> 28), i);
    return 3;
}

/* ------------------------------------------------------------------------------------------------- the record */
static void pk_cap_com(u8 *g, uint32_t self, uint32_t vo, uint32_t ret, uint32_t esp, const uint32_t *a, unsigned n) {
    pk_c.in_com = 1;
    if (pk_c.refused) return;
    unsigned want;
    switch (vo) {
    case 0xE4u: want = 2; break;     /* SetRenderState */
    case 0x114u: want = 3; break;    /* SetSamplerState */
    case 0x104u: want = 2; break;    /* SetTexture */
    case 0x190u: want = 4; break;    /* SetStreamSource */
    case 0x15Cu: want = 1; break;    /* SetVertexDeclaration */
    case 0x178u: case 0x1B4u: want = 3; break;   /* Set{Vertex,Pixel}ShaderConstantF */
    case 0x144u: want = 3; break;    /* DrawPrimitive */
    default: want = 0; break;
    }
    if (!want || n != want || pk_c.ncalls >= PK_MAXCALLS) { pkc_refuse(&pk_c, want ? PKR_OVERFLOW : PKR_METHOD); return; }
    /* Set*ShaderConstantF: the bytes the front end reads at the call are NOT inputs. The replay issues the same call at
     * the same point of the op list, so the front end reads the same address with every byte this run wrote already
     * replayed and every other byte live, exactly as the COM path would at that use (matrix rows, light colours and the
     * unset lanes of one-register uploads change per frame without changing the run: they are FRAME / DRAW lanes in
     * the contract's terms, re-read on every use). Only a handler's own read of them (control flow) makes them inputs. */
    if ((vo == 0x178u || vo == 0x1B4u) && a[2] > 32u) { pkc_refuse(&pk_c, PKR_OVERFLOW); return; }
    sa2v_rt *rt = pk_rt();
    sa2v_com *cm = rt ? (sa2v_com *)rt->com : NULL;
    if (!cm) { pkc_refuse(&pk_c, PKR_NORT); return; }
    const uint32_t target = rd32(g + rd32(g + self) + vo), idx = target - SA2V_COM_BASE;   /* the vtable entry: an input */
    if (idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u))) { pkc_refuse(&pk_c, PKR_METHOD); return; }
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS, slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
    const struct sa2v_com_fast *f = &cm->fast[type][slot];
    const uint32_t off = self - cm->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
    if (!f->fn || f->argoff != 8u || f->argc != n || f->ret64 || (off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= cm->nobjs
        || !cm->objs[oi].live || cm->objs[oi].type != type || rd32(g + self + 4u) != SA2V_COM_TAG) { pkc_refuse(&pk_c, PKR_METHOD); return; }
    pk_call *c = &pk_c.calls[pk_c.ncalls];
    memset(c, 0, sizeof *c);
    c->vo = vo; c->self = self; c->ret = ret; c->esp = esp; c->target = target; c->oi = oi; c->n = (uint8_t)n;
    c->type = (uint8_t)type; c->slot = (uint8_t)slot; c->unlocked = f->unlocked;
    for (unsigned i = 0; i < n; i++) c->a[i] = a[i];
    pkc_add_op(&pk_c, (uint32_t)PK_CALL << 28, pk_c.ncalls);
    pk_c.ncalls++;
}
static void pk_set_end(u8 *s, u8 *g, void *rv) {
    (void)s;
    if (pk_whole) return;
#if defined(CDW_CAPTURE_HOSTRT) && defined(PKT_TIMERS)
    if (pk_stub_run) { pk_stub_run = 0; pk_ns[3] += pk_now() - pk_stub_t0; pk_nn[3]++; }
    if (pk_c.on) PKT_T(2);
#endif
    if (!pk_c.on) return;
    regs *r = (regs *)rv;
    pk_c.on = 0;
    sa2v_rt *rt = pk_rt();
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d) return;
    uint32_t rout[7]; pk_regs_out(r, rout);
    if (!pk_c.refused) {   /* dead stores out (exact: see pk_dse), also before a check-mode compare */
        static pk_dse_ent dse[PK_MAPN]; static uint32_t dse_gen;
        if (++dse_gen == 0) { memset(dse, 0, sizeof dse); dse_gen = 1; }
        const uint32_t before = pk_c.nops; pk_c.nops = pk_dse(pk_c.ops, pk_c.nops, pk_c.calls, dse, dse_gen);
        if (!pk_b.check) pk_x.dse_dropped += before - pk_c.nops;
    }
    if (pk_b.check) {                          /* SA2V_PKT_CHECK: the COM path's record against the valid packet */
        const pk *p = pk_b.check; pk_b.check = NULL;
        sa2v_pkt_stats_g.coherence_checks++;
        int bad = pk_c.refused || pk_c.nops != p->nops || pk_c.ncalls != p->ncalls || memcmp(rout, p->rout, sizeof rout);
        for (uint32_t i = 0; !bad && i < p->nops; i++) {
            const uint32_t k = p->ops[i].a >> 28;
            bad = pk_c.ops[i].a != p->ops[i].a || (k != PK_STAMP && pk_c.ops[i].v != p->ops[i].v);
        }
        for (uint32_t i = 0; !bad && i < p->ncalls; i++)
            bad = memcmp(pk_c.calls[i].a, p->calls[i].a, sizeof p->calls[i].a) || pk_c.calls[i].vo != p->calls[i].vo || pk_c.calls[i].self != p->calls[i].self;
        if (bad && sa2v_pkt_stats_g.coherence_bad++ < 8)
            fprintf(stderr, "PKT CHECK MISMATCH key %08x: refused %d ops %u/%u calls %u/%u regs %s\n", p->key, pk_c.refused, pk_c.nops, p->nops,
                    pk_c.ncalls, p->ncalls, memcmp(rout, p->rout, sizeof rout) ? "differ" : "same");
        return;
    }
    if (pk_c.refused) {                        /* a stub: the set runs the COM path unrecorded until `retry` */
        pk *p = pk_alloc_reuse(&pk_s, pk_b.failed, 0, 0, 0);
        if (!p) return;
        p->key = pk_b.key; p->fb = pk_b.fb; p->refused = (uint8_t)pk_c.refused; p->retry = pk_frame(g) + 120u; p->last_use = pk_frame(g);
        pk_insert(&pk_s, p, pk_b.failed);
        pk_x.refused[pk_c.refused]++;
        switch (pk_c.refused) {
        case PKR_METHOD: sa2v_pkt_stats_g.refused_state++; break;
        case PKR_OVERFLOW: sa2v_pkt_stats_g.refused_lanes++; break;
        default: sa2v_pkt_stats_g.refused_other++; break;
        }
        return;
    }
#if defined(CDW_CAPTURE_HOSTRT)
    {   /* host: SA2V_PKT_GLOBALS=1 lists the image's global words (< 0x2000000) the recorded sets read, at exit */
        static int on = -1; static uint32_t ga[4096], gn[4096]; static int ng;
        if (on < 0) { on = getenv("SA2V_PKT_GLOBALS") != NULL; }
        if (on) {
            for (uint32_t i = 0; i < pk_c.nin; i++) {
                const uint32_t a = pk_c.in[i].a & PK_ADDR_MASK; if (a >= 0x02000000u) continue;
                int k = 0; while (k < ng && ga[k] != a) k++;
                if (k == ng && ng < 4096) { ga[ng] = a; gn[ng++] = 0; }
                if (k < 4096) gn[k]++;
            }
            static uint32_t sets; if (++sets % 4000u == 0) {
                fprintf(stderr, "CHUNKDRAW PKT GLOBALS after %u recorded sets (%d words):", sets, ng);
                for (int k = 0; k < ng; k++) fprintf(stderr, " %07x:%u", ga[k], gn[k]);
                fprintf(stderr, "\n");
            }
        }
    }
#endif
    pk *p = pk_alloc_reuse(&pk_s, pk_b.failed, pk_c.nin, pk_c.nops, pk_c.ncalls);   /* in place when it fits; a fresh alloc may flush (the table then forgets `failed`) */
    if (!p) { pk_x.refused[PKR_OVERFLOW]++; sa2v_pkt_stats_g.refused_lanes++; return; }
    memcpy(p->in, pk_c.in, pk_c.nin * sizeof(pk_word));
    memcpy(p->ops, pk_c.ops, pk_c.nops * sizeof(pk_word));
    memcpy(p->calls, pk_c.calls, pk_c.ncalls * sizeof(pk_call));
    p->key = pk_b.key; p->fb = pk_b.fb;
    memcpy(p->rin, pk_b.rin, sizeof p->rin); memcpy(p->rout, rout, sizeof rout);
    p->has_cw = (uint8_t)pk_c.has_cw; p->cw = pk_c.cw;
    p->v.res_gen = d->res_gen; p->v.map_epoch = cdw_map_epoch; p->v.shader_gen = pk_shader_gen(d);
    p->v.rt_epoch = pk_b.rt_key;               /* V5: the front end's rt_epoch at the start of the run */
    p->v.plist_hash = pk_hash_words(p->in, p->nin);
    uint32_t th = 0; for (uint32_t i = 0; i < p->ncalls; i++) if (p->calls[i].vo == 0x104u) th = (th ^ p->calls[i].a[1]) * 16777619u;
    p->v.tex_bind_gen = th;
    p->v.key_dl = pk_b.key & PK_ADDR_MASK & ~1u;   /* the mesh-set address (P1: a key) */
    p->built_frame = p->last_use = pk_frame(g);
    p->num = ++pk_num ? pk_num : ++pk_num;     /* the backend's pipe_cache (nonzero) */
    pk_insert(&pk_s, p, pk_b.failed);
    if (pk_b.why) sa2v_pkt_stats_g.rebuilt[pk_b.why]++; else { sa2v_pkt_stats_g.built++; sa2v_pkt_stats_g.rebuilt[0]++; }
    pk_x.in_words += p->nin; pk_x.op_words += p->nops;
}

/* ------------------------------------------------------------------------------------------------- the replay */
/* the backend's draw_packet (H-B, caller rules R1-R6 of work/phase2/hb/RESULT.md): the set's recorded setters have
 * just run through the front-end methods, so `st` holds every field the record names AND every changed render / sampler
 * state and constant register carries its dirty bit (R1, R2: the delta is empty, the backend takes the changed registers
 * from vsf_dirty / psf_dirty); stats.draws and clear_dirty as fe_draw does (R3); non-indexed, count = PrimitiveCount,
 * pipe_cache = the packet's number (R4). */
static void pk_clear_dirty(sa2v_gfx_state *s) {   /* = sa2v_d3d9.c clear_dirty */
    const uint32_t c = s->dirty;
    if (!c) return;
    { extern int sa2v_d1_acc_on; extern void sa2v_d3d9_d1_acc(const sa2v_gfx_state *); if (__builtin_expect(sa2v_d1_acc_on, 0)) sa2v_d3d9_d1_acc(s); }   /* NATIVE_S2 s.14d */
    s->dirty = 0;
    if (c & SA2V_DIRTY_RS) memset(s->rs_dirty, 0, sizeof s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) memset(s->ss_dirty, 0, sizeof s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) memset(s->vsf_dirty, 0, sizeof s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) memset(s->psf_dirty, 0, sizeof s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
extern int sa2v_diag_quads;
static int pk_draw_packet(sa2v_d3d9 *d, const pk_call *c, const pk *p) {
    if (!d->be.draw_packet || sa2v_diag_quads || c->a[0] < 1u || c->a[0] > 6u || !c->a[2]) return 0;
    SA2V_DLO_FLUSH(__LINE__);   /* dl_obj (sa2v_dlobj.c) */
    if (d->cull_req == 1u) { d->cull_req = 2u; return 1; }   /* Phase 2f: proved to produce no pixel (pk_call_do armed it) */
    const sa2v_gfx_state *st = &d->st;
    sa2v_pkt_record rec; memset(&rec, 0, sizeof rec);
    rec.pipe_cache = p->num;
    rec.vs_id = st->vs; rec.ps_id = st->ps; rec.decl_id = st->decl;
    rec.vb_id = st->stream[0].vb; rec.vb_offset = st->stream[0].offset; rec.vb_stride = st->stream[0].stride;
    rec.pipe_key = (st->rs[27] & 1u) | (st->rs[19] & 31u) << 1 | (st->rs[20] & 31u) << 6 | (st->rs[171] & 7u) << 11 | (st->rs[15] & 1u) << 14
                 | (st->rs[25] & 15u) << 15 | (st->rs[24] & 255u) << 19 | (st->rs[7] & 1u) << 27 | (st->rs[14] & 1u) << 28 | (st->rs[22] & 3u) << 29;
    rec.prim = c->a[0]; rec.start = c->a[1]; rec.count = c->a[2];
    for (unsigned k = 0; k < SA2V_PKT_TEX; k++) {
        if (!st->tex[k]) continue;
        sa2v_pkt_tex *t = &rec.tex[rec.ntex++];
        t->stage = (uint8_t)k; t->tex_id = st->tex[k];
        uint32_t h = 0; for (unsigned y = 1; y < 14u; y++) h = (h ^ st->ss[k][y]) * 16777619u;
        t->sampler_key = (uint16_t)(h ^ (h >> 16));
    }
    d->stats.draws++;
    sa2v_d3d9_pm_flush(d);                                   /* particle_merge: an open UP batch goes first (docs/PMERGE.md) */
    { extern int sa2v_rv2i_carry_on; extern void sa2v_d3d9_rv2i_carry(void); if (__builtin_expect(sa2v_rv2i_carry_on, 0)) sa2v_d3d9_rv2i_carry(); }   /* rv2i carry (sa2v_d3d9.c) */
    d->be.draw_packet(d->be.ctx, st, &rec, NULL, 0);
    pk_clear_dirty(&d->st);
    pk_x.draws++;
    return 1;
}
/* one recorded COM call: com_fast's direct call when its conditions hold (the method resolved at record time; object
 * live; own-core mode: an unlocked-eligible method and no `after` hook), else the capture build's com() (dispatcher route) */
static void pk_call_do_route(u8 *s, u8 *g, regs *r, sa2v_rt *rt, sa2v_d3d9 *d, const pk_call *c, const pk *p);
/* CDW_CULL (Phase 2f, sa2v_cull.h): a replayed DrawPrimitive proved to produce no pixel takes its normal route with the
 * front end armed (sa2v_d3d9_fe_draw / pk_draw_packet skip the draw itself) */
static void pk_call_do(u8 *s, u8 *g, regs *r, sa2v_rt *rt, sa2v_d3d9 *d, const pk_call *c, const pk *p) {
    extern void (*sa2v_d3d9_lbk_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *) __attribute__((weak));
    if (c->vo == 0x144u && (pk_mode_real() & CDW_CULL) && !d->cull_req && !(&sa2v_d3d9_lbk_tap && sa2v_d3d9_lbk_tap)) {
        const int cu = sa2v_cull_test(d, c->a[0], c->a[1], c->a[2]);
        const uint64_t t0 = sa2v_cull_clock();
        if (cu) d->cull_req = 1u;
        pk_call_do_route(s, g, r, rt, d, c, p);
        if (cu) d->cull_req = 0;
        sa2v_cull_site(1, cu, t0);
        return;
    }
    pk_call_do_route(s, g, r, rt, d, c, p);
}
static void pk_call_do_route(u8 *s, u8 *g, regs *r, sa2v_rt *rt, sa2v_d3d9 *d, const pk_call *c, const pk *p) {
    sa2v_com *cm = (sa2v_com *)rt->com;
    const struct sa2v_com_fast *f = &cm->fast[c->type][c->slot];
    sa2v_com_obj *o = &cm->objs[c->oi];
    const int own = rt->hooks.rt_enter != NULL;
    if (!f->fn || !o->live || (rt->trapped | rt->trace) || sa2v_glue_clock || (own && (!f->unlocked || sa2v_com_unlocked_off || cm->after[c->type]))) {
        pk_x.slow_calls++;
        com(s, g, r, c->esp, c->ret, c->self, c->vo, c->a, c->n);
        return;
    }
    if (c->vo == 0x144u && (own || !cm->after[c->type]) && pk_draw_packet(d, c, p)) { r->eax = 0; return; }
    uint32_t res;
    sa2v_cur_fn = c->target;
    if (own) res = f->fn(rt, o, c->a);
    else {
        rt->mem = g; rt->cur_slot = c->target;
        void *saved = rt->state; rt->state = s; rt->cur_caller = c->ret;
        cm->calls++; ((struct sa2v_com_fast *)f)->n++; cm->ret_hi = 0;
        res = f->fn(rt, o, c->a);
        if (cm->after[c->type] && !rt->trapped) cm->after[c->type](cm, o, c->slot, cm->mcache[c->type][c->slot], c->a, res);
        rt->state = saved;
    }
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    sa2v_cur_fn = CDW_SELF;
    r->eax = res;
}
static void pk_replay(u8 *s, u8 *g, regs *r, sa2v_rt *rt, sa2v_d3d9 *d, pk *p) {
    uint32_t i = 0;
    while (i < p->nops) {
        i = pk_replay_writes(g, p->ops, i, p->nops, CDW_FRAME_COUNTER);
        if (i >= p->nops) break;
        pk_call_do(s, g, r, rt, d, &p->calls[p->ops[i].v], p);
        i++;
    }
    pk_regs_in(r, p->rout);
    p->uses++; p->last_use = pk_frame(g);
    sa2v_pkt_stats_g.used++;
    pk_x.replays++; pk_x.ops += p->nops; pk_x.inputs += p->nin; pk_x.calls += p->ncalls;
}
static int pk_set_begin(u8 *s, u8 *g, void *rv, uint32_t fb, uint32_t ms, int pass) {
    if (pk_whole) return 0;
    regs *r = (regs *)rv;
    sa2v_rt *rt = pk_rt();
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d) return 0;
    if (!pk_s.arena) {
        pk_s.arena_bytes = ((sa2v_pkt_arena_kb << 10) + 4095u) & ~4095u;
        pk_s.arena = pk_arena_alloc(pk_s.arena_bytes);
        if (!pk_s.arena) {   /* no packet memory: packets off for the session (else every set pays the recording build) */
            sa2v_pkt_arena_kb = 0; pk_s.arena_bytes = 0; pk_arena_failed = 1; sa2v_chunkdraw_mode_real_clear(CDW_PACKET);
            return 0;
        }
    }
    /* key: the mesh-set address, the pass and its occurrence in this frame (a model drawn several times per frame, e.g.
     * repeated land-table objects, has one packet per instance: their inputs differ) */
    const uint32_t fr = d->frames, oi = ((ms >> 4) * 2654435761u) >> 20;   /* frames: Presents (the guest's counter is not per pass) */
    if (pk_occ[oi].ms != ms || pk_occ[oi].frame != fr) { pk_occ[oi].ms = ms; pk_occ[oi].frame = fr; pk_occ[oi].n = 0; }
    const uint32_t occ = pk_occ[oi].n < 15u ? pk_occ[oi].n++ : 15u;
    const uint32_t key = ms | (uint32_t)pass | occ << 28;
    pk **w = pk_s.tab[pk_tab_slot(key)];
    PKT_T0();
    pk *failed = NULL; int why = 0;
    for (int k = 0; k < 2; k++) {
        pk *p = w[k];
        if (!p || p->key != key || p->fb != fb) continue;
        if (p->refused) {
            if ((int32_t)(pk_frame(g) - p->retry) < 0) {   /* run the COM path unrecorded */
                pk_x.refused_skip++;
#if defined(CDW_CAPTURE_HOSTRT) && defined(PKT_TIMERS)
                pk_stub_run = 1; pk_stub_t0 = pk_now();
#endif
                return 0;
            }
            failed = p; why = 0;
            continue;
        }
        const int v = pk_valid(p, g, s, r, d, fb);
        if (!v) {
            if (sa2v_pkt_check) { pk_b.check = p; goto record; }
            PKT_T(0);
            pk_replay(s, g, r, rt, d, p);
            PKT_T(1);
            return 1;
        }
        if (!failed) { failed = p; why = v; }
    }
record:
    PKT_T(0);
    pk_b.failed = failed; pk_b.why = why; pk_b.key = key; pk_b.fb = fb;
    pk_b.rt_key = pk_rt_key(d);
    pk_regs_out(r, pk_b.rin);
    pkc_begin(&pk_c, g, rt->lo, rt->hi);
    return 0;
}

/* the entry from sa2v_chunkdraw.c's sub_42bed0 (chunkdraw bit CDW_PACKET): 0x42BED0 with packets */
void sa2v_pkt_42bed0(u8 *s, u8 *g) {
    cdwc_mode = pk_mode_real() & ~PK_MASKED;
#if defined(CDW_CAPTURE_HOSTRT)
    { static int once; if (!once) { once = 1; if (getenv("SA2V_PKT_TRACE")) pk_trace_addr = (uint32_t)strtoul(getenv("SA2V_PKT_TRACE"), NULL, 16); } }
#endif
    cdw_42bed0(s, g);
    pk_c.on = 0;                               /* belt and braces: a capture never outlives its set */
}

/* ce60-mbake (docs/MBAKE_DESIGN_20261205.md s.9): the WHOLE 0x42BED0 call recorded (every guest write / stamp / copy and COM call in program
 * order, the inputs), the COM path executing as usual. Dead stores are removed (pk_dse: exact). The result stays valid until the next call. */
const void *sa2v_pkt_whole_42bed0(u8 *s, u8 *g) {
    sa2v_rt *rt = pk_rt();
    cdwc_mode = pk_mode_real() & ~PK_MASKED;
#if defined(CDW_CAPTURE_HOSTRT)
    { static int once; if (!once) { once = 1; if (getenv("SA2V_PKT_TRACE")) pk_trace_addr = (uint32_t)strtoul(getenv("SA2V_PKT_TRACE"), NULL, 16); } }
#endif
    pk_whole = 1; sa2v_pkt_guest_va = 0;
    if (rt) pkc_begin(&pk_c, g, rt->lo, rt->hi); else pk_c.on = 0;
    { const uint32_t dev = rd32(g + 0x01A557C0u); pk_c.cread_lo = dev + 0x60u; pk_c.cread_hi = dev + 0x35Cu; }   /* the device wrapper's cache words: which state the call decides about */
    cdw_42bed0(s, g);
    pk_c.cread_lo = pk_c.cread_hi = 0;
    if (pk_c.on && !pk_c.refused) {
        static pk_dse_ent dse[PK_MAPN]; static uint32_t dse_gen;
        if (++dse_gen == 0) { memset(dse, 0, sizeof dse); dse_gen = 1; }
        pk_c.nops = pk_dse(pk_c.ops, pk_c.nops, pk_c.calls, dse, dse_gen);
    }
    if (!rt) pk_c.refused = PKR_NORT;
    pk_c.on = 0; pk_whole = 0;
    return &pk_c;
}

/* one report line (the app's log at exit / the research harness per window) */
void sa2v_pkt_report(void (*sink)(const char *)) {
    char line[640];
    const sa2v_pkt_stats *t = &sa2v_pkt_stats_g;
    const double rep = pk_x.replays ? (double)pk_x.replays : 1.0;
    uint32_t rb = 0; for (int k = 1; k < 8; k++) rb += t->rebuilt[k];
    snprintf(line, sizeof line, "PKT packets: used %u, built %u, rebuilt %u (V1 res_gen %u, V2 map %u, V3 input %u, V5 targets %u, V6 shaders %u, "
             "V7 regs/frame %u), refused %u (guest %u, method %u, merge %u, overflow %u, addr %u, failed %u) + %u stub skips; per use: %.1f inputs "
             "%.1f ops %.1f calls; slow calls %u; packet draws %u; arena %u/%u KB%s, flushes %u; check %u/%u bad; shaders moved %u; dead stores removed at build %u",
             t->used, t->built, rb, t->rebuilt[1], t->rebuilt[2], t->rebuilt[3], t->rebuilt[5], t->rebuilt[6], t->rebuilt[7],
             t->refused_state + t->refused_lanes + t->refused_other, pk_x.refused[PKR_GUEST], pk_x.refused[PKR_METHOD], pk_x.refused[PKR_MERGE],
             pk_x.refused[PKR_OVERFLOW], pk_x.refused[PKR_ADDR], pk_x.refused[PKR_FAILED], pk_x.refused_skip,
             pk_x.inputs / rep, pk_x.ops / rep, pk_x.calls / rep, pk_x.slow_calls, pk_x.draws, pk_s.arena_used >> 10, pk_s.arena_bytes >> 10, pk_arena_failed ? " (ALLOC FAILED: packets off)" : "",
             pk_s.flushes, t->coherence_checks, t->coherence_bad, pk_x.v6_moved, pk_x.dse_dropped);
    sink(line);
#if defined(CDW_CAPTURE_HOSTRT) && defined(PKT_TIMERS)
    snprintf(line, sizeof line, "PKT time (thread CPU, since start): validate %.0f us / %u (%.0f ns each), replay %.0f us / %u (%.0f ns), recorded sets %.0f us / %u (%.0f ns), stub sets %.0f us / %u (%.0f ns)",
             pk_ns[0] / 1e3, pk_nn[0], pk_nn[0] ? (double)pk_ns[0] / pk_nn[0] : 0.0, pk_ns[1] / 1e3, pk_nn[1], pk_nn[1] ? (double)pk_ns[1] / pk_nn[1] : 0.0,
             pk_ns[2] / 1e3, pk_nn[2], pk_nn[2] ? (double)pk_ns[2] / pk_nn[2] : 0.0, pk_ns[3] / 1e3, pk_nn[3], pk_nn[3] ? (double)pk_ns[3] / pk_nn[3] : 0.0);
    sink(line);
#endif
    int m = snprintf(line, sizeof line, "PKT V3 failing inputs (address x count, was -> now, input index):");
    for (int k = 0; k < 16 && pk_fail[k].n && m < (int)sizeof line - 48; k++)
        m += snprintf(line + m, sizeof line - (size_t)m, " %08x x%u %x->%x #%u", pk_fail[k].a, pk_fail[k].n, pk_fail[k].was, pk_fail[k].now, pk_fail[k].idx);
    sink(line);
}
void sa2v_pkt_reset_stats(void) { memset(&sa2v_pkt_stats_g, 0, sizeof sa2v_pkt_stats_g); memset(&pk_x, 0, sizeof pk_x); }
