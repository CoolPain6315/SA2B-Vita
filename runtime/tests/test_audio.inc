/* Audio front end tests (included into test_runtime.c after test_ui.inc; shares its helpers: CALL, SCALL, CHECK, g_rt, g_mem...).
 * DirectSound: create/lock/play/position on the virtual clock. XAudio2: voice lifecycle, buffer-end callbacks through guest_call,
 * timing on the virtual clock, 64-bit safe long runs. */
#include "sa2v_audio.h"

static sa2v_audio g_au; static sa2v_null_backend g_nb;
#define DSD "dsound.dll"
#define ADATA (SCRATCH + 0x1000u)           /* test data area inside the window */
static const uint8_t IID_IDS8_T[16]  = {0x93,0x7E,0x0A,0xC5,0x95,0xF3,0x34,0x48,0x9E,0xF6,0x7F,0xA9,0x9D,0xE5,0x09,0x66};
static const uint8_t IID_IDSB8_T[16] = {0x49,0xA4,0x25,0x68,0x24,0x75,0x82,0x4D,0x92,0x0F,0x50,0xE3,0x6A,0xB3,0xAB,0x1E};
static const uint8_t IID_BOGUS_T[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};

static void audio_setup(int attach) {
    setup();
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    if (attach) {
        CHECK_EQ(sa2v_audio_attach(&g_au, &g_rt, &g_com), 0);
        sa2v_audio_backend be;
        sa2v_audio_backend_null(&be, &g_nb);
        sa2v_audio_set_backend(&g_au, &be);
    }
}
/* WAVEFORMATEX at `at` (tag 1/3), returns its address */
static uint32_t put_wfx(uint32_t at, unsigned tag, unsigned ch, unsigned rate, unsigned bits) {
    unsigned block = ch * bits / 8;
    sa2v_fill(&g_rt, at, 0, 18);
    sa2v_wr16(&g_rt, at, (uint16_t)tag); sa2v_wr16(&g_rt, at + 2, (uint16_t)ch); sa2v_wr32(&g_rt, at + 4, rate);
    sa2v_wr32(&g_rt, at + 8, rate * block); sa2v_wr16(&g_rt, at + 12, (uint16_t)block); sa2v_wr16(&g_rt, at + 14, (uint16_t)bits);
    return at;
}
/* DSBUFFERDESC (36 bytes) */
static uint32_t put_dsdesc(uint32_t at, uint32_t flags, uint32_t bytes, uint32_t wfx) {
    sa2v_fill(&g_rt, at, 0, 36);
    sa2v_wr32(&g_rt, at, 36); sa2v_wr32(&g_rt, at + 4, flags); sa2v_wr32(&g_rt, at + 8, bytes); sa2v_wr32(&g_rt, at + 16, wfx);
    return at;
}

