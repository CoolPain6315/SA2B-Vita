/* sa2v_hedgepanel.c: Modern Grinding + No Low Enemy Bounces (options modern_grind / no_low_bounce; on in Definitive
 * Edition, off in the classic versions). Optional rail grinding and consistent homing bounce physics fixes (
 * no source published); nothing copied: reimplemented from our own disassembly of
 * game-files/steam/sonic2app.exe.unpacked.exe (xcrun llvm-objdump, 2026-10-30). Both wrappers sit in code that only
 * Sonic_Main (shared by Sonic, Shadow, Amy, Metal Sonic) reaches; Knuckles/Rouge/mechs/Super forms are untouched.
 *
 * MODERN GRINDING (wrapper of 0x725F30, the grind physics; the original is linked renamed hpg_725f30)
 *   VERIFIED: Sonic_Main's physics switch (jump table 0x7197B4, case 0x47 -> 0x71834B) calls 0x725F30 at 0x718359 with
 *     cdecl (data1, data2, co2, SonicCharObj2 = co2); action 0x47 = grinding (rail entry 0x72261F sets action 0x47 and
 *     animation 0x68 or 0x6C). Animations: 0x68/0x69 and 0x6C/0x6D = the two stances leaning left/right, +2 = crouched
 *     (Action_Held 0x1DEFBF0[p]: 0x7260D8 crouch, 0x72629D stand up), 0x70/0x71 = lost balance, hanging on the side.
 *   VERIFIED: 0x726A7D..0x726BD2: when the lean (animation frame co2+0x184) passes a fraction of the animation's length,
 *     the function requests 0x70 (from 0x68/0x6C/0x6A/0x6E) or 0x71 (from the others) and adds to the balance timer
 *     SonicCharObj2+0x360; otherwise it clears that timer (0x726BD7). While hanging (0x726BE9..) it decelerates (co2+0x58
 *     = +-slow_down 0x104) until it recovers. Sonic_RunsActions action 0x47 (0x71A704): timer > 0x78 -> rotate 90 degrees
 *     and fall off the rail (action 0x0A).
 *   Change: when the call requested 0x70/0x71, this wrapper requests what the frame would have requested without the
 *     balance check (the stance's crouch / stand-up rule, else the request it found) and clears the timer as the game's
 *     own no-hang path does. So no hanging, no hang slow-down, no fall-off; rail ends, jumps, tricks, damage unchanged.
 *     Lean poses stay (they never move the player off the rail line: the position follows the rail path).
 * NO LOW ENEMY BOUNCES (wrapper of 0x46C020, set player velocity; the original is linked renamed hpb_46c020)
 *   VERIFIED: a homing-attack hit (action 0x0D, 0x71BC0F; and action 0x57, 0x71C45A) sets action 6 (jump), animation
 *     0x65..0x67 and co2+0x364 = -1, then 0x71C4BB..0x71C564 sets the bounce velocity (up 2.5) by calling 0x46C020 with
 *     ECX = player number (return address 0x71C569; skipped for objects whose collision word is non-zero or with a zero
 *     vector). In action 6 (0x71AFCF) the jump-hold boost speed.y += jmp_addit(co2+0xF8) * 0.8 applies while 0x45AC50
 *     says so: Jump_Held 0x1DEFAA4[p] and the jump timer co2+0x12 (u16, counts up while held) < jump2_timer co2+0xC0.
 *     Only Sonic_CheckJump (0x721C6C / 0x721D91 / 0x722086) and a few other jumps clear co2+0x12; the homing bounce does
 *     not, so after a normal jump the timer has usually run out and the bounce stays low.
 *   Change: at that one call site (return address checked) co2+0x12 = 0, so holding jump through the bounce gives the
 *     full (high) bounce. Homing re-targeting in action 6 is driven by Jump_Pressed (0x71AEB9 -> 0x720E00 -> action 0x0D)
 *     and never reads co2+0x12 (its only reader is 0x45AC50), so attack -> bounce -> next homing chains as before. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_hedgepanel.h"

#define HP_ACT_GRIND     0x47
#define HP_ANIM_HANG_L   0x70
#define HP_ANIM_HANG_R   0x71
#define HP_ACTION_HELD   0x01DEFBF0u   /* char Action_Held[4] (B|X held, 0x442430) */
#define HP_MAINCHAROBJ2  0x01DE9600u   /* CharObj2Base *MainCharObj2[4] (0x46C02F) */
#define HP_BOUNCE_RET    0x0071C569u   /* return address of the homing bounce's call 0x71C564 -> 0x46C020 */

int sa2v_modern_grind, sa2v_no_low_bounce;
volatile uint32_t sa2v_hp_grind_fixes, sa2v_hp_bounce_resets;
void (*sa2v_hedgepanel_log)(const char *line);

static int hp_lean(int a) { return a >= 0x68 && a <= 0x6F; }

