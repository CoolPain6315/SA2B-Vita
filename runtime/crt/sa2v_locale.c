/* Locale, code page and string-conversion handlers: MultiByteToWideChar, WideCharToMultiByte, GetStringType,
 * LCMapString, GetLocaleInfo, IsValidLocale, EnumSystemLocalesA, GetCPInfo, CompareString, ...
 *
 * Ported from OpenSA2's runtime/sa2_imports.c (GPL-3.0, (C) 2026 kittycache). The data (Wine's locale and
 * code page tables) is OpenSA2's, copied unchanged into crt/opensa2/. Differences: guest memory goes through
 * rt->mem, the device-profile/recording plumbing and the SA2_*_BREAK falsifier switches are gone, and only the
 * native behaviour is kept. Code pages: 1252 (the ANSI page), 936 (the game selects "Chinese-simplified" in its
 * archive loaders), and ASCII-only for the rest of what locale data names; any other trap by name. */
#include "sa2v_rt.h"
#include "opensa2/sa2_locale.h"
#include "opensa2/sa2_codepage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)
#define WC_NO_BEST_FIT_CHARS 0x00000400u
#define MB_COMPOSITE         0x00000002u
#define MB_ERR_INVALID_CHARS 0x00000008u
#define WC_COMPOSITECHECK    0x00000200u
#define WC_KNOWN_FLAGS       0x000006F0u
#define MB_KNOWN_FLAGS       0x0000000Fu
#define LOCALE_RETURN_NUMBER 0x20000000u
#define LOCALE_RETURN_GENITIVE 0x10000000u
#define LOCALE_USE_CP_ACP    0x40000000u
#define LOCALE_NOUSEROVERRIDE 0x80000000u
#define LOCALE_SSHORTTIME    0x00000079u
#define LCID_INSTALLED 1u
#define LCID_SUPPORTED 2u
#define LCID_ALTERNATE_SORTS 4u
#define LCMAP_LOWERCASE 0x100u
#define LCMAP_UPPERCASE 0x200u
#define CP936_MAX_LEN 0x00100000u

static uint32_t resolve_cp(sa2v_rt *rt, uint32_t cp) {
    if (cp == 0u) return rt->acp;
    if (cp == 1u) return rt->oemcp;
    if (cp == 2u || cp == 3u) return rt->acp;
    return cp;
}
static void refuse_cp(sa2v_rt *rt, const char *what, uint32_t cp) {
    sa2v_trap(rt, "%s: code page %u is not implemented (this runtime has %u and 936)", what, cp, rt->acp);
}

