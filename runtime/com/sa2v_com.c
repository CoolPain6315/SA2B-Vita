/* COM method thunks, see sa2v_com.h. Dispatch design after OpenSA2's runtime/sa2_iface.c / sa2_dinput.c (GPL-3.0,
 * (C) 2026 kittycache): per-type vtable of synthetic addresses, declared argument counts, trap by name for the rest. */
#include "sa2v_com.h"
#include "sa2v_state.h"
#include "sa2v_com_fast.h"
#include <stdio.h>
#include <string.h>

struct sa2v_d3d9;
void sa2v_d3d9_comlive_event(struct sa2v_d3d9 *d, const char *event);

/* Narrow attribution hook used only by the D3D UP draw trace. */
uint32_t sa2v_com_trace_target;
__thread uint32_t sa2v_com_guest_return;
__thread uint32_t sa2v_com_guest_stack;

static const uint8_t IID_IUnknown_[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};

static sa2v_com *C(sa2v_rt *rt) { return (sa2v_com *)rt->com; }

/* IDirect3DDevice9 methods audited (runtime/d3d9/sa2v_d3d9.c, runtime/gxm/sa2v_gfx_gxm.c, 2026-10-23) to touch only the
 * D3D9 state shadow (d->st, d->stats), guest memory they read or write for the caller, and the GXM backend's draw path
 * (which uses no runtime state: no heap, hooks, clock, COM pool, rt fields). NOT in the list: anything that binds a
 * resource (SetTexture, SetStreamSource, SetIndices, Set*Shader, SetVertexDeclaration, SetRenderTarget, ...: bind_swap can
 * release the last reference and destroy an object, which frees guest heap and COM pool entries), the UP draws (they
 * unbind stream 0 the same way), creation, Lock/Unlock, Clear, Begin/EndScene, Present (yields to other threads), and
 * every Get* that AddRefs. Re-audit when one of these methods changes.
 * With run.cfg d3d_defer_release=1 the bind methods and the UP draws defer the destroy of a resource whose last reference
 * they drop (runtime/d3d9/sa2v_d3d9.c, sa2v_d3d9_drain_releases) and sa2v_d3d9_enable_unlocked_binds adds them to this
 * set (k_bind_unlocked there). */
static const char *const k_d3d9_unlocked[] = {
    "SetRenderState", "GetRenderState", "SetSamplerState", "GetSamplerState", "SetTextureStageState",
    "SetVertexShaderConstantF", "GetVertexShaderConstantF", "SetVertexShaderConstantI", "SetVertexShaderConstantB",
    "SetPixelShaderConstantF", "GetPixelShaderConstantF", "SetPixelShaderConstantI", "SetPixelShaderConstantB",
    "SetViewport", "GetViewport", "SetScissorRect", "GetScissorRect", "DrawPrimitive", "DrawIndexedPrimitive", NULL
};

void sa2v_com_attach(sa2v_com *com, sa2v_rt *rt, uint32_t vt_base) {
    memset(com, 0, sizeof *com);
    com->rt = rt;
    com->vt_base = vt_base ? vt_base : SA2V_SCRATCH_BASE;
    com->obj_base = com->vt_base + SA2V_COM_VT_BYTES;
    rt->com = com;
}

int sa2v_com_decode(uint32_t addr, unsigned *type, unsigned *slot) {
    if (addr < SA2V_COM_BASE || addr >= SA2V_COM_END || ((addr - SA2V_COM_BASE) % SA2V_COM_STRIDE)) return 0;
    uint32_t idx = (addr - SA2V_COM_BASE) / SA2V_COM_STRIDE;
    if (type) *type = idx / SA2V_COM_SLOTS;
    if (slot) *slot = idx % SA2V_COM_SLOTS;
    return 1;
}

