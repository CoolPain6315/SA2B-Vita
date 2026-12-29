#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_skins.h"

static unsigned checks, failed, pak, nested, depth, calls;
static uint8_t *g;
static uint8_t inner[8192];
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)
#define NAME 0x410000u
#define DEST 0x420000u
#define OUT  0x421000u
#define GLOBAL 0x1940870u

uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    uint8_t *s = state;
    CHECK(nargs == 1);
    CHECK(fn == 0x430B10u || fn == 0x44C620u);
    ++calls;
    const uint32_t list = fn == 0x430B10u ? args[0] : gc_rd32(s + GC_ECX);
    CHECK((fn == 0x430B10u ? gc_rd32(s + GC_ECX) : args[0]) == NAME);
    if (fn == 0x430B10u && !pak) return 0;
    ++depth;
    const uint32_t names = GM32(g, list);
    CHECK(names != GLOBAL);
    gc_wr32(g + list + 4u, 8);
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t entry = 0x450000u + depth * 0x1000u + i * 24u;
        const uint32_t tx = 0x460000u + depth * 0x1000u + i * 40u;
        CHECK(GM32(g, names + i * 12u) == names + 0x1800u + i * 28u);
        gc_wr32(g + names + i * 12u + 4u, 0x100u * depth + i);
        gc_wr32(g + names + i * 12u + 8u, entry);
        gc_wr32(g + entry + 12u, tx);
        gc_wr32(g + tx, i == 5u ? 0x34C0u : i);
        /* A Sonic load writes its own index 5 (GBIX 0409) to the global table
         * while this invocation is in the yielding original parser. */
        gc_wr32(g + GLOBAL + i * 12u + 4u, 0xBADu);
        gc_wr32(g + GLOBAL + i * 12u + 8u, 0x480000u);
    }
    gc_wr32(g + 0x48000Cu, 0x490000u);
    gc_wr32(g + 0x490000u, 0x409u);
    if (nested && depth == 1) {
        memset(inner, 0, sizeof inner);
        gc_wr32(inner + GC_ECX, NAME);
        gc_wr32(inner + GC_EDX, DEST + 0x100u);
        gc_wr32(inner + GC_ESP, 0x2D00000u);
        gc_wr32(g + DEST + 0x100u, OUT + 0x100u);
        gc_wr32(g + DEST + 0x104u, 8);
        CHECK(sa2v_skins_load_glow(inner, g) == 1);
        CHECK(GM32(g, OUT + 0x100u + 5u * 12u + 4u) == 0x205u);
    }
    --depth;
    return 1;
}

int main(void) {
    g = calloc(1, 0x3000000u);
    if (!g) return 2;
    strcpy((char *)g + NAME, "CHAOSDRIVE_TEX");
    for (pak = 0; pak <= 1; ++pak) for (nested = 0; nested <= 1; ++nested) {
        uint8_t s[8192], before[8192];
        memset(s, 0xA5, sizeof s);
        gc_wr32(s + GC_ECX, NAME); gc_wr32(s + GC_EDX, DEST); gc_wr32(s + GC_ESP, 0x2F00000u);
        gc_wr32(g + DEST, OUT); gc_wr32(g + DEST + 4u, 8);
        for (unsigned i = 0; i < 8; ++i) gc_wr32(g + OUT + i * 12u, 0x12345678u);
        memcpy(before, s, sizeof s); calls = 0;
        CHECK(sa2v_skins_load_glow(s, g) == 1);
        CHECK(calls == (pak ? 1u : 2u) * (nested ? 2u : 1u));
        for (unsigned i = 0; i < 8; ++i) {
            CHECK(GM32(g, OUT + i * 12u) == 0x12345678u);
            CHECK(GM32(g, OUT + i * 12u + 4u) == 0x100u + i);
            CHECK(GM32(g, OUT + i * 12u + 8u) == 0x451000u + i * 24u);
        }
        CHECK(GM32(g, GM32(g, GM32(g, OUT + 5u * 12u + 8u) + 12u)) == 0x34C0u);
        CHECK(GM32(g, GM32(g, GM32(g, GLOBAL + 5u * 12u + 8u) + 12u)) == 0x409u);
        gc_wr32(before + GC_EAX, 1); gc_wr32(before + GC_ESP, 0x2F00004u);
        CHECK(!memcmp(before, s, sizeof s));
        /* Other archives and unsupported destinations retain the original path. */
        calls = 0; strcpy((char *)g + NAME, "SONICTEX");
        CHECK(sa2v_skins_load_glow(s, g) == 0 && calls == 0);
        strcpy((char *)g + NAME, "CHAOSDRIVE_TEX");
        gc_wr32(g + DEST + 4u, 513);
        CHECK(sa2v_skins_load_glow(s, g) == 0 && calls == 0);
    }
    free(g);
    printf("Private Chaos Drive texture loading: %u checks, %u failed\n", checks, failed);
    return failed != 0;
}
