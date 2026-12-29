/* USER32 wsprintf format language over guest memory (wvsprintfA). Behaviour after OpenSA2's runtime/sa2_format.c
 * (GPL-3.0, (C) 2026 kittycache): no floating point, output capped at 1023 characters, 32-bit arguments each taking one
 * dword of the guest va_list, %s ANSI / %S and %ls wide / %hs ANSI / %ws wide, %c/%C, %d %i %u %x %X %p, flags - # 0, width, precision. */
#include "sa2v_window.h"
#include <string.h>

#define CAP 1023u
typedef struct { char b[CAP + 1]; uint32_t n; } fout;
static void putc_(fout *o, char c) { if (o->n < CAP) o->b[o->n++] = c; }
static void padn(fout *o, char c, uint32_t n) { while (n-- && o->n < CAP) o->b[o->n++] = c; }

uint32_t sa2v_wvsprintf(sa2v_rt *rt, uint32_t out, uint32_t fmt, uint32_t ap) {
    fout o; o.n = 0;
    uint32_t f = fmt;
    for (;;) {
        uint8_t c; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; c = *p; }
        f++;
        if (!c) break;
        if (c != '%') { putc_(&o, (char)c); continue; }
        int left = 0, alt = 0, zero = 0; uint32_t width = 0, prec = 0; int has_prec = 0; char size = 0;
        uint8_t t; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; }
        if (t == '-') { left = 1; f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } }
        if (t == '#') { alt = 1; f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } }
        if (t == '0') { zero = 1; f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } }
        while (t >= '0' && t <= '9') { width = width * 10u + (uint32_t)(t - '0'); f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } }
        if (t == '.') { has_prec = 1; f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; }
            while (t >= '0' && t <= '9') { prec = prec * 10u + (uint32_t)(t - '0'); f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } } }
        if (t == 'l' || t == 'h' || t == 'w') { size = (char)t; f++; { uint8_t *p = sa2v_gp(rt, f, 1); if (!p) return 0; t = *p; } }
        if (!t) break;
        f++;
        char tmp[64]; uint32_t len = 0; const char *txt = tmp; int numeric = 0; int neg = 0;
        switch (t) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'p': {
            uint32_t v = sa2v_rd32(rt, ap); ap += 4;
            uint32_t base = (t == 'x' || t == 'X' || t == 'p') ? 16u : 10u;
            if ((t == 'd' || t == 'i') && (int32_t)v < 0) { neg = 1; v = 0u - v; }
            if (t == 'p') { zero = 1; if (!width) width = 8; }
            char d[32]; unsigned dn = 0;
            do { unsigned r = v % base; d[dn++] = (char)(r < 10 ? '0' + r : (t == 'x' ? 'a' : 'A') + (r - 10)); v /= base; } while (v);
            while (has_prec && dn < prec && dn < sizeof d) d[dn++] = '0';
            if (neg) tmp[len++] = '-';
            if (alt && base == 16 && t != 'p') { tmp[len++] = '0'; tmp[len++] = t == 'X' ? 'X' : 'x'; }
            while (dn) tmp[len++] = d[--dn];
            numeric = 1; break; }
        case 'c': case 'C': { uint32_t v = sa2v_rd32(rt, ap); ap += 4; tmp[0] = (char)(v & 0xFF); len = 1; break; }
        case 's': case 'S': {
            uint32_t p = sa2v_rd32(rt, ap); ap += 4;
            int wide = (t == 'S') ? (size != 'h') : (size == 'l' || size == 'w');
            static char sb[CAP + 1];
            if (!p) { strcpy(sb, "(null)"); }
            else if (wide) sa2v_rdwstr(rt, p, sb, sizeof sb); else sa2v_rdstr(rt, p, sb, sizeof sb);
            len = (uint32_t)strlen(sb);
            if (has_prec && len > prec) len = prec;
            txt = sb;
            { uint32_t pad = width > len ? width - len : 0;
              if (!left) padn(&o, ' ', pad);
              for (uint32_t i = 0; i < len; i++) putc_(&o, sb[i]);
              if (left) padn(&o, ' ', pad); }
            continue; }
        case '%': tmp[0] = '%'; len = 1; break;
        default: putc_(&o, '%'); putc_(&o, (char)t); continue;   /* unknown conversion: printed as text */
        }
        {
            uint32_t pad = width > len ? width - len : 0;
            if (left) { for (uint32_t i = 0; i < len; i++) putc_(&o, txt[i]); padn(&o, ' ', pad); }
            else if (numeric && zero && !has_prec) {
                uint32_t i = 0;
                if (len && txt[0] == '-') { putc_(&o, '-'); i = 1; }
                padn(&o, '0', pad);
                for (; i < len; i++) putc_(&o, txt[i]);
            } else { padn(&o, ' ', pad); for (uint32_t i = 0; i < len; i++) putc_(&o, txt[i]); }
        }
    }
    o.b[o.n] = 0;
    sa2v_wr(rt, out, o.b, o.n + 1u);
    return o.n;
}