int sa2v_com_register(sa2v_com *com, const sa2v_com_type *t) {
    if (com->ntypes >= SA2V_COM_TYPES) { sa2v_trap(com->rt, "COM: more than %u types", SA2V_COM_TYPES); return -1; }
    for (const sa2v_com_method *m = t->methods; m && m->name; m++)
        if (m->slot >= SA2V_COM_SLOTS) { sa2v_trap(com->rt, "COM: %s::%s slot %u >= %u", t->name, m->name, m->slot, SA2V_COM_SLOTS); return -1; }
    unsigned id = com->ntypes++;
    com->types[id] = *t;
    for (unsigned s = 0; s < SA2V_COM_SLOTS; s++)
        sa2v_wr32(com->rt, com->vt_base + (id * SA2V_COM_SLOTS + s) * 4u, sa2v_com_thunk_addr(id, s));
    if (t->name && !strcmp(t->name, "IDirect3DDevice9")) sa2v_com_allow_unlocked(com, (int)id, k_d3d9_unlocked);
    /* every D3D9/D3DX type shares the state the unlocked device methods touch: own threads must call none of them */
    if (t->name && (!strncmp(t->name, "IDirect3D", 9) || !strncmp(t->name, "ID3DX", 5))) com->unlocked_type[id] = 1;
    return (int)id;
}

sa2v_com_obj *sa2v_com_new(sa2v_com *com, int type, void *host) {
    if (type < 0 || (unsigned)type >= com->ntypes) { sa2v_trap(com->rt, "COM: new object of unknown type %d", type); return NULL; }
    unsigned i;
    for (i = com->free_hint; i < com->nobjs; i++) if (!com->objs[i].live) break;
    if (i == com->nobjs) {
        if (com->nobjs >= SA2V_COM_MAX_OBJ) {
            if (com->rt->trace_fn) {
                uint32_t live_by_type[SA2V_COM_TYPES] = {0};
                for (unsigned j = 0; j < com->nobjs; j++)
                    if (com->objs[j].live && com->objs[j].type < com->ntypes)
                        live_by_type[com->objs[j].type]++;
                char line[768];
                const char *name = com->types[type].name ? com->types[type].name : "(unnamed)";
                int used = snprintf(line, sizeof line, "COMFULL requested=%s type=%d live=%u cap=%u caller=%08x types",
                                    name, type, com->nobjs, SA2V_COM_MAX_OBJ, com->rt->cur_caller);
                for (unsigned t = 0; t < com->ntypes && used > 0 && (size_t)used < sizeof line; t++) {
                    if (!live_by_type[t]) continue;
                    const char *tn = com->types[t].name ? com->types[t].name : "(unnamed)";
                    int wrote = snprintf(line + used, sizeof line - (size_t)used, " %s:%u", tn, live_by_type[t]);
                    if (wrote < 0 || (size_t)wrote >= sizeof line - (size_t)used) break;
                    used += wrote;
                }
                com->rt->trace_fn(com->rt->trace_ctx, line);
            }
            if (com->d3d9) sa2v_d3d9_comlive_event((struct sa2v_d3d9 *)com->d3d9, "pool-full");
            sa2v_trap(com->rt, "COM: object pool full (%u)", SA2V_COM_MAX_OBJ);
            return NULL;
        }
        com->nobjs++;
    }
    com->free_hint = i + 1u;
    sa2v_com_obj *o = &com->objs[i];
    memset(o, 0, sizeof *o);
    o->addr = com->obj_base + i * SA2V_COM_OBJ_STRIDE;
    o->type = (uint8_t)type; o->live = 1; o->refs = 1; o->host = host; o->com = com;
    sa2v_wr32(com->rt, o->addr, com->vt_base + (unsigned)type * SA2V_COM_SLOTS * 4u);
    sa2v_wr32(com->rt, o->addr + 4, SA2V_COM_TAG);
    sa2v_wr32(com->rt, o->addr + 8, (uint32_t)type);
    sa2v_wr32(com->rt, o->addr + 12, i);
    return o;
}

