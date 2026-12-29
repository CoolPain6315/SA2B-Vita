/* sa2v_msgremap.h: the game's hint / upgrade text names the button a control-remap toggle really uses (sa2v_msgremap.c).
 *
 * Jast 2026-11-14: "getting the light dash shoes says press O to use it but we have it set to Triangle". The hint and upgrade
 * texts (resource/gd_PC/Message/mh*<lang>.prs, mhsys<lang>.prs) name buttons in words; the PS button pack
 * (tools/ui/make_ps_text.py) renames A/B/X/Y to Cross/Circle/Square/Triangle in the English files, but statically. This module
 * patches the loaded messages at each load, from the toggles' current values:
 *   light_dash_tri -> the Light Dash prompts name Triangle (Y)
 *   new_tricks     -> the Spin Dash, Light Attack (charged spin dash) and Bounce prompts name Square (X); Omochao's
 *                     "X and B are the same" note (mh0058 / mh0068 message 20, English) says which moves differ.
 * Button names follow the text that was loaded: "Circle button" -> "Triangle button" (English with the PS pack), "B button" ->
 * "Y button" (English without the pack), the button letter in French / German / Italian / Spanish (their files keep the
 * letters), the full-width letter in Japanese (Shift-JIS). The SA2 PC message text has no inline button icons: every
 * prompt is a word (VERIFIED: the only control codes in the English files are 0x0C<code> and 0x07).
 *
 * Hook: 0x6F2070 (EAX = path, [esp+4] = &count) loads one message file and turns its offset table into guest string
 * pointers (only caller 0x6F1E80, the stage hint loader 0x6BD650: the stage file and mhsys). After it returns, a changed
 * message is written in place when it is not longer, else into a small guest pool (one allocation, deduplicated by
 * content) and its table entry repointed. */
#ifndef SA2V_MSGREMAP_H
#define SA2V_MSGREMAP_H
#include <stdint.h>

enum { SA2V_MR_LIGHTDASH = 1u, SA2V_MR_NEWTRICKS = 2u };
enum { SA2V_MR_SWAP = 0,      /* every action-button name in the message -> the target button */
       SA2V_MR_SAMENOTE = 1 };/* English "X and B buttons are the same": add which moves differ (New Tricks) */

typedef struct {
    const char *file;      /* message file base name without language letter and extension, lower case ("mhsys") */
    int16_t index;         /* message number in the file */
    uint8_t feature;       /* SA2V_MR_* toggle that makes it apply */
    char target;           /* 'Y' (Triangle) or 'X' (Square) */
    uint8_t kind;          /* SA2V_MR_SWAP / SA2V_MR_SAMENOTE */
    const char *what;      /* log / report label */
} sa2v_mr_rule;
extern const sa2v_mr_rule sa2v_mr_rules[];
extern const unsigned sa2v_mr_nrules;

/* "Message/mhsyse.prs" (any case, '/' or '\\') -> base "mhsys", lang 'e'. 1 = a language letter e f g i s j was found. */
int sa2v_mr_parse_path(const char *path, char *base, unsigned cap, char *lang);
/* the button name for target 'B' / 'X' / 'Y' in the English PlayStation scheme ("Circle", "Square", "Triangle") */
const char *sa2v_mr_ps_name(char target);
/* Edit one message (NUL-terminated `in`). Returns the edited length (without NUL) written to out when the text changed,
 * 0 when nothing matched (out untouched), -1 when out is too small. *swaps = names replaced (SAMENOTE: 1). */
int sa2v_mr_edit(const sa2v_mr_rule *r, char lang, const char *in, char *out, unsigned cap, int *swaps);
/* toggles -> SA2V_MR_* bits (only the features whose gameplay module is linked count; the caller decides that) */
static inline unsigned sa2v_mr_features(int light_dash_tri, int new_tricks) {
    return (light_dash_tri ? SA2V_MR_LIGHTDASH : 0u) | (new_tricks ? SA2V_MR_NEWTRICKS : 0u);
}

/* runtime (not in the host unit test): log sink, set by sa2v_mods_init; counters for the log / tests */
void sa2v_msgremap_init(void (*log)(const char *line));
extern unsigned sa2v_msgremap_patched, sa2v_msgremap_pooled;
#endif
