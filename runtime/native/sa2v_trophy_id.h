/* sa2v_trophy_id.h: THE one place for the homebrew NP communication ID of the SA2 Vita trophy set.
 * tools/trophies/make_trp.py parses these two #defines (regex), the runtime (sa2v_trophies.c) uses them, the host test
 * checks that both agree and that the base equals VITA_TITLEID in poc/sa2v-vita/CMakeLists.txt.
 * Pack path in the app: sce_sys/trophy/<BASE>_<SET>/TROPHY.TRP.
 *
 * Why the base is the app's TITLE ID (2026-11-14, docs/features/TROPHIES.md section 2b): with the old made-up id SA2V00001
 * (title SAVP00011) the system setup dialog stopped with "An error has occurred (C0-11133-9)" every time (playtests 11-06 and
 * 11-13), while other NoTrpDrm homebrew on the same Vita installed their sets. Every working homebrew found passes its own
 * title id: Golden Balloon (title GBLN00001, set GBLN00001_00, installed on Jast's Vita; its code: "sceNpTrophyCreateContext
 * takes the nine-character title ID") and Rinnegatamante's yoyoloader (reads the comm id with sceAppMgrAppParamGetString(0, 12)
 * = TITLE_ID). DeltaruneVita (id DELT00001_01, a different title id) reported this same C0-11133-9. HYPOTHESIS until the Vita
 * test passes. The runtime uses the title id the system reports when it is a valid 9-character id (logged), else this value. */
#ifndef SA2V_TROPHY_ID_H
#define SA2V_TROPHY_ID_H
#define SA2V_TROPHY_COMM_BASE "SAVP00011"   /* 9 characters = VITA_TITLEID */
#define SA2V_TROPHY_COMM_SET  0              /* the "_00" */
/* Default first system trophy id of the 15 SA2 trophies. The runtime overrides it from the installed pack: a pack built with
 * make_trp.py --platinum (a Platinum at id 000) shifts them to 1..15, detected from TROPCONF.SFM (no rebuild needed). */
#ifndef SA2V_TROPHY_ID_BASE
#define SA2V_TROPHY_ID_BASE 0
#endif
#endif
