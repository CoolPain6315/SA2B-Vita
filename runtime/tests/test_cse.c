/* test_cse.c: host test of native/sa2v_cse.c (Character Sound Expansion) + the native overlay of native/sa2v_voiceover.c, end to end on a fake guest
 * image: the four hooks (rank / drown / pet / idle) fire exactly on the stock condition, the carrier is served from the resident overlay while the
 * window is open and from the stock afs otherwise, the language rule, the option-off rule.
 * Fixture: python3 -I tools/mods/test_make_cse_ovl.py <dir>.   Usage: test_cse <dir>      (make -C runtime test-cse) */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include "../files/sa2v_vfs.h"
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_voiceover.h"
#include "sa2v_cse.h"
void sa2v_files_log(const char *m) { (void)m; }   /* files/sa2v_vfs.c weak reference (macOS needs it defined) */

sa2v_options_t sa2v_opt;
static unsigned checks, failed;
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

/* ---- the skins side (voiceover.c's references): no costume overlay files on the card ---- */
int sa2v_skins_voice_overlay_at(int jp, int i, char *path, size_t cap) { (void)jp; (void)i; (void)path; (void)cap; return 0; }
int sa2v_skins_voice_overlay(int jp, char *path, size_t cap, int *active) { (void)jp; if (path && cap) path[0] = 0; if (active) *active = 0; return 0; }
int sa2v_skins_voice_gate(const char *path) { (void)path; return 0; }
int sa2v_voice_ovl = 1;
static unsigned vo_notes; static char vo_last[300];
uint64_t sa2v_plat_mono_us(void) { static uint64_t t; return t += 1000000u; }   /* voiceover.c's VOXIO clock */
void sa2v_skins_voice_note(const char *m) { vo_notes++; snprintf(vo_last, sizeof vo_last, "%s", m); }

/* ---- the module's log ---- */
static char logs[40][200]; static unsigned nlogs;
static void tlog(const char *l) { if (nlogs < 40) snprintf(logs[nlogs], sizeof logs[0], "%s", l); nlogs++; }
static int has_log(const char *sub) { for (unsigned i = 0; i < nlogs && i < 40; i++) if (strstr(logs[i], sub)) return 1; return 0; }

/* ---- fake guest ---- */
#define MEMSZ 0x02000000u
static uint8_t *G; static uint8_t ST[4096];
#define W8(a, v)  (G[(a)] = (uint8_t)(v))
#define W16(a, v) gc_wr16(G + (a), (uint16_t)(v))
#define W32(a, v) gc_wr32(G + (a), (uint32_t)(v))
#define ESP0 0x00100000u
#define CO2P 0x01DE9600u
#define CO1P 0x01DEA6C0u
#define LEVEL 0x01934B70u
#define RANKB 0x0174B001u
#define DROWNB 0x0174B002u
#define LANGB 0x0174AFD2u
#define IDLESEL 0x0174B03Cu
#define CO2A 0x01000000u     /* player 0's CharObj2 */
#define CO1A 0x01002000u     /* player 0's CharObj1 / EntityData1 */
#define TASK 0x01200000u     /* an ObjectMaster */
#define TDATA 0x01201000u    /* its data */
#define D2   0x01202000u     /* the Chao-pet object's data2 */

/* plays recorded by the glue stub (the game's PlayVoice 0x443130) */
static uint32_t plays[16]; static unsigned nplays; static uint32_t play_edx;
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    if (fn == 0x443130u && nargs == 1) { if (nplays < 16) plays[nplays] = args[0]; nplays++; play_edx = gc_rd32((uint8_t *)state + GC_EDX); }
    return 0;
}
static uint32_t clk;
static uint32_t fclk(void) { return clk; }
static int rnd_next;
static int frnd(void) { return rnd_next; }