H(h_GetACP) { (void)a; return rt->acp; }
H(h_GetOEMCP) { (void)a; return rt->oemcp; }
H(h_GetUserDefaultLCID) { (void)a; return rt->lcid; }
H(h_IsValidCodePage) {
    if (a[0] <= 3u) return 0;
    if (a[0] == rt->acp || a[0] == rt->oemcp || a[0] == SA2_CP936) return 1;
    refuse_cp(rt, "IsValidCodePage", a[0]);
    return 0;
}
H(h_GetCPInfo) {   /* CPINFO: UINT MaxCharSize; BYTE DefaultChar[2]; BYTE LeadByte[12] = 18 bytes */
    uint32_t cp = resolve_cp(rt, a[0]);
    int dbcs = cp == SA2_CP936;
    if (cp != rt->acp && !dbcs) { refuse_cp(rt, "GetCPInfo", cp); return 0; }
    if (!a[1]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_fill(rt, a[1], 0, 18);
    sa2v_wr32(rt, a[1], dbcs ? 2u : 1u);
    uint8_t d[2] = {'?', 0};
    sa2v_wr(rt, a[1] + 4u, d, 2);
    if (dbcs) { uint8_t lead[12]; sa2_cp936_lead_bytes(lead); sa2v_wr(rt, a[1] + 6u, lead, 12); }
    return 1;
}

static uint16_t rd16(sa2v_rt *rt, uint32_t addr) { return sa2v_rd16(rt, addr); }

/* a source of n units (or to NUL inclusive when len < 0) copied out of the guest; NULL on fault */
static void *cp936_source(sa2v_rt *rt, uint32_t va, int32_t len, unsigned width, uint32_t *n) {
    uint32_t count = (uint32_t)len;
    if (len < 0) {
        for (count = 0; count < CP936_MAX_LEN; count++) {
            uint8_t *p = sa2v_gp(rt, va + count * width, width);
            if (!p) return NULL;
            if (!p[0] && (width == 1u || !p[1])) { count++; break; }
        }
    }
    uint8_t *buf = malloc((size_t)count * width + 2u);
    if (!buf) return NULL;
    for (uint32_t i = 0; i < count * width; i++) { uint8_t *p = sa2v_gp(rt, va + i, 1); if (!p) { free(buf); return NULL; } buf[i] = *p; }
    *n = count;
    return buf;
}

static uint32_t mbtowc_936(sa2v_rt *rt, const uint32_t *a) {
    const uint32_t flags = a[1], src = a[2], dst = a[4];
    const int32_t srclen = (int32_t)a[3], dstlen = (int32_t)a[5];
    uint32_t n = 0, written = 0;
    if (!src || !srclen || (!dst && dstlen) || dstlen < 0) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    if (flags & ~MB_KNOWN_FLAGS) { sa2v_set_error(rt, SA2V_ERR_INVALID_FLAGS); return 0; }
    if (flags & MB_COMPOSITE) { sa2v_trap(rt, "MultiByteToWideChar(936, flags %#x): MB_COMPOSITE is not implemented", flags); return 0; }
    uint8_t *in = cp936_source(rt, src, srclen, 1u, &n);
    if (!in) { sa2v_trap(rt, "MultiByteToWideChar: source %#x unreadable", src); return 0; }
    if ((flags & MB_ERR_INVALID_CHARS) && sa2_cp936_invalid_chars(in, n)) { sa2v_set_error(rt, SA2_ERROR_NO_UNICODE_XLATE); free(in); return 0; }
    uint16_t *out = malloc(((size_t)dstlen + 1u) * 2u);
    if (!out) { free(in); sa2v_trap(rt, "MultiByteToWideChar(936): no host memory"); return 0; }
    int overflow = 0;
    written = sa2_cp936_mbtowc(in, n, out, (uint32_t)dstlen, &overflow);
    if (dstlen) for (uint32_t i = 0; i < written; i++) sa2v_wr16(rt, dst + 2u * i, out[i]);
    free(out); free(in);
    if (overflow) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
    return written;
}

static uint32_t wctomb_936(sa2v_rt *rt, const uint32_t *a) {
    const uint32_t flags = a[1], src = a[2], dst = a[4];
    const int32_t srclen = (int32_t)a[3], dstlen = (int32_t)a[5];
    uint32_t n = 0, written = 0;
    if (!src || !srclen || (!dst && dstlen) || dstlen < 0) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    if (flags & ~WC_KNOWN_FLAGS) { sa2v_set_error(rt, SA2V_ERR_INVALID_FLAGS); return 0; }
    if (flags & WC_COMPOSITECHECK) { sa2v_trap(rt, "WideCharToMultiByte(936, flags %#x): WC_COMPOSITECHECK is not implemented", flags); return 0; }
    uint8_t *raw = cp936_source(rt, src, srclen, 2u, &n);
    if (!raw) { sa2v_trap(rt, "WideCharToMultiByte: source %#x unreadable", src); return 0; }
    uint16_t *in = malloc((size_t)n * 2u + 2u);
    for (uint32_t i = 0; in && i < n; i++) in[i] = (uint16_t)(raw[2u * i] | (raw[2u * i + 1u] << 8));
    free(raw);
    uint16_t td = sa2_cp936_default();
    uint8_t defchar[2] = {(uint8_t)(td & 0xFFu), (uint8_t)(td >> 8)};
    if (a[6]) { uint8_t *d = sa2v_gp(rt, a[6], 2); if (d) { defchar[0] = d[0]; defchar[1] = d[1]; } }
    uint8_t *out = malloc((size_t)dstlen + 1u);
    if (!in || !out) { free(in); free(out); sa2v_trap(rt, "WideCharToMultiByte(936): no host memory"); return 0; }
    int used = 0, overflow = 0;
    written = sa2_cp936_wctomb(in, n, out, (uint32_t)dstlen, defchar, (flags & WC_NO_BEST_FIT_CHARS) != 0, &used, &overflow);
    if (dstlen && written) sa2v_wr(rt, dst, out, written);
    free(out); free(in);
    if (a[7]) sa2v_wr32(rt, a[7], (uint32_t)used);
    if (overflow) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
    return written;
}

H(h_WideCharToMultiByte) {   /* (cp, flags, wstr, cch, str, cb, defchar, usedflag) */
    uint32_t cp = resolve_cp(rt, a[0]);
    if (cp == SA2_CP936) return wctomb_936(rt, a);
    if (cp != rt->acp || cp != 1252) { refuse_cp(rt, "WideCharToMultiByte", cp); return 0; }
    int32_t cch = (int32_t)a[3];
    uint32_t src = a[2], dst = a[4], cb = a[5];
    uint8_t dflt = '?';
    if (a[6]) { uint8_t *d = sa2v_gp(rt, a[6], 1); if (d) dflt = *d; }
    uint32_t n = 0, used = 0;
    for (uint32_t i = 0;; i++) {
        if (cch >= 0 && (int32_t)i >= cch) break;
        uint16_t w = rd16(rt, src + i * 2u);
        if (rt->trapped) return 0;
        uint8_t b;
        int ok = (a[1] & WC_NO_BEST_FIT_CHARS) ? sa2_cp1252_from_wide(w, &b) : sa2_cp1252_best_fit(w, &b);
        if (!ok) { used = 1; b = dflt; }
        if (cb) {
            if (n >= cb) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
            sa2v_wr(rt, dst + n, &b, 1);
        }
        n++;
        if (cch < 0 && !w) break;
    }
    if (a[7]) sa2v_wr32(rt, a[7], used);
    return n;
}

H(h_MultiByteToWideChar) {   /* (cp, flags, str, cb, wstr, cch) */
    uint32_t cp = resolve_cp(rt, a[0]);
    if (cp == SA2_CP936) return mbtowc_936(rt, a);
    if (cp != rt->acp || cp != 1252) { refuse_cp(rt, "MultiByteToWideChar", cp); return 0; }
    int32_t cb = (int32_t)a[3];
    uint32_t src = a[2], dst = a[4], cch = a[5], n = 0;
    for (uint32_t i = 0;; i++) {
        if (cb >= 0 && (int32_t)i >= cb) break;
        uint8_t *p = sa2v_gp(rt, src + i, 1);
        if (!p) return 0;
        uint16_t w = sa2_cp1252_to_wide(*p);
        if (cch) {
            if (n >= cch) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
            sa2v_wr16(rt, dst + n * 2u, w);
        }
        n++;
        if (cb < 0 && !*p) break;
    }
    return n;
}

H(h_GetStringTypeW) {   /* (infoType, src, cch, out) CT_CTYPE1 only */
    if (a[0] != 1u) { sa2v_trap(rt, "GetStringTypeW: dwInfoType %#x is not CT_CTYPE1", a[0]); return 0; }
    int32_t cch = (int32_t)a[2];
    for (uint32_t i = 0;; i++) {
        if (cch >= 0 && (int32_t)i >= cch) break;
        uint16_t w = rd16(rt, a[1] + i * 2u);
        if (rt->trapped) return 0;
        uint16_t t = sa2_char_ctype1(w);
        if (!t) { sa2v_trap(rt, "GetStringTypeW: U+%04X is outside the characters this runtime has Wine's types for", w); return 0; }
        sa2v_wr16(rt, a[3] + i * 2u, t);
        if (cch < 0 && !w) break;
    }
    return 1;
}
H(h_GetStringTypeA) {   /* (locale, infoType, src, cch, out) through code page 1252 */
    if (a[1] != 1u) { sa2v_trap(rt, "GetStringTypeA: dwInfoType %#x is not CT_CTYPE1", a[1]); return 0; }
    int32_t cch = (int32_t)a[3];
    for (uint32_t i = 0;; i++) {
        if (cch >= 0 && (int32_t)i >= cch) break;
        uint8_t *p = sa2v_gp(rt, a[2] + i, 1);
        if (!p) return 0;
        sa2v_wr16(rt, a[4] + i * 2u, sa2_char_ctype1(sa2_cp1252_to_wide(*p)));
        if (cch < 0 && !*p) break;
    }
    return 1;
}

static uint32_t lcmap(sa2v_rt *rt, const uint32_t *a, int wide) {
    uint32_t flags = a[1], src = a[2], dst = a[4], cchdst = a[5];
    int32_t cchsrc = (int32_t)a[3];
    int up = (flags & LCMAP_UPPERCASE) != 0, low = (flags & LCMAP_LOWERCASE) != 0;
    if (!up && !low) { sa2v_trap(rt, "LCMapString%s: map flags %#x are not LCMAP_UPPERCASE/LOWERCASE", wide ? "W" : "A", flags); return 0; }
    uint32_t n = 0;
    for (uint32_t i = 0;; i++) {
        if (cchsrc >= 0 && (int32_t)i >= cchsrc) break;
        uint16_t w;
        if (wide) w = rd16(rt, src + 2u * i);
        else { uint8_t *p = sa2v_gp(rt, src + i, 1); w = p ? sa2_cp1252_to_wide(*p) : 0; }
        if (rt->trapped) return 0;
        uint16_t m;
        sa2_char_case(w, up, &m);
        if (cchdst) {
            if (n >= cchdst) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
            if (wide) sa2v_wr16(rt, dst + n * 2u, m);
            else { uint8_t b; if (!sa2_cp1252_best_fit(m, &b)) b = '?'; sa2v_wr(rt, dst + n, &b, 1); }
        }
        n++;
        if (cchsrc < 0 && !w) break;
    }
    return n;
}
H(h_LCMapStringW) { return lcmap(rt, a, 1); }
H(h_LCMapStringA) { return lcmap(rt, a, 0); }

/* CompareStringA/W(locale, flags, s1, len1, s2, len2) -> 1 less, 2 equal, 3 greater. NORM_IGNORECASE (1) folds
 * case with the same tables LCMapString uses; no other flag changes the ordering (code-unit order, not culture). */
static uint32_t compare_string(sa2v_rt *rt, const uint32_t *a, int wide) {
    int ic = (a[1] & 1u) != 0;
    int32_t l1 = (int32_t)a[3], l2 = (int32_t)a[5];
    for (uint32_t i = 0;; i++) {
        int e1 = l1 >= 0 && (int32_t)i >= l1, e2 = l2 >= 0 && (int32_t)i >= l2;
        uint16_t c1 = 0, c2 = 0;
        if (!e1) { if (wide) c1 = rd16(rt, a[2] + 2u * i); else { uint8_t *p = sa2v_gp(rt, a[2] + i, 1); c1 = p ? sa2_cp1252_to_wide(*p) : 0; } }
        if (!e2) { if (wide) c2 = rd16(rt, a[4] + 2u * i); else { uint8_t *p = sa2v_gp(rt, a[4] + i, 1); c2 = p ? sa2_cp1252_to_wide(*p) : 0; } }
        if (rt->trapped) return 0;
        if (e1 || (l1 < 0 && !c1)) e1 = 1;
        if (e2 || (l2 < 0 && !c2)) e2 = 1;
        if (e1 && e2) return 2;
        if (e1) return 1;
        if (e2) return 3;
        if (ic) { sa2_char_case(c1, 0, &c1); sa2_char_case(c2, 0, &c2); }
        if (c1 != c2) return c1 < c2 ? 1 : 3;
    }
}
H(h_CompareStringA) { return compare_string(rt, a, 0); }
H(h_CompareStringW) { return compare_string(rt, a, 1); }
H(h_lstrcmpA) {
    for (uint32_t i = 0;; i++) {
        uint8_t *p = sa2v_gp(rt, a[0] + i, 1), *q = sa2v_gp(rt, a[1] + i, 1);
        if (!p || !q) return 0;
        if (*p != *q) return *p < *q ? 0xFFFFFFFFu : 1u;
        if (!*p) return 0;
    }
}

/* ---- locale ---- */
H(h_IsValidLocale) { (void)rt; return (uint32_t)sa2_locale_valid(a[0]); }

static unsigned wide_to_cp(sa2v_rt *rt, uint32_t cp, uint16_t w, uint8_t out[2]) {
    if (cp == 1252u) { sa2_cp1252_best_fit(w, &out[0]); return 1; }
    if (cp == SA2_CP936) {
        uint16_t mb = sa2_cp936_table(w);
        if (mb >> 8) { out[0] = (uint8_t)(mb >> 8); out[1] = (uint8_t)(mb & 0xFFu); return 2; }
        out[0] = (uint8_t)mb; return 1;
    }
    if (w < 0x80u) { out[0] = (uint8_t)w; return 1; }
    sa2v_trap(rt, "GetLocaleInfoA: U+%04X through code page %u is not implemented", w, cp);
    out[0] = '?';
    return 1;
}

static uint32_t locale_info(sa2v_rt *rt, const uint32_t *a, int wide) {
    const uint32_t lctype = a[1], type = lctype & 0xFFFFu, dst = a[2];
    const int32_t len = (int32_t)a[3];
    sa2_locale_answer ans;
    uint32_t lcid = a[0], acp = 0, oemcp = 0;
    if (len < 0 || (len && !dst)) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    if (!wide && (type == LOCALE_SSHORTTIME || (lctype & LOCALE_RETURN_GENITIVE))) { sa2v_set_error(rt, SA2V_ERR_INVALID_FLAGS); return 0; }
    if (lctype & 0x0FFF0000u || (lctype & LOCALE_RETURN_GENITIVE)) { sa2v_trap(rt, "GetLocaleInfo(%#x, %#x): flag not implemented", a[0], lctype); return 0; }
    switch (lcid) {                                  /* NlsValidateLocale */
    case 0x0800u: case 0x0000u: case 0x0400u: case 0x0C00u: case 0x1000u: lcid = rt->lcid; break;
    case 0x1400u: sa2v_trap(rt, "GetLocaleInfo: the user's UI locale is not modelled"); return 0;
    default: if (!sa2_locale_valid(lcid)) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    }
    if (!sa2_locale_data(lcid, type, &ans)) { sa2v_trap(rt, "GetLocaleInfo%s(%#x, LCTYPE %#x): no Wine data for it", wide ? "W" : "A", lcid, type); return 0; }
    if (!sa2_locale_codepages(lcid, &acp, &oemcp)) { sa2v_trap(rt, "GetLocaleInfo: no code page for %#x", lcid); return 0; }
    if (acp == 65001u || (lctype & LOCALE_USE_CP_ACP)) acp = rt->acp;
    if (lctype & LOCALE_RETURN_NUMBER) {
        if (ans.kind != SA2_LOCALE_NUMBER) { sa2v_set_error(rt, SA2V_ERR_INVALID_FLAGS); return 0; }
        const uint32_t room = wide ? (uint32_t)len : (uint32_t)len / 2u;
        if (!room) return wide ? 2u : 4u;
        if (room < 2u) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
        sa2v_wr32(rt, dst, ans.value);
        return wide ? 2u : 4u;
    }
    if (wide) {
        const uint32_t need = ans.n + 1u;
        if (!len) return need;
        if ((uint32_t)len < need) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
        for (uint32_t i = 0; i < need; i++) sa2v_wr16(rt, dst + 2u * i, i < ans.n ? ans.w[i] : 0u);
        return need;
    }
    uint32_t need = 0, at = 0, i;
    for (i = 0; i <= ans.n; i++) { uint8_t b[2]; need += wide_to_cp(rt, acp, i < ans.n ? ans.w[i] : 0u, b); }
    if (!len) return need;
    for (i = 0; i <= ans.n; i++) {
        uint8_t b[2]; unsigned k = wide_to_cp(rt, acp, i < ans.n ? ans.w[i] : 0u, b);
        if (at + k > (uint32_t)len) break;
        sa2v_wr(rt, dst + at, b, k); at += k;
    }
    if (i <= ans.n) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return 0; }
    return need;
}
H(h_GetLocaleInfoA) { return locale_info(rt, a, 0); }
H(h_GetLocaleInfoW) { return locale_info(rt, a, 1); }

