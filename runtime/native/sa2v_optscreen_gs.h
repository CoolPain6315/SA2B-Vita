/* sa2v_optscreen_gs.h: Game Settings UI renderer using gsui.pak. Included once by sa2v_optscreen.c. */
enum {
    GS_WX = 28, GS_WY = 78, GS_WW = 904, GS_WH = 410,
    GS_CAT_X = 16, GS_CAT_Y = 12, GS_CAT_W = 340, GS_CAT_H = 34, GS_CAT_PITCH = 39,
    GS_PANE_X = 388, GS_PANE_W = 500, GS_ABOUT_Y = 328, GS_ABOUT_H = 70,
    GS_LIST_T = 60, GS_LIST_B = 334, GS_ROW_X = 16, GS_ROW_W = 840, GS_ROW_H = 36, GS_ROW_PITCH = 41, GS_ROW_TOP = 8,
    GS_HELP_Y = 344, GS_HELP_H = 58, GS_HELP_W = 872, GS_CUR = 19
};
enum { GF13, GF15, GF16, GF18, GF19, GK9, GK11, GF_N };
static const char *const GF_IMG[GF_N] = { "f13", "f15", "f16", "f18", "f19", "k9", "k11" }, *const GF_MET[GF_N] = { "f13m", "f15m", "f16m", "f18m", "f19m", "k9m", "k11m" };
static const int GF_PX[GF_N] = { 13, 15, 16, 18, 19, 9, 11 };
#define G_WHT RGB(255, 255, 255)
#define G_PALE RGB(255, 244, 176)
#define G_CYAN RGB(90, 220, 255)
#define G_GREY RGB(196, 204, 214)
static const sa2v_optpack *g_gs; static sa2v_optpack *g_gs_owned; static int g_gs_ok;
static struct { const unsigned char *px, *adv; int aw, cw, ch, ox, base; } g_gf[GF_N];

