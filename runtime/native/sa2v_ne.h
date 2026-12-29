/* sa2v_ne.h: native engine ("ne") core: the task (ObjectMaster) system run natively, with a registry of natively
 * implemented object subs (docs/NATIVE_ENGINE.md).
 *
 * Guest ObjectMaster (SA2 PC 2012 exe, layout per SA2 Mod Loader SA2Structs.h "struct ObjectMaster", verified against the
 * disassembly of 0x46F610/0x46F680/0x46F720/0x46F8C0/0x470010): +0 prev, +4 next (circular lists), +8 parent, +0xC child list,
 * +0x10 MainSub, +0x14 DisplaySub, +0x18 DeleteSub, +0x1C DisplaySub_Delayed1, +0x20 Delayed2, +0x24 Delayed3, +0x28 Delayed4,
 * +0x2C reserved, +0x30 SETData / OBJ_CONDITION* ("ocp": +2 flags, +0xC clip range), +0x34 Data1 (EntityData1: +0 Action, +1 NextAction,
 * +4 Status, +6 Timer, +8 Rotation, +0x14 Position, +0x20 Scale, +0x2C Collision), +0x38 Data2, +0x3C UnknownA, +0x40 Data2 union, +0x44 Name.
 *
 * ne_tasks (run.cfg ne_tasks=N, live ab_live): 1 = native object pass (0x46F8C0 + child walker 0x470CC0) AND native display walk
 * (0x470010 and the child walkers 0x46F920..0x46FAB0); 2 = object pass only; 4 = display walk only; 0 = the translated walks.
 * ne_obj (run.cfg ne_obj=MASK, live): bit i enables registry entry i (runtime/native/sa2v_ne_obj.c); main-sub entries need the object
 * pass native, display-sub entries the display walk native.
 * ne_verify (run.cfg ne_verify=1, live): every registered native sub call also runs the translated sub on the same input and compares
 * the declared write set (the translated result is always the one kept); NEVERIFY counters at shutdown. */
#ifndef SA2V_NE_H
#define SA2V_NE_H
#include <stdint.h>
#include <string.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define NE_ESP VITA_ESP
#  define NE_EAX VITA_EAX
#  define NE_ECX VITA_ECX
#  define NE_EDX VITA_EDX
#  define NE_ESI VITA_ESI
#  define NE_EDI VITA_EDI
#  define NE_EBX VITA_EBX
#  define NE_EBP VITA_EBP
#  define NE_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define NE_ESP HOST_ESP
#  define NE_EAX HOST_EAX
#  define NE_ECX HOST_ECX
#  define NE_EDX HOST_EDX
#  define NE_ESI HOST_ESI
#  define NE_EDI HOST_EDI
#  define NE_EBX HOST_EBX
#  define NE_EBP HOST_EBP
#  define NE_CW  HOST_FPU_CW
#endif

typedef uint32_t __attribute__((may_alias, aligned(1))) ne_u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) ne_u16u;
typedef float __attribute__((may_alias, aligned(1))) ne_f32u;
typedef double __attribute__((may_alias, aligned(1))) ne_f64u;
static inline uint32_t ne_rd32(const uint8_t *p) { return *(const ne_u32u *)p; }
static inline void ne_wr32(uint8_t *p, uint32_t v) { *(ne_u32u *)p = v; }
static inline uint16_t ne_rd16(const uint8_t *p) { return *(const ne_u16u *)p; }
static inline void ne_wr16(uint8_t *p, uint16_t v) { *(ne_u16u *)p = v; }
static inline float ne_rdf(const uint8_t *p) { return *(const ne_f32u *)p; }
static inline void ne_wrf(uint8_t *p, float v) { *(ne_f32u *)p = v; }
static inline double ne_rdd(const uint8_t *p) { return *(const ne_f64u *)p; }

/* the native call context: CPU state, guest memory base, and the guest stack pointer native code may build frames below */
typedef struct { void *s; uint8_t *g; uint32_t sp; int dry; uint32_t dry_calls, dry_last; int fell_back; } ne_ctx;   /* dry: verify mode, guest calls are skipped and counted */

/* a native object sub: task = the ObjectMaster's guest address */
typedef void (*ne_sub_fn)(ne_ctx *c, uint32_t task);

enum { NE_SLOT_MAIN = 0, NE_SLOT_DISP = 1, NE_NSLOT = 2 };
/* write set a verify run compares: base 0 = absolute guest address, 1 = task + off, 2 = [task+0x34] (Data1) + off, 3 = [task+0x30] + off */
typedef struct { uint8_t base; uint16_t len; uint32_t off; } ne_wr;
#define NE_MAXWR 6

typedef struct {
    uint32_t va;          /* the guest sub this natively replaces */
    uint8_t slot;         /* NE_SLOT_* */
    uint8_t bit;          /* ne_obj bit (1u << bit) */
    uint8_t float_tol;    /* verify compares the write set as floats with a relative tolerance when set */
    uint8_t relax_tick;   /* the sub is on the relax_tick list (sa2v_relax_tick_list.h): its --wrap skip logic only exists on the translated path, so the native is not used while relax_tick > 1 */
    ne_sub_fn fn;
    const char *name;
    ne_wr wr[NE_MAXWR];
    uint32_t calls_native, calls_verify, mismatches, bad_bytes, changed, fallbacks, dry_guest_calls;   /* changed: verify calls where the translated sub changed the write set (coverage of the interesting path) */
} ne_entry;

