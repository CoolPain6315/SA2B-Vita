/* Where EAX/ESP live in the register-state bytes handed to the dispatcher.
 * The offsets come from the generated headers (build/x87sem/offsets_{host,vita}.h, same values today:
 * EAX 2216, ESP 2312). Build with -I<repo>/build/x87sem, or define SA2V_OFF_EAX / SA2V_OFF_ESP yourself. */
#ifndef SA2V_STATE_H
#define SA2V_STATE_H
#include <stdint.h>
#include <string.h>

#if !defined(SA2V_OFF_ESP)
#  if defined(__arm__)
#    include "offsets_vita.h"
#    define SA2V_OFF_EAX VITA_EAX
#    define SA2V_OFF_ESP VITA_ESP
#    define SA2V_OFF_ECX VITA_ECX
#    define SA2V_OFF_EDX VITA_EDX
#    define SA2V_OFF_FPU_CW VITA_FPU_CW
#  else
#    include "offsets_host.h"
#    define SA2V_OFF_EAX HOST_EAX
#    define SA2V_OFF_ESP HOST_ESP
#    define SA2V_OFF_ECX HOST_ECX
#    define SA2V_OFF_EDX HOST_EDX
#    define SA2V_OFF_FPU_CW HOST_FPU_CW
#  endif
#endif

static inline uint32_t sa2v_state_get(const void *st, unsigned off) {
    uint32_t v; memcpy(&v, (const uint8_t *)st + off, 4); return v;   /* little-endian host and guest */
}
static inline void sa2v_state_set(void *st, unsigned off, uint32_t v) {
    memcpy((uint8_t *)st + off, &v, 4);
}
#endif
