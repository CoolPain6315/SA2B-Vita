/* sa2v_chaocolour.h: the colour arithmetic of 0x56E240 (chao-dwalk), shared with the host fuzz tools/difftest/chao_dw/test_colour.c */
#ifndef SA2V_CHAOCOLOUR_H
#define SA2V_CHAOCOLOUR_H
#include <stdint.h>
#include <math.h>
static float cd_addf(int32_t I, float p) {   /* float(I + p) correctly rounded (the x87 faddp at PC24) */
    const double Id = (double)I, pd = (double)p, s = Id + pd, bb = s - Id, err = (pd - bb) + (Id - (s - bb));
    float f = (float)s;
    if (err != 0.0 && !isnan(s) && !isinf(s)) {
        float lo = f, hi = f;
        if ((double)f > s) lo = nextafterf(f, -INFINITY); else if ((double)f < s) hi = nextafterf(f, INFINITY);
        if (lo != hi && s == ((double)lo + (double)hi) * 0.5) f = err > 0.0 ? hi : lo;
    }
    return f;
}
static uint32_t cd_colour(const void *g, uint32_t w1, uint32_t w2, float alpha) {
    const float p = (float)((double)alpha * 255.0), v = cd_addf((int32_t)((w2 >> 8) & 0xFFu), p);
    float w;
    if (v > 255.0f) w = 255.0f; else if (v < 0.0f) w = 0.0f; else w = v;
    int32_t t = isnan(w) ? (int32_t)0x80000000u : ((w >= 2147483648.0f || w <= -2147483904.0f) ? (int32_t)0x80000000u : (int32_t)w);
    (void)g;
    return (w2 & 0xFFu) | (((w1 >> 8) & 0xFFu) << 8) | ((w1 & 0xFFu) << 16) | (((uint32_t)t & 0xFFu) << 24);
}

#endif