/* EnumSystemLocalesA(proc, flags): calls the guest callback with each LCID as an 8-hex-digit string (the CRT
 * parses it). Needs the guest_call hook; the string lives in a small runtime-arena buffer. */
H(h_EnumSystemLocalesA) {
    const uint32_t proc = a[0], flags = a[1] ? a[1] : LCID_SUPPORTED;
    if (flags & LCID_ALTERNATE_SORTS) { sa2v_trap(rt, "EnumSystemLocalesA(flags %#x): alternate sorts are not in the data", flags); return 0; }
    if (flags & (LCID_INSTALLED | LCID_SUPPORTED)) {
        if (!rt->hooks.guest_call) { sa2v_trap(rt, "EnumSystemLocalesA: no guest_call hook to run the callback"); return 0; }
        uint32_t name = sa2v_arena_alloc(rt, 16, 4);
        if (!name) { sa2v_trap(rt, "EnumSystemLocalesA: runtime arena full"); return 0; }
        for (uint32_t i = 0; i < sa2_locale_installed_count(); i++) {
            char text[16];
            snprintf(text, sizeof text, "%08x", sa2_locale_installed_at(i));
            sa2v_wr(rt, name, text, 9);
            if (!rt->hooks.guest_call(rt, proc, 1, &name)) break;
        }
    }
    return 1;
}