static unsigned u16le(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static void gs_invalidate(void);
void sa2v_optscreen_set_gs(const sa2v_optpack *p) {
    static const char *const need[] = {
        "row_n34", "row_s34", "row_n36", "row_s36", "row_n42", "row_s42", "cur34", "cur36", "cur42", "chip58", "chip70",
        "uline", "uline500", "icons28", "pill_on", "pill_off", "tag_changed", "kick_inmenu", "confirm", "w_yes", "w_no",
        "pr_start", "pr_defaults", "pr_select", "pr_change", "pr_back", "pr_exit", "plate_restore"
    };
    static const int need_plates[] = {
        SA2V_OS_PAGE_GRAPHICS, SA2V_OS_PAGE_GAMEPLAY, SA2V_OS_PAGE_INTERFACE, SA2V_OS_PAGE_AUDIO,
        SA2V_OS_PAGE_CHAO, SA2V_OS_PAGE_HOMING, SA2V_OS_PAGE_SOMERSAULT, SA2V_OS_PAGE_TEST
    };
    tl_drop(); gs_invalidate();
    g_gs = p; g_gs_ok = 0;
    if (!p) return;
    for (int i = 0; i < GF_N; i++) {
        sa2v_optimg a, m;
        if (!sa2v_optpack_image(p, GF_IMG[i], &a) || !sa2v_optpack_image(p, GF_MET[i], &m) || m.w * m.h * 4 < 198) return;
        g_gf[i].px = a.px; g_gf[i].aw = a.w; g_gf[i].cw = (int)u16le(m.px); g_gf[i].ch = (int)u16le(m.px + 2); g_gf[i].ox = (int)u16le(m.px + 4); g_gf[i].base = (int)u16le(m.px + 6); g_gf[i].adv = m.px + 8;
        if (g_gf[i].cw * 16 > a.w || g_gf[i].ch * 6 > a.h) return;
    }
    sa2v_optimg b;
    if (!sa2v_optpack_image(p, "gs_base", &b) || b.w != 960 || b.h != 544) return;
    for (unsigned i = 0; i < sizeof need / sizeof need[0]; i++) if (!sa2v_optpack_image(p, need[i], NULL)) return;
    char nm[12];
    for (unsigned i = 0; i < sizeof need_plates / sizeof need_plates[0]; i++) {
        snprintf(nm, sizeof nm, "plate_%02d", need_plates[i]);
        if (!sa2v_optpack_image(p, nm, NULL)) return;
    }
    g_gs_ok = 1;
}
static void gs_free(void) { const int had = g_gs != NULL; if (had) sa2v_optscreen_set_gs(NULL); sa2v_optpack_free(g_gs_owned); g_gs_owned = NULL; }
int sa2v_optscreen_use_gs(const char *path) { gs_free(); g_gs_owned = sa2v_optpack_load(path, NULL); sa2v_optscreen_set_gs(g_gs_owned); return g_gs_ok; }
int sa2v_optscreen_gs_ready(void) { return g_gs_ok; }

/* ---- text */
int sa2v_gs_text_w(int f, const char *t) { unsigned w = 0; for (; *t; t++) { const int ch = (unsigned char)*t; if (ch >= 32 && ch < 127) w += u16le(g_gf[f].adv + 2 * (ch - 32)); } return (int)((w + 8) >> 4); }
static const tlayer *gs_layer(int f, const char *t, uint32_t col) {
    const int key = 1000 + f;
    if (strlen(t) >= sizeof g_tl[0].t) return NULL;
    for (int i = 0; i < g_ntl; i++) if (g_tl[i].px == key && g_tl[i].col == col && !strcmp(g_tl[i].t, t)) return &g_tl[i];
    const int cw = g_gf[f].cw, ch = g_gf[f].ch, w = sa2v_gs_text_w(f, t) + cw, h = ch;
    const size_t n = (size_t)w * (size_t)h, bytes = n * 4u;
    if (g_ntl == TL_MAX || g_tl_bytes + bytes > TL_BYTES) tl_drop();
    unsigned char *cov = os_calloc(n, 3); uint32_t *lay = os_calloc(n, 4u);
    if (!cov || !lay) { os_free(cov); os_free(lay); return NULL; }
    unsigned pen = 0;
    for (const char *p = t; *p; p++) {
        const int g = (unsigned char)*p - 32;
        if (g < 0 || g >= 95) continue;
        const int x0 = (int)((pen + 8) >> 4);
        for (int j = 0; j < ch; j++) {
            const unsigned char *s = g_gf[f].px + 4 * ((size_t)(g / 16 * ch + j) * (size_t)g_gf[f].aw + (size_t)(g % 16 * cw));
            unsigned char *d = cov + 3 * ((size_t)j * (size_t)w + (size_t)x0);
            for (int i = 0; i < cw && x0 + i < w; i++, s += 4, d += 3) for (int k = 0; k < 3; k++) if (s[k] > d[k]) d[k] = s[k];
        }
        pen += u16le(g_gf[f].adv + 2 * g);
    }
    const unsigned cr = col & 0xFF, cg = (col >> 8) & 0xFF, cb = (col >> 16) & 0xFF;
    for (size_t i = 0; i < n; i++) {
        const unsigned R = cov[3 * i], G = cov[3 * i + 1], B = cov[3 * i + 2];
        if (!(R | G | B)) continue;
        unsigned a = B, r = 0, g = 0, b = 0;
        a = G + a * (255 - G) / 255; r = 14 * G / 255; g = 22 * G / 255; b = 40 * G / 255;
        a = R + a * (255 - R) / 255; r = (cr * R + r * (255 - R)) / 255; g = (cg * R + g * (255 - R)) / 255; b = (cb * R + b * (255 - R)) / 255;
        lay[i] = a << 24 | b << 16 | g << 8 | r;
    }
    os_free(cov);
    tlayer *e = &g_tl[g_ntl++];
    snprintf(e->t, sizeof e->t, "%s", t); e->px = key; e->col = col; e->w = w; e->h = h; e->ox = g_gf[f].ox; e->oy = g_gf[f].base; e->rgba = lay; sa2v_optpack_runs_build(&e->runs, lay, w, h);
    g_tl_bytes += bytes;
    return e;
}
int sa2v_gs_text(sa2v_canvas *c, int x, int cy, int f, const char *t, uint32_t col, int align) {
    const int w = sa2v_gs_text_w(f, t);
    const tlayer *e = gs_layer(f, t, col);
    if (e) tl_draw(c, e, x - (align == 1 ? w / 2 : align == 2 ? w : 0), cy + GF_PX[f] * 36 / 100);
    return w;
}
int sa2v_gs_wrap(sa2v_canvas *c, int x, int cy, int pitch, int w, int f, const char *h, uint32_t col, int align, int lines, int draw) {
    int k = 0;
    for (; *h; k++) {
        char b[160]; int n = 0, cut = 0;
        for (; h[n] && n < (int)sizeof b - 1; n++) { if (h[n] == ' ') cut = n; b[n] = h[n]; b[n + 1] = 0; if (sa2v_gs_text_w(f, b) > w) break; }
        if (h[n] && cut) n = cut;
        if (!n) n = 1;
        memcpy(b, h, (size_t)n); b[n] = 0;
        if (draw && k < lines) sa2v_gs_text(c, x, cy + k * pitch, f, b, col, align);
        h += n; while (*h == ' ') h++;
    }
    return k;
}
static int gs_fit(const char *t, int w, int f) { while (f > GF13 && sa2v_gs_text_w(f, t) > w) f--; return f; }

/* ---- pieces */
static int g_pw(const char *n, int *h) { sa2v_optimg im; if (!sa2v_optpack_image(g_gs, n, &im)) { if (h) *h = 0; return 0; } if (h) *h = im.h; return im.w; }
static void g_put(sa2v_canvas *c, const char *n, int x, int y, int ax, int my) {
    int h; const int w = g_pw(n, &h);
    if (w) sa2v_optpack_blit(c, g_gs, n, x - (ax == 1 ? w / 2 : ax == 2 ? w : 0), my ? y - h / 2 : y, w, h, 0xFFFFFFFFu);
}
static void g_row(sa2v_canvas *c, int x, int y, int w, int h, int sel) { char n[12]; snprintf(n, sizeof n, "row_%c%d", sel ? 's' : 'n', h); sa2v_optpack_nine(c, g_gs, n, 0, 0, 64, h, h / 2 < 16 ? h / 2 : 16, x, y, w, h, 0xFFFFFFFFu); }
static void g_cursor(sa2v_canvas *c, int x, int y, int w, int h) { char n[12]; snprintf(n, sizeof n, "cur%d", h); const int H = h + 2 * GS_CUR; sa2v_optpack_nine(c, g_gs, n, 0, 0, 102, H, 36, x - GS_CUR, y - GS_CUR, w + 2 * GS_CUR, H, 0xFFFFFFFFu); }
static void g_rect(sa2v_canvas *c, int x0, int y0, int x1, int y1, uint32_t col, unsigned a) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) plot(c, x, y, col, a); }
static void g_tri1(sa2v_canvas *c, int x, int cy, int dir, int s, uint32_t col, unsigned a) {
    for (int dy = -s; dy <= s; dy++) {
        const float e = (float)s * 1.1f * (1.f - (float)abs(dy) / (float)s);
        for (int i = 0; (float)i < e; i++) { const float k = e - (float)i; plot(c, x + dir * i, cy + dy, col, (unsigned)((float)a * (k < 1.f ? k : 1.f))); }
    }
}
static void g_tri(sa2v_canvas *c, int x, int cy, int dir, int s, uint32_t col) { g_tri1(c, x + 1, cy + 2, dir, s, RGB(0, 0, 0), 150); g_tri1(c, x, cy, dir, s, col, 255); }
static void g_vtri(sa2v_canvas *c, int cx, int y, int up) { for (int k = 0; k < 8; k++) g_rect(c, cx - 8 + k, up ? y - k : y + k, cx + 8 - k, (up ? y - k : y + k) + 1, G_WHT, 230); }
int sa2v_gs_help_cut;
static void g_chip(sa2v_canvas *c, int x, int y, int w, int h, const char *kick, const char *t) {
    char n[12]; snprintf(n, sizeof n, "chip%d", h);
    sa2v_optpack_nine(c, g_gs, n, 0, 0, 64, h, 10, x, y, w, h, 0xFFFFFFFFu);
    sa2v_gs_text(c, x + 14, y + 10, GK9, kick, G_CYAN, 0);
    if (sa2v_gs_wrap(c, 0, 0, 0, w - 30, GF15, t, 0, 0, 0, 0) <= 2) sa2v_gs_wrap(c, x + 14, y + 29, 19, w - 30, GF15, t, G_WHT, 0, 2, 1);
    else if (sa2v_gs_wrap(c, x + 14, y + (h > 60 ? 27 : 21), h > 60 ? 14 : 13, w - 28, GF13, t, G_WHT, 0, 3, 1) > 3) sa2v_gs_help_cut++;
}
static const struct { const char *n; uint32_t c; } GS_COL[] = {
    { SA2V_TEXT("Green", "Vert"), RGB(40, 230, 90) }, { SA2V_TEXT("Red", "Rouge"), RGB(240, 40, 40) }, { SA2V_TEXT("Light Blue", "Bleu clair"), RGB(110, 215, 255) }, { SA2V_TEXT("Dark Blue", "Bleu nuit"), RGB(30, 70, 230) },
    { SA2V_TEXT("Blue", "Bleu"), RGB(40, 120, 255) }, { SA2V_TEXT("Yellow", "Jaune"), RGB(255, 220, 40) }, { SA2V_TEXT("Pink", "Rose"), RGB(255, 120, 200) },
    { SA2V_TEXT("Purple", "Violet"), RGB(150, 70, 225) }, { SA2V_TEXT("Dark Purple", "Violet fonce"), RGB(120, 40, 190) }, { "Orange", RGB(255, 140, 30) }
};
static int gs_onoff(const char *v) { return !strcmp(v, SA2V_TEXT("On", "Oui")) ? 1 : !strcmp(v, SA2V_TEXT("Off", "Non")) ? 0 : -1; }
static const char *gs_val(const sa2v_optscreen *s, int i, char *b, size_t n) {
    snprintf(b, n, "%s", sa2v_optscreen_row_value(s, i));
    char *p = strstr(b, " %"); if (p) memmove(p, p + 1, strlen(p));
    return b;
}
static void gs_upper(char *d, const char *t, size_t n) { size_t i = 0; for (; t[i] && i + 1 < n; i++) d[i] = t[i] >= 'a' && t[i] <= 'z' ? (char)(t[i] - 32) : t[i]; d[i] = 0; }

