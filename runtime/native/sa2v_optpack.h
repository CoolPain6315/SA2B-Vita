/* sa2v_optpack.h: the art pack of the pre-boot GAME SETTINGS screen (sa2v_optscreen.c): the game's own menu font and
 * panels, baked on the Mac by tools/ui/make_optscreen_pack.py from the user's game files (game-derived: lives only
 * under build/ and on the card at ux0:data/sa2v/mods/ui/optscreen.pak, never in git, RULES R7.2). Plain C99.
 *
 * FILE FORMAT (all integers little-endian):
 *   header, 16 bytes:  u32 magic 0x4F324153 ("SA2O" in memory), u32 version (1), u32 entry count (1..64), u32 file size
 *   entry table, 32 bytes each: char name[16] (NUL padded), u16 width, u16 height, u32 format, u32 offset, u32 size
 *   data blobs; every blob lies inside the file (offset >= 16 + 32*count, offset + size <= file size).
 *   formats: 0 = RGBA8, STRAIGHT (not premultiplied) alpha, bytes R,G,B,A, size = w*h*4
 *            1 = A8 coverage, size = w*h
 *            2 = raw bytes (w = h = 0)
 *   entries the screen uses: "font"  (A8 504x120: SOC_Font.dds, ASCII 32..126, 21 cells per row, 24x24 px cells,
 *                                      cell = codepoint - 32), "fontm" (raw, 95*3 bytes: per glyph ink left, ink right
 *                                      (exclusive) in its cell, advance, measured from the alpha), "msgbox" (RGBA 512x256),
 *                                      "title" (RGBA 256x256), "qs" (RGBA 64x64), "emblem" (RGBA 256x256);
 *                                      Settings A2 look (all RGBA, optional as a set): "bg" (512x480 assembled themebg_default,
 *                                      dark overlay baked in), "sik" (256x128 mainmenu_button_sikaku: bar 1 rows 0..41, bar 2 rows 43..83),
 *                                      "plate_s" (256x128), "plate_l" (256x234), "csol" (80x80 cursor), "yaj" (options_yajirusi,
 *                                      bbox crop, arrow pointing up), "ps_cross"/"ps_circle" (50x60 cells of the PS glyph strip, optional),
 *                                      "gstitle" (optional RGBA: the "GAME SETTINGS" heading in the main menu's thick lettering, capitals
 *                                      30 px, ~4 px transparent margin on the left/top/bottom; the screen draws it instead of the SOC text).
 * The loader rejects: bad magic/version, a size field that differs from the real file size (truncation), a count out of
 * range, a table or blob outside the file, a size that does not match w/h/format. A pack without "font"/"fontm" is
 * accepted (images only) but then sa2v_optpack_has_font() is 0. */
#ifndef SA2V_OPTPACK_H
#define SA2V_OPTPACK_H
#include "sa2v_optscreen.h"   /* sa2v_canvas */
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_OPTPACK_MAGIC 0x4F324153u
#define SA2V_OPTPACK_VERSION 1u
#define SA2V_OPTPACK_MAX_ENTRIES 64u
#define SA2V_OPTPACK_MAX_BYTES (16u << 20)   /* refuse bigger files (the real pack is ~1.1 MB) */

typedef struct sa2v_optpack sa2v_optpack;
typedef struct { int w, h; const unsigned char *px; } sa2v_optimg;   /* RGBA8 straight alpha, owned by the pack */

/* one fread into one malloc; NULL on any problem (missing file, bad header, ...). `why` (may be NULL) gets a short reason. */
sa2v_optpack *sa2v_optpack_load(const char *path, const char **why);
/* same from a memory copy (tests); the bytes are copied */
sa2v_optpack *sa2v_optpack_from_memory(const void *data, size_t size, const char **why);
void sa2v_optpack_free(sa2v_optpack *p);
/* draw caches (scaled panels and glyphs, computed once, then only blended; output identical): on by default. 0 = off and
 * dropped (tests compare both), 1 = on (also drops what is cached). Freed with the pack. */
void sa2v_optpack_cache(sa2v_optpack *p, int on);
size_t sa2v_optpack_size(const sa2v_optpack *p);

int sa2v_optpack_image(const sa2v_optpack *p, const char *name, sa2v_optimg *out);   /* 1 if an RGBA8 entry exists */
int sa2v_optpack_has_font(const sa2v_optpack *p);

/* Blit an RGBA entry scaled (bilinear) to the dw x dh rectangle at x,y (clipped to the canvas), alpha blended.
 * tint = 0xAABBGGRR multiplies colour and alpha (0xFFFFFFFF = unchanged). Returns 0, or -1 if the entry is missing. */
int sa2v_optpack_blit(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int x, int y, int dw, int dh, uint32_t tint);
/* the same for the source rectangle sx,sy,sw,sh of the entry (clamped to it) */
int sa2v_optpack_blit_rect(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int sx, int sy, int sw, int sh,
                           int x, int y, int dw, int dh, uint32_t tint);
