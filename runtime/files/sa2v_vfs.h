/* Virtual file system for the guest: guest Win32 paths -> a read-only game root and a writable save root.
 *
 * Policy after OpenSA2's runtime/sa2_files.[ch] (GPL-3.0, (C) 2026 kittycache), reimplemented over a small backend
 * interface so the same logic runs on POSIX (host tests) and sceIo (Vita):
 *  - a guest path is normalised LEXICALLY (separators fold, '.' and '..' resolved, a '..' that leaves the root is an
 *    ESCAPE, other drives / UNC / device names are refused); no realpath, no lstat, no symlink handling at all;
 *  - reads look in the save root first, then in the game root; writes ALWAYS land in the save root (a file opened for
 *    writing that exists only in the game root is copied up first); the game root is never opened for writing;
 *  - names are case-insensitive (ASCII): exact spelling first, then a scan of the directory; two host entries that
 *    differ only in case are AMBIGUOUS and refuse;
 *  - an ESCAPE is a loud trap by default (a missing file the guest may route around is a different answer).
 * Simplifications (documented, not hidden): deleting a save-root copy of a file that also exists in the game root lets
 * the game-root copy show through again (no whiteout markers); the guest has one current directory (the guest root).
 */
#ifndef SA2V_VFS_H
#define SA2V_VFS_H
#include "sa2v_rt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- backend (platform/sa2v_fsb_*.c) */
enum { SA2V_FSB_RD = 1, SA2V_FSB_WR = 2, SA2V_FSB_CREAT = 4, SA2V_FSB_TRUNC = 8, SA2V_FSB_EXCL = 16 };
enum { SA2V_FSB_OK = 0, SA2V_FSB_E_NOENT = -1, SA2V_FSB_E_EXIST = -2, SA2V_FSB_E_ACCESS = -3, SA2V_FSB_E_NOTDIR = -4,
       SA2V_FSB_E_IO = -5, SA2V_FSB_E_UNSUPPORTED = -6 };
typedef struct { int64_t size, mtime_unix; uint8_t is_dir; } sa2v_fsb_stat;
typedef int (*sa2v_fsb_list_cb)(void *cookie, const char *name, int is_dir, int64_t size, int64_t mtime_unix);
typedef struct sa2v_fsb {
    void *ctx;
    int      (*open)(void *ctx, const char *path, int flags, int *fd);
    int32_t  (*read)(void *ctx, int fd, void *buf, uint32_t n);            /* bytes (0 = EOF) or < 0 */
    int32_t  (*write)(void *ctx, int fd, const void *buf, uint32_t n);
    int64_t  (*seek)(void *ctx, int fd, int64_t off, int whence);          /* 0 set, 1 cur, 2 end; new position or < 0 */
    int64_t  (*size)(void *ctx, int fd);
    int      (*truncate)(void *ctx, int fd);                               /* at the current position */
    int      (*flush)(void *ctx, int fd);
    int      (*close)(void *ctx, int fd);
    int      (*stat)(void *ctx, const char *path, sa2v_fsb_stat *st);     /* 0 = exists */
    int      (*mkdir)(void *ctx, const char *path);
    int      (*unlink)(void *ctx, const char *path);
    int      (*rename)(void *ctx, const char *from, const char *to);
    int      (*list)(void *ctx, const char *dir, sa2v_fsb_list_cb cb, void *cookie);   /* 0 = ok; never reports . / .. */
} sa2v_fsb;
extern const sa2v_fsb sa2v_fsb_posix;        /* platform/sa2v_fsb_posix.c (host) */
extern const sa2v_fsb sa2v_fsb_vita;         /* platform/sa2v_fsb_vita.c  (sceIo) */

/* ---------------------------------------------------------------- the VFS */
#define SA2V_VFS_PATH_MAX 512
#define SA2V_VFS_FILES    96
#define SA2V_VFS_FINDS    8
#define SA2V_VFS_FIND_MAX 4096        /* entries one search may list */

enum { SA2V_VFS_OK = 0, SA2V_VFS_NOT_FOUND, SA2V_VFS_ESCAPE, SA2V_VFS_BAD, SA2V_VFS_AMBIGUOUS, SA2V_VFS_TOO_LONG };
enum { SA2V_LAYER_NONE = 0, SA2V_LAYER_SAVE = 1, SA2V_LAYER_GAME = 2 };

/* pos = the guest's (Windows) file position; os_pos = the backend descriptor's position (-1 unknown). SetFilePointer only
 * moves pos; ReadFile/WriteFile/SetEndOfFile seek the backend first when the two differ (each sceIoLseek is a full
 * iofilemgr request on the Vita). size = cached size (-1 unknown), kept only for read-only game-layer handles. */
typedef struct { int fd; uint8_t used, readable, writable, layer; int64_t pos, os_pos, size; uint8_t rc_id; /* read cache entry + 1 (sa2v_files.c), 0 = none */ } sa2v_vfs_file;
typedef struct { char name[260]; int64_t size, mtime; uint8_t dir; } sa2v_vfs_entry;
typedef struct { sa2v_vfs_entry *e; uint32_t n, pos; uint8_t used; } sa2v_vfs_find;

