#ifndef SA2V_UI_TEXT_H
#define SA2V_UI_TEXT_H

/* Keep both translations next to the call site. The renderer uses ASCII
 * atlases. Never localize option keys, paths or shader format strings. */
#if defined(SA2V_UI_FR) && SA2V_UI_FR
#define SA2V_TEXT(en, fr) fr
#else
#define SA2V_TEXT(en, fr) en
#endif

#endif
