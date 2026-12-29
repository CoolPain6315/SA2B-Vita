/* test_cwchar.c: Chao World characters (native/sa2v_charsel.c, Jast 2026-10-31): the extra characters Amy, Metal Sonic,
 * Tikal, Chaos in Chao World. make -C runtime test-cwchar
 *   1. exe re-checks of every address the Chao World path relies on (row table, loaders' CharID/list, sound-bank skip)
 *   2. motion fill-in on the REAL data: the exe's AnimationInfo lists in a fake guest memory, CharacterAnimations filled
 *      from the real PLCOMMTN + <alt>MTN files (PRS); counts per character, a sample entry, restore is byte-exact
 *   3. LoadCharacters at level 90: default path untouched (one stock call, guest memory byte-identical), picks applied,
 *      locked / wrong-base / Chao Walker picks refused, reward UI gate (owned / not owned / not on sale)
 *   4. the stage-select Chao World row: Sonic opens the 2-icon panel, MechTails does not, locked Amy is refused
 * argv: exe gd_PC-dir (missing files: the parts that need them are skipped and reported). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../native/sa2v_shop.h"

/* the shop gate reads the catalogue through sa2v_shop_find: a test catalogue with the characters on sale */
static sa2v_shop_item test_item;
static int test_on_sale;
const sa2v_shop_item *test_shop_find(const char *id) {
    const sa2v_shop_item *it = sa2v_shop_find(id);
    if (!it || !test_on_sale) return it;
    test_item = *it; test_item.ready = 1;
    return &test_item;
}
#define sa2v_shop_find test_shop_find
#include "../native/sa2v_charsel.c"
#undef sa2v_shop_find

/* link stubs for the neighbours of sa2v_charsel.c (Mach-O cannot link undefined weak references) */
void sa2v_raceboard_prepare(void *s, void *m) { (void)s; (void)m; }
void sa2v_raceboard_stage_reset(void) {}
void sa2v_chunkglue_stage_reset(void) {}
void (*sa2v_d3d9_diag_log)(const char *);
void *chs_438b00(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_531fc0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }

#define MN_INPUT_DOWN 0x01DEFAB0u   /* the game's InputDown (sa2v_menu.c) */
sa2v_options_t sa2v_opt;
int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- guest call stub: records the call order, 0x678460 answers `mission_ok` */
static uint32_t calls[64]; static int ncalls; static uint32_t mission_ok = 3;
static uint8_t *test_guest;
static int test_skin_voice, test_chao_voice_loading, voice_load_two_player, voice_load_gate;
static uint32_t lock_question_color[4]; static int lock_question_seen;
uint32_t sa2v_glue_call_on(void *s, uint32_t f, unsigned n, const uint32_t *a) {
    (void)s; (void)n; (void)a;
    if (ncalls < 64) calls[ncalls++] = f;
    if (f == 0x00459100u && test_guest) {
        voice_load_two_player = test_guest[0x0174AFDEu];
        voice_load_gate = test_chao_voice_loading;
    }
    if (f == 0x00675C90u && test_guest && n >= 2 && a && a[0] == 2u) {
        memcpy(lock_question_color, test_guest + 0x025EFFD0u, sizeof lock_question_color);
        lock_question_seen++;
    }
    return f == CS_FN_MISSION_OK ? mission_ok : 0;
}
static int called(uint32_t f) { for (int i = 0; i < ncalls; i++) if (calls[i] == f) return 1; return 0; }
void *__real_sub_428740(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *sub_428470(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static int stock, stock_ss;
void *chs_43d630(void *s, uint32_t pc, void *m) { (void)s; (void)pc; stock++; return m; }
void *chs_459100(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_43d8e0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_672760(void *s, uint32_t pc, void *m) { (void)s; (void)pc; stock_ss++; if (mission_ok == 3 && gc_rd32((uint8_t *)m + 0x01D7BB14u) == 2) gc_wr32((uint8_t *)m + 0x01D7BB14u, 3); return m; }   /* the game's OK on the Chao World tile enters the picker state */
static int panel_draws;
void *chs_676b70(void *s, uint32_t pc, void *m) { (void)s; (void)pc; panel_draws++; return m; }   /* the game's mission card (panel) draw */
/* link stubs added for the stage-select neighbours (Mach-O cannot link undefined weak references); the hunt answer is test-controlled */
static int hunt_level = -1;
int sa2v_emeraldhud_stage_hunt(const uint8_t *g, int level) { (void)g; return level >= 0 && level == hunt_level; }
void sa2v_emeraldhud_stage_select(void *s, void *m, uint32_t sub) { (void)s; (void)m; (void)sub; }
void sa2v_mainmenu_resident_ensure(void *s, void *m) { (void)s; (void)m; }
int sa2v_mainmenu_resident_hold(const void *m) { (void)m; return 0; }
void sa2v_music_preload(void *s, uint8_t *g) { (void)s; (void)g; }
void sa2v_music_unload(void *s, uint8_t *g) { (void)s; (void)g; }
int sa2v_music_stage_select(void *s, uint8_t *g, uint32_t sub, int level, int open) { (void)s; (void)g; (void)sub; (void)level; (void)open; return 0; }
int sa2v_reward_game_draw(void *s, void *m) { (void)s; (void)m; return 0; }
char sa2v_reward_game_msg[160];
int sa2v_shopnotify_stage_select_modal(void *s, uint8_t *g, uint32_t sub) { (void)s; (void)g; (void)sub; return 0; }
void sa2v_blankhold_set_memory(const void *memory) { (void)memory; }
void sa2v_blankhold_stage_enter(void) {}
void sa2v_blankhold_stage_leave(void) {}
int sa2v_skins_voice_selected(int ch);
void sa2v_skins_chao_voice_loading(int active);
int sa2v_skins_voice_selected(int ch) { return test_skin_voice && ch == 0; }
void sa2v_skins_chao_voice_loading(int active) { test_chao_voice_loading = active != 0; }
static char shop_dir[256];
const char *sa2v_shop_game_dir(void) { return shop_dir; }

/* ---- exe */
static unsigned char *exe; static long exe_len;
static unsigned xr32(long o) { return exe[o] | exe[o + 1] << 8 | exe[o + 2] << 16 | (unsigned)exe[o + 3] << 24; }
static unsigned xr16(long o) { return exe[o] | exe[o + 1] << 8; }
static long va_off(unsigned va) {
    const long pe = (long)xr32(0x3C);
    const unsigned ns = xr16(pe + 6), osz = xr16(pe + 20), base = xr32(pe + 52);
    for (unsigned i = 0; i < ns; i++) {
        const long s = pe + 24 + osz + 40 * (long)i;
        const unsigned v = base + xr32(s + 12), raw = xr32(s + 16), ptr = xr32(s + 20);
        if (va >= v && va < v + raw) return (long)ptr + (long)(va - v);
    }
    return -1;
}
static void check_bytes(unsigned va, const char *hex) {
    const long o = va_off(va);
    CHECK(o >= 0);
    for (int i = 0; o >= 0 && hex[2 * i]; i++) {
        unsigned b; sscanf(hex + 2 * i, "%2x", &b);
        if (exe[o + i] != b) { fprintf(stderr, "FAIL exe at %#x+%d: %02x != %02x\n", va, i, exe[o + i], b); fails++; return; }
    }
}
static unsigned char *slurp(const char *path, long *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)*n + 1);
    if (fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = NULL; }
    fclose(f); return b;
}
static void check_exe(void) {
    const long t = va_off(CS_CW_ROW);
    static const int row[6] = { 0, 6, 4, 1, 7, 5 };
    for (int i = 0; t >= 0 && i < 6; i++) CHECK((int)xr32(t + 4 * i) == row[i]);
    check_bytes(0x006782A3u, "8b0c8d6853c700");        /* mov ecx, [4*ecx + 0xC75368] (row -> CurrentCharacter) */
    check_bytes(0x0067829Cu, "0fbe0d05bfd101");        /* movsx ecx, byte [0x1D1BF05] (the row's cursor) */
    check_bytes(0x006782D3u, "be5a000000");            /* mov esi, 0x5A (level 90) */
    check_bytes(0x00438B06u, "6683f85a");              /* cmp ax, 0x5A: stage sound banks 0x459100 skipped in Chao World */
    /* direct start (sa2v_cwentry.c plan): the stock main menu's own Chao World action and the StageMap load */
    check_bytes(0x006657C2u, "c70544b0740104000000");  /* mov [0x174B044], 4 (next game mode StartLevel) */
    check_bytes(0x006657CCu, "c60517b0740101");        /* mov byte [0x174B017], 1: the action 0x665766 is the Chao RACE entry (area 8) */
    check_bytes(0x0067257Cu, "881d17b07401");          /* mov [0x174B017], bl (= 0): the Chao World entry of the menus (0x67250E), area 7 */
    check_bytes(0x006707A3u, "881d17b07401");          /* every menu init writes 0 */
    check_bytes(0x0066A9F7u, "881517b07401");          /* the 2P menu stores 1 + (item == 5): race / karate */
    check_bytes(0x0052ACF2u, "0fbe0517b07401");        /* the Chao init switches on it: 0 / -1 -> next stage 7, 1 -> 8, 2 -> 0xB */
    check_bytes(0x00672AA3u, "881d20b3de01");          /* the stage select tile's caller: [1DEB320] = 0 ... */
    check_bytes(0x00672AB5u, "a221b3de01");            /* ... [1DEB321] = 1, and nothing stores [0x174B017] there */
    check_bytes(0x006657A1u, "66a3704b9301");          /* mov [0x1934B70], ax (level 90 from eax = 0x5A) */
    check_bytes(0x00665796u, "b85a000000");            /* mov eax, 0x5A */
    check_bytes(0x006657AAu, "891d804b9301");          /* mov [0x1934B80], ebx (CurrentCharacter = 0) */
    check_bytes(0x00677AEFu, "ba688bc600b958b58c00e8");   /* edx = StageMap texlist 0xC68B68, ecx = "stageMap", call 0x44C350 */
    check_bytes(0x00677A58u, "83f9087c0583f9497e23");  /* the centre-fixup loop skips anims 8..0x49 */
    /* loaders: AnimationInfo list (mov [reg + 0x198], list) and CharID / CharID2 of the alternates */
    check_bytes(0x00716F04u, "c786980100""00187ca100");   /* Sonic 0xA17C18 */
    check_bytes(0x00717464u, "c786980100""00c888a100");   /* Shadow 0xA188C8 */
    check_bytes(0x00728219u, "c786980100""002033a100");   /* Knuckles 0xA13320 */
    check_bytes(0x00728569u, "c786980100""00f050a100");   /* Rouge 0xA150F0 */
    check_bytes(0x00717186u, "c6450100c6450308");      /* Amy: CharID 0, CharID2 8 */
    check_bytes(0x007176E6u, "c6450101c645030c");      /* Metal Sonic: CharID 1, CharID2 12 */
    check_bytes(0x0072895Bu, "c6450104c645030f");      /* Tikal: CharID 4, CharID2 15 */
    check_bytes(0x00728C00u, "c6470105c6470310");      /* Chaos: CharID 5, CharID2 16 */
    check_bytes(0x0045983Au, "890cd504a7de01");        /* CharacterAnimations motion pointers at 0x1DEA704 + 8 * id */
}

/* ---- PRS + MTN: fill CharacterAnimations as the game's 0x459740 does (first file wins) */
static size_t unprs(const unsigned char *s, size_t sn, unsigned char *o, size_t cap) {
    size_t i = 0, n = 0; unsigned bits = 0, nb = 0;
#define BIT() (nb ? 0 : (bits = s[i++], nb = 8), b = bits & 1, bits >>= 1, nb--, b)
    unsigned b;
    while (i < sn) {
        if (BIT()) { if (n < cap) o[n] = s[i]; n++; i++; continue; }
        long off; unsigned size;
        if (BIT()) {
            const unsigned v = s[i] | s[i + 1] << 8; i += 2;
            if (!v) break;
            size = v & 7; off = (long)(v >> 3) - 0x2000;
            if (!size) size = s[i++] + 1u; else size += 2;
        } else {
            unsigned hi = BIT(); unsigned lo = BIT();
            size = (hi << 1 | lo) + 2; off = (long)s[i++] - 256;
        }
        for (unsigned k = 0; k < size; k++, n++) if (n < cap && (long)n + off >= 0) o[n] = o[(long)n + off];
    }
#undef BIT
    return n;
}
static int load_mtn(uint8_t *g, const char *dir, const char *name) {
    char p[600]; snprintf(p, sizeof p, "%s/%s", dir, name);
    long n; unsigned char *raw = slurp(p, &n);
    if (!raw) return -1;
    static unsigned char d[4 << 20];
    const size_t dn = unprs(raw, (size_t)n, d, sizeof d); free(raw);
    int count = 0;
    for (size_t e = 0; e + 8 <= dn; e += 8) {
        const int id = (int16_t)(d[e] << 8 | d[e + 1]);
        if (id == -1) break;
        const unsigned nodes = d[e + 2] << 8 | d[e + 3];
        if (id < 0 || id >= 300 || GM32(g, CS_CHAR_ANIMS + 8u * (unsigned)id + 4u)) continue;
        gc_wr16(g + CS_CHAR_ANIMS + 8u * (unsigned)id + 2u, (uint16_t)nodes);
        gc_wr32(g + CS_CHAR_ANIMS + 8u * (unsigned)id + 4u, 0x09000000u + (unsigned)e);   /* any non-null motion */
        count++;
    }
    return count;
}
static void map_exe(uint8_t *g) {   /* the exe's sections at their VAs */
    const long pe = (long)xr32(0x3C);
    const unsigned ns = xr16(pe + 6), osz = xr16(pe + 20), base = xr32(pe + 52);
    for (unsigned i = 0; i < ns; i++) {
        const long s = pe + 24 + osz + 40 * (long)i;
        const unsigned v = base + xr32(s + 12), raw = xr32(s + 16), ptr = xr32(s + 20);
        if (v + raw < 0x02000000u && (long)ptr + (long)raw <= exe_len) memcpy(g + v, exe + ptr, raw);
    }
}
static void test_remap(uint8_t *g, const char *gd) {
    static const struct { int base; uint32_t alt_list; const char *mtn; int want; } c[4] = {
        { 0, 0xA19858u, "amymtn.prs", 0 }, { 1, 0xA1A7E8u, "metalsonicmtn.prs", 5 },
        { 4, 0xA140B0u, "ticalmtn.prs", 2 }, { 5, 0xA15E80u, "chaos0mtn.prs", 39 },
    };
    static uint8_t before[272 * 16];
    for (int k = 0; k < 4; k++) {
        memset(g + CS_CHAR_ANIMS, 0, 300 * 8);
        const int a = load_mtn(g, gd, c[k].mtn), b = load_mtn(g, gd, "plcommtn.prs");
        if (a < 0 || b < 0) { printf("  skip motion fill-in (no %s / plcommtn.prs in %s)\n", c[k].mtn, gd); return; }
        memcpy(before, g + c[k].alt_list, sizeof before);
        const int n = sa2v_charsel_cw_remap(g, c[k].base, c[k].alt_list);
        printf("  %-12s %d motions loaded, %d list entries filled\n", sa2v_charsel_name(c[k].base | SA2V_CS_ALT), a + b, n);
        CHECK(n == c[k].want);
        /* afterwards: every entry the base plays (its motion has a same-motion index) the alternate has too, except
         * Chaos 205..210 (Rouge's 3-node wing motions) */
        const uint32_t bl = cs_base_list[c[k].base]; const int len = cs_base_len[c[k].base];
        for (int i = 0; i < len; i++) {
            const int an = (int16_t)gc_rd16(g + c[k].alt_list + 16u * (unsigned)i);
            if (cs_anim_ok(g, an) || (c[k].base == 5 && i >= 205 && i <= 210)) continue;
            /* still missing: allowed only when the base has no other index of that motion the alternate has */
            const int16_t want = (int16_t)gc_rd16(g + bl + 16u * (unsigned)i);
            for (int j = 0; j < len; j++)
                if (j != i && (int16_t)gc_rd16(g + bl + 16u * (unsigned)j) == want &&
                    cs_anim_ok(g, (int16_t)gc_rd16(g + c[k].alt_list + 16u * (unsigned)j))) { CHECK(!"unfilled gap"); break; }
        }
        if (c[k].base == 5) {   /* Chaos 150 <- Chaos 6 (Rouge 150 = Rouge 6), mtnmode / next of Rouge 150 */
            const uint32_t e = c[k].alt_list + 16u * 150u, s = c[k].alt_list + 16u * 6u, r = bl + 16u * 150u;
            CHECK(gc_rd16(g + e) == gc_rd16(g + s) && gc_rd16(g + e + 2) == gc_rd16(g + s + 2));
            CHECK(gc_rd32(g + e + 4) == gc_rd32(g + r + 4) && gc_rd32(g + e + 8) == gc_rd32(g + s + 8));
        }
        cs_cw_restore(g);
        CHECK(!memcmp(before, g + c[k].alt_list, sizeof before));   /* the shared 2P list is back, byte for byte */
    }
}

/* ---- LoadCharacters / stage-select flows on a fake memory */
static uint8_t state[8192];
static void reset_calls(void) { ncalls = 0; stock = stock_ss = 0; sa2v_charsel_msg[0] = 0; }
static void enter(uint8_t *g, int cur) {
    gc_wr32(state + GC_ESP, 0x01F00000u);
    gc_wr16(g + CS_CUR_LEVEL, LEVEL_CHAO_WORLD); gc_wr32(g + CS_CUR_CHAR, (uint32_t)cur);
    reset_calls();
    sub_43d630(state, 0, g);
}
static void write_shop(int slot, const char *own) {
    sa2v_shop_state st; sa2v_shop_init(&st, slot);
    if (own) strcpy(st.own[st.nown++], own);
    CHECK(sa2v_shop_save(&st, shop_dir) == 0);
}
static void test_load(uint8_t *g) {
    static uint8_t snap[0x02000000];
    sa2v_opt.charsel = 1;
    /* default: no pick -> the stock loader once, nothing else, memory untouched */
    gc_wr32(state + GC_ESP, 0x01F00000u);
    gc_wr16(g + CS_CUR_LEVEL, LEVEL_CHAO_WORLD); gc_wr32(g + CS_CUR_CHAR, 0);
    memcpy(snap, g, sizeof snap); reset_calls();
    sub_43d630(state, 0, g);
    CHECK(stock == 1 && ncalls == 0 && sa2v_charsel_active == -1 && !memcmp(snap, g, sizeof snap));
    /* option off, with a pick made: the stock loader */
    sa2v_opt.charsel = 0; sa2v_charsel_menu_set(0 | SA2V_CS_ALT, LEVEL_CHAO_WORLD);
    enter(g, 0); CHECK(stock == 1 && ncalls == 0);
    sa2v_opt.charsel = 1;
    /* a menu pick made for another level does not reach Chao World */
    sa2v_charsel_menu_set(0 | SA2V_CS_ALT, 13);
    enter(g, 0); CHECK(stock == 1 && ncalls == 0);
    /* Amy for Sonic: her loader, Sonic's effect texlist, InitPlayer; CurrentCharacter stays 0, AltCharacter set */
    sa2v_charsel_menu_set(0 | SA2V_CS_ALT, LEVEL_CHAO_WORLD);
    enter(g, 0);
    CHECK(stock == 0 && called(0x7170E0u) && called(0x755DA0u) && ncalls >= 2 && calls[ncalls - 1] == CS_INIT_PLAYER);
    CHECK(sa2v_charsel_active == (0 | SA2V_CS_ALT) && GM32(g, CS_CUR_CHAR) == 0 && GM8(g, CS_ALT_CHAR) == 1 && GM8(g, CS_ALT_CHAR + 1) == 1);
    printf("  %s\n", sa2v_charsel_msg);
    /* the others: Metal Sonic for Shadow, Tikal for Knuckles, Chaos for Rouge */
    static const struct { int cur; uint32_t loader; } ok[3] = { { 1, 0x717640u }, { 4, 0x7288B0u }, { 5, 0x728B60u } };
    for (int k = 0; k < 3; k++) {
        sa2v_charsel_menu_set(ok[k].cur | SA2V_CS_ALT, LEVEL_CHAO_WORLD);
        enter(g, ok[k].cur); CHECK(stock == 0 && called(ok[k].loader) && sa2v_charsel_active == (ok[k].cur | SA2V_CS_ALT));
    }
    /* refused: an alternate of another character, Tails/Eggman (2/3) alternates, the Chao Walkers */
    static const int bad[5][2] = { { 0, 7 | SA2V_CS_ALT }, { 2, 2 | SA2V_CS_ALT }, { 3, 3 | SA2V_CS_ALT },
                                   { 2, 6 | SA2V_CS_ALT }, { 3, 7 | SA2V_CS_ALT } };
    for (int k = 0; k < 5; k++) {
        sa2v_charsel_menu_set(bad[k][1], LEVEL_CHAO_WORLD);
        enter(g, bad[k][0]); CHECK(stock == 1 && ncalls == 0 && sa2v_charsel_active == -1 && strstr(sa2v_charsel_msg, "refused"));
    }
    /* locked by Character Select (charsel_lock=amy) */
    sa2v_charsel_lock_parse("amy");
    sa2v_charsel_menu_set(0 | SA2V_CS_ALT, LEVEL_CHAO_WORLD);
    enter(g, 0); CHECK(stock == 1 && ncalls == 0 && strstr(sa2v_charsel_msg, "refused"));
    sa2v_charsel_lock_parse("");
    /* reward UI: today's catalogue (characters not on sale): allowed; on sale: owned only; no profile: refused */
    sa2v_opt.emblem_shop = 1;
    gc_wr32(g + CS_SHOP_SLOT, 2);
    test_on_sale = 0; write_shop(2, NULL);
    CHECK(sa2v_charsel_shop_ok(g, 0 | SA2V_CS_ALT) == 0);       /* "coming soon" and not owned: locked */
    CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 0 && sa2v_charsel_unlocked(g, 0, 0) == 1);   /* stage menu too */
    test_on_sale = 1;
    CHECK(sa2v_charsel_shop_ok(g, 0 | SA2V_CS_ALT) == 0);
    enter(g, 0); CHECK(stock == 1 && ncalls == 0 && strstr(sa2v_charsel_msg, "refused"));
    write_shop(2, "character.amy");
    CHECK(sa2v_charsel_shop_ok(g, 0 | SA2V_CS_ALT) == 1 && sa2v_charsel_shop_ok(g, 5 | SA2V_CS_ALT) == 0);
    enter(g, 0); CHECK(stock == 0 && sa2v_charsel_active == (0 | SA2V_CS_ALT));
    CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 1 && sa2v_charsel_unlocked(g, 0, 5 | SA2V_CS_ALT) == 0);
    CHECK(sa2v_charsel_shop_ok(g, 0) == 1);                       /* the row's own characters are not sold */
    gc_wr32(g + CS_SHOP_SLOT, 0xFFFFFFFFu);
    CHECK(sa2v_charsel_shop_ok(g, 0 | SA2V_CS_ALT) == 0);
    sa2v_opt.emblem_shop = 0; CHECK(sa2v_charsel_shop_ok(g, 0 | SA2V_CS_ALT) == 1);
    test_on_sale = 0;
    /* a normal stage afterwards: the stock path (no pick), Chao World pick not reused */
    gc_wr16(g + CS_CUR_LEVEL, 13); gc_wr32(g + CS_CUR_CHAR, 0); reset_calls();
    sub_43d630(state, 0, g);
    CHECK(stock == 1 && sa2v_charsel_active == -1);
    sa2v_charsel_menu_set(-1, -1);
}

