#include "sa2v_padscript.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void (*sa2v_padscript_log)(const char *line);
volatile int sa2v_padscript_gate;

enum { C_WAIT, C_WAIT_LOG, C_PRESS, C_PRESS_UNTIL, C_MARK, C_STICK };
#define MAXCMD 256
typedef struct { uint8_t op; uint32_t btn; uint32_t a, b; char text[96]; } cmd_t;
static cmd_t cmds[MAXCMD];
static int ncmd, idx;
static uint64_t t0, t_ready, hold_end, next_press, deadline;
static uint32_t held;
static uint64_t stick_end; static uint8_t stick_lx = 128, stick_ly = 128;   /* left stick override (stick command) */
static int started, entered;                 /* entered: the current command has begun (its gate / timers armed) */
static volatile int matched;
static char gate_text[96];

static const struct { const char *n; uint32_t bit; } B[] = {
    {"SELECT", 0x1}, {"START", 0x8}, {"UP", 0x10}, {"RIGHT", 0x20}, {"DOWN", 0x40}, {"LEFT", 0x80}, {"L", 0x100}, {"R", 0x200},
    {"TRIANGLE", 0x1000}, {"CIRCLE", 0x2000}, {"CROSS", 0x4000}, {"SQUARE", 0x8000}, {"A", 0x4000}, {"B", 0x2000}, {"X", 0x8000}, {"Y", 0x1000},
};
static uint32_t btn_of(const char *s) { for (unsigned i = 0; i < sizeof B / sizeof B[0]; i++) if (!strcasecmp(s, B[i].n)) return B[i].bit; return 0; }
static void say(const char *fmt, uint64_t t, const char *what) {
    char l[160]; snprintf(l, sizeof l, fmt, (unsigned long long)t, what);
    if (sa2v_padscript_log) sa2v_padscript_log(l);
}

int sa2v_padscript_load(const char *text) {
    stick_end = 0; stick_lx = stick_ly = 128;
    ncmd = idx = 0; started = entered = 0; held = 0; matched = 0; sa2v_padscript_gate = 0;
    const char *p = text;
    while (p && *p && ncmd < MAXCMD) {
        const char *e = strchr(p, '\n'); char line[160];
        size_t n = e ? (size_t)(e - p) : strlen(p); if (n >= sizeof line) n = sizeof line - 1;
        memcpy(line, p, n); line[n] = 0; p = e ? e + 1 : NULL;
        char *h = strchr(line, '#'); if (h) *h = 0;
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t')) line[--n] = 0;
        char *q = line; while (*q == ' ' || *q == '\t') q++;
        if (!*q) continue;
        cmd_t c; memset(&c, 0, sizeof c);
        char w[16], b[16]; unsigned a1 = 0, a2 = 0; char rest[96];
        if (sscanf(q, "wait_log %95[^\n]", rest) == 1 && !strncmp(q, "wait_log", 8)) { c.op = C_WAIT_LOG; snprintf(c.text, sizeof c.text, "%s", rest); }
        else if (sscanf(q, "press_until %15s %u %u %95[^\n]", b, &a1, &a2, rest) == 4 && btn_of(b)) { c.op = C_PRESS_UNTIL; c.btn = btn_of(b); c.a = a1; c.b = a2; snprintf(c.text, sizeof c.text, "%s", rest); }
        else if (sscanf(q, "press %15s %u", b, &a1) >= 1 && !strncmp(q, "press ", 6) && btn_of(b)) { c.op = C_PRESS; c.btn = btn_of(b); c.a = sscanf(q, "press %15s %u", b, &a1) == 2 ? a1 : 150; }
        else if (sscanf(q, "wait %u", &a1) == 1 && !strncmp(q, "wait ", 5)) { c.op = C_WAIT; c.a = a1; }
        else if (!strncmp(q, "stick ", 6)) { unsigned x, y, ms; if (sscanf(q, "stick %u %u %u", &x, &y, &ms) != 3 || x > 255 || y > 255) continue; c.op = C_STICK; c.btn = x; c.b = y; c.a = ms; }
        else if (!strncmp(q, "mark ", 5)) { c.op = C_MARK; snprintf(c.text, sizeof c.text, "%s", q + 5); }
        else { (void)w; continue; }
        cmds[ncmd++] = c;
    }
    return ncmd ? ncmd : -1;
}

void sa2v_padscript_note_log(const char *line) {
    if (sa2v_padscript_gate && gate_text[0] && strstr(line, gate_text) && !strstr(line, "PADSCRIPT")) matched = 1;
}
int sa2v_padscript_active(void) { return idx < ncmd; }

uint32_t sa2v_padscript_buttons(uint64_t now) {
    if (idx >= ncmd) { sa2v_padscript_gate = 0; return 0; }
    if (!started) { started = 1; t0 = now; t_ready = now; }
    if (held && now >= hold_end) { held = 0; t_ready = now + 80; }
    if (held) return held;
    for (int guard = 0; guard < 8 && idx < ncmd && now >= t_ready && !held; guard++) {
        cmd_t *c = &cmds[idx]; char desc[160];
        switch (c->op) {
        case C_WAIT: t_ready = now + c->a; snprintf(desc, sizeof desc, "wait %u", c->a); say("PADSCRIPT %llu %s", now - t0, desc); idx++; break;
        case C_MARK: say("PADSCRIPT %llu mark %s", now - t0, c->text); idx++; break;
        case C_STICK: stick_lx = (uint8_t)c->btn; stick_ly = (uint8_t)c->b; stick_end = now + c->a;
            snprintf(desc, sizeof desc, "stick %u %u for %u ms", c->btn, c->b, c->a); say("PADSCRIPT %llu %s", now - t0, desc); idx++; break;
        case C_PRESS: held = c->btn; hold_end = now + c->a; snprintf(desc, sizeof desc, "press %#x %u ms", c->btn, c->a); say("PADSCRIPT %llu %s", now - t0, desc); idx++; break;
        case C_WAIT_LOG:
            if (!entered) { entered = 1; matched = 0; snprintf(gate_text, sizeof gate_text, "%s", c->text); sa2v_padscript_gate = 1; say("PADSCRIPT %llu waiting for log: %s", now - t0, c->text); }
            if (matched) { entered = 0; matched = 0; sa2v_padscript_gate = 0; gate_text[0] = 0; t_ready = now + 200; say("PADSCRIPT %llu log seen: %s", now - t0, c->text); idx++; }
            else return held;
            break;
        case C_PRESS_UNTIL:
            if (!entered) { entered = 1; matched = 0; snprintf(gate_text, sizeof gate_text, "%s", c->text); sa2v_padscript_gate = 1; deadline = now + c->b; next_press = now; say("PADSCRIPT %llu tapping until log: %s", now - t0, c->text); }
            if (matched || now >= deadline) {
                say(matched ? "PADSCRIPT %llu log seen: %s" : "PADSCRIPT %llu TIMEOUT waiting for: %s", now - t0, c->text);
                entered = 0; matched = 0; sa2v_padscript_gate = 0; gate_text[0] = 0; t_ready = now + 200; idx++; break;
            }
            if (now >= next_press) { held = c->btn; hold_end = now + 150; next_press = now + c->a; return held; }
            return held;
        }
    }
    return held;
}

/* left stick override of a `stick` command (Gamma moving-beam capture, 2026-11-17): 1 while active, lx / ly written */
int sa2v_padscript_stick(uint64_t now_ms, uint8_t *lx, uint8_t *ly) {
    if (!stick_end || now_ms >= stick_end) return 0;
    *lx = stick_lx; *ly = stick_ly; return 1;
}
