/* Steam stubs, SteamMetricsSDK, constant-answer user32/ole32/advapi32/shell32 stubs, BSTRs (oleaut32).
 * Ported in spirit from OpenSA2 (sa2_iface.c sa2_steam_api / sa2_steam_metrics, the Y-stub rows of sa2_window.c);
 * the answers match. Everything bound here is an answer by design (SA2V_B_STUB) except the BSTR pair. */
#include "sa2v_rt.h"
#include "sa2v_com.h"
#include <string.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)
#define U (void)rt; (void)a
#define METRICS_AGENT_TOKEN 0x7C000000u    /* above the guest window: held, never dereferenced */

H(h_zero) { U; return 0; }
H(h_one) { U; return 1; }
H(h_steam_init) { U; return 1; }                 /* SteamAPI_Init -> true */
H(h_metrics_instance) { U; return METRICS_AGENT_TOKEN; }
H(h_ret_a0) { (void)rt; return a[0]; }
H(h_minus1) { U; return 0xFFFFFFFFu; }
H(h_access_denied) { U; return SA2V_ERR_ACCESS_DENIED; }
H(h_shell_fail) { U; return 2; }                 /* <= 32: error */
H(h_SetRect) {                                   /* SetRect(lprc, l, t, r, b) */
    sa2v_wr32(rt, a[0], a[1]); sa2v_wr32(rt, a[0] + 4, a[2]); sa2v_wr32(rt, a[0] + 8, a[3]); sa2v_wr32(rt, a[0] + 12, a[4]);
    return 1;
}
/* CoCreateInstance(clsid, outer, ctx, iid, ppv): classes registered with sa2v_com_register_class create; any other
 * class answers REGDB_E_CLASSNOTREG with a null *ppv (Windows' answer for a class nobody registered). Every request is recorded. */
H(h_CoCreateInstance) {
    uint8_t clsid[16] = {0}, iid[16] = {0};
    sa2v_com *com = (sa2v_com *)rt->com;
    if (a[0]) { uint8_t *p = sa2v_gp(rt, a[0], 16); if (p) memcpy(clsid, p, 16); }
    if (a[3]) { uint8_t *p = sa2v_gp(rt, a[3], 16); if (p) memcpy(iid, p, 16); }
    if (rt->trapped) return 0;
    uint32_t hr = 0x80040154u;
    if (a[4]) sa2v_wr32(rt, a[4], 0);
    if (com) for (unsigned i = 0; i < com->nclasses; i++) if (!memcmp(com->classes[i].clsid, clsid, 16)) { hr = com->classes[i].create(rt, iid, a[4], com->classes[i].ctx); break; }
    if (com && com->ncocreate < 8) {
        memcpy(com->cocreate[com->ncocreate].clsid, clsid, 16); memcpy(com->cocreate[com->ncocreate].iid, iid, 16);
        com->cocreate[com->ncocreate].caller = rt->cur_caller; com->cocreate[com->ncocreate].hr = hr; com->ncocreate++;
    }
    return hr;
}
H(h_GetProcessWindowStation) { U; return 0x7D000001u; }
H(h_GetUserObjectInformationA) {                 /* (h, index, buf, len, &needed): USEROBJECTFLAGS with WSF_VISIBLE */
    if (a[2] && a[3] >= 12) { sa2v_fill(rt, a[2], 0, 12); sa2v_wr32(rt, a[2] + 8, 1); }
    if (a[4]) sa2v_wr32(rt, a[4], 12);
    return 1;
}

/* BSTR: [u32 byte length][UTF-16 chars][NUL] allocated from the process heap */
static uint32_t pheap(sa2v_rt *rt) {
    if (!rt->process_heap) rt->process_heap = sa2v_handle_new(rt, SA2V_H_HEAP, "process-heap");
    return rt->process_heap;
}
H(h_SysAllocString) {
    if (!a[0]) return 0;
    uint32_t n = 0;
    while (sa2v_rd16(rt, a[0] + 2u * n) && !rt->trapped) n++;
    uint32_t p = sa2v_heap_alloc(rt, pheap(rt), 4u + 2u * (n + 1u), 0);
    if (!p) return 0;
    sa2v_wr32(rt, p, 2u * n);
    for (uint32_t i = 0; i <= n; i++) sa2v_wr16(rt, p + 4u + 2u * i, sa2v_rd16(rt, a[0] + 2u * i));
    return p + 4u;
}
H(h_SysFreeString) { if (a[0]) sa2v_heap_free(rt, pheap(rt), a[0] - 4u); return 0; }

