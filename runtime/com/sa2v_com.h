/* COM method thunks: how guest code calls into host C "objects" (Steam interfaces, DirectInput8, ...).
 *
 * Problem: the guest does `mov eax,[obj]; call [eax+4*slot]`. The host cannot hand it a C function pointer, and the
 * object needs a vtable the guest can read. Solution (same idea as the import thunks, a second address range):
 *
 *   - Thunk range  SA2V_COM_BASE .. SA2V_COM_END: type t, slot s  =  SA2V_COM_BASE + 16 * (t * SA2V_COM_SLOTS + s).  No code lives there;
 *     the translator glue treats a call/jmp to any address in the range as "run the host method" and calls
 *     sa2v_thunk_dispatch(state, memory, target) (it also covers the import thunks), exactly like sa2v_import_call.
 *   - Vtables: one SA2V_COM_SLOTS-entry table per registered type in the guest window (vt_base + 256*t); entry s = thunk address.
 *   - Objects: 16 bytes in the guest window (obj_base + 16*i): [+0 vtable pointer][+4 tag][+8 type][+12 id]. The guest
 *     only ever holds that address. The host side (sa2v_com_obj) keeps the refcount, a host pointer and 4 scratch words.
 *   - Dispatch: decode (type, slot) from the target, take `this` from ECX (THISCALL, Steam) or from the first stack
 *     argument (STDCALL, DirectInput), read `argc` dwords, call the C method, store EAX (and EDX for RET64), pop the
 *     return address and the callee-popped dwords, return the return address as the next guest PC.
 *   - Safety: `this` must be a live object of that type (vtable and tag checked); an unnamed or NULL slot traps BY NAME
 *     ("ISteamFriends slot 3 not implemented"), the same contract as an unbound import. A method's argc is part of its
 *     declaration (a wrong count drifts the caller's stack, see OpenSA2's steam/d3d9 notes): `check_argc` helpers in tests.
 * Types with iunknown=1 get QueryInterface/AddRef/Release for free (slots 0-2) unless they override them.
 */
#ifndef SA2V_COM_H
#define SA2V_COM_H
#include "sa2v_rt.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_COM_BASE      0x00210000u
#define SA2V_COM_STRIDE    16u
#define SA2V_COM_TYPES     32u
#define SA2V_COM_SLOTS     128u        /* IDirect3DDevice9 has 119 */
#define SA2V_COM_END       (SA2V_COM_BASE + SA2V_COM_TYPES * SA2V_COM_SLOTS * SA2V_COM_STRIDE)   /* 0x220000 */
#define SA2V_COM_OBJ_STRIDE 16u
/* 8192 since 2026-11-08 (was 4096): the game's chunk-model cache (guest map at 0x1AF10C4, nodes keyed by display list) creates
 * vertex buffers that live until stage end (host City Escape run: 0 VB destroyed in 6000 frames, ~1580 live after 4000 frames;
 * Jast's playtests hit "object pool full (4096)" after 3.5 and 12 minutes). Guest window: 16 KiB vtables + 16 B per object
 * = 144 KiB, below the chao clone cells at SCRATCH_BASE + 192 KiB (tools/chaojob/make_clones.py: hard limit 11264 objects). */
#define SA2V_COM_MAX_OBJ   8192u
#define SA2V_COM_VT_BYTES  (SA2V_COM_TYPES * SA2V_COM_SLOTS * 4u)       /* 16 KiB of vtables */
#define SA2V_COM_BYTES     (SA2V_COM_VT_BYTES + SA2V_COM_MAX_OBJ * SA2V_COM_OBJ_STRIDE)
#define SA2V_COM_TAG       0xC0A0C0A0u

enum { SA2V_COM_THISCALL = 0, SA2V_COM_STDCALL = 1 };
enum { SA2V_COMF_RET64 = 1 };       /* the method also sets com->ret_hi, which goes to EDX */

typedef struct sa2v_com sa2v_com;
typedef struct sa2v_com_obj sa2v_com_obj;
/* `a` = the stack arguments (not `this`); the method reads them as dwords */
typedef uint32_t (*sa2v_com_fn)(sa2v_rt *rt, sa2v_com_obj *self, const uint32_t *a);

typedef struct { uint8_t slot, argc, flags; const char *name; sa2v_com_fn fn; /* NULL: named, traps by name */ } sa2v_com_method;

typedef struct {
    const char *name;                    /* "ISteamUser" */
    const sa2v_com_method *methods;      /* terminated by name == NULL; must outlive the com */
    uint8_t conv;                        /* SA2V_COM_THISCALL / STDCALL */
    uint8_t iunknown;                    /* slots 0..2 are QueryInterface/AddRef/Release */
    const uint8_t *iid;                  /* 16 bytes, answered by the default QueryInterface, or NULL */
    void (*destroy)(sa2v_com *com, sa2v_com_obj *obj);   /* refcount reached 0 (optional) */
} sa2v_com_type;