/* Nine-slice: the source rect rx,ry,rw,rh of the entry (clamped to it) with corner size `corner` source pixels is drawn into the
 * dw x dh rectangle at x,y: the four corners keep their size, the edges and the middle stretch (bilinear, texels clamped to
 * the rect so neighbouring art never bleeds in). A corner larger than half the source rect or half the destination is
 * reduced (destination too small: corners shrink, nothing overlaps). Clipped to the canvas; tint = 0xAABBGGRR multiplies
 * colour and alpha. _gain also multiplies the colour by gain256/256 (clamped; 256 = unchanged, 307 = x1.2). Returns 0, or -1
 * if the entry is missing. */
int sa2v_optpack_nine(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int rx, int ry, int rw, int rh, int corner,
                      int x, int y, int dw, int dh, uint32_t tint);
int sa2v_optpack_nine_gain(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int rx, int ry, int rw, int rh, int corner,
                           int x, int y, int dw, int dh, uint32_t tint, int gain256);
/* Blit the whole entry rotated by `quarter` x 90 degrees clockwise (0..3) into the dw x dh rectangle (the size AFTER rotation) at x,y;
 * bilinear, clipped, tint as above. Returns 0, or -1 if the entry is missing. */
int sa2v_optpack_blit_rot(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int quarter, int x, int y, int dw, int dh, uint32_t tint);
/* bounding box of the pixels with alpha > 8 (x1,y1 exclusive); 0 if the entry is missing or empty */
int sa2v_optpack_bounds(const sa2v_optpack *p, const char *name, int *x0, int *y0, int *x1, int *y1);

/* Text in the pack font at a given line height in pixels (cells are scaled from 24 px). col = 0xAABBGGRR; the glyph
 * coverage is multiplied into the alpha. ASCII 32..126, other bytes are skipped. */
int sa2v_optpack_text_w(const sa2v_optpack *p, const char *t, int px_h);
int sa2v_optpack_text(sa2v_canvas *c, const sa2v_optpack *p, int x, int y, const char *t, int px_h, uint32_t col);   /* returns the pen x after the text */

/* Row runs of a 0xAABBGGRR pixel array (0 = empty pixel): row[j]..row[j+1] index the runs of row j; run[2k] = first column,
 * run[2k+1] = length | 0x80000000 if every pixel of the run has alpha 255. build returns 0 (and leaves r empty) if not worth it. */
typedef struct { uint32_t *row, *run; size_t nruns; } sa2v_runs;
int  sa2v_optpack_runs_build(sa2v_runs *r, const uint32_t *px, int w, int h);
void sa2v_optpack_runs_free(sa2v_runs *r);
/* Clip rectangle (x0,y0 inclusive, x1,y1 exclusive) honoured by every drawing call above (blit, nine, blit_rot, text): pixels
 * outside it are not touched, pixels inside get exactly what the unclipped call writes. Global (single-threaded use).
 * clear = no clip (default). get_clip returns the clip intersected with the canvas. */
void sa2v_optpack_set_clip(int x0, int y0, int x1, int y1);
void sa2v_optpack_clear_clip(void);
void sa2v_optpack_get_clip(const sa2v_canvas *c, int out[4]);
/* ---- hooks of sa2v_optscreen.c (declared here so sa2v_optscreen.h stays unchanged) ----
 * With a pack set, sa2v_optscreen_draw uses the game's font and message box; with none (default, or a pack without a
 * font) it draws exactly as before. use_pack loads `path` (1 = loaded and in use, 0 = missing/bad: fallback drawing)
 * and owns the pack; free_pack drops it. set_pack borrows a pack the caller owns (NULL = fallback). */
void sa2v_optscreen_set_pack(const sa2v_optpack *p);
int  sa2v_optscreen_use_pack(const char *path);
void sa2v_optscreen_free_pack(void);
/* the restyled look (sa2v_optscreen_gs.h, gsui.pak): use_gs loads and owns, set_gs borrows (NULL = off), gs_ready = complete and in use.
 * free_pack drops it too. The text calls need it: font index 0..6 = 13, 15, 16, 18, 19 px, then the 9 and 11 px caps; cy = centre of the capitals. */
int  sa2v_optscreen_use_gs(const char *path);
void sa2v_optscreen_set_gs(const sa2v_optpack *p);
int  sa2v_optscreen_gs_ready(void);
extern int sa2v_gs_help_cut;
int  sa2v_gs_text_w(int font, const char *t);
int  sa2v_gs_text(sa2v_canvas *c, int x, int cy, int font, const char *t, uint32_t col, int align);
int  sa2v_gs_wrap(sa2v_canvas *c, int x, int cy, int pitch, int w, int font, const char *t, uint32_t col, int align, int lines, int draw);

#ifdef __cplusplus
}
#endif
#endif
