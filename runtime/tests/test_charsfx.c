/* test_charsfx.c: native/sa2v_charsfx.c on a fake guest image and register file (stubbed translated functions and skins module).
 * Optional argv[1] = the unpacked Steam exe: re-checks the instruction bytes the rules depend on. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_charsfx.h"

sa2v_options_t sa2v_opt;
static unsigned checks, failed;
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

#define MEMSZ 0x02000000u
static uint8_t *G; static uint8_t ST[4096];
static int real_sound, real_voice;
static int snd_res[4], snd_res_n, snd_prio[8], snd_ent[8];   /* scripted EAX results of the real PlaySoundProbably; the priority (arg 2) it saw */
static uint32_t ent_addr;                                      /* id table entry of the sound under test (its priority byte +2 seen by the call) */
void *__real_sub_437260(void *s, uint32_t pc, void *m) {
    (void)pc;
    if (real_sound < 8) { snd_prio[real_sound] = (int)gc_rd32((uint8_t *)m + gc_rd32((uint8_t *)s + GC_ESP) + 8u);
                          snd_ent[real_sound] = ent_addr ? (int)(int8_t)((uint8_t *)m)[ent_addr + 2u] : -1; }
    if (real_sound < snd_res_n) gc_wr32((uint8_t *)s + GC_EAX, (uint32_t)snd_res[real_sound]);
    gc_wr32((uint8_t *)s + GC_ESI, 0xDEADu); gc_wr32((uint8_t *)s + GC_EDI, 0xDEADu);   /* the real function clobbers registers */
    real_sound++; return m;
}
/* 0x4374D0 stub: priority (arg 2) recorded; scripted result, else the game's find (key, id) / take the first free slot */
#define SLOTB 0x01100000u
static int real_loop; static int loop_prio[8];
void *__real_sub_4374d0(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = gc_rd32((uint8_t *)s + GC_ESP), key = gc_rd32(g + esp + 4u), id = gc_rd32((uint8_t *)s + GC_EDI);
    if (real_loop < 8) loop_prio[real_loop] = (int)gc_rd32(g + esp + 8u);
    int r = -1;
    if (real_loop < snd_res_n) r = snd_res[real_loop];
    else {
        for (int i = 0; i < 43 && r < 0; i++) { const uint32_t a = SLOTB + 0x10u + 0x30u * (uint32_t)i; if (gc_rd32(g + a + 0x10u) == key && gc_rd32(g + a + 0x14u) == id) r = i; }
        for (int i = 0; i < 43 && r < 0; i++) { const uint32_t a = SLOTB + 0x10u + 0x30u * (uint32_t)i;
            if ((int32_t)gc_rd32(g + a + 0x14u) < 0) { gc_wr32(g + a + 0x10u, key); gc_wr32(g + a + 0x14u, id); g[a + 2u] = 1; r = i; } }
    }
    gc_wr32((uint8_t *)s + GC_EAX, (uint32_t)r);
    real_loop++; return m;
}
void *__wrap_sub_4374d0(void *, uint32_t, void *);
/* 0x437360 stub, the game's logic: a slot holding (key, id) gets flags 0 / timer 0xFFFF; else the first free slot, flags 1 (start) */
static int real_held;
void *__real_sub_437360(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = gc_rd32((uint8_t *)s + GC_ESP), key = gc_rd32(g + esp + 4u), id = gc_rd32((uint8_t *)s + GC_EDI);
    int r = -1; uint16_t fl = 0;
    for (int i = 0; i < 43 && r < 0; i++) { const uint32_t a = SLOTB + 0x10u + 0x30u * (uint32_t)i; if (gc_rd32(g + a + 0x10u) == key && gc_rd32(g + a + 0x14u) == id) r = i; }
    if (r < 0) { fl = 1; for (int i = 0; i < 43 && r < 0; i++) { const uint32_t a = SLOTB + 0x10u + 0x30u * (uint32_t)i;
        if ((int32_t)gc_rd32(g + a + 0x14u) < 0) { gc_wr32(g + a + 0x10u, key); gc_wr32(g + a + 0x14u, id); g[a + 2u] = 1; r = i; } } }
    if (r >= 0) { const uint32_t a = SLOTB + 0x10u + 0x30u * (uint32_t)r; gc_wr16(g + a + 8u, fl); gc_wr16(g + a + 0xCu, 0xFFFFu); }
    gc_wr32((uint8_t *)s + GC_ESI, 0xDEADu);
    gc_wr32((uint8_t *)s + GC_EAX, (uint32_t)r); gc_wr32((uint8_t *)s + GC_ESP, esp + 4u);   /* ret */
    real_held++; return m;
}
void *__wrap_sub_437360(void *, uint32_t, void *);
void *__real_sub_443130(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_voice++; return m; }
static int real_check, real_anim;
void *__real_sub_436210(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_check++; return m; }
void *__real_sub_4692a0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_anim++; return m; }
void *__wrap_sub_4692a0(void *, uint32_t, void *);
void *__wrap_sub_437260(void *, uint32_t, void *); void *__wrap_sub_443130(void *, uint32_t, void *); void *__wrap_sub_436210(void *, uint32_t, void *);

/* skins module stubs */
static char active[SA2V_CH_COUNT][64]; static int ships_voice, redirects_off, served = -1; static unsigned notes; static char last_note[300];
static int voice_ch[SA2V_CH_COUNT];     /* costume with its own voice, per character (Mech Eggman: ships_voice) */
const char *sa2v_skins_active_name(int ch) { return active[ch]; }
int sa2v_skins_voice_selected(int ch) { return (ch == SA2V_CH_MECHEGGMAN && ships_voice) || (ch >= 0 && ch < SA2V_CH_COUNT && voice_ch[ch]); }
int sa2v_skins_redirects_off(void) { return redirects_off; }
static char ring[6][300]; static unsigned ring_n;
void sa2v_skins_voice_note(const char *m) { notes++; snprintf(last_note, sizeof last_note, "%s", m); snprintf(ring[ring_n++ % 6], sizeof ring[0], "%s", m); if (notes < 4) printf("  note: %s\n", m); }
static int has_note(const char *sub) { for (unsigned i = 0; i < 6; i++) if (strstr(ring[i], sub)) return 1; return 0; }   /* one of the last 6 notes */
static void clear_notes(void) { memset(ring, 0, sizeof ring); ring_n = 0; notes = 0; sa2v_charsfx_log_reset(); }
int sa2v_voiceover_serves(uint32_t e) { return served >= 0 && (uint32_t)served == e; }
static int native_served = -1;                      /* Character Sound Expansion stub: the carrier entry the mod's window delivers now (-1 none) */
int sa2v_voiceover_native_serves(int jp, uint32_t e) { (void)jp; return native_served >= 0 && (uint32_t)native_served == e; }
static char diag_text[200];                         /* the delivery counters line the voiceover module would report (empty = none) */
void sa2v_voiceover_diag(char *o, size_t n) { snprintf(o, n, "%s", diag_text); }

#define CO2 0x01000000u
#define CO1 0x01002000u
static void reset(void) {
    memset(G, 0, MEMSZ); memset(ST, 0, sizeof ST); real_sound = real_voice = real_check = 0; snd_res_n = 0; memset(voice_ch, 0, sizeof voice_ch);
    gc_wr32(ST + GC_ESP, 0x00100000u);
    gc_wr32(G + 0x01DE9600u, CO2); G[CO2 + 3] = 7;          /* player 0 = Mech Eggman */
    gc_wr32(G + 0x01DEA6C0u, CO1);
    sa2v_opt.skins = 1; sa2v_charsfx = 1; ships_voice = 0; redirects_off = 0; served = -1;
    memset(active, 0, sizeof active);
}
static void *sound3(uint32_t ret, uint32_t id, uint32_t edi, uint32_t ebp, uint32_t ebx) {
    gc_wr32(G + 0x00100000u, ret); gc_wr32(ST + GC_ESI, id); gc_wr32(ST + GC_EDI, edi); gc_wr32(ST + GC_EBP, ebp); gc_wr32(ST + GC_EBX, ebx);
    gc_wr32(ST + GC_EAX, 0x1234u);
    gc_wr32(ST + GC_ESP, 0x00100000u);
    return __wrap_sub_437260(ST, 0, G);
}
static void *sound(uint32_t ret, uint32_t id, uint32_t edi) {
    gc_wr32(G + 0x00100000u, ret); gc_wr32(ST + GC_ESI, id); gc_wr32(ST + GC_EDI, edi); gc_wr32(ST + GC_EBP, 0); gc_wr32(ST + GC_EBX, 0);
    gc_wr32(ST + GC_EAX, 0x1234u);
    gc_wr32(ST + GC_ESP, 0x00100000u);
    return __wrap_sub_437260(ST, 0, G);
}
static void *voice(uint32_t entry) {
    gc_wr32(ST + GC_ESP, 0x00100000u); gc_wr32(G + 0x00100000u, 0x0074026Du + 5u); gc_wr32(G + 0x00100004u, entry);
    gc_wr32(ST + GC_EAX, 0x1234u);
    return __wrap_sub_443130(ST, 0, G);
}
static uint32_t esp(void) { return gc_rd32(ST + GC_ESP); }

