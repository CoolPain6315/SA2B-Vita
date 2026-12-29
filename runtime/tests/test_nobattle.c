/* test_nobattle.c: host tests of game version "Sonic Adventure 2" = Battle DLC off (native/sa2v_nobattle.c).
 * 1. The exe bytes the hook relies on (Steam sonic2app.exe; path from SA2V_EXE, default the project's unpacked copy;
 *    SKIP, not pass, when the file is absent).
 * 2. sa2v_nobattle_apply on a fake guest memory image: only the two flags change, only when on. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_nobattle.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define DEF_EXE "/Users/jamal/Sonic Adventure 2 PS Vita/game-files/steam/sonic2app.exe.unpacked.exe"
static unsigned char *exe; static long exe_n;
static long text_off(uint32_t va) { return (long)va - 0x400C00L; }    /* .textd: VA 0x401000 at file 0x400 */
static long rdata_off(uint32_t va) { return (long)va - 0x401800L; }   /* .rdata: VA 0x873000 at file 0x471800 */
static int bytes_at(uint32_t va, const char *hex) {
    long o = text_off(va); size_t n = strlen(hex) / 2;
    if (o < 0 || o + (long)n > exe_n) return 0;
    for (size_t i = 0; i < n; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); if (exe[o + (long)i] != v) return 0; }
    return 1;
}
static int str_at(uint32_t va, const char *s) { long o = rdata_off(va); return o >= 0 && o + (long)strlen(s) < exe_n && !memcmp(exe + o, s, strlen(s) + 1); }

static void test_exe(void) {
    const char *p = getenv("SA2V_EXE") ? getenv("SA2V_EXE") : DEF_EXE;
    FILE *f = fopen(p, "rb");
    if (!f) { printf("SKIP exe checks: %s not found\n", p); return; }
    fseek(f, 0, SEEK_END); exe_n = ftell(f); fseek(f, 0, SEEK_SET);
    exe = malloc((size_t)exe_n);
    if (fread(exe, 1, (size_t)exe_n, f) != (size_t)exe_n) exe_n = 0;
    fclose(f);
    CHECK(bytes_at(0x401144, "e8c7940000"), "0x401144: call 0x40A610 (the one Steam-init call)");
    CHECK(bytes_at(0x40A66E, "8b4218"), "0x40A66E: mov eax,[edx+0x18] (ISteamApps slot 6)");
    CHECK(bytes_at(0x40A671, "682c530300"), "0x40A671: push 0x3532C (Battle DLC app 217900)");
    CHECK(bytes_at(0x40A67B, "a3f456a501"), "0x40A67B: mov [0x1A556F4],eax");
    CHECK(bytes_at(0x40A680, "a3f856a501"), "0x40A680: mov [0x1A556F8],eax");
    CHECK(str_at(0x8B011C, "No DLC rights or not installed\n"), "0x8B011C no-DLC message");
    /* title screen 0x6703E0: flag 0 -> alphaTitle_dc.pak + sa2_logo.png (the SA2 logo/text) */
    CHECK(bytes_at(0x670443, "391df456a501"), "0x670443: cmp [0x1A556F4],ebx");
    CHECK(bytes_at(0x67044F, "6830b48c00"), "0x67044F: push alphaTitle_dc.pak");
    CHECK(str_at(0x8CB430, "\\SOC\\alphaTitle_dc.pak"), "0x8CB430");
    CHECK(str_at(0x8CB448, "\\alphaTitle_dc\\sa2_logo.png"), "0x8CB448");
    CHECK(bytes_at(0x67B717, "833df456a50100"), "0x67B717: sound test reads the flag");
    /* intro: one opening per language, chosen by [0x174AFD1], not by the DLC flag */
    CHECK(bytes_at(0x602891, "b9dc728c00"), "0x602891: mov ecx,op360jp.m1v");
    CHECK(bytes_at(0x6028BF, "c6461575"), "0x6028BF: 'j' -> 'u' (op360us)");
    CHECK(str_at(0x8C72DC, "op360jp.m1v"), "0x8C72DC");
    printf("exe checks done (%s)\n", p);
}

static void test_apply(void) {
    const size_t N = SA2V_NB_DLC_FLAG2 + 64;
    uint8_t *g = malloc(N), *ref = malloc(N);
    for (size_t i = 0; i < N; i++) g[i] = (uint8_t)(i * 131u + 7u);
    const uint32_t one = 1;
    memcpy(g + SA2V_NB_DLC_FLAG, &one, 4); memcpy(g + SA2V_NB_DLC_FLAG2, &one, 4);
    memcpy(ref, g, N);
    CHECK(sa2v_nobattle_apply(g, 0) == 0 && !memcmp(g, ref, N), "off: memory untouched");
    CHECK(sa2v_nobattle_apply(NULL, 1) == 0, "null memory");
    CHECK(sa2v_nobattle_apply(g, 1) == 1, "on: flags were 1 -> changed");
    uint32_t a, b; memcpy(&a, g + SA2V_NB_DLC_FLAG, 4); memcpy(&b, g + SA2V_NB_DLC_FLAG2, 4);
    CHECK(a == 0 && b == 0, "on: both flags 0 (%u %u)", a, b);
    memcpy(ref + SA2V_NB_DLC_FLAG, g + SA2V_NB_DLC_FLAG, 4); memcpy(ref + SA2V_NB_DLC_FLAG2, g + SA2V_NB_DLC_FLAG2, 4);
    CHECK(!memcmp(g, ref, N), "on: nothing else changed");
    CHECK(sa2v_nobattle_apply(g, 1) == 0, "on again: already 0");
    memcpy(g + SA2V_NB_DLC_FLAG2, &one, 4);   /* only the callback flag set */
    CHECK(sa2v_nobattle_apply(g, 1) == 1, "flag2 alone counts");
    free(g); free(ref);
}

int main(void) {
    test_exe();
    test_apply();
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    free(exe);
    return fails != 0;
}
