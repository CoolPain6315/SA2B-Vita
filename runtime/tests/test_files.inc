/* File-layer tests (included into test_runtime.c). The same scenario runs on two backends:
 *  - a tiny CASE-SENSITIVE in-memory file system (so the case folding is really exercised, whatever the Mac's disk does),
 *  - the real POSIX backend on a temporary directory. */
#include "sa2v_vfs.h"
#include <dirent.h>
#include <ftw.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---------------------------------------------------------------- in-memory backend */
#define MF_N 128
typedef struct { char path[256]; int used, dir; uint8_t *d; int64_t size; } mf_t;
typedef struct { int used, idx, rd, wr; int64_t pos; } mfd_t;
static mf_t g_mf[MF_N];
static mfd_t g_mfd[160];
static int g_mf_opens;
static void mf_reset(void) {
    for (int i = 0; i < MF_N; i++) { free(g_mf[i].d); }
    memset(g_mf, 0, sizeof g_mf); memset(g_mfd, 0, sizeof g_mfd); g_mf_opens = 0;
    strcpy(g_mf[0].path, "/"); g_mf[0].used = 1; g_mf[0].dir = 1;
}
static int mf_find(const char *p) { for (int i = 0; i < MF_N; i++) if (g_mf[i].used && !strcmp(g_mf[i].path, p)) return i; return -1; }
static int mf_parent_ok(const char *p) {
    char b[256]; strcpy(b, p); char *s = strrchr(b, '/');
    if (!s) return 0;
    if (s == b) return 1;
    *s = 0; int i = mf_find(b); return i >= 0 && g_mf[i].dir;
}
static int mf_new(const char *p, int dir) {
    if (!mf_parent_ok(p)) return SA2V_FSB_E_NOENT;
    for (int i = 0; i < MF_N; i++) if (!g_mf[i].used) { memset(&g_mf[i], 0, sizeof g_mf[i]); strcpy(g_mf[i].path, p); g_mf[i].used = 1; g_mf[i].dir = dir; return i; }
    return SA2V_FSB_E_IO;
}
static int mf_open(void *c, const char *p, int fl, int *fd) {
    (void)c; int i = mf_find(p);
    if (i < 0) { if (!(fl & SA2V_FSB_CREAT)) return SA2V_FSB_E_NOENT; i = mf_new(p, 0); if (i < 0) return i; }
    else if (g_mf[i].dir) return SA2V_FSB_E_ACCESS;
    else if ((fl & SA2V_FSB_CREAT) && (fl & SA2V_FSB_EXCL)) return SA2V_FSB_E_EXIST;
    if (fl & SA2V_FSB_TRUNC) g_mf[i].size = 0;
    for (int k = 0; k < 160; k++) if (!g_mfd[k].used) { g_mfd[k] = (mfd_t){1, i, (fl & SA2V_FSB_RD) != 0 || !(fl & SA2V_FSB_WR), (fl & SA2V_FSB_WR) != 0, 0}; *fd = k; g_mf_opens++; return 0; }
    return SA2V_FSB_E_IO;
}
static int32_t mf_read(void *c, int fd, void *b, uint32_t n) {
    (void)c; mfd_t *f = &g_mfd[fd]; mf_t *m = &g_mf[f->idx];
    int64_t left = m->size - f->pos; if (left < 0) left = 0;
    uint32_t k = n < left ? n : (uint32_t)left;
    if (k) memcpy(b, m->d + f->pos, k);
    f->pos += k; return (int32_t)k;
}
static int32_t mf_write(void *c, int fd, const void *b, uint32_t n) {
    (void)c; mfd_t *f = &g_mfd[fd]; mf_t *m = &g_mf[f->idx];
    if (!f->wr) return SA2V_FSB_E_ACCESS;
    int64_t end = f->pos + n;
    if (end > m->size) { m->d = realloc(m->d, (size_t)end); if (f->pos > m->size) memset(m->d + m->size, 0, (size_t)(f->pos - m->size)); m->size = end; }
    memcpy(m->d + f->pos, b, n); f->pos = end; return (int32_t)n;
}
static int64_t mf_seek(void *c, int fd, int64_t off, int wh) {
    (void)c; mfd_t *f = &g_mfd[fd];
    int64_t np = (wh == 0 ? 0 : wh == 1 ? f->pos : g_mf[f->idx].size) + off;
    if (np < 0) return SA2V_FSB_E_IO;
    f->pos = np; return np;
}
static int64_t mf_size(void *c, int fd) { (void)c; return g_mf[g_mfd[fd].idx].size; }
static int mf_trunc(void *c, int fd) { (void)c; g_mf[g_mfd[fd].idx].size = g_mfd[fd].pos; return 0; }
static int mf_flush(void *c, int fd) { (void)c; (void)fd; return 0; }
static int mf_close(void *c, int fd) { (void)c; g_mfd[fd].used = 0; return 0; }
static int mf_stat(void *c, const char *p, sa2v_fsb_stat *st) {
    (void)c; int i = mf_find(p); if (i < 0) return SA2V_FSB_E_NOENT;
    st->size = g_mf[i].size; st->mtime_unix = 1700000000; st->is_dir = (uint8_t)g_mf[i].dir; return 0;
}
static int mf_mkdir(void *c, const char *p) { (void)c; if (mf_find(p) >= 0) return SA2V_FSB_E_EXIST; int i = mf_new(p, 1); return i < 0 ? i : 0; }
static int mf_unlink(void *c, const char *p) { (void)c; int i = mf_find(p); if (i < 0) return SA2V_FSB_E_NOENT; free(g_mf[i].d); memset(&g_mf[i], 0, sizeof g_mf[i]); return 0; }
static int mf_rename(void *c, const char *a, const char *b) { (void)c; int i = mf_find(a); if (i < 0) return SA2V_FSB_E_NOENT; if (!mf_parent_ok(b)) return SA2V_FSB_E_NOENT; strcpy(g_mf[i].path, b); return 0; }
static int mf_list(void *c, const char *dir, sa2v_fsb_list_cb cb, void *ck) {
    (void)c; int d = mf_find(dir); if (d < 0 || !g_mf[d].dir) return SA2V_FSB_E_NOENT;
    size_t dl = strlen(dir); if (dl == 1) dl = 0;
    for (int i = 1; i < MF_N; i++) {
        if (!g_mf[i].used || strncmp(g_mf[i].path, dir, dl) || g_mf[i].path[dl] != '/' || strchr(g_mf[i].path + dl + 1, '/')) continue;
        if (cb(ck, g_mf[i].path + dl + 1, g_mf[i].dir, g_mf[i].size, 1700000000)) break;
    }
    return 0;
}
static const sa2v_fsb g_memfs = { NULL, mf_open, mf_read, mf_write, mf_seek, mf_size, mf_trunc, mf_flush, mf_close, mf_stat, mf_mkdir, mf_unlink, mf_rename, mf_list };

/* ---------------------------------------------------------------- scenario helpers */
static sa2v_vfs g_vfs;
#define PSTR(i) (SCRATCH + 0x2000 + 0x200 * (i))
static uint32_t gstr(int slot, const char *s) { put_str(PSTR(slot), s); return PSTR(slot); }
static uint32_t cfa(const char *path, uint32_t access, uint32_t disp) { return K32("CreateFileA", gstr(0, path), access, 3, 0, disp, 0x80, 0); }
#define RD 0x80000000u
#define WR 0x40000000u
#define BAD_H 0xFFFFFFFFu
enum { CNEW = 1, CALWAYS = 2, OEXIST = 3, OALWAYS = 4, TRUNCX = 5 };

static void host_put(const sa2v_fsb *be, const char *path, const char *data) {
    int fd; if (be->open(be->ctx, path, SA2V_FSB_WR | SA2V_FSB_CREAT | SA2V_FSB_TRUNC, &fd)) { g_fail++; printf("  populate failed: %s\n", path); return; }
    be->write(be->ctx, fd, data, (uint32_t)strlen(data)); be->close(be->ctx, fd);
}
static int host_slurp(const sa2v_fsb *be, const char *path, char *out, int cap) {
    int fd; if (be->open(be->ctx, path, SA2V_FSB_RD, &fd)) return -1;
    int32_t n = be->read(be->ctx, fd, out, (uint32_t)cap - 1); be->close(be->ctx, fd);
    if (n < 0) return -1;
    out[n] = 0; return n;
}
static uint32_t tree_sum(const sa2v_fsb *be, const char *dir);
typedef struct { const sa2v_fsb *be; const char *dir; uint32_t sum; } sum_t;
static int sum_cb(void *ck, const char *name, int is_dir, int64_t size, int64_t mt) {
    sum_t *s = ck; (void)mt; char p[512]; snprintf(p, sizeof p, "%s/%s", s->dir, name);
    for (const char *q = name; *q; q++) s->sum = s->sum * 31 + (uint8_t)*q;
    s->sum = s->sum * 31 + (uint32_t)size;
    if (is_dir) s->sum += tree_sum(s->be, p);
    else { char b[256]; int n = host_slurp(s->be, p, b, sizeof b); for (int i = 0; i < n; i++) s->sum = s->sum * 31 + (uint8_t)b[i]; }
    return 0;
}
static uint32_t tree_sum(const sa2v_fsb *be, const char *dir) { sum_t s = { be, dir, 7 }; be->list(be->ctx, dir, sum_cb, &s); return s.sum; }