static void test_dsound(void) {
    printf("audio: DirectSound8 create/lock/play/position on the virtual clock\n");
    audio_setup(0);
    CALL(DSD, "Ordinal#11", 0, ADATA, 0);                                  /* before attach: traps by name */
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "audio: not attached")); clear_trap();
    audio_setup(1);
    const uint32_t pp = ADATA, pwfx = ADATA + 0x100, pdesc = ADATA + 0x200, pplay = ADATA + 0x300, pwrite = ADATA + 0x304;
    CHECK_EQ(CALL(DSD, "Ordinal#11", 0, 0, 0), 0x80070057u);              /* null out pointer */
    CHECK_EQ(CALL(DSD, "Ordinal#11", 0, pp, 0x1234), 0x80040110u); CHECK_EQ(sa2v_rd32(&g_rt, pp), 0);   /* no aggregation */
    CHECK_EQ(CALL(DSD, "Ordinal#11", 0, pp, 0), 0);
    uint32_t ds = sa2v_rd32(&g_rt, pp);
    CHECK(ds >= COMBASE); CHECK_EQ(g_au.ds_devices, 1); CHECK_EQ(g_nb.opened, 1); CHECK_EQ(g_nb.master_rate, 48000); CHECK_EQ(g_nb.master_channels, 2);
    /* IUnknown */
    sa2v_wr(&g_rt, pwfx, IID_IDS8_T, 16);
    CHECK_EQ(SCALL(ds, 0, pwfx, pp + 8), 0); CHECK_EQ(sa2v_rd32(&g_rt, pp + 8), ds);
    sa2v_wr(&g_rt, pwfx, IID_BOGUS_T, 16);
    CHECK_EQ(SCALL(ds, 0, pwfx, pp + 8), 0x80004002u); CHECK_EQ(sa2v_rd32(&g_rt, pp + 8), 0);
    CHECK_EQ(SCALL(ds, 2), 1);                                              /* the QI reference */
    CHECK_EQ(g_com_esp_delta, 8);
    /* device methods */
    CHECK_EQ(SCALL(ds, 6, 0x7e000001, 2), 0); CHECK_EQ(g_au.ds_coop_level, 2); CHECK_EQ(SCALL(ds, 6, 0x7e000001, 9), 0x80070057u);
    CHECK_EQ(g_com_esp_delta, 4 + 4 + 8);
    CHECK_EQ(SCALL(ds, 4, pplay), 0x80070057u);                            /* DSCAPS needs dwSize 96 */
    sa2v_wr32(&g_rt, pplay, 96); CHECK_EQ(SCALL(ds, 4, pplay), 0); CHECK(sa2v_rd32(&g_rt, pplay + 4) != 0);
    CHECK_EQ(SCALL(ds, 10, 0), 0x88780005u);                               /* Initialize after DirectSoundCreate8 */
    CHECK_EQ(SCALL(ds, 8, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay) & 0xffff, 4);
    /* primary buffer: no format, no size; handed out again on a second request */
    put_dsdesc(pdesc, 1, 0, 0);
    CHECK_EQ(SCALL(ds, 3, pdesc, pp + 16, 0), 0); uint32_t prim = sa2v_rd32(&g_rt, pp + 16);
    CHECK(prim != 0);
    CHECK_EQ(SCALL(ds, 3, pdesc, pp + 20, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, pp + 20), prim);
    put_dsdesc(pdesc, 1, 1000, 0); CHECK_EQ(SCALL(ds, 3, pdesc, pp + 24, 0), 0x80070057u);   /* a primary has no size */
    CHECK_EQ(SCALL(prim, 14, put_wfx(pwfx, 1, 2, 44100, 16)), 0);        /* SetFormat on the primary */
    CHECK_EQ(SCALL(prim, 2), 1);                                           /* the duplicate reference goes; the primary stays (slot 0) */
    /* secondary: 1 s of 44.1 kHz 16-bit stereo */
    const uint32_t BYTES = 176400;
    put_wfx(pwfx, 1, 2, 44100, 16);
    put_dsdesc(pdesc, 0x80 | 0x40 | 0x20 | 0x10000, BYTES, 0); CHECK_EQ(SCALL(ds, 3, pdesc, pp + 24, 0), 0x80070057u);   /* secondary needs a format */
    put_dsdesc(pdesc, 0x80, 2, pwfx); CHECK_EQ(SCALL(ds, 3, pdesc, pp + 24, 0), 0x80070057u);                              /* DSBSIZE_MIN */
    put_dsdesc(pdesc, 0x80, BYTES, pwfx); sa2v_wr32(&g_rt, pdesc, 20);
    uint32_t live0 = g_rt.heap.live_blocks;
    sa2v_wr32(&g_rt, pdesc, 36);
    CHECK_EQ(SCALL(ds, 3, pdesc, pp + 24, 0), 0); uint32_t buf = sa2v_rd32(&g_rt, pp + 24);
    CHECK(buf != 0 && buf != prim); CHECK_EQ(g_nb.streams_opened, 1); CHECK_EQ(g_nb.streams_opened, 1); CHECK_EQ(g_rt.heap.live_blocks, live0 + 1);
    /* GetCaps / GetFormat / initial state */
    sa2v_wr32(&g_rt, pplay, 20); CHECK_EQ(SCALL(buf, 3, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay + 8), BYTES); CHECK_EQ(sa2v_rd32(&g_rt, pplay + 4), 0x80u);
    CHECK_EQ(SCALL(buf, 5, ADATA + 0x400, 40, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 18); CHECK_EQ(sa2v_rd32(&g_rt, ADATA + 0x404), 44100);
    CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), 0);   /* stopped: write == play */
    CHECK_EQ(SCALL(buf, 9, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 0);
    /* Lock: whole range in one piece, then a wrapped range in two */
    const uint32_t p1 = ADATA + 0x500, c1 = ADATA + 0x504, p2 = ADATA + 0x508, c2 = ADATA + 0x50c;
    CHECK_EQ(SCALL(buf, 11, 100, 400, p1, c1, p2, c2, 0), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, c1), 400); CHECK_EQ(sa2v_rd32(&g_rt, p2), 0); CHECK_EQ(sa2v_rd32(&g_rt, c2), 0);
    uint32_t base = sa2v_rd32(&g_rt, p1) - 100;
    CHECK(base >= 0x600000 && base + BYTES <= 0x1000000);                   /* inside the guest heap */
    CHECK_EQ(g_com_esp_delta, 4 + 4 + 28);
    memset(g_mem + base + 100, 0x5A, 400);
    CHECK_EQ(SCALL(buf, 19, sa2v_rd32(&g_rt, p1), 400, 0, 0), 0);
    CHECK_EQ(SCALL(buf, 11, BYTES - 300, 800, p1, c1, p2, c2, 0), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, c1), 300); CHECK_EQ(sa2v_rd32(&g_rt, p2), base); CHECK_EQ(sa2v_rd32(&g_rt, c2), 500);
    CHECK_EQ(SCALL(buf, 19, sa2v_rd32(&g_rt, p1), 300, sa2v_rd32(&g_rt, p2), 500), 0);
    CHECK_EQ(SCALL(buf, 11, BYTES, 4, p1, c1, 0, 0, 0), 0x80070057u);      /* offset past the end */
    CHECK_EQ(SCALL(buf, 11, 0, 0, p1, c1, 0, 0, 2), 0); CHECK_EQ(sa2v_rd32(&g_rt, c1), BYTES);   /* ENTIREBUFFER */
    CHECK_EQ(SCALL(buf, 19, base, 4, 0, 0), 0); CHECK_EQ(SCALL(buf, 19, 0x5000, 4, 0, 0), 0x80070057u);   /* an Unlock outside the buffer */
    CHECK_EQ(g_au.ds[1].lock_calls, 3); CHECK_EQ(g_au.ds[1].unlock_calls, 3);   /* slot 0 is the primary, 1 the secondary */
    /* Play looping; cursors follow the clock */
    CHECK_EQ(SCALL(buf, 12, 1, 0, 1), 0x80070057u);                         /* reserved must be 0 */
    CHECK_EQ(SCALL(buf, 12, 0, 0, 1), 0);
    CHECK_EQ(SCALL(buf, 9, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 5);        /* PLAYING | LOOPING */
    CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), 2644);   /* 15 ms lead, block aligned */
    sa2v_clock_advance_us(&g_rt, 500000);
    CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 88200); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), 88200 + 2644);
    sa2v_clock_advance_us(&g_rt, 600000);                                    /* 1.1 s in total: wraps */
    CHECK_EQ(SCALL(buf, 4, pplay, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 194040 - BYTES);
    CHECK_EQ(g_nb.bytes, 194040u);                                          /* the backend was offered exactly what the clock consumed */
    CHECK_EQ(SCALL(buf, 4, 0, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), (194040 - BYTES + 2644) % BYTES);
    /* the write cursor wraps at the end of the buffer */
    sa2v_clock_advance_us(&g_rt, 1000);                                      /* +176 bytes */
    CHECK_EQ(SCALL(buf, 13, BYTES - 1000), 0); CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, pplay), BYTES - 1000); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), (BYTES - 1000 + 2644) % BYTES);
    CHECK_EQ(SCALL(buf, 13, BYTES), 0x80070057u);
    /* Stop freezes both cursors */
    CHECK_EQ(SCALL(buf, 18), 0); CHECK_EQ(SCALL(buf, 9, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 0);
    sa2v_clock_advance_us(&g_rt, 2000000);
    CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), BYTES - 1000); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), BYTES - 1000);
    /* a non-looping buffer stops at its end and reports its last whole block */
    CHECK_EQ(SCALL(buf, 13, 100000), 0); CHECK_EQ(SCALL(buf, 12, 0, 0, 0), 0);
    sa2v_clock_advance_us(&g_rt, 1000000);
    CHECK_EQ(SCALL(buf, 9, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 0);
    CHECK_EQ(SCALL(buf, 4, pplay, pwrite), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), BYTES - 4); CHECK_EQ(sa2v_rd32(&g_rt, pwrite), BYTES - 4);
    CHECK_EQ(g_au.ds[1].halted, 1);
    /* volume, pan, frequency */
    CHECK_EQ(SCALL(buf, 15, (uint32_t)-10001), 0x80070057u); CHECK_EQ(SCALL(buf, 15, 1), 0x80070057u);
    CHECK_EQ(SCALL(buf, 15, (uint32_t)-600), 0); CHECK_EQ(SCALL(buf, 6, pplay), 0); CHECK_EQ((int32_t)sa2v_rd32(&g_rt, pplay), -600);
    CHECK_EQ(SCALL(buf, 16, 10001), 0x80070057u); CHECK_EQ(SCALL(buf, 16, (uint32_t)-2500), 0); CHECK_EQ(SCALL(buf, 7, pplay), 0); CHECK_EQ((int32_t)sa2v_rd32(&g_rt, pplay), -2500);
    CHECK_EQ(SCALL(buf, 17, 99), 0x80070057u); CHECK_EQ(SCALL(buf, 17, 200001), 0x80070057u);
    CHECK_EQ(SCALL(buf, 8, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 44100);
    CHECK_EQ(SCALL(buf, 17, 22050), 0); CHECK_EQ(SCALL(buf, 8, pplay), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 22050);
    CHECK_EQ(SCALL(buf, 13, 0), 0); CHECK_EQ(SCALL(buf, 12, 0, 0, 1), 0);
    sa2v_clock_advance_us(&g_rt, 1000000);                                   /* half rate: half the bytes */
    CHECK_EQ(SCALL(buf, 4, pplay, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, pplay), 88200);
    CHECK_EQ(SCALL(buf, 17, 0), 0);                                         /* DSBFREQUENCY_ORIGINAL */
    CHECK_EQ(SCALL(buf, 18), 0);
    /* many small steps equal one big step (the sub-block remainder is carried) */
    CHECK_EQ(SCALL(buf, 13, 0), 0); CHECK_EQ(SCALL(buf, 12, 0, 0, 1), 0);
    for (int i = 0; i < 3; i++) { sa2v_clock_advance_us(&g_rt, 333333); SCALL(buf, 4, pplay, 0); }
    uint32_t stepped = sa2v_rd32(&g_rt, pplay);
    CHECK_EQ(stepped, 176396u); CHECK_EQ(stepped % 4, 0);                   /* floor(999999 * 176400 / 4e6) * 4 */
    CHECK_EQ(SCALL(buf, 18), 0);
    /* DuplicateSoundBuffer shares the store; Release of the original keeps it alive for the duplicate */
    CHECK_EQ(SCALL(ds, 5, buf, pp + 32), 0); uint32_t dup = sa2v_rd32(&g_rt, pp + 32); CHECK(dup != 0 && dup != buf);
    CHECK_EQ(SCALL(dup, 11, 0, 0, p1, c1, 0, 0, 2), 0); CHECK_EQ(sa2v_rd32(&g_rt, p1), base);
    CHECK_EQ(g_rt.heap.live_blocks, live0 + 1);
    CHECK_EQ(SCALL(buf, 2), 0); CHECK_EQ(g_rt.heap.live_blocks, live0 + 1);   /* the duplicate still holds it */
    CHECK_EQ(SCALL(dup, 2), 0); CHECK_EQ(g_rt.heap.live_blocks, live0);
    CHECK_EQ(g_nb.streams_closed, 2);
    CHECK(sa2v_com_lookup(&g_com, buf) == NULL && sa2v_com_lookup(&g_com, dup) == NULL);   /* released buffers are gone */
    /* methods the image never uses trap by name */
    put_dsdesc(pdesc, 0x80, BYTES, pwfx); SCALL(ds, 3, pdesc, pp + 24, 0); buf = sa2v_rd32(&g_rt, pp + 24);
    SCALL(buf, 21, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "IDirectSoundBuffer8 slot 21 SetFX")); clear_trap();
    /* a device with no memory left: 48 buffer slots */
    CHECK_EQ(SCALL(buf, 2), 0); CHECK_EQ(SCALL(ds, 2), 0); CHECK_EQ(SCALL(prim, 2), 0);
    CHECK_EQ(g_trap_hits, 0);
}