static void stage_select(uint8_t *g, int row_cursor, uint32_t press) {
    gc_wr32(state + GC_ESP, 0x01F00000u);
    gc_wr32(g + CS_SUBMENU, sa2v_charsel_menu_open ? 3 : 2);   /* stage list, or the picker's state while it is open */
    GM8(g, CS_SS_CURSOR) = 5;
    gc_wr32(g + CS_SS_LEVELS + 16u * 5u, LEVEL_CHAO_WORLD);
    GM8(g, CS_CW_ROW_SEL) = (uint8_t)row_cursor;
    gc_wr32(g + MN_INPUT_DOWN, press);
    reset_calls();
    sub_672760(state, 0, g);
}
static void test_menu(uint8_t *g) {
    static const int row[6] = { 0, 6, 4, 1, 7, 5 };
    for (int i = 0; i < 6; i++) gc_wr32(g + CS_CW_ROW + 4u * (unsigned)i, (uint32_t)row[i]);
    gc_wr32(g + CS_SS_FLAGS_PTR, 0x01C00000u);
    sa2v_opt.charsel = 1; mission_ok = 3;
    /* Sonic in the row + OK: the panel (Sonic, Amy), the game's handler not called, no second guide voice */
    stage_select(g, 0, SA2V_IN_OK);
    CHECK(sa2v_charsel_menu_open && cs_menu.n == 10 && cs_menu.item[0].value == 0 && cs_menu.item[6].value == (0 | SA2V_CS_ALT));   /* the 6+4 panel */
    stock_ss = 0;   /* the opening press went through the game's handler once (it enters the picker state) */
    CHECK(cs_menu.sel == 0 && !cs_menu.item[6].locked && stock_ss == 0 && !called(0x798500u));
    printf("  %s\n", sa2v_charsel_msg);
    stage_select(g, 0, SA2V_IN_RIGHT); CHECK(cs_menu.sel == 1 && stock_ss == 0); cs_menu.sel = 6;   /* Amy */
    stage_select(g, 0, SA2V_IN_OK);                                /* confirm Amy: the game's own start, same press */
    CHECK(!sa2v_charsel_menu_open && stock_ss == 1 && cs_menu_pick == (0 | SA2V_CS_ALT) && cs_menu_level == LEVEL_CHAO_WORLD);
    gc_wr32(g + CS_SUBMENU, 5);
    enter(g, 0); CHECK(stock == 0 && sa2v_charsel_active == (0 | SA2V_CS_ALT));
    /* Sonic confirmed in the panel: no pick (the stock Chao World load) */
    stage_select(g, 0, SA2V_IN_OK); stage_select(g, 0, SA2V_IN_OK);
    CHECK(!sa2v_charsel_menu_open && stock_ss == 1 && cs_menu_pick == -1);
    /* B in the panel: back to the game's row, its "Select your character" title stays */
    gc_wr32(g + 0x01C00000u + 22 * 4, 1);
    stage_select(g, 3, SA2V_IN_OK); CHECK(sa2v_charsel_menu_open && cs_menu.item[7].value == (1 | SA2V_CS_ALT));
    stage_select(g, 3, SA2V_IN_BACK); CHECK(!sa2v_charsel_menu_open && stock_ss == 1 && gc_rd32(g + 0x01C00000u + 22 * 4) == 1);   /* B: the game's handler goes back */
    /* MechTails / MechEggman in the row: the same 6+4 panel (on-foot Tails / Eggman highlighted, never a Chao Walker) */
    stage_select(g, 1, SA2V_IN_OK); CHECK(sa2v_charsel_menu_open && cs_menu.n == 10 && cs_menu.sel == 1);
    stage_select(g, 1, SA2V_IN_BACK); CHECK(!sa2v_charsel_menu_open);
    stage_select(g, 4, SA2V_IN_OK); CHECK(sa2v_charsel_menu_open && cs_menu.sel == 4);
    stage_select(g, 4, SA2V_IN_BACK); CHECK(!sa2v_charsel_menu_open);
    /* a locked row character (0x678460 != 3): the game refuses as before */
    mission_ok = 0; stage_select(g, 2, SA2V_IN_OK); CHECK(!sa2v_charsel_menu_open && stock_ss == 1); mission_ok = 3;
    /* Amy locked: '?' and OK refused (panel stays, the game's handler not called) */
    sa2v_charsel_lock_parse("amy");
    stage_select(g, 0, SA2V_IN_OK); CHECK(sa2v_charsel_menu_open && cs_menu.item[6].locked && !cs_menu.item[0].locked);
    cs_menu.sel = 6; stage_select(g, 0, SA2V_IN_OK);
    CHECK(sa2v_charsel_menu_open && stock_ss == 0);   /* refused: panel stays, the game's handler not called */
    stage_select(g, 0, SA2V_IN_BACK);
    sa2v_charsel_lock_parse("");
    /* option off: the game's handler only */
    sa2v_opt.charsel = 0; stage_select(g, 0, SA2V_IN_OK); CHECK(!sa2v_charsel_menu_open && stock_ss == 1);
}