/* the real guest functions: a script advances the state like the game would, then `ret` pops the return address */
static int real_n[4]; static void (*real_cb)(void);
static void *real_common(int k, void *s) { real_n[k]++; if (real_cb) real_cb(); gc_wr32((uint8_t *)s + GC_ESP, gc_rd32((uint8_t *)s + GC_ESP) + 4u); return G; }
void *__real_sub_450780(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return real_common(0, s); }
void *__real_sub_44f7c0(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return real_common(0, s); }
void *__real_sub_46bc60(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return real_common(1, s); }
void *__real_sub_476fd0(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return real_common(2, s); }
void *__real_sub_477bb0(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return real_common(3, s); }
void *__wrap_sub_46bc60(void *, uint32_t, void *); void *__wrap_sub_476fd0(void *, uint32_t, void *); void *__wrap_sub_477bb0(void *, uint32_t, void *);
void *__wrap_sub_450780(void *, uint32_t, void *); void *__wrap_sub_44f7c0(void *, uint32_t, void *);

/* ---- fixture ---- */
static char DIR[400];
static uint8_t *slurp(const char *p, long *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)*n + 1); if (fread(b, 1, (size_t)*n, f) != (size_t)*n) { fclose(f); free(b); return NULL; } fclose(f); return b;
}
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint8_t *STOCK[2]; static long STOCK_N[2];
static uint8_t *clip_file(int jp, unsigned mod_id, long *n) {
    char p[600]; snprintf(p, sizeof p, "%s/clips/gd_PC/%s/%04u.ahx", DIR, jp ? "event_adx" : "event_adx_e", mod_id); return slurp(p, n);
}

/* ---- the VFS ---- */
static sa2v_vfs V;
static int vopen(int jp) { uint32_t err; return sa2v_vfs_open(&V, jp ? "resource/gd_pc/event_adx.afs" : "resource/gd_pc/event_adx_e.afs", 0x80000000u, 3, &err); }
static long vread(int slot, int64_t at, void *buf, long n) {
    sa2v_vfs_file *f = &V.files[slot]; f->pos = at;
    if (sa2v_vfs_sync_pos(&V, f) != 0) return -1;
    long got = 0;
    while (got < n) { int32_t r = V.be.read(V.be.ctx, f->fd, (uint8_t *)buf + got, (uint32_t)(n - got)); if (r < 0) return -1; if (!r) break; got += r; }
    f->pos = at + got; f->os_pos = f->pos; return got;
}
static void vfs_fresh(void) {
    sa2v_voiceover_reset();
    sa2v_vfs_init(&V, &sa2v_fsb_posix, "C:\\SA2", DIR, "build/cse_test/save");
    sa2v_vfs_be_wrap = sa2v_voiceover_wrap;
}
static uint8_t *TOCV[2];      /* the virtual TOC the game read (what its copy holds) */
static long TOCN;
static void boot_read(int jp) {   /* the game's boot: open the afs, read the header + TOC once */
    int s = vopen(jp); CHECK(s >= 0);
    TOCN = 8 + 8 * 2727 + 8;
    free(TOCV[jp]); TOCV[jp] = malloc((size_t)TOCN);
    CHECK(vread(s, 0, TOCV[jp], TOCN) == TOCN);
    sa2v_vfs_close_slot(&V, s);
}
/* what the game gets when it plays `entry` now: 1 = the mod clip (mod_id), 0 = the stock clip, -1 = neither; reads the entry at the offset of the TOC copy */
static int served_clip(int jp, uint32_t entry, unsigned mod_id) {
    int s = vopen(jp); if (s < 0) return -2;
    const uint32_t voff = le32(TOCV[jp] + 8 + 8 * entry), vlen = le32(TOCV[jp] + 12 + 8 * entry);
    uint8_t *b = malloc(vlen); long got = vread(s, voff, b, (long)vlen);
    sa2v_vfs_close_slot(&V, s);
    int r = -1;
    if (got == (long)vlen) {
        long cn = 0; uint8_t *c = clip_file(jp, mod_id, &cn);
        const uint32_t soff = le32(STOCK[jp] + 8 + 8 * entry), ssz = le32(STOCK[jp] + 12 + 8 * entry);
        if (c && (uint32_t)cn <= vlen && !memcmp(b, c, (size_t)cn)) { int z = 1; for (uint32_t i = (uint32_t)cn; i < vlen; i++) if (b[i]) z = 0; if (z) r = 1; }
        if (r < 0 && ssz <= vlen && !memcmp(b, STOCK[jp] + soff, ssz)) { int z = 1; for (uint32_t i = ssz; i < vlen; i++) if (b[i]) z = 0; if (z) r = 0; }
        free(c);
    }
    free(b);
    return r;
}