static void test_vfs_normalize(void) {
    printf("files: lexical path normalisation\n");
    sa2v_vfs v; sa2v_vfs_init(&v, &g_memfs, "C:\\SA2", "/g", "/s");
    static const struct { const char *in; int st; const char *rel; } T[] = {
        {"C:\\SA2\\Resource\\gd_PC\\x.bin", SA2V_VFS_OK, "Resource/gd_PC/x.bin"},
        {"c:/sa2/config/../Config/UserConfig.cfg", SA2V_VFS_OK, "Config/UserConfig.cfg"},
        {".\\Config\\a.cfg", SA2V_VFS_OK, "Config/a.cfg"}, {"Config\\a.cfg", SA2V_VFS_OK, "Config/a.cfg"},
        {"C:\\SA2", SA2V_VFS_OK, ""}, {"C:\\SA2\\", SA2V_VFS_OK, ""}, {"C:\\SA2\\\\a\\\\b", SA2V_VFS_OK, "a/b"},
        {"\\\\?\\C:\\SA2\\x\\y.dat", SA2V_VFS_OK, "x/y.dat"}, {"C:\\SA2\\file.txt.", SA2V_VFS_OK, "file.txt"},
        {"a\\b\\..\\c", SA2V_VFS_OK, "a/c"}, {"\\SA2\\data", SA2V_VFS_OK, "data"},
        {"C:\\SA2\\..\\x", SA2V_VFS_ESCAPE, ""}, {"D:\\x", SA2V_VFS_ESCAPE, ""}, {"\\\\server\\share\\x", SA2V_VFS_ESCAPE, ""},
        {"C:\\Windows\\win.ini", SA2V_VFS_ESCAPE, ""}, {"..\\x", SA2V_VFS_ESCAPE, ""}, {"\\Windows", SA2V_VFS_ESCAPE, ""},
        {"a\\..\\..\\b", SA2V_VFS_ESCAPE, ""}, {"C:\\SA2\\a\\..\\..\\..\\etc\\passwd", SA2V_VFS_ESCAPE, ""},
        {"C:\\", SA2V_VFS_ESCAPE, ""}, {"C:\\SA2x\\a", SA2V_VFS_ESCAPE, ""},
        {"CON", SA2V_VFS_BAD, ""}, {"C:\\SA2\\a|b", SA2V_VFS_BAD, ""}, {"a*b", SA2V_VFS_BAD, ""}, {"a?b", SA2V_VFS_BAD, ""},
        {"C:\\SA2\\nul.txt", SA2V_VFS_BAD, ""}, {"", SA2V_VFS_BAD, ""}, {"C:\\SA2\\...", SA2V_VFS_BAD, ""},
    };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        char rel[256]; int st = sa2v_vfs_normalize(&v, T[i].in, rel, sizeof rel);
        if (st != T[i].st || (st == SA2V_VFS_OK && strcmp(rel, T[i].rel))) printf("  case '%s' -> %s '%s'\n", T[i].in, sa2v_vfs_status_name(st), rel);
        CHECK_EQ(st, T[i].st);
        if (st == SA2V_VFS_OK) CHECK(strcmp(rel, T[i].rel) == 0);
    }
    char small[8];
    CHECK_EQ(sa2v_vfs_normalize(&v, "C:\\SA2\\averyveryverylongname", small, sizeof small), SA2V_VFS_TOO_LONG);
}

