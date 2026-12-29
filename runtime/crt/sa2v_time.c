/* Time: GetTickCount, QueryPerformanceCounter/Frequency, GetSystemTimeAsFileTime, timeGetTime, timeSetEvent,
 * file-time conversions, on a pluggable clock (rt->clock). Default = a virtual clock that only moves when the
 * runtime advances it (Sleep, waits, sa2v_clock_advance_us, or rt->clock_tick_us per query) so tests and replays
 * are deterministic; the platform layer installs sa2v_clock_posix / sa2v_clock_vita for real time. */
#include "sa2v_rt.h"
#include <string.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)

uint64_t sa2v_now_us(sa2v_rt *rt) {
    if (rt->clock.now_us) return rt->clock.now_us(rt->clock.ctx);
    return rt->clock_us_virtual;
}
void sa2v_clock_advance_us(sa2v_rt *rt, uint64_t us) { if (!rt->clock.now_us) rt->clock_us_virtual += us; }
static uint64_t tick(sa2v_rt *rt) {
    if (!rt->clock.now_us && rt->clock_tick_us) rt->clock_us_virtual += rt->clock_tick_us;
    return sa2v_now_us(rt);
}
/* The game would otherwise see time 0 at start; start the tick counters at a plausible uptime. */
#define UPTIME_BASE_MS 600000u

H(h_GetTickCount) { (void)a; return (uint32_t)(tick(rt) / 1000u) + UPTIME_BASE_MS; }
H(h_QueryPerformanceFrequency) { sa2v_wr32(rt, a[0], rt->qpc_hz); sa2v_wr32(rt, a[0] + 4, 0); return 1; }
H(h_QueryPerformanceCounter) {
    /* counter = us * hz / 1e6, in 64 bits (hz*us fits: 1e7 * 2^44 us < 2^64 for ~200 days) */
    uint64_t us = tick(rt) + (uint64_t)UPTIME_BASE_MS * 1000u;
    uint64_t c = us * rt->qpc_hz / 1000000u;
    sa2v_wr32(rt, a[0], (uint32_t)c); sa2v_wr32(rt, a[0] + 4, (uint32_t)(c >> 32));
    return 1;
}
/* FILETIME of 2026-01-01T00:00:00Z plus the clock */
#define FT_EPOCH_2026 134116992000000000ull
H(h_GetSystemTimeAsFileTime) {
    uint64_t ft = FT_EPOCH_2026 + tick(rt) * 10u;
    sa2v_wr32(rt, a[0], (uint32_t)ft); sa2v_wr32(rt, a[0] + 4, (uint32_t)(ft >> 32));
    return 0;
}

H(h_FileTimeToLocalFileTime) {      /* time zone: UTC */
    sa2v_wr32(rt, a[1], sa2v_rd32(rt, a[0])); sa2v_wr32(rt, a[1] + 4, sa2v_rd32(rt, a[0] + 4));
    return 1;
}
H(h_FileTimeToSystemTime) {
    uint64_t ft = ((uint64_t)sa2v_rd32(rt, a[0] + 4) << 32) | sa2v_rd32(rt, a[0]);
    uint64_t ms_total = ft / 10000u;
    uint32_t ms = (uint32_t)(ms_total % 1000u);
    uint64_t secs = ms_total / 1000u;
    uint32_t sod = (uint32_t)(secs % 86400u);
    int64_t days = (int64_t)(secs / 86400u);       /* days since 1601-01-01 */
    /* civil_from_days (Howard Hinnant), counted from 0000-03-01 */
    int64_t z = days + 584694;                     /* days from 0000-03-01 to 1601-01-01 = 584694 */
    int64_t era = z / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t d = doy - (153 * mp + 2) / 5 + 1;
    int64_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    sa2v_wr16(rt, a[1] + 0, (uint16_t)y);  sa2v_wr16(rt, a[1] + 2, (uint16_t)m);
    sa2v_wr16(rt, a[1] + 4, (uint16_t)((days + 1) % 7));      /* 1601-01-01 was a Monday: DayOfWeek 1 */
    sa2v_wr16(rt, a[1] + 6, (uint16_t)d);
    sa2v_wr16(rt, a[1] + 8, (uint16_t)(sod / 3600u)); sa2v_wr16(rt, a[1] + 10, (uint16_t)(sod / 60u % 60u));
    sa2v_wr16(rt, a[1] + 12, (uint16_t)(sod % 60u)); sa2v_wr16(rt, a[1] + 14, (uint16_t)ms);
    return 1;
}
H(h_GetTimeZoneInformation) { sa2v_fill(rt, a[0], 0, 172); return 0; /* TIME_ZONE_ID_UNKNOWN, UTC */ }