static void exe_checks(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { printf("  (no exe: byte checks skipped)\n"); return; }
    static uint8_t b[0x600000]; const size_t n = fread(b, 1, sizeof b, f); fclose(f);
    if (n < 0x400000) { printf("  (short exe: byte checks skipped)\n"); return; }
    /* .textd: VA 0x401000 at file 0x400 (the Steam unpacked exe) */
#define AT(va) (b + ((va) - 0x401000u + 0x400u))
    static const uint8_t step[] = { 0xBE, 0x07, 0x20, 0x00, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0xE8 };   /* 742477 mov esi,0x2007 / 74247c push 0 x3 / 742482 call */
    CHECK(!memcmp(AT(0x742477u), step, sizeof step));
    const int32_t rel = (int32_t)(AT(0x742483u)[0] | AT(0x742483u)[1] << 8 | AT(0x742483u)[2] << 16 | (uint32_t)AT(0x742483u)[3] << 24);
    CHECK(0x742487u + (uint32_t)rel == 0x437260u);                                                   /* the call is PlaySoundProbably, returns to 742487 */
    CHECK(AT(0x742432u)[0] == 0x8A && AT(0x742432u)[1] == 0x47 && AT(0x742432u)[2] == 0x03);       /* mov al, [edi+3]: EDI = CharObj2, CharID2 at +3 */
    static const uint8_t pv[] = { 0x68, 0xB6, 0x06, 0x00, 0x00, 0xBA, 0x02, 0x00, 0x00, 0x00, 0xE8 }; /* 740263 push 0x6b6 / mov edx,2 / call */
    CHECK(!memcmp(AT(0x740263u), pv, sizeof pv));
    const int32_t rel2 = (int32_t)(AT(0x74026Eu)[0] | AT(0x74026Eu)[1] << 8 | AT(0x74026Eu)[2] << 16 | (uint32_t)AT(0x74026Eu)[3] << 24);
    CHECK(0x740272u + (uint32_t)rel2 == 0x443130u);                                                  /* PlayVoice */
    CHECK(AT(0x443130u)[0] == 0x80 && AT(0x443130u)[1] == 0x3D);                                     /* cmp byte [0x174AFE5], 0 (voice on) */
    /* every foot site: a call of PlaySoundProbably returning there, with "mov esi, <id>" in the 16 bytes before it */
    unsigned sites = 0;
    for (unsigned i = 0; sa2v_charsfx_foot_ret(i); i++) {
        const uint32_t v = sa2v_charsfx_foot_ret(i), ret = v & 0x00FFFFFFu, id = 0x2000u | (v >> 24);
        const uint8_t *c = AT(ret - 5u);
        const int32_t r = (int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24);
        int mov = 0;
        for (unsigned k = 6; k <= 21; k++) { const uint8_t *q = AT(ret - k); if (q[0] == 0xBE && q[1] == (id & 0xFF) && q[2] == (id >> 8) && q[3] == 0 && q[4] == 0) mov = 1; }
        CHECK(c[0] == 0xE8 && ret + (uint32_t)r == 0x437260u && mov);
        CHECK(sa2v_charsfx_foot_site(ret, id) && !sa2v_charsfx_foot_site(ret, id ^ 4u));
        sites++;
    }
    CHECK(sites == 11);
    /* the walker sets action 12 / 27 just before the two push-offs (mov byte [edi], 0xc / 0x1b), and tests status & 3 before the landings */
    CHECK(AT(0x73CE15u)[0] == 0xC6 && AT(0x73CE15u)[1] == 0x07 && AT(0x73CE15u)[2] == 0x0C);
    CHECK(AT(0x73DBE7u)[0] == 0xC6 && AT(0x73DBE7u)[1] == 0x07 && AT(0x73DBE7u)[2] == 0x1B);
    /* rel66: the hover-start jets (0x73F7D3 mov esi,0x2001 / 3 pushes of 0 / 0x73F7D8 call 0x437260; 0x73F869 / 0x73F86E) and the speakers' pushes */
    static const uint8_t hov[] = { 0xBE, 0x01, 0x20, 0x00, 0x00, 0xE8 };
    CHECK(!memcmp(AT(0x73F7D3u), hov, sizeof hov) && !memcmp(AT(0x73F869u), hov, sizeof hov));
    { const uint32_t va[2] = { 0x73F7D8u, 0x73F86Eu };
      for (int i = 0; i < 2; i++) { const uint8_t *c = AT(va[i]); const int32_t r = (int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24);
          CHECK(c[0] == 0xE8 && va[i] + 5u + (uint32_t)r == 0x437260u && sa2v_charsfx_hover_site(va[i] + 5u, 0x2001u)); } }
    /* rel68: the Mech Eggman ground-jump jets (0x7492BF / 0x7493D3 mov esi,0x2001 / call 0x437260, after cmp al, 7) and the sustained hover jets
     * (0x741970 mov edi,0x200e / 0x741975 call 0x4374D0, EBP frame: [ebp+8] = task, task +0x40 = CharObj2) */
    CHECK(!memcmp(AT(0x7492BFu), hov, sizeof hov) && !memcmp(AT(0x7493D3u), hov, sizeof hov));
    CHECK(AT(0x7492B5u)[0] == 0x3C && AT(0x7492B5u)[1] == 0x07 && AT(0x7493C9u)[0] == 0x3C && AT(0x7493C9u)[1] == 0x07);
    { const uint32_t va[2] = { 0x7492C4u, 0x7493D8u };
      for (int i = 0; i < 2; i++) { const uint8_t *c = AT(va[i]); const int32_t r = (int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24);
          CHECK(c[0] == 0xE8 && va[i] + 5u + (uint32_t)r == 0x437260u && sa2v_charsfx_hover_site(va[i] + 5u, 0x2001u) == 2); } }
    { static const uint8_t lp[] = { 0xBF, 0x0E, 0x20, 0x00, 0x00, 0xE8 }; CHECK(!memcmp(AT(0x741970u), lp, sizeof lp));
      const uint8_t *c = AT(0x741975u); const int32_t r = (int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24);
      CHECK(0x74197Au + (uint32_t)r == 0x4374D0u && sa2v_charsfx_hover_loop_site(0x74197Au, 0x200Eu));
      CHECK(AT(0x741530u)[0] == 0x55 && AT(0x741531u)[0] == 0x8B && AT(0x741531u)[1] == 0xEC);                 /* push ebp / mov ebp, esp */
      CHECK(!memcmp(AT(0x74153Au), "\x8B\x5D\x08", 3) && !memcmp(AT(0x741545u), "\x8B\x7B\x40", 3));       /* ebx = [ebp+8]; edi = [ebx+0x40] */
      CHECK(!memcmp(AT(0x741953u), "\x8B\x45\x08", 3)); }                                                      /* EBP still the frame at the call */
    /* priority = arg 2: 0x437260 passes [esp+0x10] (after 2 pushes) to the allocator; arg 3 ([esp+0x14]) is the byte for slot +5/+6;
     * 0x4374D0 passes [esp+0x14] (after 3 pushes); the allocator 0x4370D0 takes BL = its arg 2 unless the entry's byte +2 is > 0 */
    CHECK(!memcmp(AT(0x437262u), "\x8A\x5C\x24\x14", 4) && !memcmp(AT(0x437276u), "\x8B\x44\x24\x10\x50", 5));
    CHECK(!memcmp(AT(0x43752Eu), "\x8B\x54\x24\x14\x52", 5));
    CHECK(!memcmp(AT(0x437168u), "\x8A\x45\x02\x8A\x5C\x24\x24", 7));
    { static const struct { uint32_t at, entry; } sp[] = {            /* push imm32 at a site, and a PlayVoice call within 16 bytes */
          { 0x71D66Au, 1545 }, { 0x71D698u, 1544 }, { 0x71D6BFu, 2674 }, { 0x724406u, 1521 }, { 0x72441Cu, 1520 }, { 0x724B6Bu, 1524 }, { 0x724B98u, 1525 },
          { 0x7223DEu, 1563 }, { 0x722A36u, 1567 }, { 0x737209u, 1270 }, { 0x737220u, 1271 }, { 0x739B28u, 1287 }, { 0x739B2Fu, 1286 },
          { 0x7331E0u, 1296 }, { 0x733202u, 1297 }, { 0x7330D1u, 2203 }, { 0x7330E3u, 2116 } };
      for (unsigned i = 0; i < sizeof sp / sizeof sp[0]; i++) {
          const uint8_t *p = AT(sp[i].at); int call = 0;
          for (unsigned k = 5; k < 24 && !call; k++) { const uint8_t *c = AT(sp[i].at + k);
              const uint32_t tgt = sp[i].at + k + 5u + (uint32_t)(int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24);
              if (c[0] == 0xE8 && tgt == 0x443130u) call = 1;
              if (c[0] == 0xE9) for (unsigned j = 0; j < 12 && !call; j++) { const uint8_t *d = AT(tgt + j);   /* jmp to the shared "mov edx,2 / call PlayVoice" */
                  if (d[0] == 0xE8 && tgt + j + 5u + (uint32_t)(int32_t)(d[1] | d[2] << 8 | d[3] << 16 | (uint32_t)d[4] << 24) == 0x443130u) call = 1; }
              if (c[0] == 0xEB) for (unsigned j = 0; j < 12 && !call; j++) { const uint8_t *d = AT(sp[i].at + k + 2u + (uint32_t)(int32_t)(int8_t)c[1] + j);   /* short jmp, same */
                  if (d[0] == 0xE8) { const uint32_t t2 = sp[i].at + k + 2u + (uint32_t)(int32_t)(int8_t)c[1] + j + 5u + (uint32_t)(int32_t)(d[1] | d[2] << 8 | d[3] << 16 | (uint32_t)d[4] << 24);
                      if (t2 == 0x443130u) call = 1; } }
              if (c[0] == 0xE9 || c[0] == 0xEB) break; }
          CHECK(p[0] == 0x68 && (uint32_t)(p[1] | p[2] << 8) == sp[i].entry && call);   /* entry = the pushed immediate */
          CHECK(sa2v_charsfx_line_speaker(sp[i].entry) >= 0); } }
    /* rel72 census: the immediate of every per-character PlayVoice entry added to the table (mov eax / mov ebx / mov [esp+0x14] / push) and the speaker it names */
    { static const struct { uint32_t at; uint8_t op; uint16_t entry; uint8_t ch; } nc[] = {
          { 0x47704Cu, 0xB8, 1517, 0 }, { 0x477062u, 0xB8, 1516, 1 }, { 0x477078u, 0xB8, 1729, 2 }, { 0x47708Eu, 0xB8, 1726, 3 }, { 0x4770A4u, 0xB8, 1242, 4 }, { 0x4770BAu, 0xB8, 1243, 5 },
          { 0x46BCFAu, 0xB8, 1569, 0 }, { 0x46BD01u, 0xB8, 1566, 1 }, { 0x46BD08u, 0xB8, 1302, 4 }, { 0x46BD0Fu, 0xB8, 1303, 5 },
          { 0x46E1E5u, 0xB8, 1553, 0 }, { 0x46E1FAu, 0xB8, 1550, 1 }, { 0x46E20Fu, 0xB8, 1278, 4 }, { 0x46E224u, 0xB8, 1279, 5 }, { 0x46E239u, 0xB8, 1665, 6 }, { 0x46E24Eu, 0xB8, 1664, 7 },
          { 0x46E263u, 0xB8, 2677, 8 }, { 0x46E278u, 0xB8, 2693, 13 }, { 0x46E28Du, 0xB8, 2704, 14 },
          { 0x46E4AFu, 0xB8, 1555, 0 }, { 0x46E4C4u, 0xB8, 1552, 1 }, { 0x46E4D9u, 0xB8, 1288, 4 }, { 0x46E4EEu, 0xB8, 1289, 5 }, { 0x46E503u, 0xB8, 1667, 6 }, { 0x46E518u, 0xB8, 1666, 7 },
          { 0x473FE6u, 0xB8, 1567, 0 }, { 0x473FFBu, 0xB8, 1564, 1 }, { 0x474010u, 0xB8, 1300, 4 }, { 0x474025u, 0xB8, 1301, 5 }, { 0x47403Au, 0xB8, 1676, 7 }, { 0x47404Fu, 0xB8, 1677, 6 },
          { 0x474064u, 0xB8, 2667, 8 },
          { 0x4740AEu, 0xBB, 2242, 0 }, { 0x4740BEu, 0xBB, 2252, 0 }, { 0x4740CAu, 0xBB, 2218, 1 }, { 0x4740DAu, 0xBB, 2227, 1 }, { 0x4740E1u, 0xBB, 2111, 4 }, { 0x4740E8u, 0xBB, 2198, 5 },
          { 0x4740F4u, 0xBB, 2073, 7 }, { 0x474100u, 0xBB, 2082, 7 }, { 0x47410Cu, 0xBB, 2265, 6 }, { 0x474118u, 0xBB, 2273, 6 },
          { 0x473C8Cu, 0xC7, 2249, 0 }, { 0x473C9Eu, 0xC7, 2226, 1 }, { 0x473CAFu, 0xC7, 2110, 4 }, { 0x473CC1u, 0xC7, 2197, 5 }, { 0x473CD2u, 0xC7, 2239, 0 }, { 0x473CE4u, 0xC7, 2215, 1 },
          { 0x473DA5u, 0xC7, 2691, 13 }, { 0x473DB6u, 0xC7, 2702, 14 }, { 0x473DC7u, 0xC7, 1663, 6 }, { 0x473DD9u, 0xC7, 1662, 7 },
          { 0x473E0Fu, 0xC7, 2690, 13 }, { 0x473E1Du, 0xC7, 2701, 14 }, { 0x473E2Bu, 0xC7, 1661, 6 }, { 0x473E3Du, 0xC7, 1660, 7 },
          { 0x473E9Bu, 0xC7, 2272, 6 }, { 0x473EADu, 0xC7, 2081, 7 }, { 0x473EE1u, 0xC7, 2264, 6 }, { 0x473EEFu, 0xC7, 2072, 7 },
          { 0x73B571u, 0xB8, 1262, 4 }, { 0x73B57Du, 0xB8, 1263, 5 }, { 0x73B58Eu, 0xB8, 1264, 4 }, { 0x73B59Au, 0xB8, 1265, 5 } };
      for (unsigned i = 0; i < sizeof nc / sizeof nc[0]; i++) {
          const uint8_t *p = AT(nc[i].at); const unsigned o = nc[i].op == 0xC7 ? 4u : 1u;
          CHECK(p[0] == nc[i].op && (nc[i].op != 0xC7 || (p[1] == 0x44 && p[2] == 0x24 && p[3] == 0x14)) &&
                (uint32_t)(p[o] | p[o + 1] << 8) == nc[i].entry && p[o + 2] == 0 && p[o + 3] == 0);
          CHECK((sa2v_charsfx_line_chars(nc[i].entry) >> nc[i].ch) & 1u); }
      /* every one of those entries reaches PlayVoice: the "push eax / mov edx, 2 / call 0x443130" (or its jmp form) follows within 40 bytes */
      static const uint32_t pv2[] = { 0x477056u, 0x46BD14u, 0x46E1EAu, 0x473FEBu, 0x473E49u };
      for (unsigned i = 0; i < sizeof pv2 / sizeof pv2[0]; i++) {
          int found = 0;
          for (unsigned k = 0; k < 40 && !found; k++) { const uint8_t *c = AT(pv2[i] + k);
              if ((c[0] == 0xE8 || c[0] == 0xE9) && pv2[i] + k + 5u + (uint32_t)(int32_t)(c[1] | c[2] << 8 | c[3] << 16 | (uint32_t)c[4] << 24) == 0x443130u) found = 1; }
          CHECK(found); } }
    /* 0x436210 starts "cmp byte [0x174AFD9], 1" and its id is ECX (cmp ecx, 0x8000) */
    /* rel69: 0x437360 found path writes flags 0 (xor edx, edx ... mov [ecx+8], dx), new slot flags 1; the walker hover calls it with 0x2009
     * every tick; the hover is action 60 with Jet Engine 0x100000; the sound update 0x438750 runs once per presented frame (0x433F27 / 0x401E6B)
     * and starts a clip on bit 1 (test bl, 1) */
    CHECK(!memcmp(AT(0x4373B9u), "\x33\xD2", 2) && !memcmp(AT(0x4373DBu), "\xBA\x01\x00\x00\x00", 5) && !memcmp(AT(0x4373F0u), "\x66\x89\x51\x08", 4));
    CHECK(!memcmp(AT(0x742846u), "\xBF\x09\x20\x00\x00\xE8", 6));
    { int32_t r; memcpy(&r, AT(0x74284Cu), 4); CHECK(0x742850u + (uint32_t)r == 0x437360u);
      memcpy(&r, AT(0x433F28u), 4); CHECK(0x433F2Cu + (uint32_t)r == 0x438750u);
      memcpy(&r, AT(0x401E6Cu), 4); CHECK(0x401E70u + (uint32_t)r == 0x438750u); }
    CHECK(!memcmp(AT(0x4387BEu), "\xF6\xC3\x01", 3) && !memcmp(AT(0x74347Cu), "\xF7\x45\x24\x00\x00\x10\x00", 7) && !memcmp(AT(0x743485u), "\xB8\x7F\x00\x00\x00\xC6\x07\x3C", 8));
    CHECK(AT(0x436210u)[0] == 0x80 && AT(0x436210u)[1] == 0x3D && AT(0x436219u)[0] == 0x81 && AT(0x436219u)[1] == 0xF9);
#undef AT
}