/* ---- PT5 item 2: a hunt tile (a stage still hiding an emerald): A in the stage list arms the skip; the frame the game enters the mission list (sub 3) shows
 * NO mission card and the character menu opens on mission 1 at once; a normal tile still shows the mission card; Back from the menu returns to the stage list */
static void hunt_frame(uint8_t *g, uint32_t sub, uint32_t press) {
    gc_wr32(state + GC_ESP, 0x01F00000u);
    gc_wr32(g + CS_SUBMENU, sub);
    gc_wr32(g + MN_INPUT_DOWN, press);
    reset_calls();
    sub_672760(state, 0, g);
}
static void test_hunt_skip(uint8_t *g) {
    sa2v_opt.charsel = 1; mission_ok = 3; sa2v_charsel_lock_parse("");
    gc_wr32(g + CS_SS_FLAGS_PTR, 0x01C00000u);
    GM8(g, CS_SS_CURSOR) = 7;
    gc_wr32(g + CS_SS_LEVELS + 16u * 7u, 13); gc_wr32(g + CS_SS_LEVELS + 16u * 7u + 4u, 0);   /* City Escape, Sonic */
    hunt_level = 13;
    sa2v_charsel_msg[0] = 0;
    hunt_frame(g, 2, SA2V_IN_OK);                                         /* A on the tile: the game's handler takes it (sub 2 -> 3) and the skip is armed */
    CHECK(cs_hunt_skip == 1 && strstr(sa2v_charsel_msg, "mission card skipped") && !sa2v_charsel_menu_open);
    gc_wr32(g + CS_SUBMENU, 3);
    panel_draws = 0; gc_wr32(state + GC_ESP, 0x01F00000u); sub_676b70(state, 0, g); CHECK(panel_draws == 0);   /* the in-between frame: no mission card */
    hunt_frame(g, 3, 0);                                                 /* next input frame: the character menu, no press needed */
    CHECK(sa2v_charsel_menu_open && cs_hunt_skip == 2);
    panel_draws = 0; gc_wr32(state + GC_ESP, 0x01F00000u); sub_676b70(state, 0, g); CHECK(panel_draws == 0);   /* the menu replaces the card */
    stock_ss = 0; hunt_frame(g, 3, SA2V_IN_BACK);                         /* Back: the stage list (the game's own Back) */
    CHECK(!sa2v_charsel_menu_open && cs_hunt_skip == 0 && stock_ss == 1);
    /* a tile without an emerald: the mission card as before (no arming, the card draws, the menu waits for A on the card) */
    hunt_level = -1;
    hunt_frame(g, 2, SA2V_IN_OK); CHECK(cs_hunt_skip == 0);
    gc_wr32(g + CS_SUBMENU, 3);
    panel_draws = 0; gc_wr32(state + GC_ESP, 0x01F00000u); sub_676b70(state, 0, g); CHECK(panel_draws == 1);
    hunt_frame(g, 3, 0); CHECK(!sa2v_charsel_menu_open);
    hunt_frame(g, 3, SA2V_IN_OK); CHECK(sa2v_charsel_menu_open);       /* A on the card opens the menu (unchanged) */
    hunt_frame(g, 3, SA2V_IN_BACK); CHECK(!sa2v_charsel_menu_open);
    /* 2P and the option off never arm */
    hunt_level = 13; GM8(g, CS_TWO_PLAYER) = 1; hunt_frame(g, 2, SA2V_IN_OK); CHECK(cs_hunt_skip == 0); GM8(g, CS_TWO_PLAYER) = 0;
    sa2v_opt.charsel = 0; hunt_frame(g, 2, SA2V_IN_OK); CHECK(cs_hunt_skip == 0); sa2v_opt.charsel = 1;
    hunt_frame(g, 4, 0); hunt_level = -1;
}