void sa2v_com_free(sa2v_com *com, sa2v_com_obj *o) {
    if (!o || !o->live) return;
    o->live = 0;
    { const unsigned fi = (unsigned)(o - com->objs); if (fi < com->free_hint) com->free_hint = fi; }
    if (o->type < SA2V_COM_TYPES && com->last_obj[o->type] == o) { com->last_self[o->type] = 0; com->last_obj[o->type] = NULL; }
    sa2v_fill(com->rt, o->addr, 0, SA2V_COM_OBJ_STRIDE);
}

sa2v_com_obj *sa2v_com_lookup(sa2v_com *com, uint32_t a) {
    if (a < com->obj_base || (a - com->obj_base) % SA2V_COM_OBJ_STRIDE) return NULL;
    uint32_t i = (a - com->obj_base) / SA2V_COM_OBJ_STRIDE;
    if (i >= com->nobjs || !com->objs[i].live) return NULL;
    return &com->objs[i];
}

const sa2v_com_method *sa2v_com_find_method(const sa2v_com *com, unsigned type, unsigned slot) {
    if (type >= com->ntypes) return NULL;
    for (const sa2v_com_method *m = com->types[type].methods; m && m->name; m++) if (m->slot == slot) return m;
    return NULL;
}

/* default IUnknown */
static uint32_t u_QueryInterface(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    uint8_t iid[16];
    const sa2v_com_type *t = &o->com->types[o->type];
    if (!a[1]) return 0x80004003u;                     /* E_POINTER */
    sa2v_wr32(rt, a[1], 0);
    uint8_t *p = sa2v_gp(rt, a[0], 16);
    if (!p) return 0x80004003u;
    memcpy(iid, p, 16);
    if (!memcmp(iid, IID_IUnknown_, 16) || (t->iid && !memcmp(iid, t->iid, 16))) {
        sa2v_wr32(rt, a[1], o->addr); o->refs++; return 0;
    }
    return 0x80004002u;                                /* E_NOINTERFACE */
}
static uint32_t u_AddRef(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)a; return ++o->refs; }
static uint32_t u_Release(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)rt; (void)a;
    if (!o->refs) return 0;
    if (--o->refs == 0) {
        const sa2v_com_type *t = &o->com->types[o->type];
        if (t->destroy) t->destroy(o->com, o);
        sa2v_com_free(o->com, o);
        return 0;
    }
    return o->refs;
}
static const sa2v_com_method k_iunknown[] = {
    {0, 2, 0, "QueryInterface", u_QueryInterface}, {1, 0, 0, "AddRef", u_AddRef}, {2, 0, 0, "Release", u_Release},
    {0, 0, 0, NULL, NULL}
};

/* profiling marks for the function sampler (see runtime/gxm: 0xFE0001 dispatch, 0xFE0002 after the method) */
/* defined (strong) by the translator glue; this weak definition lets runtime-only programs (unit tests) link */
__attribute__((weak)) volatile uint32_t sa2v_cur_fn;
#define MARK(v) do { sa2v_cur_fn = (v); } while (0)
static uint32_t com_call_slow(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target);
static void com_trace(sa2v_rt *rt, const sa2v_com_type *t, const sa2v_com_method *m, uint32_t self, const uint32_t *args,
                      unsigned argc, uint32_t ret, uint32_t r) {
    char line[256]; int n = snprintf(line, sizeof line, "COM %s::%s(%#x", t->name, m->name, self);
    for (unsigned i = 0; i < argc && n < (int)sizeof line - 24; i++) n += snprintf(line + n, sizeof line - (size_t)n, ",%#x", args[i]);
    snprintf(line + n, sizeof line - (size_t)n, ") from %#x -> %s%#x", ret, rt->trapped ? "TRAP " : "", r);
    rt->trace_fn(rt->trace_ctx, line);
}
/* The dispatcher. Fast path: a (type, slot) that already resolved to a callable method (com->fast), every guest
 * access inside the window, a live object of the right type with its tag; it does exactly what the general path
 * does then, without its lookups and out-of-line accessors. Anything else (first call of a slot, a trap of any kind,
 * an earlier trap still pending) takes the general path, which reports it as before.
 * Checks, cheapest first and with one window test for all stack reads: [esp, esp + span) holds the return address,
 * `this` (stdcall) and the argument dwords (span >= 8, the two dwords the general path reads first). The object's tag
 * at self+4 needs no window test of its own: sa2v_com_new wrote it through sa2v_wr32 (which traps outside the window),
 * and objs[oi] for oi < nobjs lies at obj_base + 16*oi with the whole pool inside the window. */
