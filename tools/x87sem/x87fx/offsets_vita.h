/* x87 slot layout "fx" (tools/x87sem/x87_layout.py, SA2V_X87_LAYOUT=fx / CMake -DSA2V_X87_FX=ON): build/x87sem/offsets_vita.h
 * with the x87 registers' doubles at VITA_ST0 = 2480 + 16 k (8-byte aligned) instead of Remill's 2486 + 16 k. Only for
 * translated objects built with that layout; never mix with remill-layout objects. */
#define SA2V_X87_FX 1
#define VITA_EAX 2216
#define VITA_ECX 2248
#define VITA_EDX 2264
#define VITA_EBX 2232
#define VITA_EBP 2328
#define VITA_ESI 2280
#define VITA_EDI 2296
#define VITA_ST0 2480
#define VITA_DSBASE 2184
#define VITA_ESP 2312
#define VITA_FPU_CW 2768
#define VITA_FPU_SW 2770
#define VITA_ST_STRIDE 16