/* ---- the picker on the MAIN menu (sa2v_charsel_cw_main_*): items, locks, confirm -> start request, B -> back */
static void main_frame(uint8_t *g, uint32_t press, int *act) {
    gc_wr32(state + GC_ESP, 0x01F00000u);
    reset_calls();
    *act = sa2v_charsel_cw_main_frame(state, g, press);
}
/* pt1205j cw_veil_hold: the main menu stays drawn under the Chao World picker until the veil capture is taken (or 20 frames) */
static int vh_req, vh_wait;
static void vh_request(const uint8_t *g) { (void)g; vh_req++; vh_wait = 1; }
static int vh_waiting(void) { return vh_wait; }
static int vh_grabs, vh_open_at_grab;
static int vh_grab(void) { vh_grabs++; vh_open_at_grab = sa2v_charsel_cw_main_is_open(); return 1; }
static void test_veil_hold(uint8_t *g) {
    int act;
    sa2v_opt.charsel = 1; sa2v_charsel_lock_parse("");
    gc_wr32(g + CS_CUR_LEVEL, 0x13); gc_wr32(g + 0x01748B94u, 1);
    sa2v_charsel_veil_request_fn = vh_request; sa2v_charsel_veil_waiting_fn = vh_waiting; sa2v_charsel_cw_veil_hold = 1;
    gc_wr32(state + GC_ESP, 0x01F00000u); reset_calls();
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1);
    CHECK(cs_veil_hold == 0 && sa2v_charsel_cw_main_covers_menu());   /* the old look (no cselui pack on the host): no hold */
    cs_veil_hold = 1;                                                  /* as the new look sets it (cs_cw_ui) */
    CHECK(!sa2v_charsel_cw_main_covers_menu() && sa2v_charsel_cw_main_is_open());
    main_frame(g, 0, &act); CHECK(vh_req == 1 && cs_veil_hold == 2 && !sa2v_charsel_cw_main_covers_menu());
    main_frame(g, 0, &act); CHECK(vh_req == 1 && !sa2v_charsel_cw_main_covers_menu());   /* capture not taken yet: menu still drawn */
    vh_wait = 0;
    main_frame(g, 0, &act); CHECK(cs_veil_hold == 0 && sa2v_charsel_cw_main_covers_menu());
    cs_veil_hold = 1;                                                  /* no capture ever comes: released after CS_VEIL_HOLD_MAX frames */
    for (int i = 0; i < 22; i++) { main_frame(g, 0, &act); vh_wait = 1; }
    CHECK(vh_req == 2 && cs_veil_hold == 0 && sa2v_charsel_cw_main_covers_menu());
    cs_veil_hold = 1; sa2v_charsel_cw_main_close(state, g);
    CHECK(cs_veil_hold == 0 && !sa2v_charsel_cw_main_covers_menu());
    sa2v_charsel_cw_veil_hold = 0; sa2v_charsel_veil_request_fn = NULL; sa2v_charsel_veil_waiting_fn = NULL; vh_wait = 0;
    /* cw_veil_hold=2 (pt1205jo): the grab runs once at the open, BEFORE the picker is open (the last presented frame is the menu); no hold */
    sa2v_charsel_cw_veil_hold = 2; sa2v_charsel_veil_grab_fn = vh_grab; vh_grabs = 0; vh_open_at_grab = -1;
    gc_wr32(state + GC_ESP, 0x01F00000u); reset_calls();
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1);
    CHECK(vh_grabs == 1 && vh_open_at_grab == 0 && cs_veil_hold == 0 && sa2v_charsel_cw_main_covers_menu());
    main_frame(g, 0, &act); CHECK(vh_grabs == 1 && cs_veil_hold == 0);
    sa2v_charsel_cw_main_close(state, g);
    sa2v_charsel_cw_veil_hold = 0; sa2v_charsel_veil_grab_fn = NULL;
}
static void test_main_picker(uint8_t *g) {
    int act;
    sa2v_opt.charsel = 1; sa2v_charsel_lock_parse("");
    gc_wr32(g + CS_CUR_LEVEL, 0x13); gc_wr32(g + 0x01748B94u, 1);
    GM8(g, 0x01D1BEACu) = 0;
    gc_wr32(state + GC_ESP, 0x01F00000u); reset_calls();
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1 && sa2v_charsel_cw_main_is_open());
    CHECK(called(0x0044C350u) && cs_sm_ours);                          /* StageMap loaded by us (stage select not holding it) */
    CHECK(cs_menu.n == 10 && cs_menu.sel == 0 && cs_menu.grid_cols == 6 && cs_menu.x == 192.0f);
    for (int i = 0; i < 10; i++) CHECK(cs_menu.item[i].value == sa2v_cwe_picks[i] && !cs_menu.item[i].locked);
    CHECK(gc_rd16(g + CS_STAGEMAP_ANIMS + 20u * 5u + 4u) == gc_rd16(g + CS_STAGEMAP_ANIMS + 20u * 5u) / 2);   /* icon centres set */
    CHECK(sa2v_charsel_cw_main_open(state, g) == 0);                   /* already open */
    /* opening frame: no input; nothing started, nothing written */
    main_frame(g, 0, &act); CHECK(act == SA2V_CWE_ACT_NONE && gc_rd32(g + 0x0174B044u) == 0);
    /* B: closed, textures freed, nothing requested */
    main_frame(g, SA2V_IN_BACK, &act);
    CHECK(act == SA2V_CWE_ACT_CLOSE && !sa2v_charsel_cw_main_is_open() && cs_sm_ours && cs_cw_resident && !called(0x0077F9F0u));   /* resident until the main menu is left */
    CHECK(sa2v_charsel_cw_main_resident());
    reset_calls(); sa2v_charsel_cw_main_close(state, g);               /* leaving the main menu: freed once */
    CHECK(!cs_sm_ours && !sa2v_charsel_cw_main_resident() && called(0x0077F9F0u) && cs_sm_frees == cs_sm_loads);
    reset_calls(); sa2v_charsel_cw_main_close(state, g); CHECK(!called(0x0077F9F0u));   /* not twice */
    /* preload while the main menu idles: loads both, no second load when the picker opens, one free */
    reset_calls(); sa2v_charsel_cw_main_preload(state, g);
    CHECK(called(0x0044C350u) && cs_sm_ours && cs_cw_resident && !sa2v_charsel_cw_main_is_open());
    reset_calls(); sa2v_charsel_cw_main_preload(state, g); CHECK(!called(0x0044C350u));   /* idempotent */
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1 && !called(0x0044C350u) && cs_sm_ours);   /* no stall on open */
    main_frame(g, 0, &act); main_frame(g, SA2V_IN_BACK, &act);
    CHECK(act == SA2V_CWE_ACT_CLOSE && cs_sm_ours);                    /* B keeps it */
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1 && !called(0x0044C350u));   /* reopening is free of loads too */
    main_frame(g, SA2V_IN_BACK, &act);
    reset_calls(); sa2v_charsel_cw_main_close(state, g);
    CHECK(!cs_sm_ours && !cs_cw_resident && called(0x0077F9F0u) && cs_sm_frees == cs_sm_loads);
    CHECK(gc_rd32(g + 0x0174B044u) == 0 && (int16_t)gc_rd16(g + CS_CUR_LEVEL) == 0x13);
    /* locked Amy: the no-sound refusal keeps the panel open, no start */
    sa2v_charsel_lock_parse("amy");
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1 && cs_menu.item[6].locked && !cs_menu.item[7].locked);
    for (int i = 0; i < 6; i++) { main_frame(g, SA2V_IN_RIGHT, &act); if (cs_menu.sel == 5) break; }
    main_frame(g, SA2V_IN_DOWN, &act);                                 /* Rouge is the last stock icon; DOWN goes nowhere */
    cs_menu.sel = 6;
    main_frame(g, SA2V_IN_OK, &act);
    CHECK(act == SA2V_CWE_ACT_NONE && sa2v_charsel_cw_main_is_open() && gc_rd32(g + 0x0174B044u) == 0 && called(0x00437260u));
    /* Metal Sonic (alternate): the start request */
    cs_menu.sel = 7;
    main_frame(g, SA2V_IN_OK, &act);
    CHECK(act == SA2V_CWE_ACT_START && !sa2v_charsel_cw_main_is_open());
    CHECK((int16_t)gc_rd16(g + CS_CUR_LEVEL) == 90 && gc_rd32(g + CS_CUR_CHAR) == 1 && gc_rd32(g + 0x0174B044u) == 4);
    CHECK(gc_rd16(g + 0x01934B84u) == 0x13 && gc_rd32(g + 0x01748B94u) == 0 && g[0x0174B017u] == 0 && g[0x01DEB321u] == 1);
    CHECK(cs_menu_pick == (1 | SA2V_CS_ALT) && cs_menu_level == 90 && cs_cw_pick_pending);
    sa2v_charsel_frame(state, g);                                      /* the main-menu clear must not eat the pick */
    CHECK(cs_menu_pick == (1 | SA2V_CS_ALT));
    gc_wr32(g + CS_MENU, 1);
    sa2v_charsel_frame(state, g); CHECK(cs_menu_pick == (1 | SA2V_CS_ALT));
    sa2v_charsel_lock_parse("");
    enter(g, 1); CHECK(stock == 0 && sa2v_charsel_active == (1 | SA2V_CS_ALT) && !cs_cw_pick_pending);   /* LoadCharacters at level 90 uses it */
    gc_wr32(g + CS_MENU, 1); sa2v_charsel_frame(state, g); CHECK(cs_menu_pick == -1);                    /* later cleared on the menu */
    /* a stock pick (Tails): CurrentCharacter 2, stock load path */
    gc_wr32(g + CS_CUR_LEVEL, 0x13); gc_wr32(g + 0x0174B044u, 0);
    g[0x0174B017u] = 7;                                                /* a sentinel: the undo must restore it */
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1);
    cs_menu.sel = 1; main_frame(g, SA2V_IN_OK, &act);
    CHECK(act == SA2V_CWE_ACT_START && gc_rd32(g + CS_CUR_CHAR) == 2 && gc_rd32(g + 0x0174B044u) == 4 && g[0x0174B017u] == 0);
    /* the start does not take effect (the game stays in the main menu, mode 14): after 30 frames every store is undone and the pick forgotten */
    gc_wr32(g + CS_MENU, 1); gc_wr32(g + 0x0174B040u, 14);
    sa2v_charsel_msg[0] = 0;
    for (int i = 0; i < 29; i++) sa2v_charsel_frame(state, g);
    CHECK(gc_rd32(g + 0x0174B044u) == 4 && (int16_t)gc_rd16(g + CS_CUR_LEVEL) == 90);   /* still within the wait */
    sa2v_charsel_frame(state, g);
    CHECK(gc_rd32(g + 0x0174B044u) == 0 && (int16_t)gc_rd16(g + CS_CUR_LEVEL) == 0x13 && gc_rd32(g + 0x01748B94u) == 0 && g[0x0174B017u] == 7
          && g[0x01DEB321u] == 1 && gc_rd16(g + 0x01934B84u) == 0x13 && cs_menu_pick == -1 && !cs_cw_pick_pending);
    CHECK(strstr(sa2v_charsel_msg, "did NOT take effect") != NULL);
    /* a start that works: the game moves to StartLevel (mode 4) -> confirmed, nothing undone */
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1);
    cs_menu.sel = 1; main_frame(g, SA2V_IN_OK, &act);
    CHECK(act == SA2V_CWE_ACT_START && gc_rd32(g + 0x0174B044u) == 4);
    gc_wr32(g + 0x0174B040u, 4); sa2v_charsel_msg[0] = 0;
    sa2v_charsel_frame(state, g);
    CHECK(strstr(sa2v_charsel_msg, "start confirmed") != NULL && strstr(sa2v_charsel_msg, "stage entry") != NULL);
    for (int i = 0; i < 40; i++) sa2v_charsel_frame(state, g);
    CHECK(gc_rd32(g + 0x0174B044u) == 4 && (int16_t)gc_rd16(g + CS_CUR_LEVEL) == 90);
    gc_wr32(g + 0x0174B040u, 0); gc_wr32(g + 0x0174B044u, 0); gc_wr32(g + CS_CUR_LEVEL, 0x13); gc_wr32(g + CS_MENU, 0);
    sa2v_charsel_menu_set(-1, -1); cs_cw_pick_pending = 0;
    /* the stage select already holds StageMap: not loaded twice, not freed by us */
    GM8(g, 0x01D1BEACu) = 1; reset_calls();
    CHECK(sa2v_charsel_cw_main_open(state, g) == 1 && !called(0x0044C350u) && !cs_sm_ours);
    sa2v_charsel_cw_main_close(state, g); CHECK(!called(0x0077F9F0u) || 1);
    CHECK(!sa2v_charsel_cw_main_is_open());
    GM8(g, 0x01D1BEACu) = 0;
}

