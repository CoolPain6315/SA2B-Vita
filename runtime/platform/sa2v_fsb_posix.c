/* Host (Mac/Linux) file backend for the VFS: POSIX open/read/write/stat/readdir. Not for the Vita build.
 * Used by the host tests; the Vita uses platform/sa2v_fsb_vita.c (sceIo). */
#include "sa2v_vfs.h"
#include <dirent.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int err_of(int e) {
    switch (e) {
    case ENOENT: return SA2V_FSB_E_NOENT;
    case EEXIST: return SA2V_FSB_E_EXIST;
    case ENOTDIR: return SA2V_FSB_E_NOTDIR;
    case EACCES: case EPERM: case EROFS: case EISDIR: return SA2V_FSB_E_ACCESS;
    default: return SA2V_FSB_E_IO;
    }
}
static int b_open(void *c, const char *path, int flags, int *fd) {
    (void)c;
    int of = (flags & SA2V_FSB_WR) ? ((flags & SA2V_FSB_RD) ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (flags & SA2V_FSB_CREAT) of |= O_CREAT;
    if (flags & SA2V_FSB_TRUNC) of |= O_TRUNC;
    if (flags & SA2V_FSB_EXCL) of |= O_EXCL;
    int f = open(path, of, 0666);
    if (f < 0) return err_of(errno);
    *fd = f;
    return 0;
}
/* SA2V_READ_DELAY_US=N (host tests only): every read also sleeps N us, like a slow memory card, so waits on in-flight reads
 * (the CRI stop-and-wait, work/livelock2/RESULT.md) actually happen on the host */
static int32_t b_read(void *c, int fd, void *buf, uint32_t n) {
    (void)c;
    static int delay_us = -1;
    if (delay_us < 0) { const char *e = getenv("SA2V_READ_DELAY_US"); delay_us = e ? atoi(e) : 0; }
    if (delay_us > 0) usleep((useconds_t)delay_us);
    ssize_t r = read(fd, buf, n); return r < 0 ? err_of(errno) : (int32_t)r;
}
static int32_t b_write(void *c, int fd, const void *buf, uint32_t n) { (void)c; ssize_t r = write(fd, buf, n); return r < 0 ? err_of(errno) : (int32_t)r; }
static int64_t b_seek(void *c, int fd, int64_t off, int wh) {
    (void)c;
    off_t r = lseek(fd, (off_t)off, wh == 0 ? SEEK_SET : wh == 1 ? SEEK_CUR : SEEK_END);
    return r < 0 ? err_of(errno) : (int64_t)r;
}
static int64_t b_size(void *c, int fd) { (void)c; struct stat sb; return fstat(fd, &sb) ? err_of(errno) : (int64_t)sb.st_size; }
static int b_truncate(void *c, int fd) { (void)c; off_t p = lseek(fd, 0, SEEK_CUR); return p < 0 || ftruncate(fd, p) ? err_of(errno) : 0; }
static int b_flush(void *c, int fd) { (void)c; return fsync(fd) ? err_of(errno) : 0; }
static int b_close(void *c, int fd) { (void)c; return close(fd) ? err_of(errno) : 0; }
static int b_stat(void *c, const char *path, sa2v_fsb_stat *st) {
    (void)c; struct stat sb;
    if (stat(path, &sb)) return err_of(errno);
    st->size = (int64_t)sb.st_size; st->mtime_unix = (int64_t)sb.st_mtime; st->is_dir = S_ISDIR(sb.st_mode) ? 1 : 0;
    return 0;
}
static int b_mkdir(void *c, const char *path) { (void)c; return mkdir(path, 0777) ? err_of(errno) : 0; }
static int b_unlink(void *c, const char *path) { (void)c; return unlink(path) ? err_of(errno) : 0; }
static int b_rename(void *c, const char *a, const char *b) { (void)c; return rename(a, b) ? err_of(errno) : 0; }
static int b_list(void *c, const char *dir, sa2v_fsb_list_cb cb, void *cookie) {
    (void)c;
    DIR *d = opendir(dir);
    if (!d) return err_of(errno);
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char path[1024]; sa2v_fsb_stat st;
        size_t dl = strlen(dir), nl = strlen(de->d_name);
        if (dl + nl + 2 > sizeof path) continue;
        memcpy(path, dir, dl); path[dl] = '/'; memcpy(path + dl + 1, de->d_name, nl + 1);
        if (b_stat(NULL, path, &st)) continue;
        if (cb(cookie, de->d_name, st.is_dir, st.size, st.mtime_unix)) break;
    }
    closedir(d);
    return 0;
}
const sa2v_fsb sa2v_fsb_posix = { NULL, b_open, b_read, b_write, b_seek, b_size, b_truncate, b_flush, b_close,
                                  b_stat, b_mkdir, b_unlink, b_rename, b_list };
