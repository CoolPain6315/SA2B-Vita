/* sa2v_cwentry.c: see sa2v_cwentry.h. */
#include "sa2v_cwentry.h"

static int state;
static unsigned frames;

void sa2v_cwentry_begin(void) { state = SA2V_CWE_MAIN; frames = 0; }
int sa2v_cwentry_state(void) { return state; }
void sa2v_cwentry_cancel(void) { state = SA2V_CWE_IDLE; frames = 0; }

sa2v_cwe_step_t sa2v_cwentry_step(int screen, int cur, int stage_target) {
    sa2v_cwe_step_t r = { 0, -1 };
    if (state == SA2V_CWE_IDLE) return r;
    if (++frames > SA2V_CWE_TIMEOUT) { sa2v_cwentry_cancel(); return r; }
    const int press = frames % SA2V_CWE_PERIOD == 0;       /* press edge on one frame in SA2V_CWE_PERIOD */
    switch (screen) {
    case SA2V_CWE_SCR_MAIN:
        if (state == SA2V_CWE_PICKER) { sa2v_cwentry_cancel(); return r; }   /* back on the main menu: done */
        if (state != SA2V_CWE_MAIN) { sa2v_cwentry_cancel(); return r; }
        if (cur != 0) r.set_cursor = 0;                    /* 1P PLAY */
        else if (press) r.input = SA2V_CWE_OK;
        return r;
    case SA2V_CWE_SCR_LIST:
        if (state == SA2V_CWE_MAIN) state = SA2V_CWE_LIST;
        if (state != SA2V_CWE_LIST) { sa2v_cwentry_cancel(); return r; }
        if (press) r.input = cur == SA2V_CWE_LIST_STAGE_SELECT ? SA2V_CWE_OK : cur > SA2V_CWE_LIST_STAGE_SELECT ? SA2V_CWE_LEFT : SA2V_CWE_RIGHT;
        return r;
    case SA2V_CWE_SCR_STAGE:
        if (state == SA2V_CWE_LIST) state = SA2V_CWE_STAGE;
        if (state == SA2V_CWE_PICKER) {                    /* the picker was cancelled: B back to the main menu */
            if (press) r.input = SA2V_CWE_BACK;
            return r;
        }
        if (state != SA2V_CWE_STAGE || stage_target < 0) { sa2v_cwentry_cancel(); return r; }
        if (cur != stage_target) r.set_cursor = stage_target;
        else if (press) r.input = SA2V_CWE_OK;
        return r;
    case SA2V_CWE_SCR_PICKER:
        if (state == SA2V_CWE_STAGE) { state = SA2V_CWE_PICKER; frames = 0; }
        return r;                                          /* the player chooses */
    default:
        return r;                                          /* transition frames: wait (the timeout ends a stuck entry) */
    }
}

/* ---- direct path */
int sa2v_cwentry_direct = 1;
const uint8_t sa2v_cwe_picks[SA2V_CWE_NPICKS] = { 0, 2, 4, 1, 3, 5, 0 | SA2V_CWE_PICK_ALT, 1 | SA2V_CWE_PICK_ALT,
                                                  4 | SA2V_CWE_PICK_ALT, 5 | SA2V_CWE_PICK_ALT };

int sa2v_cwe_action(int menu_result) {
    /* SA2V_MENU_NONE 0, MOVED 1, CONFIRM 2, CANCEL 3, REFUSED 4 (sa2v_menu.h; not included: this file stays pure) */
    return menu_result == 2 ? SA2V_CWE_ACT_START : menu_result == 3 ? SA2V_CWE_ACT_CLOSE : SA2V_CWE_ACT_NONE;
}

int sa2v_cwe_base_char(int pick) {
    for (int i = 0; i < SA2V_CWE_NPICKS; i++) if (sa2v_cwe_picks[i] == pick) return pick & 7;
    return -1;
}

/* Evidence (Steam sonic2app.exe.unpacked.exe, llvm-objdump 2026-11-04):
 *  - The stage select's Chao World start, 0x678250 (called from the stage select's panel confirm at 0x672A93), stores
 *    [0x1934B84]=previous level, [0x1748B94]=0 when it was 1, level word [0x1934B70]=0x5A, CurrentCharacter [0x1934B80] (table
 *    0xC75368, 6 -> Tails 2, 7 -> Eggman 3), three zero bytes [0x174AFE0/DE/C0] and [0x174B044]=4; its caller (0x672AA3..B5) then
 *    stores [0x1DEB320]=[0x1DEB31E]=[0x1DEB31F]=0 and [0x1DEB321]=1. It does NOT write [0x174B017].
 *  - [0x174B017] (the "Chao World entry mode") decides the Chao area: the Chao World init 0x52ACF2 switches on it and stores the
 *    next Chao stage [0x134062C]: value 0 (and the -1 of a fresh game, written at 0x434533) -> 7, value 1 -> 8, value 2 -> 0xB.
 *    Every menu init writes 0 (0x6707A3), and the real Chao World entry of the menus (0x67250E handler: ..., [0x174B017]=0 at
 *    0x67257C, [0x174B044]=4 at 0x672582) leaves 0, so the stage select's tile reaches area 7 (the garden, as Jast's walk proves).
 *  - Attempt 1 copied the action 0x665766 (switch case 2 of the byte at [cursor + 0x5C] in 0x665740) because it also sets level 0x5A,
 *    mode 4 and [0x1DEB321]=1. That action ends with [0x174B017]=1 (0x6657CC), the same value the two-player menu stores for its
 *    item 4 (0x66A9F7: 1 + (item == 5)): it is the Chao RACE entry, area 8. Jast's test of 553af6e0 landed in a Chao race. VERIFIED
 *    by the addresses above (static); the next run's "Chao World entry area" log line proves it on the Vita.
 *  - [0x174B044] is the NEXT game mode: the GameModeHandler (0x4344EE) copies it to the game mode [0x174B040]; 4 = StartLevel
 *    (sa2v_bootstage.c bst_start writes mode 4 directly the same way). */
int sa2v_cwe_start_plan(int pick, uint32_t level_now, uint32_t net_flag, sa2v_cwe_write_t out[SA2V_CWE_PLAN_MAX]) {
    const int base = sa2v_cwe_base_char(pick);
    if (base < 0) return 0;
    int n = 0;
#define W(a, v, s) do { out[n].addr = (a); out[n].value = (v); out[n].size = (s); n++; } while (0)
    W(0x01DEB320u, 0, 1); W(0x01DEB31Eu, 0, 1); W(0x01DEB31Fu, 0, 1); W(0x01DEB321u, 1, 1);
    W(0x01934B84u, level_now & 0xFFFFu, 2);                   /* the level we came from */
    if (net_flag == 1) W(0x01748B94u, 0, 4);
    W(0x01934B70u, 90, 2);                                    /* CurrentLevel = Chao World */
    W(0x01934B80u, (uint32_t)base, 4);                        /* CurrentCharacter (alternates: their base; LoadCharacters swaps) */
    W(0x0174AFE0u, 0, 1); W(0x0174AFDEu, 0, 1); W(0x0174AFC0u, 0, 1);
    W(0x0174B017u, 0, 1);                                     /* Chao World entry mode 0 = area 7 (the garden); 1 would be the race entry (0x665766) */
    W(0x0174B044u, 4, 4);                                     /* next game mode = StartLevel: last, as the game does */
#undef W
    return n;
}
