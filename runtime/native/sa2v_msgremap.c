/* sa2v_msgremap.c: see sa2v_msgremap.h. The rule table is the single list of remapped prompts (docs/MODS_RUNTIME.md
 * "Remapped-button text"); the message numbers are the same in all six languages (VERIFIED by dumping every target message
 * of the game's Message files (languages e f g i s j), tools/ui/check_msgremap.py).
 *
 * Which button each toggle really uses (code, not guesswork):
 *   light_dash_tri: sa2v_lightdash.c sa2v_ld_decide: Triangle (press & 0x200) performs the Light Dash whenever the game offers
 *     action 0x3B; Circle / Square stop doing it once the Triangle glyph is drawn (ps_buttons). Triangle is right in every case.
 *   new_tricks: sa2v_newtricks.c: ground Square = spin dash (0x723880 default case narrowed to 0x400), the charge 0x725080 runs on
 *     Square only and holds the Ancient Light test (0x725250 `test 0x20002, co2+0x24` -> 0x7580C0, VERIFIED by disassembly), so the
 *     Light Attack charges on Square; air Square = bounce (nt_bounce: press & 0x400); Circle = somersault (unchanged prompts).
 * Not remapped by any toggle: Knuckles / Rouge / Tails / Eggman controls (no option changes them), Chao World prompts. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_msgremap.h"

#define LD SA2V_MR_LIGHTDASH
const sa2v_mr_rule sa2v_mr_rules[] = {
    /* Light Dash -> Triangle */
    { "mhsys",  51, LD, 'Y', SA2V_MR_SWAP, "Light Shoes pickup (Light Dash)" },
    { "mhsys",  53, LD, 'Y', SA2V_MR_SWAP, "Air Shoes pickup (Light Dash)" },
    { "mh0010", 1,  LD, 'Y', SA2V_MR_SWAP, "Metal Harbor hint: use the Light Shoes" },
    { "mh0004", 6,  LD, 'Y', SA2V_MR_SWAP, "White Jungle hint: collect a ring path" },
    { "mh0058", 52, LD, 'Y', SA2V_MR_SWAP, "Omochao help: Light Dash" },
    { "mh0068", 52, LD, 'Y', SA2V_MR_SWAP, "Omochao help (2): Light Dash" },
};
const unsigned sa2v_mr_nrules = sizeof sa2v_mr_rules / sizeof sa2v_mr_rules[0];

static int mr_lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

int sa2v_mr_parse_path(const char *path, char *base, unsigned cap, char *lang) {
    if (!path || !base || cap < 2) return 0;
    const char *n = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') n = p + 1;
    size_t len = strlen(n);
    if (len < 6 || mr_lower(n[len - 4]) != '.' || mr_lower(n[len - 3]) != 'p' || mr_lower(n[len - 2]) != 'r' || mr_lower(n[len - 1]) != 's') return 0;
    len -= 4;
    const int l = mr_lower(n[len - 1]);
    if (!strchr("efgisj", l)) return 0;
    len--;
    if (len + 1 > cap) return 0;
    for (size_t i = 0; i < len; i++) base[i] = (char)mr_lower(n[i]);
    base[len] = 0;
    if (lang) *lang = (char)l;
    return 1;
}

const char *sa2v_mr_ps_name(char target) {
    return target == 'Y' ? "Triangle" : target == 'X' ? "Square" : target == 'A' ? "Cross" : "Circle";
}

static int mr_word(unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c >= 0x80; }
static int mr_button_after(const char *p) {   /* " button", " Button", "-button", "-Button" */
    return (p[0] == ' ' || p[0] == '-') && (p[1] == 'b' || p[1] == 'B') && !strncmp(p + 2, "utton", 5);
}

typedef struct { char *o; unsigned n, cap; int bad; } mr_out;
static void mr_put(mr_out *w, const char *s, unsigned n) {
    if (w->n + n + 1 > w->cap) { w->bad = 1; return; }
    memcpy(w->o + w->n, s, n); w->n += n;
}
static void mr_putc(mr_out *w, char c) { mr_put(w, &c, 1); }