extern int sa2v_ne_tasks;         /* run.cfg ne_tasks= */
#define NE_OBJ_ON()  (sa2v_ne_tasks & 3)
#define NE_DISP_ON() (sa2v_ne_tasks & 5)
extern unsigned sa2v_ne_obj;      /* run.cfg ne_obj= */
extern int sa2v_ne_verify;        /* run.cfg ne_verify= */

/* sa2v_ne_obj.c: the registry (static table), looked up by (slot, va) */
ne_entry *sa2v_ne_find(unsigned slot, uint32_t va);
unsigned sa2v_ne_nentries(void);
ne_entry *sa2v_ne_entry(unsigned i);

/* calling guest code from a native sub (cdecl: arguments on the stack, result in EAX; usercall EDX variant for ClipObject-style
 * subs); the guest stack grows down from c->sp, which the call does not change */
void *__remill_function_call(void *, uint32_t, void *);
uint32_t ne_call_cdecl(ne_ctx *c, uint32_t va, unsigned nargs, const uint32_t *args);
uint32_t ne_call_edx(ne_ctx *c, uint32_t va, uint32_t edx, unsigned nargs, const uint32_t *args);
/* usercall with ESI / EDI / EDX inputs (sound slot functions 0x437260 / 0x437f60 ...): EBX / ESI / EDI / EBP are saved and restored around the call (the translated callers keep them) */
uint32_t ne_call_regs(ne_ctx *c, uint32_t va, uint32_t esi, uint32_t edi, uint32_t edx, unsigned nargs, const uint32_t *args);

/* cooperative preemption (tools/x87sem/preempt.py): the translated code tests sa2v_preempt_flag at the ENTRY of every lifted function and yields to the
 * scheduler (ADX / sound / loader thread handoff). The native walks poll at their own entry and before every native sub (= a function entry the
 * translated code would have polled at); the translated callbacks keep their own entry polls. `esp` = a valid guest frame for the yielding thread. */
extern volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *state);
static inline __attribute__((always_inline)) void ne_poll(void *s, uint8_t *g, uint32_t esp) {
    if (__builtin_expect(sa2v_preempt_flag != 0, 0)) { (void)g; ne_wr32((uint8_t *)s + NE_ESP, esp); sa2v_preempt(s); }
}

/* native camera (sa2v_ne_cam.c, registry bit 4 = 0x4EB8E0): run.cfg ne_cam= 0 translated, 1 native, 2 verify */
extern int sa2v_ne_cam;
int sa2v_ne_set_cam(int v);
int sa2v_ne_cam_sub(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark);   /* 1 = handled (native / verify), 0 = make the plain guest call */
void sa2v_ne_cam_report(void (*sink)(const char *));
#define NE_CAM_BIT 4u

/* native object display (sa2v_objd.c, branch native-objdisp): run.cfg objd= 0 off, 1 native, 2 verify; entry from the display walk and
 * the sorted display with the guest frame built ([E0] return address, [E0 + 4] task); 1 = handled */
extern int sa2v_objd, sa2v_objd_nowrap;
int sa2v_objd_run(void *state, void *memory, uint32_t target, uint32_t E0);
int sa2v_objd_covers(uint32_t va);   /* one of the covered callbacks */
int sa2v_objd_set(int v);
/* native Dry Lagoon butterflies display 0x647B30 (sa2v_bfly.c, branch ov26-bfly): run.cfg bfly_nat= 0 off, 1 native on main, 3 verify (2 reserved: packet) */
extern int sa2v_bfly_nat;
int sa2v_bfly_run(void *state, void *memory, uint32_t E0);
int sa2v_bfly_set(int v);
void sa2v_bfly_report(void (*sink)(const char *), double frames);
void sa2v_objd_report(void (*sink)(const char *), double frames);
/* the walks */
void *sa2v_ne_run_list(void *state, uint32_t pc, void *memory);   /* replaces 0x46F8C0 (cdecl idx) */
void *sa2v_ne_display(void *state, uint32_t pc, void *memory);    /* replaces 0x470010 */

/* counters / reporting */
void sa2v_ne_boot_log(void (*sink)(const char *));
void sa2v_ne_report(void (*sink)(const char *), double frames);
void sa2v_ne_frame(void);
int sa2v_ne_set_tasks(int v);        /* live setters (abl_*): return 0 ok */
int sa2v_ne_set_obj(unsigned v);
int sa2v_ne_set_verify(int v);
int sa2v_ne_set_prof(int v);
extern int sa2v_ne_clip;             /* run.cfg ne_clip=: 0 original native ClipObject, 1 lean native (sa2v_ne_clip.c, --wrap=sub_488c80), 2 verify */
int sa2v_ne_set_clip(int v);
void sa2v_ne_clip_report(void (*sink)(const char *));         /* ne_prof=1: per-sub (slot, va) call counts + inclusive time, NEPROF lines at shutdown */
extern int sa2v_ne_prof;

/* host test aid (not built for the Vita): verify-mode input fuzzing around the interesting boundaries of each native (SA2V_NE_FUZZ=1 in tools/native) */
extern int sa2v_ne_fuzz;
void sa2v_ne_fuzz_begin(ne_ctx *c, const ne_entry *e, uint32_t task, uint8_t *save);   /* perturbs the inputs; `save` (>= 64 bytes) receives what sa2v_ne_fuzz_end restores */
void sa2v_ne_fuzz_end(ne_ctx *c, const ne_entry *e, uint32_t task, const uint8_t *save);

/* shared native helpers (sa2v_ne_obj.c) */
int ne_clip_object(ne_ctx *c, uint32_t task, float range);   /* 0x488C80 ClipObject(task=EDX, float range): 1 = clipped (MainSub set to DeleteObject) */
#endif
