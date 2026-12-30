/* sa2v_optscreen.c: Game Settings UI for SA2B-Vita. Core (menu + software drawing) is plain C99; Vita driver at the end. */
#include "sa2v_ui_text.h"
#include "sa2v_optscreen.h"
#include "sa2v_font.h"
#include "sa2v_optpack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_osmem.h"

/* ------------------------------------------------------------------------------------------------ rows */
#define K_PAGE "@page"
#define K_RESTORE "@restore"
#define PCT (-1)
static const struct {
    int page; const char *key, *label, *help;
    int n; const char *val[9];
} ROWS[] = {
    { SA2V_OS_PAGE_TOP, K_PAGE,    SA2V_TEXT("Graphics", "Image"),         SA2V_TEXT("Graphics profile, frame rate and resolution.", "Profil graphique, fluidite et resolution."), SA2V_OS_PAGE_GRAPHICS, { 0 } },
    { SA2V_OS_PAGE_TOP, K_PAGE,    SA2V_TEXT("Gameplay", "Actions"),         SA2V_TEXT("Optional gameplay and control adjustments.", "Reglages du jeu et des commandes."), SA2V_OS_PAGE_GAMEPLAY, { 0 } },
    { SA2V_OS_PAGE_TOP, K_PAGE,    "Interface",        SA2V_TEXT("Loading screens and main menu shortcuts.", "Chargement et raccourcis du menu principal."), SA2V_OS_PAGE_INTERFACE, { 0 } },
    { SA2V_OS_PAGE_TOP, K_PAGE,    "Audio",            SA2V_TEXT("Music, sound effects and voice volume.", "Volume de la musique, des effets et des voix."), SA2V_OS_PAGE_AUDIO, { 0 } },
    { SA2V_OS_PAGE_TOP, K_PAGE,    SA2V_TEXT("Chao World", "Monde Chao"),       SA2V_TEXT("Optional Chao Race, Karate and Chaos Drive extras.", "Options de course, de karate et des Chaos Drives."), SA2V_OS_PAGE_CHAO, { 0 } },
    { SA2V_OS_PAGE_TOP, K_PAGE,    SA2V_TEXT("Test Cheats", "Tests"),      SA2V_TEXT("Testing aids: unlocks and emblems. Saves are not written.", "Debloque le contenu et les emblemes. Sauvegarde inactive."), SA2V_OS_PAGE_TEST, { 0 } },
    { SA2V_OS_PAGE_TOP, K_RESTORE, SA2V_TEXT("Restore Defaults", "Reinitialiser"), SA2V_TEXT("Return every setting to its Sonic Adventure 2: Battle default.", "Retablit les valeurs d'origine."), 0, { 0 } },

    { SA2V_OS_PAGE_GRAPHICS, "gfx_profile", SA2V_TEXT("Graphics Profile", "Profil graphique"), SA2V_TEXT("Original: stock visuals. Optimised: small visual tweaks for speed. Performance: fewer particles and distant updates for maximum frame rate.", "Original conserve les graphismes. Optimise ameliore la fluidite. Performance reduit les particules et la frequence des mises a jour au loin."),
      3, { "Original", SA2V_TEXT("Optimised", "Optimise"), "Performance" } },
    { SA2V_OS_PAGE_GRAPHICS, "frame_rate", SA2V_TEXT("Frame Rate", "Fluidite"), SA2V_TEXT("Unlocked: up to 60 FPS. 30 FPS: locked 30 FPS everywhere for even pacing. Game speed stays the same.", "Libre permet jusqu'a 60 images par seconde. Le mode 30 FPS fixe la cadence sans changer la vitesse du jeu."),
      2, { SA2V_TEXT("Unlocked", "Libre"), "30 FPS" } },
    { SA2V_OS_PAGE_GRAPHICS, "resolution", "Resolution", SA2V_TEXT("Full: native 960x544. Dynamic: drops to 720x408 only when GPU-bound. Lower: always 720x408 for maximum speed.", "Pleine affiche 960x544. Auto passe a 720x408 si necessaire. Basse reste a 720x408 pour plus de fluidite."),
      3, { SA2V_TEXT("Full", "Pleine"), SA2V_TEXT("Dynamic", "Auto"), SA2V_TEXT("Lower", "Basse") } },

    { SA2V_OS_PAGE_GAMEPLAY, "light_dash_tri", SA2V_TEXT("Light Dash on Triangle", "Light Dash sur Triangle"), SA2V_TEXT("Press Triangle near a trail of rings to Light Speed Dash (Sonic, Shadow). The action button keeps its other moves.", "Avec Sonic ou Shadow, appuie sur Triangle pres d'une file de Rings pour le Light Dash. La touche d'action garde ses autres fonctions."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "modern_grind", SA2V_TEXT("No Delayed Rail Grinding", "Equilibre sur les rails"), SA2V_TEXT("Stay balanced on rails: no hanging off the side, no slowing down, and no falling off on sharp curves.", "Garde l'equilibre sur les rails sans ralentir ni tomber dans les virages serres."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "no_low_bounce", SA2V_TEXT("Consistent Homing Bounce", "Rebond constant"), SA2V_TEXT("Holding jump after a homing attack always gives the high bounce.", "Apres une attaque ciblee, maintiens le saut pour toujours rebondir plus haut."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "grind_input_fix", SA2V_TEXT("Analog Stick Calibration Fix", "Calibrage du stick"), SA2V_TEXT("Fixes the over-sensitive analog stick curve from the GameCube-era port, making rail grinding and precision steering smoother.", "Reduit la sensibilite excessive du stick pour mieux controler les glissades et les virages."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "better_rail", SA2V_TEXT("Bumper Rail Switching", "Changement de rail"), SA2V_TEXT("Reliable high-speed rail switching. Default + Bumper: stick or L/R bumpers. Default only: stick. Bumper only: L/R only.", "Change de rail a pleine vitesse avec le stick, les touches L/R ou les deux."),
      4, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("Default + Bumper", "Stick et L/R"), SA2V_TEXT("Default only", "Stick seul"), SA2V_TEXT("Bumper only", "L/R seuls") } },
    { SA2V_OS_PAGE_GAMEPLAY, "homing_teleport", SA2V_TEXT("Shadow Homing Warp", "Teleportation de Shadow"), SA2V_TEXT("Shadow vanishes in a cross of light with a fading afterimage when homing onto an enemy, and reappears as he hits it.", "Shadow disparait dans un eclair en laissant une trainee et reapparait au contact de l'ennemi."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "snap_col", SA2V_TEXT("Warp Effect Colour", "Couleur de la trainee"), SA2V_TEXT("The colour of Shadow's Homing Warp light streaks and afterimage. Enable Homing Reticle to draw the effect sprites.", "Couleur de la trainee lumineuse de Shadow. Active le viseur pour afficher cet effet."),
      4, { SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Red", "Rouge") } },
    { SA2V_OS_PAGE_GAMEPLAY, K_PAGE, SA2V_TEXT("Homing Reticle", "Viseur"), SA2V_TEXT("Enable a homing lock-on reticle and pick its colour for each speed character.", "Active le viseur et choisis sa couleur pour chaque personnage de vitesse."), SA2V_OS_PAGE_HOMING, { 0 } },
    { SA2V_OS_PAGE_HOMING, "homing_reticle", SA2V_TEXT("Homing Reticle", "Viseur"), SA2V_TEXT("Shows a spinning lock-on reticle on your homing target in mid-air (Sonic, Shadow, Amy, Metal Sonic).", "Affiche un viseur rotatif sur la cible en plein vol avec Sonic, Shadow, Amy et Metal Sonic."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_HOMING, "ret_sound", SA2V_TEXT("Lock-on Sound", "Son du viseur"), SA2V_TEXT("Plays a short beep when the reticle locks onto a new target.", "Un bip signale le verrouillage d'une nouvelle cible."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_HOMING, "ret_col_sonic", SA2V_TEXT("Sonic Reticle Colour", "Viseur de Sonic"), SA2V_TEXT("The colour of the homing reticle when playing as Sonic.", "Couleur du viseur de Sonic."),
      7, { SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Light Blue", "Bleu clair"), SA2V_TEXT("Dark Blue", "Bleu nuit"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce") } },
    { SA2V_OS_PAGE_HOMING, "ret_col_shadow", SA2V_TEXT("Shadow Reticle Colour", "Viseur de Shadow"), SA2V_TEXT("The colour of the homing reticle when playing as Shadow.", "Couleur du viseur de Shadow."),
      7, { SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Light Blue", "Bleu clair"), SA2V_TEXT("Dark Blue", "Bleu nuit"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce") } },
    { SA2V_OS_PAGE_HOMING, "ret_col_amy", SA2V_TEXT("Amy Reticle Colour", "Viseur d'Amy"), SA2V_TEXT("The colour of the homing reticle when playing as Amy.", "Couleur du viseur d'Amy."),
      7, { SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Light Blue", "Bleu clair"), SA2V_TEXT("Dark Blue", "Bleu nuit"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce") } },
    { SA2V_OS_PAGE_HOMING, "ret_col_metal", SA2V_TEXT("Metal Sonic Reticle Colour", "Viseur de Metal Sonic"), SA2V_TEXT("The colour of the homing reticle when playing as Metal Sonic.", "Couleur du viseur de Metal Sonic."),
      7, { SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Light Blue", "Bleu clair"), SA2V_TEXT("Dark Blue", "Bleu nuit"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce") } },
    { SA2V_OS_PAGE_GAMEPLAY, K_PAGE, SA2V_TEXT("Somersault Colour", "Feu de roulade"), SA2V_TEXT("Choose the colour of the somersault flame and Flame Ring for each speed character.", "Choisis la couleur de la flamme de roulade et de l'anneau de feu pour chaque personnage."), SA2V_OS_PAGE_SOMERSAULT, { 0 } },
    { SA2V_OS_PAGE_SOMERSAULT, "som_col_sonic", SA2V_TEXT("Sonic Somersault Colour", "Flamme de Sonic"), SA2V_TEXT("Flame and Flame Ring colour. Original keeps the stock orange flame. Needs the Flame Ring.", "Couleur de la flamme. Original conserve la flamme orange. Necessite l'anneau de feu."),
      7, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce"), SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Light Blue", "Bleu clair") } },
    { SA2V_OS_PAGE_SOMERSAULT, "som_col_shadow", SA2V_TEXT("Shadow Somersault Colour", "Flamme de Shadow"), SA2V_TEXT("Flame and Flame Ring colour. Original keeps the stock orange flame. Needs the Flame Ring.", "Couleur de la flamme. Original conserve la flamme orange. Necessite l'anneau de feu."),
      7, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce"), SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Light Blue", "Bleu clair") } },
    { SA2V_OS_PAGE_SOMERSAULT, "som_col_amy", SA2V_TEXT("Amy Somersault Colour", "Flamme d'Amy"), SA2V_TEXT("Flame and Flame Ring colour. Original keeps the stock orange flame. Needs the Flame Ring.", "Couleur de la flamme. Original conserve la flamme orange. Necessite l'anneau de feu."),
      7, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce"), SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Light Blue", "Bleu clair") } },
    { SA2V_OS_PAGE_SOMERSAULT, "som_col_metal", SA2V_TEXT("Metal Sonic Somersault Colour", "Flamme de Metal Sonic"), SA2V_TEXT("Flame and Flame Ring colour. Original keeps the stock orange flame. Needs the Flame Ring.", "Couleur de la flamme. Original conserve la flamme orange. Necessite l'anneau de feu."),
      7, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Dark Purple", "Violet fonce"), SA2V_TEXT("Green", "Vert"), SA2V_TEXT("Light Blue", "Bleu clair") } },
    { SA2V_OS_PAGE_GAMEPLAY, K_PAGE, SA2V_TEXT("Ancient Light Colour", "Lumiere ancienne"), SA2V_TEXT("Choose the colour of the Ancient Light charge glow for each speed character.", "Choisis la couleur de la lueur pendant la charge de la Lumiere ancienne."), SA2V_OS_PAGE_ALIGHT, { 0 } },
    { SA2V_OS_PAGE_ALIGHT, "alc_col_sonic", SA2V_TEXT("Sonic Ancient Light Colour", "Lueur de Sonic"), SA2V_TEXT("Charge glow colour. Original keeps the stock glow. Needs the Ancient Light.", "Original conserve la lueur initiale. Necessite la Lumiere ancienne."),
      8, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Purple", "Violet"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Green", "Vert"), "Orange" } },
    { SA2V_OS_PAGE_ALIGHT, "alc_col_shadow", SA2V_TEXT("Shadow Ancient Light Colour", "Lueur de Shadow"), SA2V_TEXT("Charge glow colour. Original keeps the stock glow. Needs the Ancient Light.", "Original conserve la lueur initiale. Necessite la Lumiere ancienne."),
      8, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Purple", "Violet"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Green", "Vert"), "Orange" } },
    { SA2V_OS_PAGE_ALIGHT, "alc_col_amy", SA2V_TEXT("Amy Ancient Light Colour", "Lueur d'Amy"), SA2V_TEXT("Charge glow colour. Original keeps the stock glow. Needs the Ancient Light.", "Original conserve la lueur initiale. Necessite la Lumiere ancienne."),
      8, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Purple", "Violet"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Green", "Vert"), "Orange" } },
    { SA2V_OS_PAGE_ALIGHT, "alc_col_metal", SA2V_TEXT("Metal Sonic Ancient Light Colour", "Lueur de Metal Sonic"), SA2V_TEXT("Charge glow colour. Original keeps the stock glow. Needs the Ancient Light.", "Original conserve la lueur initiale. Necessite la Lumiere ancienne."),
      8, { "Original", SA2V_TEXT("Blue", "Bleu"), SA2V_TEXT("Red", "Rouge"), SA2V_TEXT("Pink", "Rose"), SA2V_TEXT("Purple", "Violet"), SA2V_TEXT("Yellow", "Jaune"), SA2V_TEXT("Green", "Vert"), "Orange" } },
    { SA2V_OS_PAGE_GAMEPLAY, "mech_walker_physics", SA2V_TEXT("Chao Walker Mech Speed", "Vitesse du Chao Walker"), SA2V_TEXT("Tails, Eggman and Dark Chao Walker use the Chao Walker's faster mech running speed and acceleration.", "Tails, Eggman et le Dark Chao Walker gagnent la vitesse et l'acceleration du Chao Walker."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_GAMEPLAY, "infinite_lives", SA2V_TEXT("Infinite Lives", "Vies infinies"), SA2V_TEXT("Lives never run out. The life icon stays on screen without the number.", "Les vies sont illimitees. Seule l'icone reste visible."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },

    { SA2V_OS_PAGE_INTERFACE, "hide_loading", SA2V_TEXT("Hide Loading Screen", "Masquer le chargement"), SA2V_TEXT("Off shows Now Loading everywhere. On hides Omochao tips and Now Loading. Hybrid shows it everywhere except before a stage title card.", "Non affiche toujours le chargement. Oui le masque avec les conseils d'Omochao. Mixte le masque avant le titre du niveau."),
      3, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui"), SA2V_TEXT("Hybrid", "Mixte") } },
    { SA2V_OS_PAGE_INTERFACE, "cw_menu_btn", SA2V_TEXT("Main Menu Chao World Button", "Raccourci Monde Chao"), SA2V_TEXT("Adds a CHAO WORLD shortcut button directly to the main menu.", "Ajoute un raccourci vers le Monde Chao au menu principal."),
      2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },

    { SA2V_OS_PAGE_AUDIO, "music_vol", SA2V_TEXT("Music Volume", "Volume musical"), SA2V_TEXT("How loud the music plays. Press Left or Right to adjust.", "Regle la musique avec les touches gauche et droite."), PCT, { 0 } },
    { SA2V_OS_PAGE_AUDIO, "sfx_vol",   SA2V_TEXT("Sound Effects Volume", "Volume des effets"), SA2V_TEXT("How loud sound effects play. Cutscenes keep their own level.", "Volume des effets sonores. Les scenes gardent leur propre volume."), PCT, { 0 } },
    { SA2V_OS_PAGE_AUDIO, "voice_vol", SA2V_TEXT("Voice Volume", "Volume des voix"), SA2V_TEXT("How loud character voices play.", "Regle le volume des voix des personnages."), PCT, { 0 } },

    { SA2V_OS_PAGE_CHAO, "chao_race_prize", SA2V_TEXT("Chao Race Prizes", "Prix des courses Chao"), SA2V_TEXT("Every Chao Race awards Chaos Drives and Rings when you return to the garden.", "Apres chaque course, gagne des Chaos Drives et des Rings au retour au jardin."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_karate_prize", SA2V_TEXT("Chao Karate Prizes", "Prix du karate Chao"), SA2V_TEXT("Winning a Chao Karate tournament awards Chaos Drives and Rings. Every round won gives 100 Rings.", "Gagne des Chaos Drives et des Rings en remportant un tournoi, plus 100 Rings par manche gagnee."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_lose_prize", SA2V_TEXT("Prizes When Losing", "Prix de consolation"), SA2V_TEXT("A Chao that does not win still earns a third of the prize.", "Meme en cas de defaite, ton Chao gagne un tiers du prix."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_prize_preview", SA2V_TEXT("Prize Preview", "Apercu des prix"), SA2V_TEXT("Shows each race's and tournament's prize on the select menus.", "Affiche les prix des courses et des tournois dans les menus de selection."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_drive_power", SA2V_TEXT("Chaos Drive Power", "Force des Chaos Drives"), SA2V_TEXT("How much a Chaos Drive raises its stat.", "Gain de capacite par Chaos Drive."), 3, { "Normal", "x2", "x3" } },
    { SA2V_OS_PAGE_CHAO, "chao_drive_lucky", SA2V_TEXT("Lucky Chaos Drives", "Chaos Drives bonus"), SA2V_TEXT("A Chao has a 25% chance to leave its Chaos Drive behind to be used again.", "Ton Chao a une chance sur quatre de laisser le Chaos Drive pour une autre utilisation."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_drive_magnet", SA2V_TEXT("Magnetic Chaos Drives", "Chaos Drives aimantes"), SA2V_TEXT("Chaos Drives dropped by enemies fly straight to you.", "Les Chaos Drives laches par les ennemis viennent vers toi."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_immortal", SA2V_TEXT("Immortal Chao", "Chao immortels"), SA2V_TEXT("Chao never die of old age and never reincarnate. They stay at their current life stage.", "Les Chao ne meurent plus de vieillesse et ne se reincarnent plus. Ils gardent leur forme actuelle."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_CHAO, "chao_hud", SA2V_TEXT("Chao World HUD", "Affichage Chao"), SA2V_TEXT("Shows your Ring total while in Chao World.", "Affiche le total de Rings dans le Monde Chao."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },

    { SA2V_OS_PAGE_TEST, "cheat_unlock_all", SA2V_TEXT("Unlock Everything (test)", "Tout debloquer (test)"), SA2V_TEXT("Testing only: opens every stage and upgrade. Your save is NOT written while this is on.", "Ouvre tous les niveaux et les ameliorations. Sauvegarde inactive pendant le test."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
    { SA2V_OS_PAGE_TEST, "cheat_emblems", SA2V_TEXT("All Emblems (test)", "Tous les emblemes (test)"), SA2V_TEXT("Testing only: 180 emblems. Your save is NOT written while this is on.", "Donne les 180 emblemes. Sauvegarde inactive pendant le test."), 2, { SA2V_TEXT("Off", "Non"), SA2V_TEXT("On", "Oui") } },
};
#define NROWS_ALL (int)(sizeof ROWS / sizeof ROWS[0])
static const char *const PAGE_NAMES[SA2V_OS_PAGE_COUNT] = {
    [SA2V_OS_PAGE_TOP]        = SA2V_TEXT("GAME SETTINGS", "PARAMETRES"),
    [SA2V_OS_PAGE_GRAPHICS]   = SA2V_TEXT("GRAPHICS", "IMAGE"),
    [SA2V_OS_PAGE_GAMEPLAY]   = SA2V_TEXT("GAMEPLAY", "ACTIONS"),
    [SA2V_OS_PAGE_INTERFACE]  = "INTERFACE",
    [SA2V_OS_PAGE_AUDIO]      = "AUDIO",
    [SA2V_OS_PAGE_CHAO]       = SA2V_TEXT("CHAO WORLD", "MONDE CHAO"),
    [SA2V_OS_PAGE_HOMING]     = SA2V_TEXT("HOMING RETICLE", "VISEUR"),
    [SA2V_OS_PAGE_SOMERSAULT] = SA2V_TEXT("SOMERSAULT COLOUR", "FEU DE ROULADE"),
    [SA2V_OS_PAGE_TEST]       = SA2V_TEXT("TEST CHEATS", "TESTS"),
    [SA2V_OS_PAGE_ALIGHT]     = SA2V_TEXT("ANCIENT LIGHT COLOUR", "LUMIERE ANCIENNE"),
};
const char *sa2v_optscreen_page_name(int page) { return (page >= 0 && page < SA2V_OS_PAGE_COUNT && PAGE_NAMES[page]) ? PAGE_NAMES[page] : ""; }

static int is_page(int r)    { return !strcmp(ROWS[r].key, K_PAGE); }
static int is_restore(int r) { return !strcmp(ROWS[r].key, K_RESTORE); }
static int is_option(int r)  { return ROWS[r].key[0] != '@'; }

static const sa2v_opt_desc *find_desc(const char *key) {
    for (unsigned i = 0; i < sa2v_opt_count; i++) if (!strcmp(sa2v_opt_table[i].key, key)) return &sa2v_opt_table[i];
    return NULL;
}
static int is_fr(int r) { return !strcmp(ROWS[r].key, "frame_rate"); }
static int row_get(const sa2v_options_t *o, int r) {
    const sa2v_opt_desc *d = find_desc(ROWS[r].key);
    const int v = d ? *(const int *)((const char *)o + d->offset) : 0;
    return is_fr(r) ? (v != 0) : v;
}
static int row_count(int r) {
    const sa2v_opt_desc *d = is_option(r) ? find_desc(ROWS[r].key) : NULL;
    int n = ROWS[r].n == PCT ? (d ? d->max + 1 : 101) : ROWS[r].n;
    if (d && d->max + 1 < n && !is_fr(r)) n = d->max + 1;
    return n;
}
static int row_hidden(const sa2v_optscreen *s, int r) {
    if (is_page(r) && ROWS[r].n == SA2V_OS_PAGE_TEST && !s->cheats_unlocked) return 1;
    return 0;
}
static int page_has_rows(int page) {
    for (int r = 0; r < NROWS_ALL; r++) if (ROWS[r].page == page && is_option(r) && find_desc(ROWS[r].key)) return 1;
    return 0;
}
static void open_page(sa2v_optscreen *s, int page) {
    s->page = page; s->nrows = 0; s->sel = 0;
    for (int r = 0; r < NROWS_ALL && s->nrows < SA2V_OS_MAX_ROWS; r++) {
        if (ROWS[r].page != page || row_hidden(s, r)) continue;
        if (is_option(r) && !find_desc(ROWS[r].key)) continue;
        if (is_page(r) && !page_has_rows(ROWS[r].n)) continue;
        s->row[s->nrows++] = r;
    }
}

void sa2v_optscreen_init(sa2v_optscreen *s, const sa2v_options_t *current) {
    memset(s, 0, sizeof *s);
    s->o = *current;
    s->restyle = sa2v_optscreen_gs_ready();
    open_page(s, SA2V_OS_PAGE_TOP);
}

int sa2v_optscreen_row_key(const sa2v_optscreen *s, int i, const char **key) {
    const int r = s->row[i];
    *key = is_page(r) ? ROWS[r].label : ROWS[r].key;
    return is_option(r);
}
const char *sa2v_optscreen_row_label(const sa2v_optscreen *s, int i) { return ROWS[s->row[i]].label; }
const char *sa2v_optscreen_row_value(const sa2v_optscreen *s, int i) {
    const int r = s->row[i];
    if (!is_option(r)) return "";
    const int v = row_get(&s->o, r);
    if (ROWS[r].n == PCT) { static char pb[SA2V_OS_MAX_ROWS][8]; char *b = pb[i & (SA2V_OS_MAX_ROWS - 1)]; snprintf(b, 8, "%d %%", v); return b; }
    return v >= 0 && v < ROWS[r].n ? ROWS[r].val[v] : "?";
}

static void change(sa2v_optscreen *s, int d) {
    const int r = s->row[s->sel];
    if (!is_option(r)) return;
    const int n = row_count(r);
    int v;
    if (ROWS[r].n == PCT) {
        const int c = row_get(&s->o, r);
        v = d > 0 ? (c / 5 + 1) * 5 : (c + 4) / 5 * 5 - 5;
        v = v < 0 ? 0 : v > n - 1 ? n - 1 : v;
        if (v == c) { s->sound = SA2V_OS_SND_BACK; return; }
    } else v = ((row_get(&s->o, r) + d) % n + n) % n;
    char b[12]; snprintf(b, sizeof b, "%d", is_fr(r) ? (v ? 2 : 0) : v);
    sa2v_options_set(&s->o, ROWS[r].key, b);
    s->sound = SA2V_OS_SND_CHANGE;
}

static int input_core(sa2v_optscreen *s, unsigned p) {
    s->sound = SA2V_OS_SND_NONE;
    if (s->result) return s->result;
    if (!s->confirm && (p & SA2V_OS_CHEAT_COMBO)) {
        s->cheats_unlocked = !s->cheats_unlocked;
        if (s->page == SA2V_OS_PAGE_TEST && !s->cheats_unlocked) {
            open_page(s, SA2V_OS_PAGE_TOP);
            s->sound = SA2V_OS_SND_BACK;
            return s->result;
        }
        if (s->cheats_unlocked) {
            open_page(s, SA2V_OS_PAGE_TOP);
            for (int i = 0; i < s->nrows; i++)
                if (is_page(s->row[i]) && ROWS[s->row[i]].n == SA2V_OS_PAGE_TEST) { s->sel = i; break; }
        } else if (s->page == SA2V_OS_PAGE_TOP) {
            const int cur_r = s->nrows ? s->row[s->sel] : -1;
            open_page(s, SA2V_OS_PAGE_TOP);
            if (cur_r >= 0) {
                for (int i = 0; i < s->nrows; i++) if (s->row[i] == cur_r) { s->sel = i; break; }
            }
        }
        s->sound = s->cheats_unlocked ? SA2V_OS_SND_SELECT : SA2V_OS_SND_BACK;
        return s->result;
    }
    if (!s->nrows) return s->result;
    if (s->confirm) {
        if (p & (SA2V_OS_LEFT | SA2V_OS_RIGHT | SA2V_OS_UP | SA2V_OS_DOWN)) { s->confirm_sel ^= 1; s->sound = SA2V_OS_SND_MOVE; }
        if (p & SA2V_OS_CROSS) {
            if (s->confirm_sel == 0) sa2v_options_reset_version(&s->o);
            s->confirm = 0; s->sound = s->confirm_sel == 0 ? SA2V_OS_SND_SELECT : SA2V_OS_SND_BACK;
        } else if (p & (SA2V_OS_CIRCLE | SA2V_OS_TRIANGLE)) { s->confirm = 0; s->sound = SA2V_OS_SND_BACK; }
        return s->result;
    }
    if (p & SA2V_OS_STARTBTN) { s->result = SA2V_OS_START; s->sound = SA2V_OS_SND_SELECT; return s->result; }
    if (s->restyle && s->page == SA2V_OS_PAGE_TOP) p &= ~(unsigned)(SA2V_OS_LEFT | SA2V_OS_RIGHT);
    if (p & SA2V_OS_UP)    { s->sel = (s->sel + s->nrows - 1) % s->nrows; s->sound = SA2V_OS_SND_MOVE; }
    if (p & SA2V_OS_DOWN)  { s->sel = (s->sel + 1) % s->nrows; s->sound = SA2V_OS_SND_MOVE; }
    if (p & SA2V_OS_LEFT)  change(s, -1);
    if (p & SA2V_OS_RIGHT) change(s, +1);
    const int r = s->row[s->sel];
    if (p & SA2V_OS_TRIANGLE) { s->confirm = 1; s->confirm_sel = 1; s->sound = SA2V_OS_SND_SELECT; }
    else if (p & SA2V_OS_CROSS) {
        if (is_page(r)) { if (s->page == SA2V_OS_PAGE_TOP) s->top_sel = s->sel; else s->sub_sel = s->sel; open_page(s, ROWS[r].n); s->sound = SA2V_OS_SND_SELECT; }
        else if (is_restore(r)) { s->confirm = 1; s->confirm_sel = 1; s->sound = SA2V_OS_SND_SELECT; }
        else change(s, +1);
    } else if (p & SA2V_OS_CIRCLE) {
        if (s->page == SA2V_OS_PAGE_HOMING || s->page == SA2V_OS_PAGE_SOMERSAULT || s->page == SA2V_OS_PAGE_ALIGHT) { open_page(s, SA2V_OS_PAGE_GAMEPLAY); s->sel = s->sub_sel; s->sound = SA2V_OS_SND_BACK; }
        else if (s->page != SA2V_OS_PAGE_TOP) { open_page(s, SA2V_OS_PAGE_TOP); s->sel = s->top_sel; s->sound = SA2V_OS_SND_BACK; }
        else { s->result = SA2V_OS_EXIT; s->sound = SA2V_OS_SND_BACK; }
    }
    return s->result;
}

static int gs_scroll_follow(int scroll, int sel, int rows);
int sa2v_optscreen_input(sa2v_optscreen *s, unsigned p) {
    const int page = s->page, r = input_core(s, p);
    if (s->page != page) s->list_y = 0;
    if (s->restyle && s->page != SA2V_OS_PAGE_TOP) s->list_y = gs_scroll_follow(s->list_y, s->sel, s->nrows);
    return r;
}

int sa2v_optfile_get_int(const char *path, const char *key, int *value) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return -1;
    char line[256]; int found = 0; const size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) {
        char *p = line; while (*p == ' ' || *p == '\t') p++;
        if (!strncmp(p, key, kl)) {
            char *q = p + kl; while (*q == ' ' || *q == '\t') q++;
            if (*q == '=') { char *e; long v = strtol(q + 1, &e, 0); if (e != q + 1) { *value = (int)v; found = 1; } }
        }
    }
    fclose(f);
    return found;
}

/* ------------------------------------------------------------------------------------------------ drawing */
#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
static inline uint32_t mix(uint32_t d, uint32_t c, unsigned a) {
    const unsigned ia = 255 - a;
    const unsigned r = ((d & 0xFF) * ia + (c & 0xFF) * a) / 255, g = (((d >> 8) & 0xFF) * ia + ((c >> 8) & 0xFF) * a) / 255,
                   b = (((d >> 16) & 0xFF) * ia + ((c >> 16) & 0xFF) * a) / 255;
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}
static int g_clip_on, g_clip_r[4];
static inline void plot(sa2v_canvas *c, int x, int y, uint32_t col, unsigned a) {
    if ((unsigned)x < (unsigned)c->w && (unsigned)y < (unsigned)c->h && a && (!g_clip_on || (x >= g_clip_r[0] && x < g_clip_r[2] && y >= g_clip_r[1] && y < g_clip_r[3]))) {
        uint32_t *p = &c->px[y * c->stride + x];
        *p = a >= 255 ? col : mix(*p, col, a);
    }
}
static void quad(sa2v_canvas *c, int x0, int y0, int x1, int y1, float slant, uint32_t col, unsigned a) {
    for (int y = y0; y < y1; y++) {
        const float sh = slant * (float)(y - y0);
        const int xa = x0 - (int)sh, xb = x1 - (int)sh;
        for (int x = xa; x < xb; x++) plot(c, x, y, col, a);
    }
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void dim_all(sa2v_canvas *c, uint32_t col, unsigned a) {
    unsigned char t[3][256];
    const unsigned ia = 255 - a;
    for (int ch = 0; ch < 3; ch++) for (unsigned v = 0; v < 256; v++) t[ch][v] = (unsigned char)((v * ia + ((col >> (8 * ch)) & 0xFF) * a) / 255);
    for (int y = 0; y < c->h; y++) {
        uint32_t *row = &c->px[(size_t)y * (size_t)c->stride];
        for (int x = 0; x < c->w; x++) { const uint32_t d = row[x]; row[x] = 0xFF000000u | (uint32_t)t[2][(d >> 16) & 0xFF] << 16 | (uint32_t)t[1][(d >> 8) & 0xFF] << 8 | t[0][d & 0xFF]; }
    }
}

static const sa2v_optpack *g_pack;
static sa2v_optpack *g_owned;
static uint32_t *g_bgc;
static int g_bgc_w, g_bgc_h;
int sa2v_os_textlayer_off;
static void tl_drop(void);
static void inc_invalidate(void);
static void desc_drop(void);
static void gs_free(void);
static void bg_drop(void) { inc_invalidate(); desc_drop(); os_free(g_bgc); g_bgc = NULL; g_bgc_w = g_bgc_h = 0; tl_drop(); }
void sa2v_optscreen_set_pack(const sa2v_optpack *p) { bg_drop(); g_pack = p; }
int sa2v_optscreen_use_pack(const char *path) {
    sa2v_optscreen_free_pack();
    g_owned = sa2v_optpack_load(path, NULL);
    g_pack = g_owned;
    return g_owned != NULL && sa2v_optpack_has_font(g_owned);
}
void sa2v_optscreen_free_pack(void) { gs_free(); bg_drop(); g_pack = NULL; sa2v_optpack_free(g_owned); g_owned = NULL; }
static int pk(void) { return g_pack && sa2v_optpack_has_font(g_pack); }
static int pack_h(const sa2v_font *f) { return f == &sa2v_font44 ? 50 : f == &sa2v_font30 ? 34 : 26; }
static int fh(const sa2v_font *f) { return pk() ? pack_h(f) : f->line_h; }

static int text_w(const sa2v_font *f, const char *t) {
    if (pk()) return sa2v_optpack_text_w(g_pack, t, pack_h(f));
    int w = 0;
    for (; *t; t++) { const int ch = (unsigned char)*t; if (ch >= 32 && ch < 127) w += f->g[ch - 32].adv; }
    return w;
}
static void text(sa2v_canvas *c, const sa2v_font *f, int x, int y, const char *t, uint32_t col) {
    if (pk()) { sa2v_optpack_text(c, g_pack, x, y, t, pack_h(f), col); return; }
    for (; *t; t++) {
        const int ch = (unsigned char)*t;
        if (ch < 32 || ch >= 127) continue;
        const sa2v_glyph *g = &f->g[ch - 32];
        const unsigned char *b = f->bits + g->off;
        for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) plot(c, x + g->x + i, y + g->y + j, col, b[j * g->w + i]);
        x += g->adv;
    }
}
static void text_shadow(sa2v_canvas *c, const sa2v_font *f, int x, int y, const char *t, uint32_t col, int d) {
    text(c, f, x + d, y + d, t, RGB(0, 0, 0));
    text(c, f, x, y, t, col);
}

static float seg_dist(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay;
    float t = (wx * vx + wy * vy) / (vx * vx + vy * vy); t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float dx = wx - t * vx, dy = wy - t * vy;
    return sqrtf(dx * dx + dy * dy);
}
static unsigned cover(float dist, float half) { const float v = half - dist + 0.5f; return v <= 0 ? 0 : v >= 1 ? 255 : (unsigned)(v * 255); }
static void button(sa2v_canvas *c, int cx, int cy, int kind) {
    const int R = 13;
    for (int y = -R - 1; y <= R + 1; y++) for (int x = -R - 1; x <= R + 1; x++) {
        const float px = (float)x, py = (float)y, r = sqrtf(px * px + py * py);
        plot(c, cx + x, cy + y, RGB(20, 20, 28), cover(r, (float)R));
        unsigned a;
        if (kind == 0) {
            const float d1 = seg_dist(px, py, -6, -6, 6, 6), d2 = seg_dist(px, py, -6, 6, 6, -6);
            a = cover(d1 < d2 ? d1 : d2, 1.6f);
            plot(c, cx + x, cy + y, RGB(124, 178, 232), a);
        } else {
            const float d = r > 7 ? r - 7 : 7 - r;
            a = cover(d, 1.6f);
            plot(c, cx + x, cy + y, RGB(255, 102, 102), a);
        }
    }
}

#define ROW_Y0 90
#define ROW_STEP 44
#define ROW_H 39

static void button_any(sa2v_canvas *c, int cx, int cy, int kind) {
    if (kind < 2) { button(c, cx, cy, kind); return; }
    if (kind == 2) {
        const int R = 13;
        for (int y = -R - 1; y <= R + 1; y++) for (int x = -R - 1; x <= R + 1; x++) {
            const float px = (float)x, py = (float)y, r = sqrtf(px * px + py * py);
            plot(c, cx + x, cy + y, RGB(20, 20, 28), cover(r, (float)R));
            const float d = fminf(seg_dist(px, py, 0, -7, -7, 5), fminf(seg_dist(px, py, -7, 5, 7, 5), seg_dist(px, py, 7, 5, 0, -7)));
            plot(c, cx + x, cy + y, RGB(64, 226, 160), cover(d, 1.6f));
        }
        return;
    }
    for (int y = -12; y <= 12; y++) for (int x = -42; x <= 42; x++) {
        const float ex = fmaxf(0.f, fabsf((float)x) - 30.f), r = sqrtf(ex * ex + (float)(y * y));
        plot(c, cx + x, cy + y, RGB(20, 20, 28), cover(r, 12.f));
    }
    if (pk()) { const int ph = 20; sa2v_optpack_text(c, g_pack, cx - sa2v_optpack_text_w(g_pack, "START", ph) / 2, cy - ph / 2, "START", ph, RGB(230, 230, 236)); return; }
    text(c, &sa2v_font22, cx - text_w(&sa2v_font22, "START") / 2, cy - sa2v_font22.line_h / 2 + 1, "START", RGB(230, 230, 236));
}

static int wrap_text(sa2v_canvas *c, const sa2v_font *f, int x, int y, int w, int lines, const char *h, uint32_t col) {
    for (int line = 0; line < lines && *h; line++, y += pk() ? pack_h(f) + 4 : f->line_h) {
        char buf[160]; int n = 0, cut = 0;
        for (int tw = 0; h[n] && n < (int)sizeof buf - 1; n++) {
            const int ch = (unsigned char)h[n];
            if (ch == ' ') cut = n;
            if (pk()) { char one[160]; memcpy(one, h, (size_t)n + 1); one[n + 1] = 0; tw = text_w(f, one); }
            else if (ch >= 32 && ch < 127) tw += f->g[ch - 32].adv;
            if (tw > w) break;
        }
        if (h[n] && cut) n = cut;
        memcpy(buf, h, (size_t)n); buf[n] = 0;
        text(c, f, x, y, buf, col);
        h += n; while (*h == ' ') h++;
    }
    return y;
}

static const char *help_text(const sa2v_optscreen *s, char *tmp, size_t tn) {
    const int r = s->row[s->sel];
    const char *h = s->note ? s->note : ROWS[r].help[0] ? ROWS[r].help : "";
    if (!h[0]) { const sa2v_opt_desc *d = find_desc(ROWS[r].key); h = d ? d->help : ""; }
    if (!s->note && is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key)) {
        int dv = 0; sa2v_options_default(&s->o, ROWS[r].key, &dv);
        char dvs[8]; snprintf(dvs, sizeof dvs, "%d %%", dv);
        snprintf(tmp, tn, SA2V_TEXT("%s (Default: %s)", "%s (Defaut : %s)"), h, ROWS[r].n == PCT ? dvs : dv >= 0 && dv < ROWS[r].n ? ROWS[r].val[dv] : "?");
        h = tmp;
    } else if (!s->note && is_restore(r)) {
        const int cc = sa2v_options_custom_count(&s->o, 0);
        snprintf(tmp, tn, SA2V_TEXT("%s %d setting%s changed.", "%s %d modification%s"), h, cc, cc == 1 ? "" : "s");
        h = tmp;
    }
    return h;
}

/* ---- A2 fallback look */
static int a2_ok(void) {
    static const char *const need[] = { "bg", "sik", "plate_s", "plate_l", "csol", "yaj" };
    if (!pk()) return 0;
    for (unsigned i = 0; i < sizeof need / sizeof need[0]; i++) if (!sa2v_optpack_image(g_pack, need[i], NULL)) return 0;
    return 1;
}
static uint32_t acol(unsigned r, unsigned g, unsigned b, unsigned a) { return (a << 24) | (b << 16) | (g << 8) | r; }
static uint32_t dimt(int d255) { return acol((unsigned)d255, (unsigned)d255, (unsigned)d255, 255); }
static void a2_bar(sa2v_canvas *c, int bright, int x, int y, int w, int h, int corner, int dim255, int gain256) {
    sa2v_optpack_nine_gain(c, g_pack, "sik", 0, bright ? 0 : 43, 256, bright ? 42 : 41, corner, x, y, w, h, dimt(dim255), gain256);
}
static void a2_plate(sa2v_canvas *c, const char *name, int sh, int x, int y, int w, int h, int corner, int dim255) {
    sa2v_optpack_nine(c, g_pack, name, 0, 0, 256, sh, corner, x, y, w, h, dimt(dim255));
}
static void a2_cursor(sa2v_canvas *c, int x, int y, int w, int h, int m) {
    sa2v_optpack_nine(c, g_pack, "csol", 0, 0, 80, 80, 22, x - m, y - m, w + 2 * m, h + 2 * m, 0xFFFFFFFFu);
}
static int a2_tw(const char *t, int px) { return sa2v_optpack_text_w(g_pack, t, px); }

#define TL_MAX 128
#define TL_BYTES (4u << 20)
typedef struct { char t[160]; int px; uint32_t col; int w, h, ox, oy; uint32_t *rgba; sa2v_runs runs; } tlayer;
static tlayer g_tl[TL_MAX]; static int g_ntl; static size_t g_tl_bytes;
static void tl_drop(void) { for (int i = 0; i < g_ntl; i++) { os_free(g_tl[i].rgba); sa2v_optpack_runs_free(&g_tl[i].runs); } g_ntl = 0; g_tl_bytes = 0; }
static const tlayer *tl_get(const char *t, int px, uint32_t col, int sh) {
    if (strlen(t) >= sizeof g_tl[0].t) return NULL;
    for (int i = 0; i < g_ntl; i++) if (g_tl[i].px == px && g_tl[i].col == col && !strcmp(g_tl[i].t, t)) return &g_tl[i];
    const int tw = a2_tw(t, px), m = 2 + sh, w = tw + 2 * m + 8, h = px * 2 + 2 * m;
    if (w <= 0 || h <= 0 || (size_t)w * (size_t)h > 512u * 256u) return NULL;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    if (g_ntl == TL_MAX || g_tl_bytes + bytes > TL_BYTES) tl_drop();
    if (g_clip_on) sa2v_optpack_clear_clip();
    uint32_t *cov = os_malloc(bytes), *lay = os_calloc((size_t)w * (size_t)h, 4u);
    float *L = (cov && lay) ? os_calloc((size_t)w * (size_t)h * 4u, sizeof(float)) : NULL;
    if (!L) {
        os_free(cov); os_free(lay);
        if (g_clip_on) sa2v_optpack_set_clip(g_clip_r[0], g_clip_r[1], g_clip_r[2], g_clip_r[3]);
        return NULL;
    }
    const int bx = m, by = m;
    static const int dx[6] = { 0, -1, 1, 0, 0, 0 }, dy[6] = { 0, 0, 0, -1, 1, 0 };
    for (int k = 0; k < 6; k++) {
        const uint32_t pc = k == 0 ? acol(0, 0, 24, 217) : k < 5 ? acol(0, 8, 40, 204) : col;
        const int ox = k == 0 ? sh : dx[k], oy = k == 0 ? sh : dy[k];
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) cov[i] = 0xFF000000u;
        sa2v_canvas cc = { cov, w, h, w };
        sa2v_optpack_text(&cc, g_pack, bx + ox, by + oy, t, px, (pc & 0xFF000000u) | 0x00FFFFFFu);
        const float cr = (float)(pc & 0xFF) / 255.f, cg = (float)((pc >> 8) & 0xFF) / 255.f, cb = (float)((pc >> 16) & 0xFF) / 255.f;
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
            const unsigned a8 = cov[i] & 0xFF;
            if (!a8) continue;
            const float a = (float)a8 / 255.f, ia = 1.f - a; float *q = &L[i * 4];
            q[0] = cr * a + q[0] * ia; q[1] = cg * a + q[1] * ia; q[2] = cb * a + q[2] * ia; q[3] = a + q[3] * ia;
        }
    }
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
        const float *q = &L[i * 4];
        const unsigned A = (unsigned)(q[3] * 255.f + 0.5f);
        if (!A) continue;
        lay[i] = A << 24 | (unsigned)(q[2] * 255.f + 0.5f) << 16 | (unsigned)(q[1] * 255.f + 0.5f) << 8 | (unsigned)(q[0] * 255.f + 0.5f);
    }
    os_free(L); os_free(cov);
    if (g_clip_on) sa2v_optpack_set_clip(g_clip_r[0], g_clip_r[1], g_clip_r[2], g_clip_r[3]);
    tlayer *e = &g_tl[g_ntl++];
    snprintf(e->t, sizeof e->t, "%s", t); e->px = px; e->col = col; e->w = w; e->h = h; e->ox = bx; e->oy = by; e->rgba = lay; sa2v_optpack_runs_build(&e->runs, lay, w, h);
    g_tl_bytes += bytes;
    return e;
}
static inline uint32_t tl_blend(uint32_t o, uint32_t v) {
    const unsigned ia = 255 - (v >> 24);
    uint32_t rb = (o & 0x00FF00FFu) * ia + 0x007F007Fu, g = ((o >> 8) & 0xFFu) * ia + 127u;
    rb = (((rb + 0x00010001u + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu) + (v & 0x00FF00FFu);
    g = ((g + 1 + (g >> 8)) >> 8) + ((v >> 8) & 0xFFu);
    rb |= ((rb >> 8) & 0x00010001u) * 255u; rb &= 0x00FF00FFu;
    if (g > 255) g = 255;
    return 0xFF000000u | rb | g << 8;
}
static void tl_draw(sa2v_canvas *c, const tlayer *e, int x, int y) {
    const int x0 = x - e->ox, y0 = y - e->oy;
    int cr[4]; sa2v_optpack_get_clip(c, cr);
    const int i0 = cr[0] - x0 > 0 ? cr[0] - x0 : 0, i1 = cr[2] - x0 < e->w ? cr[2] - x0 : e->w;
    const int j0 = cr[1] - y0 > 0 ? cr[1] - y0 : 0, j1 = cr[3] - y0 < e->h ? cr[3] - y0 : e->h;
    for (int j = j0; j < j1; j++) {
        const uint32_t *s = e->rgba + (size_t)j * e->w;
        uint32_t *row = &c->px[(size_t)(y0 + j) * (size_t)c->stride + x0];
        if (e->runs.row) {
            for (uint32_t q = e->runs.row[j]; q < e->runs.row[j + 1]; q++) {
                int a0 = (int)e->runs.run[2 * q], a1 = a0 + (int)(e->runs.run[2 * q + 1] & 0x7FFFFFFFu);
                if (a0 < i0) a0 = i0;
                if (a1 > i1) a1 = i1;
                if (e->runs.run[2 * q + 1] & 0x80000000u) { for (int i = a0; i < a1; i++) row[i] = s[i] | 0xFF000000u; }
                else for (int i = a0; i < a1; i++) row[i] = tl_blend(row[i], s[i]);
            }
            continue;
        }
        for (int i = i0; i < i1; i++) {
            const uint32_t v = s[i];
            if (!v) continue;
            row[i] = (v >> 24) >= 255 ? (v | 0xFF000000u) : tl_blend(row[i], v);
        }
    }
}
static void a2_text(sa2v_canvas *c, int x, int cy, int px, const char *t, uint32_t col, int align, int shadow) {
    const int w = a2_tw(t, px);
    if (align == 1) x -= w / 2; else if (align == 2) x -= w;
    const int y = cy - (25 * px + 24) / 48, sh = px / 11 > 1 ? (px + 5) / 11 : 1;
    if (shadow && !sa2v_os_textlayer_off) { const tlayer *e = tl_get(t, px, col, sh); if (e) { tl_draw(c, e, x, y); return; } }
    if (shadow) sa2v_optpack_text(c, g_pack, x + sh, y + sh, t, px, acol(0, 0, 24, 217));
    static const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
    if (shadow) for (int k = 0; k < 4; k++) sa2v_optpack_text(c, g_pack, x + dx[k], y + dy[k], t, px, acol(0, 8, 40, 204));
    sa2v_optpack_text(c, g_pack, x, y, t, px, col);
}
static int a2_wrap(sa2v_canvas *c, int x, int cy0, int pitch, int w, int lines, const char *h, int px, uint32_t col) {
    int k = 0;
    for (; k < lines && *h; k++) {
        char buf[200]; int n = 0, cut = 0;
        for (; h[n] && n < (int)sizeof buf - 1; n++) {
            if (h[n] == ' ') cut = n;
            char one[200]; memcpy(one, h, (size_t)n + 1); one[n + 1] = 0;
            if (a2_tw(one, px) > w) break;
        }
        if (h[n] && cut) n = cut;
        if (!n) n = 1;
        memcpy(buf, h, (size_t)n); buf[n] = 0;
        a2_text(c, x, cy0 + k * pitch, px, buf, col, 0, 1);
        h += n; while (*h == ' ') h++;
    }
    return k;
}
static void a2_chev(sa2v_canvas *c, int dir, int cx, int cy, int len) {
    sa2v_optimg im;
    if (!sa2v_optpack_image(g_pack, "yaj", &im)) return;
    const int mx = im.w > im.h ? im.w : im.h, side = dir < 2;
    const int aw = ((side ? im.h : im.w) * len + mx / 2) / mx, ah = ((side ? im.w : im.h) * len + mx / 2) / mx;
    static const int rot[4] = { 3, 1, 0, 2 };
    sa2v_optpack_blit_rot(c, g_pack, "yaj", rot[dir & 3], cx - aw / 2, cy - ah / 2, aw > 0 ? aw : 1, ah > 0 ? ah : 1, 0xFFFFFFFFu);
}
static void a2_diamond(sa2v_canvas *c, int cx, int cy, int r, uint32_t col) {
    for (int dy = -r - 1; dy <= r + 1; dy++) for (int dx = -r - 1; dx <= r + 1; dx++)
        plot(c, cx + dx, cy + dy, col, cover((float)(abs(dx) + abs(dy)), (float)r));
}
static void a2_glyph(sa2v_canvas *c, int cx, int cy, int kind) {
    const int size = 28;
    if (kind < 2) {
        const char *nm = kind ? "ps_circle" : "ps_cross";
        int x0, y0, x1, y1;
        if (sa2v_optpack_bounds(g_pack, nm, &x0, &y0, &x1, &y1)) {
            const int dw = ((x1 - x0) * size + 22) / 44, dh = ((y1 - y0) * size + 22) / 44;
            sa2v_optpack_blit_rect(c, g_pack, nm, x0, y0, x1 - x0, y1 - y0, cx - dw / 2, cy - dh / 2, dw > 0 ? dw : 1, dh > 0 ? dh : 1, 0xFFFFFFFFu);
        } else button(c, cx, cy, kind);
        return;
    }
    for (int y = -size / 2 - 1; y <= size / 2 + 1; y++) for (int x = -size / 2 - 1; x <= size / 2 + 1; x++) {
        const float r = sqrtf((float)(x * x + y * y));
        plot(c, cx + x, cy + y, RGB(255, 255, 255), cover(r, size / 2.f));
        plot(c, cx + x, cy + y, RGB(10, 10, 14), cover(r, size / 2.f - 2.f));
    }
    const float tr = size * .29f, ax = 0, ay = -tr, bx = tr * .97f, by = tr * .68f, cx2 = -tr * .97f, cy2 = tr * .68f;
    for (int y = -size / 2; y <= size / 2; y++) for (int x = -size / 2; x <= size / 2; x++) {
        const float px = (float)x, py = (float)y + 1.f;
        const float d = fminf(seg_dist(px, py, ax, ay, bx, by), fminf(seg_dist(px, py, bx, by, cx2, cy2), seg_dist(px, py, cx2, cy2, ax, ay)));
        plot(c, cx + x, cy + y, RGB(0, 0, 0), cover(d, 2.8f));
        plot(c, cx + x, cy + y, RGB(64, 226, 160), cover(d, 1.6f));
    }
}

static int os_geometry(const sa2v_optscreen *s, const sa2v_canvas *c, int *step_o, int *bh_o, int *dy_o) {
    const int strip_y = c->h - 42, y0 = 92, DESC_H = 78;
    int step = 44;
    if (s->nrows && y0 + s->nrows * step + 10 + DESC_H > strip_y - 4) step = (strip_y - 4 - DESC_H - 10 - y0) / s->nrows;
    if (step < 24) step = 24;
    *step_o = step; *bh_o = step - 4; *dy_o = y0 + s->nrows * step + 10;
    return strip_y;
}
static int g_r_on, g_r[4];
static uint32_t *g_descbuf; static int g_desc_x, g_desc_y, g_desc_w, g_desc_h, g_desc_ok;
static void desc_drop(void) { os_free(g_descbuf); g_descbuf = NULL; g_desc_ok = 0; }
static int vr(int x, int y, int w, int h) { return !g_r_on || (x < g_r[2] && x + w > g_r[0] && y < g_r[3] && y + h > g_r[1]); }
static void draw_a2(const sa2v_optscreen *s, sa2v_canvas *c, const int *rect) {
    const uint32_t WHT = RGB(255, 255, 255), YEL = RGB(255, 222, 40), LBL = RGB(205, 225, 255), DESC = RGB(190, 225, 255);
    if (!g_bgc || g_bgc_w != c->w || g_bgc_h != c->h) {
        bg_drop();
        if (c->w > 0 && c->h > 0 && (size_t)c->w * (size_t)c->h <= (size_t)(4096 * 4096)) g_bgc = os_malloc(sizeof(uint32_t) * (size_t)c->w * (size_t)c->h);
        if (g_bgc) {
            sa2v_canvas t = { g_bgc, c->w, c->h, c->w };
            memset(g_bgc, 0, sizeof(uint32_t) * (size_t)c->w * (size_t)c->h);
            sa2v_optpack_blit(&t, g_pack, "bg", 0, 0, c->w, c->h, 0xFFFFFFFFu);
            g_bgc_w = c->w; g_bgc_h = c->h;
        }
    }
    g_r_on = rect != NULL;
    int g_step, g_bh, desc_dy;
    os_geometry(s, c, &g_step, &g_bh, &desc_dy);
    if (rect && g_desc_ok && g_descbuf && s->nrows && rect[0] == g_desc_x && rect[1] == g_desc_y && rect[2] == g_desc_x + g_desc_w && rect[3] == g_desc_y + g_desc_h &&
        g_desc_y == desc_dy && g_desc_x == 50 && g_desc_w == 860 && g_desc_h == 78 && g_desc_x + g_desc_w <= c->w && g_desc_y + g_desc_h <= c->h) {
        for (int y = 0; y < g_desc_h; y++) memcpy(&c->px[(size_t)(g_desc_y + y) * (size_t)c->stride + g_desc_x], &g_descbuf[(size_t)y * g_desc_w], sizeof(uint32_t) * (size_t)g_desc_w);
        memcpy(g_clip_r, rect, sizeof g_clip_r); g_clip_on = 1; g_r_on = 0;
        sa2v_optpack_set_clip(rect[0], rect[1], rect[2], rect[3]);
        char tmp[200];
        a2_wrap(c, 50 + 22, desc_dy + 24, 30, 860 - 44, 2, help_text(s, tmp, sizeof tmp), 22, DESC);
        g_clip_on = 0; sa2v_optpack_clear_clip();
        return;
    }
    if (rect) {
        memcpy(g_r, rect, sizeof g_r);
        if (g_r[0] < 0) g_r[0] = 0;
        if (g_r[1] < 0) g_r[1] = 0;
        if (g_r[2] > c->w) g_r[2] = c->w;
        if (g_r[3] > c->h) g_r[3] = c->h;
        if (g_r[2] <= g_r[0] || g_r[3] <= g_r[1]) { g_r_on = 0; return; }
        if (!g_bgc) { g_r_on = 0; return; }
        for (int y = g_r[1]; y < g_r[3]; y++) memcpy(&c->px[(size_t)y * (size_t)c->stride + g_r[0]], &g_bgc[(size_t)y * (size_t)c->w + g_r[0]], sizeof(uint32_t) * (size_t)(g_r[2] - g_r[0]));
        memcpy(g_clip_r, g_r, sizeof g_clip_r); g_clip_on = 1;
        sa2v_optpack_set_clip(g_r[0], g_r[1], g_r[2], g_r[3]);
    } else if (g_bgc) for (int y = 0; y < c->h; y++) memcpy(&c->px[(size_t)y * (size_t)c->stride], &g_bgc[(size_t)y * (size_t)c->w], sizeof(uint32_t) * (size_t)c->w);
    else sa2v_optpack_blit(c, g_pack, "bg", 0, 0, c->w, c->h, 0xFFFFFFFFu);

    if (vr(-10, 0, 700, 72)) {
        a2_bar(c, 1, -10, 10, 640, 58, 6, 255, 256);
        sa2v_optimg gst;
        if (sa2v_optpack_image(g_pack, "gstitle", &gst))
            sa2v_optpack_blit(c, g_pack, "gstitle", 36, 39 - gst.h / 2, gst.w, gst.h, 0xFFFFFFFFu);
        else a2_text(c, 40, 39, 40, SA2V_TEXT("GAME SETTINGS", "PARAMETRES"), WHT, 0, 1);
    }
    if (s->page != SA2V_OS_PAGE_TOP && vr(640, 0, 320, 72)) {
        const char *tag = sa2v_optscreen_page_name(s->page);
        a2_bar(c, 0, 660, 18, 280, 42, 6, 255, 256);
        a2_text(c, 800, 39, a2_tw(tag, 28) <= 250 ? 28 : 22, tag, YEL, 1, 1);
    }

    const int x0 = 50, rw = 860, y0 = 92, rx = x0 + rw - 22, DESC_H = 78, strip_y = c->h - 42;
    int step = 44;
    if (s->nrows && y0 + s->nrows * step + 10 + DESC_H > strip_y - 4) step = (strip_y - 4 - DESC_H - 10 - y0) / s->nrows;
    if (step < 24) step = 24;
    const int bh = step - 4;
    for (int i = 0; i < s->nrows; i++) {
        if (!vr(x0 - 16, y0 + i * step - 16, rw + 32, bh + 32)) continue;
        const int r = s->row[i], y = y0 + i * step, sel = i == s->sel && !s->confirm, cy = y + bh / 2;
        const char *lab = sa2v_optscreen_row_label(s, i), *val = sa2v_optscreen_row_value(s, i);
        if (sel) { a2_bar(c, 1, x0, y, rw, bh, 6, 255, 307); a2_cursor(c, x0, y, rw, bh, 6); }
        else a2_bar(c, 0, x0, y, rw, bh, 6, 255, 256);
        a2_text(c, x0 + 24, cy, 28, lab, sel ? WHT : LBL, 0, 1);
        if (is_page(r)) { a2_chev(c, 1, rx - 6, cy, 18); continue; }
        if (!val[0]) continue;
        const int vw = a2_tw(val, 28), vr_x = sel ? rx - 30 : rx;
        a2_text(c, vr_x, cy, 28, val, sel ? YEL : LBL, 2, 1);
        if (is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key))
            a2_diamond(c, vr_x - vw - (sel ? 54 : 22), cy, 7, RGB(255, 70, 60));
        if (sel) { a2_chev(c, 0, vr_x - vw - 22, cy, 18); a2_chev(c, 1, rx - 6, cy, 18); }
    }

    if (s->nrows && vr(x0 - 16, y0 + s->nrows * step + 10 - 16, rw + 32, DESC_H + 32)) {
        char tmp[200];
        const char *h = help_text(s, tmp, sizeof tmp);
        const int dy = y0 + s->nrows * step + 10;
        a2_plate(c, "plate_s", 128, x0, dy, rw, DESC_H, 10, 242);
        if (!rect && !s->confirm && dy >= 0 && dy + DESC_H <= c->h && x0 + rw <= c->w) {
            if (!g_descbuf) g_descbuf = os_malloc(sizeof(uint32_t) * (size_t)rw * DESC_H);
            if (g_descbuf) {
                for (int y = 0; y < DESC_H; y++) memcpy(&g_descbuf[(size_t)y * rw], &c->px[(size_t)(dy + y) * (size_t)c->stride + x0], sizeof(uint32_t) * (size_t)rw);
                g_desc_x = x0; g_desc_y = dy; g_desc_w = rw; g_desc_h = DESC_H; g_desc_ok = 1;
            }
        }
        a2_wrap(c, x0 + 22, dy + 24, 30, rw - 44, 2, h, 22, DESC);
    }

    if (s->confirm) {
        dim_all(c, RGB(0, 4, 24), 150);
        const int w = 580, h = 232, x = (c->w - w) / 2, y = 150;
        a2_plate(c, "plate_l", 234, x, y, w, h, 14, 255);
        a2_wrap(c, x + 44, y + 50, 36, w - 88, 3, SA2V_TEXT("Restore every setting to its default?", "Retablir les reglages d'origine ?"), 26, WHT);
        static const char *const yn[2] = { SA2V_TEXT("YES", "OUI"), SA2V_TEXT("NO", "NON") };
        for (int k = 0; k < 2; k++) {
            const int bx = x + 90 + k * 220, by = y + h - 74, on = s->confirm_sel == k;
            if (on) { a2_bar(c, 1, bx, by, 180, 46, 6, 255, 256); a2_cursor(c, bx, by, 180, 46, 10); }
            else a2_bar(c, 0, bx, by, 180, 46, 6, 217, 256);
            a2_text(c, bx + 90, by + 23, 28, yn[k], on ? WHT : RGB(170, 190, 230), 1, 1);
        }
    }

    if (vr(-16, strip_y - 16, c->w + 32, 78)) {
        a2_bar(c, 0, -6, strip_y, c->w + 12, 46, 6, 217, 256);
        const int cy = strip_y + 22, top = s->page == SA2V_OS_PAGE_TOP;
        int x = 24;
        struct { int kind; const char *lab; } it[4];
        int n = 0;
        if (s->confirm) { it[n].kind = 0; it[n++].lab = SA2V_TEXT("Select", "Choix"); it[n].kind = 1; it[n++].lab = SA2V_TEXT("Back", "Retour"); }
        else {
            it[n].kind = 3; it[n++].lab = SA2V_TEXT("Start Game", "Jouer"); it[n].kind = 2; it[n++].lab = SA2V_TEXT("Defaults", "Defaut");
            it[n].kind = 0; it[n++].lab = top ? SA2V_TEXT("Select", "Choix") : SA2V_TEXT("Change", "Modifier"); it[n].kind = 1; it[n++].lab = top ? SA2V_TEXT("Save & Exit", "Sauver et sortir") : SA2V_TEXT("Back", "Retour");
        }
        for (int i = 0; i < n; i++) {
            if (it[i].kind == 3) {
                const int w = a2_tw("START", 15) + 22;
                a2_bar(c, 0, x, cy - 13, w, 26, 5, 255, 256);
                a2_text(c, x + w / 2, cy, 15, "START", WHT, 1, 0);
                x += w + 8;
            } else { a2_glyph(c, x + 14, cy, it[i].kind); x += 36; }
            a2_text(c, x, cy, 20, it[i].lab, WHT, 0, 1);
            x += a2_tw(it[i].lab, 20) + 26;
        }
    }
    if (g_clip_on) { g_clip_on = 0; g_r_on = 0; sa2v_optpack_clear_clip(); }
}

int sa2v_os_incremental_off;
int sa2v_os_last_rects;
typedef struct { int r, sel, custom; char val[24]; } inc_row;
static struct {
    int valid;
    const uint32_t *px; int w, h, stride;
    const sa2v_optpack *pack;
    int page, nrows, confirm, confirm_sel;
    inc_row row[SA2V_OS_MAX_ROWS];
    char help[256];
} g_inc;
static void inc_invalidate(void) { g_inc.valid = 0; }
static void gs_invalidate(void);
void sa2v_optscreen_invalidate(void) { g_inc.valid = 0; gs_invalidate(); }
static void inc_row_of(const sa2v_optscreen *s, int i, inc_row *o) {
    const int r = s->row[i];
    memset(o, 0, sizeof *o);
    o->r = r; o->sel = i == s->sel && !s->confirm;
    o->custom = is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key);
    snprintf(o->val, sizeof o->val, "%s", is_page(r) ? "" : sa2v_optscreen_row_value(s, i));
}
static int inc_help_of(const sa2v_optscreen *s, char *out, size_t n) {
    out[0] = 0;
    if (!s->nrows) return 0;
    char tmp[200];
    const char *h = help_text(s, tmp, sizeof tmp);
    snprintf(out, n, "%s", h);
    return 1;
}
static void rect_add(int (*rs)[4], int *n, int x0, int y0, int x1, int y1) {
    for (;;) {
        int hit = -1;
        for (int i = 0; i < *n; i++) if (x0 <= rs[i][2] && x1 >= rs[i][0] && y0 <= rs[i][3] && y1 >= rs[i][1]) { hit = i; break; }
        if (hit < 0) break;
        if (rs[hit][0] < x0) x0 = rs[hit][0];
        if (rs[hit][1] < y0) y0 = rs[hit][1];
        if (rs[hit][2] > x1) x1 = rs[hit][2];
        if (rs[hit][3] > y1) y1 = rs[hit][3];
        rs[hit][0] = rs[*n - 1][0]; rs[hit][1] = rs[*n - 1][1]; rs[hit][2] = rs[*n - 1][2]; rs[hit][3] = rs[*n - 1][3]; (*n)--;
    }
    rs[*n][0] = x0; rs[*n][1] = y0; rs[*n][2] = x1; rs[*n][3] = y1; (*n)++;
}
static void inc_save(const sa2v_optscreen *s, const sa2v_canvas *c) {
    g_inc.valid = 1; g_inc.px = c->px; g_inc.w = c->w; g_inc.h = c->h; g_inc.stride = c->stride; g_inc.pack = g_pack;
    g_inc.page = s->page; g_inc.nrows = s->nrows; g_inc.confirm = s->confirm; g_inc.confirm_sel = s->confirm_sel;
    for (int i = 0; i < s->nrows; i++) inc_row_of(s, i, &g_inc.row[i]);
    inc_help_of(s, g_inc.help, sizeof g_inc.help);
}
static void draw_a2_inc(const sa2v_optscreen *s, sa2v_canvas *c) {
    if (sa2v_os_incremental_off) { sa2v_os_last_rects = -1; draw_a2(s, c, NULL); return; }
    int rs[SA2V_OS_MAX_ROWS + 4][4], n = 0;
    int ok = g_inc.valid && g_bgc && g_inc.px == c->px && g_inc.w == c->w && g_inc.h == c->h &&
             g_inc.stride == c->stride && g_inc.pack == g_pack && g_bgc_w == c->w && g_bgc_h == c->h &&
             g_inc.page == s->page && g_inc.nrows == s->nrows && g_inc.confirm == s->confirm;
    if (ok) {
        int step, bh, dy;
        os_geometry(s, c, &step, &bh, &dy);
        const int x0 = 50, rw = 860, y0 = 92;
        for (int i = 0; i < s->nrows; i++) {
            inc_row o; inc_row_of(s, i, &o);
            const inc_row *q = &g_inc.row[i];
            if (o.r == q->r && o.sel == q->sel && o.custom == q->custom && !strcmp(o.val, q->val)) continue;
            const int m = o.sel || q->sel ? 8 : 2;
            rect_add(rs, &n, x0 - m, y0 + i * step - m, x0 + rw + m, y0 + i * step + bh + m);
        }
        char h[256];
        if (inc_help_of(s, h, sizeof h) && strcmp(h, g_inc.help)) rect_add(rs, &n, x0, dy, x0 + rw, dy + 78);
        if (s->confirm && (g_inc.confirm_sel != s->confirm_sel || n)) ok = 0;
    }
    if (ok) {
        sa2v_os_last_rects = n;
        for (int k = 0; k < n; k++) draw_a2(s, c, rs[k]);
        inc_save(s, c);
        return;
    }
    sa2v_os_last_rects = -1;
    draw_a2(s, c, NULL);
    inc_save(s, c);
}

#include "sa2v_optscreen_gs.h"

void sa2v_optscreen_draw(const sa2v_optscreen *s, sa2v_canvas *c) {
    if (s->restyle && g_gs_ok && c->w == 960 && c->h == 544) { inc_invalidate(); gs_draw_inc(s, c); return; }
    gs_invalidate();
    if (a2_ok()) { draw_a2_inc(s, c); return; }
    inc_invalidate();
    for (int y = 0; y < c->h; y++) {
        const int t = y * 256 / (c->h ? c->h : 1);
        const unsigned r = (unsigned)(14 - 10 * t / 256), g = (unsigned)(34 - 26 * t / 256), b = (unsigned)(96 - 68 * t / 256);
        uint32_t *row = &c->px[y * c->stride];
        for (int x = 0; x < c->w; x++) {
            const int st = ((x + y * 2) / 18) & 1;
            row[x] = st ? RGB(r + 6, g + 10, b + 18) : RGB(r, g, b);
        }
    }
    const int BAND = 600;
    quad(c, 0, 0, BAND, 74, -0.0f, RGB(196, 16, 40), 255);
    for (int y = 0; y < 74; y++) for (int x = BAND; x < BAND + (74 - y) * 6 / 10; x++) plot(c, x, y, RGB(196, 16, 40), 255);
    for (int y = 0; y < 30; y++) for (int x = 0; x < BAND; x++) plot(c, x, y, RGB(255, 255, 255), (unsigned)(30 - y));
    quad(c, 0, 74, BAND - 34, 81, 0.0f, RGB(248, 184, 0), 255);
    text_shadow(c, &sa2v_font44, 36, 14, SA2V_TEXT("GAME SETTINGS", "PARAMETRES"), RGB(255, 255, 255), 3);
    if (s->page != SA2V_OS_PAGE_TOP) {
        const char *tag = sa2v_optscreen_page_name(s->page);
        const sa2v_font *tf = text_w(&sa2v_font30, tag) <= 240 ? &sa2v_font30 : &sa2v_font22;
        const int tx0 = 648, tx1 = 944, ty0 = 18, ty1 = 62;
        quad(c, tx0 + 16, ty0, tx1 + 16, ty1, 0.35f, RGB(0, 0, 0), 150);
        quad(c, tx0 + 16, ty0, tx0 + 20, ty1, 0.35f, RGB(80, 150, 255), 220);
        quad(c, tx0 + 16, ty1 - 3, tx1 + 16, ty1, 0.35f, RGB(248, 184, 0), 255);
        const int tw = text_w(tf, tag), cx = (tx0 + tx1) / 2 + 8;
        text_shadow(c, tf, cx - tw / 2, ty0 + (ty1 - ty0 - tf->line_h) / 2, tag, RGB(255, 214, 90), 2);
    }

    const int help_top = c->h - 90;
    const int step = ROW_Y0 + s->nrows * ROW_STEP + 4 <= help_top || !s->nrows ? ROW_STEP : (help_top - 4 - ROW_Y0) / s->nrows;
    const int row_h = step - (ROW_STEP - ROW_H);
    for (int i = 0; i < s->nrows; i++) {
        const int r = s->row[i], y = ROW_Y0 + i * step, sel = i == s->sel && !s->confirm;
        const char *lab = sa2v_optscreen_row_label(s, i), *val = sa2v_optscreen_row_value(s, i);
        if (sel) {
            quad(c, 72, y, 902, y + row_h, 0.35f, RGB(255, 196, 0), 255);
            quad(c, 72, y + row_h - 6, 902, y + row_h, 0.35f, RGB(232, 128, 0), 255);
        } else {
            quad(c, 72, y, 902, y + row_h, 0.35f, RGB(0, 0, 0), 120);
            quad(c, 72, y, 76, y + row_h, 0.35f, RGB(80, 150, 255), 200);
        }
        const uint32_t tc = sel ? RGB(16, 24, 64) : RGB(255, 255, 255);
        const int ty = y + (row_h - fh(&sa2v_font30)) / 2 + 1;
        text(c, &sa2v_font30, 96, ty, lab, tc);
        if (is_page(r)) {
            text(c, &sa2v_font30, 860, ty, ">", sel ? tc : RGB(255, 214, 90));
            continue;
        }
        if (!val[0]) continue;
        const int vw = text_w(&sa2v_font30, val), vx = 846 - vw;
        text(c, &sa2v_font30, vx, ty, val, sel ? RGB(150, 0, 20) : RGB(255, 214, 90));
        if (is_option(r) && sa2v_options_is_custom(&s->o, ROWS[r].key))
            for (int dy = -5; dy <= 5; dy++) for (int dx = -5 + abs(dy); dx <= 5 - abs(dy); dx++)
                plot(c, vx - (sel ? 56 : 20) + dx, y + row_h / 2 + dy, sel ? RGB(150, 0, 20) : RGB(120, 200, 255), 255);
        if (sel) {
            text(c, &sa2v_font30, vx - 34, ty, "<", tc);
            text(c, &sa2v_font30, 860, ty, ">", tc);
        }
    }

    if (s->nrows) {
        char tmp[200];
        const char *h = help_text(s, tmp, sizeof tmp);
        const int y = clampi(ROW_Y0 + s->nrows * step + 4, 0, help_top);
        wrap_text(c, &sa2v_font22, 60, y, c->w - 120, 2, h, RGB(160, 206, 255));
    }

    if (s->confirm) {
        dim_all(c, RGB(0, 0, 0), 110);
        const int x0 = 170, y0 = 170, x1 = 790, y1 = 360;
        int bx0, by0, bx1, by1;
        if (pk() && sa2v_optpack_bounds(g_pack, "msgbox", &bx0, &by0, &bx1, &by1)) {
            for (int y = y0 + 3; y < y1 - 3; y++) for (int x = x0 + 3; x < x1 - 3; x++) plot(c, x, y, RGB(6, 18, 58), 215);
            sa2v_optpack_blit_rect(c, g_pack, "msgbox", bx0, by0, bx1 - bx0, by1 - by0, x0, y0, x1 - x0, y1 - y0, 0xF0B06838u);
        } else {
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) plot(c, x, y, RGB(6, 18, 58), 225);
            quad(c, x0, y0, x1, y0 + 4, 0.f, RGB(80, 150, 255), 255); quad(c, x0, y1 - 4, x1, y1, 0.f, RGB(80, 150, 255), 255);
        }
        wrap_text(c, &sa2v_font30, x0 + 30, y0 + 24, x1 - x0 - 60, 2, SA2V_TEXT("Restore every setting to its default?", "Retablir les reglages d'origine ?"), RGB(255, 255, 255));
        static const char *const yn[2] = { SA2V_TEXT("Yes", "Oui"), SA2V_TEXT("No", "Non") };
        for (int k = 0; k < 2; k++) {
            const int bx = k ? 510 : 290, by = 286, on = s->confirm_sel == k;
            if (on) quad(c, bx - 20, by - 4, bx + 140, by + 40, 0.35f, RGB(255, 196, 0), 255);
            text(c, &sa2v_font30, bx + 60 - text_w(&sa2v_font30, yn[k]) / 2, by, yn[k], on ? RGB(16, 24, 64) : RGB(255, 255, 255));
        }
    }

    const int fy = c->h - 38;
    for (int y = fy; y < c->h; y++) for (int x = 0; x < c->w; x++) plot(c, x, y, RGB(0, 0, 0), 170);
    quad(c, 0, fy, c->w, fy + 2, 0.0f, RGB(248, 184, 0), 255);
    const int ty = fy + (38 - fh(&sa2v_font22)) / 2 + 1;
    if (s->confirm) {
        button_any(c, 640, fy + 20, 0); text(c, &sa2v_font22, 660, ty, SA2V_TEXT("Select", "Choix"), RGB(255, 255, 255));
        button_any(c, 780, fy + 20, 1); text(c, &sa2v_font22, 800, ty, SA2V_TEXT("Back", "Retour"), RGB(255, 255, 255));
        return;
    }
    const int top = s->page == SA2V_OS_PAGE_TOP;
    button_any(c, 66, fy + 20, 3);  text(c, &sa2v_font22, 116, ty, SA2V_TEXT("Start Game", "Jouer"), RGB(255, 255, 255));
    button_any(c, 320, fy + 20, 2); text(c, &sa2v_font22, 340, ty, SA2V_TEXT("Defaults", "Defaut"), RGB(255, 255, 255));
    button_any(c, 520, fy + 20, 0); text(c, &sa2v_font22, 540, ty, top ? SA2V_TEXT("Select", "Choix") : SA2V_TEXT("Change", "Modifier"), RGB(255, 255, 255));
    button_any(c, 700, fy + 20, 1); text(c, &sa2v_font22, 720, ty, top ? SA2V_TEXT("Save & Exit", "Sauver et sortir") : SA2V_TEXT("Back", "Retour"), RGB(255, 255, 255));
}

/* ------------------------------------------------------------------------------------------------ Vita driver */
#ifdef __vita__
#include <psp2/display.h>
#include <psp2/ctrl.h>
#include <psp2/apputil.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include "sa2v_optaudio.h"

int sa2v_optscreen_wanted(char *info, unsigned cap) {
    int want = 0;
    char la[2048] = {0}, am[1024] = {0};
    SceAppUtilInitParam ip; SceAppUtilBootParam bp;
    memset(&ip, 0, sizeof ip); memset(&bp, 0, sizeof bp);
    const int ri = sceAppUtilInit(&ip, &bp);
    SceAppUtilAppEventParam ev; memset(&ev, 0, sizeof ev);
    const int re = ri >= 0 ? sceAppUtilReceiveAppEvent(&ev) : -1;
    const int rp = re >= 0 ? sceAppUtilAppEventParseLiveArea(&ev, la) : -1;
    const int rm = sceAppMgrGetAppParam(am);
    if (ri >= 0) sceAppUtilShutdown();
    la[sizeof la - 1] = am[sizeof am - 1] = 0;
    if ((rp >= 0 && strstr(la, "options")) || (rm >= 0 && strstr(am, "options"))) want = 1;
    SceCtrlData pad; memset(&pad, 0, sizeof pad);
    sceCtrlPeekBufferPositive2(0, &pad, 1);
    if (pad.buttons & SCE_CTRL_TRIANGLE) want |= 2;
    if (info) snprintf(info, cap, "apputil init %#x event %#x type %#x livearea %#x '%.200s'; appmgr %#x '%.200s'; buttons %#x -> %d",
                       (unsigned)ri, (unsigned)re, (unsigned)ev.type, (unsigned)rp, la, (unsigned)rm, am, (unsigned)pad.buttons, want);
    return want != 0;
}

const char *sa2v_optscreen_note;

#define FB_W 960
#define FB_H 544
#define FB_BYTES ((FB_W * FB_H * 4 + 0x3FFFF) & ~0x3FFFF)

static void shot_check(const void *canvas, void (*log)(const char *line)) {
    SceIoStat st;
    if (sceIoGetstat("ux0:data/sa2v/optscreen.req", &st) < 0) return;
    sceIoRemove("ux0:data/sa2v/optscreen.req");
    FILE *f = fopen("ux0:data/sa2v/optscreen.bmp", "wb");
    if (!f) return;
    unsigned char h[54] = { 'B', 'M' }; const uint32_t img = FB_W * FB_H * 3, v[] = { 54 + img, 0, 54, 40, FB_W, FB_H };
    for (int i = 0; i < 6; i++) memcpy(h + 2 + 4 * i, &v[i], 4);
    h[26] = 1; h[28] = 24; memcpy(h + 34, &img, 4);
    fwrite(h, 1, 54, f);
    static unsigned char row[FB_W * 3];
    const uint32_t *px = (const uint32_t *)canvas;
    for (int y = FB_H - 1; y >= 0; y--) {
        for (int x = 0; x < FB_W; x++) { const uint32_t p = px[y * FB_W + x]; row[3 * x] = (p >> 16) & 0xFF; row[3 * x + 1] = (p >> 8) & 0xFF; row[3 * x + 2] = p & 0xFF; }
        fwrite(row, 1, sizeof row, f);
    }
    fclose(f);
    if (log) log("OPTSCREEN screenshot written: ux0:data/sa2v/optscreen.bmp");
}

SceClibMspace sa2v_osmem_space;
unsigned char *sa2v_osmem_lo, *sa2v_osmem_hi;
#define OS_ARENA_BYTES (24u << 20)
int sa2v_optscreen_run(const char *path, void (*log)(const char *line)) {
    char msg[300];
    SceUID fbb = sceKernelAllocMemBlock("sa2v_opt_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, FB_BYTES, NULL);
    SceUID cvb = sceKernelAllocMemBlock("sa2v_opt_canvas", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (FB_W * FB_H * 4 + 0xFFFF) & ~0xFFFF, NULL);
    void *fb = NULL, *cv = NULL;
    if (fbb < 0 || cvb < 0 || sceKernelGetMemBlockBase(fbb, &fb) < 0 || sceKernelGetMemBlockBase(cvb, &cv) < 0) {
        if (log) { snprintf(msg, sizeof msg, "OPTSCREEN memory failed (fb %#x canvas %#x): booting with current options", (unsigned)fbb, (unsigned)cvb); log(msg); }
        if (fbb >= 0) sceKernelFreeMemBlock(fbb);
        if (cvb >= 0) sceKernelFreeMemBlock(cvb);
        return SA2V_OS_START;
    }
    SceUID amb = sceKernelAllocMemBlock("sa2v_opt_arena", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, OS_ARENA_BYTES, NULL);
    void *ab = NULL;
    if (amb >= 0 && sceKernelGetMemBlockBase(amb, &ab) >= 0 && (sa2v_osmem_space = sceClibMspaceCreate(ab, OS_ARENA_BYTES)) != NULL) {
        sa2v_osmem_lo = (unsigned char *)ab; sa2v_osmem_hi = sa2v_osmem_lo + OS_ARENA_BYTES;
    }
    if (log) { snprintf(msg, sizeof msg, "OPTSCREEN arena %s (%u MB)", sa2v_osmem_space ? "on" : "FAILED: C heap", OS_ARENA_BYTES >> 20); log(msg); }
    sa2v_options_load(path, log);
    {
        const int up = sa2v_optscreen_use_pack("ux0:data/sa2v/mods/ui/optscreen.pak");
        if (log) { snprintf(msg, sizeof msg, "OPTSCREEN art pack: %s", up ? "loaded" : "fallback font"); log(msg); }
    }
    {
        const SceUInt64 t0 = sceKernelGetProcessTimeWide();
        const int up = sa2v_optscreen_use_gs("ux0:data/sa2v/mods/ui/gsui.pak");
        if (log) { snprintf(msg, sizeof msg, "OPTSCREEN gsui.pak: %s, %u ms", up ? "on" : "off", (unsigned)((sceKernelGetProcessTimeWide() - t0) / 1000)); log(msg); }
    }
    sa2v_optscreen s; sa2v_optscreen_init(&s, &sa2v_opt);
    s.note = sa2v_optscreen_note;
    sa2v_canvas c = { (uint32_t *)cv, FB_W, FB_H, FB_W };
    SceDisplayFrameBuf f; memset(&f, 0, sizeof f);
    f.size = sizeof f; f.base = fb; f.pitch = FB_W; f.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8; f.width = FB_W; f.height = FB_H;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    unsigned prev = 0, held_frames = 0, frame = 0, prev_combo = 0;
    unsigned ndraw = 0, max_draw = 0; unsigned long long sum_draw = 0, sum_copy = 0;
    int dirty = 1, shown = 0;
    SceCtrlData pad, pad2;
    memset(&pad, 0, sizeof pad); memset(&pad2, 0, sizeof pad2);
    sceCtrlPeekBufferPositive(0, &pad, 1);
    sceCtrlPeekBufferPositive2(0, &pad2, 1);
    {
        const unsigned btns0 = pad.buttons | pad2.buttons;
        prev = (btns0 & SCE_CTRL_CROSS ? SA2V_OS_CROSS : 0) | (btns0 & SCE_CTRL_CIRCLE ? SA2V_OS_CIRCLE : 0) |
               (btns0 & SCE_CTRL_START ? SA2V_OS_STARTBTN : 0) | (btns0 & SCE_CTRL_TRIANGLE ? SA2V_OS_TRIANGLE : 0);
        prev_combo = ((btns0 & SCE_CTRL_SELECT) != 0u &&
                      (btns0 & (SCE_CTRL_L1 | SCE_CTRL_LTRIGGER)) != 0u &&
                      (btns0 & (SCE_CTRL_R1 | SCE_CTRL_RTRIGGER)) != 0u) ? 1u : 0u;
    }
    if (log) { snprintf(msg, sizeof msg, "OPTSCREEN shown: %d rows", s.nrows); log(msg); }
    sa2v_optaudio_start("ux0:data/sa2v/mods/ui/optscreen_audio.bin", log);
    while (!s.result) {
        if (dirty) {
            const SceUInt64 t0 = sceKernelGetProcessTimeWide();
            sa2v_optscreen_draw(&s, &c);
            const SceUInt64 t1 = sceKernelGetProcessTimeWide();
            sceDisplayWaitVblankStart();
            const SceUInt64 t2 = sceKernelGetProcessTimeWide();
            memcpy(fb, cv, FB_W * FB_H * 4);
            const unsigned dus = (unsigned)(t1 - t0), cus = (unsigned)(sceKernelGetProcessTimeWide() - t2);
            ndraw++; sum_draw += dus; sum_copy += cus; if (dus > max_draw) max_draw = dus;
            if (!shown) { sceDisplaySetFrameBuf(&f, SCE_DISPLAY_SETBUF_NEXTFRAME); shown = 1; }
            dirty = 0;
        } else sceDisplayWaitVblankStart();
        memset(&pad, 0, sizeof pad); memset(&pad2, 0, sizeof pad2);
        const int r1 = sceCtrlPeekBufferPositive(0, &pad, 1);
        const int r2 = sceCtrlPeekBufferPositive2(0, &pad2, 1);
        const unsigned btns = (r1 > 0 ? pad.buttons : 0u) | (r2 > 0 ? pad2.buttons : 0u);
        const unsigned lx = (r1 > 0 && (pad.lx < 48 || pad.lx > 208)) ? pad.lx : (r2 > 0 ? pad2.lx : 128u);
        const unsigned ly = (r1 > 0 && (pad.ly < 48 || pad.ly > 208)) ? pad.ly : (r2 > 0 ? pad2.ly : 128u);
        unsigned now = 0;
        if (btns & SCE_CTRL_UP    || ly < 48)  now |= SA2V_OS_UP;
        if (btns & SCE_CTRL_DOWN  || ly > 208) now |= SA2V_OS_DOWN;
        if (btns & SCE_CTRL_LEFT  || lx < 48)  now |= SA2V_OS_LEFT;
        if (btns & SCE_CTRL_RIGHT || lx > 208) now |= SA2V_OS_RIGHT;
        if (btns & SCE_CTRL_CROSS)  now |= SA2V_OS_CROSS;
        if (btns & SCE_CTRL_CIRCLE) now |= SA2V_OS_CIRCLE;
        if (btns & SCE_CTRL_START)  now |= SA2V_OS_STARTBTN;
        if (btns & SCE_CTRL_TRIANGLE) now |= SA2V_OS_TRIANGLE;
        unsigned press = now & ~prev;
        const unsigned sel_btn = (btns & SCE_CTRL_SELECT) != 0u;
        const unsigned l_held = (btns & (SCE_CTRL_L1 | SCE_CTRL_LTRIGGER)) != 0u;
        const unsigned r_held = (btns & (SCE_CTRL_R1 | SCE_CTRL_RTRIGGER)) != 0u;
        const unsigned combo = (sel_btn && l_held && r_held) ? 1u : 0u;
        if (combo && !prev_combo) press |= SA2V_OS_CHEAT_COMBO;
        prev_combo = combo;
        const unsigned dirs = now & (SA2V_OS_UP | SA2V_OS_DOWN | SA2V_OS_LEFT | SA2V_OS_RIGHT);
        if (dirs && dirs == (prev & dirs)) { if (++held_frames >= 18 && (held_frames - 18) % 4 == 0) press |= dirs; }
        else held_frames = 0;
        prev = now;
        if (press) { sa2v_optscreen_input(&s, press); sa2v_optaudio_sound(s.sound); dirty = 1; }
        if (++frame % 30 == 0) shot_check(cv, log);
    }
    if (log && ndraw) { snprintf(msg, sizeof msg, "OPTSCREEN timing: %u draws, draw avg %llu max %u us, copy avg %llu us", ndraw, sum_draw / ndraw, max_draw, sum_copy / ndraw); log(msg); }
    sa2v_optaudio_stop(log);
    sa2v_optscreen_free_pack();
    if (sa2v_osmem_space) { sceClibMspaceDestroy(sa2v_osmem_space); sa2v_osmem_space = NULL; sa2v_osmem_lo = sa2v_osmem_hi = NULL; }
    if (amb >= 0) sceKernelFreeMemBlock(amb);
    sa2v_opt = s.o;
    const int sv = sa2v_options_save(&s.o, path);
    if (log) { snprintf(msg, sizeof msg, "OPTSCREEN %s; options.cfg save -> %d", s.result == SA2V_OS_START ? "START: boot" : "Circle: exit", sv); log(msg); }
    memset(fb, 0, FB_W * FB_H * 4);
    sceDisplayWaitVblankStart();
    const int rn = sceDisplaySetFrameBuf(NULL, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart(); sceDisplayWaitVblankStart();
    sceKernelFreeMemBlock(cvb);
    if (rn >= 0) sceKernelFreeMemBlock(fbb);
    return s.result;
}
#endif