/* Map top-page row to its icon index in gsui.pak's icons28 strip (1=Graphics, 2=Gameplay, 3=Interface, 5=Audio, 6=Chao World, 7=Test Cheats, 9=Restore Defaults). */
static int gs_top_icon(int r) {
    if (is_restore(r)) return 9;
    if (!is_page(r)) return -1;
    switch (ROWS[r].n) {
    case SA2V_OS_PAGE_GRAPHICS:  return 1;
    case SA2V_OS_PAGE_GAMEPLAY:  return 2;
    case SA2V_OS_PAGE_INTERFACE: return 3;
    case SA2V_OS_PAGE_AUDIO:     return 5;
    case SA2V_OS_PAGE_CHAO:      return 6;
    case SA2V_OS_PAGE_TEST:      return 7;
    default: return -1;
    }
}

/* ---- scroll */
static int gs_scroll_max(int rows) { const int m = rows * GS_ROW_PITCH + GS_ROW_TOP - (GS_LIST_B - GS_LIST_T); return m > 0 ? m : 0; }
static int gs_scroll_follow(int scroll, int sel, int rows) {
    const int top = GS_ROW_TOP + sel * GS_ROW_PITCH, peek = GS_ROW_PITCH / 2, max = gs_scroll_max(rows), view = GS_LIST_B - GS_LIST_T;
    if (scroll > top - peek) scroll = top - peek;
    if (scroll < top + GS_ROW_H + peek - view) scroll = top + GS_ROW_H + peek - view;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}

