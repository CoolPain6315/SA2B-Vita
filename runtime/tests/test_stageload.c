/* test_stageload.c: host test of native/sa2v_stageload.c (custom stage loader, docs/features/CUSTOM_STAGES.md).
 *   1. a synthetic blob written by this test: header checks, relocation (internal + Data_DLL kinds), level-entry and raw
 *      patches applied and restored, export caching, refusals (wrong name / level, corrupt relocation, chunk flag),
 *      guest malloc/free through a fake sa2v_glue_call_on.
 *   2. every directory given on the command line holding a stage.blob made by tools/stages/make_stage_blob.py
 *      (Emerald Coast, Windmill Isle: build/stages/<id>): installed into a fake guest window, then the relocated LandTable
 *      tree (COLs, NJS_OBJECTs, attaches) is walked and every pointer must land inside the block (or be the Data_DLL
 *      texlist). Usage: test_stageload [DIR...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "sa2v_stageload.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------------------------------------------------------------- fakes */
uint32_t (*sa2v_dll_export_hook)(void *state, uint8_t *g, uint32_t guest_hi, uint32_t dll_base, const char *name);
#define G_SIZE   0x05000000u
#define HEAP_LO  0x02C40000u
#define DLL_BASE 0x08100000u
static uint8_t *G;
static uint32_t heap_next = HEAP_LO, frees, mallocs, malloc_fail;
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    (void)state;
    if (fn == SA2V_STG_GUEST_MALLOC && nargs == 1) {
        if (malloc_fail) return 0;
        uint32_t p = (heap_next + 15) & ~15u; heap_next = p + args[0]; mallocs++;
        memset(G + p, 0xCD, args[0]);                     /* garbage, as a real heap block */
        return p;
    }
    if (fn == SA2V_STG_GUEST_FREE && nargs == 1) { frees++; return 0; }
    printf("unexpected guest call 0x%x\n", fn); fails++;
    return 0;
}
static uint8_t STATE[0x4000];
static uint32_t r32(uint32_t va) { uint32_t v; memcpy(&v, G + va, 4); return v; }
static int16_t r16(uint32_t va) { int16_t v; memcpy(&v, G + va, 2); return v; }

/* ---------------------------------------------------------------- synthetic blob */
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void w16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static size_t make_blob(uint8_t *out, uint32_t flags, int bad_reloc) {
    uint8_t img[0x200]; memset(img, 0, sizeof img);
    /* LandTable @0x10, COL @0x30, NJS_OBJECT @0x50, GC attach @0x90, start entry @0xC0, sky object @0xF0 */
    w16(img + 0x10, 1); w16(img + 0x12, 1); w32(img + 0x20, 0x30); w32(img + 0x2C, 0x10C4F508u);
    w32(img + 0x40, 0x50);                                  /* COL model */
    w32(img + 0x54, 0x90);                                  /* object attach */
    w16(img + 0xC0, 13); w16(img + 0xC2, 0x1B2);            /* StartPosition level 13 */
    float x = 123.5f; memcpy(img + 0xC8, &x, 4);
    w32(img + 0xF4, 0x90);                                  /* sky object attach */
    const uint32_t rel[] = { 0x20, 0x2C | (1u << 28), 0x40, 0x54, 0xF4, bad_reloc ? 0x1FE : 0x54 };
    const uint32_t nrel = bad_reloc ? 6 : 5;
    const uint32_t patches[][4] = { { SA2V_STG_P_LEVELENTRY, 0x1746F20u, 0x2C, 0xC0 }, { SA2V_STG_P_RAW, 0x10DC390u, 0x34, 0xF0 } };
    const uint32_t reloc_off = 64, patch_off = reloc_off + 4 * nrel, image_off = (patch_off + sizeof patches + 15) & ~15u;
    memset(out, 0, image_off);
    memcpy(out, "SA2VSTG\0", 8);
    const uint32_t h[] = { 1, 13, flags, image_off, sizeof img, reloc_off, nrel, patch_off, 2, 0x10,
                           sa2v_stg_crc32(0, img, sizeof img), 1, 1, 0, 0 };
    memcpy(out + 8, h, sizeof h - 8);                       /* 13 header words + reserved = 56 bytes */
    memcpy(out + reloc_off, rel, 4 * nrel);
    memcpy(out + patch_off, patches, sizeof patches);
    memcpy(out + image_off, img, sizeof img);
    return image_off + sizeof img;
}
static void write_file(const char *path, const uint8_t *p, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    fwrite(p, 1, n, f); fclose(f);
}

static void seed_array(void) {                              /* Sonic start array: levels 10, 13, end */
    memset(G + 0x1746F20u, 0, 3 * 0x2C);
    w16(G + 0x1746F20u, 10); w16(G + 0x1746F20u + 0x2C, 13); w16(G + 0x1746F20u + 0x58, SA2V_STG_LEVEL_END);
    float y = -1.0f; memcpy(G + 0x1746F20u + 0x2C + 8, &y, 4);
    for (unsigned i = 0; i < 0x34; i++) G[0x10DC390u + i] = (uint8_t)(0xA0 + i);
}

