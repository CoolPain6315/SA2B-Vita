/* sa2v_gxm_standin.h: what the GXM backend does with a sampler whose texture cannot be used (White Jungle / Chao World ground,
 * 2026-11-15/16). Pure, so tests/test_gxm_standin.c checks every case on the host. Before 2026-11-15 every such draw was refused
 * (nothing drawn: the ground vanished); TEXFALLBACK (grey) covered a texture whose memory failed; tex_standin=1 (default) also
 * covers a render target that could not be made (shadow masks: D3D's unbound sampler (0,0,0,1) reads as "no shadow") and a
 * texture id the backend never received. A usable texture is always used as it is: the image only changes for draws that were
 * dropped before. */
#ifndef SA2V_GXM_STANDIN_H
#define SA2V_GXM_STANDIN_H
enum { SB_USE = 0, SB_GREY = 1, SB_UNBOUND = 2, SB_REFUSE = 3 };
/* exists: the backend has a resource for the id; is_tex: it is a texture; usable: its memory / GXM objects exist; is_rt: render
 * target (D3DUSAGE_RENDERTARGET); grey_ready: the grey stand-in was made at device setup; standin: run.cfg tex_standin */
static inline int sa2v_gxm_standin(int exists, int is_tex, int usable, int is_rt, int grey_ready, int standin) {
    if (exists && is_tex && usable) return SB_USE;
    if (exists && is_tex && !is_rt && grey_ready) return SB_GREY;            /* TEXFALLBACK (kept regardless of tex_standin, as shipped) */
    if (standin && (!exists || (is_tex && is_rt))) return SB_UNBOUND;
    return SB_REFUSE;
}
#endif