/* ---- clip */
static int g_gsr[4];
static int gs_clip(int x0, int y0, int x1, int y1) {
    g_clip_r[0] = x0 > g_gsr[0] ? x0 : g_gsr[0]; g_clip_r[1] = y0 > g_gsr[1] ? y0 : g_gsr[1]; g_clip_r[2] = x1 < g_gsr[2] ? x1 : g_gsr[2]; g_clip_r[3] = y1 < g_gsr[3] ? y1 : g_gsr[3];
    g_clip_on = 1; sa2v_optpack_set_clip(g_clip_r[0], g_clip_r[1], g_clip_r[2], g_clip_r[3]);
    return g_clip_r[0] < g_clip_r[2] && g_clip_r[1] < g_clip_r[3];
}
static int gs_vis(int x, int y, int w, int h) { return x < g_clip_r[2] && x + w > g_clip_r[0] && y < g_clip_r[3] && y + h > g_clip_r[1]; }
static void gs_base_rows(sa2v_canvas *c) {
    sa2v_optimg b; sa2v_optpack_image(g_gs, "gs_base", &b);
    for (int y = g_gsr[1]; y < g_gsr[3]; y++) memcpy(&c->px[(size_t)y * (size_t)c->stride + (size_t)g_gsr[0]], b.px + 4 * ((size_t)y * 960 + (size_t)g_gsr[0]), 4 * (size_t)(g_gsr[2] - g_gsr[0]));
}

