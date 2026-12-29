/* sa2v_uiredirect.c: minimal read-only VFS redirector for built-in port UI packs
 * (PlayStation button prompts, Vita controls map, repacked How To Play, and
 * compact main-menu atlas) plus the LoadTextureList (0x44C350) hook for the
 * Chaos Drive private-names fix and frontend texture-list cache. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(__arm__)
#  include <psp2/io/dirent.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#endif
#include "sa2v_guestcall.h"
#include "sa2v_uiredirect.h"

#define UIR_MAX 256u

typedef struct {
    char key[160];
    char host[320];
} uir_entry;

static uir_entry uir_map[UIR_MAX];
static unsigned  uir_n;
static void (*uir_log)(const char *line);
extern int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
static int (*uir_prev_redirect)(const char *rel, char *host, size_t cap);

static void ulog(const char *m) { if (uir_log) uir_log(m); }

static void lower_slash(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++) {
        char c = src[i];
        if (c == '\\') c = '/';
        else if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        dst[i] = c;
    }
    dst[i] = 0;
}

static int uir_redirect(const char *rel, char *host, size_t cap) {
    char k[160];
    lower_slash(k, sizeof k, rel);
    for (unsigned i = 0; i < uir_n; i++) {
        if (!strcmp(uir_map[i].key, k)) {
            if (strlen(uir_map[i].host) < cap) {
                strcpy(host, uir_map[i].host);
                return 1;
            }
        }
    }
    return uir_prev_redirect ? uir_prev_redirect(rel, host, cap) : 0;
}

static void uir_add(const char *key, const char *host) {
    for (unsigned i = 0; i < uir_n; i++) {
        if (!strcmp(uir_map[i].key, key)) {
            snprintf(uir_map[i].host, sizeof uir_map[i].host, "%s", host);
            return;
        }
    }
    if (uir_n >= UIR_MAX) return;
    snprintf(uir_map[uir_n].key, sizeof uir_map[uir_n].key, "%s", key);
    snprintf(uir_map[uir_n].host, sizeof uir_map[uir_n].host, "%s", host);
    uir_n++;
}

static int uir_ignored_ext(const char *lname) {
    const char *dot = strrchr(lname, '.');
    if (!dot) return 1;
    return !strcmp(dot, ".ini") || !strcmp(dot, ".txt") || !strcmp(dot, ".log") ||
           !strcmp(dot, ".jpg") || !strcmp(dot, ".jpeg") || !strcmp(dot, ".webp");
}

static int uir_walk(const char *host_dir, const char *key_prefix, int *files) {
#if defined(__arm__)
    SceUID dd = sceIoDopen(host_dir);
    if (dd < 0) return -1;
    SceIoDirent ent;
    memset(&ent, 0, sizeof ent);
    while (sceIoDread(dd, &ent) > 0) {
        if (ent.d_name[0] == '.') { memset(&ent, 0, sizeof ent); continue; }
        char nh[320], nk[160], ln[128];
        lower_slash(ln, sizeof ln, ent.d_name);
        snprintf(nh, sizeof nh, "%s/%s", host_dir, ent.d_name);
        snprintf(nk, sizeof nk, "%s/%s", key_prefix, ln);
        if (SCE_S_ISDIR(ent.d_stat.st_mode)) {
            uir_walk(nh, nk, files);
        } else if (!uir_ignored_ext(ln)) {
            uir_add(nk, nh);
            (*files)++;
        }
        memset(&ent, 0, sizeof ent);
    }
    sceIoDclose(dd);
    return 0;
#else
    DIR *d = opendir(host_dir);
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char nh[320], nk[160], ln[128];
        lower_slash(ln, sizeof ln, e->d_name);
        snprintf(nh, sizeof nh, "%s/%s", host_dir, e->d_name);
        snprintf(nk, sizeof nk, "%s/%s", key_prefix, ln);
        struct stat st;
        if (stat(nh, &st) == 0 && S_ISDIR(st.st_mode)) {
            uir_walk(nh, nk, files);
        } else if (!uir_ignored_ext(ln)) {
            uir_add(nk, nh);
            (*files)++;
        }
    }
    closedir(d);
    return 0;
#endif
}

void sa2v_uiredirect_init(void (*log)(const char *line)) {
    uir_log = log;
    uir_n = 0;
    if (sa2v_vfs_redirect != uir_redirect) {
        uir_prev_redirect = sa2v_vfs_redirect;
        sa2v_vfs_redirect = uir_redirect;
    }
}

int sa2v_uiredirect_pack(const char *dir) {
    if (!dir || !dir[0]) return -1;
    char root[320], msg[384];
    int files = 0;
    snprintf(root, sizeof root, "%s/gd_PC", dir);
    if (uir_walk(root, "resource/gd_pc", &files) < 0) {
        snprintf(msg, sizeof msg, "UI pack %s: no gd_PC folder", dir);
        ulog(msg);
        return -1;
    }
    snprintf(msg, sizeof msg, "UI pack %s: %d files redirected", dir, files);
    ulog(msg);
    return files;
}

/* ---- LoadTextureList (0x44C350, renamed tcd_44c350):
 * 1) Chaos Drive private temporary names table so character loads cannot corrupt CHAOSDRIVE_TEX.
 * 2) Frontend texture-list cache (sa2v_mainmenu.c, menu_resident=1). */