static void files_scenario(const sa2v_fsb *be, const char *G, const char *Sv, int case_sensitive, const char *label) {
    printf("files: scenario on %s\n", label);
    char p[512], buf[256];
    setup();
    sa2v_vfs_init(&g_vfs, be, "C:\\SA2", G, Sv);
    sa2v_vfs_attach(&g_vfs, &g_rt);
    /* the "installation" */
    be->mkdir(be->ctx, G);
#define GP(rest) (snprintf(p, sizeof p, "%s/%s", G, rest), p)
    be->mkdir(be->ctx, GP("Resource")); be->mkdir(be->ctx, GP("Resource/gd_PC")); be->mkdir(be->ctx, GP("Resource/gd_PC/PRS"));
    be->mkdir(be->ctx, GP("Resource/gd_PC/SAVEDATA")); be->mkdir(be->ctx, GP("Config")); be->mkdir(be->ctx, GP("Empty"));
    host_put(be, GP("Resource/gd_PC/PRS/AL_ENTRANCE_TEX.PRS"), "PRS0123456789ABCDEF");        /* 19 bytes */
    host_put(be, GP("Resource/gd_PC/PRS/b.prs"), "game-b");
    host_put(be, GP("Resource/gd_PC/PRS/A.PRS"), "A");
    host_put(be, GP("Resource/gd_PC/PRS/readme.txt"), "txt");
    host_put(be, GP("Config/UserConfig.cfg"), "cfg-v1");
    host_put(be, GP("Resource/gd_PC/SAVEDATA/SONIC2B__S00"), "old-save");
    if (case_sensitive) {
        be->mkdir(be->ctx, GP("Dup")); host_put(be, GP("Dup/Name.txt"), "1"); host_put(be, GP("Dup/NAME.txt"), "2");
    }
    const uint32_t before = tree_sum(be, G);

    /* --- read through the Win32 API, mixed-case guest path against the installation's spelling */
    uint32_t h = cfa("C:\\SA2\\resource\\GD_PC\\prs\\al_entrance_tex.prs", RD, OEXIST);
    CHECK(h != BAD_H);
    CHECK_EQ(K32("GetFileType", h), 1);
    CHECK_EQ(K32("GetFileSize", h, 0), 19);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 6, SCRATCH + 0x180, 0), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 6);
    CHECK(memcmp(g_mem + SCRATCH + 0x100, "PRS012", 6) == 0);
    CHECK_EQ(K32("SetFilePointer", h, (uint32_t)-4, 0, 2 /*END*/), 15);
    K32("ReadFile", h, SCRATCH + 0x100, 100, SCRATCH + 0x180, 0);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 4);                         /* short read at the end */
    CHECK(memcmp(g_mem + SCRATCH + 0x100, "CDEF", 4) == 0);
    K32("ReadFile", h, SCRATCH + 0x100, 10, SCRATCH + 0x180, 0);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 0);                         /* at EOF: success, 0 bytes */
    CHECK_EQ(K32("SetFilePointer", h, 3, 0, 0 /*BEGIN*/), 3);
    CHECK_EQ(K32("SetFilePointer", h, 2, 0, 1 /*CURRENT*/), 5);
    CHECK_EQ(K32("SetFilePointer", h, (uint32_t)-100, 0, 0), 0xFFFFFFFFu);  /* before the start */
    CHECK_EQ(K32("GetLastError"), 131);
    sa2v_wr32(&g_rt, SCRATCH + 0x1C0, 0);                                    /* 64-bit offsets: high dword by pointer */
    CHECK_EQ(K32("SetFilePointer", h, 7, SCRATCH + 0x1C0, 0), 7);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1C0), 0);
    CHECK_EQ(K32("WriteFile", h, SCRATCH + 0x100, 1, SCRATCH + 0x180, 0), 0);  /* a read handle cannot write */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_ACCESS_DENIED);
    CHECK_EQ(K32("CloseHandle", h), 1);
    CHECK_EQ(K32("GetFileSize", h, 0), 0xFFFFFFFFu);                         /* closed */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_HANDLE);
    CHECK_EQ(K32("ReadFile", 0x1234, SCRATCH + 0x100, 1, 0, 0), 0);

    /* --- failures and their error codes */
    CHECK_EQ(cfa("C:\\SA2\\Config\\nope.cfg", RD, OEXIST), BAD_H);       CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND);
    CHECK_EQ(cfa("C:\\SA2\\NoDir\\nope.cfg", RD, OEXIST), BAD_H);        CHECK_EQ(K32("GetLastError"), SA2V_ERR_PATH_NOT_FOUND);
    CHECK_EQ(cfa("C:\\SA2\\Config\\UserConfig.cfg", WR, CNEW), BAD_H);   CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_EXISTS);
    CHECK_EQ(cfa("C:\\SA2\\Config", RD, OEXIST), BAD_H);                 CHECK_EQ(K32("GetLastError"), SA2V_ERR_ACCESS_DENIED);   /* a directory */
    CHECK_EQ(cfa("C:\\SA2\\Config\\a|b", RD, OEXIST), BAD_H);            CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_NAME);
    CHECK_EQ(cfa("C:\\SA2\\Config\\x", RD, 9), BAD_H);                   CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_PARAMETER);
    CHECK_EQ(cfa("C:\\SA2\\Config\\nope.cfg", WR, TRUNCX), BAD_H);       CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND);
    if (case_sensitive) {
        h = cfa("C:\\SA2\\Dup\\Name.txt", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h); /* prime exact spelling */
        CHECK_EQ(cfa("C:\\SA2\\dup\\name.txt", RD, OEXIST), BAD_H);      CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_NAME);   /* two file spellings: ambiguous */
        CHECK_EQ(g_vfs.st.ambiguous, 1);
        h = cfa("C:\\SA2\\dup\\Name.txt", RD, OEXIST);                   CHECK(h != BAD_H); K32("CloseHandle", h);              /* exact spelling is fine */
    }

    /* --- writing: copy-up of a game file, then the save root wins; the installation is never touched */
    h = cfa("C:\\SA2\\config\\userconfig.cfg", RD | WR, OEXIST);
    CHECK(h != BAD_H);
    put_str(SCRATCH + 0x300, "NEW!");
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 2), 6);
    CHECK_EQ(K32("WriteFile", h, SCRATCH + 0x300, 4, SCRATCH + 0x180, 0), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 4);
    CHECK_EQ(K32("FlushFileBuffers", h), 1);
    CHECK_EQ(K32("GetFileSize", h, 0), 10);
    K32("CloseHandle", h);
    CHECK_EQ(g_vfs.st.copyups, 1);
    CHECK_EQ(host_slurp(be, GP("Config/UserConfig.cfg"), buf, sizeof buf), 6); CHECK(!strcmp(buf, "cfg-v1"));      /* installation unchanged */
    snprintf(p, sizeof p, "%s/Config/UserConfig.cfg", Sv);
    CHECK_EQ(host_slurp(be, p, buf, sizeof buf), 10); CHECK(!strcmp(buf, "cfg-v1NEW!"));                           /* copy in the save root, game's spelling */
    h = cfa("C:\\SA2\\Config\\UserConfig.cfg", RD, OEXIST);
    CHECK_EQ(K32("GetFileSize", h, 0), 10);                                                                         /* reads see the save root first */
    K32("CloseHandle", h);
    /* create a new save: parent dirs come out in the installation's spelling */
    h = cfa("C:\\SA2\\resource\\gd_pc\\savedata\\SONIC2B__S01", WR, CALWAYS);
    CHECK(h != BAD_H); CHECK_EQ(K32("GetLastError"), 0);
    put_str(SCRATCH + 0x300, "save-data-01");
    K32("WriteFile", h, SCRATCH + 0x300, 12, SCRATCH + 0x180, 0);
    K32("CloseHandle", h);
    snprintf(p, sizeof p, "%s/Resource/gd_PC/SAVEDATA/SONIC2B__S01", Sv);
    CHECK_EQ(host_slurp(be, p, buf, sizeof buf), 12);
    h = cfa("C:\\SA2\\Resource\\gd_PC\\SAVEDATA\\SONIC2B__S01", RD | WR, CALWAYS);          /* exists: truncated, ALREADY_EXISTS reported */
    CHECK(h != BAD_H); CHECK_EQ(K32("GetLastError"), SA2V_ERR_ALREADY_EXISTS); CHECK_EQ(K32("GetFileSize", h, 0), 0);
    K32("CloseHandle", h);
    h = cfa("C:\\SA2\\Resource\\gd_PC\\SAVEDATA\\SONIC2B__S00", WR, TRUNCX);               /* game-only file truncated: fresh in the save root */
    CHECK(h != BAD_H); CHECK_EQ(K32("GetFileSize", h, 0), 0); K32("CloseHandle", h);
    CHECK_EQ(g_vfs.st.copyups, 1);                                                          /* no copy for a truncating open */
    h = cfa("C:\\SA2\\Config\\brandnew.cfg", RD, OALWAYS);                                  /* OPEN_ALWAYS with read access still creates */
    CHECK(h != BAD_H); CHECK_EQ(K32("WriteFile", h, SCRATCH + 0x300, 1, SCRATCH + 0x180, 0), 0); K32("CloseHandle", h);
    snprintf(p, sizeof p, "%s/Config/brandnew.cfg", Sv);
    CHECK(host_slurp(be, p, buf, sizeof buf) == 0);

    /* --- SetEndOfFile */
    h = cfa("C:\\SA2\\Config\\tmp.dat", RD | WR, CALWAYS);
    put_str(SCRATCH + 0x300, "0123456789");
    K32("WriteFile", h, SCRATCH + 0x300, 10, SCRATCH + 0x180, 0);
    K32("SetFilePointer", h, 4, 0, 0);
    CHECK_EQ(K32("SetEndOfFile", h), 1);
    CHECK_EQ(K32("GetFileSize", h, 0), 4);
    K32("CloseHandle", h);

    /* --- attributes, existence, directories, delete, move */
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\resource\\gd_pc")), 0x10);
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Config\\UserConfig.cfg")), 0x20);
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Config\\none")), 0xFFFFFFFFu);
    CHECK_EQ(CALL("shlwapi.dll", "PathFileExistsA", gstr(0, "C:\\SA2\\Config")), 1);
    CHECK_EQ(CALL("shlwapi.dll", "PathFileExistsA", gstr(0, "C:\\SA2\\config\\USERCONFIG.CFG")), 1);
    CHECK_EQ(CALL("shlwapi.dll", "PathFileExistsA", gstr(0, "C:\\SA2\\Config\\none")), 0);
    CHECK_EQ(K32("CreateDirectoryA", gstr(0, "C:\\SA2\\Config\\Sub"), 0), 1);
    CHECK_EQ(K32("CreateDirectoryA", gstr(0, "C:\\SA2\\config\\sub"), 0), 0); CHECK_EQ(K32("GetLastError"), SA2V_ERR_ALREADY_EXISTS);
    CHECK_EQ(K32("CreateDirectoryA", gstr(0, "C:\\SA2\\Config"), 0), 0);       CHECK_EQ(K32("GetLastError"), SA2V_ERR_ALREADY_EXISTS);   /* a game directory */
    CHECK_EQ(K32("CreateDirectoryA", gstr(0, "C:\\SA2\\No\\Where"), 0), 0);    CHECK_EQ(K32("GetLastError"), SA2V_ERR_PATH_NOT_FOUND);
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Config\\Sub")), 0x10);
    h = cfa("C:\\SA2\\Config\\sub\\inner.bin", WR, CNEW); CHECK(h != BAD_H); K32("CloseHandle", h);
    CHECK_EQ(K32("MoveFileA", gstr(0, "C:\\SA2\\Config\\sub\\inner.bin"), gstr(1, "C:\\SA2\\Config\\moved.bin")), 1);
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Config\\sub\\inner.bin")), 0xFFFFFFFFu);
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Config\\moved.bin")), 0x20);
    CHECK_EQ(K32("MoveFileA", gstr(0, "C:\\SA2\\Config\\moved.bin"), gstr(1, "C:\\SA2\\Config\\tmp.dat")), 0); CHECK_EQ(K32("GetLastError"), SA2V_ERR_ALREADY_EXISTS);
    CHECK_EQ(K32("MoveFileA", gstr(0, "C:\\SA2\\Config\\none"), gstr(1, "C:\\SA2\\Config\\x")), 0); CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND);
    CHECK_EQ(K32("MoveFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\readme.txt"), gstr(1, "C:\\SA2\\Config\\readme2.txt")), 1);   /* game file: copied */
    CHECK_EQ(K32("GetFileAttributesA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\readme.txt")), 0x20);
    CHECK_EQ(K32("DeleteFileA", gstr(0, "C:\\SA2\\Config\\moved.bin")), 1);
    CHECK_EQ(K32("DeleteFileA", gstr(0, "C:\\SA2\\Config\\moved.bin")), 0);  CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND);
    CHECK_EQ(K32("DeleteFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\A.PRS")), 0); CHECK_EQ(K32("GetLastError"), SA2V_ERR_ACCESS_DENIED);   /* installation is read-only */
    CHECK_EQ(K32("DeleteFileA", gstr(0, "C:\\SA2\\Config\\Sub")), 0);        CHECK_EQ(K32("GetLastError"), SA2V_ERR_ACCESS_DENIED);   /* not a file */

    /* --- searches: both layers merged, sorted, save wins a name clash, . and .. in subdirectories */
    h = cfa("C:\\SA2\\Resource\\gd_PC\\PRS\\B.PRS", WR, CALWAYS);                   /* overlays the game's b.prs under the guest's spelling? no: the existing spelling */
    put_str(SCRATCH + 0x300, "save-bb"); K32("WriteFile", h, SCRATCH + 0x300, 7, SCRATCH + 0x180, 0); K32("CloseHandle", h);
    uint32_t fd_ = SCRATCH + 0x400;                                                   /* WIN32_FIND_DATAA */
    uint32_t fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\resource\\gd_pc\\prs\\*.prs"), fd_);
    CHECK(fh != BAD_H);
    char names[8][64]; unsigned sizes[8]; int nn = 0;
    do { if (nn < 8) { sa2v_rdstr(&g_rt, fd_ + 44, names[nn], 64); sizes[nn] = sa2v_rd32(&g_rt, fd_ + 32); nn++; } } while (K32("FindNextFileA", fh, fd_));
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_NO_MORE_FILES);
    CHECK_EQ(nn, 3);
    if (nn == 3) {
        CHECK(!strcmp(names[0], "A.PRS") && sizes[0] == 1);
        CHECK(!strcmp(names[1], "AL_ENTRANCE_TEX.PRS") && sizes[1] == 19);
        CHECK(!strcasecmp(names[2], "b.prs") && sizes[2] == 7);                      /* the save root's copy (7 bytes), listed once */
    }
    CHECK_EQ(K32("FindClose", fh), 1);
    CHECK_EQ(K32("FindClose", fh), 0);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\*"), fd_);
    nn = 0; do { if (nn < 8) sa2v_rdstr(&g_rt, fd_ + 44, names[nn], 64); nn++; } while (K32("FindNextFileA", fh, fd_));
    CHECK_EQ(nn, 6);                                                                   /* ".", "..", A.PRS, AL_..., b.prs, readme.txt */
    CHECK(!strcmp(names[0], ".") && !strcmp(names[1], ".."));
    K32("FindClose", fh);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\a?.PRS"), fd_);   /* '?' */
    CHECK_EQ(fh, BAD_H); CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\??.PRS"), fd_);   /* "A.PRS" has 1 char: no; AL_... no */
    CHECK_EQ(fh, BAD_H);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Resource\\gd_PC\\PRS\\readme.TXT"), fd_);   /* a plain name is an existence probe */
    CHECK(fh != BAD_H); sa2v_rdstr(&g_rt, fd_ + 44, names[0], 64); CHECK(!strcmp(names[0], "readme.txt")); K32("FindClose", fh);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Nothing\\*.*"), fd_);
    CHECK_EQ(fh, BAD_H); CHECK_EQ(K32("GetLastError"), SA2V_ERR_PATH_NOT_FOUND);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\Empty\\*.*"), fd_);                    /* an empty directory (only . and ..) */
    CHECK(fh != BAD_H); K32("FindClose", fh);
    fh = K32("FindFirstFileA", gstr(0, "C:\\SA2\\*.*"), fd_);                          /* the root: no dot entries */
    CHECK(fh != BAD_H); sa2v_rdstr(&g_rt, fd_ + 44, names[0], 64); CHECK(strcmp(names[0], ".") != 0);
    CHECK(sa2v_rd32(&g_rt, fd_) == 0x10);                                              /* "Config" sorts first and is a directory */
    K32("FindClose", fh);

    /* --- path escape: refused loudly, the backend is never asked */
    int opens0 = g_vfs.st.opens; g_rt.on_trap = count_trap; g_trap_hits = 0;
    static const char *const esc[] = { "C:\\SA2\\..\\..\\etc\\passwd", "D:\\anything", "\\\\server\\share\\f", "..\\outside.txt",
                                       "C:\\SA2\\Resource\\..\\..\\..\\x", "C:\\Windows\\win.ini", "/etc/passwd" };
    for (unsigned i = 0; i < sizeof esc / sizeof esc[0]; i++) {
        for (int w = 0; w < 2; w++) {                       /* a trap aborts the call: the dispatcher leaves EAX alone */
            g_rt.trapped = 0; int before_t = g_trap_hits;
            cfa(esc[i], w ? WR : RD, w ? CALWAYS : OEXIST);
            CHECK_EQ(g_trap_hits, before_t + 1);
            CHECK(strstr(g_rt.trap_msg, "CreateFileA") && strstr(g_rt.trap_msg, "leaves the installation"));
        }
    }
    g_rt.trapped = 0;
    K32("GetFileAttributesA", gstr(0, "..\\..\\x"));              CHECK(strstr(g_rt.trap_msg, "GetFileAttributesA")); g_rt.trapped = 0;
    K32("DeleteFileA", gstr(0, "C:\\SA2\\..\\x"));              CHECK(strstr(g_rt.trap_msg, "DeleteFileA")); g_rt.trapped = 0;
    K32("CreateDirectoryA", gstr(0, "C:\\SA2\\..\\evil"), 0);   CHECK(strstr(g_rt.trap_msg, "CreateDirectoryA")); g_rt.trapped = 0;
    K32("MoveFileA", gstr(0, "C:\\SA2\\Config\\tmp.dat"), gstr(1, "C:\\SA2\\..\\moved")); CHECK(strstr(g_rt.trap_msg, "MoveFileA")); g_rt.trapped = 0;
    CALL("shlwapi.dll", "PathFileExistsA", gstr(0, "C:\\SA2\\..\\.."));  CHECK(strstr(g_rt.trap_msg, "PathFileExistsA"));
    CHECK_EQ(g_trap_hits, 7 * 2 + 5);
    CHECK_EQ(g_vfs.st.opens, opens0);                        /* the backend was never asked to open anything */
    CHECK(g_vfs.st.escapes >= 19);
    g_rt.trapped = 0;
    g_vfs.escape_traps = 0; g_trap_hits = 0;                                          /* quiet mode: plain failure */
    CHECK_EQ(cfa("D:\\x", RD, OEXIST), BAD_H); CHECK_EQ(g_trap_hits, 0); CHECK_EQ(K32("GetLastError"), SA2V_ERR_ACCESS_DENIED);
    g_vfs.escape_traps = 1;
    h = cfa("\\\\?\\C:\\SA2\\Config\\UserConfig.cfg", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);   /* long-path prefix is not an escape */
    /* wide-character variant reads the same file */
    put_wstr(SCRATCH + 0x700, "C:\\SA2\\config\\userconfig.cfg");
    h = K32("CreateFileW", SCRATCH + 0x700, RD, 3, 0, OEXIST, 0x80, 0); CHECK(h != BAD_H); CHECK_EQ(K32("GetFileSize", h, 0), 10); K32("CloseHandle", h);

    /* --- handle table: limits and reuse */
    uint32_t hh[SA2V_VFS_FILES + 2]; int no = 0;
    for (; no < SA2V_VFS_FILES + 2; no++) { hh[no] = cfa("C:\\SA2\\Config\\UserConfig.cfg", RD, OEXIST); if (hh[no] == BAD_H) break; }
    CHECK_EQ(no, SA2V_VFS_FILES);
    CHECK_EQ(K32("GetLastError"), 4);
    for (int i = 0; i < no; i++) K32("CloseHandle", hh[i]);
    h = cfa("C:\\SA2\\Config\\UserConfig.cfg", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);

    /* --- the installation was not modified at all (compare before/after, ignoring that the save root may live below it) */
    const uint32_t after = tree_sum(be, G);
    CHECK_EQ(after, before);
    sa2v_vfs_shutdown(&g_vfs);
    g_rt.vfs = NULL; g_rt.on_trap = NULL;
}