/* ---- main page */
static const char *gs_about(const sa2v_optscreen *s, char *tmp, size_t n) {
    return help_text(s, tmp, n);
}
static void gs_pane(const sa2v_optscreen *s, sa2v_canvas *c) {
    const int r = s->row[s->sel], x = GS_WX + GS_PANE_X, w = GS_PANE_W, y0 = GS_WY; char b[64], tmp[520];
    if (!gs_vis(x - GS_CUR, y0, w + 2 * GS_CUR, GS_WH)) return;
    if (is_page(r)) snprintf(b, sizeof b, "plate_%02d", ROWS[r].n); else snprintf(b, sizeof b, "plate_restore");
    if (g_pw(b, NULL)) g_put(c, b, x - 6, y0 + 8, 0, 0); else if (is_page(r)) sa2v_gs_text(c, x, y0 + 30, GF19, sa2v_optscreen_page_name(ROWS[r].n), G_WHT, 0);
    g_put(c, "uline500", x, y0 + 52, 0, 0);
    if (is_page(r)) {
        static sa2v_optscreen t; t = *s; open_page(&t, ROWS[r].n);
        g_put(c, "kick_inmenu", x, y0 + 68, 0, 0);
        snprintf(b, sizeof b, t.nrows == 1 ? SA2V_TEXT("%d SETTING", "%d OPTION") : SA2V_TEXT("%d SETTINGS", "%d OPTIONS"), t.nrows); sa2v_gs_text(c, x + w, y0 + 74, GK11, b, G_GREY, 2);
        for (int k = 0; k < t.nrows && k < (t.nrows > 7 ? 6 : 7); k++) {
            const int y = y0 + 106 + k * 32; const char *v = gs_val(&t, k, b, sizeof b); const int oo = gs_onoff(v);
            sa2v_gs_text(c, x + 6, y, GF16, sa2v_optscreen_row_label(&t, k), G_WHT, 0);
            if (oo >= 0) g_put(c, oo ? "pill_on" : "pill_off", x + w - 4, y, 2, 1); else if (v[0]) sa2v_gs_text(c, x + w - 8, y, GF16, v, G_PALE, 2);
            g_rect(c, x, y + 16, x + w, y + 17, RGB(120, 220, 240), 70);
        }
    } else {
        sa2v_gs_text(c, x + 6, y0 + 106, GF18, SA2V_TEXT("Returns every setting to its default:", "Retablit tous les reglages d'origine."), G_WHT, 0);
        sa2v_gs_text(c, x + 6, y0 + 134, GF19, sa2v_mode_names[0], G_PALE, 0);
    }
    g_chip(c, x, y0 + GS_ABOUT_Y, w, GS_ABOUT_H, SA2V_TEXT("ABOUT", "INFOS"), gs_about(s, tmp, sizeof tmp));
}
static void gs_top(const sa2v_optscreen *s, sa2v_canvas *c) {
    const int x = GS_WX + GS_CAT_X;
    for (int i = 0; i < s->nrows; i++) {
        const int y = GS_WY + GS_CAT_Y + i * GS_CAT_PITCH, sel = i == s->sel, r = s->row[i];
        if (!gs_vis(x, y, GS_CAT_W, GS_CAT_H)) continue;
        g_row(c, x, y, GS_CAT_W, GS_CAT_H, sel);
        const int ic = gs_top_icon(r);
        if (ic >= 0) sa2v_optpack_blit_rect(c, g_gs, "icons28", 28 * ic, 0, 28, 28, x + 5, y + 3, 28, 28, 0xFFFFFFFFu);
        sa2v_gs_text(c, x + 44, y + 17, GF18, ROWS[r].label, G_WHT, 0);
        if (!is_restore(r)) g_tri(c, x + GS_CAT_W - 22, y + 17, 1, 6, sel ? G_WHT : RGB(150, 190, 215));
    }
    gs_pane(s, c);
    g_cursor(c, x, GS_WY + GS_CAT_Y + s->sel * GS_CAT_PITCH, GS_CAT_W, GS_CAT_H);
}

