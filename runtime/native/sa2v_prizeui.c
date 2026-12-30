/* sa2v_prizeui.c: see sa2v_prizeui.h. */
#include "sa2v_ui_text.h"
#include "sa2v_prizeui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const sa2v_pz_portrait_keys[PZ_PORTRAITS] = { "character.chaos", "character.tikal", "character.chaowalker", "character.darkchaowalker" };

static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
int pz_parse_reg(const uint8_t *b, unsigned long n, pz_regions *o) {
    if (!b || !o || n < 12 || memcmp(b, "PZR1", 4)) return 0;
    const unsigned ns = rd16(b + 4) | rd16(b + 6) << 16, np = rd16(b + 8) | rd16(b + 10) << 16;
    if (ns != PZ_COUNT || np < 1 || np > PZ_MAX_PAGES || n < 12ul + np * 4ul + ns * 14ul) return 0;
    const uint8_t *p = b + 12;
    for (unsigned i = 0; i < np; i++, p += 4) { o->pw[i] = (uint16_t)rd16(p); o->ph[i] = (uint16_t)rd16(p + 2); if (!o->pw[i] || !o->ph[i]) return 0; }
    for (unsigned i = 0; i < ns; i++, p += 14) {
        pz_region *r = &o->spr[i];
        r->page = (uint16_t)rd16(p); r->x = (uint16_t)rd16(p + 2); r->y = (uint16_t)rd16(p + 4); r->w = (uint16_t)rd16(p + 6); r->h = (uint16_t)rd16(p + 8);
        r->adv = (int16_t)rd16(p + 10); r->cy = (int16_t)rd16(p + 12);
        if (r->page >= np || !r->w || !r->h || r->x + r->w > o->pw[r->page] || r->y + r->h > o->ph[r->page]) return 0;
    }
    o->npages = (int)np;
    return 1;
}

static int glyph_of(int font, char c) {
    if (font == 0) {
        if (c >= '0' && c <= '9') return PZ_FY0 + (c - '0');
        if (c == 'x') return PZ_FY0 + 10;
        if (c == '+') return PZ_FY0 + 11;
        if (c == ',') return PZ_FY0 + 12;
        return -1;
    }
    if (font == 2) return c >= '0' && c <= '9' ? PZ_FD0 + (c - '0') : c == ',' ? PZ_FD0 + 10 : -1;
    if (font == 3) { if (c >= 'a' && c <= 'z') c = (char)(c - 32); return c >= PZ_RN_FIRST && c < PZ_RN_FIRST + PZ_RN_N ? PZ_RN0 + (c - PZ_RN_FIRST) : -1; }
    if (font == 4) return c >= 33 && c <= 126 ? PZ_NG0 + (c - 33) : -1;   /* gold 22 px name font (rw4) */
    if (font == 5) return c >= 33 && c <= 126 ? PZ_MF0 + (c - 33) : -1;   /* the shop's message font (pt1204 K) */
    if (font == 6) return c >= 33 && c <= 126 ? PZ_RS_FBI0 + (c - 33) : -1;   /* Arial Bold Italic 22 px white (reskin1215) */
    return c >= 33 && c <= 126 ? PZ_FW0 + (c - 33) : -1;
}
#define SPACE_ADV(font) ((font) == 0 ? 10 : (font) == 2 ? 8 : (font) == 3 ? 9 : (font) == 4 ? 7 : (font) == 5 ? 9 : (font) == 6 ? 6 : 6)

int pz_text_w(const pz_regions *r, int font, const char *s) {
    int w = 0;
    for (; *s; s++) { const int g = glyph_of(font, *s); w += g < 0 ? SPACE_ADV(font) : r->spr[g].adv; }
    return w;
}
int pz_text(const pz_regions *r, int font, int x, int cy, const char *s, uint32_t argb, pz_sprite *out, int n, int cap) {
    for (; *s; s++) {
        const int g = glyph_of(font, *s);
        if (g < 0) { x += SPACE_ADV(font); continue; }
        if (n < cap) { const pz_region *q = &r->spr[g]; out[n].spr = (uint16_t)g; out[n].x = (int16_t)(x - PZ_GLYPH_PAD); out[n].y = (int16_t)(cy - q->cy); out[n].w = (int16_t)q->w; out[n].h = (int16_t)q->h; out[n].argb = argb; out[n].cl = out[n].ct = out[n].cr = out[n].cb = 0; n++; }
        x += r->spr[g].adv;
    }
    return n;
}

void pz_count_text(unsigned n, char *b, unsigned cap) { snprintf(b, cap, "x%u", n); }
void pz_ring_text(unsigned n, char *b, unsigned cap) {
    if (n >= 1000) snprintf(b, cap, "+%u,%03u", n / 1000, n % 1000); else snprintf(b, cap, "+%u", n);
}
void pz_loss_text(const sa2v_prize_t *p, char *b, unsigned cap) {
    static const char *const nm[4] = { SA2V_TEXT("Swim", "Nage"), SA2V_TEXT("Fly", "Vol"), SA2V_TEXT("Run", "Course"), SA2V_TEXT("Power", "Force") };
    unsigned o = 0; b[0] = 0;
    for (int i = 0; i < 4; i++) if (p->drives[i]) o += (unsigned)snprintf(b + o, o < cap ? cap - o : 0, "%sx%u %s", o ? ", " : "", p->drives[i], nm[i]);
    if (p->rings) {
        char t[16]; if (p->rings >= 1000) snprintf(t, sizeof t, "%u,%03u", p->rings / 1000, p->rings % 1000); else snprintf(t, sizeof t, "%u", p->rings);
        o += (unsigned)snprintf(b + o, o < cap ? cap - o : 0, "%s%s Rings", o ? ", " : "", t);
    }
    if (!o) snprintf(b, cap, "-");
}