int cs_t_all(uint32_t e) { (void)e; return 1; }
int cs_t_no53(uint32_t e) { return e != 1653; }
int cs_t_none(uint32_t e) { (void)e; return 0; }
int main(int argc, char **argv) {
    G = calloc(1, MEMSZ);
    /* pure rules */
    /* Chaos (16) / Tikal (15) do not speak Rouge's (bit 5) / Knuckles' (bit 4) lines (Jast 2026-11-17) */
    CHECK(sa2v_charsfx_alt_mute(0x020u, 16, -1) && sa2v_charsfx_alt_mute(0x010u, 15, -1) && sa2v_charsfx_alt_mute(0x020u, -1, 16));
    CHECK(!sa2v_charsfx_alt_mute(0x020u, 16, 5));      /* the real Rouge is player 2: her lines stay */
    CHECK(!sa2v_charsfx_mute_all(1826) && !sa2v_charsfx_mute_all(1825) && !sa2v_charsfx_mute_all(0));   /* PT5: 1826 = Omochao's Dry Lagoon hint, plays again */
    {   /* PT5b item 3: sfx_trace=3 stage-start window (20 s per stage entry) */
        const uint64_t W = SA2V_CHARSFX_TRACE_WINDOW_US;
        sa2v_charsfx_trace_window_reset();
        CHECK(sa2v_charsfx_trace_window(18, 14u, 1000) == 0);                 /* a menu: off */
        CHECK(sa2v_charsfx_trace_window(18, 4u, 2000) == 0);                  /* StartLevel: off */
        CHECK(sa2v_charsfx_trace_window(18, 5u, 3000) == 2);                  /* first stage frame with a sound: the window starts */
        CHECK(sa2v_charsfx_trace_window(18, 5u, 3000 + W - 1) == 1);          /* inside */
        CHECK(sa2v_charsfx_trace_window(18, 5u, 3000 + W) == 0);              /* 20 s later: off */
        CHECK(sa2v_charsfx_trace_window(18, 5u, 3000 + 5 * W) == 0);          /* stays off in the same stage */
        CHECK(sa2v_charsfx_trace_window(18, 16u, 9 * W) == 0);                /* leaves mode 5 (results / menu) */
        CHECK(sa2v_charsfx_trace_window(18, 5u, 10 * W) == 2);                /* the same stage entered again: a new window */
        CHECK(sa2v_charsfx_trace_window(13, 5u, 10 * W + 5) == 2);            /* another level without a mode change: a new window */
        CHECK(sa2v_charsfx_trace_window(13, 5u, 10 * W + 6) == 1);
        sa2v_charsfx_trace_window_reset();
    }
    {   /* PT5c: run.cfg sfx_mute A/B switch */
        CHECK(sa2v_charsfx_mute_parse("gfx=gxm\nseconds=10\n") == 0 && sa2v_charsfx_mute_match(0x0005u, 5, 5) == -1);   /* no key: nothing muted */
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=\n") == 0 && sa2v_charsfx_mute_match(0x0005u, 5, 5) == -1);             /* empty key */
        CHECK(sa2v_charsfx_mute_parse(NULL) == 0);
        CHECK(sa2v_charsfx_mute_parse("a=1\nsfx_mute=5:5\nb=2\n") == 1);
        CHECK(sa2v_charsfx_mute_match(0x0005u, 5, 5) == 0);
        CHECK(sa2v_charsfx_mute_match(0x0009u, 6, 0) == -1 && sa2v_charsfx_mute_match(0x0005u, 5, 4) == -1 && sa2v_charsfx_mute_match(0x0005u, 4, 5) == -1);
        CHECK(sa2v_charsfx_mute_match(0x0005u, -1, -1) == -1);                 /* unresolved bank / cue: a bank:cue entry never matches */
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=5:5, 0x6:0x0 ,4:13,id=0x400d,ID:9\r\n") == 5);
        CHECK(sa2v_charsfx_mute_match(0x1234u, 6, 0) == 1 && sa2v_charsfx_mute_match(0x1234u, 4, 13) == 2);
        CHECK(sa2v_charsfx_mute_match(0x400du, -1, -1) == 3 && sa2v_charsfx_mute_match(0x0009u, 0, 0) == 4 && sa2v_charsfx_mute_match(0x400eu, 4, 14) == -1);
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=bad,5:,:3,5:5x,200:1,7:7 # note\n") == 1 && sa2v_charsfx_mute_match(0x0u, 7, 7) == 0);   /* bad entries skipped */
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=1:1,1:2,1:3,1:4,1:5,1:6,1:7,1:8,1:9,1:10,1:11,1:12,1:13,1:14,1:15,1:16,1:17,1:18\n") == SA2V_CHARSFX_MUTE_MAX);
        CHECK(sa2v_charsfx_mute_match(0u, 1, 16) == 15 && sa2v_charsfx_mute_match(0u, 1, 17) == -1);     /* max 16 */
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=5:5\nsfx_mute=4:13\n") == 1 && sa2v_charsfx_mute_match(0u, 5, 5) == -1);   /* last line wins */
        CHECK(sa2v_charsfx_mute_parse("# sfx_mute=5:5\n") == 0);
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=08:09\n") == 1 && sa2v_charsfx_mute_match(0u, 8, 9) == 0);   /* leading zeros are decimal */              /* a commented line is not the key */
        sa2v_charsfx_mute_parse(NULL);
        CHECK(sa2v_charsfx_mute_count() == 0);
    }
    {   /* pt121 item 4: combo rotation only over clips the overlay serves */
        extern int cs_t_all(uint32_t); extern int cs_t_no53(uint32_t); extern int cs_t_none(uint32_t);
        CHECK(sa2v_charsfx_combo_pick(1651, 0, cs_t_all) == 1651 && sa2v_charsfx_combo_pick(1651, 1, cs_t_all) == 1653 && sa2v_charsfx_combo_pick(1651, 2, cs_t_all) == 1655);
        CHECK(sa2v_charsfx_combo_pick(1651, 1, cs_t_no53) == 1655 && sa2v_charsfx_combo_pick(1651, 4, cs_t_none) == 1651);
        CHECK(sa2v_charsfx_combo_pick(1653, 1, cs_t_all) == 1653 && sa2v_charsfx_combo_pick(1651, 1, NULL) == 1651);
    }
    CHECK(!sa2v_charsfx_alt_mute(0x020u, 5, -1) && !sa2v_charsfx_alt_mute(0x001u, 16, -1) && !sa2v_charsfx_alt_mute(0x010u, 16, -1));
    CHECK(sa2v_charsfx_line_chars(1243) & 0x20u);     /* a Rouge line of the table */
    CHECK(sa2v_charsfx_hover_skin("648934-eggmanmech-a-floating-eggmobile"));
    CHECK(!sa2v_charsfx_hover_skin("e-101") && !sa2v_charsfx_hover_skin("") && !sa2v_charsfx_hover_skin(NULL));
    CHECK(sa2v_charsfx_egg_line(1718) && sa2v_charsfx_egg_line(1676) && sa2v_charsfx_egg_line(1626) && sa2v_charsfx_egg_line(2085));
    CHECK(sa2v_charsfx_egg_line(1458) && sa2v_charsfx_egg_line(1730));
    { static const uint16_t idle[] = { 1464, 1458, 1918, 1919, 2045, 2046, 1951, 1952, 2065, 2066, 2062, 2063, 1782, 1787 };   /* idle tables 0x1738C68 / 0x1738D58, char2 7 */
      for (unsigned i = 0; i < sizeof idle / sizeof idle[0]; i++) CHECK(sa2v_charsfx_egg_line(idle[i])); }
    CHECK(!sa2v_charsfx_egg_line(1627) && !sa2v_charsfx_egg_line(1629) && !sa2v_charsfx_egg_line(0) && !sa2v_charsfx_egg_line(1525) && !sa2v_charsfx_egg_line(2086));
    /* rel72: the whole blocks, so an entry no census row names cannot leak: even entries 1626..1736 and 2045..2085 */
    CHECK(sa2v_charsfx_egg_line(1630) && sa2v_charsfx_egg_line(1682) && sa2v_charsfx_egg_line(1690) && sa2v_charsfx_egg_line(1736) && !sa2v_charsfx_egg_line(1738) &&
          !sa2v_charsfx_egg_line(1624) && sa2v_charsfx_egg_line(2045) && sa2v_charsfx_egg_line(2052) && sa2v_charsfx_egg_line(2085) && !sa2v_charsfx_egg_line(2044));

    /* 1. foot sounds of the hover costumes */
    CHECK(sa2v_charsfx_hover_skin("626934-e-101-beta-mk2"));
    CHECK(!sa2v_charsfx_hover_skin("341881-e123-omega"));
    reset(); strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile");
    sound(0x00742487u, 0x2007u, CO2);
    CHECK(real_sound == 0 && esp() == 0x00100004u && gc_rd32(ST + GC_EAX) == 0xFFFFFFFFu);            /* skipped, returned to the caller */
    sound(0x00742487u, 0x2001u, CO2); CHECK(real_sound == 1 && esp() == 0x00100000u);                  /* another id: plays */
    sound3(0x0073CE2Bu, 0x2007u, CO1, CO2, 0); CHECK(real_sound == 1);                                 /* jump push-off: skipped now (rel60) */
    sound3(0x0073DBFDu, 0x2007u, CO1, CO2, 0); CHECK(real_sound == 1);
    sound3(0x0073CF3Cu, 0x2003u, CO1, 0, 0); CHECK(real_sound == 1);                                   /* landing (EDI = CharObj1): skipped */
    sound3(0x00743445u, 0x2003u, 0, CO2, 0); CHECK(real_sound == 1);                                   /* landing routine (EBP = CharObj2) */
    sound3(0x00742FA4u, 0x2002u, CO1, CO2, 0); CHECK(real_sound == 2);                                 /* the jump sound stays */
    sound3(0x0073CF3Cu, 0x2003u, 0x05000000u, 0, 0); CHECK(real_sound == 3);                           /* no player object in the registers: plays */
    G[CO2 + 3] = 6; sound(0x00742487u, 0x2007u, CO2); CHECK(real_sound == 4);                         /* Mech Tails walking: plays */
    sound3(0x0073CF3Cu, 0x2003u, CO1, 0, 0); CHECK(real_sound == 5);
    G[CO2 + 3] = 7;
    sound(0x00742487u, 0x2007u, 0x10u); CHECK(real_sound == 6);                                        /* bad CharObj2 pointer: plays */
    strcpy(active[SA2V_CH_MECHEGGMAN], "341881-e123-omega"); sound(0x00742487u, 0x2007u, CO2); CHECK(real_sound == 7);   /* other skin */
    sound3(0x0073CF3Cu, 0x2003u, CO1, 0, 0); CHECK(real_sound == 8);
    strcpy(active[SA2V_CH_MECHEGGMAN], "626934-e-101-beta-mk2"); sound(0x00742487u, 0x2007u, CO2); CHECK(real_sound == 8);   /* E-101: skipped */
    sound3(0x0074361Du, 0x2003u, CO1, CO2, 0); CHECK(real_sound == 8);
    /* 2P: player 1 = Mech Tails, player 0 = Mech Eggman (hover costume): only Eggman's landing is skipped */
    gc_wr32(G + 0x01DE9604u, CO2 + 0x4000u); G[CO2 + 0x4000u + 3] = 6; gc_wr32(G + 0x01DEA6C4u, CO1 + 0x4000u);
    sound3(0x0073CF3Cu, 0x2003u, CO1 + 0x4000u, CO2 + 0x4000u, 0); CHECK(real_sound == 9);
    sound3(0x0073CF3Cu, 0x2003u, CO1, CO2, 0); CHECK(real_sound == 9);
    gc_wr32(G + 0x01DE9604u, 0); gc_wr32(G + 0x01DEA6C4u, 0);
    strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile");
    sa2v_opt.skins = 0; sound(0x00742487u, 0x2007u, CO2); CHECK(real_sound == 10);                    /* skins off */
    sa2v_opt.skins = 1; sa2v_charsfx = 0; sound(0x00742487u, 0x2007u, CO2); CHECK(real_sound == 11);  /* rule off */

    /* 2. voice lines */
    reset(); ships_voice = 1;
    voice(1718); CHECK(real_voice == 0 && esp() == 0x00100004u && gc_rd32(ST + GC_EAX) == 0xFFFFFFFFu); /* Eggman line, not served: silent */
    served = 1718; voice(1718); CHECK(real_voice == 1 && esp() == 0x00100000u);                        /* the overlay serves it: plays */
    served = -1; voice(1627); CHECK(real_voice == 2);                                                  /* Mech Tails' line: plays */
    voice(1525); CHECK(real_voice == 3);                                                               /* Super Sonic's line: plays */
    ships_voice = 0; voice(1718); CHECK(real_voice == 4);                                              /* costume without a voice: Eggman speaks */
    ships_voice = 1; redirects_off = 1; voice(1718); CHECK(real_voice == 5);                           /* event / mini-event: stock */
    redirects_off = 0; G[CO2 + 3] = 6; voice(1718); CHECK(real_voice == 6);                           /* nobody is Mech Eggman */
    gc_wr32(G + 0x01DE9604u, CO2 + 0x1000u); G[CO2 + 0x1000u + 3] = 7; voice(1718); CHECK(real_voice == 6);   /* player 2 is: silent */
    sa2v_charsfx = 0; voice(1718); CHECK(real_voice == 7);                                             /* rule off */
    /* rel60: hover-start 1626 silent for hover costumes (even when served), 1909 for hover / own-voice costumes; stock costume plays both */
    CHECK(sa2v_charsfx_extra_line(1626, 1, 0) && !sa2v_charsfx_extra_line(1626, 0, 1) && sa2v_charsfx_extra_line(1909, 0, 1));
    CHECK(sa2v_charsfx_extra_line(1909, 1, 0) && !sa2v_charsfx_extra_line(1909, 0, 0) && !sa2v_charsfx_extra_line(1918, 1, 1));
    reset(); strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile");
    voice(1626); CHECK(real_voice == 0); voice(1909); CHECK(real_voice == 0); voice(1918); CHECK(real_voice == 1);   /* Egg Mobile: Eggman idle stays */
    reset(); voice(1626); voice(1909); CHECK(real_voice == 2);                                         /* stock costume */
    reset(); strcpy(active[SA2V_CH_MECHEGGMAN], "626934-e-101-beta-mk2"); ships_voice = 1; served = 1626;
    voice(1626); CHECK(real_voice == 0); voice(1909); CHECK(real_voice == 0);                           /* E-101: hover + own voice */
    G[CO2 + 3] = 6; voice(1626); CHECK(real_voice == 1);                                               /* nobody is Mech Eggman */
    /* always-on compact log: an EGGVOX line per (entry, caller) */
    reset(); notes = 0; voice(1700); CHECK(notes == 1 && strstr(last_note, "EGGVOX e=1700") && strstr(last_note, "plays"));
    voice(1700); CHECK(notes == 1);
    G[CO2 + 3] = 6; voice(1701); CHECK(notes == 1);                                                    /* no Mech Eggman: no line */
    sa2v_charsfx_eggvox = 0; G[CO2 + 3] = 7; voice(1702); CHECK(notes == 1); sa2v_charsfx_eggvox = 1;

    /* rel66: the other characters' lines under a costume with its own voice (Sonic / Shadow / Knuckles / Rouge / Amy) */
    CHECK(sa2v_charsfx_line_speaker(1545) == 0 && sa2v_charsfx_line_speaker(1544) == 1 && sa2v_charsfx_line_speaker(2674) == 8);
    CHECK(sa2v_charsfx_line_speaker(1296) == 4 && sa2v_charsfx_line_speaker(1297) == 5 && sa2v_charsfx_line_speaker(2116) == 4 && sa2v_charsfx_line_speaker(2203) == 5);
    CHECK(sa2v_charsfx_line_speaker(1626) == -1 && sa2v_charsfx_line_speaker(1718) == -1 && sa2v_charsfx_line_speaker(0) == -1 && sa2v_charsfx_line_speaker(5000) == -1);
    { unsigned n = 0; for (uint32_t e = 0; e < 4000; e++) if (sa2v_charsfx_line_speaker(e) >= 0) n++; CHECK(n == 173); }   /* the table is sorted: every entry found (rel72: 171 + 2692/2703) */
    reset(); G[CO2 + 3] = 0; voice_ch[SA2V_CH_SONIC] = 1;                                              /* player 0 = Sonic in a costume with a voice */
    voice(1545); CHECK(real_voice == 0 && esp() == 0x00100004u && gc_rd32(ST + GC_EAX) == 0xFFFFFFFFu); /* ramp line, not served: silent */
    CHECK(has_note("Sonic line 1545 silent"));
    voice(1541); voice(1525); voice(1567); CHECK(real_voice == 0);
    voice(1544); CHECK(real_voice == 1);                                                               /* Shadow's line while nobody is Shadow: plays */
    voice(1718); CHECK(real_voice == 2);                                                               /* not a character line: plays */
    served = 1545; voice(1545); CHECK(real_voice == 3 && esp() == 0x00100000u);                        /* the overlay serves it: plays */
    served = -1; voice_ch[SA2V_CH_SONIC] = 0; voice(1545); CHECK(real_voice == 4);                      /* stock costume / no own voice */
    voice_ch[SA2V_CH_SONIC] = 1; redirects_off = 1; voice(1545); CHECK(real_voice == 5); redirects_off = 0;   /* event / mini-event */
    sa2v_charsfx = 0; voice(1545); CHECK(real_voice == 6); sa2v_charsfx = 1;
    sa2v_opt.skins = 0; voice(1545); CHECK(real_voice == 7); sa2v_opt.skins = 1;
    G[CO2 + 3] = 1; voice_ch[SA2V_CH_SHADOW] = 1; voice(1544); CHECK(real_voice == 7);                  /* player 0 = Shadow with a voice: his line is silent */
    voice(1545); CHECK(real_voice == 8);                                                               /* ... Sonic's is not (nobody is Sonic) */
    G[CO2 + 3] = 4; voice_ch[SA2V_CH_KNUCKLES] = 1; voice(1296); CHECK(real_voice == 8); voice(1297); CHECK(real_voice == 9);   /* Knuckles / Rouge */
    gc_wr32(G + 0x01DE9604u, CO2 + 0x1000u); G[CO2 + 0x1000u + 3] = 5; voice_ch[SA2V_CH_ROUGE] = 1; voice(1297); CHECK(real_voice == 9);   /* 2P: player 1 = Rouge */
    gc_wr32(G + 0x01DE9604u, 0); G[CO2 + 3] = 8; voice_ch[SA2V_CH_AMY] = 1; voice(2674); CHECK(real_voice == 9); voice(2665); CHECK(real_voice == 10);
    G[CO2 + 3] = 7; ships_voice = 1; voice(1545); CHECK(real_voice == 11);                              /* Mech Eggman playing: Sonic's entry is nobody's here */

    /* rel72 (Jast rel71: "as you take damage as Gamma he still uses Eggman's low-health quip"): the HP-threshold lines 1660 / 1662 (0x473E3D / 0x473DD9) and every
     * other Mech Eggman line are silent unless the overlay DELIVERS them; the whole walker block and level block, so nothing unlisted leaks */
    reset(); ships_voice = 1; notes = 0;
    voice(1660); CHECK(real_voice == 0); voice(1662); CHECK(real_voice == 0);                           /* low health quips: not delivered -> nothing */
    voice(1630); voice(1682); voice(1690); voice(1736); voice(2050); voice(2084); CHECK(real_voice == 0);   /* unlisted lines of the blocks */
    served = 1660; voice(1660); CHECK(real_voice == 1); voice(1662); CHECK(real_voice == 1);            /* only what the overlay delivers plays */
    served = -1; voice(1738); voice(1624); voice(2086); voice(2044); CHECK(real_voice == 5);            /* outside the blocks: not Mech Eggman's */
    for (uint32_t e = 1910; e <= 1914; e++) voice(e);                                                   /* Iron Gate random lines: own-voice costume = silent */
    CHECK(real_voice == 5); voice(1908); voice(1915); CHECK(real_voice == 7);
    ships_voice = 0; voice(1660); CHECK(real_voice == 8);                                               /* a costume without a voice: Eggman speaks */
    /* the PlayVoice rule also covers a second player and Mech Tails: 2P, player 1 = Mech Tails with its own voice */
    reset(); ships_voice = 0; gc_wr32(G + 0x01DE9604u, CO2 + 0x1000u); G[CO2 + 0x1000u + 3] = 6; voice_ch[SA2V_CH_MECHTAILS] = 1;
    voice(1661); voice(1663); voice(1675); voice(1665); voice(2264); voice(2272); voice(1463); CHECK(real_voice == 0);   /* Mech Tails' HP / level / idle lines */
    voice(1660); CHECK(real_voice == 1);                                                                /* Mech Eggman's (stock costume here): plays */
    voice(1626); CHECK(real_voice == 2);                                                                /* even = Eggman's */
    voice_ch[SA2V_CH_MECHTAILS] = 0; voice(1661); CHECK(real_voice == 3);
    /* Super Sonic / Shadow speak with Sonic's / Shadow's voice: the costume's rule applies to them */
    reset(); G[CO2 + 3] = 9; voice_ch[SA2V_CH_SONIC] = 1; voice(1545); voice(1468); CHECK(real_voice == 0);
    G[CO2 + 3] = 10; voice_ch[SA2V_CH_SHADOW] = 1; voice(1544); voice(1467); voice(1795); CHECK(real_voice == 0); voice(1545); CHECK(real_voice == 1);
    /* idle / result / hint lines of the other characters (every census row; speakers decoded from the exe tables, test_charsfx re-checks the call sites) */
    reset(); G[CO2 + 3] = 0; voice_ch[SA2V_CH_SONIC] = 1;
    { static const uint16_t son[] = { 1468, 1462, 1810, 1811, 1926, 1927, 1900, 1901, 1997, 1998, 1750, 1751, 1906, 1908, 1785, 1790, 2286, 1517, 1553, 1555, 1569, 1794, 1341, 2239, 2242, 2249, 2252 };
      for (unsigned i = 0; i < sizeof son / sizeof son[0]; i++) { voice(son[i]); CHECK(real_voice == 0); CHECK(sa2v_charsfx_line_chars(son[i]) & 1u); } }
    reset(); G[CO2 + 3] = 4; voice_ch[SA2V_CH_KNUCKLES] = 1;
    { static const uint16_t kn[] = { 1459, 1465, 1822, 1823, 2011, 2012, 1480, 1481, 1843, 1844, 1981, 1982, 1783, 1788, 2283, 1242, 1262, 1264, 1278, 1288, 1300, 1302, 1333, 1802, 1803, 2110, 2111 };
      for (unsigned i = 0; i < sizeof kn / sizeof kn[0]; i++) { voice(kn[i]); CHECK(real_voice == 0); CHECK(sa2v_charsfx_line_chars(kn[i]) & 16u); } }
    voice(1243); voice(1263); CHECK(real_voice == 2);                                                   /* Rouge's: nobody is Rouge */
    reset(); G[CO2 + 3] = 14; voice_ch[SA2V_CH_DARKCHAOWALKER] = 1; voice(2701); voice(2702); voice(2703); voice(2704); voice(2707); CHECK(real_voice == 0); voice(2691); CHECK(real_voice == 1);
    /* Dark Chao Walker / Chao Walker alt-mute: Mech Eggman / Mech Tails event lines muted when playing the walker alt */
    voice(1660); voice(1662); CHECK(real_voice == 1);
    G[CO2 + 3] = 13; voice_ch[SA2V_CH_CHAOWALKER] = 0; voice(1661); voice(1663); CHECK(real_voice == 1);
    /* masks: shared lines name both characters; Mech Eggman's block has bit 7, Mech Tails' bit 6; unknown entries none */
    CHECK((sa2v_charsfx_line_chars(1664) & 0x88u) == 0x88u && (sa2v_charsfx_line_chars(1665) & 0x44u) == 0x44u && sa2v_charsfx_line_chars(1660) == 0x80u &&
          sa2v_charsfx_line_chars(1661) == 0x40u && sa2v_charsfx_line_chars(1) == 0u && sa2v_charsfx_line_chars(5000) == 0u && sa2v_charsfx_line_chars(1458) == 0x88u);
    /* the log: a silenced line names the character and the delivery counters follow when the module reports them */
    reset(); clear_notes(); ships_voice = 1; voice(1662); CHECK(has_note("EGGVOX e=1662") && has_note("Mech Eggman line 1662 silent") && !has_note("plays"));
    reset(); clear_notes(); G[CO2 + 3] = 0; voice_ch[SA2V_CH_SONIC] = 1; voice(1468); CHECK(has_note("VOXGATE ch=Sonic e=1468") && has_note("Sonic line 1468 silent"));
    snprintf(diag_text, sizeof diag_text, "ovl toc 0 overlay / 64 stock-or-stale / 0 unread"); reset(); ships_voice = 1;
    clear_notes(); voice(1650); CHECK(has_note("CHARSFX voice ovl toc 0 overlay / 64 stock-or-stale"));  /* the evidence next to a silenced line */
    served = 1650; clear_notes(); voice(1650); CHECK(has_note("CHARSFX voice ovl toc") && has_note("EGGVOX e=1650") && has_note("plays"));   /* ... and next to a line said to be delivered */
    diag_text[0] = 0;

    /* Character Sound Expansion: Tikal's Chao World idle clip rides on Knuckles' entry 1465. Tikal is silent for Knuckles' lines (rule 7) unless the mod's window
     * delivers that entry now; the exemption is for that entry only, and only while the window is open */
    reset(); G[CO2 + 3] = 15; voice(1465); CHECK(real_voice == 0);                                      /* Knuckles' line under Tikal: silent */
    native_served = 1465; voice(1465); CHECK(real_voice == 1);                                          /* the mod delivers it: Tikal's own line plays */
    voice(1459); CHECK(real_voice == 1);                                                                 /* another Knuckles line: still silent */
    native_served = -1; voice(1465); CHECK(real_voice == 1);                                             /* window closed: silent again */
    G[CO2 + 3] = 16; native_served = 1465; voice(1465); CHECK(real_voice == 2);                          /* Chaos only mutes Rouge's lines: the entry plays as before */
    native_served = -1;

    /* rel68: jets 0x2001 (hover start 0x73F7DD / 0x73F873, ground jump 0x7492C9 / 0x7493DD) requested at priority 0x7F (arg 2), the slot keeps 0x7F;
     * refused with the entry's own priority in the way: once more with the entry byte at 0x7F, put back after; hover costumes, Mech Eggman only */
    CHECK(sa2v_charsfx_hover_site(0x0073F7DDu, 0x2001u) == 1 && sa2v_charsfx_hover_site(0x0073F873u, 0x12001u) == 1 && !sa2v_charsfx_hover_site(0x0073F7DDu, 0x2002u) &&
          !sa2v_charsfx_hover_site(0x00742487u, 0x2001u) && sa2v_charsfx_hover_site(0x007492C9u, 0x2001u) == 2 && sa2v_charsfx_hover_site(0x007493DDu, 0x2001u) == 2);
    CHECK(sa2v_charsfx_hover_loop_site(0x0074197Au, 0x200Eu) && !sa2v_charsfx_hover_loop_site(0x0074197Au, 0x2011u) && !sa2v_charsfx_hover_loop_site(0x007499DCu, 0x200Eu));
    reset(); strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile"); notes = 0; ent_addr = 0;
    gc_wr32(G + 0x01A55874u, SLOTB);                                     /* sound work: 43 free slots (id -1), group 2 table with entries 1 / 14 */
    for (uint32_t i = 0; i < 43; i++) gc_wr32(G + SLOTB + 0x10u + 0x30u * i + 0x14u, 0xFFFFFFFFu);
    gc_wr32(G + SLOTB + 0x840u + 8u, 0x01110000u); G[0x01110000u] = 32; gc_wr32(G + 0x01110004u, 0x01110100u);
    G[0x01110100u + 8u] = 2; G[0x01110100u + 9u] = 1; G[0x01110100u + 8u * 14u] = 2; G[0x01110100u + 8u * 14u + 1u] = 14;
    gc_wr32(G + 0x00100008u, 0x0u); gc_wr32(G + 0x0010000Cu, 0x0u);
    snd_res[0] = 3; snd_res_n = 1; real_sound = 0;
    sound(0x0073F7DDu, 0x2001u, CO1);
    CHECK(real_sound == 1 && snd_prio[0] == 0x7F && gc_rd32(G + 0x00100008u) == 0u && gc_rd32(G + 0x0010000Cu) == 0u && esp() == 0x00100000u);   /* args put back */
    CHECK(G[SLOTB + 0x10u + 0x30u * 3u + 2u] == 0x7F && (gc_rd32(ST + GC_EAX) & 0xFF) == 3u);                                                       /* slot keeps 0x7F */
    CHECK(notes == 1 && strstr(last_note, "hover jets 0x2001") && strstr(last_note, "played at priority 0x7f") && strstr(last_note, "slot 3") &&
          strstr(last_note, "bank 2 cue 1") && strstr(last_note, "32 free"));
    CHECK(!strstr(last_note, "stopped first"));                                                       /* slot 3 never held the jets: nothing stopped */
    { const uint32_t s3 = SLOTB + 0x10u + 0x30u * 3u;                                                /* the game filled slot 3: key 0, id 0x2001, 120 frames */
      gc_wr32(G + s3 + 0x10u, 0u); gc_wr32(G + s3 + 0x14u, 0x2001u); gc_wr16(G + s3 + 0x0Cu, 0x78u); gc_wr16(G + s3 + 0x08u, 0x1005u);
      snd_res[0] = 4; real_sound = 0; sound(0x007492C9u, 0x2001u, CO1); CHECK(real_sound == 1 && snd_prio[0] == 0x7F && strstr(last_note, "jump jets 0x2001"));
      CHECK(gc_rd16(G + s3 + 0x0Cu) == 0u && gc_rd16(G + s3 + 0x08u) == 0x0005u && strstr(last_note, "previous jets slot stopped first"));   /* StopSound way */
      gc_wr32(G + s3 + 0x14u, 0xFFFFFFFFu); }
    { const uint32_t s4 = SLOTB + 0x10u + 0x30u * 4u;                                                /* slot 4 now holds another sound: left alone */
      gc_wr32(G + s4 + 0x10u, 0u); gc_wr32(G + s4 + 0x14u, 0x3005u); gc_wr16(G + s4 + 0x0Cu, 0x50u);
      snd_res[0] = 5; real_sound = 0; sound(0x007492C9u, 0x2001u, CO1); CHECK(gc_rd16(G + s4 + 0x0Cu) == 0x50u && !strstr(last_note, "stopped first"));
      gc_wr32(G + s4 + 0x14u, 0xFFFFFFFFu); }
    /* refused: entry priority 5 in the way -> one more call with the entry byte at 0x7F, registers as at the call, entry put back after */
    ent_addr = 0x01110100u + 8u; G[ent_addr + 2u] = 5; snd_res[0] = -1; snd_res[1] = 6; snd_res_n = 2; real_sound = 0;
    sound(0x0073F873u, 0x2001u, CO1);
    CHECK(real_sound == 2 && snd_ent[0] == 5 && snd_ent[1] == 0x7F && snd_prio[1] == 0x7F && G[ent_addr + 2u] == 5 && (gc_rd32(ST + GC_EAX) & 0xFF) == 6u && esp() == 0x00100000u);
    CHECK(strstr(last_note, "played with the entry priority raised") && strstr(last_note, "prio 5"));
    /* refused, cue -1: no repeat, reason logged */
    G[ent_addr + 1u] = 0xFF; snd_res[0] = -1; snd_res_n = 1; real_sound = 0;
    sound(0x0073F7DDu, 0x2001u, CO1); CHECK(real_sound == 1 && (gc_rd32(ST + GC_EAX) & 0xFF) == 0xFFu && strstr(last_note, "cue -1"));
    G[ent_addr + 1u] = 1; G[ent_addr + 2u] = 0; real_sound = 0;
    sound(0x0073F7DDu, 0x2001u, CO1); CHECK(real_sound == 1 && strstr(last_note, "higher priority"));   /* entry priority 0: nothing to raise */
    snd_res_n = 0; ent_addr = 0;
    real_sound = 0; sound(0x0073F7DDu, 0x2002u, CO1); CHECK(real_sound == 1 && snd_prio[0] == 0);                    /* another id: untouched */
    real_sound = 0; sound(0x00742487u, 0x2001u, CO2); CHECK(real_sound == 1 && snd_prio[0] == 0);                    /* other call site: untouched */
    real_sound = 0; sound(0x0073F7DDu, 0x2001u, 0x05000000u); CHECK(real_sound == 1 && snd_prio[0] == 0);            /* no player object in EDI */
    G[CO2 + 3] = 6; real_sound = 0; sound(0x0073F7DDu, 0x2001u, CO1); CHECK(real_sound == 1 && snd_prio[0] == 0); G[CO2 + 3] = 7;   /* Mech Tails */
    strcpy(active[SA2V_CH_MECHEGGMAN], "341881-e123-omega"); real_sound = 0; sound(0x0073F7DDu, 0x2001u, CO1); CHECK(snd_prio[0] == 0);   /* not a hover costume */
    strcpy(active[SA2V_CH_MECHEGGMAN], "626934-e-101-beta-mk2"); real_sound = 0; sound(0x007493DDu, 0x2001u, CO1); CHECK(snd_prio[0] == 0x7F);   /* E-101 */
    sa2v_charsfx = 0; real_sound = 0; sound(0x0073F873u, 0x2001u, CO1); CHECK(real_sound == 1 && snd_prio[0] == 0); sa2v_charsfx = 1;

    /* rel68: sustained hover jets 0x200E (0x4374D0 from 0x74197A): priority 0x7F; a stale (key, 0x200E) slot at a hover start is re-keyed */
    { const uint32_t task = 0x01200000u, frame = 0x00100800u, key = 0x01003000u;
      for (uint32_t i = 0; i < 43; i++) gc_wr32(G + SLOTB + 0x10u + 0x30u * i + 0x14u, 0xFFFFFFFFu);
      gc_wr32(G + frame + 8u, task); gc_wr32(G + task + 0x40u, CO2);
#define LOOP() do { gc_wr32(ST + GC_ESP, 0x00100000u); gc_wr32(G + 0x00100000u, 0x0074197Au); gc_wr32(G + 0x00100004u, key); \
          gc_wr32(G + 0x00100008u, 1u); gc_wr32(G + 0x0010000Cu, 0u); gc_wr32(G + 0x00100010u, 3u); gc_wr32(ST + GC_EDI, 0x200Eu); gc_wr32(ST + GC_EBP, frame); \
          __wrap_sub_4374d0(ST, 0, G); } while (0)
      strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile"); notes = 0; real_loop = 0; snd_res_n = 0;
      gc_wr32(G + 0x0174B03Cu, 1000u);
      LOOP(); CHECK(real_loop == 1 && loop_prio[0] == 0x7F && gc_rd32(G + 0x00100008u) == 1u && (gc_rd32(ST + GC_EAX) & 0xFF) == 0u);   /* new slot 0 */
      CHECK(G[SLOTB + 0x10u + 2u] == 0x7F && notes == 1 && strstr(last_note, "hover loop 0x200e") && strstr(last_note, "hover start, played"));
      gc_wr32(G + 0x0174B03Cu, 1001u); LOOP(); CHECK(real_loop == 2 && (gc_rd32(ST + GC_EAX) & 0xFF) == 0u && notes == 1);              /* refresh: same slot, no line */
      gc_wr32(G + 0x0174B03Cu, 1003u); LOOP(); CHECK((gc_rd32(ST + GC_EAX) & 0xFF) == 0u && notes == 1);
      /* release, press again 60 frames later: slot 0 still holds (key, 0x200E) -> stale, re-keyed; a fresh slot starts */
      gc_wr32(G + 0x0174B03Cu, 1063u); LOOP();
      CHECK((gc_rd32(ST + GC_EAX) & 0xFF) == 1u && gc_rd32(G + SLOTB + 0x10u + 0x10u) == (key ^ 0x80000000u) && gc_rd32(G + SLOTB + 0x10u + 0x30u + 0x10u) == key);
      CHECK(notes == 2 && strstr(last_note, "stale slot 0") && strstr(last_note, "slot 1"));
      /* refused, every slot of higher priority: reason logged */
      snd_res[0] = -1; snd_res_n = 1; real_loop = 0; gc_wr32(G + 0x0174B03Cu, 1200u); LOOP();
      CHECK(real_loop == 1 && (gc_rd32(ST + GC_EAX) & 0xFF) == 0xFFu && strstr(last_note, "higher priority")); snd_res_n = 0;
      /* not this site / not a hover costume / not Mech Eggman / not a player's CharObj2 / rule off: the call goes through unchanged */
      real_loop = 0; gc_wr32(ST + GC_ESP, 0x00100000u); gc_wr32(G + 0x00100000u, 0x007499DCu); gc_wr32(G + 0x00100008u, 1u); __wrap_sub_4374d0(ST, 0, G);
      CHECK(real_loop == 1 && loop_prio[0] == 1);
      strcpy(active[SA2V_CH_MECHEGGMAN], "341881-e123-omega"); real_loop = 0; LOOP(); CHECK(loop_prio[0] == 1);
      strcpy(active[SA2V_CH_MECHEGGMAN], "626934-e-101-beta-mk2"); real_loop = 0; LOOP(); CHECK(loop_prio[0] == 0x7F);
      G[CO2 + 3] = 6; real_loop = 0; LOOP(); CHECK(loop_prio[0] == 1); G[CO2 + 3] = 7;
      gc_wr32(G + task + 0x40u, CO2 + 0x100u); real_loop = 0; LOOP(); CHECK(loop_prio[0] == 1); gc_wr32(G + task + 0x40u, CO2);
      sa2v_charsfx = 0; real_loop = 0; LOOP(); CHECK(loop_prio[0] == 1); sa2v_charsfx = 1;
#undef LOOP
    }
    { unsigned nf, nh; sa2v_charsfx_pool_info(G, 1, &nf, &nh); CHECK(nf == 29u && nh == 3u);   /* slots 0, 1 re-keyed (stale at the starts of 1063 and 1200), 2 = the E-101 hover */
      CHECK(sa2v_charsfx_find_slot(G, 0x01003000u, 0x200Eu) == 2 && sa2v_charsfx_find_slot(G, 0x01003000u, 0x2001u) == -1); }

    /* rel69: a held sound's start (0x437360, the Jet Engine hover 0x2009) survives a second tick of the same frame. The sound update (once per
     * presented frame) is modelled by upd(): start bit 1 -> one start, bit cleared. Stock costume (no skin), every character. */
    { const uint32_t key = 0x01002000u;
      static unsigned starts;
      for (uint32_t i = 0; i < 43; i++) { gc_wr32(G + SLOTB + 0x10u + 0x30u * i + 0x14u, 0xFFFFFFFFu); gc_wr16(G + SLOTB + 0x10u + 0x30u * i + 8u, 0); }
      memset(active, 0, sizeof active); notes = 0;
#define HELD() do { gc_wr32(ST + GC_ESP, 0x00100000u); gc_wr32(G + 0x00100000u, 0x00742850u); gc_wr32(G + 0x00100004u, key); gc_wr32(G + 0x00100008u, 0u); \
          gc_wr32(ST + GC_EDI, 0x2009u); __wrap_sub_437360(ST, 0, G); } while (0)
