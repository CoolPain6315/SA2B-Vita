/* test_volume.c: native/sa2v_volume.c (Audio page volumes): gain / centibel maths vs independent values, guest float scaling,
 * the voice-global store (no store at 100 %), the event-byte log, and the option table's defaults feeding it.
 *   make -C runtime test-volume */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_volume.h"
#include "sa2v_options.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char lastlog[160]; static int nlog;
static void logfn(const char *l) { snprintf(lastlog, sizeof lastlog, "%s", l); nlog++; }

int main(void) {
    /* centibels: 200 * log10(pct / 100), truncated toward zero; the values the mod's defaults give (hand-computed) */
    CHECK(sa2v_vol_cb(100) == 0 && sa2v_vol_cb(150) == 0);
    CHECK(sa2v_vol_cb(0) == -960 && sa2v_vol_cb(-5) == -960);
    CHECK(sa2v_vol_cb(76) == -23);    /* 200 * log10(0.76) = -23.84 */
    CHECK(sa2v_vol_cb(68) == -33);    /* -33.49 */
    CHECK(sa2v_vol_cb(50) == -60);    /* -60.2 */
    CHECK(sa2v_vol_cb(42) == -75);    /* -75.5 */
    CHECK(sa2v_vol_cb(10) == -200 && sa2v_vol_cb(1) == -400);
    for (int p = 1; p < 100; p++) {   /* monotonic, never below silence, 5 % louder is never quieter */
        CHECK(sa2v_vol_cb(p) <= sa2v_vol_cb(p + 1) && sa2v_vol_cb(p) >= -960 && sa2v_vol_cb(p) <= 0);
        const double ref = 200.0 * log10(p / 100.0);
        CHECK(fabs(sa2v_vol_cb(p) - ref) < 1.0);
    }
    CHECK(sa2v_vol_gain(76) == 76.0f * 0.01f && sa2v_vol_gain(100) == 100.0f * 0.01f && sa2v_vol_gain(0) == 0.0f);
    CHECK(sa2v_vol_gain(250) == sa2v_vol_gain(100) && sa2v_vol_gain(-3) == 0.0f);

    /* options -> module: defaults per version */
    static const int exp[3][4] = { { 76, 42, 68, 75 }, { 100, 100, 100, 100 }, { 100, 100, 100, 100 } };
    for (int m = 0; m < SA2V_MODE_COUNT; m++) {
        sa2v_options_t o; sa2v_options_defaults(&o, m);
        sa2v_volume_set(o.music_vol, o.sfx_vol, o.voice_vol, o.sfx_vol_cut);
        CHECK(sa2v_vol_music == exp[m][0] && sa2v_vol_sfx == exp[m][1] && sa2v_vol_voice == exp[m][2] && sa2v_vol_sfx_cut == exp[m][3]);
    }
    sa2v_volume_set(300, -1, 50, 100); CHECK(sa2v_vol_music == 100 && sa2v_vol_sfx == 0 && sa2v_vol_voice == 50);

    /* guest float scaling: reads and writes the 4 bytes at va only; 100 % touches nothing */
    uint8_t *g = calloc(1, 0x01A56000u); CHECK(g != NULL);
    if (!g) return 1;
    const uint32_t esp = 0x00100000u; float one = 1.0f, half;
    memcpy(g + esp + 4, &one, 4); memset(g + esp + 8, 0x5A, 4);
    CHECK(sa2v_vol_scale_guest(g, esp + 4, 100) == 1.0f);
    memcpy(&half, g + esp + 4, 4); CHECK(half == 1.0f);
    CHECK(sa2v_vol_scale_guest(g, esp + 4, 76) == 1.0f * (76.0f * 0.01f));
    float got; memcpy(&got, g + esp + 4, 4); CHECK(got == 76.0f * 0.01f && g[esp + 8] == 0x5A && g[esp + 3] == 0);
    sa2v_vol_scale_guest(g, esp + 4, 0); memcpy(&got, g + esp + 4, 4); CHECK(got == 0.0f);

    /* frame: voice store only below 100 %, idempotent, restores nothing at 100 */
    sa2v_vol_log = logfn;
    int32_t v; sa2v_volume_set(76, 42, 100, 75);
    sa2v_volume_frame(NULL, g); memcpy(&v, g + SA2V_VOL_VOICE_ADDR, 4); CHECK(v == 0);
    sa2v_volume_set(76, 42, 68, 75);
    sa2v_volume_frame(NULL, g); memcpy(&v, g + SA2V_VOL_VOICE_ADDR, 4); CHECK(v == -33);
    const int n0 = nlog; sa2v_volume_frame(NULL, g); memcpy(&v, g + SA2V_VOL_VOICE_ADDR, 4); CHECK(v == -33 && nlog == n0);
    sa2v_volume_set(76, 42, 0, 75);
    sa2v_volume_frame(NULL, g); memcpy(&v, g + SA2V_VOL_VOICE_ADDR, 4); CHECK(v == -960);
    CHECK(g[SA2V_VOL_VOICE_ADDR + 4] == 0 && g[SA2V_VOL_VOICE_ADDR - 1] == 0);   /* only the one int */

    /* event byte: logged on change while the cutscene SFX value differs from the gameplay one */
    nlog = 0; g[SA2V_VOL_EVENT_ADDR] = 1; sa2v_volume_frame(NULL, g);
    CHECK(nlog >= 1 && strstr(lastlog, "= 1") && strstr(lastlog, "75 %"));
    g[SA2V_VOL_EVENT_ADDR] = 0; sa2v_volume_frame(NULL, g); CHECK(strstr(lastlog, "= 0") && strstr(lastlog, "42 %"));
    free(g);
    printf("test_volume: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