static int put(pz_sprite *o, int n, int cap, int spr, const pz_regions *r, int x, int y, int w, int h, uint32_t argb) {
    if (n < cap) { (void)r; o[n].spr = (uint16_t)spr; o[n].x = (int16_t)x; o[n].y = (int16_t)y; o[n].w = (int16_t)w; o[n].h = (int16_t)h; o[n].argb = argb; o[n].cl = o[n].ct = o[n].cr = o[n].cb = 0; n++; }
    return n;
}
#define WHITE 0xFFFFFFFFu
#define YELLOW 0xFFFFDE28u
#define LOSS_COL 0xFFBED2F0u

/* ---- the compact select-screen window (Jast: the full-size window covered key info and the unlock row overflowed). Everything is a scaled copy
 * of the baked pieces: a 2-column grid of drive cells (icon, count, short name), one ring line, the loss line in small text, the unlock row
 * inside the panel (portrait, two short lines), no header. Right-aligned at x 944, top PZ_WIN_TOP. Text shrinks to fit its line. */
static int sc(int v, float k) { const int r = (int)(v * k + 0.5f); return r < 1 ? 1 : r; }
static int text_w_s(const pz_regions *r, int font, const char *s, float k) {
    int w = 0;
    for (; *s; s++) { const int g = glyph_of(font, *s); w += g < 0 ? sc(SPACE_ADV(font), k) : sc(r->spr[g].adv, k); }
    return w;
}
static int text_s(const pz_regions *r, int font, int x, int cy, const char *s, uint32_t argb, float k, pz_sprite *o, int n, int cap) {
    for (; *s; s++) {
        const int g = glyph_of(font, *s);
        if (g < 0) { x += sc(SPACE_ADV(font), k); continue; }
        const pz_region *q = &r->spr[g];
        if (n < cap) { o[n].spr = (uint16_t)g; o[n].x = (int16_t)(x - sc(PZ_GLYPH_PAD, k)); o[n].y = (int16_t)(cy - sc(q->cy, k)); o[n].w = (int16_t)sc(q->w, k); o[n].h = (int16_t)sc(q->h, k); o[n].argb = argb; o[n].cl = o[n].ct = o[n].cr = o[n].cb = 0; n++; }
        x += sc(q->adv, k);
    }
    return n;
}
int pz_text_scaled_w(const pz_regions *r, int font, const char *s, float k) { return text_w_s(r, font, s, k); }
int pz_text_scaled(const pz_regions *r, int font, int x, int cy, const char *s, uint32_t argb, float k, pz_sprite *out, int n, int cap) {
    return text_s(r, font, x, cy, s, argb, k, out, n, cap);
}

/* ---- the card kit (Rewards card variant B, Jast 2026-11-13) */
int pz_card(const pz_regions *r, int x, int y, int w, int h, int blue, int head, pz_sprite *o, int n, int cap) {
    const int c = PZ_CARD_C;
    const int xs[3] = { x, x + c, x + w - c }, ws[3] = { c, w - 2 * c, c };
    const int ys[3] = { y, y + c, y + h - c }, hs[3] = { c, h - 2 * c, c };
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) n = put(o, n, cap, PZ_CARD0 + 3 * j + i, r, xs[i], ys[j], ws[i], hs[j], WHITE);
    const int b0 = blue ? PZ_BAR_B0 : PZ_BAR_O0, bx = x + 2, bw = w - 4, by = y + 2;
    n = put(o, n, cap, b0, r, bx, by, PZ_BAR_CAP, PZ_BAR_H, WHITE);
    n = put(o, n, cap, b0 + 1, r, bx + PZ_BAR_CAP, by, bw - 2 * PZ_BAR_CAP, PZ_BAR_H, WHITE);
    n = put(o, n, cap, b0 + 2, r, bx + bw - PZ_BAR_CAP, by, PZ_BAR_CAP, PZ_BAR_H, WHITE);
    if (head >= 0 && head < PZ_COUNT) { const pz_region *q = &r->spr[head]; n = put(o, n, cap, head, r, x + 12 - PZ_LABEL_PAD, by + PZ_BAR_H / 2 + 1 - q->cy, q->w, q->h, WHITE); }
    return n;
}
int pz_pframe(const pz_regions *r, int x, int y, int size, int *inset, pz_sprite *o, int n, int cap) {
    int in = size * 4 / PZ_PFRAME_PX; if (in < 1) in = 1;
    if (inset) *inset = in;
    return put(o, n, cap, PZ_PFRAME, r, x, y, size, size, WHITE);
}
int pz_sparkle(const pz_regions *r, int cx, int cy, int half, unsigned tick, pz_sprite *o, int n, int cap) {
    for (int k = 0; k < PZ_SPARKLES; k++) {
        const float t = (float)tick, a = t * 0.045f + (float)k * (2.0f * 3.14159265f / 3.0f);
        const float pulse = 0.5f + 0.5f * sinf(t * 0.11f + (float)k * 2.1f);
        const float rad = (float)half * (0.74f + 0.06f * sinf(t * 0.07f + (float)k));
        int sz = (int)((float)half * (0.30f + 0.26f * pulse) + 0.5f); if (sz < 4) sz = 4;
        const uint32_t alpha = 110u + (uint32_t)(145.0f * pulse);
        n = put(o, n, cap, PZ_STAR, r, cx + (int)(rad * cosf(a)) - sz / 2, cy + (int)(rad * sinf(a)) - sz / 2, sz, sz, (alpha << 24) | 0x00FFF0A0u);
    }
    return n;
}
int pz_tag(const pz_regions *r, int spr, int x, int y, int maxw, int *wout, int *hout, pz_sprite *o, int n, int cap) {
    int w = r->spr[spr].w, h = r->spr[spr].h;
    if (maxw > 0 && w > maxw) { h = (h * maxw + w / 2) / w; w = maxw; }
    if (wout) *wout = w; if (hout) *hout = h;
    return put(o, n, cap, spr, r, x, y, w, h, WHITE);
}

