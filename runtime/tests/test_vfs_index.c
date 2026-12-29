/* Host driver for the persisted game tree index (runtime/files/sa2v_vfs.c, pt1204 boot fix). One process = one boot:
 *   test_vfs_index ROOT/game MODE REL...   (MODE = run.cfg vfs_index_refresh) waits for the index thread, then resolves each REL in the game layer
 * and prints "REL found|missing". VFSINDEX lines go to stdout. Driven by runtime/tests/test_vfs_index.sh (the scenarios + checks). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "sa2v_vfs.h"
extern int sa2v_vfs_index_start(sa2v_vfs *v, int depth, int persist, int prio);
extern volatile int sa2v_vfs_index_busy;
extern int sa2v_vfs_index_refresh;
void sa2v_files_log(const char *line) { printf("%s\n", line); fflush(stdout); }
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    sa2v_vfs_index_refresh = atoi(argv[2]);
    static sa2v_vfs v; sa2v_vfs_init(&v, &sa2v_fsb_posix, "C:\\SA2", argv[1], "/nonexistent-save");
    if (sa2v_vfs_index_start(&v, 4, 1, 0) != 1) { printf("index not started\n"); return 1; }
    for (int i = 0; i < 2000 && sa2v_vfs_index_busy; i++) usleep(2000);
    for (int i = 3; i < argc; i++) {
        char host[1024]; sa2v_fsb_stat st;
        const int r = sa2v_vfs_resolve_in(&v, SA2V_LAYER_GAME, argv[i], host, sizeof host, &st);
        printf("%s %s\n", argv[i], r == SA2V_VFS_OK ? "found" : "missing");
        uint32_t err; const int sl = r == SA2V_VFS_OK && !st.is_dir ? sa2v_vfs_open(&v, argv[i], 0x80000000u, 3u, &err) : -1;
        if (sl >= 0) { printf("%s open size %lld\n", argv[i], (long long)v.files[sl].size); sa2v_vfs_close_slot(&v, sl); }
    }
    return 0;
}
