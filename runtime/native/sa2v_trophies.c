/* sa2v_trophies.c: see sa2v_trophies.h. Guest addresses below are VERIFIED by disassembly of the unpacked Steam exe
 * (llvm-objdump, 2026-11-04) or by the repo audits named at each line; HYPOTHESIS marks the rest. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_trophies.h"
#include "sa2v_trophy_id.h"

int sa2v_trophies = 1;
int sa2v_trophy_id_base = SA2V_TROPHY_ID_BASE;
int sa2v_trophy_try = 1;   /* run.cfg trophy_try=1 (test runs) or the file ux0:data/sa2v/trophy_try */
volatile int sa2v_trophy_dialog_active;

/* ------------------------------------------------------------------ guest state (read only) */
#define G_LEVEL_TABLE   0x0173D080u   /* 29 dwords: the level ids the emblem counter 0x445A40 walks (docs/features/AUDIT_EMBLEMS.md; loop at 0x446210) */
#define G_LEVEL_TABLE_N 29
#define G_LEVELS        0x01DEC638u   /* Levels[id].Ranks[0..4] at + id * 0xC4; rank 5 = A (helper 0x445900 compares each byte with 5) */
#define G_LEVEL_STRIDE  0xC4u
#define G_LEVEL_MAX     62u
#define G_EMBLEMS       0x01DEC60Eu   /* unsigned byte, recomputed by 0x445A40; 180 max (cmp al, 0xB4 at 0x4463ED) */
#define G_PROG_HERO     0x01DEC60Bu   /* story progress bytes written by 0x4436A0 (AUDIT_EMBLEMS.md section 3); +1 Dark, +2 Last */
#define G_STORY_FLAG    0x01DEFA93u   /* [0] Hero, [1] Dark, [2] Last story cleared (set by 0x445A40 at 0x4460DE/0x446134/0x446188; the Boss menu gates row n on FA93+n) */
#define G_BOSS_FLAG     0x01DEFA96u   /* Boss Attack emblems Hero, Dark, All (0x4522B0; sa2v_bosssel_game.c) */
#define G_KART_EMBLEM2  0x01DEF5D6u   /* KartRace[2].Emblem (AUDIT_EMBLEMS.md: 0x1DEF5B0 + 13 * 2 + 12); index 2 = expert is HYPOTHESIS */
#define G_SAVE_INDEX    0x0173D06Cu   /* 1 selects the second Chao set, anything else the first (0x530F03: cmp eax,1 / xor) */
#define G_CHAO_BASE     0x019F6EC4u   /* Chao slot 0 (0x530F0E, 0x531AE2); slot stride 0x800 (shl 0xB), set stride 0xCA6C, 0xC000 / 0x800 = 24 slots */
#define G_CHAO_SET      0xCA6Cu
#define G_CHAO_SLOTS    24
#define C_NAME          0x12u         /* char Name[7]; offsets from the SA2 Mod Loader header ChaoDataBase (Type at 0x80 matches 0x530F37) */
#define C_STAT_LEVELS   0x30u         /* byte levels: swim fly run power stamina luck intelligence (HYPOTHESIS: order) */
#define C_TYPE          0x80u         /* ChaoType: 6/9/12/15/18/21 Hero_*, 7/10/13/16/19/22 Dark_* */

/* number of levels with all five ranks A that the "all stages" trophy needs: the whole emblem-counter list */
#define LEGEND_LEVELS   G_LEVEL_TABLE_N

typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t gb(const uint8_t *g, uint32_t a) { return g[a]; }
static inline uint32_t gd(const uint8_t *g, uint32_t a) { return *(const u32u *)(g + a); }

static int level_all_a(const uint8_t *g, uint32_t lv) {
    const uint8_t *r = g + G_LEVELS + lv * G_LEVEL_STRIDE;
    return r[0] == 5 && r[1] == 5 && r[2] == 5 && r[3] == 5 && r[4] == 5;
}

static const char *const tags[SA2V_TROPHY_COUNT] = {
    "first_stage", "chao_named", "chao_lv10", "hero_clear", "dark_clear", "boss_attack", "a_rank_stage", "hero_dark_chao",
    "last_clear", "kart_expert", "emblem90", "all_a", "level4", "karate", "emblem180" };
const char *sa2v_trophy_tag(int id) { return id >= 0 && id < SA2V_TROPHY_COUNT ? tags[id] : "?"; }
uint32_t sa2v_trophy_implemented(void) { return ((1u << SA2V_TROPHY_COUNT) - 1u) & ~((1u << 12) | (1u << 13)); }