/* a control code 0x0C<letters/digits><space>: copied unchanged (never a button name) */
static size_t mr_code_len(const char *s) {
    size_t i = 1;
    while (s[i] && s[i] != ' ' && s[i] != 0x07 && s[i] != '\n' && i < 24) i++;
    if (s[i] == ' ') i++;
    return i;
}

static int mr_sentence_start(const char *in, size_t i) {   /* only spaces between the text start / a page / a line / . ! ? and i */
    while (i > 0 && in[i - 1] == ' ') i--;
    return i == 0 || in[i - 1] == '.' || in[i - 1] == '!' || in[i - 1] == '?' || in[i - 1] == '\n' || in[i - 1] == 0x07;
}

static int mr_swap(const sa2v_mr_rule *r, char lang, const char *in, mr_out *w) {
    int sw = 0;
    const unsigned char tj = r->target == 'Y' ? 0x78 : 0x77;   /* Shift-JIS full-width Y / X (B = 0x82 0x61) */
    for (size_t i = 0; in[i];) {
        const unsigned char c = (unsigned char)in[i];
        if (c == 0x0C) { const size_t k = mr_code_len(in + i); mr_put(w, in + i, (unsigned)k); i += k; continue; }
        if (lang == 'j') {
            if (((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) && in[i + 1]) {
                if (c == 0x82 && (unsigned char)in[i + 1] == 0x61) { mr_putc(w, (char)0x82); mr_putc(w, (char)tj); sw++; }
                else mr_put(w, in + i, 2);
                i += 2; continue;
            }
            mr_putc(w, (char)c); i++; continue;
        }
        const int start = i == 0 || !mr_word((unsigned char)in[i - 1]);
        if (lang == 'e') {
            if (start && !strncmp(in + i, "Circle", 6) && mr_button_after(in + i + 6)) {
                const char *nm = sa2v_mr_ps_name(r->target); mr_put(w, nm, (unsigned)strlen(nm)); i += 6; sw++; continue;
            }
            if (start && c == 'B' && mr_button_after(in + i + 1)) { mr_putc(w, r->target); i++; sw++; continue; }
        } else if (start && c == 'B' && !mr_word((unsigned char)in[i + 1])) {
            /* Spanish: a bare "Y" opening a sentence reads as "and" ("Y para cogerlos." = "And to grab them."): "El botón Y" */
            if (lang == 's' && r->target == 'Y' && mr_sentence_start(in, i)) { static const char el[] = "El bot\xf3n Y"; mr_put(w, el, sizeof el - 1); }
            else mr_putc(w, r->target);
            i++; sw++; continue;
        }
        mr_putc(w, (char)c); i++;
    }
    return sw;
}

/* English only: "...the Square and Circle buttons are the same.\nUse either one you like!" (or the X / B letters) ->
 * "...are the same,\nbut not for Sonic and Shadow:" + a page "Circle button: Somersault.\nSquare button: Spin Dash and Bounce!" */
static int mr_samenote(char lang, const char *in, mr_out *w) {
    if (lang != 'e') return 0;
    const char *p = strstr(in, "are the same");
    if (!p) return 0;
    p += 12;
    const int ps = strstr(in, "Circle") != NULL;
    mr_put(w, in, (unsigned)(p - in));
    static const char tail[] = ",\nbut not for Sonic and Shadow:\x0cw300 \x07";
    mr_put(w, tail, sizeof tail - 1);
    const char *t = ps ? "Circle button: Somersault.\nSquare button: Spin Dash and Bounce!" : "B button: Somersault.\nX button: Spin Dash and Bounce!";
    mr_put(w, t, (unsigned)strlen(t));
    return 1;
}

int sa2v_mr_edit(const sa2v_mr_rule *r, char lang, const char *in, char *out, unsigned cap, int *swaps) {
    if (swaps) *swaps = 0;
    if (!r || !in || !out || !cap) return -1;
    mr_out w = { out, 0, cap, 0 };
    const int sw = r->kind == SA2V_MR_SAMENOTE ? mr_samenote(lang, in, &w) : mr_swap(r, lang, in, &w);
    if (w.bad) return -1;
    if (!sw) return 0;
    out[w.n] = 0;
    if (swaps) *swaps = sw;
    return (int)w.n;
}

/* ------------------------------------------------------------------------------------------------ runtime hook */
#if !defined(SA2V_MSGREMAP_TEST)
#include <stdlib.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"

#if defined(__arm__) || defined(SA2V_MR_WRAPNAMES)   /* Vita: -Wl,--wrap=sub_6f2070 (one function per lifted object) */
#  define MR_WRAP __wrap_sub_6f2070
#  define MR_REAL __real_sub_6f2070
#else                                                /* host harness: the original linked renamed mrr_6f2070 (build_mods.sh) */
#  define MR_WRAP sub_6f2070
#  define MR_REAL mrr_6f2070
#endif
void *MR_REAL(void *state, uint32_t pc, void *memory);

#define MR_MEMMAN   0x01D19CACu   /* MemManFuncs *: +0 Allocate(size, file, line) cdecl (as sa2v_mods.c) */
#define MR_POOL     0x1000u       /* guest pool for messages that grew ("Circle" -> "Triangle"): ~10 strings in use */
#define MR_MSG_MAX  1024u         /* longest message read (the game's longest hint message is < 400 bytes) */
#define MR_LOG_MAX  40

unsigned sa2v_msgremap_patched, sa2v_msgremap_pooled;
static void (*mr_log)(const char *line);
static unsigned mr_logged;
static uint32_t mr_pool, mr_pool_used;
static int mr_pool_failed;

extern void (*sa2v_lightdash_log)(const char *line) __attribute__((weak));
static unsigned mr_live_features(void) {
    return sa2v_mr_features(sa2v_opt.light_dash_tri && &sa2v_lightdash_log, 0);
}

void sa2v_msgremap_init(void (*log)(const char *line)) {
    mr_log = log;
    if (!mr_log) return;
    char m[160];
    snprintf(m, sizeof m, "MSGREMAP on: light_dash_tri %d (%u prompts)", sa2v_opt.light_dash_tri, sa2v_mr_nrules);
    mr_log(m);
}

/* a copy of s (n bytes with the NUL) in the guest pool; identical strings share one copy, so repeated stage loads use no
 * more room. 0 = no pool (allocation failed or full: the message keeps the game's text). */
static uint32_t mr_pool_store(void *state, uint8_t *g, const char *s, uint32_t n) {
    for (uint32_t o = 0; o < mr_pool_used;) {
        const char *p = (const char *)g + mr_pool + o;
        const uint32_t l = (uint32_t)strlen(p) + 1u;
        if (l == n && !memcmp(p, s, n)) return mr_pool + o;
        o += l;
    }
    if (!mr_pool && !mr_pool_failed) {
        const uint32_t mm = GM32(g, MR_MEMMAN);
        const uint32_t args[3] = { MR_POOL + 4u, 0, 0 };
        const uint32_t p = mm ? gc_call(state, GM32(g, mm), NULL, 3, args) : 0;
        if (p < 0x10000u) mr_pool_failed = 1;
        else { gc_wr32(g + p, 0x12345678u); mr_pool = p + 4u; }   /* the game's allocation tag, as sa2v_mods.c writes it */
    }
    if (!mr_pool || mr_pool_used + n > MR_POOL) return 0;
    memcpy(g + mr_pool + mr_pool_used, s, n);
    const uint32_t at = mr_pool + mr_pool_used;
    mr_pool_used += n;
    return at;
}

static __attribute__((noinline)) void *mr_on(void *state, uint32_t pc, void *memory, unsigned feat) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t path_va = gc_rd32(s + GC_EAX), count_va = GM32(g, gc_rd32(s + GC_ESP) + 4u);
    char path[96] = { 0 };
    if (path_va >= 0x10000u) for (unsigned i = 0; i + 1 < sizeof path && g[path_va + i]; i++) path[i] = (char)g[path_va + i];
    void *r = MR_REAL(state, pc, memory);
    g = (uint8_t *)r;
    const uint32_t table = gc_rd32(s + GC_EAX);
    char base[40], lang = 0;
    if (table < 0x10000u || !sa2v_mr_parse_path(path, base, sizeof base, &lang)) return r;
    const uint32_t count = count_va >= 0x10000u ? GM32(g, count_va) : 0;
    if (!count || count > 4096u) return r;
    unsigned changed = 0, pooled = 0, failed = 0;
    char what[160]; size_t wn = 0; what[0] = 0;
    for (unsigned k = 0; k < sa2v_mr_nrules; k++) {
        const sa2v_mr_rule *ru = &sa2v_mr_rules[k];
        if (!(ru->feature & feat) || strcmp(ru->file, base) || (uint32_t)ru->index >= count) continue;
        const uint32_t ptr = GM32(g, table + 4u * (uint32_t)ru->index);
        if (ptr < 0x10000u) continue;
        char in[MR_MSG_MAX], out[MR_MSG_MAX + 128];
        uint32_t len = 0;
        while (len < MR_MSG_MAX - 1u && g[ptr + len]) { in[len] = (char)g[ptr + len]; len++; }
        if (g[ptr + len]) continue;                              /* no NUL within MR_MSG_MAX: not a message, leave it */
        in[len] = 0;
        int sw;
        const int n = sa2v_mr_edit(ru, lang, in, out, sizeof out, &sw);
        if (n <= 0) continue;
        if ((uint32_t)n <= len) memcpy(g + ptr, out, (size_t)n + 1u);      /* not longer: in place */
        else {
            const uint32_t p = mr_pool_store(state, g, out, (uint32_t)n + 1u);
            if (!p) { failed++; continue; }
            gc_wr32(g + table + 4u * (uint32_t)ru->index, p);
            pooled++; sa2v_msgremap_pooled++;
        }
        changed++; sa2v_msgremap_patched++;
#if !defined(__arm__)   /* host evidence: SA2V_MSGREMAP_TRACE=1 reads the message back through the game's table */
        if (mr_log && getenv("SA2V_MSGREMAP_TRACE")) {
            const uint32_t q = GM32(g, table + 4u * (uint32_t)ru->index);
            char m[600]; size_t o = (size_t)snprintf(m, sizeof m, "MSGREMAP trace %s #%d @0x%08x: ", path, ru->index, q);
            for (uint32_t j = 0; g[q + j] && o + 4 < sizeof m; j++) {
                const unsigned char c = g[q + j];
                if (c == '\n') { m[o++] = '/'; } else if (c == 0x07) { m[o++] = '|'; } else if (c == 0x0C) { m[o++] = '^'; } else m[o++] = (char)c;
            }
            m[o] = 0; mr_log(m);
        }
#endif
        if (wn + 8 < sizeof what) wn += (size_t)snprintf(what + wn, sizeof what - wn, "%s%d->%s", wn ? " " : "", ru->index,
                                                          lang == 'e' ? sa2v_mr_ps_name(ru->target) : (ru->target == 'Y' ? "Y" : "X"));
        if (wn >= sizeof what) wn = sizeof what - 1;
    }
    if (mr_log && (changed || failed) && mr_logged < MR_LOG_MAX) {
        mr_logged++;
        char m[320];
        snprintf(m, sizeof m, "MSGREMAP %s: %u prompt(s) changed [%s], %u via pool (%u/%u bytes)%s", path, changed, what, pooled,
                 mr_pool_used, MR_POOL, failed ? (mr_pool_failed ? ", pool allocation FAILED: kept" : ", pool full: kept") : "");
        mr_log(m);
    }
    return r;
}

__attribute__((used)) void *MR_WRAP(void *state, uint32_t pc, void *memory) {
    const unsigned feat = mr_live_features();
    if (__builtin_expect(!feat, 1)) return MR_REAL(state, pc, memory);
    return mr_on(state, pc, memory, feat);
}
#endif
