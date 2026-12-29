/* Host test of sa2v_gxm_cheap_ps (ps_cheap, branch ps-cheap 2026-12-03).
 *   cc -std=gnu11 -O1 -Iruntime/gxm runtime/gxm/test_ps_cheap.c runtime/gxm/sa2v_gxm_util.c -o build/test_ps_cheap
 *   build/test_ps_cheap                         unit checks on synthetic programs
 *   build/test_ps_cheap --rewrite CG MAP FLAGS  print the rewritten text (exit 1 + reason on stderr when nothing applies)
 *   build/test_ps_cheap --dir DIR FLAGS         census: which pixel programs of a shader cache get which rewrite
 * The exactness proof over real programs is tools/gpu2/cheap_exact.py (uses --rewrite, evaluates both texts with cg_eval.py). */
#include "sa2v_gxm_util.h"
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)n, f); b[r] = 0; fclose(f);
    return b;
}

/* shape of 98fa0c8c166e.ps.j7 / 0a3d jN as sm3_to_cg emits them (synthetic text, no game data) */
static const char P1[] =
    "float4 main(float4 a_v0 : TEXCOORD3,\n"
    "          float4 a_v4 : TEXCOORD7,\n"
    "          uniform sampler2D s0,\n"
    "          uniform sampler2D s5,\n"
    "          uniform float4 uC[2]) : COLOR {\n"
    "  float4 r0 = float4(0.0, 0.0, 0.0, 0.0);\n"
    "  float4 r1 = float4(0.0, 0.0, 0.0, 0.0);\n"
    "  float4 r2 = float4(0.0, 0.0, 0.0, 0.0);\n"
    "  const float4 c1 = float4(1.0, (-5.199999809265137), 0.5, 0.25);\n"
    "  const float4 c2 = float4((-1.0), (-4.0), 6.0, 0.9090909361839294);\n"
    "  float4 v0 = a_v0;\n"
    "  float4 v4 = a_v4;\n"
    "  float4 oC0 = float4(0.0, 0.0, 0.0, 0.0);\n"
    "  r0 = tex2D(s5, v4.xy);\n"
    "  r0.x = ((-r0.x) + c1.x);\n"
    "  r0.x = (r0.x * (-uC[0].y) + c1.z);\n"
    "  r0.x = lerp(c1.x, c1.w, (float)(r0.x >= 0.0));\n"
    "  r2 = tex2D(s0, v4.xy);\n"
    "  r2 = (r2 * v0);\n"
    "  r1 = r2;\n"
    "  r0.xyz = (r0.xxx * r1.xyz);\n"
    "  oC0.w = r1.w;\n"
    "  r1.x = log2(abs(r0.x));\n"
    "  r1.y = log2(abs(r0.y));\n"
    "  r1.z = log2(abs(r0.z));\n"
    "  r0.xyz = (r1.xyz * c2.www);\n"
    "  r1.x = exp2(r0.x);\n"
    "  r1.y = exp2(r0.y);\n"
    "  r1.z = exp2(r0.z);\n"
    "  oC0.xyz = (r1.xyz * uC[1].xyz);\n"
    "  return oC0;\n"
    "}\n";
static const char M1[] = "C 2\nR 60 1 0\nR 70 1 1\nS 0\nS 5\n";

static char *edit(const char *s, const char *from, const char *to) {   /* one replacement (test helper) */
    const char *p = strstr(s, from); if (!p) return NULL;
    size_t n = strlen(s), lf = strlen(from), lt = strlen(to);
    char *o = malloc(n - lf + lt + 1);
    memcpy(o, s, (size_t)(p - s)); memcpy(o + (p - s), to, lt); strcpy(o + (p - s) + lt, p + lf);
    return o;
}