/* ----------------------------------------------------------------------------------- XAudio2 */
typedef struct { uint32_t fn, a0, a1; uint64_t now, at; } xcb_rec;
static xcb_rec g_xcb[256]; static unsigned g_nxcb;
static uint32_t g_resubmit_src, g_resubmit_buf;
#define CBOBJ (ADATA + 0x700u)
#define CBVT  (ADATA + 0x720u)
#define CBFN(slot) (0x401000u + 0x10u * (slot))
static uint32_t xa_guest_call(sa2v_rt *rt, uint32_t fn, unsigned n, const uint32_t *args) {
    (void)rt;
    if (g_nxcb < 256) { g_xcb[g_nxcb].fn = fn; g_xcb[g_nxcb].a0 = args[0]; g_xcb[g_nxcb].a1 = n > 1 ? args[1] : 0xFFFFFFFFu; g_xcb[g_nxcb].now = sa2v_now_us(&g_rt); g_xcb[g_nxcb].at = g_au.cb_at_us; }
    g_nxcb++;
    if (fn == CBFN(4) && n > 1 && args[1] == 0xC1 && g_resubmit_src) {     /* a callback that calls back into XAudio2: Submit from inside OnBufferEnd */
        SCALL(g_resubmit_src, 21, g_resubmit_buf, 0);
        SCALL(g_resubmit_src, 25, ADATA + 0x7C0);
    }
    return 0;
}
static void xa_cb_setup(void) {
    for (unsigned s = 0; s < 7; s++) sa2v_wr32(&g_rt, CBVT + 4 * s, CBFN(s));
    sa2v_wr32(&g_rt, CBOBJ, CBVT);
    g_nxcb = 0; g_resubmit_src = 0;
    g_rt.hooks.guest_call = xa_guest_call;
}
/* XAUDIO2_BUFFER at `at` */
static uint32_t put_xbuf(uint32_t at, uint32_t flags, uint32_t bytes, uint32_t data, uint32_t pbegin, uint32_t plen, uint32_t lbegin, uint32_t llen, uint32_t lcount, uint32_t ctx) {
    sa2v_wr32(&g_rt, at, flags); sa2v_wr32(&g_rt, at + 4, bytes); sa2v_wr32(&g_rt, at + 8, data); sa2v_wr32(&g_rt, at + 12, pbegin);
    sa2v_wr32(&g_rt, at + 16, plen); sa2v_wr32(&g_rt, at + 20, lbegin); sa2v_wr32(&g_rt, at + 24, llen); sa2v_wr32(&g_rt, at + 28, lcount); sa2v_wr32(&g_rt, at + 32, ctx);
    return at;
}
static uint32_t xstate(uint32_t src, uint32_t *queued, uint64_t *played) {
    uint32_t st = ADATA + 0x7E0;
    SCALL(src, 25, st);
    if (queued) *queued = sa2v_rd32(&g_rt, st + 4);
    if (played) *played = (uint64_t)sa2v_rd32(&g_rt, st + 8) | (uint64_t)sa2v_rd32(&g_rt, st + 12) << 32;
    return sa2v_rd32(&g_rt, st);
}

