/* sa2v_optscreen.h: Game Settings screen for SA2B-Vita, shown before the game boots
 * when launched from the LiveArea OPTIONS button or with Triangle held at startup.
 *
 * Controls: D-pad up/down choose, left/right change, Cross opens a category (or changes a value),
 * Circle goes back (top menu: save and exit), START saves and starts the game,
 * Triangle restores default settings, L+R+SELECT toggles hidden Test Cheats. */
#ifndef SA2V_OPTSCREEN_H
#define SA2V_OPTSCREEN_H
#include <stdint.h>
#include "sa2v_options.h"

#ifdef __cplusplus
extern "C" {
#endif

/* pixels are A8B8G8R8 as the Vita display reads them: 0xAABBGGRR in a uint32 */
typedef struct { uint32_t *px; int w, h, stride; } sa2v_canvas;

enum { SA2V_OS_UP = 1, SA2V_OS_DOWN = 2, SA2V_OS_LEFT = 4, SA2V_OS_RIGHT = 8, SA2V_OS_CROSS = 16, SA2V_OS_CIRCLE = 32,
       SA2V_OS_STARTBTN = 64, SA2V_OS_TRIANGLE = 128, SA2V_OS_CHEAT_COMBO = 256 };
enum { SA2V_OS_RUNNING = 0, SA2V_OS_START = 1, SA2V_OS_EXIT = 2 };

/* Page IDs keep their numeric indices matching gsui.pak plate_%02d assets. */
enum {
    SA2V_OS_PAGE_TOP        = 0,
    SA2V_OS_PAGE_GRAPHICS   = 1,
    SA2V_OS_PAGE_GAMEPLAY   = 2,
    SA2V_OS_PAGE_INTERFACE  = 3,
    SA2V_OS_PAGE_AUDIO      = 5,
    SA2V_OS_PAGE_CHAO       = 6,
    SA2V_OS_PAGE_HOMING     = 9,
    SA2V_OS_PAGE_SOMERSAULT = 10,
    SA2V_OS_PAGE_TEST       = 11,
    SA2V_OS_PAGE_ALIGHT     = 13,
    SA2V_OS_PAGE_COUNT      = 14
};

enum { SA2V_OS_SND_NONE = 0, SA2V_OS_SND_MOVE, SA2V_OS_SND_CHANGE, SA2V_OS_SND_SELECT, SA2V_OS_SND_BACK };

#define SA2V_OS_MAX_ROWS 32
typedef struct {
    sa2v_options_t o;          /* the edited copy */
    int page;                  /* SA2V_OS_PAGE_* */
    int nrows, sel;            /* rows of the current page */
    int row[SA2V_OS_MAX_ROWS]; /* index into ROWS[] in sa2v_optscreen.c */
    int top_sel;               /* top-menu cursor, restored when a category page is closed */
    int sub_sel;               /* cursor on parent page while a sub-page is open */
    int confirm, confirm_sel;  /* "Restore defaults?" window open; 0 = Yes, 1 = No */
    int result;                /* SA2V_OS_* */
    int sound;                 /* SA2V_OS_SND_* asked for by the last input */
    int restyle;               /* 1 = gsui.pak look */
    int list_y;                /* restyle: scroll of a category page, in pixels */
    int cheats_unlocked;       /* 1: L+R+SELECT revealed Test Cheats */
    const char *note;          /* optional override for help line */
} sa2v_optscreen;

void sa2v_optscreen_init(sa2v_optscreen *s, const sa2v_options_t *current);
int  sa2v_optscreen_input(sa2v_optscreen *s, unsigned pressed);
void sa2v_optscreen_draw(const sa2v_optscreen *s, sa2v_canvas *c);
void sa2v_optscreen_invalidate(void);
extern int sa2v_os_incremental_off, sa2v_os_last_rects;
const char *sa2v_optscreen_row_label(const sa2v_optscreen *s, int i);
const char *sa2v_optscreen_row_value(const sa2v_optscreen *s, int i);
int  sa2v_optscreen_row_key(const sa2v_optscreen *s, int i, const char **key);
const char *sa2v_optscreen_page_name(int page);

int  sa2v_optfile_get_int(const char *path, const char *key, int *value);

#ifdef __vita__
int  sa2v_optscreen_wanted(char *info, unsigned cap);
int  sa2v_optscreen_run(const char *path, void (*log)(const char *line));
extern const char *sa2v_optscreen_note;
#endif

#ifdef __cplusplus
}
#endif
#endif