void *tcd_44c350(void *state, uint32_t pc, void *memory);

static int uir_load_glow(void *state, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t hi = 0x0A000000u, lo = 0x00400000u;
    const uint32_t name = gc_rd32(s + GC_ECX), dest = gc_rd32(s + GC_EDX), sp = gc_rd32(s + GC_ESP);
    if (name < lo || name > hi - sizeof "CHAOSDRIVE_TEX" ||
        memcmp(g + name, "CHAOSDRIVE_TEX", sizeof "CHAOSDRIVE_TEX") ||
        dest < lo || dest > hi - 8u || sp < lo + 0x6000u || sp > hi - 4u) return 0;
    const uint32_t count = GM32(g, dest + 4u), out = GM32(g, dest);
    if (!count || count > 512u || out < lo || out > hi - count * 12u) return 0;
    const uint32_t names = (sp - 0x5200u) & ~15u, metadata = names + 0x1800u, list = names + 0x5000u;
    memset(g + names, 0, 0x5008u);
    for (uint32_t i = 0; i < 512u; ++i) gc_wr32(g + names + i * 12u, metadata + i * 28u);
    gc_wr32(g + list, names);
    gc_wr32(s + GC_ESP, names - 0x40u);
    gc_regs r = { GC_SET_ECX, 0, name };
    uint32_t arg = list, result = gc_call(state, 0x00430B10u, &r, 1, &arg);
    if (result) result = 1;
    else {
        r.ecx = list; arg = name;
        result = gc_call(state, 0x0044C620u, &r, 1, &arg);
    }
    for (uint32_t i = 0; i < count; ++i)
        memcpy(g + out + i * 12u + 4u, g + names + i * 12u + 4u, 8u);
    gc_wr32(s + GC_ESP, sp);
    gc_return(state, memory, result);
    return 1;
}

void *sub_44c350(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    if (uir_load_glow(state, memory)) return memory;
    extern int sa2v_texcache_load_hit(const void *, const char *, uint32_t, uint32_t *) __attribute__((weak));
    extern void sa2v_texcache_loaded(const void *, const char *, uint32_t, uint32_t) __attribute__((weak));
    extern void sa2v_texcache_pressure(void *) __attribute__((weak));
    if (sa2v_texcache_loaded || GM32(g, 0x0174B040u) == 14u) {
        const uint32_t name = gc_rd32(s + GC_ECX), list = gc_rd32(s + GC_EDX);
        char nm[40] = "?";
        if (name > 0x400000u && name < 0x1fffffe0u) {
            strncpy(nm, (const char *)(g + name), sizeof nm - 1);
            nm[sizeof nm - 1] = 0;
        }
        uint32_t hit_eax = 0;
        if (sa2v_texcache_load_hit && sa2v_texcache_load_hit(memory, nm, list, &hit_eax))
            return gc_return(state, memory, hit_eax);
        if (sa2v_texcache_pressure) sa2v_texcache_pressure(state);
        void *r = tcd_44c350(state, pc, memory);
        if (sa2v_texcache_loaded) sa2v_texcache_loaded(memory, nm, list, gc_rd32(s + GC_EAX));
        return r;
    }
    return tcd_44c350(state, pc, memory);
}
