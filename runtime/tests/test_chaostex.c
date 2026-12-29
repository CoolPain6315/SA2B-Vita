/* test_chaostex.c: native/sa2v_chaostex_game.c (Chaos 0 costumes, as ChaosTextureFix.dll): alias of ModelNum 507 during the
 * display call, restore after, stock model with a valid path untouched, second-pass draw filter by return site. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *ctx_test_wrap1(void *state, uint32_t pc, void *memory);
void *ctx_test_wrap2(void *state, uint32_t pc, void *memory);
int sa2v_chaostex_skip_draw(const uint8_t *g, uint32_t ret);
int sa2v_chaostex_paths_ok(const uint8_t *g, uint32_t o);
extern uint32_t ctx_test_esp;
extern unsigned sa2v_chaostex_alias_calls;
int sa2v_chaostex_kick_skip(const uint8_t *g, uint32_t data, int ships_eff);
int sa2v_chaostex_werehog_point(uint32_t co2, uint32_t pt);
int sa2v_chaostex_anim_check(const uint8_t *g, uint32_t co2, int *cur_o, unsigned *mtn_o, unsigned *mdl_o);
extern int sa2v_chaostex_anim_guard; extern unsigned sa2v_chaostex_anim_skips;

static const char *skin = "";
const char *sa2v_skins_active_name(int ch) { (void)ch; return skin; }

static uint8_t *G; static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static void w32(uint32_t a, uint32_t v) { memcpy(G + a, &v, 4); }
static void w16(uint32_t a, uint16_t v) { memcpy(G + a, &v, 2); }
static uint32_t r32(uint32_t a) { uint32_t v; memcpy(&v, G + a, 4); return v; }
static uint16_t r16(uint32_t a) { uint16_t v; memcpy(&v, G + a, 2); return v; }

#define MODELS 0x01DE9620u
#define ESP 0x00800000u
#define TASK 0x00900000u
#define CO2 0x00900100u
#define AI 0x00A00000u
static uint16_t seen_mn; static uint32_t seen_slot; static int real_calls;
static uint32_t cur_entry(void) { return AI + 16u * (uint32_t)(int16_t)r16(CO2 + 0x178) + 2u; }
void *ctx_test_real1(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls++; seen_mn = r16(cur_entry()); seen_slot = r32(MODELS + 8u * seen_mn + 4u); return m; }
void *ctx_test_real2(void *s, uint32_t pc, void *m) {
    (void)s; (void)pc; real_calls++; seen_mn = r16(cur_entry()); seen_slot = r32(MODELS + 8u * seen_mn + 4u);
    /* draws as 0x732100 makes them, answered by the filter */
    seen_slot |= (uint32_t)sa2v_chaostex_skip_draw(m, 0x00732666u) << 31;
    real_calls += 10 * sa2v_chaostex_skip_draw(m, 0x007326E9u);
    return m;
}

/* build object chain for both fixed paths at base b (valid=1) */
static uint32_t mkobj(uint32_t *next) { uint32_t o = *next; *next += 0x40; return o; }
static uint32_t chain(int valid) {
    static uint32_t next = 0x00B00000u; const uint32_t mdl = 0x00C00000u, pl = 0x00C00100u;
    w32(mdl + 4, pl);
    uint32_t root = mkobj(&next), c = mkobj(&next); w32(root + 0x2C, c); w32(c + 4, mdl);
    static const uint8_t walk[] = { 0x2C, 0x2C, 0x2C, 0x30, 0x2C, 0x2C, 0x2C, 0x2C, 0x30, 0x2C, 0x2C, 0x30, 0x30, 0x2C };
    uint32_t p = root;
    for (unsigned i = 0; i < sizeof walk; i++) { uint32_t n = (i == 0) ? c : mkobj(&next); if (i) w32(p + walk[i], n); else w32(p + walk[i], c); p = n; }
    w32(p + 4, valid ? mdl : 0);
    return root;
}