uint32_t sa2v_trophy_eval(const uint8_t *g) {
    uint32_t m = 0;
    if (!g) return 0;
    const uint32_t emblems = gb(g, G_EMBLEMS);
    const int hero = gb(g, G_STORY_FLAG) != 0, dark = gb(g, G_STORY_FLAG + 1) != 0, last = gb(g, G_STORY_FLAG + 2) != 0;
    /* 0 first stage: a story's progress byte moved past its start (HYPOTHESIS: ">= 2 after the first stage"), or a story is cleared */
    if (gb(g, G_PROG_HERO) >= 2 || gb(g, G_PROG_HERO + 1) >= 2 || hero || dark) m |= 1u << 0;
    if (hero) m |= 1u << 3;
    if (dark) m |= 1u << 4;
    if (last) m |= 1u << 8;
    if (gb(g, G_BOSS_FLAG) && gb(g, G_BOSS_FLAG + 1) && gb(g, G_BOSS_FLAG + 2)) m |= 1u << 5;
    if (gb(g, G_KART_EMBLEM2)) m |= 1u << 9;
    if (emblems >= 90) m |= 1u << 10;
    if (emblems >= 180) m |= 1u << 14;
    /* levels: ids from the guest's own list; 6 = one stage with five A ranks, 11 = every listed stage with five A ranks.
     * The list must hold distinct valid ids (an unfilled all-zero table must not count "level 0" 29 times). */
    {
        uint32_t ids[G_LEVEL_TABLE_N]; int ok = 1, any_a = 0, all_a = 0;
        for (int i = 0; i < G_LEVEL_TABLE_N; i++) {
            ids[i] = gd(g, G_LEVEL_TABLE + 4u * i);
            if (ids[i] >= G_LEVEL_MAX) ok = 0;
            for (int j = 0; ok && j < i; j++) if (ids[j] == ids[i]) ok = 0;
        }
        if (ok) {
            for (int i = 0; i < G_LEVEL_TABLE_N; i++) { if (level_all_a(g, ids[i])) { any_a = 1; all_a++; } }
            if (any_a) m |= 1u << 6;
            if (all_a >= LEGEND_LEVELS) m |= 1u << 11;
        }
    }
    /* Chao: slots of the active set */
    {
        const uint32_t set = gd(g, G_SAVE_INDEX) == 1 ? G_CHAO_SET : 0;
        int h = 0, d = 0;
        for (int i = 0; i < G_CHAO_SLOTS; i++) {
            const uint32_t b = G_CHAO_BASE + set + 0x800u * (uint32_t)i;
            const uint32_t type = gb(g, b + C_TYPE);
            if (!type || type > 0x19) continue;                      /* empty slot / not a ChaoType */
            if (gb(g, b + C_NAME)) m |= 1u << 1;
            if (gb(g, b + C_STAT_LEVELS) >= 10 && gb(g, b + C_STAT_LEVELS + 1) >= 10 && gb(g, b + C_STAT_LEVELS + 2) >= 10 &&
                gb(g, b + C_STAT_LEVELS + 3) >= 10 && gb(g, b + C_STAT_LEVELS + 4) >= 10) m |= 1u << 2;
            if (type >= 6 && type <= 22) { if ((type - 6) % 3 == 0) h = 1; else if ((type - 6) % 3 == 1) d = 1; }
        }
        if (h && d) m |= 1u << 7;
    }
    return m;
}

/* ------------------------------------------------------------------ unlock queue */
static volatile int q_lock;
static int q_buf[32]; static unsigned q_head, q_tail;
static uint32_t m_queued, m_known, m_dropped; static uint8_t m_tries[SA2V_TROPHY_COUNT];
static void (*tlog)(const char *);

static void tl(const char *l) { if (tlog) tlog(l); }
static void lock(void) { while (__sync_lock_test_and_set(&q_lock, 1)) { } }
static void unlock_(void) { __sync_lock_release(&q_lock); }