#define UPD() do { for (uint32_t i = 0; i < 43; i++) { const uint32_t a = SLOTB + 0x10u + 0x30u * i; const uint16_t f = gc_rd16(G + a + 8u); \
          if ((int32_t)gc_rd32(G + a + 0x14u) >= 0 && (f & 1u)) { starts++; gc_wr16(G + a + 8u, (uint16_t)(f & ~1u)); } } } while (0)
      /* one tick per frame (the PC game): start, then held; nothing changed by the rule */
      starts = 0; real_held = 0; HELD(); UPD(); HELD(); UPD(); HELD(); UPD();
      CHECK(real_held == 3 && starts == 1 && notes == 0 && esp() == 0x00100004u && (gc_rd32(ST + GC_EAX) & 0xFF) == 0u);
      gc_wr32(G + SLOTB + 0x10u + 0x14u, 0xFFFFFFFFu);                                               /* landing: StopSound + update freed it */
      /* two ticks per frame (frameskip): without the rule the second tick erases the start (the bug: a silent hover) */
      sa2v_charsfx_loopstart = 0; starts = 0; HELD(); HELD(); UPD(); HELD(); HELD(); UPD();
      CHECK(starts == 0 && notes == 0);
      gc_wr32(G + SLOTB + 0x10u + 0x14u, 0xFFFFFFFFu);
      /* with the rule: the start is kept, the clip starts once, then held as usual */
      sa2v_charsfx_loopstart = 1; starts = 0; HELD(); HELD(); HELD(); UPD(); HELD(); HELD(); UPD();
      CHECK(starts == 1 && gc_rd16(G + SLOTB + 0x10u + 8u) == 0u && notes == 2 && strstr(last_note, "held sound 0x2009 (call returning to 0x742850)") &&
            strstr(last_note, "kept (slot 0; 2 so far)"));   /* ticks 2 and 3 of the frame each put it back */
      gc_wr32(G + SLOTB + 0x10u + 0x14u, 0xFFFFFFFFu);
      /* a hover costume and another character: the same (the rule is not costume gated) */
      strcpy(active[SA2V_CH_MECHEGGMAN], "648934-eggmanmech-a-floating-eggmobile"); G[CO2 + 3] = 6;
      starts = 0; HELD(); HELD(); UPD(); CHECK(starts == 1); G[CO2 + 3] = 7;
      gc_wr32(G + SLOTB + 0x10u + 0x14u, 0xFFFFFFFFu);
      /* pure helper: no pending start / other sound in the slot / start still set: nothing written */
      { const uint32_t a = SLOTB + 0x10u; gc_wr32(G + a + 0x10u, key); gc_wr32(G + a + 0x14u, 0x2009u); gc_wr16(G + a + 8u, 4u);
        CHECK(!sa2v_charsfx_keep_start(G, 0, 4u, key, 0x2009u) && gc_rd16(G + a + 8u) == 4u);           /* before: a stop pending, no start */
        CHECK(!sa2v_charsfx_keep_start(G, 0, 1u, key, 0x2001u) && !sa2v_charsfx_keep_start(G, -1, 1u, key, 0x2009u));
        gc_wr16(G + a + 8u, 1u); CHECK(!sa2v_charsfx_keep_start(G, 0, 1u, key, 0x2009u));
        gc_wr16(G + a + 8u, 0u); CHECK(sa2v_charsfx_keep_start(G, 0, 1u, key, 0x2009u) && gc_rd16(G + a + 8u) == 1u);
        gc_wr32(G + a + 0x14u, 0xFFFFFFFFu); }