#define S "steam_api.dll"
#define M "SteamMetricsSDK.dll"
const sa2v_binding sa2v_bind_misc[] = {
    {S, "SteamAPI_Init", h_steam_init, SA2V_B_STUB}, {S, "SteamAPI_Shutdown", h_zero, SA2V_B_STUB},
    {S, "SteamAPI_RunCallbacks", h_zero, SA2V_B_STUB},
    {S, "SteamAPI_RegisterCallback", h_zero, SA2V_B_STUB}, {S, "SteamAPI_UnregisterCallback", h_zero, SA2V_B_STUB},
    {S, "SteamAPI_RegisterCallResult", h_zero, SA2V_B_STUB}, {S, "SteamAPI_UnregisterCallResult", h_zero, SA2V_B_STUB},
    /* SteamApps/SteamUser/SteamUtils/SteamFriends/SteamUserStats: com/sa2v_steam.c (COM method thunks) */
    {M, "?GetInstance@MetricsAgent@SteamMetricsSDK@@SAPAV12@XZ", h_metrics_instance, SA2V_B_STUB},
    {M, "?Initialize@MetricsAgent@SteamMetricsSDK@@QAEXPBDH0@Z", h_zero, SA2V_B_STUB},
    {M, "?LogEvent@MetricsAgent@SteamMetricsSDK@@QAEXPBD00@Z", h_zero, SA2V_B_STUB},
    {M, "?CleanInstance@MetricsAgent@SteamMetricsSDK@@SAXXZ", h_zero, SA2V_B_STUB},
    /* user32 */
    {"user32.dll", "GetSystemMenu", h_zero, SA2V_B_STUB},
    {"user32.dll", "GetLastActivePopup", h_ret_a0, SA2V_B_STUB}, {"user32.dll", "MessageBeep", h_one, SA2V_B_STUB}, {"user32.dll", "SetRect", h_SetRect, SA2V_B_REAL}, {"user32.dll", "GetClassNameW", h_zero, SA2V_B_STUB}, {"user32.dll", "EnableMenuItem", h_minus1, SA2V_B_STUB},
    {"user32.dll", "RedrawWindow", h_one, SA2V_B_STUB}, {"user32.dll", "GetProcessWindowStation", h_GetProcessWindowStation, SA2V_B_STUB},
    {"user32.dll", "GetUserObjectInformationA", h_GetUserObjectInformationA, SA2V_B_STUB},
    /* ole32, advapi32, shell32, oleaut32 */
    {"ole32.dll", "CoCreateInstance", h_CoCreateInstance, SA2V_B_STUB},
    {"ole32.dll", "CoInitialize", h_zero, SA2V_B_STUB}, {"ole32.dll", "CoInitializeEx", h_zero, SA2V_B_STUB},
    {"ole32.dll", "CoUninitialize", h_zero, SA2V_B_STUB}, {"ole32.dll", "CoSetProxyBlanket", h_zero, SA2V_B_STUB},
    {"advapi32.dll", "RegCloseKey", h_zero, SA2V_B_STUB}, {"advapi32.dll", "RegCreateKeyExW", h_access_denied, SA2V_B_STUB},
    {"advapi32.dll", "RegSetValueExW", h_access_denied, SA2V_B_STUB}, {"shell32.dll", "ShellExecuteW", h_shell_fail, SA2V_B_STUB},
    {"oleaut32.dll", "SysAllocString", h_SysAllocString, SA2V_B_REAL}, {"oleaut32.dll", "SysFreeString", h_SysFreeString, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};