void sa2v_trophy_unlock(int id) {
    if (id < 0 || id >= SA2V_TROPHY_COUNT) return;
    lock();
    const uint32_t bit = 1u << id;
    if (!((m_queued | m_known | m_dropped) & bit) && q_tail - q_head < 32) { m_queued |= bit; q_buf[q_tail++ & 31] = id; }
    unlock_();
}
void sa2v_trophy_mark_unlocked(uint32_t mask) { lock(); m_known |= mask & ((1u << SA2V_TROPHY_COUNT) - 1u); unlock_(); }
int sa2v_trophy_pending(void) { lock(); int n = (int)(q_tail - q_head); unlock_(); return n; }
uint32_t sa2v_trophy_dropped(void) { return m_dropped; }
static uint32_t cand_prev, polled_once; static unsigned frames;
void sa2v_trophy_reset(void) { cand_prev = 0; frames = 0; lock(); q_head = q_tail = 0; m_queued = m_known = m_dropped = 0; memset(m_tries, 0, sizeof m_tries); unlock_(); }

int sa2v_trophy_pump(int (*fn)(int, int *)) {
    int ok = 0;
    lock(); unsigned n = q_tail - q_head; unlock_();
    while (n--) {
        lock();
        if (q_head == q_tail) { unlock_(); break; }
        const int id = q_buf[q_head++ & 31];
        const int skip = (m_known >> id) & 1;
        unlock_();
        if (skip) { lock(); m_queued &= ~(1u << id); unlock_(); continue; }
        int plat = -1;
        const int r = fn(id + sa2v_trophy_id_base, &plat);
        lock();
        if (r >= 0) { m_known |= 1u << id; m_queued &= ~(1u << id); ok++; unlock_();
            char l[160]; snprintf(l, sizeof l, "TROPHY unlock id=%d (%s) ok", id, sa2v_trophy_tag(id)); tl(l);
            if (plat >= 0) { snprintf(l, sizeof l, "TROPHY platinum reported by the system: id %d", plat); tl(l); }
        } else if (++m_tries[id] >= 3) { m_dropped |= 1u << id; m_queued &= ~(1u << id); unlock_();
            char l[160]; snprintf(l, sizeof l, "TROPHY unlock id=%d (%s) DROPPED after 3 failures", id, sa2v_trophy_tag(id)); tl(l);
        } else { q_buf[q_tail++ & 31] = id; unlock_();
            char l[160]; snprintf(l, sizeof l, "TROPHY unlock id=%d (%s) FAILED 0x%08X (attempt %d/3)", id, sa2v_trophy_tag(id), (unsigned)r, m_tries[id]);
            tl(l);
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ frame poll */
static volatile int st = SA2V_TROPHY_ST_OFF;
int sa2v_trophies_state(void) { return st; }
static int alive(void) { return sa2v_trophies && st != SA2V_TROPHY_ST_NOPACK && st != SA2V_TROPHY_ST_FAILED; }

void sa2v_trophies_poll_now(const uint8_t *g) {
    if (!alive()) return;
    const uint32_t now = sa2v_trophy_eval(g);
    const uint32_t stable = now & cand_prev;      /* true in two consecutive polls */
    cand_prev = now;
    polled_once++;
    for (int i = 0; i < SA2V_TROPHY_COUNT; i++) if ((stable >> i) & 1) sa2v_trophy_unlock(i);
}
static volatile int s_in_gameplay;
volatile unsigned sa2v_trophy_frames_seen;
void sa2v_trophies_frame(const uint8_t *g) {
    if (g) {
        /* Wave 51: fix swapped addresses — 0x0174B040 is GameMode (u32: 4=Load, 5=Ingame, 12=Menu), 0x01934BE0 is GameState (u16: 7=LoadFinished, 16=Ingame)! */
        const uint32_t gm = (uint32_t)g[0x0174B040u] | ((uint32_t)g[0x0174B041u] << 8) | ((uint32_t)g[0x0174B042u] << 16) | ((uint32_t)g[0x0174B043u] << 24);
        const uint16_t gs = (uint16_t)g[0x01934BE0u] | ((uint16_t)g[0x01934BE1u] << 8);
        const int in_gp = (gm == 4u || gm == 5u || gm == 6u || gm == 7u || gm == 8u || gm == 17u ||
                           gs == 7u || gs == 12u || gs == 13u || gs == 14u || gs == 15u || gs == 16u);
        __atomic_store_n(&s_in_gameplay, in_gp, __ATOMIC_RELAXED);
    }
    sa2v_trophy_frames_seen = ++frames;
    if (frames % 30) return;
    sa2v_trophies_poll_now(g);
}

/* ------------------------------------------------------------------ pack checks (pure, host-tested) */
int sa2v_trophy_id_valid(const char *s) {
    if (!s) return 0;
    for (int i = 0; i < 9; i++) if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) return 0;
    return s[9] == 0;
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
/* TRP (big endian): magic DC A2 4D 00, u32 version, u64 size, u32 count, u32 entry size 0x40, ...; entries at 0x40:
 * {char name[32], u64 offset, u64 size, ...} (tools/trophies/make_trp.py) */
int sa2v_trophy_trp_find(const uint8_t *h, size_t n, const char *name, uint64_t *off, uint64_t *size) {
    if (!h || n < 0x40 || be32(h) != 0xDCA24D00u || be32(h + 0x14) != 0x40u) return -1;
    const uint32_t cnt = be32(h + 0x10);
    if (cnt == 0 || cnt > 4096) return -1;
    for (uint32_t i = 0; i < cnt; i++) {
        const size_t e = 0x40u + 0x40u * (size_t)i;
        if (e + 0x40u > n) return -1;
        if (!strncmp((const char *)h + e, name, 32)) { if (off) *off = be64(h + e + 32); if (size) *size = be64(h + e + 40); return 0; }
    }
    return -2;
}
int sa2v_trophy_sfm_check(const char *sfm, size_t n, const char *want, int *platinum, char *found, size_t cap) {
    if (platinum) *platinum = 0;
    if (found && cap) found[0] = 0;
    if (!sfm) return -1;
    const char *a = NULL, *b = NULL;
    for (size_t i = 0; i + 10 <= n; i++) if (!memcmp(sfm + i, "<npcommid>", 10)) { a = sfm + i + 10; break; }
    if (a) for (const char *p = a; p + 11 <= sfm + n; p++) if (!memcmp(p, "</npcommid>", 11)) { b = p; break; }
    if (platinum) for (size_t i = 0; i + 9 <= n; i++) if (!memcmp(sfm + i, "ttype=\"P\"", 9)) { *platinum = 1; break; }
    if (!a || !b) return -1;
    const size_t len = (size_t)(b - a);
    if (found && cap) { const size_t k = len < cap - 1 ? len : cap - 1; memcpy(found, a, k); found[k] = 0; }
    return (want && strlen(want) == len && !memcmp(a, want, len)) ? 0 : -2;
}

/* ------------------------------------------------------------------ setup dialog decisions (pure, host-tested) */
/* One decision per presented frame while the dialog runs. status: SceCommonDialogStatus from sceNpTrophySetupDialogGetStatus (1 = RUNNING). */
int sa2v_trophy_dlg_decide(int status, unsigned elapsed_ms, int abort_sent) {
    if (status != 1) return SA2V_TROPHY_DLG_FINISH;
    if (!abort_sent) return elapsed_ms >= SA2V_TROPHY_DLG_CAP_MS ? SA2V_TROPHY_DLG_ABORT : SA2V_TROPHY_DLG_CONTINUE;
    return elapsed_ms >= SA2V_TROPHY_DLG_CAP_MS + SA2V_TROPHY_DLG_GRACE_MS ? SA2V_TROPHY_DLG_GIVEUP : SA2V_TROPHY_DLG_CONTINUE;
}
/* 1 once, when the progress report (update count) is due: 5 s after the dialog started */
int sa2v_trophy_dlg_report_due(unsigned elapsed_ms, int already_reported) { return !already_reported && elapsed_ms >= SA2V_TROPHY_DLG_REPORT_MS; }

/* ------------------------------------------------------------------ Vita backend */
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/stat.h>
#include <psp2/sysmodule.h>
#include <psp2/common_dialog.h>
#include <psp2/apputil.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/io/fcntl.h>
#include <psp2/appmgr.h>

/* VitaSDK has no header for these (the setup dialog calls are exported by SceCommonDialog, the rest by SceNpTrophy);
 * the signatures follow the working homebrew code of Rinnegatamante / DeltaruneVita (docs/features/TROPHIES.md). */
typedef struct { uint32_t bits[4]; } sa2v_np_flags;
typedef struct { int sdkVersion; SceCommonDialogParam commonParam; int context; int options; uint8_t reserved[128]; } sa2v_np_setup_param;
typedef struct { int result; uint8_t reserved[128]; } sa2v_np_setup_result;
extern int sceNpTrophyInit(void *opt);
extern int sceNpTrophyCreateContext(int *ctx, const char *comm_id, const char *comm_sign, uint64_t options);
extern int sceNpTrophyCreateHandle(int *handle);
extern int sceNpTrophyDestroyHandle(int handle);
extern int sceNpTrophyUnlockTrophy(int ctx, int handle, int id, int *platinum_id);
extern int sceNpTrophyGetTrophyUnlockState(int ctx, int handle, sa2v_np_flags *flags, uint32_t *count);
extern int sceNpTrophySetupDialogInit(sa2v_np_setup_param *p);
extern int sceNpTrophySetupDialogGetStatus(void);
extern int sceNpTrophySetupDialogGetResult(sa2v_np_setup_result *r);
extern int sceNpTrophySetupDialogAbort(void);
extern int sceNpTrophySetupDialogTerm(void);

#define OLD_PACK_PATH "app0:sce_sys/trophy/SA2V00001_00/TROPHY.TRP"   /* the pre-2026-11-14 made-up id (C0-11133-9) */
static int s_ctx = -1;
static char s_base[16], s_commid[16], s_pack[64];
static uint8_t s_trpbuf[0x40 + 0x40 * 160];   /* TRP header + entry table (160 files max checked) */
static char s_sfm[32768];
static void logf1(const char *fmt, unsigned a);

/* Pre-flight on the pack file, before any system call: TROPCONF.SFM must name the comm id we pass, else the system dialog would
 * show an error over the game. Also detects a Platinum (ids shift by 1). 0 = ok. */
static int pack_preflight(void) {
    char l[220];
    const SceUID fd = sceIoOpen(s_pack, SCE_O_RDONLY, 0);
    if (fd < 0) { logf1("TROPHY off: cannot open the pack (0x%08X)", (unsigned)fd); return -1; }
    const int got = sceIoRead(fd, s_trpbuf, sizeof s_trpbuf);
    uint64_t off = 0, size = 0;
    const int f = got > 0 ? sa2v_trophy_trp_find(s_trpbuf, (size_t)got, "TROPCONF.SFM", &off, &size) : -1;
    int r = -1;
    if (f == 0 && size > 0 && size < sizeof s_sfm && sceIoLseek(fd, (SceOff)off, SCE_SEEK_SET) == (SceOff)off &&
        sceIoRead(fd, s_sfm, (SceSize)size) == (int)size) r = 0;
    sceIoClose(fd);
    if (r) { snprintf(l, sizeof l, "TROPHY off: the pack is not a readable TRP (header read %d, TROPCONF.SFM %d, size %llu)", got, f, (unsigned long long)size); tl(l); return -1; }
    int plat = 0; char found[24];
    const int c = sa2v_trophy_sfm_check(s_sfm, (size_t)size, s_commid, &plat, found, sizeof found);
    if (c) { snprintf(l, sizeof l, "TROPHY off: the pack's TROPCONF.SFM npcommid is '%s', the app passes '%s': rebuild it (tools/trophies/make_trp.py)", found, s_commid); tl(l); return -1; }
    sa2v_trophy_id_base = plat ? 1 : 0;
    snprintf(l, sizeof l, "TROPHY pack ok: %s, %u files, npcommid %s, platinum %s -> SA2 trophy 0 = system id %d", s_pack, (unsigned)be32(s_trpbuf + 0x10), found, plat ? "yes" : "no", sa2v_trophy_id_base);
    tl(l);
    return 0;
}

static void sleep_ms(unsigned ms) { sceKernelDelayThread(ms * 1000u); }
static void logf1(const char *fmt, unsigned a) { char l[200]; snprintf(l, sizeof l, fmt, a); tl(l); }

static int real_unlock(int sys_id, int *plat) {
    int h = -1, r = sceNpTrophyCreateHandle(&h);
    if (r < 0) return r;
    r = sceNpTrophyUnlockTrophy(s_ctx, h, sys_id, plat);
    sceNpTrophyDestroyHandle(h);
    return r;
}

/* The whole system dialog (config, Init, per-frame Update, GetStatus, GetResult, Term) now runs on the RENDER thread, inside the
 * GXM present, so Init and sceCommonDialogUpdate share one thread (HYPOTHESIS for the 90 s hang of build 16: Init was on this
 * worker, Update on the gfx thread). The worker only requests it and waits; all numbers are stored in d_* and logged by the worker
 * (no logging from the render thread). sa2v_trophy_dialog_active: SA2V_TROPHY_DLG_ST_*; the present calls the hook while != 0. */
static volatile int d_init_rc, d_cfg_rc, d_last_rc, d_first_err, d_status = -99, d_res_call, d_res_dialog, d_abort_rc, d_rep5, d_gaveup;
static volatile unsigned d_updates, d_errs, d_elapsed_ms;
static uint64_t d_t0;
static int d_abort_sent, d_ri;

static void dlg_finish(void) {
    sa2v_np_setup_result res; memset(&res, 0, sizeof res);
    d_res_call = sceNpTrophySetupDialogGetResult(&res); d_res_dialog = res.result;
    sceNpTrophySetupDialogTerm();
    if (d_ri >= 0) sceAppUtilShutdown();
    sa2v_trophy_dialog_active = SA2V_TROPHY_DLG_ST_DONE;
}

static void dlg_begin(void) {                      /* render thread */
    SceAppUtilInitParam ip; SceAppUtilBootParam bp;
    memset(&ip, 0, sizeof ip); memset(&bp, 0, sizeof bp);
    d_ri = sceAppUtilInit(&ip, &bp);
    int lang = SCE_SYSTEM_PARAM_LANG_ENGLISH_US, enter = SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS;
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &enter);
    SceCommonDialogConfigParam cp;
    sceCommonDialogConfigParamInit(&cp);
    cp.language = (SceSystemParamLang)lang; cp.enterButtonAssign = (SceSystemParamEnterButtonAssign)enter;
    d_cfg_rc = sceCommonDialogSetConfigParam(&cp);
    sa2v_np_setup_param sp;
    memset(&sp, 0, sizeof sp);
    _sceCommonDialogSetMagicNumber(&sp.commonParam);
    sp.sdkVersion = PSP2_SDK_VERSION; sp.context = s_ctx;
    d_init_rc = sceNpTrophySetupDialogInit(&sp);
    d_t0 = sceKernelGetProcessTimeWide();
    if (d_init_rc < 0) { d_status = -1; if (d_ri >= 0) sceAppUtilShutdown(); sa2v_trophy_dialog_active = SA2V_TROPHY_DLG_ST_DONE; return; }
    sa2v_trophy_dialog_active = SA2V_TROPHY_DLG_ST_RUN;
}

static void setup_dialog(void) {                   /* worker thread: request, wait, report */
    d_updates = d_errs = 0; d_rep5 = 0; d_gaveup = 0; d_abort_sent = 0; d_first_err = 0;
    sa2v_trophy_dialog_active = SA2V_TROPHY_DLG_ST_BEGIN;
    unsigned waited = 0, rep = 0;
    while (sa2v_trophy_dialog_active != SA2V_TROPHY_DLG_ST_DONE) {
        sleep_ms(16);
        if (!rep && d_rep5) {
            rep = 1;
            char l[200]; snprintf(l, sizeof l, "TROPHY dialog after 5 s: %u updates (%u errors, first error 0x%08X, last rc 0x%08X), status %d", d_updates, d_errs, (unsigned)d_first_err, (unsigned)d_last_rc, d_status);
            tl(l);
        }
        if (++waited > 110u * 60u) { tl("TROPHY setup dialog: the render thread never finished it (110 s): giving up"); break; }
    }
    sa2v_trophy_dialog_active = SA2V_TROPHY_DLG_ST_IDLE;
    logf1("TROPHY common dialog config 0x%08X", (unsigned)d_cfg_rc);
    logf1("TROPHY setup dialog init 0x%08X", (unsigned)d_init_rc);
    if (d_abort_sent) logf1("TROPHY setup dialog still running after 30 s (an error popup waits for OK): abort returned 0x%08X", (unsigned)d_abort_rc);
    if (d_gaveup) tl("TROPHY setup dialog did not end after the abort: gave up");
    char l[220]; snprintf(l, sizeof l, "TROPHY setup dialog done: status %d result call 0x%08X dialog result 0x%08X, %u updates (%u errors, first error 0x%08X, last rc 0x%08X), %u ms",
        d_status, (unsigned)d_res_call, (unsigned)d_res_dialog, d_updates, d_errs, (unsigned)d_first_err, (unsigned)d_last_rc, d_elapsed_ms);
    tl(l);
}

static int worker(SceSize args, void *argp) {
    (void)args; (void)argp;
    /* Wave 37: start as soon as GXM is up (~10 frames on boot/title) and NEVER run preflight or setup_dialog during stage load/play. */
    while ((sa2v_trophy_frames_seen < 10u || s_in_gameplay) && sa2v_trophies) sleep_ms(250);
    if (!sa2v_trophies) { st = SA2V_TROPHY_ST_OFF; return 0; }
    SceIoStat stt;
    /* 2026-11-13: the system setup dialog shows "An error has occurred (C0-11133-9)" over the game with this pack (playtest).
     * Until that is solved the pack is only tried when ux0:data/sa2v/trophy_try exists (test runs). */
    /* comm id = the app's own title id (see sa2v_trophy_id.h): param 12 of the running app's param.sfo is TITLE_ID */
    {
        char tid[32]; memset(tid, 0, sizeof tid);
        const int rt = sceAppMgrAppParamGetString(0, 12, tid, sizeof tid);
        const int ok = rt >= 0 && sa2v_trophy_id_valid(tid);
        snprintf(s_base, sizeof s_base, "%s", ok ? tid : SA2V_TROPHY_COMM_BASE);
        snprintf(s_commid, sizeof s_commid, "%.9s_%02d", s_base, SA2V_TROPHY_COMM_SET % 100);
        snprintf(s_pack, sizeof s_pack, "app0:sce_sys/trophy/%s/TROPHY.TRP", s_commid);
        char l[220];
        snprintf(l, sizeof l, "TROPHY ids: app title id '%.12s' (rc 0x%08X), comm id %s%s", tid, (unsigned)rt, s_commid,
                 ok ? (strcmp(tid, SA2V_TROPHY_COMM_BASE) ? " (differs from the build default " SA2V_TROPHY_COMM_BASE ")" : "") : " (title id unusable: build default)");
        tl(l);
    }
    if (!sa2v_trophy_try && sceIoGetstat("ux0:data/sa2v/trophy_try", &stt) < 0) { st = SA2V_TROPHY_ST_NOPACK; tl("TROPHY off: pack not tried (until the comm id fix is proven on the Vita: run.cfg trophy_try=1 to test)"); return 0; }
    if (sceIoGetstat(s_pack, &stt) < 0) {
        st = SA2V_TROPHY_ST_NOPACK;
        char l[220]; snprintf(l, sizeof l, "TROPHY off: no pack at %s (trophies are optional; see docs/features/TROPHIES.md)", s_pack); tl(l);
        if (sceIoGetstat(OLD_PACK_PATH, &stt) >= 0) tl("TROPHY hint: only the old SA2V00001_00 pack is installed; the system rejects a comm id that is not the title id (C0-11133-9): install the pack built by make_trp.py");
        return 0;
    }
    while (s_in_gameplay && sa2v_trophies) sleep_ms(250);
    if (!sa2v_trophies) { st = SA2V_TROPHY_ST_OFF; return 0; }
    if (pack_preflight()) { st = SA2V_TROPHY_ST_FAILED; return 0; }
    st = SA2V_TROPHY_ST_SETUP;
    int r = sceSysmoduleLoadModule(SCE_SYSMODULE_NP_TROPHY);
    if (r < 0) { st = SA2V_TROPHY_ST_FAILED; logf1("TROPHY off: sceSysmoduleLoadModule(NP_TROPHY) 0x%08X", (unsigned)r); return 0; }
    r = sceNpTrophyInit(NULL);
    if (r < 0 && (unsigned)r != 0x80551602u) { st = SA2V_TROPHY_ST_FAILED; logf1("TROPHY off: sceNpTrophyInit 0x%08X", (unsigned)r); return 0; }
    unsigned char comm[12] = { 0 }, sign[160] = { 0xb9, 0xdd, 0xe1, 0x3b, 0x01, 0x00 };   /* communication id record + the signature stub NoTrpDrm accepts */
    memcpy(comm, s_base, 9); comm[10] = (unsigned char)SA2V_TROPHY_COMM_SET;   /* {"BASE9CHAR", 0, set, 0} as Golden Balloon / yoyoloader */
    r = sceNpTrophyCreateContext(&s_ctx, (const char *)comm, (const char *)sign, 0);
    if (r < 0) {
        st = SA2V_TROPHY_ST_FAILED;
        logf1("TROPHY off: sceNpTrophyCreateContext 0x%08X", (unsigned)r);
        if ((unsigned)r == 0x8055160Cu) tl("TROPHY hint: this error means the NoTrpDrm plugin is not loaded (ur0:tai/config.txt *main)");
        return 0;
    }
    while (s_in_gameplay && sa2v_trophies) sleep_ms(250);
    if (!sa2v_trophies) { st = SA2V_TROPHY_ST_OFF; return 0; }
    setup_dialog();
    {
        int h = -1; sa2v_np_flags fl; uint32_t cnt = 0; memset(&fl, 0, sizeof fl);
        r = sceNpTrophyCreateHandle(&h);
        if (r >= 0) { r = sceNpTrophyGetTrophyUnlockState(s_ctx, h, &fl, &cnt); sceNpTrophyDestroyHandle(h); }
        if (r < 0) { st = SA2V_TROPHY_ST_FAILED; logf1("TROPHY off: sceNpTrophyGetTrophyUnlockState 0x%08X (set not registered?)", (unsigned)r); return 0; }
        uint32_t known = 0;
        for (int i = 0; i < SA2V_TROPHY_COUNT; i++) { const int sid = i + sa2v_trophy_id_base; if (fl.bits[sid >> 5] & (1u << (sid & 31))) known |= 1u << i; }
        sa2v_trophy_mark_unlocked(known);
        char l[120]; snprintf(l, sizeof l, "TROPHY ready: system already holds mask 0x%04X (count %u)", (unsigned)known, (unsigned)cnt); tl(l);
    }
    st = SA2V_TROPHY_ST_READY;
    for (;;) {
        const int pend = sa2v_trophy_pending();
        if (pend) { const int ok = sa2v_trophy_pump(real_unlock); sleep_ms(ok == pend ? 250 : 3000); }
        else sleep_ms(500);
    }
    return 0;
}

void sa2v_trophies_init(void (*log)(const char *)) {
    tlog = log;
    if (!sa2v_trophies) { if (log) log("TROPHY off (option trophies=0)"); return; }
    st = SA2V_TROPHY_ST_WAIT;
    const SceUID t = sceKernelCreateThread("sa2v_trophy", worker, 0x10000100, 0x10000, 0, 0x60000, NULL);   /* cores 1-2 (core-0 audit Q1) */
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) { st = SA2V_TROPHY_ST_FAILED; logf1("TROPHY off: worker thread 0x%08X", (unsigned)t); return; }
    if (log) log("TROPHY init: worker started (waits for the game loop, then looks for the pack)");
}

/* Called by the GXM present (render thread) only while sa2v_trophy_dialog_active != 0. */
void sa2v_trophy_dialog_update(void *color, void *depth, void *sync, unsigned w, unsigned h, unsigned stride) {
    int st = sa2v_trophy_dialog_active;
    if (st == SA2V_TROPHY_DLG_ST_BEGIN) {
        if (__atomic_load_n(&s_in_gameplay, __ATOMIC_RELAXED)) return;
        dlg_begin(); st = sa2v_trophy_dialog_active;
    }
    if (st != SA2V_TROPHY_DLG_ST_RUN) return;
    SceCommonDialogUpdateParam p;
    memset(&p, 0, sizeof p);
    p.renderTarget.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
    p.renderTarget.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
    p.renderTarget.width = w; p.renderTarget.height = h; p.renderTarget.strideInPixels = stride;
    p.renderTarget.colorSurfaceData = color; p.renderTarget.depthSurfaceData = depth;
    p.displaySyncObject = (SceGxmSyncObject *)sync;
    const int rc = sceCommonDialogUpdate(&p);
    d_updates++; d_last_rc = rc;
    if (rc != 0) { if (!d_errs) d_first_err = rc; d_errs++; }
    const int status = sceNpTrophySetupDialogGetStatus();
    d_status = status;
    const unsigned ms = (unsigned)((sceKernelGetProcessTimeWide() - d_t0) / 1000u);
    d_elapsed_ms = ms;
    if (sa2v_trophy_dlg_report_due(ms, d_rep5)) d_rep5 = 1;
    switch (sa2v_trophy_dlg_decide(status, ms, d_abort_sent)) {
        case SA2V_TROPHY_DLG_FINISH: dlg_finish(); break;
        case SA2V_TROPHY_DLG_ABORT: d_abort_rc = sceNpTrophySetupDialogAbort(); d_abort_sent = 1; break;
        case SA2V_TROPHY_DLG_GIVEUP: d_gaveup = 1; dlg_finish(); break;
        default: break;
    }
}
#else
void sa2v_trophies_init(void (*log)(const char *)) { tlog = log; if (log) log(sa2v_trophies ? "TROPHY host build: backend not compiled (queue and triggers only)" : "TROPHY off (option trophies=0)"); }
void sa2v_trophy_dialog_update(void *color, void *depth, void *sync, unsigned w, unsigned h, unsigned stride) { (void)color; (void)depth; (void)sync; (void)w; (void)h; (void)stride; }
#endif