static int rm_cb(const char *path, const struct stat *sb, int flag, struct FTW *ftw) { (void)sb; (void)flag; (void)ftw; return remove(path); }

static void test_vfs_unattached(void) {
    printf("files: no VFS attached traps by name\n");
    setup();
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    K32("CreateFileA", gstr(0, "C:\\SA2\\x"), RD, 0, 0, OEXIST, 0, 0);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "CreateFileA") && strstr(g_rt.trap_msg, "no virtual file system"));
    g_rt.trapped = 0; g_rt.on_trap = NULL;
}


/* ---------------------------------------------------------------- backend call counts (each is an sceIo request on the Vita) */
static struct { int open, seek, size, stat, list; } g_cnt;
static int c_open(void *c, const char *p, int fl, int *fd) { g_cnt.open++; return mf_open(c, p, fl, fd); }
static int64_t c_seek(void *c, int fd, int64_t off, int wh) { g_cnt.seek++; return mf_seek(c, fd, off, wh); }
static int64_t c_size(void *c, int fd) { g_cnt.size++; return mf_size(c, fd); }
static int c_stat(void *c, const char *p, sa2v_fsb_stat *st) { g_cnt.stat++; return mf_stat(c, p, st); }
static int c_list(void *c, const char *d, sa2v_fsb_list_cb cb, void *ck) { g_cnt.list++; return mf_list(c, d, cb, ck); }
static const sa2v_fsb g_cntfs = { NULL, c_open, mf_read, mf_write, c_seek, c_size, mf_trunc, mf_flush, mf_close, c_stat, mf_mkdir, mf_unlink, mf_rename, c_list };
static const char *g_redir_from, *g_redir_to;
static int test_redirect(const char *rel, char *host, size_t cap) {
    if (!g_redir_from || strcmp(rel, g_redir_from)) return 0;
    snprintf(host, cap, "%s", g_redir_to); return 1;
}
static void test_vfs_costs(void) {
    printf("files: backend calls (lazy seeks, size cache, directory cache, redirect stat cache)\n");
    mf_reset(); setup();
    sa2v_vfs_init(&g_vfs, &g_cntfs, "C:\\SA2", "/g", "/s");
    sa2v_vfs_attach(&g_vfs, &g_rt);
    g_memfs.mkdir(NULL, "/g"); g_memfs.mkdir(NULL, "/g/Res"); g_memfs.mkdir(NULL, "/g/Res/PRS"); g_memfs.mkdir(NULL, "/s");
    g_memfs.mkdir(NULL, "/m");
    host_put(&g_memfs, "/g/Res/data.bin", "0123456789abcdefghij");            /* 20 bytes */
    host_put(&g_memfs, "/g/Res/Mixed.PRS", "mixed");
    for (int i = 0; i < 20; i++) { char p[64]; snprintf(p, sizeof p, "/g/Res/f%02d.bin", i); host_put(&g_memfs, p, "x"); }
    g_memfs.mkdir(NULL, "/g/Res/Shared");
    host_put(&g_memfs, "/g/Res/Shared/a.bin", "a");
    host_put(&g_memfs, "/g/Res/Shared/b.bin", "b");
    host_put(&g_memfs, "/m/skin.prs", "SKIN!");
    uint8_t *const b = g_mem + SCRATCH + 0x100;

    /* CRT open pattern (tell, end, set 0) then sequential reads with redundant absolute seeks (CRI streaming) */
    uint32_t h = cfa("C:\\SA2\\Res\\data.bin", RD, OEXIST); CHECK(h != BAD_H);
    memset(&g_cnt, 0, sizeof g_cnt);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 1), 0);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 2), 20);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 1), 20);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 0), 0);
    CHECK_EQ(K32("GetFileSize", h, 0), 20);
    CHECK_EQ(K32("SetFilePointer", h, (uint32_t)-5, 0, 2), 15);           /* size is cached now: no backend call */
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 0), 0);
    for (int k = 0; k < 4; k++) {
        CHECK_EQ(K32("SetFilePointer", h, (uint32_t)(k * 5), 0, 0), (uint32_t)(k * 5));
        CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 5, SCRATCH + 0x180, 0), 1);
        static const char want[] = "0123456789abcdefghij";
        CHECK(memcmp(b, want + k * 5, 5) == 0);
    }
    CHECK_EQ(g_cnt.seek, 0);                                               /* size from the open's lookup, position tracked */
    CHECK_EQ(g_cnt.size, 0);
    /* a real reposition reaches the backend before the read; reads after EOF; negative seeks fail and keep the position */
    CHECK_EQ(K32("SetFilePointer", h, 3, 0, 0), 3);
    CHECK_EQ(K32("SetFilePointer", h, 4, 0, 1), 7);
    CHECK_EQ(K32("SetFilePointer", h, (uint32_t)-100, 0, 1), 0xFFFFFFFFu); CHECK_EQ(K32("GetLastError"), 131);
    K32("ReadFile", h, SCRATCH + 0x100, 3, SCRATCH + 0x180, 0);
    CHECK(memcmp(b, "789", 3) == 0); CHECK_EQ(g_cnt.seek, 1);
    CHECK_EQ(K32("SetFilePointer", h, 30, 0, 0), 30);
    K32("ReadFile", h, SCRATCH + 0x100, 3, SCRATCH + 0x180, 0); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 0);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 1), 30);
    K32("CloseHandle", h);

    /* writable save file: FILE_END always asks the backend (another handle may have grown it); writes advance */
    h = cfa("C:\\SA2\\Res\\save.dat", RD | WR, CALWAYS); CHECK(h != BAD_H);
    put_str(SCRATCH + 0x300, "abcdef");
    K32("WriteFile", h, SCRATCH + 0x300, 6, SCRATCH + 0x180, 0);
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 1), 6);
    uint32_t h2 = cfa("C:\\SA2\\Res\\save.dat", RD | WR, OEXIST); CHECK(h2 != BAD_H);
    K32("SetFilePointer", h2, 0, 0, 2); K32("WriteFile", h2, SCRATCH + 0x300, 3, SCRATCH + 0x180, 0); K32("CloseHandle", h2);
    int s0 = g_cnt.seek;
    CHECK_EQ(K32("SetFilePointer", h, 0, 0, 2), 9); CHECK_EQ(g_cnt.seek, s0 + 1);
    CHECK_EQ(K32("GetFileSize", h, 0), 9);
    K32("SetFilePointer", h, 2, 0, 0); CHECK_EQ(K32("SetEndOfFile", h), 1); CHECK_EQ(K32("GetFileSize", h, 0), 2);
    K32("SetFilePointer", h, 0, 0, 0); K32("ReadFile", h, SCRATCH + 0x100, 8, SCRATCH + 0x180, 0);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x180), 2); CHECK(memcmp(b, "ab", 2) == 0);
    K32("CloseHandle", h);

    /* missing names in one game directory: listed once, not once per name; case folding still finds a spelling */
    memset(&g_cnt, 0, sizeof g_cnt);
    for (int i = 0; i < 6; i++) { char p[64]; snprintf(p, sizeof p, "C:\\SA2\\Res\\missing%d.bin", i); CHECK_EQ(cfa(p, RD, OEXIST), BAD_H); CHECK_EQ(K32("GetLastError"), SA2V_ERR_FILE_NOT_FOUND); }
    h = cfa("C:\\SA2\\res\\MIXED.prs", RD, OEXIST); CHECK(h != BAD_H);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 5, SCRATCH + 0x180, 0), 1); CHECK(memcmp(b, "mixed", 5) == 0); K32("CloseHandle", h);
    CHECK_EQ(g_cnt.list, 3);                                               /* distinct requested parent spellings are scanned independently */
    CHECK(g_vfs.st.dir_cache_hits >= 5);

    /* Repeated SAVE-only misses should be memoized and invalidated by the next write. */
    char miss_host[256]; sa2v_fsb_stat miss_st;
    memset(&g_cnt, 0, sizeof g_cnt);
    CHECK_EQ(sa2v_vfs_resolve_in(&g_vfs, SA2V_LAYER_SAVE, "Res/NewFolder/file.bin", miss_host, sizeof miss_host, &miss_st), SA2V_VFS_NOT_FOUND);
    int first_save_probe_stats = g_cnt.stat;
    memset(&g_cnt, 0, sizeof g_cnt);
    CHECK_EQ(sa2v_vfs_resolve_in(&g_vfs, SA2V_LAYER_SAVE, "Res/NewFolder/other.bin", miss_host, sizeof miss_host, &miss_st), SA2V_VFS_NOT_FOUND);
    printf("  shared absent save component: %d backend stats then %d\n", first_save_probe_stats, g_cnt.stat);
    CHECK(g_cnt.stat < first_save_probe_stats);

    /* GAME is immutable during a run, so a confirmed absent component can skip another large-directory scan. */
    memset(&g_cnt, 0, sizeof g_cnt);
    CHECK_EQ(sa2v_vfs_resolve_in(&g_vfs, SA2V_LAYER_GAME, "Res/AbsentShared/a.bin", miss_host, sizeof miss_host, &miss_st), SA2V_VFS_NOT_FOUND);
    int first_game_probe_stats = g_cnt.stat;
    memset(&g_cnt, 0, sizeof g_cnt);
    CHECK_EQ(sa2v_vfs_resolve_in(&g_vfs, SA2V_LAYER_GAME, "Res/AbsentShared/b.bin", miss_host, sizeof miss_host, &miss_st), SA2V_VFS_NOT_FOUND);
    printf("  shared absent game component: %d backend stats then %d\n", first_game_probe_stats, g_cnt.stat);
    CHECK(g_cnt.stat < first_game_probe_stats);

    /* opening another file in a shared directory reuses successful game-directory component stats */
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\Res\\Shared\\a.bin", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    int first_path_stats = g_cnt.stat;
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\Res\\Shared\\b.bin", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    printf("  shared directory opens: %d backend stats then %d\n", first_path_stats, g_cnt.stat);
    CHECK(g_cnt.stat < first_path_stats);                                  /* parents hit the compact component cache */

    /* Save writes can create new directory components; no pre-write game/save stat may survive that mutation. */
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\Created\\Nested\\save.bin", WR, CALWAYS);
    CHECK(h != BAD_H);
    CHECK(g_cnt.stat >= 2);                                                /* Created and Nested were statted, not skipped by a stale cache */
    if (h != BAD_H) K32("CloseHandle", h);

    /* The invalidated negative save result must allow the just-created override to win over the game file. */
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\Res\\data.bin", RD | WR, OEXIST); CHECK(h != BAD_H);
    if (h != BAD_H) { K32("WriteFile", h, SCRATCH + 0x300, 0, SCRATCH + 0x180, 0); K32("CloseHandle", h); }
    char override_host[256];
    CHECK_EQ(sa2v_vfs_locate(&g_vfs, "Res/data.bin", override_host, sizeof override_host, NULL, NULL), SA2V_LAYER_SAVE);
    CHECK(strstr(override_host, "/s/Res/data.bin") != NULL);

    /* a redirected open: one stat for the first, none after (only the open) */
    g_redir_from = "Res/data.bin"; g_redir_to = "/m/skin.prs";
    int (*prev)(const char *, char *, size_t) = sa2v_vfs_redirect; sa2v_vfs_redirect = test_redirect;
    memset(&g_cnt, 0, sizeof g_cnt);
    for (int i = 0; i < 3; i++) {
        h = cfa("C:\\SA2\\Res\\data.bin", RD, OEXIST); CHECK(h != BAD_H);
        CHECK_EQ(K32("GetFileSize", h, 0), 5);
        K32("ReadFile", h, SCRATCH + 0x100, 5, SCRATCH + 0x180, 0); CHECK(memcmp(b, "SKIN!", 5) == 0);
        K32("CloseHandle", h);
    }
    CHECK_EQ(g_cnt.stat, 1); CHECK_EQ(g_cnt.open, 3); CHECK_EQ(g_cnt.size, 0);
    g_redir_to = "/m/none.prs";                                             /* a missing target falls through to the game file */
    h = cfa("C:\\SA2\\Res\\data.bin", RD, OEXIST); CHECK(h != BAD_H); CHECK_EQ(K32("GetFileSize", h, 0), 20); K32("CloseHandle", h);
    sa2v_vfs_redirect = prev; g_redir_from = NULL;
    sa2v_vfs_shutdown(&g_vfs);
    g_rt.vfs = NULL;
}