int pz_tagbar(const pz_regions *r, int bar0, int spr, int x0, int y, int W, pz_sprite *o, int n, int cap) {
    /* full-width rounded bar (card width, 2 px in from each edge like the header bar): cap / stretch / cap, the text-only tag sprite centred on it */
    const int bh = r->spr[bar0].h, bx = x0 + 2, bw = W - 4, bc = r->spr[bar0].w;
    n = put(o, n, cap, bar0, r, bx, y, bc, bh, WHITE);
    n = put(o, n, cap, bar0 + 1, r, bx + bc, y, bw - 2 * bc, bh, WHITE);
    n = put(o, n, cap, bar0 + 2, r, bx + bw - bc, y, bc, bh, WHITE);
    { const int tw0 = r->spr[spr].w, maxw = bw - 8;
      n = pz_tag(r, spr, x0 + (W - (tw0 > maxw ? maxw : tw0)) / 2, y, maxw, NULL, NULL, o, n, cap); }
    return n;
}

/* The unlock row of the select column and the popup (same look as the Rewards card): rule, the reward UI tag, then a gold-framed portrait with
 * "Unlocks" and the unlock's name (wrapped to two lines when it does not fit) next to it, a sparkle on the portrait. Returns the new count; the
 * row is UNLOCK_H high. */
#define UNLOCK_H 67
#define UNLOCK_F 36
static int unlock_row(const pz_regions *r, const pz_view *v, int x0, int yy, int W, int pad, const char *head, pz_sprite *o, int n, int cap) {
    /* the reward UI bar spans the full width of the window (Jast 2026-11-13) */
    const int by = yy + 4, bh = r->spr[PZ_TAG_BAR0].h;
    n = pz_tagbar(r, PZ_TAG_BAR0, PZ_TAG_UNLOCK, x0, by, W, o, n, cap);
    const int fy = by + bh + 3, mid = fy + UNLOCK_F / 2;
    int tx = x0 + pad;
    if (v->portrait >= 0 && v->portrait < PZ_PORTRAITS && r->spr[PZ_PORT0 + v->portrait].w > 8) {
        int in; n = pz_pframe(r, tx, fy, UNLOCK_F, &in, o, n, cap);
        n = put(o, n, cap, PZ_PORT0 + v->portrait, r, tx + in, fy + in, UNLOCK_F - 2 * in, UNLOCK_F - 2 * in, WHITE);
        n = pz_sparkle(r, tx + UNLOCK_F / 2, mid, UNLOCK_F / 2, v->tick, o, n, cap);
        tx += UNLOCK_F + 6;
    }
    const int ta = x0 + W - pad - tx;
    char name[40], l[4][40]; snprintf(name, sizeof name, "%.30s", v->unlock ? v->unlock : "");
    int nl = 0; const float K = PZ_UNLOCK_NAME_K;
    if (text_w_s(r, 1, name, K) > ta) {   /* two lines, split at the space that makes the wider line narrowest */
        int best = -1, bw = 1 << 30, len = (int)strlen(name);
        for (int i = 1; i < len - 1; i++) {
            if (name[i] != ' ') continue;
            char a[40], c[40]; snprintf(a, sizeof a, "%.*s", i, name); snprintf(c, sizeof c, "%s", name + i + 1);
            const int wa = text_w_s(r, 1, a, K), wc = text_w_s(r, 1, c, K), m = wa > wc ? wa : wc;
            if (m < bw) { bw = m; best = i; }
        }
        if (best > 0) { snprintf(l[0], 40, "%.*s", best, name); snprintf(l[1], 40, "%s", name + best + 1); nl = 2; }
    }
    if (!nl) { snprintf(l[0], 40, "%s", name); nl = 1; }
    for (int i = nl; i > 0; i--) memcpy(l[i], l[i - 1], 40);   /* the small heading goes first */
    snprintf(l[0], 40, "%s", head); nl++;
    const int pitch = nl == 3 ? 12 : 15; int cy = mid - (nl - 1) * pitch / 2;
    for (int i = 0; i < nl; i++, cy += pitch)   /* every name line at the ONE scale K (no per-name shrinking), the heading at 0.62 */
        n = text_s(r, 1, tx, cy + 1, l[i], i == 0 ? WHITE : YELLOW, i == 0 ? 0.62f : K, o, n, cap);
    return n;
}