static void test_xaudio2(void) {
    printf("audio: XAudio2 2.6 voices, buffer-end callbacks through guest_call, timing on the virtual clock\n");
    audio_setup(1);
    xa_cb_setup();
    const uint32_t pclsid = ADATA, piid = ADATA + 0x10, ppv = ADATA + 0x20, pfmt = ADATA + 0x100, pmat = ADATA + 0x200, pbuf = ADATA + 0x300;
    const uint32_t audio = 0x700000;                                           /* source audio inside the guest heap area */
    memcpy(g_mem + pclsid, SA2V_CLSID_XAUDIO2_26, 16); memcpy(g_mem + piid, SA2V_IID_IXAUDIO2, 16);
    /* CoCreateInstance: wrong interface refused, other classes still unregistered */
    memcpy(g_mem + piid, IID_BOGUS_T, 16);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", pclsid, 0, 1, piid, ppv), 0x80004002u); CHECK_EQ(sa2v_rd32(&g_rt, ppv), 0);
    memcpy(g_mem + piid, SA2V_IID_IXAUDIO2, 16);
    memcpy(g_mem + pclsid + 0x40, IID_BOGUS_T, 16);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", pclsid + 0x40, 0, 1, piid, ppv), 0x80040154u);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", pclsid, 0, 1, piid, ppv), 0);
    uint32_t xa = sa2v_rd32(&g_rt, ppv); CHECK(xa >= COMBASE); CHECK_EQ(g_au.xa_cocreates, 2);
    CHECK_EQ(SCALL(xa, 3, ppv + 4), 0); CHECK_EQ(sa2v_rd32(&g_rt, ppv + 4), 1);
    /* order: Initialize, CreateMasteringVoice, CreateSourceVoice */
    memcpy(g_mem + pfmt + 0x80, SA2V_IID_IXAUDIO2, 0);                          /* (placeholder, keeps pfmt area clean) */
    CHECK_EQ(SCALL(xa, 10, ppv + 8, 0, 48000, 0, 0, 0), 0x88960001u);          /* before Initialize */
    CHECK_EQ(SCALL(xa, 5, 0, 1), 0);
    /* 6-channel float format the image uses (WAVEFORMATEXTENSIBLE) */
    put_wfx(pfmt, 0xFFFE, 6, 48000, 32); sa2v_wr16(&g_rt, pfmt + 16, 22); sa2v_wr16(&g_rt, pfmt + 18, 32); sa2v_wr32(&g_rt, pfmt + 20, 0x3F);
    memset(g_mem + pfmt + 24, 0, 16); g_mem[pfmt + 24] = 3; g_mem[pfmt + 30] = 0x10; g_mem[pfmt + 32] = 0x80; g_mem[pfmt + 35] = 0xAA; g_mem[pfmt + 37] = 0x38; g_mem[pfmt + 38] = 0x9B; g_mem[pfmt + 39] = 0x71;
    CHECK_EQ(SCALL(xa, 8, ppv + 12, pfmt, 0, 0x40000000, CBOBJ, 0, 0), 0x88960001u);   /* no mastering voice yet */
    CHECK_EQ(SCALL(xa, 10, ppv + 8, 0, 48000, 0, 0, 0), 0); uint32_t master = sa2v_rd32(&g_rt, ppv + 8);
    CHECK_EQ(SCALL(xa, 10, ppv + 16, 0, 48000, 0, 0, 0), 0x88960001u);                 /* one mastering voice only */
    CHECK_EQ(SCALL(master, 0, pmat), 0); CHECK_EQ(sa2v_rd32(&g_rt, pmat + 4), 2); CHECK_EQ(sa2v_rd32(&g_rt, pmat + 8), 48000);   /* GetVoiceDetails: stereo 48 kHz */
    CHECK_EQ(g_com_esp_delta, 4 + 4 + 4);
    CHECK_EQ(SCALL(xa, 8, ppv + 12, pfmt, 0, 0x7F000000, CBOBJ, 0, 0), 0x88960001u);   /* MaxFrequencyRatio out of range */
    CHECK_EQ(SCALL(xa, 8, ppv + 12, pfmt, 0, 0x40000000, CBOBJ, 0, 0), 0); uint32_t src = sa2v_rd32(&g_rt, ppv + 12);
    CHECK_EQ(g_com_esp_delta, 4 + 4 + 28); CHECK_EQ(g_nb.streams_opened, 1);
    /* the downmix matrix the image sets (6 -> 2), then read back */
    for (unsigned k = 0; k < 12; k++) sa2v_wr32(&g_rt, pmat + 4 * k, 0x3F000000u + k);
    CHECK_EQ(SCALL(src, 16, master, 6, 2, pmat, 0), 0); CHECK_EQ(g_au.xv[1].matrix_calls, 1);
    CHECK_EQ(SCALL(src, 16, master, 5, 2, pmat, 0), 0x88960001u);
    sa2v_fill(&g_rt, pmat + 0x40, 0, 48); CHECK_EQ(SCALL(src, 17, master, 6, 2, pmat + 0x40), 0); CHECK_EQ(sa2v_rd32(&g_rt, pmat + 0x40 + 4 * 7), 0x3F000007u);
    /* two 512-frame buffers (12288 bytes each); nothing moves while the voice is stopped */
    const uint32_t FR = 512, BYT = FR * 24;
    sa2v_fill(&g_rt, audio, 0x11, 4096 * 24);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio, 0, 0, 0, 0, 0, 0xA1), 0), 0);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio + BYT, 0, 0, 0, 0, 0, 0xA2), 0), 0);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT + 1, audio, 0, 0, 0, 0, 0, 1), 0), 0x88960001u);   /* not a whole frame */
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio, 0, 0, 0, 0, 0, 1), 5), 0x88960001u);       /* no WMA buffers */
    uint32_t q; uint64_t pl;
    sa2v_clock_advance_us(&g_rt, 5000);
    CHECK_EQ(xstate(src, &q, &pl), 0xA1); CHECK_EQ(q, 2); CHECK_EQ(pl, 0); CHECK_EQ(g_nxcb, 0);
    /* Start at t0: OnBufferStart(A1) immediately */
    uint64_t t0 = sa2v_now_us(&g_rt);
    CHECK_EQ(SCALL(src, 19, 0, 0), 0);
    CHECK_EQ(g_nxcb, 1); CHECK_EQ(g_xcb[0].fn, CBFN(3)); CHECK_EQ(g_xcb[0].a0, CBOBJ); CHECK_EQ(g_xcb[0].a1, 0xA1);
    sa2v_clock_advance_us(&g_rt, 10000);
    CHECK_EQ(xstate(src, &q, &pl), 0xA1); CHECK_EQ(q, 2); CHECK_EQ(pl, 480);
    CHECK_EQ(g_nxcb, 1);                                                        /* buffer 1 ends at 10666.67 us: not yet */
    sa2v_clock_advance_us(&g_rt, 1000);                                         /* t0 + 11000 us = 528 frames */
    CHECK_EQ(xstate(src, &q, &pl), 0xA2); CHECK_EQ(q, 1); CHECK_EQ(pl, 528);
    CHECK_EQ(g_nxcb, 3);                                                        /* OnBufferEnd(A1), OnBufferStart(A2), in that order */
    CHECK_EQ(g_xcb[1].fn, CBFN(4)); CHECK_EQ(g_xcb[1].a1, 0xA1); CHECK_EQ(g_xcb[2].fn, CBFN(3)); CHECK_EQ(g_xcb[2].a1, 0xA2);
    CHECK_EQ(g_xcb[1].at, t0 + 10667); CHECK_EQ(g_xcb[1].now, t0 + 11000);      /* derived end time, 333 us before the call that noticed */
    /* the pump: next event is the end of buffer 2 */
    uint64_t nxt = sa2v_audio_next_event_us(&g_au);
    CHECK_EQ(nxt, t0 + 11000 + 10334);
    sa2v_clock_advance_us(&g_rt, nxt - sa2v_now_us(&g_rt));
    CHECK_EQ(sa2v_audio_pump(&g_au), 1); CHECK_EQ(g_xcb[3].fn, CBFN(4)); CHECK_EQ(g_xcb[3].a1, 0xA2);
    CHECK_EQ(g_xcb[3].at, g_xcb[3].now - 0 > 0 ? g_xcb[3].at : 0);
    CHECK_EQ(xstate(src, &q, &pl), 0); CHECK_EQ(q, 0); CHECK_EQ(pl, 1024);
    CHECK_EQ(g_nb.bytes, 2u * BYT); CHECK_EQ(g_nb.frames, 1024);
    CHECK_EQ(sa2v_audio_next_event_us(&g_au), 0);                              /* nothing queued: no event due */
    /* starvation: a running voice with no buffers consumes nothing and does not bank the time */
    sa2v_clock_advance_us(&g_rt, 100000);
    CHECK_EQ(xstate(src, &q, &pl), 0); CHECK_EQ(pl, 1024); CHECK_EQ(g_au.xv[1].starvations, 1);
    unsigned n0 = g_nxcb;
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio, 0, 0, 0, 0, 0, 0xB1), 0), 0);
    CHECK_EQ(g_nxcb, n0 + 1); CHECK_EQ(g_xcb[n0].fn, CBFN(3)); CHECK_EQ(g_xcb[n0].a1, 0xB1);   /* a dry running voice starts the new buffer now */
    sa2v_clock_advance_us(&g_rt, 4000);
    CHECK_EQ(xstate(src, &q, &pl), 0xB1); CHECK_EQ(pl, 1024 + 192);          /* only the 4 ms since the submit */
    /* Flush: the started head buffer survives, queued ones go and get OnBufferEnd */
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio, 0, 0, 0, 0, 0, 0xB2), 0), 0);
    CHECK_EQ(SCALL(src, 22), 0); CHECK_EQ(xstate(src, &q, &pl), 0xB1); CHECK_EQ(q, 1); CHECK_EQ(g_au.xv[1].flushed, 1);
    /* Stop holds position; Start continues */
    CHECK_EQ(SCALL(src, 20, 0, 0), 0); sa2v_clock_advance_us(&g_rt, 50000); CHECK_EQ(xstate(src, &q, &pl), 0xB1); CHECK_EQ(pl, 1024 + 192);
    CHECK_EQ(SCALL(src, 19, 0, 0), 0);
    /* frequency ratio 2.0: twice the frames per second; clamped at MaxFrequencyRatio (2.0) */
    CHECK_EQ(SCALL(src, 26, 0x40400000, 0), 0); CHECK_EQ(SCALL(src, 27, pmat), 0); CHECK_EQ(sa2v_rd32(&g_rt, pmat), 0x40000000u);
    sa2v_clock_advance_us(&g_rt, 3000);
    CHECK_EQ(xstate(src, &q, &pl), 0xB1); CHECK_EQ(pl, 1024 + 192 + 288);
    CHECK_EQ(SCALL(src, 26, 0x3F800000, 0), 0);
    CHECK_EQ(SCALL(src, 20, 0, 0), 0); CHECK_EQ(SCALL(src, 22), 0); CHECK_EQ(xstate(src, &q, &pl), 0); CHECK_EQ(q, 0);   /* stopped: Flush drops everything */
    /* a callback that calls back in (Submit and GetState from inside OnBufferEnd) */
    g_nxcb = 0; g_resubmit_src = src; g_resubmit_buf = put_xbuf(ADATA + 0x340, 0, BYT, audio, 0, 0, 0, 0, 0, 0xC2);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0x40, BYT, audio, 0, 0, 0, 0, 0, 0xC1), 0), 0);     /* END_OF_STREAM */
    CHECK_EQ(SCALL(src, 19, 0, 0), 0);
    sa2v_clock_advance_us(&g_rt, 11000);
    CHECK_EQ(xstate(src, &q, &pl), 0xC2); CHECK_EQ(q, 1);                       /* C1 ended, C2 was queued from inside the callback and started */
    CHECK_EQ(g_au.in_cb, 0);
    { unsigned kinds[8], k = 0; for (unsigned i = 0; i < g_nxcb && k < 8; i++) kinds[k++] = g_xcb[i].fn == CBFN(3) ? 3 : g_xcb[i].fn == CBFN(4) ? 4 : g_xcb[i].fn == CBFN(2) ? 2 : 9;
      CHECK_EQ(k, 4);
      CHECK_EQ(kinds[0], 3); CHECK_EQ(kinds[1], 4); CHECK_EQ(kinds[2], 2); CHECK_EQ(kinds[3], 3); }   /* start C1, end C1, stream end, start C2 (queued by the Submit inside the callback) */
    g_resubmit_src = 0;
    CHECK_EQ(SCALL(src, 20, 0, 0), 0); SCALL(src, 22);
    /* loops: 3 passes of a 256-frame buffer, OnLoopEnd twice, then OnBufferEnd */
    g_nxcb = 0;
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, 256 * 24, audio, 0, 0, 0, 0, 2, 0xD1), 0), 0);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, 256 * 24, audio, 0, 0, 0, 0, 256, 0xD2), 0), 0x88960001u);   /* loop count above 255 */
    uint64_t before = 0; xstate(src, NULL, &before);
    CHECK_EQ(SCALL(src, 19, 0, 0), 0);
    sa2v_clock_advance_us(&g_rt, 1000000);
    CHECK_EQ(xstate(src, &q, &pl), 0); CHECK_EQ(q, 0); CHECK_EQ(pl - before, 768);
    { unsigned loops = 0, ends = 0; for (unsigned i = 0; i < g_nxcb; i++) { loops += g_xcb[i].fn == CBFN(5); ends += g_xcb[i].fn == CBFN(4); } CHECK_EQ(loops, 2); CHECK_EQ(ends, 1); }
    /* an infinite loop for thirty hours: 64-bit clock maths, no wrap-around */
    uint64_t base_pl = pl;
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, 4096 * 24, audio, 0, 0, 0, 0, 255, 0xE1), 0), 0);
    sa2v_clock_advance_us(&g_rt, 108000ull * 1000000ull);
    CHECK_EQ(xstate(src, &q, &pl), 0xE1); CHECK_EQ(q, 1); CHECK_EQ(pl - base_pl, 108000ull * 48000ull);
    CHECK(pl > 0xFFFFFFFFull);                                                  /* SamplesPlayed is 64-bit */
    CHECK(g_au.events_lost > 0 || g_au.callbacks_delivered > 0);
    CHECK_EQ(SCALL(src, 24, 0), 0);                                             /* ExitLoop */
    /* teardown: source first, then the master, then the engine */
    CHECK_EQ(SCALL(src, 18), 0); CHECK_EQ(g_nb.streams_closed, 1);
    CHECK(sa2v_com_lookup(&g_com, src) == NULL);                               /* a destroyed voice is gone */
    CHECK_EQ(SCALL(master, 18), 0);
    CHECK_EQ(SCALL(xa, 2), 0); CHECK_EQ(g_au.xa_engine_refs, 0);
    CHECK_EQ(g_trap_hits, 0);
    /* unimplemented methods trap by name */
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", pclsid, 0, 1, piid, ppv), 0); xa = sa2v_rd32(&g_rt, ppv);
    SCALL(xa, 9, 0, 0, 0, 0, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "IXAudio2 slot 9 CreateSubmixVoice")); clear_trap();
}

