/* sa2v_volume.h: Audio page volumes (options music_vol, sfx_vol, voice_vol, sfx_vol_cut; percent, 100 = the game's own level).
 * Independent music, SFX, and voice volume scaling for sonic2app.exe.
 *
 * What the mod does, and what this module does the same way (VERIFIED by disassembling SA2VolumeControl.dll and the Steam
 * sonic2app.exe with xcrun llvm-objdump, 2026-11-04; tools/binan/dis.py could not be used here: pefile / iced_x86 are not installed):
 *   MUSIC  game method 0x860460 (thiscall, ECX = player, float volume at [esp+4], ret 4; only reachable through the vtable at
 *          0x9002b8): stores the float at [this+0x40], its centibel value at [this+0x44] and calls ADXT_SetOutVol 0x7C2F70(player
 *          [this+0xC], cB). The mod replaces it with the same body after volume = volume * pMUSIC * 0.01f. Here: sub_860460 scales
 *          the float argument on the guest stack and runs the translated body (renamed tsx_860460).
 *   SFX    game method 0x82F8E0 (thiscall, float volume [esp+4], out pointer [esp+8], ret 8): [out] = 0, [this+0x38] = 0,
 *          [this+0x3C] = volume. The mod stores pSFX * 0.01f * volume instead. Here: sub_82f8e0 scales the argument.
 *   VOICE  the game reads one int, the voice level in centibels (ADXT units, 0 = full, -960 = silent), from the global
 *          0x1A55990 (bss: zero at start; only read, at 0x4427CC when the three voice channels start and at 0x442C13 every
 *          update, then passed to 0x7C2F70). The mod writes cB(pVOICE) = (int)(log10(pct * 0.01f) * 200.0f), -960 for 0 %, into
 *          it every frame, only when pct < 100 (its .data pointer 0x100080B0 is 0x1A55990; its OnFrame stores [0x100084B0]).
 *          Here: sa2v_volume_frame() does the same store from the frame hook (sa2v_mods_frame).
 *   CUTSCENES  the mod picks gameplay or cutscene values by the byte at 0x1934B60 (music and voice have the same default in
 *          both, only SFX differs: 42 vs 75). HYPOTHESIS: that byte is the game's sound "event mode" flag; the game stores it at
 *          0x436390 (1) and 0x4354D8 / 0x43556E / 0x4369A7 / 0x437F3C (0). The cutscene SFX value is therefore applied only
 *          through sfx_vol_cut and logged on every change of the byte (first 12) so a Vita run can confirm it.
 * At 100 % nothing runs: the wrappers pass straight to the translated body, the voice store is skipped.
 * Guest wrappers exist only when the Vita build defines SA2V_VOLUME_HOOKS (poc/sa2v-vita/CMakeLists.txt, needs the renamed
 * translated bodies tsx_860460 / tsx_82f8e0); the maths and the voice store are plain C and host-tested (tests/test_volume.c). */
#ifndef SA2V_VOLUME_H
#define SA2V_VOLUME_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_VOL_VOICE_ADDR  0x01A55990u   /* int, centibels: the game's voice level */
#define SA2V_VOL_EVENT_ADDR  0x01934B60u   /* byte: the mod's gameplay / cutscene selector */
#define SA2V_VOL_MIN_CB      (-960)        /* ADXT silence */

extern int sa2v_vol_music, sa2v_vol_sfx, sa2v_vol_voice, sa2v_vol_sfx_cut;   /* percent, default 100 */
extern void (*sa2v_vol_log)(const char *line);

void  sa2v_volume_set(int music, int sfx, int voice, int sfx_cut);   /* clamps to 0..100 */
float sa2v_vol_gain(int pct);                                        /* (float)pct * 0.01f, the mod's arithmetic */
int   sa2v_vol_cb(int pct);                                          /* centibels for the voice global: 0 at >= 100, -960 at <= 0 */
/* multiply the guest float at address va by the gain of pct (no-op at >= 100); returns the new value */
float sa2v_vol_scale_guest(void *memory, uint32_t va, int pct);
/* once per frame: voice store (state may be NULL on the host) */
void  sa2v_volume_frame(void *state, void *memory);

#ifdef __cplusplus
}
#endif
#endif