#define K "kernel32.dll"
const sa2v_binding sa2v_bind_locale[] = {
    {K, "GetACP", h_GetACP, SA2V_B_REAL}, {K, "GetOEMCP", h_GetOEMCP, SA2V_B_REAL},
    {K, "GetUserDefaultLCID", h_GetUserDefaultLCID, SA2V_B_REAL},
    {K, "IsValidCodePage", h_IsValidCodePage, SA2V_B_REAL}, {K, "GetCPInfo", h_GetCPInfo, SA2V_B_REAL},
    {K, "WideCharToMultiByte", h_WideCharToMultiByte, SA2V_B_REAL}, {K, "MultiByteToWideChar", h_MultiByteToWideChar, SA2V_B_REAL},
    {K, "GetStringTypeW", h_GetStringTypeW, SA2V_B_REAL}, {K, "GetStringTypeA", h_GetStringTypeA, SA2V_B_REAL},
    {K, "LCMapStringW", h_LCMapStringW, SA2V_B_REAL}, {K, "LCMapStringA", h_LCMapStringA, SA2V_B_REAL},
    {K, "CompareStringA", h_CompareStringA, SA2V_B_REAL}, {K, "CompareStringW", h_CompareStringW, SA2V_B_REAL},
    {K, "lstrcmpA", h_lstrcmpA, SA2V_B_REAL},
    {K, "IsValidLocale", h_IsValidLocale, SA2V_B_REAL},
    {K, "GetLocaleInfoA", h_GetLocaleInfoA, SA2V_B_REAL}, {K, "GetLocaleInfoW", h_GetLocaleInfoW, SA2V_B_REAL},
    {K, "EnumSystemLocalesA", h_EnumSystemLocalesA, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};
