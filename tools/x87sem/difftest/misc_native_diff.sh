#!/bin/bash
# Native library routines vs the translated guest code on the host (see misc_native_diff.c). Usage: misc_native_diff.sh [CASES]
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/misc_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
MEMCPY="7ab860 7ab8f8 7ab924 7ab948 7ab9cb 7ab9b8 7ab9b0 7ab9a8 7ab9a0 7ab998 7ab990 7ab988 7ab9e4 7ab9ec 7ab9f8 7aba0c
  7aba84 7abaa8 7abad0 7abb24 7abb2c 7abb34 7abb3c 7abb44 7abb4c 7abb54 7abb67 7abb80 7abb88 7abb98 7abbac 7ae5ec 7ae565"
MORPH="783990 783a30 783b65 783b72 783b87 783c07 783ba1 783bc3 783be5 42c2c0"
CAM="5f8fd0 5f8f10 5f8f70 5f8fa0 8290a0 8290bd 82c288 82c1b7 82c215 82c22c 8287c0"
DRAW="42d650 42e660"
MOVIE="809420 80a170 80d160 7a597f 44a220 42aab0 42ac30"
SOUND="8418b0 832da0 833e00 843460 843400 842500 832970 853a30 8494d0 831aa0 7acde0 832d40 7bdee0 7ba902 7ba8ab 831de0 831c20 7c75d0"
EV="602200 6023ce 6023dc 6023ee 602432 602476 602485 602854 6028e4 6028f7 60290c 602b80"
OBJS=""; for v in $MEMCPY $MORPH $CAM $EV $DRAW $MOVIE $SOUND; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
clang -O2 -w -Ibuild/x87sem -Dsub_7ab860=native_7ab860 -Dsub_783a30=native_783a30 -Dsub_5f8fd0=native_5f8fd0 -Dsub_602200=native_602200 -Dsub_7816b0=native_7816b0 -Dsub_7827f0=native_7827f0 -Dsub_782840=native_782840 -Dsub_8287c0=native_8287c0 -Dsub_783990=native_783990 -Dsub_42d650=native_42d650 -Dsub_42e660=native_42e660 -Dsub_809420=native_809420 -Dsub_80d160=native_80d160 -Dsub_44a220=native_44a220 -DSA2V_MISC_COVERAGE -DSA2V_MISC_CAM_MOTION=cam_motion_fake \
  -Dsub_8418b0=native_8418b0 -Dsub_832da0=native_832da0 -Dsub_833e00=native_833e00 -Dsub_832970=native_832970 -Dsub_853a30=native_853a30 -Dsub_8494d0=native_8494d0 -Dsub_831de0=native_831de0 -Dsub_7c75d0=native_7c75d0 -DSA2V_CRI_EXACT \
  -c runtime/native/sa2v_native_misc.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/misc_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-3000}
# second binary: the motion sampler family (its translated objects define sub_7816b0, which the first binary fakes)
clang -O2 -w -Ibuild/x87sem -Dsub_7ab860=native_7ab860 -Dsub_783a30=native_783a30 -Dsub_5f8fd0=native_5f8fd0 \
  -Dsub_602200=native_602200 -Dsub_7816b0=native_7816b0 -Dsub_7827f0=native_7827f0 -Dsub_782840=native_782840 \
  -Dsub_8287c0=native_8287c0 -Dsub_783990=native_783990 -Dsub_42d650=native_42d650 -Dsub_42e660=native_42e660 \
  -Dsub_809420=native_809420 -Dsub_80d160=native_80d160 -Dsub_44a220=native_44a220 \
  -DSA2V_CRI_EXACT -c runtime/native/sa2v_native_misc.c -o $O/native_m.o
clang -O1 -w -Ibuild/x87sem -DMISC_MOTION tools/x87sem/difftest/misc_native_diff.c $O/native_m.o \
  $L/boot_7816b0.sa2v.host.o $L/boot_7827f0.sa2v.host.o $L/boot_782840.sa2v.host.o $L/boot_42c240.sa2v.host.o -o $O/diff_m