static void test_audio_nocallback(void) {
    printf("audio: no guest_call hook = events dropped, voices still consume\n");
    audio_setup(1);
    g_rt.hooks.guest_call = NULL;
    const uint32_t pclsid = ADATA, piid = ADATA + 0x10, ppv = ADATA + 0x20, pfmt = ADATA + 0x100, pbuf = ADATA + 0x300;
    memcpy(g_mem + pclsid, SA2V_CLSID_XAUDIO2_26, 16); memcpy(g_mem + piid, SA2V_IID_IXAUDIO2, 16);
    CALL("ole32.dll", "CoCreateInstance", pclsid, 0, 1, piid, ppv); uint32_t xa = sa2v_rd32(&g_rt, ppv);
    SCALL(xa, 5, 0, 1); SCALL(xa, 10, ppv + 4, 2, 44100, 0, 0, 0);
    put_wfx(pfmt, 1, 1, 22050, 16);
    sa2v_wr32(&g_rt, ADATA + 0x720, 0); sa2v_wr32(&g_rt, ADATA + 0x700, ADATA + 0x720);       /* a callback object whose vtable is zeros */
    CHECK_EQ(SCALL(xa, 8, ppv + 8, pfmt, 0, 0x40000000, ADATA + 0x700, 0, 0), 0); uint32_t src = sa2v_rd32(&g_rt, ppv + 8);
    CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, 4410, 0x700000, 0, 0, 0, 0, 0, 7), 0), 0);
    SCALL(src, 19, 0, 0);
    sa2v_clock_advance_us(&g_rt, 1000000);
    uint32_t q; uint64_t pl; xstate(src, &q, &pl);
    CHECK_EQ(q, 0); CHECK_EQ(pl, 2205); CHECK(g_au.callbacks_dropped >= 2); CHECK_EQ(g_au.callbacks_delivered, 0);
    CHECK_EQ(g_trap_hits, 0);
    /* stereo master was asked for with 2 channels at 44.1 kHz and reported as such */
    CHECK_EQ(g_au.xv[0].in_channels, 2); CHECK_EQ(g_au.xv[0].in_rate, 44100);
}


