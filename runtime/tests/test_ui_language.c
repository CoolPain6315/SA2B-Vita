/* Host smoke test. Compile once with SA2V_UI_FR=1 and once without it. */
#include <assert.h>
#include <string.h>
#include "sa2v_optscreen.h"

int main(void) {
    sa2v_options_t defaults;
    sa2v_optscreen s;
    const char *key = NULL;
    sa2v_options_defaults(&defaults, SA2V_MODE_BATTLE);
    sa2v_optscreen_init(&s, &defaults);
    assert(s.page == SA2V_OS_PAGE_TOP);
#if defined(SA2V_UI_FR) && SA2V_UI_FR
    assert(!strcmp(sa2v_optscreen_page_name(s.page), "PARAMETRES"));
    assert(!strcmp(sa2v_optscreen_row_label(&s, 0), "Image"));
#else
    assert(!strcmp(sa2v_optscreen_page_name(s.page), "GAME SETTINGS"));
    assert(!strcmp(sa2v_optscreen_row_label(&s, 0), "Graphics"));
#endif
    sa2v_optscreen_input(&s, SA2V_OS_CROSS);
    assert(s.page == SA2V_OS_PAGE_GRAPHICS);
    sa2v_optscreen_row_key(&s, 0, &key);
    assert(key && !strcmp(key, "gfx_profile"));
    assert(!strcmp(sa2v_optscreen_row_value(&s, 0), "Original"));
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
#if defined(SA2V_UI_FR) && SA2V_UI_FR
    assert(!strcmp(sa2v_optscreen_row_value(&s, 0), "Optimise"));
#else
    assert(!strcmp(sa2v_optscreen_row_value(&s, 0), "Optimised"));
#endif
    assert(s.o.gfx_profile == 1);
    return 0;
}