struct sa2v_com_obj {
    uint32_t addr;                       /* guest address (what the guest holds) */
    uint8_t  type, live;
    uint32_t refs;
    void    *host;                       /* owner's data */
    uint32_t u[4];                       /* owner's scratch words */
    sa2v_com *com;
};

struct sa2v_com {
    /* the fields every dispatch reads or writes come first, together (one or two cache lines; they used to be spread over
     * ~200 KB of this struct: obj_base at the start, nobjs/calls after the object pool, cur_type/cur_slot after the classes) */
    sa2v_rt *rt;
    uint32_t vt_base, obj_base;          /* guest addresses (default SA2V_SCRATCH_BASE; SA2V_COM_BYTES of window) */
    unsigned nobjs;
    unsigned free_hint;                  /* every object below this index is live: sa2v_com_new scans from here (lowest free slot, same choice as a scan from 0; was O(live objects) per create) */
    uint32_t ret_hi;                     /* EDX for SA2V_COMF_RET64 methods; cleared before every call */
    uint32_t calls;                      /* (per-type counts and cur_type/cur_slot are gone: nothing read them; per
                                          * (type, slot) counts are in fast[t][s].n) */
    /* optional per-type hook, called after every method of that type ran (the D3D9 call recorder hangs here) */
    void (*after[SA2V_COM_TYPES])(sa2v_com *com, sa2v_com_obj *obj, unsigned slot, const sa2v_com_method *m, const uint32_t *args, uint32_t ret);
    sa2v_com_type types[SA2V_COM_TYPES]; unsigned ntypes;
    sa2v_com_obj objs[SA2V_COM_MAX_OBJ];
    /* CoCreateInstance: classes a module can create (XAudio2 later), and a record of every request */
    struct { uint8_t clsid[16]; uint32_t (*create)(sa2v_rt *rt, const uint8_t *iid, uint32_t ppv, void *ctx); void *ctx; } classes[8];
    unsigned nclasses;
    struct { uint8_t clsid[16], iid[16]; uint32_t caller, hr; } cocreate[8]; unsigned ncocreate;
    void *steam;                         /* sa2v_steam state (steam attach) */
    void *input;                         /* sa2v_input state (input attach) */
    void *d3d9;                          /* sa2v_d3d9 state (d3d9 attach) */
    /* method by slot, filled on first use (the linear search over ~120 device methods ran on every D3D call) */
    const sa2v_com_method *mcache[SA2V_COM_TYPES][256];
    /* per (type, slot) everything the dispatcher needs, filled the first time a call resolves to a callable method
     * (sa2v_com_call_rt's fast path; ~47,000 D3D calls a second): the method, how many argument dwords to copy,
     * where they start (4: thiscall, 8: stdcall, `this` first), how many stack bytes the call reads (span), how many
     * bytes the RET pops, whether EDX is returned,
     * whether the method may run without the runtime lock, and how often the fast path ran it (evidence; approximate
     * across cores). 16 bytes on the Vita: one entry per cache-line quarter. The method row is in mcache[type][slot]. */
    struct sa2v_com_fast { sa2v_com_fn fn; uint8_t argc, argoff, ret64, unlocked; uint16_t pop, span; uint32_t n; } fast[SA2V_COM_TYPES][SA2V_COM_SLOTS];
    /* methods that may run WITHOUT the runtime lock in own-core mode (see sa2v_com_allow_unlocked); per type: any of them */
    uint8_t unlocked_ok[SA2V_COM_TYPES][SA2V_COM_SLOTS], unlocked_type[SA2V_COM_TYPES];
    /* unlocked path: the last object validated per type (the device for nearly every D3D call); reset when it is freed.
     * Written only by baton threads for the types the unlocked path serves (own threads never call those types). */
    uint32_t last_self[SA2V_COM_TYPES]; sa2v_com_obj *last_obj[SA2V_COM_TYPES];
};

/* Attach to a runtime (rt->com = com). vt_base 0 = SA2V_SCRATCH_BASE. */
void sa2v_com_attach(sa2v_com *com, sa2v_rt *rt, uint32_t vt_base);
/* Register a type: copies the descriptor, writes its vtable. Returns the type id or -1. */
int  sa2v_com_register(sa2v_com *com, const sa2v_com_type *t);
/* A new object of a type with refcount 1; NULL when the pool is full (also a trap). */
sa2v_com_obj *sa2v_com_new(sa2v_com *com, int type, void *host);
sa2v_com_obj *sa2v_com_lookup(sa2v_com *com, uint32_t guest_addr);     /* live object or NULL */
static inline sa2v_com_obj *sa2v_com_lookup_inline(sa2v_com *com, uint32_t a) {   /* the same, inline (hot D3D9 binds) */
    const uint32_t off = a - com->obj_base, i = off / SA2V_COM_OBJ_STRIDE;    /* a < obj_base wraps: i >= nobjs */
    return (off % SA2V_COM_OBJ_STRIDE) || i >= com->nobjs || !com->objs[i].live ? NULL : &com->objs[i];
}
void sa2v_com_free(sa2v_com *com, sa2v_com_obj *obj);