/* ---- guest state helpers ---- */
static void guest_reset(void) {
    static const uint32_t rg[4][2] = { { 0x01000000u, 0x01400000u }, { 0x01730000u, 0x01750000u }, { 0x01934000u, 0x01936000u }, { 0x01DE9000u, 0x01DEB000u } };
    for (int i = 0; i < 4; i++) memset(G + rg[i][0], 0, rg[i][1] - rg[i][0]);
    memset(ST, 0, sizeof ST); nplays = 0; memset(real_n, 0, sizeof real_n); real_cb = NULL;
    W32(CO2P, CO2A); W32(CO1P, CO1A); W32(TASK + 0x40, TDATA);
}
static void set_char2(int c) { W8(CO2A + 3, c); }
static void *call(void *(*w)(void *, uint32_t, void *), uint32_t arg) {   /* the game calls a cdecl function with one stack argument */
    gc_wr32(ST + GC_ESP, ESP0); W32(ESP0, 0x00500000u); W32(ESP0 + 4, arg);
    void *r = w(ST, 0, G);
    CHECK(gc_rd32(ST + GC_ESP) == ESP0 + 4u);                               /* returned like the real function: the return address popped */
    return r;
}

/* results tasks: the real function advances the counter */
static uint32_t res_from, res_to;
static void res_cb(void) { if (gc_rd32(G + TDATA + 4) == res_from) W32(TDATA + 4, res_to); }
static unsigned run_results(int which, int state_byte, uint32_t from, uint32_t to, int p, int char2, int rank, unsigned level) {
    guest_reset(); set_char2(char2); W8(TDATA, state_byte); W8(TDATA + 1, p); W32(TDATA + 4, from); W8(RANKB, rank); W16(LEVEL, level);
    res_from = from; res_to = to; real_cb = res_cb;
    call(which ? __wrap_sub_450780 : __wrap_sub_44f7c0, TASK);
    return nplays;
}
/* drown: the real function does nothing visible to the hook */
static unsigned run_drown(uint32_t counter, int char2, int flag) {
    guest_reset(); set_char2(char2); W8(TDATA, 0); W32(TDATA + 4, counter); W8(DROWNB, flag);
    call(__wrap_sub_46bc60, TASK);
    return nplays;
}
/* pet: the real function sets the word 0x1F */
static unsigned pet_to;
static void pet_cb(void) { W16(D2 + 6, pet_to); }
static unsigned run_pet(int action, unsigned word_before, unsigned word_after, int char2, int d1_null) {
    guest_reset(); set_char2(char2); W32(TASK + 0x34, D2); W8(D2 + 1, 0); W16(D2 + 6, word_before);
    if (!d1_null) W8(CO1A, action); else W32(CO1P, 0);
    pet_to = word_after; real_cb = pet_cb;
    call(__wrap_sub_476fd0, TASK);
    return nplays;
}
static unsigned run_idle(int char2, int rn, unsigned level, unsigned sel) {
    guest_reset(); set_char2(char2); W16(LEVEL, level); W32(IDLESEL, sel); rnd_next = rn;
    gc_wr32(ST + GC_EAX, CO2A); gc_wr32(ST + GC_ESP, ESP0); W32(ESP0, 0x00474D14u); W32(ESP0 + 4, 0x77u);
    void *r = __wrap_sub_477bb0(ST, 0, G);
    CHECK(r == G);
    CHECK(gc_rd32(ST + GC_ESP) == ESP0 + 4u);              /* either way: the return address popped, the argument left to the caller */
    return nplays;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: test_cse <fixture dir>\n"); return 2; }
    snprintf(DIR, sizeof DIR, "%s", argv[1]);
    char p[600];
    for (int jp = 0; jp < 2; jp++) { snprintf(p, sizeof p, "%s/resource/gd_PC/%s", DIR, jp ? "event_adx.afs" : "event_adx_e.afs"); STOCK[jp] = slurp(p, &STOCK_N[jp]); if (!STOCK[jp]) { fprintf(stderr, "fixture missing (run tools/mods/test_make_cse_ovl.py)\n"); return 2; } }
    G = calloc(1, MEMSZ);
    sa2v_cse_now_ms_fn = fclk; sa2v_cse_rand_fn = frnd;
    setenv("SA2V_CSE_ROOT", "", 1);
    snprintf(p, sizeof p, "%s/cse", DIR); setenv("SA2V_CSE_ROOT", p, 1);

    /* ---- 1. option off at boot: nothing registered, the virtual afs is not built, bytes are the stock bytes ---- */
    sa2v_opt.cse_voices = 0;
    vfs_fresh(); sa2v_cse_reset(); nlogs = 0;
    sa2v_cse_init(NULL, tlog);
    CHECK(nlogs == 0);
    {
        int s = vopen(0); CHECK(s >= 0);
        CHECK(V.files[s].size == STOCK_N[0]);
        uint8_t *b = malloc((size_t)STOCK_N[0]); CHECK(vread(s, 0, b, STOCK_N[0]) == STOCK_N[0] && !memcmp(b, STOCK[0], (size_t)STOCK_N[0])); free(b);
        CHECK(sa2v_voiceover_st.opens_virtual == 0 && sa2v_voiceover_native_bytes(-1) == 0);
        sa2v_vfs_close_slot(&V, s);
    }
    { /* the wrappers are inert with the option off: the real function runs, nothing plays */
        CHECK(run_results(0, 0xF, 0x22, 0x23, 0, 8, 0, 0) == 0 && real_n[0] == 1);
        CHECK(run_drown(0x2D0, 8, 0) == 0 && real_n[1] == 1);
        CHECK(run_pet(0x2B, 0x1E, 0x1F, 8, 0) == 0 && real_n[2] == 1);
        CHECK(run_idle(8, 30000, 1, 0) == 0 && real_n[3] == 1);
        CHECK(!sa2v_cse_gate(1603));
    }

    /* ---- 2. option on, a missing overlay file: one log line, nothing registered ---- */
    sa2v_opt.cse_voices = 1;
    vfs_fresh(); nlogs = 0;
    setenv("SA2V_CSE_ROOT", "/nonexistent-cse-dir", 1);
    sa2v_cse_init(NULL, tlog);
    CHECK(has_log("overlay missing") && has_log("0 of 2 overlay files registered"));
    { int s = vopen(0); CHECK(s >= 0 && V.files[s].size == STOCK_N[0] && sa2v_voiceover_st.opens_virtual == 0); sa2v_vfs_close_slot(&V, s); }

    /* ---- 3. option on: both overlays registered before the first open ---- */
    snprintf(p, sizeof p, "%s/cse", DIR); setenv("SA2V_CSE_ROOT", p, 1);
    vfs_fresh(); sa2v_cse_reset(); nlogs = 0; sa2v_voiceover_st.opens_virtual = 0;
    sa2v_cse_init(NULL, tlog);
    CHECK(has_log("CSE boot: cse_voices on, 2 of 2 overlay files registered"));
    CHECK(!sa2v_voiceover_native_has(0, 1603));                                    /* the layout is built at the first open, not before */
    {
        int s = vopen(0); CHECK(s >= 0);
        CHECK(V.files[s].size > STOCK_N[0] && V.files[s].size % 2048 == 0);
        CHECK(sa2v_voiceover_native_has(0, 1603) && sa2v_voiceover_native_has(0, 1465) && !sa2v_voiceover_native_has(0, 1604));
        CHECK(sa2v_voiceover_native_bytes(0) > 20000);
        sa2v_vfs_close_slot(&V, s);
    }
    /* the Japanese layout holds the nine shared carriers and no idle carrier */
    { int s = vopen(1); CHECK(s >= 0); sa2v_vfs_close_slot(&V, s); }
    CHECK(sa2v_voiceover_native_has(1, 1603) && sa2v_voiceover_native_has(1, 0x5EC) && !sa2v_voiceover_native_has(1, 1468) && !sa2v_voiceover_native_has(1, 1465));
    CHECK(sa2v_voiceover_native_has(-1, 1468) && !sa2v_voiceover_native_has(-1, 5));

    /* ---- 4. delivery needs the game's TOC copy: before the boot TOC read nothing is armed (never the carrier's stock line) ---- */
    sa2v_cse_reset();
    CHECK(run_drown(0x2D0, 8, 0) == 0 && real_n[1] == 1);                       /* arm refused: the game's TOC copy is unread */
    CHECK(!sa2v_cse_gate(0x61E));
    CHECK(has_log("skipped: the game's afs TOC is not the layout's"));
    boot_read(0); boot_read(1);
    {   /* the TOC the game read: a carrier's slot = max(stock, clip), every other entry its stock length, ADXF offsets */
        int s = vopen(0); CHECK(s >= 0);
        uint8_t *toc = TOCV[0];
        /* TOC records: a carrier's slot = max(stock, clip) (sector aligned in the file), every other entry its stock length */
        static const struct { uint32_t carrier, mod; } cm[] = { {0x643, 2765}, {0x641, 2764}, {0x63F, 2763}, {0x63D, 2762}, {0x63B, 2761}, {0x621, 2791}, {0x61E, 2792},
            {0x5ED, 2757}, {0x5EC, 2758}, {1468, 2797}, {1462, 2798}, {1467, 2800}, {1461, 2801}, {1459, 2799}, {1465, 2802} };
        uint32_t nov = 0;
        for (uint32_t i = 0; i < 2727; i++) {
            int is = 0; long cn = 0;
            for (unsigned k = 0; k < sizeof cm / sizeof cm[0]; k++) if (cm[k].carrier == i) { is = 1; uint8_t *c = clip_file(0, cm[k].mod, &cn); free(c); }
            const uint32_t ssz = le32(STOCK[0] + 12 + 8 * i), vl = le32(toc + 12 + 8 * i);
            if (is) { nov++; CHECK(vl == ((uint32_t)cn > ssz ? (uint32_t)cn : ssz)); } else CHECK(vl == ssz);
        }
        CHECK(nov == 15);
        { /* ADXF model: every offset = top + the sectors of the entries before it */
            uint32_t v = le32(toc + 8); int ok = 1;
            for (uint32_t i = 0; i < 2727; i++) { if (le32(toc + 8 + 8 * i) != v) ok = 0; v += (le32(toc + 12 + 8 * i) + 2047u) / 2048u * 2048u; }
            CHECK(ok);
        }
        sa2v_vfs_close_slot(&V, s);
    }

    /* ---- 5. drowning (0x46BC60): fires on counter 0x2D0 only, Tails / Amy only, never when the scene is off ---- */
    sa2v_cse_reset(); nlogs = 0; clk = 1000;
    CHECK(run_drown(0x2D0, 8, 0) == 1 && plays[0] == 0x61E && play_edx == 2 && real_n[1] == 1);                    /* Amy -> Shadow's drown carrier */
    CHECK(sa2v_cse_gate(0x61E) && !sa2v_cse_gate(0x621) && !sa2v_cse_gate(0x643));                                  /* the window is for that entry only */
    CHECK(served_clip(0, 0x61E, 2792) == 1);                                                                        /* the game reads the mod clip */
    CHECK(sa2v_voiceover_serves(0x61E) && sa2v_voiceover_native_serves(-1, 0x61E) && sa2v_voiceover_native_serves(0, 0x61E) && !sa2v_voiceover_native_serves(1, 1468));
    clk += SA2V_CSE_WINDOW_MS - 1; CHECK(sa2v_cse_gate(0x61E));                                                      /* open until the window ends */
    clk += 1;                      CHECK(!sa2v_cse_gate(0x61E) && served_clip(0, 0x61E, 2792) == 0);                 /* closed: the stock clip again */
    CHECK(!sa2v_voiceover_serves(0x61E) && !sa2v_voiceover_native_serves(-1, 0x61E));
    CHECK(run_drown(0x2D0, 2, 0) == 1 && plays[0] == 0x621);                                                         /* Tails -> Sonic's drown carrier */
    CHECK(served_clip(0, 0x621, 2791) == 1);
    CHECK(run_drown(0x2CF, 8, 0) == 0 && run_drown(0x2D1, 8, 0) == 0);                                              /* not one frame early / late */
    CHECK(run_drown(0x2D0, 8, 1) == 0);                                                                              /* [0x174B002] == 1 */
    for (int c = 0; c < 17; c++) if (c != 2 && c != 8) CHECK(run_drown(0x2D0, c, 0) == 0);                          /* stock characters: nothing */
    CHECK(run_drown(0x2D0, 8, 2) == 1);                                                                              /* only the value 1 blocks */

    /* ---- 6. petting a Chao (0x476FD0) ---- */
    sa2v_cse_reset(); clk += 100000;
    CHECK(run_pet(0x2B, 0x1E, 0x1F, 8, 0) == 1 && plays[0] == 0x5ED && real_n[2] == 1 && served_clip(0, 0x5ED, 2757) == 1);   /* Amy */
    CHECK(run_pet(0x2B, 0x1E, 0x1F, 15, 0) == 1 && plays[0] == 0x5EC && served_clip(0, 0x5EC, 2758) == 1);                       /* Tikal */
    CHECK(run_pet(0x2B, 0x1E, 0x1E, 8, 0) == 0);          /* the word stays 0x1E: not the frame after */
    CHECK(run_pet(0x2B, 0x1D, 0x1F, 8, 0) == 0);          /* the word was not 0x1E before */
    CHECK(run_pet(0x2B, 0x1F, 0x1F, 8, 0) == 0);          /* already 0x1F: no second fire */
    CHECK(run_pet(0x2A, 0x1E, 0x1F, 8, 0) == 0);          /* the action byte is not 0x2B */
    CHECK(run_pet(0x2B, 0x1E, 0x1F, 8, 1) == 0);          /* no player data */
    for (int c = 0; c < 17; c++) if (c != 8 && c != 15) CHECK(run_pet(0x2B, 0x1E, 0x1F, c, 0) == 0);

    /* ---- 7. stage rank: both results tasks, exactly the 0x22 -> 0x23 step ---- */
    sa2v_cse_reset(); clk += 100000;
    for (int which = 0; which < 2; which++) {
        const int S = which ? 7 : 0xF;
        for (int rank = 0; rank < 5; rank++) {
            CHECK(run_results(which, S, 0x22, 0x23, 0, 8, rank, 1) == 1 && plays[0] == sa2v_cse_rank_carrier[rank] && real_n[0] == 1);   /* Amy: carrier */
            CHECK(served_clip(0, sa2v_cse_rank_carrier[rank], sa2v_cse_rank_amy[rank]) == 1);
        }
        for (int rank = 0; rank < 5; rank++) {
            guest_reset(); set_char2(2); W8(TDATA, S); W8(TDATA + 1, 0); W32(TDATA + 4, 0x22); W8(RANKB, rank); W16(LEVEL, 1);
            W32(0x173B7E4u + 4u * (uint32_t)rank, 1300 + rank); W32(0x173B80Cu + 4u * (uint32_t)rank, 1400 + rank);
            res_from = 0x22; res_to = 0x23; real_cb = res_cb; call(which ? __wrap_sub_450780 : __wrap_sub_44f7c0, TASK);
            CHECK(nplays == 1 && plays[0] == (uint32_t)(1300 + rank));                                                            /* Tails: the stock table, no carrier */
            guest_reset(); set_char2(3); W8(TDATA, S); W8(TDATA + 1, 0); W32(TDATA + 4, 0x22); W8(RANKB, rank); W16(LEVEL, 1);
            W32(0x173B7E4u + 4u * (uint32_t)rank, 1300 + rank); W32(0x173B80Cu + 4u * (uint32_t)rank, 1400 + rank);
            real_cb = res_cb; call(which ? __wrap_sub_450780 : __wrap_sub_44f7c0, TASK);
            CHECK(nplays == 1 && plays[0] == (uint32_t)(1400 + rank));                                                            /* Eggman */
        }
        CHECK(run_results(which, S, 0x21, 0x22, 0, 8, 0, 1) == 0);                    /* one frame early: the step 0x21 -> 0x22 */
        CHECK(run_results(which, S, 0x23, 0x24, 0, 8, 0, 1) == 0);                    /* one frame late */
        CHECK(run_results(which, S, 0x22, 0x22, 0, 8, 0, 1) == 0);                    /* the counter did not advance */
        CHECK(run_results(which, S ^ 1, 0x22, 0x23, 0, 8, 0, 1) == 0);                /* the other task's state byte */
        CHECK(run_results(which, S, 0x22, 0x23, 0, 8, 0, 0x46) == 0);                 /* stage 0x46: no rank line */
        CHECK(run_results(which, S, 0x22, 0x23, 0, 8, 5, 1) == 0);                    /* rank outside 0..4 */
        for (int c = 0; c < 17; c++) if (c != 2 && c != 3 && c != 8) CHECK(run_results(which, S, 0x22, 0x23, 0, c, 0, 1) == 0);   /* the game's own 0 1 4 5 6 7 ... */
        guest_reset(); set_char2(2); W8(TDATA, S); W32(TDATA + 4, 0x22); W8(RANKB, 0); W32(0x173B7E4u, 0xFFFFFFFFu); res_from = 0x22; res_to = 0x23; real_cb = res_cb;
        call(which ? __wrap_sub_450780 : __wrap_sub_44f7c0, TASK); CHECK(nplays == 0);                                            /* a -1 entry: skipped */
        guest_reset(); set_char2(8); W8(TDATA, S); W8(TDATA + 1, 1); W32(TDATA + 4, 0x22); W8(RANKB, 2); W16(LEVEL, 1);            /* player 1 */
        W32(CO2P + 4, CO2A + 0x100); W8(CO2A + 0x100 + 3, 8); W8(CO2A + 3, 0); res_from = 0x22; res_to = 0x23; real_cb = res_cb;
        call(which ? __wrap_sub_450780 : __wrap_sub_44f7c0, TASK); CHECK(nplays == 1 && plays[0] == 0x63F);
    }

    /* ---- 8. idle voice (0x477BB0): Amy and Tikal only, the mod's own roll ---- */
    sa2v_cse_reset(); clk += 100000;
    CHECK(run_idle(8, 20000, 1, 0) == 1 && plays[0] == 1468 && real_n[3] == 0 && served_clip(0, 1468, 2797) == 1);   /* r > 0.5, selector 0: Amy a */
    CHECK(run_idle(8, 20000, 1, 1) == 1 && plays[0] == 1462 && served_clip(0, 1462, 2798) == 1);                       /* selector 1: Amy b */
    CHECK(run_idle(8, 20000, 1, 2) == 1 && plays[0] == 1468);                                                            /* only bit 0 counts */
    CHECK(run_idle(8, 16385, 1, 0) == 1 && plays[0] == 1468);                                                            /* the first value above 0.5 */
    CHECK(run_idle(8, 16384, 1, 0) == 0 && real_n[3] == 0);                                                              /* r == 0.5: nothing outside Chao World */
    CHECK(run_idle(8, 100, 1, 0) == 0);
    CHECK(run_idle(8, 100, 90, 0) == 1 && plays[0] == 1459 && served_clip(0, 1459, 2799) == 1);                         /* Chao World: the garden line */
    CHECK(run_idle(8, 16384, 90, 1) == 1 && plays[0] == 1459);
    CHECK(run_idle(8, 20000, 90, 0) == 1 && plays[0] == 1468);                                                           /* Chao World, r high: the ordinary idle */
    CHECK(run_idle(15, 20000, 1, 0) == 1 && plays[0] == 1467 && served_clip(0, 1467, 2800) == 1);                       /* Tikal: Shadow's idle a / b */
    CHECK(run_idle(15, 20000, 1, 1) == 1 && plays[0] == 1461 && served_clip(0, 1461, 2801) == 1);
    CHECK(run_idle(15, 100, 90, 0) == 1 && plays[0] == 1465 && served_clip(0, 1465, 2802) == 1);                        /* Chao World: Knuckles' b entry */
    CHECK(run_idle(15, 100, 1, 0) == 0);
    for (int c = 0; c < 17; c++) if (c != 8 && c != 15) { CHECK(run_idle(c, 20000, 1, 0) == 0 && real_n[3] == 1); }   /* every other character: the game's own function */
    sa2v_opt.cse_voices = 0; CHECK(run_idle(8, 20000, 1, 0) == 0 && real_n[3] == 1); CHECK(run_drown(0x2D0, 8, 0) == 0); sa2v_opt.cse_voices = 1;   /* live off */

    /* ---- 9. Japanese voice language: the clips the Japanese afs has play, there are no idle clips (the game's own idle runs) ---- */
    sa2v_cse_reset(); clk += 100000;
    { guest_reset(); set_char2(8); W8(LANGB, 1); W8(TDATA, 0); W32(TDATA + 4, 0x2D0); W8(DROWNB, 0); call(__wrap_sub_46bc60, TASK);
      CHECK(nplays == 1 && plays[0] == 0x61E && served_clip(1, 0x61E, 2792) == 1); }
    { guest_reset(); set_char2(15); W8(LANGB, 1); W32(TASK + 0x34, D2); W8(D2 + 1, 0); W16(D2 + 6, 0x1E); W8(CO1A, 0x2B); pet_to = 0x1F; real_cb = pet_cb; call(__wrap_sub_476fd0, TASK);
      CHECK(nplays == 1 && plays[0] == 0x5EC && served_clip(1, 0x5EC, 2758) == 1); }
    { guest_reset(); set_char2(8); W8(LANGB, 1); W16(LEVEL, 1); rnd_next = 20000; gc_wr32(ST + GC_EAX, CO2A); gc_wr32(ST + GC_ESP, ESP0); W32(ESP0, 1); W32(ESP0 + 4, 1);
      __wrap_sub_477bb0(ST, 0, G); CHECK(nplays == 0 && real_n[3] == 1); }                                           /* Japanese: no idle clip -> the stock function */
    { guest_reset(); set_char2(8); W8(LANGB, 1); W8(TDATA, 0xF); W8(TDATA + 1, 0); W32(TDATA + 4, 0x22); W8(RANKB, 4); W16(LEVEL, 1); res_from = 0x22; res_to = 0x23; real_cb = res_cb;
      call(__wrap_sub_44f7c0, TASK); CHECK(nplays == 1 && plays[0] == 0x63B && served_clip(1, 0x63B, 2761) == 1); }

    /* ---- 10. resident: the overlay files can disappear, the clip still plays (no card I/O when a line plays) ---- */
    {
        char a[600], b[600], c[600], d[600];
        snprintf(a, sizeof a, "%s/cse/sa2v_cse_e.ovl", DIR); snprintf(b, sizeof b, "%s/cse/sa2v_cse_e.hidden", DIR);
        snprintf(c, sizeof c, "%s/cse/sa2v_cse_j.ovl", DIR); snprintf(d, sizeof d, "%s/cse/sa2v_cse_j.hidden", DIR);
        CHECK(rename(a, b) == 0 && rename(c, d) == 0);
        sa2v_cse_reset(); clk += 100000;
        guest_reset(); set_char2(8); W8(TDATA, 0); W32(TDATA + 4, 0x2D0); call(__wrap_sub_46bc60, TASK);
        CHECK(nplays == 1 && served_clip(0, 0x61E, 2792) == 1);
        guest_reset(); set_char2(8); W8(LANGB, 1); W8(TDATA, 0); W32(TDATA + 4, 0x2D0); call(__wrap_sub_46bc60, TASK);
        CHECK(nplays == 1 && served_clip(1, 0x61E, 2792) == 1);
        CHECK(rename(b, a) == 0 && rename(d, c) == 0);
    }

    /* ---- 11. event log: the first 20 events only; the counter keeps counting ---- */
    sa2v_cse_reset(); nlogs = 0; clk += 100000;
    for (int i = 0; i < 30; i++) { run_drown(0x2D0, 8, 0); clk += 5000; }
    { unsigned ev = 0; for (unsigned i = 0; i < nlogs && i < 40; i++) if (!strcmp(logs[i], "CSE drown char2=8 clip=2792 carrier=1566")) ev++;
      CHECK(ev == 20 && sa2v_cse_events() == 30 && has_log("CSE overlay resident:")); }

    printf("test_cse: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