/* ---- category page */
static void gs_slider(sa2v_canvas *c, int bx, int cy, int pc) {
    const int bw = 260, k = bx + bw * pc / 100;
    g_rect(c, bx + 2, cy - 6, bx + bw - 2, cy + 7, RGB(120, 190, 235), 230); g_rect(c, bx, cy - 4, bx + bw, cy + 5, RGB(120, 190, 235), 230);
    g_rect(c, bx + 2, cy - 5, bx + bw - 2, cy + 6, RGB(6, 16, 34), 255);
    if (pc > 0) { g_rect(c, bx + 3, cy - 4, k, cy + 5, G_CYAN, 255); g_rect(c, bx + 5, cy - 2, k - 4, cy - 1, RGB(215, 250, 255), 255); }
    g_rect(c, k - 6, cy - 11, k + 6, cy + 12, RGB(20, 30, 50), 255); g_rect(c, k - 5, cy - 10, k + 5, cy + 11, G_WHT, 255);
}
static void gs_list(const sa2v_optscreen *s, sa2v_canvas *c) {
    char b[64], tmp[520]; const int n = s->nrows, total = n * GS_ROW_PITCH + GS_ROW_TOP, view = GS_LIST_B - GS_LIST_T, yt = GS_WY + GS_LIST_T, yb = GS_WY + GS_LIST_B, more = s->list_y + view < total;
    snprintf(b, sizeof b, "plate_%02d", s->page);
    if (gs_vis(GS_WX, GS_WY, GS_WW, 60)) {
        if (g_pw(b, NULL)) g_put(c, b, GS_WX + 10, GS_WY + 8, 0, 0); else sa2v_gs_text(c, GS_WX + 16, GS_WY + 30, GF19, sa2v_optscreen_page_name(s->page), G_WHT, 0);
        g_put(c, "uline", GS_WX + 16, GS_WY + 50, 0, 0);
        snprintf(b, sizeof b, "%d / %d", s->sel + 1, n); sa2v_gs_text(c, GS_WX + GS_WW - 16, GS_WY + 28, GK11, b, G_GREY, 2);
    }
    if (gs_clip(GS_WX + 1, yt, GS_WX + GS_WW - 28, yb)) {
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {
            const int r = s->row[i], sel = i == s->sel, x = GS_WX + GS_ROW_X, y = yt + GS_ROW_TOP + i * GS_ROW_PITCH - s->list_y, cy = y + GS_ROW_H / 2, rx = x + GS_ROW_W, e = rx - 36;
            if (!gs_vis(x - GS_CUR, y - GS_CUR, GS_ROW_W + 2 * GS_CUR, GS_ROW_H + 2 * GS_CUR)) continue;
            if (pass) { if (sel) g_cursor(c, x, y, GS_ROW_W, GS_ROW_H); continue; }
            g_row(c, x, y, GS_ROW_W, GS_ROW_H, sel);
            const int lw = sa2v_gs_text(c, x + 18, cy, GF19, ROWS[r].label, G_WHT, 0);
            if (is_page(r)) { g_tri(c, rx - 22, cy, 1, 8, G_WHT); continue; }
            if (is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key)) g_put(c, "tag_changed", x + 18 + lw + 16, cy, 0, 1);
            const char *v = gs_val(s, i, b, sizeof b); const int oo = gs_onoff(v); int left;
            if (ROWS[r].n == PCT) { const int bx = e - 318; gs_slider(c, bx, cy, clampi(row_get(&s->o, r), 0, 100)); sa2v_gs_text(c, e, cy, GF18, v, sel ? G_PALE : G_WHT, 2); left = bx - 16; }
            else if (oo >= 0) { g_put(c, oo ? "pill_on" : "pill_off", e, cy, 2, 1); left = e - 66; }
            else {
                const int vw = sa2v_gs_text(c, e, cy, GF19, v, sel ? G_PALE : G_WHT, 2); left = e - vw - 18;
                for (unsigned k = 0; k < sizeof GS_COL / sizeof GS_COL[0]; k++) if (!strcmp(v, GS_COL[k].n)) {
                    const int sx = e - vw - 32; g_rect(c, sx + 1, cy - 9, sx + 20, cy + 10, G_WHT, 255); g_rect(c, sx, cy - 8, sx + 21, cy + 9, G_WHT, 255); g_rect(c, sx + 2, cy - 7, sx + 19, cy + 8, GS_COL[k].c, 255); left -= 32; break;
                }
            }
            if (sel) { g_tri(c, left + 2, cy, -1, 8, G_WHT); g_tri(c, rx - 22, cy, 1, 8, G_WHT); }
        }
        sa2v_optimg im; sa2v_optpack_image(g_gs, "gs_base", &im);
        for (int i = 0; i < 10; i++) for (int e = 0; e < 2; e++) {
            const int y = e ? yb - 1 - i : yt + i;
            if (!(e ? more : s->list_y > 0) || y < g_clip_r[1] || y >= g_clip_r[3]) continue;
            for (int x = g_clip_r[0]; x < g_clip_r[2]; x++) { uint32_t v; memcpy(&v, im.px + 4 * ((size_t)y * 960 + (size_t)x), 4); plot(c, x, y, v | 0xFF000000u, (unsigned)(255 - 255 * i / 10)); }
        }
    }
    gs_clip(0, 0, 960, 544);
    if (total > view) {
        const int tx = GS_WX + GS_WW - 20, hh = view - 10, th = hh * view / total, ty = yt + 6 + (hh - th) * s->list_y / (total - view);
        g_rect(c, tx, yt + 6, tx + 6, yb - 4, RGB(10, 26, 50), 200); g_rect(c, tx, ty, tx + 6, ty + th, G_CYAN, 255);
        if (more) g_vtri(c, GS_WX + GS_WW / 2, yb - 1, 0);
    }
    if (n && gs_vis(GS_WX + 16, GS_WY + GS_HELP_Y, GS_HELP_W, GS_HELP_H)) { gs_upper(b, ROWS[s->row[s->sel]].label, sizeof b); g_chip(c, GS_WX + 16, GS_WY + GS_HELP_Y, GS_HELP_W, GS_HELP_H, b, help_text(s, tmp, sizeof tmp)); }
}