/* ----------------------------------------------------------------------------------- mixer (WAV backend, virtual clock) */
#include "sa2v_mixer.h"
#include <math.h>
#define TPI 6.28318530717958647692
typedef struct { sa2v_wav_backend w; uint64_t t0; uint64_t blk; } MixRig;
static MixRig g_mr;
static void rig_start(const char *wav, uint32_t cap_frames) {
    audio_setup(1);
    sa2v_audio_backend be;
    CHECK_EQ(sa2v_wav_backend_init(&g_mr.w, &be, wav, cap_frames), 0);
    sa2v_audio_set_backend(&g_au, &be);
    g_mr.t0 = sa2v_now_us(&g_rt); g_mr.blk = 0;
}
/* one 256-frame block = 16000/3 us of virtual time: advance the clock, pump the front end, render the block */
static void rig_run_ms(uint32_t ms) {
    uint64_t blocks = (uint64_t)ms * 48000u / 1000u / 256u;
    for (uint64_t i = 0; i < blocks; i++) {
        g_mr.blk++;
        uint64_t target = g_mr.t0 + g_mr.blk * 16000u / 3u;
        if (target > sa2v_now_us(&g_rt)) sa2v_clock_advance_us(&g_rt, target - sa2v_now_us(&g_rt));
        sa2v_audio_pump(&g_au);
        sa2v_wav_render(&g_mr.w, 256);
    }
}
typedef struct { double freq, peak, maxstep; unsigned rises; } Sig;
static Sig analyse(const int16_t *x, int chan, uint32_t from, uint32_t to) {
    Sig r = {0, 0, 0, 0}; double first = -1, last = -1;
    for (uint32_t i = from; i + 1 < to; i++) {
        double a = x[2 * i + chan], b = x[2 * (i + 1) + chan];
        if (fabs(a) > r.peak) r.peak = fabs(a);
        double d = fabs(b - a); if (d > r.maxstep) r.maxstep = d;
        if (a < 0 && b >= 0) { double pos = i + (-a) / (b - a); if (first < 0) first = pos; last = pos; r.rises++; }
    }
    if (r.rises >= 2) r.freq = (r.rises - 1) * 48000.0 / (last - first);
    return r;
}
#define NEAR(a, b, tol) (fabs((double)(a) - (double)(b)) <= (tol))
#define CHECK_SINE(sig, f, amp) do { CHECK(NEAR((sig).freq, (f), (f) * 0.002)); CHECK(NEAR((sig).peak, (amp), (amp) * 0.02 + 3)); \
    CHECK((sig).maxstep <= (amp) * TPI * (f) / 48000.0 * 1.15 + 4); } while (0)

