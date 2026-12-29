/* Native UI loading must not Present an obsolete title/loading snapshot.
 * Check the ownership scope, nested loads, guest cdecl stack and flag lifetime. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../native/sa2v_menu.h"
#include "../native/sa2v_guestcall.h"
int (*sa2v_vfs_redirect)(const char *, char *, size_t);
/* Native stage blank-hold hooks are optional in production, but this focused test links
 * sa2v_menu.c by itself; keep the unrelated stage lifecycle inert here. */
void sa2v_blankhold_set_memory(const void *memory) { (void)memory; }
void sa2v_blankhold_stage_enter(void) {}
void sa2v_blankhold_stage_leave(void) {}
void (*sa2v_d3d9_diag_log)(const char *) = NULL;
static uint8_t *g, other[4096];
static unsigned checks, failed, quiet_calls, original_calls, depth;
static int nested;
static uint32_t expected_return=0x12345678u, expected_worker=0x87654321u;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); } } while(0)
void *__wrap_sub_428740(void *, uint32_t, void *);
static void *finish(void *s, void *m, uint32_t value) {
    const uint32_t sp = gc_rd32((uint8_t *)s + GC_ESP);
    CHECK(gc_rd32(g + sp) == expected_return);
    CHECK(gc_rd32(g + sp + 4) == expected_worker);
    CHECK(gc_rd32(g + sp + 8) == 0x56781234u);
    return gc_return(s,m,value);
}
void *__real_sub_428740(void *s, uint32_t pc, void *m) {
    ++original_calls; CHECK(pc == 0x428740u);
    return finish(s,m,0x1111u);
}
void *sub_428470(void *s, uint32_t pc, void *m) {
    ++quiet_calls; CHECK(pc == 0x428470u); CHECK(g[0x93BC5Bu] == 0);
    CHECK(g[0x93BEB2u] == 0xA5u); /* pending real-screen capture stays pending */
    return finish(s,m,0x2222u);
}
static void args(void *s) {
    const uint32_t sp = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32(g + sp,expected_return); gc_wr32(g + sp + 4,expected_worker); gc_wr32(g + sp + 8,0x56781234u);
}
uint32_t sa2v_glue_call_on(void *s, uint32_t fn, unsigned n, const uint32_t *a) {
    (void)a; CHECK(fn == 0x44C510u && n == 0);
    CHECK(!strcmp((char *)g + gc_rd32((uint8_t *)s + GC_ECX), depth ? "nested" : "ui-pack"));
    const uint8_t flag = g[0x93BC5Bu];
    args(s); const uint32_t sp = gc_rd32((uint8_t *)s + GC_ESP);
    CHECK(__wrap_sub_428740(s,0x428740u,g) == g);
    CHECK(gc_rd32((uint8_t *)s + GC_EAX) == 0x2222u);
    CHECK(gc_rd32((uint8_t *)s + GC_ESP) == sp + 4u);
    CHECK(g[0x93BC5Bu] == flag);
    if (!depth) {
        args(other); CHECK(__wrap_sub_428740(other,0x428740u,g) == g);
        CHECK(gc_rd32(other + GC_EAX) == 0x1111u); /* unrelated owner keeps real display */
    }
    if (nested && !depth) {
        ++depth; CHECK(sa2v_menu_load_texlist(s,g,"nested") == 0xABCDEF01u); --depth;
        gc_wr32((uint8_t *)s + GC_ESP,sp); args(s);
        CHECK(__wrap_sub_428740(s,0x428740u,g) == g); /* outer scope survives inner return */
        CHECK(gc_rd32((uint8_t *)s + GC_EAX) == 0x2222u);
    }
    return 0xABCDEF01u;
}
int main(void) {
    uint8_t state[4096] = {0}, saved[4096];
    g=calloc(1,0x03000000u); if (!g) return 1;
    gc_wr32(state + GC_ESP,0x20000u); gc_wr32(other + GC_ESP,0x10000u);
    g[0x93BEB2u]=0xA5u;
    for (unsigned flag=0; flag<=7; flag+=7) {
        g[0x93BC5Bu]=(uint8_t)flag;
        for (nested=0; nested<=1; ++nested) {
            memcpy(saved,state,sizeof saved);
            CHECK(sa2v_menu_load_texlist(state,g,"ui-pack") == 0xABCDEF01u);
            CHECK(!memcmp(saved,state,sizeof saved));
            args(state); CHECK(__wrap_sub_428740(state,0x428740u,g) == g);
            CHECK(gc_rd32(state+GC_EAX)==0x1111u); /* scope removed after native call */
        }
    }
    CHECK(quiet_calls==8 && original_calls==8);
    CHECK(g[0x93BEB2u]==0xA5u && g[0x93BC5Bu]==7u);
    /* Original mission-window wait inside the live title hold is silent;
     * adjacent loading states/callers and ordinary menu waits still display. */
    expected_return=0x00428C86u; expected_worker=0x00428A60u;
    for (unsigned test=0; test<7; ++test) {
        gc_wr32(g+0x0174B040u,test==6 ? 14u : 5u);
        gc_wr16(g+0x01934BE0u,test==1 ? 2u : test==2 ? 7u : 1u);
        gc_wr32(g+0x01A5A284u,test==3 ? 0 : 0x900000u);
        expected_return=test==4 ? 0x00428C87u : 0x00428C86u;
        expected_worker=test==5 ? 0x00428A61u : 0x00428A60u;
        args(state); const unsigned q=quiet_calls, o=original_calls;
        const uint32_t sp=gc_rd32(state+GC_ESP);
        CHECK(__wrap_sub_428740(state,0x428740u,g)==g);
        CHECK(quiet_calls==q+(test==0) && original_calls==o+(test!=0));
        CHECK(gc_rd32(state+GC_EAX)==(test==0 ? 0x2222u : 0x1111u));
        CHECK(gc_rd32(state+GC_ESP)==sp+4u);
        CHECK(g[0x93BC5Bu]==7u && g[0x93BEB2u]==0xA5u);
    }
    free(g); printf("Native UI loader: %u checks, %u failed\n",checks,failed);
    return failed ? 1 : 0;
}