/* S1: per-save Chao file (rules at chaoslot_apply in files/sa2v_vfs.c). In-memory backend. */
static int cs_slot = 0;
static int cs_slot_fn(void) { return cs_slot; }
static uint32_t cs_generation = 0;
static uint32_t cs_generation_fn(void) { return cs_generation; }
static char cs_logbuf[800];
static void cs_log(const char *l) { size_t n = strlen(cs_logbuf); snprintf(cs_logbuf + n, sizeof cs_logbuf - n, "%s\n", l); }
static void test_chaoslot(void) {
    printf("files: per-save Chao file\n");
    mf_reset();
    sa2v_vfs v; sa2v_vfs_init(&v, &g_memfs, "C:\\SA2", "/g", "/s");
    const sa2v_fsb *be = &g_memfs;
    char rel[256], buf[64];
    const char *G = "C:\\SA2\\resource\\gd_PC\\SAVEDATA\\SONIC2B__ALF";
    be->mkdir(be->ctx, "/s"); be->mkdir(be->ctx, "/s/resource"); be->mkdir(be->ctx, "/s/resource/gd_PC"); be->mkdir(be->ctx, "/s/resource/gd_PC/SAVEDATA");
    host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF", "JAST-GARDEN");
    sa2v_chaoslot_slot = cs_slot_fn; sa2v_chaoslot_generation = cs_generation_fn; sa2v_chaoslot_log = cs_log;
    /* off (default): unchanged */
    sa2v_chaoslot_on = 0; cs_slot = 2;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF"));
    /* on, no main slot configured: every slot fresh, the shared file untouched */
    sa2v_chaoslot_on = 1; sa2v_chaoslot_main = -1; cs_slot = 0; cs_logbuf[0] = 0;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT0"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT0", buf, sizeof buf), -1);   /* nothing copied */
    CHECK(strstr(cs_logbuf, "CHAOSLOT slot 0") && strstr(cs_logbuf, "fresh garden"));
    /* main slot 1: first use copies, shared stays; the other slots stay fresh */
    sa2v_chaoslot_main = 1; cs_slot = 1; cs_logbuf[0] = 0;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1", buf, sizeof buf), 11); CHECK(!strncmp(buf, "JAST-GARDEN", 11));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF", buf, sizeof buf), 11); CHECK(!strncmp(buf, "JAST-GARDEN", 11));
    CHECK(strstr(cs_logbuf, "copied from the shared file"));
    /* a later write to the slot file leaves the shared file alone, and a second visit does not copy again */
    host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1", "CHANGED");
    cs_slot = 3; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3", buf, sizeof buf), -1);
    cs_slot = 1; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK);
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1", buf, sizeof buf), 7);
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF", buf, sizeof buf), 11); CHECK(!strncmp(buf, "JAST-GARDEN", 11));
    /* no profile loaded: its own NOSLOT file, never the shared one; other names are untouched */
    /* Replacing the save inside slot 1 advances its generation, preserving the old garden and starting a fresh one. */
    sa2v_chaoslot_inherit = 0;                                                               /* (the original rule; since 2026-11-16 the default is to start from a copy, tested below) */
    cs_slot = 1; cs_generation = 1;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1_G1"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1_G1", buf, sizeof buf), -1);
    sa2v_chaoslot_inherit = 1;
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT1", buf, sizeof buf), 7);
    /* no profile ever loaded: its own NOSLOT file, never the shared one; other names are untouched */
    sa2v_chaoslot_forget(); cs_slot = -1; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_NOSLOT"));
    CHECK_EQ(sa2v_vfs_normalize(&v, "C:\\SA2\\resource\\gd_PC\\SAVEDATA\\SONIC2B__S01", rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__S01"));
    /* a profile was known and the game transiently reports none (Game Over / reload): the known profile's garden, not the empty NOSLOT one */
    cs_slot = 3; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G7") || !strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3") || strstr(rel, "_SLOT3"));
    cs_slot = -1; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(strstr(rel, "_SLOT3") != NULL && !strstr(rel, "NOSLOT"));
    sa2v_chaoslot_forget();
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(strstr(rel, "NOSLOT") != NULL);
    /* the generation never goes back: the shop record lost (generation 0 again) after generation 2 was used keeps garden 2 (high-water file) */
    sa2v_chaoslot_forget(); cs_slot = 5; cs_generation = 2; cs_logbuf[0] = 0;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT5_G2"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT5_GEN", buf, sizeof buf), 1); CHECK(buf[0] == '2');   /* the high-water file itself */
    cs_generation = 0;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT5_G2"));
    cs_generation = 3;
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT5_G3"));
    cs_generation = 0; cs_slot = 6;                                                          /* another slot starts clean */
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT6"));
    /* a NEW generation starts as a copy of the newest older garden (Chao never lost to a wrongly raised generation); the older files stay untouched */
    mf_reset(); be->mkdir(be->ctx, "/s"); be->mkdir(be->ctx, "/s/resource"); be->mkdir(be->ctx, "/s/resource/gd_PC"); be->mkdir(be->ctx, "/s/resource/gd_PC/SAVEDATA");
    sa2v_chaoslot_forget(); sa2v_chaoslot_main = -1; sa2v_chaoslot_inherit = 1; cs_slot = 8; cs_generation = 0;
    host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8", "TESTER-CHAO-G0");
    cs_generation = 1; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8_G1"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8_G1", buf, sizeof buf), 14); CHECK(!strncmp(buf, "TESTER-CHAO-G0", 14));   /* copied */
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8", buf, sizeof buf), 14);                                              /* untouched */
    cs_generation = 3; host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8_G1", "G1-NEWER-GARDEN");
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8_G3"));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT8_G3", buf, sizeof buf), 15); CHECK(!strncmp(buf, "G1-NEWER-GARDEN", 15));   /* the newest older one */
    sa2v_chaoslot_inherit = 0; cs_slot = 9; cs_generation = 1; host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT9", "OLD9");
    CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK);
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT9_G1", buf, sizeof buf), -1);                                           /* chao_inherit=0: empty garden as before */
    sa2v_chaoslot_inherit = 1;
    sa2v_chaoslot_inherit = 0;                                                              /* the default since 2026-11-17 */
    /* NEW SAVE = its own garden, decided by the game's file events (Jast 2026-11-17): the game creating SONIC2B__S<nn> when it does not exist. Never from numbers. */
    mf_reset(); be->mkdir(be->ctx, "/s"); be->mkdir(be->ctx, "/s/resource"); be->mkdir(be->ctx, "/s/resource/gd_PC"); be->mkdir(be->ctx, "/s/resource/gd_PC/SAVEDATA");
    sa2v_chaoslot_forget(); sa2v_chaoslot_main = -1; cs_slot = 3; cs_generation = 0;
    {   uint32_t e = 0; int sl;
        const char *PR = "resource/gd_PC/SAVEDATA/SONIC2B__S04";                          /* profile index 3 = file 4 */
        /* a first-ever save in a slot without a garden: nothing to separate, the garden path stays generation 0 */
        sl = sa2v_vfs_open(&v, PR, 0x40000000u, 2, &e); CHECK(sl >= 0); if (sl >= 0) sa2v_vfs_close_slot(&v, sl);
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3"));
        host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3", "TESTER-CHAO");        /* the garden of that save */
        /* the normal autosave rewrites the existing file: the same garden, however often */
        for (int i = 0; i < 3; i++) { sl = sa2v_vfs_open(&v, PR, 0x40000000u, 2, &e); CHECK(sl >= 0); if (sl >= 0) sa2v_vfs_close_slot(&v, sl); }
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3"));
        /* the shop record is lost, reset or raised by an old build: the garden does not move */
        cs_generation = 0; CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3"));
        /* the slot is deleted in the menu and a new game made: the game creates the file again -> generation 1, an EMPTY garden, the old one untouched */
        CHECK_EQ(be->unlink(be->ctx, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04"), 0);
        sl = sa2v_vfs_open(&v, PR, 0x40000000u, 2, &e); CHECK(sl >= 0); if (sl >= 0) sa2v_vfs_close_slot(&v, sl);
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G1"));
        CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G1", buf, sizeof buf), -1);
        CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3", buf, sizeof buf), 11); CHECK(!strncmp(buf, "TESTER-CHAO", 11));
        host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G1", "SECOND-SAVE");
        /* a second replacement: generation 2, the first two gardens stay */
        CHECK_EQ(be->unlink(be->ctx, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04"), 0);
        sl = sa2v_vfs_open(&v, PR, 0x40000000u, 2, &e); CHECK(sl >= 0); if (sl >= 0) sa2v_vfs_close_slot(&v, sl);
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G2"));
        CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G1", buf, sizeof buf), 11); CHECK(!strncmp(buf, "SECOND-SAVE", 11));
        /* a crash mid-save leaves the profile file missing but its backup there: the backup is restored first, no new garden */
        host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04", "S4"); CHECK_EQ(be->rename(be->ctx, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04", "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04.sa2vbak"), 0);
        sl = sa2v_vfs_open(&v, PR, 0x40000000u, 3, &e); CHECK(sl >= 0); if (sl >= 0) sa2v_vfs_close_slot(&v, sl);                       /* OPEN_EXISTING: read */
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT3_G2"));
        CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S04", buf, sizeof buf), 2);
        /* another slot (profile file 5) is not affected */
        cs_slot = 4; sl = sa2v_vfs_open(&v, "resource/gd_PC/SAVEDATA/SONIC2B__S05", 0x40000000u, 2, &e); if (sl >= 0) sa2v_vfs_close_slot(&v, sl);
        CHECK_EQ(sa2v_vfs_normalize(&v, G, rel, sizeof rel), SA2V_VFS_OK); CHECK(!strcmp(rel, "resource/gd_PC/SAVEDATA/SONIC2B__ALF_SLOT4"));
    }
    sa2v_chaoslot_on = 0; sa2v_chaoslot_main = -1; sa2v_chaoslot_slot = NULL; sa2v_chaoslot_generation = NULL; sa2v_chaoslot_log = NULL;
    mf_reset();
}
/* Atomic save writes (Jast 2026-11-16): a truncating write of a SAVEDATA file goes to <file>.sa2vtmp and the close commits it, keeping the previous file as .sa2vbak and
 * a chain of per-boot snapshots; a missing / empty save with a backup is restored on the next open. */
static void as_write(sa2v_vfs *v, const char *rel, const char *data, int close_it, int *slot_out) {
    uint32_t err = 0; const int slot = sa2v_vfs_open(v, rel, 0x40000000u, 2, &err);   /* GENERIC_WRITE, CREATE_ALWAYS */
    CHECK(slot >= 0);
    if (slot < 0) return;
    CHECK(v->be.write(v->be.ctx, v->files[slot].fd, data, (uint32_t)strlen(data)) == (int32_t)strlen(data));
    if (slot_out) *slot_out = slot;
    if (close_it) sa2v_vfs_close_slot(v, slot);
}
static void test_atomic_saves(void) {
    printf("files: atomic save writes\n");
    mf_reset();
    sa2v_vfs v; sa2v_vfs_init(&v, &g_memfs, "C:\\SA2", "/g", "/s");
    const sa2v_fsb *be = &g_memfs; char buf[64];
    const char *R = "resource/gd_PC/SAVEDATA/SONIC2B__ALF";
    const char *F = "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF";
    be->mkdir(be->ctx, "/s"); be->mkdir(be->ctx, "/s/resource"); be->mkdir(be->ctx, "/s/resource/gd_PC"); be->mkdir(be->ctx, "/s/resource/gd_PC/SAVEDATA");
    as_write(&v, R, "GARDEN-1", 1, NULL);
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 8); CHECK(!strncmp(buf, "GARDEN-1", 8));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vtmp", buf, sizeof buf), -1);   /* no temp file left */
    /* a second save: crash before the close = the real file is still the old one */
    int slot = -1; as_write(&v, R, "GARDEN-2-LONGER", 0, &slot);
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 8); CHECK(!strncmp(buf, "GARDEN-1", 8));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vtmp", buf, sizeof buf), 15);
    sa2v_vfs_close_slot(&v, slot);                                                                         /* the commit */
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 15); CHECK(!strncmp(buf, "GARDEN-2-LONGER", 15));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vbak", buf, sizeof buf), 8); CHECK(!strncmp(buf, "GARDEN-1", 8));
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vboot1", buf, sizeof buf), 8);  /* the file as this boot found it */
    /* a default (empty-looking) save written later never replaces the good copy kept as the boot snapshot */
    as_write(&v, R, "NEW", 1, NULL);
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 3);
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vboot1", buf, sizeof buf), 8);
    CHECK_EQ(host_slurp(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vbak", buf, sizeof buf), 15);
    /* recovery: the real file empty (an older build's truncated write) or missing, a backup present */
    be->unlink(be->ctx, F); host_put(be, F, "");
    uint32_t err = 0; int rs = sa2v_vfs_open(&v, R, 0x80000000u, 3, &err);                                  /* GENERIC_READ, OPEN_EXISTING */
    CHECK(rs >= 0); if (rs >= 0) sa2v_vfs_close_slot(&v, rs);
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 15); CHECK(!strncmp(buf, "GARDEN-2-LONGER", 15));
    be->unlink(be->ctx, F);
    host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__ALF.sa2vbak", "LAST-GOOD");
    sa2v_vfs_cache_clear();                                                                                  /* the test changed the backend behind the VFS */
    rs = sa2v_vfs_open(&v, R, 0x80000000u, 3, &err); CHECK(rs >= 0); if (rs >= 0) sa2v_vfs_close_slot(&v, rs);
    CHECK_EQ(host_slurp(be, F, buf, sizeof buf), 9); CHECK(!strncmp(buf, "LAST-GOOD", 9));
    /* files outside SAVEDATA keep the direct write */
    be->mkdir(be->ctx, "/s/Config"); slot = -1; as_write(&v, "Config/x.cfg", "CFG", 0, &slot);
    CHECK_EQ(host_slurp(be, "/s/Config/x.cfg", buf, sizeof buf), 3); sa2v_vfs_close_slot(&v, slot);
    CHECK_EQ(host_slurp(be, "/s/Config/x.cfg.sa2vtmp", buf, sizeof buf), -1);
    mf_reset();
}
/* freeze-repro 2026-11-17: the menus probe SONIC2B__S00..S10 and poll the file select. The save-safety recovery check must not make each probe expensive
 * (it used to run sa2v_vfs_prepare_write: every lookup cache cleared + mkdir of the save root + ~40 backend stats per SAVEDATA open on the host menu boot). */