static void gs_draw(const sa2v_optscreen *s, sa2v_canvas *c, const int *rect) {
    static const int all[4] = { 0, 0, 960, 544 };
    if (!rect) rect = all;
    g_gsr[0] = clampi(rect[0], 0, 960); g_gsr[1] = clampi(rect[1], 0, 544); g_gsr[2] = clampi(rect[2], 0, 960); g_gsr[3] = clampi(rect[3], 0, 544);
    if (!gs_clip(0, 0, 960, 544)) { g_clip_on = 0; sa2v_optpack_clear_clip(); return; }
    gs_base_rows(c);
    char b[64]; gs_upper(b, sa2v_mode_names[0], sizeof b);
    sa2v_gs_text(c, 724, 42, gs_fit(b, 198, GF16), b, G_WHT, 0);
    if (s->page == SA2V_OS_PAGE_TOP) gs_top(s, c); else gs_list(s, c);
    if (s->confirm) {
        dim_all(c, RGB(0, 4, 20), 165);
        g_put(c, "confirm", 200, 140, 0, 0);
        sa2v_gs_text(c, 480, 224, GF19, SA2V_TEXT("Put every setting back", "Retablir tous les"), G_WHT, 1);
        sa2v_gs_text(c, 480, 250, GF19, SA2V_TEXT("to how it started?", "reglages d'origine ?"), G_WHT, 1);
        for (int k = 0; k < 2; k++) { const int x = 284 + k * 206; g_row(c, x, 296, 186, 42, s->confirm_sel == k); g_put(c, k ? "w_no" : "w_yes", x + 93, 317, 1, 1); }
        g_cursor(c, 284 + s->confirm_sel * 206, 296, 186, 42);
        g_rect(c, 0, 496, 960, 544, RGB(0, 0, 0), 255);
    }
    if (gs_vis(0, 496, 960, 48)) {
        const char *it[4]; int n = 0, w = 0;
        if (s->confirm) { it[n++] = "pr_select"; it[n++] = "pr_back"; }
        else {
            it[n++] = "pr_start";
            it[n++] = "pr_defaults";
            it[n++] = s->page == SA2V_OS_PAGE_TOP ? "pr_select" : "pr_change";
            it[n++] = s->page == SA2V_OS_PAGE_TOP ? "pr_exit" : "pr_back";
        }
        for (int i = 0; i < n; i++) w += g_pw(it[i], NULL) + (i ? 34 : 0);
        for (int i = 0, x = 480 - w / 2; i < n; i++) { g_put(c, it[i], x, 503, 0, 0); x += g_pw(it[i], NULL) + 34; }
    }
    g_clip_on = 0; sa2v_optpack_clear_clip();
}

