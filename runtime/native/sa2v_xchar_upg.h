/* sa2v_xchar_upg.h: "upgrades follow the stage's hero" for Character Select (option xchar_upgrades; Jast approved A+D,
 * 2026-10-30; research docs/features/UPGRADES_EXTRA_CHARS.md). Every pair that Character Select can swap: speed (CharID 0
 * Sonic/Amy, 1 Shadow/Metal Sonic), treasure hunters (4 Knuckles/Tikal, 5 Rouge/Chaos), mechs (6 MechTails/Chao Walker,
 * 7 MechEggman/Dark Chao Walker). */
#ifndef SA2V_XCHAR_UPG_H
#define SA2V_XCHAR_UPG_H
#include <stdint.h>

extern int sa2v_xchar_upgrades;   /* 0 Off = vanilla, 1 Story (A+D). Default 0 here; the options code sets it */

/* CharObj2Base +0x24 upgrade bits (VERIFIED 0x459B4A-0x459BEB) */
#define XU_S_LIGHT   0x00000001u   /* save 0x1DEB300 */
#define XU_S_ANCIENT 0x00000002u   /* 0x1DEB301 */
#define XU_S_GLOVES  0x00000004u   /* 0x1DEB302 */
#define XU_S_FLAME   0x00000008u   /* 0x1DEB303 */
#define XU_S_BOUNCE  0x00000010u   /* 0x1DEB304 */
#define XU_S_MELODY  0x00000020u   /* 0x1DEB305 */
#define XU_SH_AIR    0x00010000u   /* 0x1DEB310 */
#define XU_SH_ANCIENT 0x00020000u  /* 0x1DEB311 */
#define XU_SH_FLAME  0x00040000u   /* 0x1DEB312 */
#define XU_SH_MELODY 0x00080000u   /* 0x1DEB313 */
#define XU_SPEED_MASK (0x3Fu | 0xF0000u)
/* hunters and mechs (VERIFIED 0x459BF7-0x459D21 + upgrade object table 0xB35390 names) */
#define XU_T_BOOSTER  0x00000040u  /* 0x1DEB306 [TWALKER]BOOSTER */
#define XU_T_BAZOOKA  0x00000080u  /* 0x1DEB307 [TWALKER]HYPERCANNON */
#define XU_T_LASER    0x00000100u  /* 0x1DEB308 [TWALKER]LAZERBALSTER */
#define XU_T_MELODY   0x00000200u  /* 0x1DEB309 */
#define XU_K_SHOVEL   0x00000400u  /* 0x1DEB30A [KNUCKLES]CLAWS */
#define XU_K_SUNGLASS 0x00000800u  /* 0x1DEB30B [KNUCKLES]SUNGLASS */
#define XU_K_HAMMER   0x00001000u  /* 0x1DEB30C [KNUCKLES]GROVES */
#define XU_K_AIR      0x00002000u  /* 0x1DEB30D [KNUCKLES]AIR */
#define XU_K_MELODY   0x00004000u  /* 0x1DEB30E */
#define XU_E_JET      0x00100000u  /* 0x1DEB314 [EWALKER]JETENGINE */
#define XU_E_CANNON   0x00200000u  /* 0x1DEB315 [EWALKER]BAZOOKA (Large Cannon) */
#define XU_E_LASER    0x00400000u  /* 0x1DEB316 [EWALKER]POWERGUN */
#define XU_E_ARMOR    0x00800000u  /* 0x1DEB317 [EWALKER]EXTRASHIELD */
#define XU_E_MELODY   0x01000000u  /* 0x1DEB318 */
#define XU_R_NAILS    0x02000000u  /* 0x1DEB319 [ROUGE]NAILS */
#define XU_R_SCOPE    0x04000000u  /* 0x1DEB31A [ROUGE]SCOPE */
#define XU_R_BOOTS    0x08000000u  /* 0x1DEB31B [ROUGE]BOOTS */
#define XU_R_MELODY   0x10000000u  /* 0x1DEB31C */
#define XU_HUNTER_MASK (0x7C00u | 0x1E000000u)
#define XU_MECH_MASK   (0x3C0u | 0x1F00000u)

/* Pure decision. opt: sa2v_xchar_upgrades. player_char: the player's CharObj2 CharID (0,1,4,5,6,7 handled; others are
 * returned unchanged). owner_char: the stage's own character as a CharID (0..7; -1 or a character of another play style
 * = the player's own, i.e. no Character Select swap). save: the 0x20 save bytes at 0x1DEB300. cheat:
 * Cheats_GiveAllUpgrades [0x1A55778] == 1. bits: co2 +0x24 as the game set it. Returns the new co2 +0x24; only the
 * player's own play-style mask (XU_SPEED_MASK / XU_HUNTER_MASK / XU_MECH_MASK) ever changes. */
uint32_t sa2v_xchar_upg_bits(int opt, int player_char, int owner_char, const uint8_t save[0x20], int cheat, uint32_t bits);

/* The same on guest memory after 0x4599C0 ran for player pnum. owner_char: the stage's own character (0..7) or -1.
 * Reads MainCharObj2[pnum], TwoPlayerMode, the save bytes and the cheat flag; writes co2 +0x24 only. 1 = changed. */
int sa2v_xchar_upg_apply(uint8_t *g, uint32_t pnum, int owner_char, int opt);

/* SA2B-Vita physics tweaks applied right after 0x4599C0 copies PhysicsArray into CharObj2 +0xC0:
 *  - mech_walker: Mech Tails (6), Mech Eggman (7), Dark Chao Walker (14) copy Chao Walker's (13) 4 movement floats
 *    (MaxAccel +0x10 = 1.4, GroundAccel +0x3C = 0.20, AirAccel +0x40 = 0.046, MinSpeed +0x60 = -0.40).
 *  - metal_less_slide: Metal Sonic (12) reduces coast/brake slipping by >50% (GroundDecel -0.01 -> -0.035,
 *    Brake -0.02 -> -0.10, AirBrake -0.03 -> -0.10, halfway toward Sonic while keeping Metal's hover feel).
 * Works for players 0..1 in both stages and Chao World. Returns 1 if changed. */
int sa2v_xchar_phys_apply(uint8_t *g, uint32_t pnum, int mech_walker, int metal_less_slide);

extern char sa2v_xchar_upg_msg[128];   /* last applied change (for the app log); empty = none */
#endif