static int run_unit(void) {
    sa2v_gxm_map m; char why[96]; int done;
    CHECK(sa2v_gxm_map_parse(&m, M1) == 0);
    char *o = sa2v_gxm_cheap_ps(P1, &m, SA2V_PSCHEAP_C70, &done, why, sizeof why);
    CHECK(o && done == SA2V_PSCHEAP_C70);
    if (o) {
        CHECK(strstr(o, "  r0.xyz = (r1.xyz * (c2.www * uC[1].xyz));\n") != NULL);
        CHECK(strstr(o, "  oC0.xyz = r1.xyz;\n  return oC0;\n") != NULL);
        CHECK(strstr(o, "lerp(c1.x, c1.w, (float)(r0.x >= 0.0))") != NULL);     /* C70 alone leaves the select */
        CHECK(strstr(o, "uniform float4 uC[2]") != NULL);
        /* the rest of the text is unchanged: undo the two edits and compare */
        char *u1 = edit(o, "(r1.xyz * (c2.www * uC[1].xyz))", "(r1.xyz * c2.www)"), *u2 = u1 ? edit(u1, "  oC0.xyz = r1.xyz;", "  oC0.xyz = (r1.xyz * uC[1].xyz);") : NULL;
        CHECK(u2 && !strcmp(u2, P1));
        free(u1); free(u2); free(o);
    }
    o = sa2v_gxm_cheap_ps(P1, &m, SA2V_PSCHEAP_SEL, &done, why, sizeof why);
    CHECK(o && done == SA2V_PSCHEAP_SEL);
    if (o) { CHECK(strstr(o, "  r0.x = ((r0.x >= 0.0) ? c1.w : c1.x);\n") != NULL); CHECK(strstr(o, "* uC[1].xyz);") != NULL); free(o); }
    o = sa2v_gxm_cheap_ps(P1, &m, 3, &done, why, sizeof why);
    CHECK(o && done == 3);
    free(o);
    /* refusals: c70 read twice, c70 not mapped, def slot, gamma literal different, no gamma block, a vertex program */
    { char *t = edit(P1, "(r2 * v0)", "(r2 * uC[1])"); o = sa2v_gxm_cheap_ps(t, &m, 1, &done, why, sizeof why); CHECK(!o && done == 0); free(o); free(t); }
    { sa2v_gxm_map m2; CHECK(sa2v_gxm_map_parse(&m2, "C 2\nR 60 1 0\nR 71 1 1\n") == 0); o = sa2v_gxm_cheap_ps(P1, &m2, 1, &done, why, sizeof why); CHECK(!o); free(o); }
    { sa2v_gxm_map m3; CHECK(sa2v_gxm_map_parse(&m3, "C 2\nR 60 1 0\nR 70 1 1\nD 1 1 1 1 1\n") == 0); o = sa2v_gxm_cheap_ps(P1, &m3, 1, &done, why, sizeof why); CHECK(!o); free(o); }
    { sa2v_gxm_map m4; CHECK(sa2v_gxm_map_parse(&m4, "C 2\nR 60 1 0\nR 69 2 0\nR 70 1 1\n") == 0); o = sa2v_gxm_cheap_ps(P1, &m4, 1, &done, why, sizeof why); CHECK(!o); free(o); }   /* c70 in two ranges */
    { char *t = edit(P1, "6.0, 0.9090909361839294", "6.0, 0.8"); o = sa2v_gxm_cheap_ps(t, &m, 1, &done, why, sizeof why); CHECK(!o); free(o); free(t); }
    { char *t = edit(P1, "  r1.z = log2(abs(r0.z));\n", "  r1.z = r0.z;\n"); o = sa2v_gxm_cheap_ps(t, &m, 1, &done, why, sizeof why); CHECK(!o); free(o); free(t); }
    { o = sa2v_gxm_cheap_ps("void main(float4 a_v0 : POSITION, uniform float4 uC[71], float4 out out_o0 : POSITION) {\n  out_o0 = a_v0 * uC[70];\n}\n", &m, 3, &done, why, sizeof why); CHECK(!o && !done); free(o); }
    /* select: only when weight 1 gives b in every lowering */
    { char *t = edit(P1, "lerp(c1.x, c1.w,", "lerp(c2.w, c1.y,"); o = sa2v_gxm_cheap_ps(t, &m, 2, &done, why, sizeof why);   /* 0.909 -> -5.2: the difference rounds */
      CHECK(!o || !strstr(o, "? c1.y : c2.w")); free(o); free(t); }
    { char *t = edit(P1, "lerp(c1.x, c1.w, (float)(r0.x >= 0.0))", "lerp(c1.x, c1.w, (float4)(r0.xxxx >= 0.0))"); o = sa2v_gxm_cheap_ps(t, &m, 2, &done, why, sizeof why);
      CHECK(!o); free(o); free(t); }   /* vector form: left alone */
    return 0;
}

