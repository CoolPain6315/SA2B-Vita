/* Steam interfaces as COM-thunk objects. Method tables and answers ported from OpenSA2's runtime/sa2_iface.c
 * (GPL-3.0, (C) 2026 kittycache): thiscall, argument counts checked there against the image's call sites; vtable order of
 * ISteamUserStats is THIS BUILD's (OpenSA2 found slots >= 14 two lower than the modern header).
 * Answers: ownership questions say yes (the user owns the base game and the Battle DLC), stats/achievements are declined
 * (false, out-parameters untouched: Steam's contract for an unknown name) or recorded, async calls return k_uAPICallInvalid (0),
 * ISteamFriends: only ActivateGameOverlay (a no-op). */
#include "sa2v_com.h"
#include <string.h>

static sa2v_steam *S(sa2v_rt *rt) { return (sa2v_steam *)((sa2v_com *)rt->com)->steam; }

/* ISteamApps */
static uint32_t m_true(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return 1; }
static uint32_t m_void(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return 0; }
static uint32_t m_BIsSubscribed(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; S(rt)->subscribed_asks++; return 1; }
static uint32_t m_BIsSubscribedApp(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* the image names its own app id here */
    (void)o; sa2v_steam *s = S(rt); s->subscribed_asks++; s->last_asked_app = a[0]; if (a[0]) s->app_id = a[0]; return 1;
}
static uint32_t m_BIsDlcInstalled(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {    /* HYPOTHESIS: slot 7 in this build's ISteamApps */
    (void)o; sa2v_steam *s = S(rt); s->dlc_asks++; s->last_asked_dlc = a[0]; return 1;
}
static const sa2v_com_method SLOTS_APPS[] = {
    {0, 0, 0, "BIsSubscribed", m_BIsSubscribed},
    {6, 1, 0, "BIsSubscribedApp", m_BIsSubscribedApp},
    {7, 1, 0, "BIsDlcInstalled", m_BIsDlcInstalled},
    {0, 0, 0, NULL, NULL}
};

/* ISteamUser: GetSteamID returns a CSteamID by value = hidden first stack argument (buffer), buffer pointer back in EAX */
static uint32_t m_GetSteamID(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)o; sa2v_steam *s = S(rt);
    if (!a[0]) { sa2v_trap(rt, "ISteamUser::GetSteamID called with a null return buffer"); return 0; }
    sa2v_wr32(rt, a[0], (uint32_t)(s->steam_id & 0xffffffffu));
    sa2v_wr32(rt, a[0] + 4u, (uint32_t)(s->steam_id >> 32));
    return a[0];
}
static const sa2v_com_method SLOTS_USER[] = {
    {1, 0, 0, "BLoggedOn", m_void},   /* offline Steam: the game then marks leaderboards/achievements unavailable (flags at obj+0x64/+0x70, see 0x40A6CD) instead of waiting for call results that never come */
    {2, 1, 0, "GetSteamID", m_GetSteamID},
    {0, 0, 0, NULL, NULL}
};

/* ISteamUtils */
static uint32_t m_GetAppID(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; return S(rt)->app_id; }
static const sa2v_com_method SLOTS_UTILS[] = {
    {9, 0, 0, "GetAppID", m_GetAppID},
    {10, 1, 0, "SetOverlayNotificationPosition", m_void},
    {0, 0, 0, NULL, NULL}
};

static const sa2v_com_method SLOTS_NONE[] = { {0, 0, 0, NULL, NULL} };
/* ISteamFriends: only ActivateGameOverlay(const char *dialog) is used (the pause menu, called from 0x40D312 with one
 * pushed string): there is no Steam overlay on the Vita, so it does nothing */
static const sa2v_com_method SLOTS_FRIENDS[] = {
    {21, 1, 0, "ActivateGameOverlay", m_void},
    {0, 0, 0, NULL, NULL}
};