int sa2v_hp_grind_next(int opt, int action, int cur, int next_entry, int next_after, int action_held) {
    if (!opt || action != HP_ACT_GRIND) return -1;
    if (next_after != HP_ANIM_HANG_L && next_after != HP_ANIM_HANG_R) return -1;
    if (hp_lean(cur)) {                                     /* the balance check fired this frame */
        const int crouched = (cur & 2) != 0;                /* 0x6A 0x6B 0x6E 0x6F */
        int n;
        if (action_held && !crouched) n = cur + 2;          /* 0x7260D8: crouch request */
        else if (!action_held && crouched) n = cur - 2;     /* 0x72629D: stand-up request */
        else n = next_entry;                                /* no request made earlier in the frame */
        return hp_lean(n) ? n : cur;
    }
    /* already hanging (option switched on mid-hang, or an event set 0x70/0x71): recover as the game does (0x726C13) */
    return next_after == HP_ANIM_HANG_L ? (action_held ? 0x6A : 0x68) : (action_held ? 0x6B : 0x69);
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

int sa2v_hp_grind_after(uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, uint16_t next_entry, int opt) {
    if (!opt || !data1 || !co2 || !sco2) return 0;
    const int p = (int8_t)g[co2];
    if (p < 0 || p > 3) return 0;
    const int n = sa2v_hp_grind_next(opt, (int8_t)g[data1], (int16_t)rd16(g + co2 + 0x178), (int16_t)next_entry,
                                     (int16_t)rd16(g + co2 + 0x176), g[HP_ACTION_HELD + (uint32_t)p] != 0);
    if (n < 0) return 0;
    wr16(g + co2 + 0x176, (uint16_t)n);
    wr16(g + sco2 + 0x360, 0);                              /* as the no-hang path 0x726BD7 */
    return 1;
}

int sa2v_hp_bounce_decide(int opt, uint32_t ret, uint32_t ecx_pnum, uint32_t tbl_co2, uint32_t ebp_co2) {
    return opt && ret == HP_BOUNCE_RET && ecx_pnum <= 3 && tbl_co2 != 0 && tbl_co2 == ebp_co2;
}

int sa2v_hp_bounce_apply(uint8_t *g, uint32_t ret, uint32_t ecx, uint32_t ebp, int opt) {
    if (!opt || ret != HP_BOUNCE_RET || ecx > 3) return 0;  /* any other caller: nothing read */
    const uint32_t co2 = rd32(g + HP_MAINCHAROBJ2 + 4u * ecx);
    if (!sa2v_hp_bounce_decide(opt, ret, ecx, co2, ebp) || (uint32_t)(int8_t)g[co2] != ecx) return 0;
    wr16(g + co2 + 0x12, 0);
    return 1;
}

#if !defined(SA2V_HEDGEPANEL_TEST)
#include "sa2v_guestcall.h"

static void hp_log(const char *what, uint32_t n, int pnum) {
    if (!sa2v_hedgepanel_log || n > 20) return;             /* hardware evidence; the cap bounds the log */
    char m[96]; snprintf(m, sizeof m, "RAILBOUNCE %s (#%u, player %d)", what, (unsigned)n, pnum);
    sa2v_hedgepanel_log(m);
}

#if defined(SA2V_HP_GRIND)
/* grind physics 0x725F30, cdecl (data1, data2, co2, SonicCharObj2); the translated body is linked renamed hpg_725f30 */
void *hpg_725f30(void *state, uint32_t pc, void *memory);
/* feature path out of line: the off path stays a load + compare + tail jump (docs/features/DE_ZERO_COST.md) */
static __attribute__((noinline)) void *hpg_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t esp = gc_rd32((uint8_t *)state + GC_ESP);
    const uint32_t data1 = GM32(g, esp + 4u), co2 = GM32(g, esp + 0xCu), sco2 = GM32(g, esp + 0x10u);
    const uint16_t next0 = co2 ? gc_rd16(g + co2 + 0x176) : 0;
    void *r = hpg_725f30(state, pc, memory);
    if (sa2v_hp_grind_after(g, data1, co2, sco2, next0, 1)) hp_log("grind: balance loss blocked", ++sa2v_hp_grind_fixes, (int8_t)g[co2]);
    return r;
}
void *sub_725f30(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sa2v_modern_grind, 1)) return hpg_725f30(state, pc, memory);
    return hpg_on(state, pc, memory);
}
#endif

#if defined(SA2V_HP_BOUNCE)
/* set player velocity 0x46C020 (ECX = player, 3 floats on the stack, plain ret); linked renamed hpb_46c020 */
void *hpb_46c020(void *state, uint32_t pc, void *memory);
static __attribute__((noinline)) void *hpb_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t ecx = gc_rd32(s + GC_ECX);
    if (sa2v_hp_bounce_apply(g, GM32(g, gc_rd32(s + GC_ESP)), ecx, gc_rd32(s + GC_EBP), 1))
        hp_log("homing bounce: jump timer reset", ++sa2v_hp_bounce_resets, (int)ecx);
    return hpb_46c020(state, pc, memory);
}
void *sub_46c020(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sa2v_no_low_bounce, 1)) return hpb_46c020(state, pc, memory);
    return hpb_on(state, pc, memory);
}
#endif
#endif