/* The arithmetic behind SA2V_PSCHEAP_C70, for EVERY float32 (2^32 values): x * 1.0f is x bit for bit (NaN stays a NaN), and the moved
 * product 0.90909094f * 1.0f is 0.90909094f; so with c70.xyz == 1 the sibling's exponent L * (k * 1) is L * k and its colour E is
 * the base's E * 1. Also the select rewrite's literal pairs: a + (b - a) == b. The texts themselves: tools/gpu2/cheap_exact.py. */
static int run_exhaustive(void) {
    volatile float one = 1.0f;
    uint64_t bad = 0, nan = 0;
    for (uint64_t i = 0; i <= 0xFFFFFFFFull; i++) {
        uint32_t u = (uint32_t)i, v; float x, y;
        memcpy(&x, &u, 4); y = x * one; memcpy(&v, &y, 4);
        if (x != x) { if (y == y) bad++; else nan++; }
        else if (u != v) bad++;
    }
    volatile float k = 0.9090909361839294f; float kk = k * one;
    CHECK(bad == 0); CHECK(kk == k);
    { volatile float a = 1.0f, b = 0.25f; float d = b - a; CHECK(d == -0.75f && a + d == b); }
    printf("exhaustive: 4294967296 float32 values, x * 1.0f != x for %llu (NaNs %llu, all stay NaN)\n", (unsigned long long)bad, (unsigned long long)nan);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--exhaustive")) { run_exhaustive(); printf("%d checks, %d failed\n", checks, fails); return fails != 0; }
    if (argc == 5 && !strcmp(argv[1], "--rewrite")) {
        char *src = slurp(argv[2]), *mt = slurp(argv[3]); sa2v_gxm_map m; char why[96]; int done;
        if (!src || !mt || sa2v_gxm_map_parse(&m, mt)) { fprintf(stderr, "cannot read %s / %s\n", argv[2], argv[3]); return 2; }
        char *o = sa2v_gxm_cheap_ps(src, &m, atoi(argv[4]), &done, why, sizeof why);
        if (!o) { fprintf(stderr, "no rewrite: %s\n", why); return 1; }
        fputs(o, stdout); fprintf(stderr, "done %d%s%s\n", done, why[0] ? " c70: " : "", why);
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--dir")) {
        DIR *d = opendir(argv[2]); struct dirent *e; int fl = atoi(argv[3]), nd[4] = {0, 0, 0, 0};
        while (d && (e = readdir(d))) {
            size_t l = strlen(e->d_name);
            if (l < 4 || strcmp(e->d_name + l - 3, ".cg") || !strstr(e->d_name, ".ps")) continue;
            char p[1024], q[1024]; snprintf(p, sizeof p, "%s/%s", argv[2], e->d_name); snprintf(q, sizeof q, "%s/%.*s.map", argv[2], (int)(l - 3), e->d_name);
            char *src = slurp(p), *mt = slurp(q); sa2v_gxm_map m; char why[96]; int done = 0;
            if (src && mt && !sa2v_gxm_map_parse(&m, mt)) { char *o = sa2v_gxm_cheap_ps(src, &m, fl, &done, why, sizeof why); free(o); printf("%-40s done %d %s\n", e->d_name, done, why); nd[done & 3]++; }
            free(src); free(mt);
        }
        if (d) closedir(d);
        printf("programs: none %d, c70 %d, sel %d, both %d\n", nd[0], nd[1], nd[2], nd[3]);
        return 0;
    }
    run_unit();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