#undef HELD
#undef UPD
      memset(active, 0, sizeof active); }

    /* walker_blend: walk/run switch within the hold deferred, after it accepted; stand / blending / other costume untouched */
    { unsigned last = 0;
      CHECK(!sa2v_charsfx_blend_hold(11, 8, 6, 100, &last, 30) && last == 100);                         /* first switch: accepted */
      CHECK(sa2v_charsfx_blend_hold(11, 6, 8, 110, &last, 30));                                         /* back within 10: held */
      CHECK(!sa2v_charsfx_blend_hold(2, 6, 8, 111, &last, 30));                                         /* mode 2 (blending): the game ignores it anyway */
      CHECK(!sa2v_charsfx_blend_hold(11, 0, 8, 112, &last, 30));                                        /* stand: never held */
      CHECK(!sa2v_charsfx_blend_hold(11, 6, 8, 130, &last, 30) && last == 130);                        /* after 30: accepted */
      CHECK(!sa2v_charsfx_blend_hold(11, 8, 8, 131, &last, 30)); }
    CHECK(sa2v_charsfx_blend_skin("626934-e-101-beta-mk2") && !sa2v_charsfx_blend_skin("648934-eggmanmech-a-floating-eggmobile"));
    reset(); strcpy(active[SA2V_CH_MECHEGGMAN], "626934-e-101-beta-mk2");
    { const uint32_t ai = CO2 + 0x174u;
      gc_wr32(ST + GC_ESI, ai); gc_wr16(G + ai, 11); gc_wr16(G + ai + 2, 8); gc_wr16(G + ai + 4, 6);
      __wrap_sub_4692a0(ST, 0, G); CHECK(real_anim == 1 && gc_rd16(G + ai + 2) == 8);                 /* accepted (the stub does not apply it) */
      gc_wr16(G + ai + 2, 6); gc_wr16(G + ai + 4, 8);
      __wrap_sub_4692a0(ST, 0, G); CHECK(real_anim == 2 && gc_rd16(G + ai + 2) == 6);                 /* held, then the request is put back */
      strcpy(active[SA2V_CH_MECHEGGMAN], "341881-e123-omega"); gc_wr16(G + ai + 2, 8); gc_wr16(G + ai + 4, 6);
      __wrap_sub_4692a0(ST, 0, G); CHECK(real_anim == 3); }

    /* 3. trace: off by default (nothing logged, the call goes through); on: one SOUND line with the table's bank / cue, deduplicated */
    reset();
    gc_wr32(G + 0x01A55874u, 0x01100000u); gc_wr32(G + 0x01100000u + 0x840u + 4u * 2u, 0x01110000u);   /* group 2 table */
    G[0x01110000u] = 16; gc_wr32(G + 0x01110004u, 0x01110100u); G[0x01110100u + 8u * 7u] = 3; G[0x01110100u + 8u * 7u + 1u] = 9;
    { int grp, bank, cue; sa2v_charsfx_sound_info(G, 0x2007u, &grp, &bank, &cue); CHECK(grp == 2 && bank == 3 && cue == 9);
      sa2v_charsfx_sound_info(G, 0x2011u, &grp, &bank, &cue); CHECK(grp == 2 && bank == -1 && cue == -1);
      sa2v_charsfx_sound_info(G, 0x8001u, &grp, &bank, &cue); CHECK(grp == 0 && bank == -1);
      sa2v_charsfx_sound_info(G, 0x5001u, &grp, &bank, &cue); CHECK(grp == -1); }
    gc_wr32(ST + GC_ESP, 0x00100000u); gc_wr32(G + 0x00100000u, 0x0043726Du); gc_wr32(G + 0x0010000Cu, 0x00742487u); gc_wr32(ST + GC_ECX, 0x2007u);
    notes = 0; __wrap_sub_436210(ST, 0, G); CHECK(real_check == 1 && notes == 0);
    sa2v_charsfx_trace = 1; __wrap_sub_436210(ST, 0, G);
    CHECK(real_check == 2 && notes == 1 && strstr(last_note, "SOUND id 0x2007 grp 2 bank 3 cue 9 via 0x43726d caller 0x742487") != NULL);
    __wrap_sub_436210(ST, 0, G); CHECK(real_check == 3 && notes == 1);                                 /* same pair, same frame: once */
    gc_wr32(G + 0x0174B03Cu, 61u); __wrap_sub_436210(ST, 0, G); CHECK(notes == 2);                     /* 61 frames later: again */
    G[CO2 + 3] = 1; gc_wr32(G + 0x0174B03Cu, 200u); __wrap_sub_436210(ST, 0, G); CHECK(notes == 2);  /* level 1: only with Mech Eggman */
    sa2v_charsfx_trace = 2; __wrap_sub_436210(ST, 0, G); CHECK(notes == 3);
    {   /* PT5c sfx_mute at the wrappers: 0x2007 resolves to bank 3 cue 9 here. Muted: AL 0 + ret at 0x436210, skipped at 0x437260; others play */
        const uint32_t sp = gc_rd32(ST + GC_ESP); const unsigned rc = real_check, rs = real_sound;
        CHECK(sa2v_charsfx_mute_parse("sfx_mute=3:9\n") == 1);
        gc_wr32(ST + GC_ECX, 0x2007u); gc_wr32(ST + GC_EAX, 0x55u); __wrap_sub_436210(ST, 0, G);
        CHECK(real_check == rc && gc_rd32(ST + GC_EAX) == 0u && gc_rd32(ST + GC_ESP) == sp + 4u && strstr(last_note, "sfx_mute: suppressed bank 3 cue 9 (id 0x2007") != NULL);
        gc_wr32(ST + GC_ESP, sp); gc_wr32(ST + GC_ECX, 0x2011u); __wrap_sub_436210(ST, 0, G); CHECK(real_check == rc + 1);   /* unresolved id: plays */
        gc_wr32(ST + GC_ESP, sp); gc_wr32(ST + GC_ESI, 0x2007u); gc_wr32(G + sp, 0x0050AAAAu); __wrap_sub_437260(ST, 0, G); CHECK(real_sound == rs);
        gc_wr32(ST + GC_ESP, sp); gc_wr32(ST + GC_ESI, 0x2011u); __wrap_sub_437260(ST, 0, G); CHECK(real_sound == rs + 1);
        sa2v_charsfx_mute_parse(NULL);
        gc_wr32(ST + GC_ESP, sp); gc_wr32(ST + GC_ECX, 0x2007u); __wrap_sub_436210(ST, 0, G); CHECK(real_check == rc + 2);   /* key empty: plays again */
        gc_wr32(ST + GC_ESP, sp); gc_wr32(G + sp, 0x0043726Du);
    }
    /* 8. 1P Chaos: voice-bank sounds (0x8xxx / 0x1xxx) refused at the id check; pause ids, other groups, 2P, own-voice costume: through */
    CHECK(sa2v_charsfx_alt_bank_mute(0x8015u, 0, 16, 0) && sa2v_charsfx_alt_bank_mute(0x1003u, 0, 16, 0));
    CHECK(!sa2v_charsfx_alt_bank_mute(0x8001u, 0, 16, 0) && !sa2v_charsfx_alt_bank_mute(0x2007u, 0, 16, 0));
    CHECK(!sa2v_charsfx_alt_bank_mute(0x8015u, 1, 16, 0) && !sa2v_charsfx_alt_bank_mute(0x8015u, 0, 5, 0) && !sa2v_charsfx_alt_bank_mute(0x8015u, 0, 16, 1));
    { const int was = sa2v_charsfx_trace, ch = G[CO2 + 3]; const unsigned rc = real_check; sa2v_charsfx_trace = 0; G[CO2 + 3] = 16; ships_voice = 0;
      CHECK(sa2v_charsfx_alt_bank_caller(0x00734329u, 0) && sa2v_charsfx_alt_bank_caller(0, 0x00734329u));
      CHECK(!sa2v_charsfx_alt_bank_caller(0x006BE64Cu, 0) && !sa2v_charsfx_alt_bank_caller(0x00472A75u, 0x006DC489u));
      gc_wr32(ST + GC_ECX, 0x8015u); gc_wr32(ST + GC_EAX, 0x55u); const uint32_t sp = gc_rd32(ST + GC_ESP);
      const uint32_t c1 = gc_rd32(G + sp + 0xCu); gc_wr32(G + sp + 0xCu, 0x00734329u);
      __wrap_sub_436210(ST, 0, G); CHECK(real_check == rc && gc_rd32(ST + GC_EAX) == 0u && gc_rd32(ST + GC_ESP) == sp + 4u);
      gc_wr32(ST + GC_ESP, sp); gc_wr32(ST + GC_ECX, 0x2007u); __wrap_sub_436210(ST, 0, G); CHECK(real_check == rc + 1);
      gc_wr32(G + sp + 0xCu, 0x006BE64Cu); gc_wr32(ST + GC_ECX, 0x800Bu); __wrap_sub_436210(ST, 0, G); CHECK(real_check == rc + 2);   /* object sound: plays */
      gc_wr32(G + sp + 0xCu, c1);
      /* PlaySoundProbably 0x437260 from the character code (0x734329): refused under Chaos; from object code: plays */
      { const unsigned r0 = real_sound; gc_wr32(ST + GC_ESI, 0x8007u); gc_wr32(G + sp, 0x00734329u); __wrap_sub_437260(ST, 0, G);
        CHECK(real_sound == r0 && gc_rd32(ST + GC_EAX) == 0xFFFFFFFFu); gc_wr32(ST + GC_ESP, sp);
        gc_wr32(G + sp, 0x006BE64Cu); __wrap_sub_437260(ST, 0, G); CHECK(real_sound == r0 + 1); gc_wr32(ST + GC_ESP, sp); }
      G[CO2 + 3] = (uint8_t)ch; sa2v_charsfx_trace = was; }
    G[CO2 + 3] = 7; ships_voice = 1; sa2v_charsfx_trace = 1;
    voice(1718); CHECK(real_voice == 0 && strstr(last_note, "VOICE entry 1718") && strstr(last_note, "SILENCED"));
    voice(1627); CHECK(real_voice == 1 && strstr(last_note, "VOICE entry 1627") && strstr(last_note, "plays"));
    sa2v_charsfx_trace = 0;

    if (argc > 1) exe_checks(argv[1]);
    printf("test_charsfx: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