#include "../d3d9/sa2v_fet.h"
#if defined(SA2V_FE_TSC) && (defined(__x86_64__) || defined(__i386__))
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
uint64_t sa2v_fet_cyc[FET_N], sa2v_fet_n[FET_N], sa2v_fet_com_cyc[4096], sa2v_fet_com_n[4096];
int sa2v_fet_on, sa2v_fet_subs = 1; __thread int sa2v_fet_main, sa2v_fet_depth;
void *sa2v_fet_comp;
static uint32_t fet_frames, fet_from = 300, fet_to = 1250, fet_counted; static int fet_init;
void sa2v_fet_frame(void) {
    if (!fet_init) { fet_init = 1; sa2v_fet_main = 1; if (getenv("SA2V_FET_FROM")) fet_from = (uint32_t)atoi(getenv("SA2V_FET_FROM")); if (getenv("SA2V_FET_SUBS")) sa2v_fet_subs = atoi(getenv("SA2V_FET_SUBS")); if (getenv("SA2V_FET_TO")) fet_to = (uint32_t)atoi(getenv("SA2V_FET_TO"));
                    fprintf(stderr, "FET on: frames %u..%u\n", fet_from, fet_to); }
    if (!sa2v_fet_main) return;
    fet_frames++;
    if (fet_frames >= fet_from && fet_frames < fet_to) { sa2v_fet_on = 1; fet_counted++; }
    else if (fet_frames == fet_to) { sa2v_fet_on = 0; sa2v_fet_report(); }
}
uint64_t sa2v_fet_dpat[16384], sa2v_fet_dpat_bytes[16384], sa2v_fet_dent[16];
void sa2v_fet_report(void) {
    static const char *const kn[FET_N] = { "seam set_rs", "seam set_sampler", "seam set_texture_id", "seam set_stream_id", "seam set_decl_id", "seam set_shader",
        "seam set_consts", "seam set_consts_host", "seam draw", "seam draw_up", "seam draw_indexed_up", "seam tex_id", "seam vb_id", "seam decl_id", "seam other",
        [32] = "sub w_draw", "sub w_draw_up", "sub w_clear", "sub w_other", "sub clear_dirty", "sub set_consts_src", "sub delta_enc", "sub com_dispatch", "sub hud_adjust" };
    const char *op = getenv("SA2V_FET_OUT"); FILE *f = op ? fopen(op, "w") : stderr; if (!f) return;
    const double nf = fet_counted ? (double)fet_counted : 1.0;
    fprintf(f, "FET frames %u (from %u)\nkind\tname\tcalls/frame\tcyc/call\tkcyc/frame\n", fet_counted, fet_from);
    sa2v_com *com = (sa2v_com *)sa2v_fet_comp;
    for (unsigned i = 0; i < 4096; i++) if (sa2v_fet_com_n[i]) {
        const sa2v_com_method *m = com ? sa2v_com_find_method(com, i / SA2V_COM_SLOTS, i % SA2V_COM_SLOTS) : NULL;
        fprintf(f, "com\t%s(t%u s%u)\t%.1f\t%.1f\t%.1f\n", m && m->name ? m->name : "?", i / SA2V_COM_SLOTS, i % SA2V_COM_SLOTS, sa2v_fet_com_n[i] / nf,
                (double)sa2v_fet_com_cyc[i] / sa2v_fet_com_n[i], sa2v_fet_com_cyc[i] / nf / 1000.0);
    }
    for (unsigned k = 0; k < FET_N; k++) if (sa2v_fet_n[k])
        fprintf(f, "%s\t%s\t%.1f\t%.1f\t%.1f\n", k < 32 ? "seam" : "sub", kn[k] ? kn[k] : "?", sa2v_fet_n[k] / nf, (double)sa2v_fet_cyc[k] / sa2v_fet_n[k], sa2v_fet_cyc[k] / nf / 1000.0);
    if (f != stderr) {   /* put_state census: top 24 dirty patterns (bit names: 0 rt 1 vp 2 sc 3 decl 4 vs 5 ps 6 ib 7 str 8 tex 9 rs 10 ss 11 vsf 12 psf 13 ib/fl) */
        uint64_t tot = 0, totb = 0; for (unsigned k = 0; k < 16384; k++) { tot += sa2v_fet_dpat[k]; totb += sa2v_fet_dpat_bytes[k]; }
        fprintf(f, "DPAT records/frame %.1f delta bytes/frame %.1f\n", tot / nf, totb / nf);
        static uint8_t used[16384]; memset(used, 0, sizeof used);
        for (int r = 0; r < 24; r++) { unsigned best = 0; uint64_t bn = 0; for (unsigned k = 0; k < 16384; k++) if (!used[k] && sa2v_fet_dpat[k] > bn) { bn = sa2v_fet_dpat[k]; best = k; }
            if (!bn) break; used[best] = 1; fprintf(f, "dpat\t0x%04x\t%.1f\t%.1f%%\t%.1f B\n", best, bn / nf, 100.0 * bn / (tot ? tot : 1), (double)sa2v_fet_dpat_bytes[best] / bn); }
        for (unsigned b = 0; b < 14; b++) if (sa2v_fet_dent[b]) fprintf(f, "dent\tbit%u\t%.1f entries/frame\n", b, sa2v_fet_dent[b] / nf);
    }
    fclose(f);
}
#define FET_COMP(c) (sa2v_fet_comp = (c))
#else
#define FET_COMP(c) ((void)0)
#endif
uint32_t sa2v_com_call_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target) {
    MARK(0xFE0001u);
    sa2v_com *com = C(rt);
    const uint32_t idx = target - SA2V_COM_BASE;
    if (!com || idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u)) || rt->trapped)
        return com_call_slow(rt, state, memory, target);
    struct sa2v_com_fast *f = FAST_ENTRY(com, idx);
    if (!f->fn) return com_call_slow(rt, state, memory, target);
    if (memory) rt->mem = memory;
    const uint32_t esp = sa2v_state_get(state, SA2V_OFF_ESP);
    if (esp < rt->lo || esp >= rt->hi || f->span > rt->hi - esp) return com_call_slow(rt, state, memory, target);
    const uint8_t *sp = rt->mem + esp;
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS;
    uint32_t ret, self; memcpy(&ret, sp, 4);
    if (f->argoff == 8u) memcpy(&self, sp + 4, 4); else self = sa2v_state_get(state, SA2V_OFF_ECX);
    sa2v_com_obj *o = sa2v_com_fast_obj(rt, com, type, self);
    if (!o) return com_call_slow(rt, state, memory, target);
    uint32_t args[SA2V_MAX_ARGS];
    const unsigned argc = f->argc;
    for (unsigned i = 0; i < argc; i++) memcpy(&args[i], sp + f->argoff + 4u * i, 4);   /* dwords: no memcpy call */
    rt->cur_slot = target;
    rt->state = state;
    rt->cur_caller = ret;
    com->calls++; f->n++; com->ret_hi = 0;
    MARK(target);
    uint32_t r;
    FET_COMP(com);
    FET_COM(idx / SA2V_COM_STRIDE, r = f->fn(rt, o, args));
    MARK(0xFE0002u);
    if (__builtin_expect(com->after[type] != NULL || rt->trace, 0)) {
        const unsigned slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
        const sa2v_com_method *m = com->mcache[type][slot];
        if (com->after[type] && !rt->trapped) com->after[type](com, o, slot, m, args, r);
        if (rt->trace && rt->trace_fn) com_trace(rt, &com->types[type], m, self, args, argc, ret, r);
    }
    if (rt->trapped) return 0;
    sa2v_state_set(state, SA2V_OFF_EAX, r);
    if (f->ret64) sa2v_state_set(state, SA2V_OFF_EDX, com->ret_hi);
    sa2v_state_set(state, SA2V_OFF_ESP, sa2v_state_get(state, SA2V_OFF_ESP) + f->pop);
    return ret;
}