/* ISteamUserStats */
static uint32_t m_stats_request(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; S(rt)->callbacks_never_delivered++; return 1; }
static uint32_t m_stats_decline(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; S(rt)->stat_declined++; return 0; }
static uint32_t m_stats_set(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; S(rt)->stat_recorded++; return 1; }
static uint32_t m_stats_no_call(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* SteamAPICall_t in EDX:EAX = k_uAPICallInvalid */
    (void)o; (void)a; ((sa2v_com *)rt->com)->ret_hi = 0; return 0;
}
#define R64 SA2V_COMF_RET64
static const sa2v_com_method SLOTS_STATS[] = {
    { 0, 0, 0, "RequestCurrentStats", m_stats_request},
    { 1, 2, 0, "GetStat(int32)", m_stats_decline}, { 2, 2, 0, "GetStat(float)", m_stats_decline},
    { 3, 2, 0, "SetStat(int32)", m_stats_set}, { 4, 2, 0, "SetStat(float)", m_stats_set},
    { 5, 4, 0, "UpdateAvgRateStat", m_stats_set},
    { 6, 2, 0, "GetAchievement", m_stats_decline}, { 7, 1, 0, "SetAchievement", m_stats_set},
    { 8, 1, 0, "ClearAchievement", m_stats_set}, { 9, 3, 0, "GetAchievementAndUnlockTime", m_stats_decline},
    {10, 0, 0, "StoreStats", m_true},
    {11, 1, 0, "GetAchievementIcon", NULL}, {12, 2, 0, "GetAchievementDisplayAttribute", NULL},
    {13, 3, 0, "IndicateAchievementProgress", m_stats_set},
    {14, 2, R64, "RequestUserStats", m_stats_no_call},
    {15, 4, 0, "GetUserStat(int32)", m_stats_decline}, {16, 4, 0, "GetUserStat(float)", m_stats_decline},
    {17, 4, 0, "GetUserAchievement", m_stats_decline}, {18, 5, 0, "GetUserAchievementAndUnlockTime", m_stats_decline},
    {19, 1, 0, "ResetAllStats", m_stats_set},
    {20, 3, R64, "FindOrCreateLeaderboard", m_stats_no_call}, {21, 1, R64, "FindLeaderboard", m_stats_no_call},
    {22, 2, 0, "GetLeaderboardName", NULL}, {23, 2, 0, "GetLeaderboardEntryCount", NULL},
    {24, 2, 0, "GetLeaderboardSortMethod", NULL}, {25, 2, 0, "GetLeaderboardDisplayType", NULL},
    {26, 5, R64, "DownloadLeaderboardEntries", m_stats_no_call}, {27, 4, R64, "DownloadLeaderboardEntriesForUsers", m_stats_no_call},
    {28, 6, 0, "GetDownloadedLeaderboardEntry", NULL},
    {29, 6, R64, "UploadLeaderboardScore", m_stats_no_call}, {30, 4, R64, "AttachLeaderboardUGC", m_stats_no_call},
    {31, 0, R64, "GetNumberOfCurrentPlayers", m_stats_no_call},
    {0, 0, 0, NULL, NULL}
};

/* the five getters (cdecl, no arguments): a guest address of the interface object, or a trap when not attached */
#define GET(fn, nm, field) static uint32_t fn(sa2v_rt *rt, const uint32_t *a) { (void)a; \
    sa2v_com *c = (sa2v_com *)rt->com; \
    if (!c || !c->steam) { sa2v_trap(rt, nm ": no Steam interfaces attached (sa2v_steam_attach)"); return 0; } \
    S(rt)->getters++; return S(rt)->field->addr; }
GET(h_SteamApps, "SteamApps", o_apps)
GET(h_SteamUser, "SteamUser", o_user)
GET(h_SteamUtils, "SteamUtils", o_utils)
GET(h_SteamFriends, "SteamFriends", o_friends)
GET(h_SteamUserStats, "SteamUserStats", o_stats)

const sa2v_binding sa2v_bind_steam[] = {
    {"steam_api.dll", "SteamApps", h_SteamApps, SA2V_B_HOOK}, {"steam_api.dll", "SteamUser", h_SteamUser, SA2V_B_HOOK},
    {"steam_api.dll", "SteamUtils", h_SteamUtils, SA2V_B_HOOK}, {"steam_api.dll", "SteamFriends", h_SteamFriends, SA2V_B_HOOK},
    {"steam_api.dll", "SteamUserStats", h_SteamUserStats, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};

int sa2v_steam_attach(sa2v_steam *st, sa2v_com *com) {
    memset(st, 0, sizeof *st);
    st->com = com; st->steam_id = SA2V_STEAM_ID_DEFAULT; st->app_id = SA2V_STEAM_APPID;
    const sa2v_com_type ty[5] = {
        {"ISteamApps", SLOTS_APPS, SA2V_COM_THISCALL, 0, NULL, NULL}, {"ISteamUser", SLOTS_USER, SA2V_COM_THISCALL, 0, NULL, NULL},
        {"ISteamUtils", SLOTS_UTILS, SA2V_COM_THISCALL, 0, NULL, NULL}, {"ISteamFriends", SLOTS_FRIENDS, SA2V_COM_THISCALL, 0, NULL, NULL},
        {"ISteamUserStats", SLOTS_STATS, SA2V_COM_THISCALL, 0, NULL, NULL}};
    int *ids[5] = {&st->t_apps, &st->t_user, &st->t_utils, &st->t_friends, &st->t_stats};
    sa2v_com_obj **objs[5] = {&st->o_apps, &st->o_user, &st->o_utils, &st->o_friends, &st->o_stats};
    com->steam = st;
    for (int i = 0; i < 5; i++) {
        *ids[i] = sa2v_com_register(com, &ty[i]);
        if (*ids[i] < 0) { com->steam = NULL; return -1; }
        *objs[i] = sa2v_com_new(com, *ids[i], st);
        if (!*objs[i]) { com->steam = NULL; return -1; }
    }
    return 0;
}
