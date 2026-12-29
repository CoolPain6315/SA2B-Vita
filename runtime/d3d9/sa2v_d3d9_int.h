/* Internal interface between sa2v_d3d9.c (front end), sa2v_d3dx.c (d3dx9_42 imports, image decoders, CTAB) and the recorder. */
#ifndef SA2V_D3D9_INT_H
#define SA2V_D3D9_INT_H
#include "sa2v_d3d9.h"

sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);
sa2v_d3d_res *sa2v_d3d9_resof(sa2v_d3d9 *d, sa2v_com_obj *o);
sa2v_com_obj *sa2v_d3d9_obj(sa2v_d3d9 *d, uint32_t addr);
/* a texture of any kind (SA2V_T_TEXTURE / CUBETEX / VOLTEX): levels 0 = complete chain; announces it to the backend */
sa2v_com_obj *sa2v_d3d9_make_tex(sa2v_d3d9 *d, unsigned kind, uint32_t w, uint32_t h, uint32_t depth, uint32_t levels,
                                 uint32_t usage, uint32_t fmt, uint32_t pool);
/* host pointer to one level (face for cubes) of a texture, allocating its store; pitch/rows/bytes/guest address optional */
uint8_t *sa2v_d3d9_level_ptr(sa2v_d3d9 *d, sa2v_com_obj *o, uint32_t face, uint32_t level, uint32_t *pitch, uint32_t *rows,
                             uint32_t *bytes, uint32_t *gaddr);
void sa2v_d3d9_level_uploaded(sa2v_d3d9 *d, sa2v_com_obj *o, uint32_t face, uint32_t level, int from_d3dx);
/* the backend's bytes of this texture/surface (its owning texture) changed outside UnlockRect: drop its upload fingerprint */
void sa2v_d3d9_upload_forget(sa2v_d3d9 *d, uint32_t addr);
uint32_t sa2v_d3d9_store(sa2v_d3d9 *d, sa2v_d3d_res *r, uint32_t bytes);
/* transient texture stores (cfg.keep_stores = 0): free once the backend has the bytes; count a refill after that */
void sa2v_d3d9_store_done(sa2v_d3d9 *d, sa2v_com_obj *o, int now);
void sa2v_d3d9_flush_stores(sa2v_d3d9 *d);
void sa2v_d3d9_store_refill(sa2v_d3d9 *d, sa2v_com_obj *o, const char *how, uint32_t level, uint32_t flags);
uint32_t sa2v_shader_tokens(sa2v_rt *rt, uint32_t p);
const sa2v_com_method *sa2v_d3d9_rows(unsigned kind);
const char *sa2v_d3d9_kind_name(unsigned kind);
sa2v_com_obj *sa2v_d3d9_new_object(sa2v_d3d9 *d, unsigned kind);
void sa2v_d3d9_release_obj(sa2v_d3d9 *d, sa2v_com_obj *o);
void sa2v_d3d9_set_const_f(sa2v_d3d9 *d, int ps, uint32_t start, const float *v, uint32_t count);
/* d3dx notification to the backend observer */
void sa2v_d3dx_notify(sa2v_d3d9 *d, uint32_t entry, uint32_t argc, const uint32_t *args, uint32_t eax,
                      const uint8_t *file, uint32_t file_bytes, const uint32_t *desc, uint32_t tex_obj);
#endif