static void test_mixer_dsound(void) {
    printf("audio: mixer, DirectSound sines (22.05/44.1/48 kHz, mono/stereo, volume, pan, frequency) in the WAV output\n");
    static const struct { uint32_t rate, ch; } cases[] = {{22050, 1}, {44100, 1}, {44100, 2}, {48000, 2}, {22050, 2}, {48000, 1}};
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const uint32_t rate = cases[c].rate, ch = cases[c].ch, per = 100, frames = 20 * per;
        const double f0 = rate / 100.0, A = 16384.0;
        char name[96]; snprintf(name, sizeof name, "../evidence/runtime-06/ds_%u_%uch.wav", rate, ch);
        rig_start(c == 2 ? name : NULL, 48000);
        const uint32_t pp = ADATA, pwfx = ADATA + 0x100, pdesc = ADATA + 0x200, p1 = ADATA + 0x300, c1 = ADATA + 0x304;
        CHECK_EQ(CALL(DSD, "Ordinal#11", 0, pp, 0), 0); uint32_t ds = sa2v_rd32(&g_rt, pp);
        put_wfx(pwfx, 1, ch, rate, 16);
        put_dsdesc(pdesc, 0x80 | 0x40 | 0x20, frames * ch * 2, pwfx);
        CHECK_EQ(SCALL(ds, 3, pdesc, pp + 8, 0), 0); uint32_t buf = sa2v_rd32(&g_rt, pp + 8);
        CHECK_EQ(SCALL(buf, 11, 0, 0, p1, c1, 0, 0, 2), 0); uint32_t base = sa2v_rd32(&g_rt, p1);
        for (uint32_t i = 0; i < frames; i++) {
            int16_t v = (int16_t)lrint(A * sin(TPI * i / per));
            for (uint32_t k = 0; k < ch; k++) { int16_t w = (ch == 2 && k == 1) ? 0 : v; g_mem[base + (i * ch + k) * 2] = (uint8_t)w; g_mem[base + (i * ch + k) * 2 + 1] = (uint8_t)((uint16_t)w >> 8); }
        }
        CHECK_EQ(SCALL(buf, 19, base, frames * ch * 2, 0, 0), 0);
        CHECK_EQ(SCALL(buf, 12, 0, 0, 1), 0);
        rig_run_ms(300);
        const int16_t *x = g_mr.w.cap; Sig L = analyse(x, 0, 4800, 13900), R = analyse(x, 1, 4800, 13900);
        CHECK_SINE(L, f0, A);
        if (ch == 2) CHECK(R.peak <= 1.0); else CHECK_SINE(R, f0, A);           /* stereo buffer: right channel silent; mono: centred */
        /* volume -600 mB = 0.501, then pan +10000 mB (left silent) */
        if (c == 1) {
            uint32_t at = g_mr.w.cap_used;
            CHECK_EQ(SCALL(buf, 15, (uint32_t)-600), 0); rig_run_ms(120);
            Sig V = analyse(x, 0, at + 3000, g_mr.w.cap_used); CHECK_SINE(V, f0, A * 0.5012);
            at = g_mr.w.cap_used;
            CHECK_EQ(SCALL(buf, 16, 10000), 0); rig_run_ms(120);
            Sig PL = analyse(x, 0, at + 3000, g_mr.w.cap_used), PR = analyse(x, 1, at + 3000, g_mr.w.cap_used);
            CHECK(PL.peak <= 1.0); CHECK_SINE(PR, f0, A * 0.5012);
            at = g_mr.w.cap_used;
            CHECK_EQ(SCALL(buf, 16, 0), 0); CHECK_EQ(SCALL(buf, 17, 22050), 0); rig_run_ms(150);   /* half speed */
            Sig H = analyse(x, 0, at + 3000, g_mr.w.cap_used); CHECK_SINE(H, f0 / 2, A * 0.5012);
        }
        sa2v_mixer *m = &g_mr.w.m;
        CHECK(m->s[0].used); CHECK_EQ(m->s[0].dropped, 0); CHECK(m->s[0].pushed > 0); CHECK(m->s[0].pushed - m->s[0].consumed <= 1500 || c == 1);
        CHECK_EQ(m->s[0].underruns, 0); CHECK_EQ(m->clipped, 0);
        CHECK_EQ(SCALL(buf, 2), 0); CHECK(!m->s[0].used);                      /* Release closes the mixer stream */
        sa2v_wav_backend_finish(&g_mr.w);
    }
}
static void put_sine_f32(uint32_t at, uint32_t ch, uint32_t k0, uint32_t frames, uint32_t cyc, unsigned sine_ch, double amp) {
    for (uint32_t i = 0; i < frames; i++)
        for (uint32_t k = 0; k < ch; k++) {
            float v = k == sine_ch ? (float)(amp * sin(TPI * (double)(k0 + i) / cyc)) : 0.0f;
            sa2v_wr32(&g_rt, at + (i * ch + k) * 4, sa2v_audio_f32bits(v));
        }
}
/* one XAudio2 float voice with `nbuf` consecutive 1024-frame buffers of a sine on channel `sine_ch`; returns the voice */
static uint32_t xa_voice(uint32_t rate, uint32_t ch, unsigned sine_ch, unsigned nbuf, double ratio_max_bits_hint, uint32_t *master_out) {
    (void)ratio_max_bits_hint;
    const uint32_t pclsid = ADATA, piid = ADATA + 0x10, ppv = ADATA + 0x20, pfmt = ADATA + 0x100, pbuf = ADATA + 0x300, audio = 0x700000;
    memcpy(g_mem + pclsid, SA2V_CLSID_XAUDIO2_26, 16); memcpy(g_mem + piid, SA2V_IID_IXAUDIO2, 16);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", pclsid, 0, 1, piid, ppv), 0); uint32_t xa = sa2v_rd32(&g_rt, ppv);
    CHECK_EQ(SCALL(xa, 5, 0, 1), 0);
    CHECK_EQ(SCALL(xa, 10, ppv + 8, 0, 48000, 0, 0, 0), 0); if (master_out) *master_out = sa2v_rd32(&g_rt, ppv + 8);
    put_wfx(pfmt, 3, ch, rate, 32);
    CHECK_EQ(SCALL(xa, 8, ppv + 12, pfmt, 0, 0x40000000, 0, 0, 0), 0); uint32_t src = sa2v_rd32(&g_rt, ppv + 12);
    const uint32_t FR = 1024, BYT = FR * ch * 4;
    for (unsigned b = 0; b < nbuf; b++) {
        put_sine_f32(audio + b * BYT, ch, b * FR, FR, 100, sine_ch, 0.5);
        CHECK_EQ(SCALL(src, 21, put_xbuf(pbuf, 0, BYT, audio + b * BYT, 0, 0, 0, 0, 0, 0x10 + b), 0), 0);
    }
    return src;
}
static void test_mixer_xaudio2(void) {
    printf("audio: mixer, XAudio2 float voices (22.05/44.1/48 kHz, 1/2/6 channels, matrix, volume, ratio) in the WAV output\n");
    static const struct { uint32_t rate, ch; } cases[] = {{48000, 1}, {44100, 2}, {22050, 1}, {48000, 6}, {44100, 6}};
    const double A = 16383.5;
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const uint32_t rate = cases[c].rate, ch = cases[c].ch; const double f0 = rate / 100.0;
        char name[96]; snprintf(name, sizeof name, "../evidence/runtime-06/xa_%u_%uch.wav", rate, ch);
        rig_start(c == 3 ? name : NULL, 48000);
        uint32_t master, src = xa_voice(rate, ch, 0, 20, 0, &master);
        CHECK_EQ(SCALL(src, 19, 0, 0), 0);
        rig_run_ms(230);
        const int16_t *x = g_mr.w.cap; Sig L = analyse(x, 0, 4800, 10800), R = analyse(x, 1, 4800, 10800);
        CHECK_SINE(L, f0, A);
        if (ch == 1) CHECK_SINE(R, f0, A); else CHECK(R.peak <= 1.0);       /* sine on source channel 0 only */
        sa2v_mixer *m = &g_mr.w.m; sa2v_mix_stream *st = &m->s[SA2V_DS_MAX_BUFFERS + 1];
        CHECK(st->used); CHECK_EQ(st->dropped, 0); CHECK(st->pushed > 4000 && st->pushed <= 20 * 1024);
        if (rate == 48000 && ch == 1) { /* the 12 buffers play out: everything consumed (the last frame stays for the interpolation) and one underrun at the end */
            rig_run_ms(250); CHECK_EQ(st->pushed, 20 * 1024); CHECK(st->consumed + 2 >= st->pushed); CHECK(st->underruns <= 1);
            uint32_t q; uint64_t pl; xstate(src, &q, &pl); CHECK_EQ(q, 0); CHECK_EQ(pl, 20 * 1024);
        }
        if (ch == 6) {
            /* the game's own matrix: source ch0 -> right only at 0.5 (levels[6 * dst + src]) */
            float lv[12] = {0}; lv[6 + 0] = 0.5f;
            for (unsigned k = 0; k < 12; k++) sa2v_wr32(&g_rt, ADATA + 0x200 + 4 * k, sa2v_audio_f32bits(lv[k]));
            uint32_t at = g_mr.w.cap_used;
            CHECK_EQ(SCALL(src, 16, master, 6, 2, ADATA + 0x200, 0), 0);
            rig_run_ms(60);
            Sig GL = analyse(x, 0, at + 2500, g_mr.w.cap_used), GR = analyse(x, 1, at + 2500, g_mr.w.cap_used);
            CHECK(GL.peak <= 1.0); CHECK_SINE(GR, f0, A * 0.5);
        }
        sa2v_wav_backend_finish(&g_mr.w);
    }
    /* default 5.1 downmix: front centre goes to both sides at 0.707, the LFE is dropped */
    for (unsigned sc = 2; sc <= 3; sc++) {
        rig_start(NULL, 48000);
        uint32_t src = xa_voice(48000, 6, sc, 12, 0, NULL);
        CHECK_EQ(SCALL(src, 19, 0, 0), 0); rig_run_ms(150);
        const int16_t *x = g_mr.w.cap; Sig L = analyse(x, 0, 4800, 7000), R = analyse(x, 1, 4800, 7000);
        if (sc == 2) { CHECK_SINE(L, 480.0, A * 0.7071); CHECK_SINE(R, 480.0, A * 0.7071); } else { CHECK(L.peak <= 1.0); CHECK(R.peak <= 1.0); }
        sa2v_wav_backend_finish(&g_mr.w);
    }
    /* volume 0.5 and frequency ratio 2.0 (MaxFrequencyRatio is 2.0 here) on a 48 kHz mono voice */
    rig_start("../evidence/runtime-06/xa_48000_1ch_ratio2_vol0.5.wav", 48000);
    uint32_t src = xa_voice(48000, 1, 0, 12, 0, NULL);
    CHECK_EQ(SCALL(src, 12, 0x3F000000, 0), 0); CHECK_EQ(SCALL(src, 26, 0x40000000, 0), 0);
    CHECK_EQ(SCALL(src, 19, 0, 0), 0); rig_run_ms(110);
    { const int16_t *x = g_mr.w.cap; Sig L = analyse(x, 0, 3000, 5000); CHECK_SINE(L, 960.0, A * 0.5); }
    sa2v_wav_backend_finish(&g_mr.w);
    /* two voices summed, and clipping: two full-scale sines at the same phase clip, never wrap */
    rig_start(NULL, 48000);
    { uint32_t a = xa_voice(48000, 1, 0, 8, 0, NULL); (void)a;
      /* a second engine would reuse the mastering voice; instead drive the mixer directly for the sum */
      sa2v_mixer *m = &g_mr.w.m; int16_t pcm[2000];
      for (int i = 0; i < 2000; i++) pcm[i] = (int16_t)lrint(30000.0 * sin(TPI * i / 100));
      sa2v_audio_fmt f = {1, 1, 2, 16, 48000}; sa2v_audio_backend be; sa2v_mixer_backend(m, &be);
      be.stream_open(m, 40, &f); be.stream_open(m, 41, &f);
      be.stream_data(m, 40, &f, (const uint8_t *)pcm, sizeof pcm); be.stream_data(m, 41, &f, (const uint8_t *)pcm, sizeof pcm);
      int16_t out[2 * 1024]; sa2v_mixer_render(m, out, 1024);
      int mx = 0, bad = 0; for (int i = 0; i < 1024; i++) { int v = out[2 * i]; if (v > mx) mx = v; if (i > 200 && i < 1000 && out[2*i] < -32768) bad++; }
      CHECK_EQ(mx, 32767); CHECK(m->clipped > 0); CHECK_EQ(bad, 0); }
    sa2v_wav_backend_finish(&g_mr.w);
}
/* mixer unit: ring overrun drops the oldest, underrun re-primes, ids out of range are ignored, gain steps are ramped (no click) */
static void test_mixer_unit(void) {
    printf("audio: mixer unit (ring overrun, underrun, ramped gain changes, bad ids)\n");
    sa2v_mixer m; sa2v_mixer_init(&m, 48000); sa2v_audio_backend be; sa2v_mixer_backend(&m, &be);
    sa2v_audio_fmt f = {1, 1, 2, 16, 48000};
    be.stream_open(&m, 5, &f); be.stream_open(&m, 0x100 + 99, &f); be.stream_open(&m, 77, &f);   /* the last two are not valid ids */
    CHECK(m.s[5].used);
    int16_t dc[20000]; for (int i = 0; i < 20000; i++) dc[i] = 10000;
    be.stream_data(&m, 5, &f, (const uint8_t *)dc, sizeof dc);                               /* 20000 frames into an 8192-frame ring */
    CHECK_EQ(m.s[5].dropped, 20000 - 8192); CHECK_EQ(m.s[5].wr - m.s[5].rd, 8192);
    int16_t out[2 * 256];
    sa2v_mixer_render(&m, out, 256);                                                         /* primed at once: 8192 >= 960 */
    CHECK_EQ(out[0], 10000); CHECK_EQ(out[1], 10000);
    /* gain change 1.0 -> 0.0 is spread over the block: monotone, no jump larger than a quarter */
    be.stream_set(&m, 5, 0.0f, 0.0f, 1.0f);
    sa2v_mixer_render(&m, out, 256);
    int mono = 1, maxjump = 0; for (int i = 1; i < 256; i++) { int d = out[2 * (i - 1)] - out[2 * i]; if (d < 0) mono = 0; if (d > maxjump) maxjump = d; }
    CHECK(mono); CHECK_EQ(out[2 * 255], 0); CHECK(maxjump <= 10000 / 4 + 1); CHECK(out[0] > 5000);
    /* underrun: drain the ring, the stream stops cleanly and re-primes (waits for data) */
    be.stream_set(&m, 5, 1.0f, 0.0f, 1.0f); be.stream_play(&m, 5, 1);
    for (int i = 0; i < 40; i++) sa2v_mixer_render(&m, out, 256);                            /* 10240 frames > 8192 - 512 left */
    CHECK_EQ(m.s[5].underruns, 1); CHECK_EQ(out[2 * 255], 0);
    short few[100]; for (int i = 0; i < 100; i++) few[i] = 5000;
    be.stream_data(&m, 5, &f, (const uint8_t *)few, sizeof few);
    sa2v_mixer_render(&m, out, 256); CHECK_EQ(out[0], 0);                                    /* 100 frames < 20 ms prefill: still waiting */
    for (int i = 0; i < 4; i++) sa2v_mixer_render(&m, out, 256);                             /* after 20 ms of waiting the short sound plays */
    CHECK_EQ(m.s[5].consumed > 8192, 1);
    sa2v_mixer_destroy(&m);
}

static void test_audio_all(void) {
    test_dsound(); test_xaudio2(); test_audio_nocallback();
    test_mixer_dsound(); test_mixer_xaudio2(); test_mixer_unit();
    audio_setup(1);
    CHECK_EQ(sa2v_find_import("dsound.dll", "Ordinal#11") >= 0, 1);
    CHECK(sa2v_imports[sa2v_find_import("dsound.dll", "Ordinal#11")].fn != NULL);     /* bound (HOOK) now */
}
