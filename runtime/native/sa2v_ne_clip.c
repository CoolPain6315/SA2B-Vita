/* sa2v_ne_clip.c: lean native ClipObject (0x488C80) for EVERY translated caller (docs/NATIVE_OBJECTS.md).
 *
 * The game's most-called object-pass service (100+ callers: nearly every SET object MainSub begins with it; 1.12 ms/frame self on Dry Lagoon in the pt118
 * profile) is already a native, but the x86c transliteration (sa2v_native_logic5.c body_488c80) carries the x87 stack emulation and the r24 rounding helper
 * per operation. ne_clip_object (sa2v_ne_obj.c) is the same decision in plain float code (3 position loads + a handful of float ops per reference, the
 * early-outs of the guest), verified on the Vita through the native objects 0..3 (docs/NATIVE_ENGINE.md section 6/9, Vita verify runs 0 bad).
 * This file puts it behind `--wrap=sub_488c80`:
 *   ne_clip=0 (default)  the original native sub_488c80 (nothing changes)
 *   ne_clip=1            the lean version: usercall EDX = task, float range at [esp+4], EAX = 1 (clipped: MainSub = DeleteObject_) / 0, EBX/ESI/EDI/EBP untouched
 *   ne_clip=2            verify: the lean version runs first on the real input (MainSub written back afterwards), the original runs second and stays authoritative;
 *                        EAX and [task+0x10] are compared (shutdown line `NE clip wrap: ... verify N bad M`)
 * Control word other than PC24 / PC53 with round-to-nearest -> the original (counted). Live switch: ab_live=ne_clip=0/1. */
#include "sa2v_ne.h"
#include <stdio.h>

int sa2v_ne_clip;
#ifdef SA2V_NE_CLIP_ALIAS
/* native-int1: the Vita build keeps ONE lean ClipObject path, the world-query one (sa2v_wq.c, wq bit 1, Vita-measured: wq=7 +2.94 % DL); the
 * ne_clip key is an alias: 1 = wq bit 1, 2 = wq bits 1 + 16 (verify). No --wrap=sub_488c80 in this build (no extra call layer). The emitters
 * (ne_obj bits 5-7) keep calling ne_clip_object directly, independent of the key. */
extern int sa2v_wq;
static int clip_alias_bits;
int sa2v_ne_set_clip(int v) {
    if (v < 0 || v > 2) return -1;
    sa2v_wq &= ~clip_alias_bits; clip_alias_bits = 0;
    if (v) { const int want = v == 2 ? 17 : 1; clip_alias_bits = want & ~sa2v_wq; sa2v_wq |= want; }
    sa2v_ne_clip = v; return 0;
}
void sa2v_ne_clip_report(void (*sink)(const char *)) {
    if (!sa2v_ne_clip) return;
    char b[120]; snprintf(b, sizeof b, "NE clip: ne_clip=%d is an alias of wq bit 1%s (wq=%d); the report is the WQ line", sa2v_ne_clip, sa2v_ne_clip == 2 ? " + verify 16" : "", sa2v_wq); sink(b);
}
#else
#ifndef SA2V_NE_CLIP_STUB
void *__real_sub_488c80(void *state, uint32_t pc, void *memory);
#endif
#ifdef SA2V_NE_CLIP_STUB   /* host harness without NE_CLIPWRAP: nothing is wrapped; __real_ just forwards to the original so the file links */
void *sub_488c80(void *state, uint32_t pc, void *memory);
void *__real_sub_488c80(void *state, uint32_t pc, void *memory) { return sub_488c80(state, pc, memory); }
#endif
#ifdef SA2V_NE_CLIP_HOST   /* tools/native/build_host.sh NE_CLIPWRAP=1: no --wrap on the host linker, the wrapper simply is sub_488c80 */
#define __wrap_sub_488c80 sub_488c80
#endif
static struct { uint64_t native, fallback, verify, bad, bad_eax, bad_main; uint32_t first_task, first_n, first_t; } k;

void *__wrap_sub_488c80(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_ne_clip == 0, 1)) return __real_sub_488c80(state, pc, memory);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp = ne_rd32(s + NE_ESP);
    const uint16_t cw = ne_rd16(s + NE_CW);
    const unsigned pcb = (cw >> 8) & 3u;
    if (__builtin_expect((cw & 0xC00u) != 0 || (pcb != 0 && pcb != 2), 0)) { k.fallback++; return __real_sub_488c80(state, pc, memory); }
    ne_poll(s, g, esp - 0x10);   /* the function entry the translated sub would have polled at */
    ne_wr32(s + NE_ESP, esp);    /* a yield leaves ESP at the poll frame (esp - 0x10): the original called in verify mode (and any later read of ESP) needs the entry value back. Missing in nobj2: ne_clip=2 hung at ~38 s, the first preemption */
    const uint32_t task = ne_rd32(s + NE_EDX);
    const float range = ne_rdf(g + esp + 4);
    ne_ctx c = { .s = state, .g = g, .sp = esp - 0x40 };
    if (__builtin_expect(sa2v_ne_clip == 2, 0)) {
        const uint32_t main0 = ne_rd32(g + task + 0x10);
        c.dry = 1;
        const uint32_t rn = (uint32_t)ne_clip_object(&c, task, range);
        c.dry = 0;
        const uint32_t main_n = ne_rd32(g + task + 0x10);
        ne_wr32(g + task + 0x10, main0);
        void *ret = __real_sub_488c80(state, pc, memory);
        const uint32_t rt = ne_rd32(s + NE_EAX), main_t = ne_rd32(g + task + 0x10);
        k.verify++;
        if (rn != rt) { k.bad++; k.bad_eax++; if (!k.first_task) { k.first_task = task; k.first_n = rn; k.first_t = rt; } }
        else if (main_n != main_t) { k.bad++; k.bad_main++; if (!k.first_task) { k.first_task = task; k.first_n = main_n; k.first_t = main_t; } }
        return ret;
    }
    k.native++;
    ne_wr32(s + NE_EAX, (uint32_t)ne_clip_object(&c, task, range));
    ne_wr32(s + NE_ESP, esp + 4);   /* the function's own `ret` */
    return memory;
}

int sa2v_ne_set_clip(int v) { if (v < 0 || v > 2) return -1; sa2v_ne_clip = v; return 0; }
void sa2v_ne_clip_report(void (*sink)(const char *)) {
    if (!sa2v_ne_clip && !k.native && !k.verify && !k.fallback) return;
    char b[300];
    snprintf(b, sizeof b, "NE clip wrap: ne_clip=%d native %llu fallback(CW) %llu verify %llu bad %llu (EAX %llu, MainSub %llu) first task %08x native %08x translated %08x", sa2v_ne_clip,
             (unsigned long long)k.native, (unsigned long long)k.fallback, (unsigned long long)k.verify, (unsigned long long)k.bad, (unsigned long long)k.bad_eax, (unsigned long long)k.bad_main, k.first_task, k.first_n, k.first_t);
    sink(b);
}
#endif   /* SA2V_NE_CLIP_ALIAS */