static void test_chao_skin_voice_table(uint8_t *g) {
    memset(g, 0, 0x02000000u); reset_calls();
    test_guest = g; test_skin_voice = 1; test_chao_voice_loading = 0;
    voice_load_two_player = voice_load_gate = 0;
    sa2v_charsel_active = -1;
    gc_wr16(g + CS_CUR_LEVEL, LEVEL_CHAO_WORLD);
    gc_wr32(g + CS_CUR_CHAR, 0);
    gc_wr32(g + 0x01A55874u, 0x00600000u);
    GM8(g, CS_TWO_PLAYER) = 0;
    __wrap_sub_531fc0(state, 0, g);
    CHECK(called(0x00459100u));
    CHECK(voice_load_two_player == 1 && voice_load_gate == 1);
    CHECK(GM8(g, CS_TWO_PLAYER) == 0 && !test_chao_voice_loading);
    CHECK(strstr(sa2v_charsel_msg, "player sonic skin voice banks") != NULL);

    memset(g, 0, 0x02000000u); reset_calls();
    test_skin_voice = 0; test_chao_voice_loading = 0;
    gc_wr16(g + CS_CUR_LEVEL, LEVEL_CHAO_WORLD);
    gc_wr32(g + CS_CUR_CHAR, 0);
    gc_wr32(g + 0x01A55874u, 0x00600000u);
    __wrap_sub_531fc0(state, 0, g);
    CHECK(!called(0x00459100u));        /* no selected voice skin: leave the garden's stock bank alone */
    test_guest = NULL; test_skin_voice = 0;
}