/* Own-core mode: a marked method without the runtime lock (contract in sa2v_com.h). The same checks as the fast path
 * above; it writes no shared runtime field (rt->mem, cur_slot, state, cur_caller, com->calls, ret_hi): only the guest
 * registers of `state`, the per-slot count (written by baton threads only, one at a time) and what the method itself does. */
int sa2v_com_unlocked_off;
/* Hot path (~70 % of all COM calls in own-core mode), kept minimal (2026-10-24): the glue calls it for every COM target
 * of a baton thread, so the first test is the per-slot flag (a refused call costs a few loads); no profiler marks of its
 * own (the glue's mark = the thunk address covers dispatch and method), no per-call counters, and the method reads its
 * argument dwords straight from the guest stack (no copy) when the stack pointer is 4-byte aligned (always, for x86
 * code; otherwise they are copied as before). */
uint32_t sa2v_com_call_unlocked(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target) {
    return sa2v_com_call_unlocked_inl(rt, state, memory, target);
}

/* the general path (the dispatcher as it always was); it fills com->fast for the slot it resolved */
static uint32_t com_call_slow(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target) {
    sa2v_com *com = C(rt);
    unsigned type = 0, slot = 0;
    rt->cur_slot = target;
    if (!com) { sa2v_trap(rt, "COM thunk %#x called but no sa2v_com is attached", target); return 0; }
    if (!sa2v_com_decode(target, &type, &slot)) { sa2v_trap(rt, "%#x is not a COM thunk address", target); return 0; }
    rt->mem = memory ? memory : rt->mem;
    rt->state = state;
    if (type >= com->ntypes) { sa2v_trap(rt, "COM thunk %#x: type %u is not registered", target, type); return 0; }
    const sa2v_com_type *t = &com->types[type];
    const uint32_t esp = sa2v_state_get(state, SA2V_OFF_ESP);
    const uint32_t ret = sa2v_rd32(rt, esp);
    if (rt->trapped) return 0;

    const sa2v_com_method *m = slot < 256 ? com->mcache[type][slot] : NULL;
    if (!m) { m = sa2v_com_find_method(com, type, slot); if (m && slot < 256) com->mcache[type][slot] = m; }
    if (!m && t->iunknown && slot < 3) {
        for (const sa2v_com_method *u = k_iunknown; u->name; u++) if (u->slot == slot) m = u;
    }
    if (!m || !m->fn) {
        sa2v_trap(rt, "unimplemented COM method %s slot %u%s%s called from %#x", t->name, slot,
                  m ? " " : " (not even named)", m ? m->name : "", ret);
        return 0;
    }
    uint32_t self, argbase;
    if (t->conv == SA2V_COM_THISCALL) { self = sa2v_state_get(state, SA2V_OFF_ECX); argbase = esp + 4u; }
    else { self = sa2v_rd32(rt, esp + 4u); argbase = esp + 8u; }
    sa2v_com_obj *o = sa2v_com_lookup(com, self);
    if (!o || o->type != type || sa2v_rd32(rt, o->addr + 4) != SA2V_COM_TAG) {
        sa2v_trap(rt, "COM method %s::%s called with a bad object %#x from %#x", t->name, m->name, self, ret);
        return 0;
    }
    uint32_t args[SA2V_MAX_ARGS];
    unsigned argc = m->argc > SA2V_MAX_ARGS ? SA2V_MAX_ARGS : m->argc;
    if (argc) {   /* one bounds check for the whole argument block (this ran ~47,000 times a second) */
        const uint8_t *ap = sa2v_gp(rt, argbase, 4u * argc);
        if (!ap) return 0;
        memcpy(args, ap, 4u * argc);
    }
    if (rt->trapped) return 0;
    if (slot < SA2V_COM_SLOTS) {
        struct sa2v_com_fast *f = &com->fast[type][slot];
        const unsigned argoff = t->conv == SA2V_COM_STDCALL ? 8u : 4u, span = argoff + 4u * argc;
        com->mcache[type][slot] = m;               /* the row the fast path hands to `after` and the trace (IUnknown defaults too) */
        f->argc = (uint8_t)argc; f->argoff = (uint8_t)argoff; f->span = (uint16_t)(span < 8u ? 8u : span);
        f->ret64 = (m->flags & SA2V_COMF_RET64) != 0;
        f->pop = (uint16_t)(4u + 4u * (m->argc + (t->conv == SA2V_COM_STDCALL ? 1u : 0u)));
        f->unlocked = com->unlocked_ok[type][slot] && !f->ret64;
        f->fn = m->fn;
    }
    rt->cur_caller = ret;
    com->calls++; com->ret_hi = 0;

    MARK(target);
    uint32_t r = m->fn(rt, o, args);
    MARK(0xFE0002u);
    if (com->after[type] && !rt->trapped) com->after[type](com, o, slot, m, args, r);
    if (rt->trace && rt->trace_fn) com_trace(rt, t, m, self, args, argc, ret, r);
    if (rt->trapped) return 0;
    sa2v_state_set(state, SA2V_OFF_EAX, r);
    if (m->flags & SA2V_COMF_RET64) sa2v_state_set(state, SA2V_OFF_EDX, com->ret_hi);
    uint32_t esp2 = sa2v_state_get(state, SA2V_OFF_ESP);
    sa2v_state_set(state, SA2V_OFF_ESP, esp2 + 4u + 4u * (m->argc + (t->conv == SA2V_COM_STDCALL ? 1u : 0u)));
    return ret;
}

