/* coll_ax parity (2026-12-12, branch coll; sa2v_landskip.h lq_axis): run.cfg coll_ax=2 / host SA2V_COLL_AX=2. Each call of skip_48ce40
 * (land_skip bit 1) runs the land query twice on the same input: first with the axis rule (coll_ax=1 path), its results saved, then the
 * guest state put back and the query run again with the rule off (the land_skip=3 reference, whose results stay). Compared, bit by bit
 * (epsilon 0): the registers / CW / SW / the 32 x87 flag bytes (state minus the dead x87 register slots), the hit count 0x19471B0 (the
 * returned EAX = hits), the hit records 0x194A274 (9Ch each: contact point, normal, distance / height), 0x1DDB660, 0x1DDA46C, the probe's
 * results +28h..+88h (nearest hit point / normal / angles), the counters 0x1DD9470..0x1DD9494, the globals 0x194A1D8..0x194A2D0 and the
 * Ninja matrix stack (top - 30h .. top + 60h). The guest stack below the caller's ESP is dead after the call (counted apart, not a
 * mismatch). COLLAX line: calls, axis-rule skips, mismatches by class (mask bits: 1 regs, 2 hits, 4 records, 8 probe, 16 counters,
 * 32 globals, 64 matrix), first mismatch (call no., class, first differing byte), dead-stack differences. */
#ifndef SA2V_COLLAX_H
#define SA2V_COLLAX_H
#define CA_SB 4096u   /* the guest register state (SA2V_GLUE_STATE_BYTES) */
typedef struct { uint32_t a, n; } ca_rg;
static uint32_t ca_calls, ca_cmp, ca_bad, ca_badm, ca_cls[8], ca_first_n, ca_first_m, ca_first_off, ca_dead, ca_axk;
static u8 ca_s0[CA_SB], ca_s1[CA_SB];
#define CA_NR 9
static u8 ca_g0[CA_NR][0x5000], ca_g1[CA_NR][0x5000];
static int ca_regions(const u8 *s, const u8 *g, ca_rg *r) {
    const uint32_t esp = rd32(s + N_ESP), probe = rd32(g + esp + 4), top = rd32(g + 0x1a557fcu);
    r[0] = (ca_rg){0x19471b0u, 4}; r[1] = (ca_rg){0x194a274u, 0x80u * 0x9cu}; r[2] = (ca_rg){0x1ddb660u, 0x80u * 0x9cu};
    r[3] = (ca_rg){0x1dda46cu, 0x80u * 0x40u}; r[4] = (ca_rg){probe + 0x28u, 0x60u}; r[5] = (ca_rg){0x1dd9470u, 0x28u};
    r[6] = (ca_rg){0x194a1d8u, 0xf8u}; r[7] = (ca_rg){top - 0x30u, 0xc0u}; r[8] = (ca_rg){esp - 0x1000u, 0x1000u};
    return CA_NR;
}
static inline void ca_save(const u8 *g, const ca_rg *r, u8 (*d)[0x5000]) { for (int i = 0; i < CA_NR; i++) memcpy(d[i], g + r[i].a, r[i].n); }
static inline void ca_load(u8 *g, const ca_rg *r, u8 (*d)[0x5000]) { for (int i = 0; i < CA_NR; i++) memcpy(g + r[i].a, d[i], r[i].n); }
/* state bytes compared: all but the x87 register slots (dead: the x87 stack is empty at both ends) */
static inline int ca_state_skip(uint32_t o) { return o >= (uint32_t)N_ST0 && o < (uint32_t)N_ST0 + 8u * (uint32_t)N_STS; }
void sa2v_collax_line(char *b, int n) {
    snprintf(b, n, "COLLAX mode %d calls %u compared %u axis_skips %u | parity bad %u (regs %u hits %u records %u probe %u ctr %u glob %u mtx %u)"
             " first call %u mask %x off %x | dead-stack diffs %u", sa2v_coll_ax, ca_calls, ca_cmp, ca_calls ? ca_axk : lq_ax_n, ca_bad, ca_cls[0], ca_cls[1], ca_cls[2],
             ca_cls[3], ca_cls[4], ca_cls[5], ca_cls[6], ca_first_n, ca_first_m, ca_first_off, ca_dead);
}
#if !defined(__arm__)
static void ca_host_exit(void) { if (sa2v_coll_ax || ca_calls) { char b[400]; sa2v_collax_line(b, sizeof b); printf("%s\n", b); fflush(stdout); } }
__attribute__((constructor)) static void ca_env(void) { const char *e = getenv("SA2V_COLL_AX"); if (e) sa2v_coll_ax = atoi(e); atexit(ca_host_exit); }
#endif
#endif