static void pz_upper(const char *s, char *out, unsigned cap) {
    unsigned i = 0;
    for (; s && s[i] && i + 1 < cap; i++) out[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    out[i] = 0;
}
static void pz_fmt_num(int val, char *out, unsigned cap) {
    if (val < 0) val = 0;
    if (val >= 1000000) snprintf(out, cap, "%d,%03d,%03d", val / 1000000, val / 1000 % 1000, val % 1000);
    else if (val >= 1000) snprintf(out, cap, "%d,%03d", val / 1000, val % 1000);
    else snprintf(out, cap, "%d", val);
}
static int pz_fit_fbi(const pz_regions *r, const char *s, float k0, int avail, float *kout) {
    float k = k0;
    int tw = text_w_s(r, 6, s, k);
    for (int i = 0; i < 16 && tw > avail && k > 0.25f; i++) {
        k *= (float)avail / (float)tw * 0.98f;
        tw = text_w_s(r, 6, s, k);
    }
    if (kout) *kout = k;
    return tw;
}
static int pz_draw_card_box(const pz_regions *r, int x, int y, int pic, int border, int port_spr, pz_sprite *o, int n, int cap) {
    const int side = pic + 2 * border + 2;
    n = put(o, n, cap, PZ_WHITE, r, x, y, side, side, RS_CARD_OUTLINE);
    n = put(o, n, cap, PZ_WHITE, r, x + 1, y + 1, side - 2, side - 2, RS_CARD_FRAME);
    if (port_spr >= 0) n = put(o, n, cap, port_spr, r, x + border + 1, y + border + 1, pic, pic, WHITE);
    return n;
}
static int pz_draw_rows(const pz_regions *r, const pz_view *v, int x0, int yy, int cw, int row_pitch, int ring_gap, pz_sprite *o, int *np, int cap) {
    static const int PRI[4] = { 3, 2, 0, 1 };
    static const char *const NM[4] = { SA2V_TEXT("SWIM", "NAGE"), SA2V_TEXT("FLY", "VOL"), SA2V_TEXT("RUN", "COURSE"), SA2V_TEXT("POWER", "FORCE") };
    int order[4], nd = 0;
    for (int p = 0; p < 4; p++) if (v->win.drives[PRI[p]]) order[nd++] = PRI[p];
    int n = *np; char t[32];
    const float k_cnt = 17.0f / 22.0f, k_nm = 14.0f / 22.0f;
    for (int i = 0; i < nd; i++, yy += row_pitch) {
        const int c = order[i];
        n = put(o, n, cap, PZ_DRV0 + c, r, x0 + 2, yy, 13, 22, WHITE);
        pz_count_text(v->win.drives[c], t, sizeof t);
        const int cy = yy + 11;
        n = text_s(r, 6, x0 + 21, cy, t, RS_YELLOW, k_cnt, o, n, cap);
        const int wcnt = text_w_s(r, 6, t, k_cnt);
        const int nx = (x0 + 21 + wcnt + 6 > x0 + 47) ? (x0 + 21 + wcnt + 6) : (x0 + 47);
        float kn = k_nm; pz_fit_fbi(r, NM[c], k_nm, x0 + cw - nx, &kn);
        n = text_s(r, 6, nx, cy, NM[c], WHITE, kn, o, n, cap);
    }
    /* ring row: clean ring icon (orange tile stripped) + yellow +N + white RINGS */
    { const int cy = yy + 11;
      n = put(o, n, cap, PZ_RS_RING, r, x0, yy, 20, 22, WHITE);
      pz_ring_text(v->win.rings, t, sizeof t);
      float kc = k_cnt, kn = k_nm;
      const int avail = cw - 23;
      const int wtot = text_w_s(r, 6, t, kc) + 6 + text_w_s(r, 6, "RINGS", kn);
      if (wtot > avail && wtot > 0) {
          const float s = (float)avail / (float)wtot * 0.96f;
          kc *= s; kn *= s;
      }
      n = text_s(r, 6, x0 + 23, cy, t, RS_YELLOW, kc, o, n, cap);
      const int wcnt = text_w_s(r, 6, t, kc);
      const int rx = (x0 + 23 + wcnt + 6 > x0 + 72) ? (x0 + 23 + wcnt + 6) : (x0 + 72);
      if (rx + text_w_s(r, 6, "RINGS", kn) > x0 + cw) {
          n = text_s(r, 6, x0 + 23 + wcnt + 5, cy, "RINGS", WHITE, kn, o, n, cap);
      } else {
          n = text_s(r, 6, rx, cy, "RINGS", WHITE, kn, o, n, cap);
      }
      yy += ring_gap; }
    *np = n;
    return yy;
}

/* ---- Chao results card (popup = 1, reskin1215: "YOU WON!" / "PRIZE", 196 wide at bottom-right (944, 452),
 * NO lose lines, 56 px unlock card + A Slam CLEARED stamp ONLY when v->unlock != NULL, RING TOTAL row). */
static int layout_compact(const pz_regions *r, const pz_view *v, pz_sprite *o, int cap, int *bx, int *by, int *bw, int *bh) {
    const int W = RS_CC_W;
    const int head_spr = v->won ? PZ_RS_H_YOUWON26 : PZ_RS_H_PRIZE26;
    const pz_region *hr = &r->spr[head_spr];
    const int word_h = hr->h > 0 ? hr->h : 30;
    const int head = word_h + 14;
    static const int PRI[4] = { 3, 2, 0, 1 };
    int nd = 0; for (int p = 0; p < 4; p++) if (v->win.drives[PRI[p]]) nd++;
    const int row_pitch = (nd >= 4 && v->unlock) ? 24 : RS_PZ_ROW_PITCH;
    int body_h = 6 + nd * row_pitch + 34;
    if (v->karate) body_h += 18;
    if (v->unlock) body_h += RS_CARD_SIDE(RS_CC_UNLOCK_PIC) + 10;
    if (v->show_total) body_h += 24;
    const int h = head + body_h + 8;
    const int x0 = 944 - W, y0 = PZ_POPUP_BOTTOM - h;
    const rs_slam sl = v->unlock ? rs_slam_eval(v->anim_ms) : (rs_slam){ 0, 1.0f, 1.0f, 0, 0, 0 };
    const int jx = sl.jolt_x, jy = sl.jolt_y;
    const int wx = x0 + jx, wy = y0 + jy;
    int n = 0;
    /* body band + heading + straight white underline + shadow */
    n = put(o, n, cap, PZ_RS_BAND, r, wx, wy, W, h, RS_ARGB(RS_BAND_ALPHA_WIN, 255, 255, 255));
    n = put(o, n, cap, head_spr, r, wx + 10, wy + 4, hr->w, hr->h, WHITE);
    const int uy = wy + 4 + word_h + 3;
    n = put(o, n, cap, PZ_WHITE, r, wx + 10, uy + 2, W - 20, RS_ULINE_H, RS_ULINE_SH_ARGB);
    n = put(o, n, cap, PZ_WHITE, r, wx + 10, uy, W - 20, RS_ULINE_H, RS_ULINE_ARGB);
    int yy = wy + head + 6;
    yy = pz_draw_rows(r, v, wx + 12, yy, W - 24, row_pitch, 34, o, &n, cap);
    if (v->karate) {
        float kr = 11.0f / 22.0f; pz_fit_fbi(r, SA2V_TEXT("+100 RINGS / ROUND", "+100 RINGS / MANCHE"), kr, W - 24, &kr);
        n = text_s(r, 6, wx + 12, yy + 7, SA2V_TEXT("+100 RINGS / ROUND", "+100 RINGS / MANCHE"), RS_YELLOW, kr, o, n, cap);
        yy += 18;
    }
    int upx = 0, upy = 0;
    if (v->unlock) {
        n = put(o, n, cap, PZ_WHITE, r, wx + 12, yy - 4, W - 24, 1, RS_ARGB(70, 255, 255, 255));
        const int ps = RS_CC_UNLOCK_PIC, side = RS_CARD_SIDE(ps);
        const int has_port = v->portrait >= 0 && v->portrait < PZ_PORTRAITS && r->spr[PZ_PORT0 + v->portrait].w > 8;
        n = pz_draw_card_box(r, wx + 12, yy + 2, ps, RS_CARD_BORDER, has_port ? PZ_PORT0 + v->portrait : -1, o, n, cap);
        upx = wx + 12 + RS_CARD_PIC_OFF; upy = yy + 2 + RS_CARD_PIC_OFF;
        const int tx = wx + 12 + side + 10, tavail = wx + W - 8 - tx;
        const pz_region *ks = &r->spr[PZ_RS_K_SHOP8], *lu = &r->spr[PZ_RS_LBL_UNLOCKS8];
        int ksw = ks->w, ksh = ks->h; if (ksw > tavail && ksw > 0) { ksh = (ksh * tavail + ksw / 2) / ksw; ksw = tavail; }
        n = put(o, n, cap, PZ_RS_K_SHOP8, r, tx, yy + 4, ksw, ksh, WHITE);
        n = put(o, n, cap, PZ_RS_LBL_UNLOCKS8, r, tx, yy + 22, lu->w, lu->h, WHITE);
        char unm[48]; pz_upper(v->unlock ? v->unlock : "", unm, sizeof unm);
        float kn = 18.0f / 22.0f; pz_fit_fbi(r, unm, kn, tavail + 2, &kn);
        const int base_cy = sc(r->spr[PZ_RS_FBI0 + ('A' - 33)].cy, kn);
        n = text_s(r, 6, tx - 2, yy + 34 + base_cy, unm, WHITE, kn, o, n, cap);
        yy += side + 10;
    }
    if (v->show_total) {
        n = put(o, n, cap, PZ_WHITE, r, wx + 12, yy - 2, W - 24, 1, RS_ARGB(70, 255, 255, 255));
        const pz_region *ft = &r->spr[PZ_RS_F_TOTAL];
        n = put(o, n, cap, PZ_RS_F_TOTAL, r, wx + 12, yy + 10 - ft->h / 2, ft->w, ft->h, WHITE);
        char tt[24]; pz_fmt_num(v->total, tt, sizeof tt);
        float kt = 15.0f / 22.0f; const int maxw = W - 24 - ft->w - 6;
        const int tw = pz_fit_fbi(r, tt, kt, maxw > 24 ? maxw : 24, &kt);
        n = text_s(r, 6, wx + W - 12 - tw, yy + 10, tt, RS_YELLOW, kt, o, n, cap);
    }
    /* A Slam CLEARED stamp ONLY when v->unlock != NULL (Jast 16:22 + 12-16: centred on 56 px portrait, unclipped while slamming) */
    if (v->unlock && sl.visible) {
        const pz_region *st = &r->spr[PZ_STAMP_CLEARED];
        if (st->w > 0 && st->h > 0) {
            const int sw0 = st->w * RS_CC_STAMP_K100 / 100, sh0 = st->h * RS_CC_STAMP_K100 / 100;
            int scx, scy;
            rs_stamp_centre(upx, upy, RS_CC_UNLOCK_PIC, sw0, sh0, wx, wy + head, &scx, &scy);
            const int cw = sc(sw0, sl.scale), ch = sc(sh0, sl.scale);
            const uint32_t a = (uint32_t)(sl.alpha * 255.0f + 0.5f);
            n = put(o, n, cap, PZ_STAMP_CLEARED, r, scx - cw / 2, scy - ch / 2, cw, ch, ((a > 255u ? 255u : a) << 24) | 0x00FFFFFFu);
        }
    }
    if (bx) *bx = x0; if (by) *by = y0; if (bw) *bw = W; if (bh) *bh = h;
    return n;
}

/* ---- Chao PRIZE select-screen column (race and karate, reskin1215: 156 wide at PZ_WIN_X = 790,
 * square teal band, SOC PRIZE heading + underline, drives, clean ring, navy unlock chip, IF YOUR CHAO LOSES, 10 px bottom pad). */
static int layout_narrow(const pz_regions *r, const pz_view *v, pz_sprite *o, int cap, int *bx, int *by, int *bw, int *bh) {
    const int W = PZ_WIN_W, PAD = 10, cw = W - 2 * PAD;
    const pz_region *hr = &r->spr[PZ_RS_H_PRIZE28];
    const int word_h = hr->h > 0 ? hr->h : 32;
    const int head = word_h + 14;
    static const int PRI[4] = { 3, 2, 0, 1 };
    int nd = 0; for (int p = 0; p < 4; p++) if (v->win.drives[PRI[p]]) nd++;
    const int row_pitch = (nd >= 4 && v->karate && v->unlock && v->has_lose) ? 24 : RS_PZ_ROW_PITCH;
    char lt[96], ult[96]; lt[0] = 0; ult[0] = 0;
    if (v->has_lose) {
        pz_loss_text(&v->lose, lt, sizeof lt);
        pz_upper(lt, ult, sizeof ult);
        /* keep lowercase 'x' in "x1 RUN" like the approved mockup */
        for (int i = 0; ult[i]; i++) if (ult[i] == 'X' && ult[i + 1] >= '0' && ult[i + 1] <= '9') ult[i] = 'x';
    }
    int body_h = 6 + nd * row_pitch + 32;
    if (v->karate) body_h += 18;
    if (v->unlock) body_h += 16 + 52;
    if (v->has_lose) body_h += 14 + 18;
    const int h = head + body_h + RS_PZ_PAD_BOTTOM;
    const int x0 = PZ_WIN_X, y0 = v->karate ? PZ_WIN_TOP_KARATE : PZ_WIN_TOP;
    int n = 0;
    n = put(o, n, cap, PZ_RS_BAND, r, x0, y0, W, h, RS_ARGB(RS_BAND_ALPHA_WIN, 255, 255, 255));
    n = put(o, n, cap, PZ_RS_H_PRIZE28, r, x0 + 8, y0 + 4, hr->w, hr->h, WHITE);
    const int uy = y0 + 4 + word_h + 3;
    n = put(o, n, cap, PZ_WHITE, r, x0 + 10, uy + 2, W - 20, RS_ULINE_H, RS_ULINE_SH_ARGB);
    n = put(o, n, cap, PZ_WHITE, r, x0 + 10, uy, W - 20, RS_ULINE_H, RS_ULINE_ARGB);
    int yy = y0 + head + 6;
    yy = pz_draw_rows(r, v, x0 + PAD, yy, cw, row_pitch, 32, o, &n, cap);
    if (v->karate) {
        float kr = 11.0f / 22.0f; pz_fit_fbi(r, SA2V_TEXT("+100 RINGS / ROUND", "+100 RINGS / MANCHE"), kr, cw, &kr);
        n = text_s(r, 6, x0 + PAD, yy + 7, SA2V_TEXT("+100 RINGS / ROUND", "+100 RINGS / MANCHE"), RS_YELLOW, kr, o, n, cap);
        yy += 18;
    }
    if (v->unlock) {
        const pz_region *ks = &r->spr[PZ_RS_K_SHOP9];
        n = put(o, n, cap, PZ_RS_K_SHOP9, r, x0 + PAD, yy, ks->w, ks->h, WHITE);
        yy += 16;
        /* navy rounded chip 44 px tall (3-piece: L cap 8, stretch M, R cap 8) */
        const int clw = r->spr[PZ_RS_CHIP_L].w > 0 ? r->spr[PZ_RS_CHIP_L].w : 8;
        const int crw = r->spr[PZ_RS_CHIP_R].w > 0 ? r->spr[PZ_RS_CHIP_R].w : 8;
        n = put(o, n, cap, PZ_RS_CHIP_L, r, x0 + PAD, yy, clw, 44, WHITE);
        n = put(o, n, cap, PZ_RS_CHIP_M, r, x0 + PAD + clw, yy, cw - clw - crw, 44, WHITE);
        n = put(o, n, cap, PZ_RS_CHIP_R, r, x0 + PAD + cw - crw, yy, crw, 44, WHITE);
        int tx = x0 + PAD + 8;
        if (v->portrait >= 0 && v->portrait < PZ_PORTRAITS && r->spr[PZ_PORT0 + v->portrait].w > 8) {
            n = pz_draw_card_box(r, x0 + PAD + 5, yy + 4, 32, 1, PZ_PORT0 + v->portrait, o, n, cap);
            tx = x0 + PAD + 46;
        }
        const pz_region *lu = &r->spr[PZ_RS_LBL_UNLOCKS8];
        n = put(o, n, cap, PZ_RS_LBL_UNLOCKS8, r, tx, yy + 8, lu->w, lu->h, WHITE);
        char unm[48]; pz_upper(v->unlock ? v->unlock : "", unm, sizeof unm);
        float kn = 14.0f / 22.0f; pz_fit_fbi(r, unm, kn, x0 + PAD + cw - 5 - tx, &kn);
        const int base_cy = sc(r->spr[PZ_RS_FBI0 + ('A' - 33)].cy, kn);
        n = text_s(r, 6, tx - 1, yy + 20 + base_cy, unm, WHITE, kn, o, n, cap);
        yy += 52;
    }
    if (v->has_lose) {
        const pz_region *fl = &r->spr[PZ_RS_F_LOSE];
        n = put(o, n, cap, PZ_RS_F_LOSE, r, x0 + PAD, yy, fl->w, fl->h, WHITE);
        yy += 14;
        float kl = 12.0f / 22.0f; pz_fit_fbi(r, ult, kl, cw, &kl);
        n = text_s(r, 6, x0 + PAD, yy + 8, ult, RS_GREY, kl, o, n, cap);
    }
    if (bx) *bx = x0; if (by) *by = y0; if (bw) *bw = W; if (bh) *bh = h;
    return n;
}

int pz_layout(const pz_regions *r, const pz_view *v, pz_sprite *o, int cap, int *bx, int *by, int *bw, int *bh) {
    return v->popup ? layout_compact(r, v, o, cap, bx, by, bw, bh)   /* results card: bottom right (944, 452) */
                    : layout_narrow(r, v, o, cap, bx, by, bw, bh);   /* select screens: right column */
}

int pz_hud_layout(const pz_regions *r, int rings, int dy, pz_sprite *o, int cap) {   /* dy: pixels the box is lifted up (entrance slide) */
    int n = 0; char t[24];
    if (rings < 0) rings = 0;
    if (rings >= 1000000) snprintf(t, sizeof t, "%d,%03d,%03d", rings / 1000000, rings / 1000 % 1000, rings % 1000);
    else if (rings >= 1000) snprintf(t, sizeof t, "%d,%03d", rings / 1000, rings % 1000); else snprintf(t, sizeof t, "%d", rings);
    const pz_region *L = &r->spr[PZ_RB_L], *M = &r->spr[PZ_RB_M], *R = &r->spr[PZ_RB_R];
    const int tw = pz_text_w(r, 2, t), mw = tw + 4 > M->w ? tw + 4 : M->w;   /* the cream strip is stretched to the digits */
    const int x = 18, y = 16 - dy;   /* top left, the stage HUD's margins (Jast 2026-11-07) */
    n = put(o, n, cap, PZ_RB_L, r, x, y, L->w, L->h, WHITE);
    n = put(o, n, cap, PZ_RB_M, r, x + L->w, y, mw, M->h, WHITE);
    n = put(o, n, cap, PZ_RB_R, r, x + L->w + mw, y, R->w, R->h, WHITE);
    n = pz_text(r, 2, x + L->w + (mw - tw) / 2 + 1, y + L->h / 2, t, WHITE, o, n, cap);
    return n;
}

int pz_hud_area_visible(int area) {
    return area == 1 || area == 2 || area == 3 || area == 7;
}

int pz_hud_kindergarten_hall(float x, float z) {
    /* Vita roomprobe samples (evidence/handoff-fixes-20261109/install-1949/posttest/log_prev.txt, area 6, player xyz every 2 s):
     * the hallway is a strip along x ~ 0 running z -13 .. 201 (arrival from the lobby at z 157.7, exit back to the lobby at z 201.3);
     * its side doors stand at x ~ 14..17 (z 75..80), and every room interior is a separate block far to the side
     * (x 42.7 .. 72.9, z -12 .. 56, one at y 100). Jast 2026-11-13: the counter must stay visible all along the hallway including the
     * door approaches and the Principal's end, and be hidden only inside the Principal's room, Doctor, Classroom and Black Market.
     * The old |x| <= 14, z <= 120 rectangle hid it on door approaches (x 14.2) and past z 120. Now: |x| <= 30 (between the door line
     * and the nearest room block at 42), z -40 .. 215, and not up in the y 100 room. HYPOTHESIS (no labelled room samples): rooms on
     * the -x side mirror the +x ones; verify with run.cfg chaoprize_debug=3 (hallway HUD boundary lines). */
    /* Jast 2026-11-13: also hide on the approach to the Principal's door. The roomprobe run ended its hallway walk at z -13.0 (the end
     * of the strip opposite the lobby); HYPOTHESIS: that end is the Principal's door, so the last 20 units (z < 8) are hidden. */
    return x >= -30.0f && x <= 30.0f && z >= 8.0f && z <= 215.0f;
}
int pz_hud_kindergarten_hall3(float x, float y, float z) { return y < 50.0f && pz_hud_kindergarten_hall(x, z); }
/* Room scenes (Principal's room, Doctor ...) park the player at the door while a fixed camera shows the room elsewhere (the 140-sample
 * dwell at the side door x 14.2 z 79.5); the hallway camera always follows within ~60. HYPOTHESIS: a camera more than 90 units from the
 * player means a room scene. cam = guest 0x01DCFF0C (the position the Chaos Drive spawner already uses). */
int pz_hud_kindergarten_hall_cam(float x, float y, float z, const float cam[3]) {
    if (!pz_hud_kindergarten_hall3(x, y, z)) return 0;
    const float dx = cam[0] - x, dy = cam[1] - y, dz = cam[2] - z;
    return dx * dx + dy * dy + dz * dz < 90.0f * 90.0f;
}

int pz_hud_area_transition(int previous_mode, int previous_area, int mode, int area) {
    return mode == 5 && (previous_mode != 5 || previous_area != area);
}

/* PT5b item 15 (Jast: "still stutter as you slightly flash down on that Chao World platform"; log pt5btest 574.234 / 520.691): the HUD's pack
 * was loaded on the first frame the HUD draws, 60 frames after arrival, while the lobby is already on screen (a 234 ms load, 555 ms of the
 * load loop with 17 Presents). Load it instead on an early stable frame while the game's screen fade quad still covers the picture.
 * The texlist belongs to this area + mode (prize_track drops it on any change), so this only moves the load earlier inside the same area;
 * the HUD still draws only after its own 60-frame settle. Not under the fade (no fade, or already faded in) = no early load: the old path. */
int pz_hud_preload_now(int mode, int level, int area, unsigned area_settled, int have_player, unsigned fade_alpha) {
    return mode == 5 && level == 90 && (pz_hud_area_visible(area) || area == 6) && have_player
        && area_settled >= PZ_PRELOAD_MIN_FRAMES && area_settled < PZ_PRELOAD_MAX_FRAMES && fade_alpha >= PZ_PRELOAD_FADE_MIN;
}

int pz_hud_preload_wait_spawn(int have_pos, float x, float y, float z, uint32_t status, unsigned area_settled) {
    if (!have_pos || area_settled >= PZ_PRELOAD_SPAWN_MAX) return 0;
    const int at_origin = x > -0.01f && x < 0.01f && y > -0.01f && y < 0.01f && z > -0.01f && z < 0.01f;
    return at_origin && !(status & 0x2u);
}

int pz_toast_dy(int slide, unsigned since_show, int closing, unsigned since_close) {
    if (closing) {   /* slide out: ease-in (accelerates) */
        if (since_close >= PZ_TOAST_MS) return -1;
        const float t = (float)since_close / (float)PZ_TOAST_MS, out = t * t;
        const float in_off = since_show >= PZ_TOAST_MS ? 0.0f : (1.0f - (1.0f - (1.0f - (float)since_show / PZ_TOAST_MS) * (1.0f - (float)since_show / PZ_TOAST_MS) * (1.0f - (float)since_show / PZ_TOAST_MS))) * (float)slide;
        const float from = in_off, to = (float)slide;   /* closing while still sliding in continues from where it is */
        return (int)(from + (to - from) * out + 0.5f);
    }
    if (since_show >= PZ_TOAST_MS) return 0;
    const float u = 1.0f - (float)since_show / (float)PZ_TOAST_MS;   /* ease-out cubic: fast first, slow end */
    return (int)((float)slide * u * u * u + 0.5f);
}
int pz_fade256(unsigned since) { return since >= PZ_FADE_MS ? 256 : (int)(256u * since / PZ_FADE_MS); }

int pz_warm_extra(const pz_regions *r, pz_sprite *o, int n, int cap) {
    static const int ids[] = { PZ_SHINE, PZ_STARW, PZ_GLOW, PZ_RINGFX, PZ_LBL_UNLOCKS, PZ_LBL_CLEAR, PZ_TAG_COSTUME_STD, PZ_NG0, PZ_TAG_PBAR0, PZ_TAG_BBAR0,
                               PZ_RS_BAND, PZ_RS_H_REWARD28, PZ_RS_H_PRIZE28, PZ_RS_H_YOUWON26, PZ_RS_K_UNLOCKS10, PZ_RS_TAG_SPEC10, PZ_RS_F_CLEAR, PZ_RS_RING, PZ_RS_CHIP_L, PZ_RS_FBI0 };
    for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++) {
        const pz_region *q = &r->spr[ids[i]];
        if (n < cap) { o[n].spr = (uint16_t)ids[i]; o[n].x = 400; o[n].y = 300; o[n].w = (int16_t)q->w; o[n].h = (int16_t)q->h; o[n].argb = 0xFFFFFFFFu; o[n].cl = o[n].ct = o[n].cr = o[n].cb = 0; n++; }
    }
    return n;
}