$O/diff_m ${1:-3000}
# third: the colour conversion's NEON path, compiled on the host against a plain-C model of the intrinsics it uses
cat > $O/neon_emu.h <<'NEON'
/* Host model of the ARM NEON intrinsics used by runtime/native/sa2v_native_misc.c (ARM ARM definitions). */
typedef struct { int16_t v[4]; } int16x4_t;
typedef struct { int16_t v[8]; } int16x8_t;
typedef struct { uint8_t v[8]; } uint8x8_t;
typedef struct { uint32_t v[2]; } uint32x2_t;
static inline int16x4_t vld1_s16(const int16_t *p) { int16x4_t r; memcpy(r.v, p, 8); return r; }
static inline int16x4_t vadd_s16(int16x4_t a, int16x4_t b) { int16x4_t r; for (int i = 0; i < 4; i++) r.v[i] = (int16_t)(uint16_t)((uint16_t)a.v[i] + (uint16_t)b.v[i]); return r; }
#define vshr_n_s16(a, n) vshr_n_s16_((a), (n))
static inline int16x4_t vshr_n_s16_(int16x4_t a, int n) { int16x4_t r; for (int i = 0; i < 4; i++) r.v[i] = (int16_t)(a.v[i] >> n); return r; }
static inline int16x8_t vcombine_s16(int16x4_t a, int16x4_t b) { int16x8_t r; memcpy(r.v, a.v, 8); memcpy(r.v + 4, b.v, 8); return r; }
static inline uint8x8_t vqmovun_s16(int16x8_t a) { uint8x8_t r; for (int i = 0; i < 8; i++) r.v[i] = (uint8_t)(a.v[i] < 0 ? 0 : a.v[i] > 255 ? 255 : a.v[i]); return r; }
static inline uint32x2_t vreinterpret_u32_u8(uint8x8_t a) { uint32x2_t r; memcpy(r.v, a.v, 8); return r; }
#define vget_lane_u32(a, n) ((a).v[(n)])
typedef struct { float v[4]; } float32x4_t;
static inline float32x4_t vld1q_f32(const float *p) { float32x4_t r; memcpy(r.v, p, 16); return r; }
static inline void vst1q_f32(float *p, float32x4_t a) { memcpy(p, a.v, 16); }
static inline float32x4_t vdupq_n_f32(float x) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = x; return r; }
static inline float32x4_t vmulq_f32(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] * b.v[i]; return r; }
static inline float32x4_t vaddq_f32(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] + b.v[i]; return r; }
static inline float32x4_t vsubq_f32(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] - b.v[i]; return r; }
NEON
clang -O2 -w -Ibuild/x87sem -I$O -DSA2V_NEON_EMU -Dsub_7ab860=native_7ab860 -Dsub_783a30=native_783a30 -Dsub_5f8fd0=native_5f8fd0 \
  -Dsub_602200=native_602200 -Dsub_7816b0=native_7816b0 -Dsub_7827f0=native_7827f0 -Dsub_782840=native_782840 \
  -Dsub_8287c0=native_8287c0 -Dsub_783990=native_783990 -Dsub_42d650=native_42d650 -Dsub_42e660=native_42e660 \
  -Dsub_809420=native_809420 -Dsub_80d160=native_80d160 -Dsub_44a220=native_44a220 -DSA2V_MISC_COVERAGE -DSA2V_MISC_CAM_MOTION=cam_motion_fake \
  -Dsub_8418b0=native_8418b0 -Dsub_832da0=native_832da0 -Dsub_833e00=native_833e00 -Dsub_832970=native_832970 -Dsub_853a30=native_853a30 -Dsub_8494d0=native_8494d0 -Dsub_831de0=native_831de0 -Dsub_7c75d0=native_7c75d0 \
  -c runtime/native/sa2v_native_misc.c -o $O/native_neon.o
# the CRI float build: the reverb network of runtime/native/sa2v_native_cri.c (float default) replaces the
# translated one, so the translated send loop 0x833E00 calling it per sample is the reference for the native
# loop's block version (sa2v_cri_reverb_block, NEON model) - they must match bit for bit
clang -O2 -w -Ibuild/x87sem -I$O -DSA2V_NEON_EMU -Dsub_832d40=cri_832d40 -c runtime/native/sa2v_native_cri.c -o $O/cri_float.o
OBJS_F=""; for o in $OBJS; do case $o in *boot_843460*|*boot_843400*|*boot_842500*) ;; *) OBJS_F="$OBJS_F $o";; esac; done
clang -O1 -w -Ibuild/x87sem -DMISC_CRI_FLOAT tools/x87sem/difftest/misc_native_diff.c $O/native_neon.o $O/cri_float.o $OBJS_F -o $O/diff_neon
echo "== NEON path (host model of the intrinsics) and the CRI float build:"
$O/diff_neon ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe neon