int main(void) {
    G = calloc(1, 0x10000000u);
    w32(ESP + 4, TASK); w32(TASK + 0x40, CO2); w32(CO2 + 0x198, AI); w16(CO2 + 0x178, 3);
    w16(AI + 16 * 3 + 2, 507); w16(AI + 16 * 0xB3 + 2, 507);
    ctx_test_esp = ESP;
    sa2v_chaostex_anim_guard = 0;   /* the alias / filter checks below run without loaded motions (issue 31 gate tested at the end) */
    const uint32_t good = chain(1), bad = chain(0);
    CHECK(sa2v_chaostex_paths_ok(G, good)); CHECK(!sa2v_chaostex_paths_ok(G, bad)); CHECK(!sa2v_chaostex_paths_ok(G, 0));
    /* stock, valid path: unchanged */
    w32(MODELS + 8 * 507 + 4, good); w32(MODELS + 8 * 525 + 4, good);
    ctx_test_wrap1(0, 0, G); CHECK(seen_mn == 507 && sa2v_chaostex_alias_calls == 0);
    /* stock, invalid path: alias */
    w32(MODELS + 8 * 507 + 4, bad);
    ctx_test_wrap1(0, 0, G); CHECK(seen_mn == 539 && seen_slot == bad);
    CHECK(r16(AI + 16 * 3 + 2) == 507 && r32(MODELS + 8 * 539 + 4) == 0 && r32(MODELS + 8 * 539) == 0);
    /* busy alias slot 539: next free one */
    w32(MODELS + 8 * 539 + 4, 0x1234);
    ctx_test_wrap1(0, 0, G); CHECK(seen_mn == 538); CHECK(r32(MODELS + 8 * 539 + 4) == 0x1234); w32(MODELS + 8 * 539 + 4, 0);
    /* costume: alias even with a valid path; second pass filters */
    skin = "ac0"; w32(MODELS + 8 * 507 + 4, good);
    real_calls = 0; ctx_test_wrap2(0, 0, G);
    CHECK(seen_mn == 539 && (seen_slot >> 31) == 1 && real_calls == 1 + 10);   /* 0xB3 first draw and the default draw skipped */
    w16(CO2 + 0x178, 0xB3); real_calls = 0; ctx_test_wrap2(0, 0, G); CHECK(real_calls == 1);   /* 0xB3: model 526 draw kept */
    w16(CO2 + 0x174, 2); real_calls = 0; ctx_test_wrap2(0, 0, G); CHECK(real_calls == 11);    /* mode 2: skipped */
    w16(CO2 + 0x174, 0); w16(CO2 + 0x178, 0xB4); real_calls = 0; ctx_test_wrap2(0, 0, G); CHECK(real_calls == 1);
    CHECK(!sa2v_chaostex_skip_draw(G, 0x007326E9u));   /* outside the second pass: never */
    skin = ""; w16(CO2 + 0x178, 3); real_calls = 0; ctx_test_wrap2(0, 0, G); CHECK(real_calls == 1 && seen_mn == 507);
    /* Chaos 2: own overlay 525 without the stock path -> the second pass draws 525 as the body, unfiltered, entry restored */
    skin = "637903-chaos-2"; w32(MODELS + 8 * 525 + 4, bad); real_calls = 0; ctx_test_wrap2(0, 0, G);
    CHECK(seen_mn == 525 && seen_slot == bad && real_calls == 1 && r16(AI + 16 * 3 + 2) == 507);
    w16(CO2 + 0x178, 0xB3); real_calls = 0; ctx_test_wrap2(0, 0, G); CHECK(real_calls == 1 && seen_mn == 525 && r16(AI + 16 * 0xB3 + 2) == 507);   /* 0xB3 (507 here too): drawn as 525, unfiltered, restored */
    w16(CO2 + 0x178, 3); w32(MODELS + 8 * 525 + 4, good); skin = "ac0"; real_calls = 0; ctx_test_wrap2(0, 0, G);
    CHECK(real_calls == 11);   /* Artificial Chaos (stock overlay, path valid): DLL behaviour as before */
    skin = "";
    {   /* Chaos kick sparkle (Jast 2026-11-17): skipped for Chaos (CharID2 16) without his own effect pack, never for Rouge */
        uint8_t *M = G; const uint32_t T = 0x00600000u, C = 0x00601000u, D = 0x00602000u;
        uint32_t v = T; memcpy(M + 0x01DEA6E0u + 4u, &v, 4); v = C; memcpy(M + T + 0x40u, &v, 4);
        M[D + 1u] = 1; M[C + 3u] = 16;
        CHECK(sa2v_chaostex_kick_skip(M, D, 0));
        CHECK(!sa2v_chaostex_kick_skip(M, D, 1));      /* Werehog: own recoloured r_kick sprites */
        M[C + 3u] = 5; CHECK(!sa2v_chaostex_kick_skip(M, D, 0));   /* Rouge */
        M[C + 3u] = 16; M[D + 1u] = 0; CHECK(!sa2v_chaostex_kick_skip(M, D, 0));   /* player 0 slot empty */
        CHECK(!sa2v_chaostex_kick_skip(M, 0, 0));
    }
    /* Werehog: feet points -> hand points, anything else unchanged */
    CHECK(sa2v_chaostex_werehog_point(0x1000u, 0x1200u) == 0x11E8 && sa2v_chaostex_werehog_point(0x1000u, 0x120Cu) == 0x11F4);
    CHECK(sa2v_chaostex_werehog_point(0x1000u, 0x11E8u) == 0x11E8 && sa2v_chaostex_werehog_point(0x1000u, 0x5000u) == 0x5000);
    {   /* issue 31: animation-slot gate (motion CharacterAnimations[Anim[Anim[cur]]] and model CharacterModels[Anim[cur].ModelNum]) */
        sa2v_chaostex_anim_guard = 1; skin = ""; w16(CO2 + 0x174, 0);
        w16(CO2 + 0x178, 0x6A); w16(AI + 16 * 0x6A, 0x6A); w16(AI + 16 * 0x6A + 2, 507); w32(MODELS + 8 * 507 + 4, good);
        int cur; unsigned mtn, mdl;
        CHECK(!sa2v_chaostex_anim_check(G, CO2, &cur, &mtn, &mdl) && cur == 0x6A && mtn == 0x6A && mdl == 507);   /* motion 106 not loaded */
        const unsigned sk0 = sa2v_chaostex_anim_skips; real_calls = 0; ctx_test_wrap1(0, 0, G); ctx_test_wrap2(0, 0, G); CHECK(real_calls == 0 && sa2v_chaostex_anim_skips == sk0 + 2);
        w32(0x01DEA700u + 8u * 0x6A + 4u, 0x00D00000u);
        CHECK(sa2v_chaostex_anim_check(G, CO2, &cur, &mtn, &mdl));
        real_calls = 0; ctx_test_wrap1(0, 0, G); CHECK(real_calls == 1);
        w32(MODELS + 8 * 507 + 4, 0); CHECK(!sa2v_chaostex_anim_check(G, CO2, &cur, &mtn, &mdl));   /* model missing */
        sa2v_chaostex_anim_guard = 0; real_calls = 0; ctx_test_wrap1(0, 0, G); CHECK(real_calls == 1);   /* guard off: log only */
        CHECK(sa2v_chaostex_anim_check(G, 0, &cur, &mtn, &mdl));                                         /* no CharObj2: not judged */
    }
    {   /* issue 31 cause: swim animations 117..122 -> motions 182..187 that no file loads; borrowed in a stage, given back */
        const uint32_t MS = 0x01DEA700u, P0 = 0x01DE9600u, A2 = 0x00A20000u, C2 = 0x00A30000u;
        memset(G + MS, 0, 8 * 300); w32(P0, C2); w32(P0 + 4, 0); w32(C2 + 0x198, A2); G[C2 + 3] = 16;   /* CharID2 16 = Chaos */
        w16(C2 + 0x178, 117);   /* in a water animation: no start-of-stage wait (2026-11-23); the swim table 0x16383A0 is absent: old borrow */
        static const int16_t an[123] = { [0] = 260, [6] = 261, [7] = 262, [15] = 15, [117] = 182, [118] = 183, [119] = 184, [120] = 185, [121] = 186, [122] = 187 };
        for (int i = 0; i < 123; i++) w16(A2 + 16u * i, (uint16_t)an[i]);
        w32(MS + 8 * 260, 0x00230000u); w32(MS + 8 * 260 + 4, 0x00D10000u); w32(MS + 8 * 261 + 4, 0x00D20000u);
        w32(MS + 8 * 262 + 4, 0x00D30000u); w32(MS + 8 * 15 + 4, 0x00D40000u); w32(MS + 8 * 184 + 4, 0x00D90000u);   /* 184 really loaded */
        void sa2v_chaostex_swim_frame(uint8_t *g, int in_stage);
        sa2v_chaostex_swim_frame(G, 0); CHECK(r32(MS + 8 * 182 + 4) == 0);                     /* not in a stage: nothing */
        sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 182 + 4) == 0x00D10000u && r16(MS + 8 * 182 + 2) == 0x23 && r16(MS + 8 * 182) == 0);
        CHECK(r32(MS + 8 * 183 + 4) == 0x00D20000u && r32(MS + 8 * 184 + 4) == 0x00D90000u);   /* a loaded slot is untouched */
        CHECK(r32(MS + 8 * 185 + 4) == 0x00D40000u && r32(MS + 8 * 186 + 4) == 0x00D40000u && r32(MS + 8 * 187 + 4) == 0x00D10000u);
        sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 182 + 4) == 0x00D10000u);           /* stable */
        w32(MS + 8 * 261 + 4, 0); sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 183 + 4) == 0x00D10000u);   /* source gone: given back, then stand */
        w32(MS + 8 * 186 + 4, 0x00E00000u); sa2v_chaostex_swim_frame(G, 0);                    /* real load over 186, then stage left */
        CHECK(r32(MS + 8 * 182 + 4) == 0 && r32(MS + 8 * 182) == 0 && r32(MS + 8 * 183 + 4) == 0 && r32(MS + 8 * 185 + 4) == 0 && r32(MS + 8 * 187 + 4) == 0);
        CHECK(r32(MS + 8 * 186 + 4) == 0x00E00000u && r32(MS + 8 * 184 + 4) == 0x00D90000u);
        /* regression 2026-11-21: Sonic (CharID2 0) with his list 117..122 -> 117..122 (121 / 122 = board motions, empty at the first
         * City Escape frame): nothing borrowed; Tikal (15) with the same list: borrowed; Chaos with a list into 117..122: nothing */
        memset(G + MS, 0, 8 * 300);
        for (int i = 117; i <= 122; i++) w16(A2 + 16u * i, (uint16_t)i);
        w32(MS + 8 * 260 + 4, 0x00D10000u); w32(MS + 8 * 261 + 4, 0x00D20000u); w32(MS + 8 * 262 + 4, 0x00D30000u); w32(MS + 8 * 15 + 4, 0x00D40000u);
        G[C2 + 3] = 0; sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 121 + 4) == 0 && r32(MS + 8 * 122 + 4) == 0 && r32(MS + 8 * 117 + 4) == 0);
        G[C2 + 3] = 16; sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 121 + 4) == 0 && r32(MS + 8 * 117 + 4) == 0);
        G[C2 + 3] = 15; sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 121 + 4) == 0x00D40000u && r32(MS + 8 * 117 + 4) == 0x00D10000u);
        sa2v_chaostex_swim_frame(G, 0); CHECK(r32(MS + 8 * 121 + 4) == 0 && r32(MS + 8 * 117 + 4) == 0);   /* given back */
        /* 2026-11-23: the game's swim set (exe .data table 0x16383A0: 86, 117..122, 62 nodes) for Knuckles (4) / Rouge (5) / Chaos / Tikal */
        const uint32_t T = 0x016383A0u;
        w16(T, 86); w16(T + 2, 62); w32(T + 4, 0x0160B87Cu);
        for (int k = 0; k < 6; k++) { w16(T + 8u * (1 + k), (uint16_t)(117 + k)); w16(T + 8u * (1 + k) + 2, 62); w32(T + 8u * (1 + k) + 4, 0x0160C000u + 0x100u * k); }
        w16(T + 8u * 7, 0xFFFF);
        memset(G + MS, 0, 8 * 300); G[C2 + 3] = 4; w16(C2 + 0x178, 0);                     /* Knuckles, list 117..122 -> 117..122, on land */
        w32(MS + 8 * 121 + 4, 0x00E10000u);                                                   /* 121 loaded by the stage (board motion): kept */
        for (int f = 0; f < 59; f++) sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 117 + 4) == 0);                                                     /* start of stage, not in water: wait */
        sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 117 + 4) == 0x0160C000u && r16(MS + 8 * 117 + 2) == 62 && r32(MS + 8 * 122 + 4) == 0x0160C500u);
        CHECK(r32(MS + 8 * 121 + 4) == 0x00E10000u);
        sa2v_chaostex_swim_frame(G, 0); CHECK(r32(MS + 8 * 117 + 4) == 0 && r32(MS + 8 * 121 + 4) == 0x00E10000u);   /* stage left: given back */
        memset(G + MS, 0, 8 * 300); G[C2 + 3] = 5; w16(C2 + 0x178, 118);                   /* Rouge entering water at once: list 117 -> 182 */
        for (int i = 117; i <= 122; i++) w16(A2 + 16u * i, (uint16_t)(i + 65));
        sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 182 + 4) == 0x0160C000u && r32(MS + 8 * 187 + 4) == 0x0160C500u && r16(MS + 8 * 185 + 2) == 62 && r32(MS + 8 * 117 + 4) == 0);
        w32(MS + 8 * 260 + 4, 0); sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 182 + 4) == 0x0160C000u);   /* static source: no give-back */
        memset(G + MS, 0, 8 * 300); w16(C2 + 0x178, 0); sa2v_chaostex_swim_frame(G, 1);      /* stage reload cleared the table: wait again */
        sa2v_chaostex_swim_frame(G, 1); CHECK(r32(MS + 8 * 182 + 4) == 0);
        G[C2 + 3] = 0; w16(C2 + 0x178, 117); for (int i = 117; i <= 122; i++) w16(A2 + 16u * i, (uint16_t)i);
        for (int f = 0; f < 70; f++) sa2v_chaostex_swim_frame(G, 1);
        CHECK(r32(MS + 8 * 117 + 4) == 0 && r32(MS + 8 * 121 + 4) == 0);                     /* Sonic: never */
        w32(T + 8u * 1 + 4, 0x05000000u); G[C2 + 3] = 4; sa2v_chaostex_swim_frame(G, 1);   /* bad table entry (not .data): old borrow */
        CHECK(r32(MS + 8 * 117 + 4) == 0x00D10000u || r32(MS + 8 * 117 + 4) == 0);
        sa2v_chaostex_swim_frame(G, 0);
    }
    printf("test_chaostex: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