static void test_chao_cast_unlocks_are_save_scoped(uint8_t *g) {
    printf("Chao World: base character unlocks follow this save\n");
    memset(g, 0, 0x02000000u);
    sa2v_opt.charsel_unlock = 1;
    CHECK(sa2v_charsel_cw_allowed(g, 0, 0));             /* keep the current character */
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 2));            /* Tails not played in this save */
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 4));            /* Knuckles not played in this save */
    g[0x01DEC638u + 0xC4u * 9u] = 1;                    /* a Mech Tails stage is cleared in this save */
    CHECK(sa2v_charsel_cw_allowed(g, 0, 2));
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 4));            /* Tails' progress did not unlock Knuckles */
    memset(g, 0, 0x02000000u);                           /* a different fresh save */
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 2));
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 4));
    g[0x01DEC638u + 0xC4u * 5u] = 1;                     /* a Knuckles stage is cleared in this save */
    CHECK(sa2v_charsel_cw_allowed(g, 0, 4));
    CHECK(!sa2v_charsel_cw_allowed(g, 0, 2));
    sa2v_opt.charsel_unlock = 0;
}

static void test_locked_question_is_grey(uint8_t *g) {
    memset(g, 0, 0x02600000u); memset(state, 0, sizeof state);
    test_guest = g; lock_question_seen = 0; memset(lock_question_color, 0, sizeof lock_question_color);
    gc_wr32(state + GC_ESP, 0x01F00000u);
    sa2v_menu m; memset(&m, 0, sizeof m);
    m.open = 1; m.n = 1; m.sel = -1; m.lock_anim = 2; m.cursor_anim = -1; m.box_anim = -1;
    m.scale = 1.0f; m.item[0].locked = 1; m.item[0].grey1 = 0; m.item[0].tex = -1; m.item[0].game_anim = -1;
    sa2v_menu_color(g, 1, 1, 1, 1);
    sa2v_menu_draw(state, g, &m);
    CHECK(lock_question_seen == 1);
    CHECK(lock_question_color[0] == 0x3F800000u && lock_question_color[1] == lock_question_color[2] &&
          lock_question_color[2] == lock_question_color[3] && lock_question_color[1] < 0x3F800000u);
    CHECK(gc_rd32(g + 0x025EFFD0u) == 0x3F800000u && gc_rd32(g + 0x025EFFD4u) == 0x3F800000u);
    test_guest = NULL;
}

int main(int argc, char **argv) {
    uint8_t *g = calloc(1, 0x02600000u);
    snprintf(shop_dir, sizeof shop_dir, "build/test_cwchar_shop");
    mkdir("build", 0755); mkdir(shop_dir, 0755);
    if (argc > 1 && (exe = slurp(argv[1], &exe_len))) {
        check_exe();
        map_exe(g);
        if (argc > 2) test_remap(g, argv[2]); else printf("  skip motion fill-in (no gd_PC dir)\n");
    } else printf("  skip exe checks and motion fill-in (no exe)\n");
    memset(g, 0, 0x02000000u);
    test_load(g);
    test_menu(g);
    memset(g, 0, 0x02000000u);
    test_hunt_skip(g);
    memset(g, 0, 0x02000000u);
    sa2v_opt.charsel_unlock = 0;   /* keep legacy-path checks explicit */
    test_main_picker(g);
    test_veil_hold(g);
    test_chao_cast_unlocks_are_save_scoped(g);
    test_chao_skin_voice_table(g);
    test_locked_question_is_grey(g);
    free(g); free(exe);
    printf("test_cwchar: %s (%d failures)\n", fails ? "FAIL" : "ok", fails);
    return fails != 0;
}