/* ---- incremental redraw */
typedef struct { int r[4]; uint32_t h; } gs_reg;
#define GS_REGS (SA2V_OS_MAX_ROWS + 8)
static struct { int valid, w, h, stride, page, confirm, n; const uint32_t *px; const sa2v_optpack *p; gs_reg g[GS_REGS]; } g_gi;
static void gs_invalidate(void) { g_gi.valid = 0; }
static uint32_t hs(uint32_t h, const char *t) { while (*t) h = (h ^ (unsigned char)*t++) * 16777619u; return (h ^ 255u) * 16777619u; }
static uint32_t hi(uint32_t h, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); return hs(h, b); }
static void gs_add(gs_reg *g, int *n, int x0, int y0, int x1, int y1, uint32_t h) { g[*n].r[0] = x0; g[*n].r[1] = y0; g[*n].r[2] = x1; g[*n].r[3] = y1; g[(*n)++].h = h; }
static int gs_regions(const sa2v_optscreen *s, gs_reg *g) {
    int n = 0; char b[64], tmp[520]; const uint32_t H = 2166136261u;
    gs_add(g, &n, 0, 496, 960, 544, hi(H, s->confirm_sel));
    if (s->page == SA2V_OS_PAGE_TOP) {
        for (int i = 0; i < s->nrows; i++) { const int y = GS_WY + GS_CAT_Y + i * GS_CAT_PITCH, x = GS_WX + GS_CAT_X; gs_add(g, &n, x - GS_CUR, y - GS_CUR, x + GS_CAT_W + GS_CUR, y + GS_CAT_H + GS_CUR, hi(H, i == s->sel)); }
        uint32_t h = hs(hi(H, s->sel), gs_about(s, tmp, sizeof tmp));
        gs_add(g, &n, GS_WX + GS_PANE_X - GS_CUR, GS_WY, GS_WX + GS_PANE_X + GS_PANE_W + GS_CUR, GS_WY + GS_WH, h); return n;
    }
    gs_add(g, &n, GS_WX + GS_WW - 130, GS_WY + 14, GS_WX + GS_WW - 8, GS_WY + 44, hi(H, s->sel));
    gs_add(g, &n, GS_WX, GS_WY + GS_LIST_T, GS_WX + GS_WW, GS_WY + GS_LIST_B + 8, hi(H, s->list_y));
    for (int i = 0; i < s->nrows; i++) {
        const int y = GS_WY + GS_LIST_T + GS_ROW_TOP + i * GS_ROW_PITCH - s->list_y, r = s->row[i];
        const int a = clampi(y - GS_CUR, GS_WY + GS_LIST_T, GS_WY + GS_LIST_B), z = clampi(y + GS_ROW_H + GS_CUR, GS_WY + GS_LIST_T, GS_WY + GS_LIST_B);
        gs_add(g, &n, GS_WX, a, GS_WX + GS_WW - 28, z, hi(hi(hs(H, gs_val(s, i, b, sizeof b)), i == s->sel), is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key)));
    }
    if (s->nrows) gs_add(g, &n, GS_WX + 16, GS_WY + GS_HELP_Y, GS_WX + 16 + GS_HELP_W, GS_WY + GS_HELP_Y + GS_HELP_H + 2, hi(hs(H, help_text(s, tmp, sizeof tmp)), s->sel));
    return n;
}
static void gs_draw_inc(const sa2v_optscreen *s, sa2v_canvas *c) {
    if (sa2v_os_incremental_off) { sa2v_os_last_rects = -1; gs_draw(s, c, NULL); return; }
    static gs_reg g[GS_REGS]; int rs[GS_REGS][4], nr = 0; const int n = gs_regions(s, g);
    int ok = g_gi.valid && g_gi.px == c->px && g_gi.w == c->w && g_gi.h == c->h && g_gi.stride == c->stride && g_gi.p == g_gs && g_gi.page == s->page && g_gi.confirm == s->confirm && g_gi.n == n;
    for (int i = 0; ok && i < n; i++) if (g[i].h != g_gi.g[i].h && g[i].r[1] < g[i].r[3]) rect_add(rs, &nr, g[i].r[0], g[i].r[1], g[i].r[2], g[i].r[3]);
    if (ok && s->confirm && nr) ok = 0;
    if (ok) { sa2v_os_last_rects = nr; for (int k = 0; k < nr; k++) gs_draw(s, c, rs[k]); } else { sa2v_os_last_rects = -1; gs_draw(s, c, NULL); }
    g_gi.valid = 1; g_gi.px = c->px; g_gi.w = c->w; g_gi.h = c->h; g_gi.stride = c->stride; g_gi.p = g_gs; g_gi.page = s->page; g_gi.confirm = s->confirm; g_gi.n = n; memcpy(g_gi.g, g, sizeof g);
}
