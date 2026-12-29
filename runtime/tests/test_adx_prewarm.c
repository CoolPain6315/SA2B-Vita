/* host test of RG5 music_early's VFS part (sa2v_vfs_adx_prewarm): prewarm keeps the descriptor, the game's later open of the same .adx reuses it
 * (no backend open), a second prewarm is a no-op, non-.adx / missing files and adx_keep=0 are refused. Usage: test_adx_prewarm <scratch dir> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "sa2v_vfs.h"
void sa2v_files_log(const char *line) { (void)line; }
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static sa2v_fsb be; static int opens;
static int c_open(void *ctx, const char *p, int fl, int *fd) { opens++; return sa2v_fsb_posix.open(ctx, p, fl, fd); }
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    char d[600], f[700];
    snprintf(d, sizeof d, "%s/game", argv[1]); mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/game/resource", argv[1]); mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/game/resource/gd_PC", argv[1]); mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/game/resource/gd_PC/ADX", argv[1]); mkdir(d, 0755);
    snprintf(f, sizeof f, "%s/MP_test_song.ADX", d); FILE *fp = fopen(f, "wb"); for (int i = 0; i < 100000; i++) fputc(i & 0xFF, fp); fclose(fp);
    snprintf(f, sizeof f, "%s/notmusic.bin", d); fp = fopen(f, "wb"); fputs("x", fp); fclose(fp);
    be = sa2v_fsb_posix; be.open = c_open;
    snprintf(d, sizeof d, "%s/game", argv[1]);
    static sa2v_vfs v; sa2v_vfs_init(&v, &be, "C:\\SA2", d, "/nonexistent-save");
    char rel[512];
    CHECK(sa2v_vfs_normalize(&v, "resource\\gd_PC\\ADX\\MP_test_song.ADX", rel, sizeof rel) == SA2V_VFS_OK, "normalize");
    const uint32_t kept0 = sa2v_vfs_keep_stats.kept, reused0 = sa2v_vfs_keep_stats.reused;
    opens = 0;
    CHECK(sa2v_vfs_adx_prewarm(&v, rel, 65536) == 1, "prewarm kept");
    CHECK(opens == 1 && sa2v_vfs_keep_stats.kept == kept0 + 1, "one backend open, one kept (%d)", opens);
    CHECK(sa2v_vfs_adx_prewarm(&v, rel, 65536) == 0, "second prewarm: already kept");
    uint32_t err = 0;
    const int slot = sa2v_vfs_open(&v, rel, 0x80000000u, 3, &err);   /* the game: GENERIC_READ, OPEN_EXISTING */
    CHECK(slot >= 0 && opens == 1 && sa2v_vfs_keep_stats.reused == reused0 + 1, "game open reuses the kept descriptor (opens %d slot %d)", opens, slot);
    {   /* the reused descriptor reads from the start (os_pos -1 makes the first read seek) */
        uint8_t b[8] = {0};
        sa2v_vfs_file *fl = &v.files[slot];
        CHECK(fl->pos == 0 && fl->os_pos == -1, "reused slot: pos 0, os_pos unknown (%lld %lld)", (long long)fl->pos, (long long)fl->os_pos);
        CHECK(sa2v_vfs_sync_pos(&v, fl) == 0, "sync");
        const int32_t n = be.read(be.ctx, fl->fd, b, 8);
        CHECK(n == 8 && b[0] == 0 && b[1] == 1 && b[7] == 7, "first bytes after reuse: %d %u %u", n, b[0], b[1]);
    }
    sa2v_vfs_close_slot(&v, slot);
    CHECK(sa2v_vfs_normalize(&v, "resource\\gd_PC\\ADX\\notmusic.bin", rel, sizeof rel) == SA2V_VFS_OK && sa2v_vfs_adx_prewarm(&v, rel, 10) == -2, "non-adx refused");
    CHECK(sa2v_vfs_normalize(&v, "resource\\gd_PC\\ADX\\missing.adx", rel, sizeof rel) == SA2V_VFS_OK && sa2v_vfs_adx_prewarm(&v, rel, 10) == -2, "missing refused");
    sa2v_vfs_adx_keep = 0;
    CHECK(sa2v_vfs_adx_prewarm(&v, rel, 10) == -1, "adx_keep=0 refused");
    printf("test_adx_prewarm: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
