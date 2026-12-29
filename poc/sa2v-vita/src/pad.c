/* Text-segment padding: vita-elf-create needs ~2.5 KB of room after .text for its SCE data and fails ("segment 1
 * overlaps") when the text happens to end just below a page boundary. deploy.sh raises SA2V_PAD until it links. */
#ifdef SA2V_HAVE_BUILD_CFG_H
#include "sa2v_build_cfg.h"   /* generated in the build dir: SA2V_PAD_EXTRA (own header so a change recompiles only this file) */
#endif
#ifndef SA2V_PAD
#define SA2V_PAD 1
#endif
#ifndef SA2V_PAD_EXTRA
#define SA2V_PAD_EXTRA 0
#endif
__attribute__((used, section(".text.sa2v_pad"))) const unsigned char sa2v_pad[SA2V_PAD + SA2V_PAD_EXTRA] = { 1 };