int sa2v_com_allow_unlocked(sa2v_com *com, int type, const char *const *names) {
    if (type < 0 || (unsigned)type >= com->ntypes) return 0;
    int n = 0;
    for (; names && *names; names++)
        for (const sa2v_com_method *m = com->types[type].methods; m && m->name; m++)
            if (m->fn && !(m->flags & SA2V_COMF_RET64) && m->slot < SA2V_COM_SLOTS && !strcmp(m->name, *names)) {
                com->unlocked_ok[type][m->slot] = 1; com->unlocked_type[type] = 1;
                com->fast[type][m->slot].unlocked = com->fast[type][m->slot].fn != NULL;
                n++; break;
            }
    return n;
}

uint32_t sa2v_thunk_dispatch_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target) {
    int slot = sa2v_slot_of_thunk(target);
    if (slot >= 0) return sa2v_import_call_rt(rt, state, memory, (uint32_t)slot);
    if (target >= SA2V_COM_BASE && target < SA2V_COM_END) return sa2v_com_call_rt(rt, state, memory, target);
    rt->cur_slot = target;
    sa2v_trap(rt, "%#x is not an import or COM thunk address", target);
    return 0;
}
uint32_t sa2v_thunk_dispatch(void *state, uint8_t *memory, uint32_t target) {
    return sa2v_thunk_dispatch_rt(sa2v_rt_current(), state, memory, target);
}

int sa2v_com_register_class(sa2v_com *com, const uint8_t clsid[16],
                            uint32_t (*create)(sa2v_rt *rt, const uint8_t *iid, uint32_t ppv, void *ctx), void *ctx) {
    if (com->nclasses >= 8) return -1;
    memcpy(com->classes[com->nclasses].clsid, clsid, 16);
    com->classes[com->nclasses].create = create; com->classes[com->nclasses].ctx = ctx;
    com->nclasses++;
    return 0;
}
