/* Semantics Remill 5.0.7 lacks for instructions the game uses (found by lifting one example of every instruction
 * form in sonic2app.exe, 2026-10-23: they lifted as kX86EmulateInstruction hyper calls). Appended to the end of
 * lib/Arch/X86/Semantics/MMX.cpp in the scratch copy by tools/x87sem/build_semantics.sh, so Remill's templates and
 * helpers from MMX.cpp and CONVERT.cpp (same translation unit, earlier) are in scope.
 *   - PADDUSB/PADDUSW, MMX forms: Remill has the templates but binds only the XMM forms (172 + 32 sites)
 *   - PSUBSB/PSUBSW (signed saturating subtract), MMX and XMM forms: absent (39 sites)
 *   - CVTPS2PI/CVTTPS2PI: two floats to two int32 in an MMX register, MXCSR rounding / truncation (16 sites) */

DEF_ISEL(PADDUSB_MMXq_MMXq) = PADDUSB<V64W, V64, V64>;
DEF_ISEL(PADDUSB_MMXq_MEMq) = PADDUSB<V64W, V64, MV64>;
DEF_ISEL(PADDUSW_MMXq_MMXq) = PADDUSW<V64W, V64, V64>;
DEF_ISEL(PADDUSW_MMXq_MEMq) = PADDUSW<V64W, V64, MV64>;

namespace {

template <typename D, typename S1, typename S2>
DEF_SEM(PSUBSB, D dst, S1 src1, S2 src2) {
  auto src1_vec = SReadV8(src1);
  auto src2_vec = SReadV8(src2);
  auto dst_vec = SClearV8(SReadV8(dst));
  _Pragma("unroll") for (size_t index = 0; index < NumVectorElems(src1_vec); index++) {
    int32_t d = static_cast<int32_t>(SExtractV8(src1_vec, index)) - static_cast<int32_t>(SExtractV8(src2_vec, index));
    d = Select(d > 127, 127, d);
    d = Select(d < -128, -128, d);
    dst_vec = SInsertV8(dst_vec, index, static_cast<int8_t>(d));
  }
  SWriteV8(dst, dst_vec);
  return memory;
}

template <typename D, typename S1, typename S2>
DEF_SEM(PSUBSW, D dst, S1 src1, S2 src2) {
  auto src1_vec = SReadV16(src1);
  auto src2_vec = SReadV16(src2);
  auto dst_vec = SClearV16(SReadV16(dst));
  _Pragma("unroll") for (size_t index = 0; index < NumVectorElems(src1_vec); index++) {
    int32_t d = static_cast<int32_t>(SExtractV16(src1_vec, index)) - static_cast<int32_t>(SExtractV16(src2_vec, index));
    d = Select(d > 32767, 32767, d);
    d = Select(d < -32768, -32768, d);
    dst_vec = SInsertV16(dst_vec, index, static_cast<int16_t>(d));
  }
  SWriteV16(dst, dst_vec);
  return memory;
}

}  // namespace

DEF_ISEL(PSUBSB_MMXq_MMXq) = PSUBSB<V64W, V64, V64>;
DEF_ISEL(PSUBSB_MMXq_MEMq) = PSUBSB<V64W, V64, MV64>;
DEF_ISEL(PSUBSB_XMMdq_XMMdq) = PSUBSB<V128W, V128, V128>;
DEF_ISEL(PSUBSB_XMMdq_MEMdq) = PSUBSB<V128W, V128, MV128>;
DEF_ISEL(PSUBSW_MMXq_MMXq) = PSUBSW<V64W, V64, V64>;
DEF_ISEL(PSUBSW_MMXq_MEMq) = PSUBSW<V64W, V64, MV64>;
DEF_ISEL(PSUBSW_XMMdq_XMMdq) = PSUBSW<V128W, V128, V128>;
DEF_ISEL(PSUBSW_XMMdq_MEMdq) = PSUBSW<V128W, V128, MV128>;

/* CVTPS2DQ (CONVERT.cpp) converts element-wise with Float32ToInt32 (out of range -> 0x80000000, as the CPU's
 * "integer indefinite"); with two elements into a 64-bit MMX destination it is exactly CVT(T)PS2PI. */
DEF_ISEL(CVTPS2PI_MMXq_XMMq) = CVTPS2DQ<V64W, V128, 2>;
DEF_ISEL(CVTPS2PI_MMXq_MEMq) = CVTPS2DQ<V64W, MV64, 2>;
DEF_ISEL(CVTTPS2PI_MMXq_XMMq) = CVTPS2DQ<V64W, V128, 2, FTruncTowardZero32>;
DEF_ISEL(CVTTPS2PI_MMXq_MEMq) = CVTPS2DQ<V64W, MV64, 2, FTruncTowardZero32>;