/* ---- timeSetEvent / timeKillEvent: the entries are kept here; the scheduler's timer thread fires them */
H(h_timeSetEvent) {   /* (delay, resolution, callback, user, flags) */
    for (unsigned i = 0; i < SA2V_MAX_TIMERS; i++) if (!rt->timers[i].live) {
        sa2v_timer *t = &rt->timers[i];
        t->live = 1; t->id = rt->next_timer_id++; t->delay = a[0] ? a[0] : 1; t->cb = a[2]; t->user = a[3]; t->flags = a[4];
        t->due_ms = (uint32_t)(sa2v_now_us(rt) / 1000u) + t->delay;
        if (rt->hooks.timer_arm) rt->hooks.timer_arm(rt);
        return t->id;
    }
    return 0;      /* NULL: could not create */
}
H(h_timeKillEvent) {
    for (unsigned i = 0; i < SA2V_MAX_TIMERS; i++) if (rt->timers[i].live && rt->timers[i].id == a[0]) { rt->timers[i].live = 0; return 0; }
    return 97;     /* MMSYSERR_INVALPARAM */
}
/* Next due timer (callback, user, id, flags), re-armed when periodic (flags & 1 = TIME_PERIODIC; ticks missed
 * while nobody looked are dropped, as Windows does), else retired. Returns 0 when nothing is due at now_ms. */
int sa2v_timer_poll2(sa2v_rt *rt, uint32_t now_ms, uint32_t *cb, uint32_t *user, uint32_t *id, uint32_t *flags) {
    for (unsigned i = 0; i < SA2V_MAX_TIMERS; i++) {
        sa2v_timer *t = &rt->timers[i];
        if (t->live && (int32_t)(now_ms - t->due_ms) >= 0) {
            *cb = t->cb; *user = t->user; *id = t->id; *flags = t->flags;
            if (t->flags & 1u) {
                t->due_ms += t->delay;
                if ((int32_t)(now_ms - t->due_ms) >= 0) t->due_ms = now_ms + t->delay;
            } else t->live = 0;
            return 1;
        }
    }
    return 0;
}
int sa2v_timer_poll(sa2v_rt *rt, uint32_t now_ms, uint32_t *cb, uint32_t *user, uint32_t *id);
int sa2v_timer_poll(sa2v_rt *rt, uint32_t now_ms, uint32_t *cb, uint32_t *user, uint32_t *id) {
    uint32_t f; return sa2v_timer_poll2(rt, now_ms, cb, user, id, &f);
}
/* Earliest due_ms among live timers (wrap-safe against the first found); 0 when there is none. */
int sa2v_timer_next_due(sa2v_rt *rt, uint32_t *due_ms) {
    int found = 0; uint32_t best = 0;
    for (unsigned i = 0; i < SA2V_MAX_TIMERS; i++) {
        const sa2v_timer *t = &rt->timers[i];
        if (!t->live) continue;
        if (!found || (int32_t)(t->due_ms - best) < 0) { best = t->due_ms; found = 1; }
    }
    if (found) *due_ms = best;
    return found;
}

const sa2v_binding sa2v_bind_time[] = {
    {"kernel32.dll", "GetTickCount", h_GetTickCount, SA2V_B_REAL},
    {"kernel32.dll", "QueryPerformanceCounter", h_QueryPerformanceCounter, SA2V_B_REAL},
    {"kernel32.dll", "QueryPerformanceFrequency", h_QueryPerformanceFrequency, SA2V_B_REAL},
    {"kernel32.dll", "GetSystemTimeAsFileTime", h_GetSystemTimeAsFileTime, SA2V_B_REAL},
    {"kernel32.dll", "FileTimeToLocalFileTime", h_FileTimeToLocalFileTime, SA2V_B_REAL},
    {"kernel32.dll", "FileTimeToSystemTime", h_FileTimeToSystemTime, SA2V_B_REAL},
    {"kernel32.dll", "GetTimeZoneInformation", h_GetTimeZoneInformation, SA2V_B_STUB},
    {"winmm.dll", "timeGetTime", h_GetTickCount, SA2V_B_REAL},
    {"winmm.dll", "timeSetEvent", h_timeSetEvent, SA2V_B_REAL},
    {"winmm.dll", "timeKillEvent", h_timeKillEvent, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};