static void test_save_probe_cost(void) {
    printf("files: SAVEDATA probes stay cheap (no cache clear, no mkdir, no stat storm)\n");
    mf_reset();
    sa2v_vfs v; sa2v_vfs_init(&v, &g_cntfs, "C:\\SA2", "/g", "/s");
    const sa2v_fsb *be = &g_memfs; uint32_t err = 0;
    be->mkdir(be->ctx, "/g"); be->mkdir(be->ctx, "/g/Res"); be->mkdir(be->ctx, "/s"); be->mkdir(be->ctx, "/s/resource"); be->mkdir(be->ctx, "/s/resource/gd_PC");
    be->mkdir(be->ctx, "/s/resource/gd_PC/SAVEDATA");
    host_put(be, "/g/Res/data.bin", "game");
    host_put(be, "/s/resource/gd_PC/SAVEDATA/SONIC2B__S01", "SAVE");
    int s0 = sa2v_vfs_open(&v, "Res/data.bin", 0x80000000u, 3, &err); CHECK(s0 >= 0); if (s0 >= 0) sa2v_vfs_close_slot(&v, s0);   /* warm the game path */
    memset(&g_cnt, 0, sizeof g_cnt);
    for (int i = 0; i < 20; i++) {
        int a = sa2v_vfs_open(&v, "resource/gd_PC/SAVEDATA/SONIC2B__S01", 0x80000000u, 3, &err); CHECK(a >= 0); if (a >= 0) sa2v_vfs_close_slot(&v, a);
        int b = sa2v_vfs_open(&v, "resource/gd_PC/SAVEDATA/SONIC2B__S00", 0x80000000u, 3, &err); CHECK(b < 0);
    }
    CHECK(g_cnt.stat <= 12 + 20);                 /* first lookups + one backup stat per probe of the MISSING slot; a healthy save costs nothing extra */
    CHECK(g_cnt.list <= 2);                       /* the cold lookup of the missing slot lists SAVEDATA once (cached after that) */
    const int before = g_cnt.stat;
    s0 = sa2v_vfs_open(&v, "Res/data.bin", 0x80000000u, 3, &err); CHECK(s0 >= 0); if (s0 >= 0) sa2v_vfs_close_slot(&v, s0);
    CHECK_EQ(g_cnt.stat, before);                 /* the game path is still cached: the save probes did not clear it */
    mf_reset();
}
/* PT5c item 2: the SOC read cache also keeps the two title PNGs (soc\\alphaTitle\\DLC_title_menu_1/2.png); nothing else in that folder or elsewhere */
extern int sa2v_readcache_on; extern unsigned sa2v_readcache_hits;
void sa2v_readcache_drop(void);
static unsigned rc_read_twice(const char *path, const char *want) {
    const unsigned h0 = sa2v_readcache_hits; const uint32_t n = (uint32_t)strlen(want);
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t h = cfa(path, RD, OEXIST); CHECK(h != BAD_H); if (h == BAD_H) return 0;
        memset(g_mem + SCRATCH + 0x100, 0, 64);
        CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, n, SCRATCH + 0x180, 0), 1);
        CHECK(memcmp(g_mem + SCRATCH + 0x100, want, n) == 0);
        K32("CloseHandle", h);
    }
    return sa2v_readcache_hits - h0;
}
static void test_readcache(void) {
    printf("files: SOC read cache (paks + the two title PNGs)\n");
    mf_reset(); setup();
    sa2v_vfs_init(&g_vfs, &g_memfs, "C:\\SA2", "/g", "/s");
    sa2v_vfs_attach(&g_vfs, &g_rt);
    g_memfs.mkdir(NULL, "/g"); g_memfs.mkdir(NULL, "/s"); g_memfs.mkdir(NULL, "/g/SOC"); g_memfs.mkdir(NULL, "/g/SOC/alphaTitle"); g_memfs.mkdir(NULL, "/g/SOC/xalphaTitle");
    host_put(&g_memfs, "/g/SOC/alphaTitle/DLC_title_menu_1.png", "PNG-ONE");
    host_put(&g_memfs, "/g/SOC/alphaTitle/DLC_title_menu_2.png", "PNG-TWO!");
    host_put(&g_memfs, "/g/SOC/alphaTitle/other.png", "OTHER");
    host_put(&g_memfs, "/g/SOC/xalphaTitle/DLC_title_menu_1.png", "NOPE1");
    host_put(&g_memfs, "/g/SOC/DLC_title_menu_2.png", "NOPE2");
    host_put(&g_memfs, "/g/SOC/bonusmenu.pak", "BONUS");
    sa2v_readcache_drop(); sa2v_readcache_on = 1;
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\alphaTitle\\DLC_title_menu_1.png", "PNG-ONE"), 1);   /* the second read is served from memory */
    CHECK_EQ(rc_read_twice("C:\\SA2\\soc\\alphatitle\\dlc_title_menu_2.png", "PNG-TWO!"), 1);   /* any case */
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\bonusmenu.pak", "BONUS"), 1);                        /* the paks as before */
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\alphaTitle\\other.png", "OTHER"), 0);               /* only the two named PNGs */
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\xalphaTitle\\DLC_title_menu_1.png", "NOPE1"), 0);   /* only that folder */
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\DLC_title_menu_2.png", "NOPE2"), 0);                  /* not directly under soc */
    sa2v_readcache_drop(); sa2v_readcache_on = 0;
    CHECK_EQ(rc_read_twice("C:\\SA2\\SOC\\alphaTitle\\DLC_title_menu_1.png", "PNG-ONE"), 0);   /* off: never */
    mf_reset();
}
/* final-menuret r5: closed .adx music descriptors kept open for a reopen (run.cfg adx_keep) */
static void test_adx_keep(void) {
    printf("files: kept .adx descriptors (adx_keep)\n");
    mf_reset(); setup();
    sa2v_vfs_init(&g_vfs, &g_cntfs, "C:\\SA2", "/g", "/s");
    sa2v_vfs_attach(&g_vfs, &g_rt);
    g_memfs.mkdir(NULL, "/g"); g_memfs.mkdir(NULL, "/s"); g_memfs.mkdir(NULL, "/g/ADX");
    host_put(&g_memfs, "/g/ADX/MT_riders_1.ADX", "SONGONE-DATA");
    host_put(&g_memfs, "/g/ADX/title.adx", "TITLE-DATA");
    host_put(&g_memfs, "/g/ADX/notes.bin", "BIN-DATA");
    uint8_t *const b = g_mem + SCRATCH + 0x100;
    const int keep0 = sa2v_vfs_adx_keep; sa2v_vfs_adx_keep = 4;
    const sa2v_vfs_keep_st k0 = sa2v_vfs_keep_stats;
    /* open, read part of it, close: the descriptor is kept; the reopen costs no backend open and reads from the start */
    uint32_t h = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h != BAD_H);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 7, SCRATCH + 0x180, 0), 1); CHECK(memcmp(b, "SONGONE", 7) == 0);
    K32("CloseHandle", h);
    CHECK_EQ(sa2v_vfs_keep_stats.kept, k0.kept + 1);
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\ADX\\mt_riders_1.adx", RD, OEXIST); CHECK(h != BAD_H);   /* any case: the same host path */
    CHECK_EQ(g_cnt.open, 0);
    CHECK_EQ(sa2v_vfs_keep_stats.reused, k0.reused + 1);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 4, SCRATCH + 0x180, 0), 1); CHECK(memcmp(b, "SONG", 4) == 0);
    CHECK_EQ(g_cnt.seek, 1);                                               /* the kept descriptor's position was 7: one seek to 0 */
    CHECK_EQ(K32("GetFileSize", h, 0), 12);
    /* a second handle of the same file while the first is open: its own backend open */
    uint32_t h2 = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h2 != BAD_H);
    CHECK_EQ(g_cnt.open, 1);
    K32("CloseHandle", h2); K32("CloseHandle", h);
    /* other files are not kept */
    h = cfa("C:\\SA2\\ADX\\notes.bin", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\ADX\\notes.bin", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    CHECK_EQ(g_cnt.open, 1);
    /* adx_keep=1 (a fresh VFS: shutdown closes what is kept): the older kept descriptor is evicted (closed) */
    sa2v_vfs_shutdown(&g_vfs);
    sa2v_vfs_init(&g_vfs, &g_cntfs, "C:\\SA2", "/g", "/s"); sa2v_vfs_attach(&g_vfs, &g_rt);
    sa2v_vfs_adx_keep = 1;
    const sa2v_vfs_keep_st k1 = sa2v_vfs_keep_stats;
    h = cfa("C:\\SA2\\ADX\\title.adx", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    h = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    CHECK_EQ(sa2v_vfs_keep_stats.evicted, k1.evicted + 1);
    memset(&g_cnt, 0, sizeof g_cnt);
    h = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h != BAD_H);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 5, SCRATCH + 0x180, 0), 1); CHECK(memcmp(b, "SONGO", 5) == 0); K32("CloseHandle", h);
    CHECK_EQ(g_cnt.open, 0);                                               /* MT_riders_1 reused */
    h = cfa("C:\\SA2\\ADX\\title.adx", RD, OEXIST); CHECK(h != BAD_H);
    CHECK_EQ(K32("ReadFile", h, SCRATCH + 0x100, 5, SCRATCH + 0x180, 0), 1); CHECK(memcmp(b, "TITLE", 5) == 0); K32("CloseHandle", h);
    CHECK_EQ(g_cnt.open, 1);                                               /* title was evicted: opened again */
    /* adx_keep=0: off */
    sa2v_vfs_adx_keep = 0;
    h = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    memset(&g_cnt, 0, sizeof g_cnt);
    const sa2v_vfs_keep_st k2 = sa2v_vfs_keep_stats;
    h = cfa("C:\\SA2\\ADX\\MT_riders_1.ADX", RD, OEXIST); CHECK(h != BAD_H); K32("CloseHandle", h);
    CHECK_EQ(g_cnt.open, 1); CHECK_EQ(sa2v_vfs_keep_stats.kept, k2.kept);
    sa2v_vfs_adx_keep = keep0;
    sa2v_vfs_shutdown(&g_vfs);
    mf_reset();
}
static void test_files_all(void) {
    test_adx_keep();
    test_readcache();
    test_vfs_normalize();
    test_chaoslot();
    test_atomic_saves();
    test_save_probe_cost();
    test_vfs_costs();
    mf_reset();
    files_scenario(&g_memfs, "/g", "/s", 1, "in-memory case-sensitive backend");
    mf_reset();
    char root[] = "build/vfs_test_XXXXXX";
    if (!mkdtemp(root)) { g_fail++; printf("  mkdtemp failed\n"); return; }
    char gr[256], sr[256];
    snprintf(gr, sizeof gr, "%s/game", root); snprintf(sr, sizeof sr, "%s/save", root);
    files_scenario(&sa2v_fsb_posix, gr, sr, 0, "POSIX backend (temporary directory)");
    nftw(root, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
    test_vfs_unattached();
    mf_reset();
}
