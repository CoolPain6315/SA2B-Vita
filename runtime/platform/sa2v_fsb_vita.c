/* PS Vita file backend for the VFS: sceIo (paths like "ux0:data/SA2/..."). Compile-checked only (UNVERIFIED on device).
 * Known gaps: SetEndOfFile at a position other than the end is unsupported (sceIo has no ftruncate); mtime is converted
 * from SceDateTime with a plain civil-date formula (UTC assumed). */
#include "sa2v_vfs.h"
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <string.h>

static int err_of(int e) {
    switch ((uint32_t)e) {
    case 0x80010002u: /* SCE_ERROR_ERRNO_ENOENT */ return SA2V_FSB_E_NOENT;
    case 0x80010011u: /* EEXIST */ return SA2V_FSB_E_EXIST;
    case 0x80010014u: /* ENOTDIR */ return SA2V_FSB_E_NOTDIR;
    case 0x80010001u: case 0x8001000Du: case 0x80010015u: /* EPERM, EACCES, EISDIR */ return SA2V_FSB_E_ACCESS;
    default: return SA2V_FSB_E_IO;
    }
}
static int64_t unix_of(const SceDateTime *t) {          /* days_from_civil (Howard Hinnant) */
    int64_t y = t->year, m = t->month, d = t->day;
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = era * 146097 + doe - 719468;
    return days * 86400 + t->hour * 3600 + t->minute * 60 + t->second;
}
static int b_open(void *c, const char *path, int flags, int *fd) {
    (void)c;
    int of = (flags & SA2V_FSB_WR) ? ((flags & SA2V_FSB_RD) ? SCE_O_RDWR : SCE_O_WRONLY) : SCE_O_RDONLY;
    if (flags & SA2V_FSB_CREAT) of |= SCE_O_CREAT;
    if (flags & SA2V_FSB_TRUNC) of |= SCE_O_TRUNC;
    if (flags & SA2V_FSB_EXCL) of |= SCE_O_EXCL;
    SceUID f = sceIoOpen(path, of, 0777);
    if (f < 0) return err_of(f);
    *fd = f;
    return 0;
}
static int32_t b_read(void *c, int fd, void *buf, uint32_t n) { (void)c; int r = sceIoRead(fd, buf, n); return r < 0 ? err_of(r) : r; }
static int32_t b_write(void *c, int fd, const void *buf, uint32_t n) { (void)c; int r = sceIoWrite(fd, buf, n); return r < 0 ? err_of(r) : r; }
static int64_t b_seek(void *c, int fd, int64_t off, int wh) {
    (void)c;
    SceOff r = sceIoLseek(fd, off, wh == 0 ? SCE_SEEK_SET : wh == 1 ? SCE_SEEK_CUR : SCE_SEEK_END);
    return r < 0 ? err_of((int)r) : (int64_t)r;
}
static int64_t b_size(void *c, int fd) {
    (void)c;
    SceOff cur = sceIoLseek(fd, 0, SCE_SEEK_CUR);
    if (cur < 0) return err_of((int)cur);
    SceOff end = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, cur, SCE_SEEK_SET);
    return end < 0 ? err_of((int)end) : (int64_t)end;
}
static int b_truncate(void *c, int fd) {                 /* only "truncate at the end" (a no-op) is possible */
    int64_t cur = b_seek(c, fd, 0, 1), sz = b_size(c, fd);
    return cur == sz ? 0 : SA2V_FSB_E_UNSUPPORTED;
}
static int b_flush(void *c, int fd) { (void)c; return sceIoSyncByFd(fd, 0) < 0 ? SA2V_FSB_E_IO : 0; }
static int b_close(void *c, int fd) { (void)c; return sceIoClose(fd) < 0 ? SA2V_FSB_E_IO : 0; }
static int b_stat(void *c, const char *path, sa2v_fsb_stat *st) {
    (void)c; SceIoStat s;
    int r = sceIoGetstat(path, &s);
    if (r < 0) return err_of(r);
    st->size = (int64_t)s.st_size; st->mtime_unix = unix_of(&s.st_mtime); st->is_dir = SCE_S_ISDIR(s.st_mode) ? 1 : 0;
    return 0;
}
static int b_mkdir(void *c, const char *path) { (void)c; int r = sceIoMkdir(path, 0777); return r < 0 ? err_of(r) : 0; }
static int b_unlink(void *c, const char *path) { (void)c; int r = sceIoRemove(path); return r < 0 ? err_of(r) : 0; }
static int b_rename(void *c, const char *a, const char *b) { (void)c; int r = sceIoRename(a, b); return r < 0 ? err_of(r) : 0; }
static int b_list(void *c, const char *dir, sa2v_fsb_list_cb cb, void *cookie) {
    (void)c;
    SceUID d = sceIoDopen(dir);
    if (d < 0) return err_of(d);
    SceIoDirent de;
    for (;;) {
        memset(&de, 0, sizeof de);
        int r = sceIoDread(d, &de);
        if (r <= 0) break;
        if (!strcmp(de.d_name, ".") || !strcmp(de.d_name, "..")) continue;
        if (cb(cookie, de.d_name, SCE_S_ISDIR(de.d_stat.st_mode) ? 1 : 0, (int64_t)de.d_stat.st_size, unix_of(&de.d_stat.st_mtime))) break;
    }
    sceIoDclose(d);
    return 0;
}
const sa2v_fsb sa2v_fsb_vita = { NULL, b_open, b_read, b_write, b_seek, b_size, b_truncate, b_flush, b_close,
                                 b_stat, b_mkdir, b_unlink, b_rename, b_list };