static void test_synthetic(const char *tmp) {
    char dir[256], path[300]; uint8_t blob[1024];
    snprintf(dir, sizeof dir, "%s/syn", tmp); mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/stage.blob", dir);
    /* pure header checks */
    size_t n = make_blob(blob, SA2V_STG_F_GC, 0);
    sa2v_stg_hdr h;
    CHECK(sa2v_stg_header(blob, n, n, &h) == SA2V_STG_OK, "header");
    CHECK(sa2v_stg_header(blob, n, n - 1, &h) == SA2V_STG_E_HEADER, "truncated file accepted");
    blob[0] ^= 1; CHECK(sa2v_stg_header(blob, n, n, &h) == SA2V_STG_E_MAGIC, "bad magic accepted"); blob[0] ^= 1;
    CHECK(sa2v_stg_landtable_level("objLandTable0013") == 13 && sa2v_stg_landtable_level("objLandTable0013_uv") == -1 &&
          sa2v_stg_landtable_level("objLandTableBossGolem") == -1 && sa2v_stg_landtable_level(NULL) == -1, "name parse");

    /* install through the hook */
    write_file(path, blob, n);
    seed_array();
    uint8_t before_arr[0x2C], before_sky[0x34];
    memcpy(before_arr, G + 0x1746F20u + 0x2C, 0x2C); memcpy(before_sky, G + 0x10DC390u, 0x34);
    sa2v_stageload_set_pending(13, dir);
    CHECK(sa2v_dll_export_hook == sa2v_stageload_export, "hook not installed");
    CHECK(sa2v_dll_export_hook(STATE, G, G_SIZE, DLL_BASE, "objLandTable0012") == 0, "other level answered");
    const uint32_t lt = sa2v_dll_export_hook(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013");
    CHECK(lt != 0, "install failed: %s", sa2v_stageload_error());
    if (lt) {
        const uint32_t blk = lt - 0x10;
        CHECK(r32(lt + 0x10) == blk + 0x30, "COLList not relocated: 0x%x", r32(lt + 0x10));
        CHECK(r32(lt + 0x1C) == DLL_BASE + 0xC4F508u, "texlist not DLL-relocated: 0x%x", r32(lt + 0x1C));
        CHECK(r32(blk + 0x40) == blk + 0x50 && r32(blk + 0x54) == blk + 0x90, "model/attach not relocated");
        CHECK(r16(0x1746F20u + 0x2C) == 13 && r16(0x1746F20u + 0x2C + 2) == 0x1B2, "start entry not replaced");
        CHECK(r16(0x1746F20u) == 10, "wrong start entry touched");
        CHECK(r32(0x10DC390u + 4) == blk + 0x90, "sky object not written (0x%x)", r32(0x10DC390u + 4));
        CHECK(sa2v_dll_export_hook(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == lt && mallocs == 1, "not cached");
    }
    sa2v_stageload_clear();
    CHECK(!memcmp(G + 0x1746F20u + 0x2C, before_arr, 0x2C) && !memcmp(G + 0x10DC390u, before_sky, 0x34), "patches not restored");
    CHECK(sa2v_dll_export_hook(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == 0, "answered after clear");
    sa2v_stageload_release(STATE);
    CHECK(frees == 1, "stale block not freed (%u)", frees);

    /* corrupt relocation: refused, block freed, stock export used */
    n = make_blob(blob, SA2V_STG_F_GC, 1); write_file(path, blob, n);
    unsigned f0 = frees;
    sa2v_stageload_set_pending(13, dir);
    CHECK(sa2v_stageload_export(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == 0, "corrupt relocation accepted");
    CHECK(frees == f0 + 1, "failed block not freed");
    CHECK(!memcmp(G + 0x1746F20u + 0x2C, before_arr, 0x2C), "patch left behind after failure");
    /* corrupt image byte: CRC */
    n = make_blob(blob, SA2V_STG_F_GC, 0); blob[n - 1] ^= 0x55; write_file(path, blob, n);
    sa2v_stageload_set_pending(13, dir);
    CHECK(sa2v_stageload_export(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == 0, "CRC error accepted");
    /* chunk visual: refused unless allowed */
    n = make_blob(blob, SA2V_STG_F_CHUNK, 0); write_file(path, blob, n);
    unsigned m0 = mallocs;
    sa2v_stageload_set_pending(13, dir);
    CHECK(sa2v_stageload_export(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == 0 && mallocs == m0, "chunk blob installed");
    /* pending level 12 with a level-13 blob: refused */
    n = make_blob(blob, SA2V_STG_F_GC, 0); write_file(path, blob, n);
    sa2v_stageload_set_pending(12, dir);
    CHECK(sa2v_stageload_export(STATE, G, G_SIZE, DLL_BASE, "objLandTable0012") == 0, "level mismatch accepted");
    /* guest malloc failure */
    sa2v_stageload_set_pending(13, dir); malloc_fail = 1;
    CHECK(sa2v_stageload_export(STATE, G, G_SIZE, DLL_BASE, "objLandTable0013") == 0, "malloc failure not handled");
    malloc_fail = 0;
    sa2v_stageload_clear();
    printf("synthetic blob: done\n");
}

/* ---------------------------------------------------------------- real blobs */
static unsigned in_blk(uint32_t v, uint32_t blk, uint32_t size) { return v >= blk && v < blk + size; }

static void test_dir(const char *dir) {
    char path[300]; snprintf(path, sizeof path, "%s/stage.blob", dir);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("SKIP %s (no stage.blob)\n", dir); return; }
    uint8_t hb[64]; size_t got = fread(hb, 1, 64, f); fseek(f, 0, SEEK_END); long fsz = ftell(f); fclose(f);
    sa2v_stg_hdr h;
    CHECK(sa2v_stg_header(hb, got, (uint64_t)fsz, &h) == SA2V_STG_OK, "%s: header", path);
    seed_array();
    w16(G + 0x1746F20u + 0x2C, (uint16_t)h.level);         /* so a level-entry patch for this level finds its slot */
    sa2v_stageload_allow_chunk = (h.flags & SA2V_STG_F_CHUNK) != 0;
    sa2v_stageload_set_pending((int)h.level, dir);
    char name[32]; snprintf(name, sizeof name, "objLandTable%04u", h.level);
    const uint32_t lt = sa2v_dll_export_hook(STATE, G, G_SIZE, DLL_BASE, name);
    CHECK(lt != 0, "%s: install failed: %s", path, sa2v_stageload_error());
    if (!lt) return;
    const uint32_t blk = lt - h.landtable_off, size = h.image_size;
    const int ncol = r16(lt), nvis = r16(lt + 2);
    CHECK(ncol == (int)h.cols && nvis == (int)(int16_t)h.visible, "%s: counts %d/%d vs header %u/%u", path, ncol, nvis, h.cols, h.visible);
    const uint32_t cols = r32(lt + 0x10), tl = r32(lt + 0x1C), tn = r32(lt + 0x18);
    CHECK(in_blk(cols, blk, size), "%s: COLList 0x%x outside", path, cols);
    CHECK(!tl || in_blk(tl, blk, size) || (tl >= DLL_BASE && tl < DLL_BASE + 0x2000000u), "%s: texlist 0x%x", path, tl);
    CHECK(!tn || in_blk(tn, blk, size), "%s: texture name 0x%x", path, tn);
    unsigned objs = 0, bad = 0, gcok = 0;
    static uint32_t stack[1 << 16];
    for (int i = 0; i < ncol && in_blk(cols, blk, size); i++) {
        const uint32_t col = cols + 0x20 * (uint32_t)i;
        uint32_t sp = 0; const uint32_t root = r32(col + 0x10);
        if (root) stack[sp++] = root;
        while (sp && objs < 2000000) {
            const uint32_t o = stack[--sp]; objs++;
            if (!in_blk(o, blk, size - 0x33)) { bad++; continue; }
            const uint32_t at = r32(o + 4), ch = r32(o + 0x2C), sib = r32(o + 0x30);
            if (at && !in_blk(at, blk, size)) bad++;
            if (at && i < nvis && (h.flags & SA2V_STG_F_GC)) {          /* GC model: vertex sets + mesh lists */
                const uint32_t vs = r32(at), op = r32(at + 8), tr = r32(at + 12);
                if ((vs && !in_blk(vs, blk, size)) || (op && !in_blk(op, blk, size)) || (tr && !in_blk(tr, blk, size))) bad++;
                else if (vs) { uint32_t dp = r32(vs + 8); if (dp && !in_blk(dp, blk, size)) bad++; else gcok++; }
            }
            if (ch && sp < (1 << 16)) stack[sp++] = ch;
            if (sib && sp < (1 << 16)) stack[sp++] = sib;
        }
    }
    CHECK(bad == 0, "%s: %u pointers outside the block", path, bad);
    if (h.patch_count) CHECK(r16(0x1746F20u + 0x2C) == (int16_t)h.level, "%s: level entry lost", path);
    printf("%s: level %u flags %u, %u bytes at 0x%x, %d COLs (%d visible), %u objects walked, %u GC models checked, "
           "%u patches, texlist 0x%x\n", dir, h.level, h.flags, size, blk, ncol, nvis, objs, gcok, h.patch_count, tl);
    sa2v_stageload_clear();
    sa2v_stageload_release(STATE);
    sa2v_stageload_allow_chunk = 0;
}

int main(int argc, char **argv) {
    G = calloc(1, G_SIZE);
    if (!G) { printf("no memory\n"); return 1; }
    const char *tmp = getenv("TMPDIR"); char td[256];
    snprintf(td, sizeof td, "%s/sa2v_test_stageload", tmp && *tmp ? tmp : "/tmp"); mkdir(td, 0755);
    test_synthetic(td);
    for (int i = 1; i < argc; i++) test_dir(argv[i]);
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "test_stageload: all passed", fails, fails == 1 ? "" : "s");
    free(G);
    return fails ? 1 : 0;
}
