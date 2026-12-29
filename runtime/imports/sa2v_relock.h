/* sa2v_relock.h (2026-11-27, docs/DIPS.md): run.cfg lock_release=MASK. Heavy runtime calls drop the RUNTIME LOCK (baton kept: no other baton thread runs,
 * own threads can use the runtime) while they work on memory / files nothing else touches. Why: RLHOLD of elf-dips1 showed CreateFileA (up to 618 ms,
 * 2.6 s per run), D3DXCreateTextureFromFileInMemoryEx (72 holds, 2.1 s) and LoadLibraryA (2.1 s, Data_DLL.dll) holding the lock the audio stream thread and
 * the CRI servers need = audio underruns and the load freezes. Bits: 1 file opens / attribute probes (VFS), 2 LoadLibrary (the DLL map), 4 D3DX decode / mips, 8 D3DXLoadSurfaceFromSurface.
 * The mechanism is the rl_wait_release one (main.c gfx_wait_begin: own threads are refused d3d9/d3dx9 calls meanwhile); it needs rl_wait_release=1.
 * Weak: absent in host tests = no release. */
#pragma once
#define SA2V_REL_VFS  1
#define SA2V_REL_DLL  2
#define SA2V_REL_D3DX 4
#define SA2V_REL_SURF 8   /* D3DXLoadSurfaceFromSurface: the pm flush + the backend copy (dips3) */
extern void *sa2v_rel_enter(int bit) __attribute__((weak));
extern void sa2v_rel_leave(int bit, void *tok) __attribute__((weak));
#define REL_BEGIN(bit) (sa2v_rel_enter ? sa2v_rel_enter(bit) : (void *)0)
#define REL_END(bit, tok) do { if ((tok) && sa2v_rel_leave) sa2v_rel_leave((bit), (tok)); } while (0)
