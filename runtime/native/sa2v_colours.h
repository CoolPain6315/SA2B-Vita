/* sa2v_colours.h: colour options of a costume (Jast 2026-12-03, thread "E-100 palette": mockups 2 / 3 / 6 / 9 approved).
 *
 * A colour family is a costume plus its recolours. Every colour is a costume folder of its own on the card (tools/skins/make_colour_skins.py
 * writes them; a Base= folder borrows the base costume's files, sa2v_skins.c sk_select_impl), so wearing a colour is an ordinary skin select
 * and the save keeps it as the skin name. The costume screens list only the family's base; its card gets the palette badge and opens the
 * colour picker (sa2v_costumeui.c). The colours that are not the base are never listed as costumes of their own.
 *
 *   E-102 Gamma (Tails walker): the five E-100 brothers in the order of the lineup, 101 .. 105. Owning Gamma owns every colour.
 *   Default Shadow (the game's own model, skin ""): red, yellow, blue. Yellow and blue are sold together as the shop row "Shadow Colours"
 *   (sa2v_shop.c, asset SA2V_COLOUR_SHADOW_SHOP); until it is bought Default Shadow has no badge and nothing opens.
 *
 * Plain data + lookups, no game calls (host tests include it directly). */
#ifndef SA2V_COLOURS_H
#define SA2V_COLOURS_H
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include "sa2v_options.h"

#define SA2V_COLOUR_MAX 5                         /* options of one family */
#define SA2V_COLOUR_SHADOW_SHOP "sa2v-shadow-colours"   /* the shop row's asset: the lock key of Shadow's yellow / blue */

typedef struct {
    int family;            /* 0 Gamma, 1 Shadow */
    int ch;                /* SA2V_CH_* whose Costumes list holds it */
    const char *skin;      /* folder ("" = the game's own model) */
    const char *top;       /* picker label, upper line (yellow) */
    const char *sub;       /* lower line ("" none) */
    uint32_t rgb;          /* swatch colour 0xRRGGBB (the compact panel's squares) */
    const char *num;       /* number on the compact panel's square ("" none) */
} sa2v_colour;

static const sa2v_colour sa2v_colours[] = {
    { 0, SA2V_CH_MECHTAILS, "245502-e-101-beta",    "E-101", "BETA",    0x34363E, "101" },
    { 0, SA2V_CH_MECHTAILS, "245502-e-102-gamma",   "E-102", "GAMMA",   0xD6181E, "102" },   /* the base */
    { 0, SA2V_CH_MECHTAILS, "245502-e-103-delta",   "E-103", "DELTA",   0x2860D2, "103" },
    { 0, SA2V_CH_MECHTAILS, "245502-e-104-epsilon", "E-104", "EPSILON", 0xF07612, "104" },
    { 0, SA2V_CH_MECHTAILS, "245502-e-105-zeta",    "E-105", "ZETA",    0x8034B0, "105" },
    { 1, SA2V_CH_SHADOW,    "",                     "RED",    "",       0xDC141E, "" },      /* the base: the game's own model */
    { 1, SA2V_CH_SHADOW,    "sa2v-shadow-yellow",   "YELLOW", "",       0xF5A80C, "" },
    { 1, SA2V_CH_SHADOW,    "sa2v-shadow-blue",     "BLUE",   "",       0x2260E8, "" },
};
#define SA2V_COLOUR_COUNT ((int)(sizeof sa2v_colours / sizeof sa2v_colours[0]))
static const char *const sa2v_colour_base[] = { "245502-e-102-gamma", "" };   /* per family: the costume listed on the grid */
/* per family: the picker's title ("" = the costume's own name). Jast 2026-12-03 15:07: "E-100 Series - Colours" */
static const char *const sa2v_colour_title[] = { "E-100 SERIES", "" };
static const char *const sa2v_colour_lock[] = { "245502-e-102-gamma", SA2V_COLOUR_SHADOW_SHOP };   /* per family: whose shop row owns the non-base colours */

/* the same list: the walker and the pilot (Tails / Mech Tails, Eggman / Mech Eggman) and the Super forms share costumes */
static inline int sa2v_colour_same_ch(int a, int b) {
    const int pa = a == SA2V_CH_MECHTAILS ? SA2V_CH_TAILS : a == SA2V_CH_MECHEGGMAN ? SA2V_CH_EGGMAN : a == SA2V_CH_SUPERSHADOW ? SA2V_CH_SHADOW : a == SA2V_CH_SUPERSONIC ? SA2V_CH_SONIC : a;
    const int pb = b == SA2V_CH_MECHTAILS ? SA2V_CH_TAILS : b == SA2V_CH_MECHEGGMAN ? SA2V_CH_EGGMAN : b == SA2V_CH_SUPERSHADOW ? SA2V_CH_SHADOW : b == SA2V_CH_SUPERSONIC ? SA2V_CH_SONIC : b;
    return pa == pb;
}
/* index in sa2v_colours of `skin` worn by character ch, -1 when it belongs to no family */
static inline int sa2v_colour_find(int ch, const char *skin) {
    if (!skin) skin = "";
    for (int i = 0; i < SA2V_COLOUR_COUNT; i++)
        if (sa2v_colour_same_ch(ch, sa2v_colours[i].ch) && !strcasecmp(skin, sa2v_colours[i].skin)) return i;
    return -1;
}
static inline int sa2v_colour_is_base(int i) { return i >= 0 && !strcasecmp(sa2v_colours[i].skin, sa2v_colour_base[sa2v_colours[i].family]); }
/* 1: a colour that is not its family's base (never listed as a costume of its own) */
static inline int sa2v_colour_hidden(int ch, const char *skin) { const int i = sa2v_colour_find(ch, skin); return i >= 0 && !sa2v_colour_is_base(i); }
/* the costume the shop sells for `skin`: a non-base colour answers its family's lock key, everything else itself */
static inline const char *sa2v_colour_shop_name(const char *skin) {
    if (!skin || !*skin) return skin;
    for (int i = 0; i < SA2V_COLOUR_COUNT; i++)
        if (!strcasecmp(skin, sa2v_colours[i].skin) && !sa2v_colour_is_base(i)) return sa2v_colour_lock[sa2v_colours[i].family];
    return skin;
}
/* the options of the family whose base is `skin` for ch: out[] = indices in sa2v_colours, in picker order; returns the count (0 = none) */
static inline int sa2v_colour_options(int ch, const char *base_skin, int out[SA2V_COLOUR_MAX]) {
    const int b = sa2v_colour_find(ch, base_skin);
    if (b < 0 || !sa2v_colour_is_base(b)) return 0;
    int n = 0;
    for (int i = 0; i < SA2V_COLOUR_COUNT && n < SA2V_COLOUR_MAX; i++)
        if (sa2v_colours[i].family == sa2v_colours[b].family) out[n++] = i;
    return n;
}
#endif