/* Thunk address helpers */
static inline uint32_t sa2v_com_thunk_addr(unsigned type, unsigned slot) {
    return SA2V_COM_BASE + SA2V_COM_STRIDE * (type * SA2V_COM_SLOTS + slot);
}
int sa2v_com_decode(uint32_t addr, unsigned *type, unsigned *slot);   /* 1 when addr is a COM thunk */
const sa2v_com_method *sa2v_com_find_method(const sa2v_com *com, unsigned type, unsigned slot);

/* The dispatcher for a COM thunk target; same contract as sa2v_import_call (returns the guest PC to continue at,
 * 0 after a trap with the state untouched). */
uint32_t sa2v_com_call_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target);
/* Own-core mode (snd_core=1, D-006): every runtime call from guest code normally runs under the runtime lock, because the
 * sound threads run on other cores at the same time. A method may skip the lock when it touches nothing those threads
 * touch: only its own module's state (the D3D9 state shadow, the GXM backend) and guest memory, never the guest heap, the
 * COM object pool (no create, no Release that can destroy), rt->state / cur_slot / cur_caller / ret_hi, the clock or the
 * scheduler. sa2v_com_allow_unlocked marks such methods of a type by name (returns how many it found); when a type named
 * "IDirect3DDevice9" registers, the audited D3D9 list in sa2v_com.c is applied automatically (sa2v_com_unlocked_off = 1
 * switches the whole mechanism off at run time).
 * sa2v_com_call_unlocked runs a marked method from the fast table WITHOUT writing any shared runtime field; it returns 0
 * (and changes nothing) when the call is not eligible (not marked, not resolved yet, a per-type `after` hook or tracing on,
 * any check that the general path would report), and the caller then takes the locked path. Contract for the caller (the
 * glue): only baton threads (never an own thread) may use it, and an own thread must never call a method of a type in
 * unlocked_type (every IDirect3D* / ID3DX* type: the glue stops the program instead, sa2v_com_type_unlocked). */
extern int sa2v_com_unlocked_off;        /* 1 = never skip the lock (A/B switch; may change at any time) */
int  sa2v_com_allow_unlocked(sa2v_com *com, int type, const char *const *names);
uint32_t sa2v_com_call_unlocked(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target);
/* cheap pre-test for the glue (one load): `target` is a resolved method marked for the unlocked path */
static inline int sa2v_com_maybe_unlocked(const sa2v_com *com, uint32_t target) {
    const uint32_t i = target - SA2V_COM_BASE;
    return com && i < SA2V_COM_END - SA2V_COM_BASE && (&com->fast[0][0])[i / SA2V_COM_STRIDE].unlocked && !sa2v_com_unlocked_off;
}
static inline int sa2v_com_type_unlocked(const sa2v_com *com, uint32_t target) {
    const uint32_t i = target - SA2V_COM_BASE;
    return com && !sa2v_com_unlocked_off && i < SA2V_COM_END - SA2V_COM_BASE && com->unlocked_type[i / SA2V_COM_STRIDE / SA2V_COM_SLOTS];
}

/* One entry point for the translator glue: import thunks and COM thunks (and nothing else; a foreign address traps). */
uint32_t sa2v_thunk_dispatch(void *state, uint8_t *memory, uint32_t target);
uint32_t sa2v_thunk_dispatch_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target);

/* CoCreateInstance support (bound in crt/sa2v_misc.c): an unregistered class answers REGDB_E_CLASSNOTREG (0x80040154) and a null *ppv */
int sa2v_com_register_class(sa2v_com *com, const uint8_t clsid[16],
                            uint32_t (*create)(sa2v_rt *rt, const uint8_t *iid, uint32_t ppv, void *ctx), void *ctx);

/* Steam interfaces (com/sa2v_steam.c): registers ISteamApps/User/Utils/Friends/UserStats, binds the five getters. */
typedef struct {
    sa2v_com *com;
    int      t_apps, t_user, t_utils, t_friends, t_stats;
    sa2v_com_obj *o_apps, *o_user, *o_utils, *o_friends, *o_stats;
    uint64_t steam_id;                   /* GetSteamID: a placeholder id, labelled as such */
    uint32_t app_id;                     /* recorded from BIsSubscribedApp, else SA2V_STEAM_APPID */
    uint32_t game_language_va;           /* "english" in the arena */
    /* counters (tests / evidence) */
    uint32_t getters, subscribed_asks, dlc_asks, stat_declined, stat_recorded, callbacks_never_delivered;
    uint32_t last_asked_app, last_asked_dlc;
} sa2v_steam;
#define SA2V_STEAM_APPID 213610u             /* Steam's public app id of Sonic Adventure 2; HYPOTHESIS: the image passes its own id */
#define SA2V_STEAM_ID_DEFAULT 0x0110000100000001ull
int sa2v_steam_attach(sa2v_steam *st, sa2v_com *com);

#ifdef __cplusplus
}
#endif
#endif