typedef struct sa2v_vfs {
    sa2v_fsb be;
    char guest_root[260];                    /* "C:\\SA2" */
    char game_root[SA2V_VFS_PATH_MAX];       /* host (or ux0:) directory, read-only */
    char save_root[SA2V_VFS_PATH_MAX];       /* host directory, writable */
    int  escape_traps;                       /* 1 (default): an escape traps by name; 0: it fails with ERROR_ACCESS_DENIED */
    sa2v_vfs_file files[SA2V_VFS_FILES];
    sa2v_vfs_find finds[SA2V_VFS_FINDS];
    sa2v_rt *rt;
    struct { uint32_t opens, reads, read_bytes, writes, write_bytes, copyups, escapes, bad, not_found, ambiguous;
             uint32_t seeks, seeks_skipped, dir_lists, dir_cache_hits, redirect_stats; } st;
} sa2v_vfs;

void sa2v_vfs_init(sa2v_vfs *v, const sa2v_fsb *be, const char *guest_root, const char *game_root, const char *save_root);
void sa2v_vfs_attach(sa2v_vfs *v, sa2v_rt *rt);   /* rt->vfs = v, close hook, rt->cwd/exe_path under the guest root */

/* per-save Chao garden (S1; rules in sa2v_vfs.c): off unless sa2v_chaoslot_on */
extern int sa2v_chaoslot_on, sa2v_chaoslot_main, sa2v_chaoslot_inherit;
void sa2v_chaoslot_forget(void);              /* tests / a new run: no profile known yet */
extern int (*sa2v_chaoslot_slot)(void);
extern uint32_t (*sa2v_chaoslot_generation)(void);
extern void (*sa2v_chaoslot_log)(const char *line);
extern void (*sa2v_vfs_profile_created)(int profile_slot);

/* path services (public so tests and the loader can use them) */
int  sa2v_vfs_normalize(const sa2v_vfs *v, const char *guest, char *rel, size_t cap);   /* SA2V_VFS_*; rel uses '/' */
/* Find rel in the save root, then the game root, resolving case. Returns the layer (0 = none; *status says why:
 * NOT_FOUND or AMBIGUOUS) and the host path in `host`. */
int  sa2v_vfs_locate(sa2v_vfs *v, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st, int *status);
/* Resolve rel inside ONE layer (SA2V_LAYER_SAVE or _GAME), case-insensitively: SA2V_VFS_OK / NOT_FOUND / ... */
int  sa2v_vfs_resolve_in(sa2v_vfs *v, int layer, const char *rel, char *host, size_t cap, sa2v_fsb_stat *st);
/* Prepare a write: make the parent directories in the save root (spelling copied from the game root when it has them)
 * and return the save-root host path for rel (existing spelling if the file exists there). 0 ok, else SA2V_VFS_*. */
/* Optional mods overlay (native/sa2v_skins.c): return 1 and a host path to serve `rel` (the normalised, '/'-separated
 * root-relative guest path) from there instead; 0 = normal lookup. Read-only; called on every locate. */
extern int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
/* Optional backend wrapper, applied once to a VFS's backend at its first open (native/sa2v_voiceover.c: a virtual afs
 * view for the voice overlay). sa2v_vfs_vsize(fd) = virtual size of a descriptor the wrapper serves, else -1. */
extern void (*sa2v_vfs_be_wrap)(sa2v_fsb *be);
extern int64_t (*sa2v_vfs_vsize)(int fd);
void sa2v_vfs_cache_clear(void);                    /* after any change to the save layer (delete, rename, ...) */
int  sa2v_vfs_prepare_write(sa2v_vfs *v, const char *rel, char *save_host, size_t cap);
const char *sa2v_vfs_status_name(int s);

/* open per CreateFile semantics. Returns a slot of v->files (>= 0) or -1; *err is the Win32 last-error to set
 * (0, or 183 ERROR_ALREADY_EXISTS on success when CREATE_ALWAYS/OPEN_ALWAYS found the file). */
int  sa2v_vfs_open(sa2v_vfs *v, const char *rel, uint32_t access, uint32_t disposition, uint32_t *err);
/* make the backend position equal f->pos before a read/write/truncate. 0 ok, < 0 backend error */
int  sa2v_vfs_sync_pos(sa2v_vfs *v, sa2v_vfs_file *f);
int  sa2v_vfs_save_rc_read(int fd, int64_t start, uint8_t *dst, uint32_t n, uint32_t *got);
void sa2v_vfs_close_slot(sa2v_vfs *v, int slot);
/* Copy a file from one host path to another through the backend (used for copy-up and MoveFile of game files). */
int  sa2v_vfs_copy(sa2v_vfs *v, const char *from, const char *to);
void sa2v_vfs_shutdown(sa2v_vfs *v);
/* files/sa2v_dll.c: LoadLibraryA/GetProcAddress for the game's own DLLs, mapped at SA2V_DLL_BASE */
void sa2v_dll_attach(sa2v_rt *rt, sa2v_vfs *v);          /* close every open file, free searches */

/* final-menuret r5: descriptors of closed .adx music files kept open for a reopen (sa2v_vfs.c, run.cfg adx_keep=N, default 8, max 16, 0 = off) */
extern int sa2v_vfs_adx_keep;
int sa2v_vfs_adx_prewarm(sa2v_vfs *v, const char *rel, uint32_t read_bytes);   /* RG5 music_early: open + read + keep an .adx now */
typedef struct { uint32_t kept, reused, evicted; } sa2v_vfs_keep_st;
extern sa2v_vfs_keep_st sa2v_vfs_keep_stats;
#ifdef __cplusplus
}
#endif
#endif
