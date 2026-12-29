/* x87 slot layout "fx" (tools/x87sem/x87_layout.py, SA2V_X87_LAYOUT=fx / CMake -DSA2V_X87_FX=ON): build/x87sem/offsets_host.h
 * with the x87 registers' doubles at HOST_ST0 = 2480 + 16 k (8-byte aligned) instead of Remill's 2486 + 16 k. Only for
 * translated objects built with that layout; never mix with remill-layout objects. */
#define SA2V_X87_FX 1
#define HOST_EAX 2216
#define HOST_ECX 2248
#define HOST_EDX 2264
#define HOST_EBX 2232
#define HOST_EBP 2328
#define HOST_ESI 2280
#define HOST_EDI 2296
#define HOST_ST0 2480
#define HOST_DSBASE 2184
#define HOST_ESP 2312
#define HOST_FPU_CW 2768
#define HOST_FPU_SW 2770
#define HOST_ST_STRIDE 16
