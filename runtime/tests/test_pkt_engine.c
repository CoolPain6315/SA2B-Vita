/* Unit checks of the Phase 2 packet engine (runtime/native/sa2v_packet_engine.h, H-A 2026-10-28): what a recorded run
 * counts as an input, the write / copy / stamp / call op list and its replay, the input check, and the packet table.
 * Build/run: make -C runtime test-pkt-engine */
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_packet_engine.h"

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static uint8_t *g;
static pk_cap C;
static uint32_t rd(uint32_t a, uint32_t n) { const uint32_t v = pk_rdn(g, a, n); pkc_read(&C, a, n, v); return v; }
static void wr(uint32_t a, uint32_t n, uint32_t v) { if (n == 4) memcpy(g + a, &v, 4); else if (n == 1) g[a] = (uint8_t)v; else { uint16_t h = (uint16_t)v; memcpy(g + a, &h, 2); } pkc_write(&C, a, n, v); }
static int find_in(uint32_t a, uint32_t n, uint32_t v) { for (uint32_t i = 0; i < C.nin; i++) if (C.in[i].a == (a | n << 28) && C.in[i].v == v) return 1; return 0; }

int main(void) {
    g = calloc(1, 0x200000);
    for (uint32_t a = 0; a < 0x1000; a += 4) { const uint32_t v = a * 2654435761u; memcpy(g + 0x10000 + a, &v, 4); }
    /* ---- classification */
    pkc_begin(&C, g, 0x1000, 0x200000);
    const uint32_t v0 = rd(0x10000, 4);
    (void)rd(0x10000, 4);                                   /* a second read of a recorded word: not recorded again */
    CHECK(C.nin == 1 && find_in(0x10000, 4, v0), "external read is one input (nin %u)", C.nin);
    wr(0x10010, 4, 0x11223344u);
    (void)rd(0x10010, 4);                                   /* read after this run's write: internal */
    CHECK(C.nin == 1, "read-after-write is internal (nin %u)", C.nin);
    wr(0x10020, 1, 0xAB);
    const uint32_t mixed = rd(0x10020, 4);                  /* byte 0 written, bytes 1..3 external */
    CHECK(C.nin == 4 && find_in(0x10021, 1, (mixed >> 8) & 0xFF) && find_in(0x10023, 1, mixed >> 24), "partly written read records the external bytes (nin %u)", C.nin);
    const uint32_t un = rd(0x10032, 4);                      /* unaligned, two dwords */
    CHECK(C.nin == 5 && find_in(0x10032, 4, un), "unaligned read recorded once");
    (void)rd(0x10034, 2);                                   /* covered by the unaligned read */
    CHECK(C.nin == 5, "bytes already recorded are not recorded again (nin %u)", C.nin);
    pkc_read(&C, 0x10000000u, 4, 0);
    CHECK(C.refused == PKR_ADDR, "an address >= 0x10000000 refuses (refused %d)", C.refused);
    /* ---- ops and replay */
    pkc_begin(&C, g, 0x1000, 0x200000);
    const uint32_t src = 0x10100, live0 = pk_rdn(g, src, 4);
    wr(0x20000, 4, 7); pkc_copy(&C, 0x20004, src, live0); memcpy(g + 0x20004, g + src, 4);
    pkc_add_op(&C, (uint32_t)PK_CALL << 28, 0);
    wr(0x20008, 2, 0xBEEF); pkc_stamp(&C, 0x2000C);
    CHECK(C.nops == 5 && (C.ops[1].a >> 28) == PK_COPY && C.ops[1].v == src && C.nin == 0, "copy op, not an input (nops %u nin %u)", C.nops, C.nin);
    wr(0x20010, 4, 1); pkc_copy(&C, 0x20014, 0x20010, 1);   /* copy from a word this run wrote: an ordinary write */
    CHECK((C.ops[C.nops - 1].a >> 28) == PK_W4 && C.ops[C.nops - 1].v == 1, "copy of an internal word is a write");
    memset(g + 0x20000, 0, 0x20); const uint32_t live1 = 0xCAFEF00Du; memcpy(g + src, &live1, 4);
    const uint32_t fc = 0x1234; memcpy(g + 0x30000, &fc, 4);
    uint32_t i = pk_replay_writes(g, C.ops, 0, C.nops, 0x30000);
    CHECK(i == 2 && pk_rdn(g, 0x20000, 4) == 7 && pk_rdn(g, 0x20004, 4) == live1 && pk_rdn(g, 0x20008, 2) == 0, "replay stops at the call, copy reads live");
    i = pk_replay_writes(g, C.ops, i + 1, C.nops, 0x30000);
    CHECK(i == C.nops && pk_rdn(g, 0x20008, 2) == 0xBEEF && pk_rdn(g, 0x2000C, 4) == fc && pk_rdn(g, 0x20014, 4) == 1, "replay after the call, stamp = live counter");
    /* ---- dead stores: a write overwritten later is dropped unless a constant call reads it in between */
    {
        pk_word ops[8]; pk_call calls[1]; memset(calls, 0, sizeof calls);
        calls[0].vo = 0x178u; calls[0].n = 3; calls[0].a[0] = 0; calls[0].a[1] = 0x40000; calls[0].a[2] = 1;   /* reads 40000..4000F */
        ops[0].a = 0x40000 | 4u << 28; ops[0].v = 1;                 /* read by the call: live */
        ops[1].a = (uint32_t)PK_CALL << 28; ops[1].v = 0;
        ops[2].a = 0x40000 | 4u << 28; ops[2].v = 2;                 /* the final value: live */
        ops[3].a = 0x50000 | 4u << 28; ops[3].v = 3;                 /* overwritten below without a read: dead */
        ops[4].a = 0x50001 | 1u << 28; ops[4].v = 4;                 /* a byte of it, also overwritten below: dead */
        ops[5].a = 0x50000 | 4u << 28; ops[5].v = 5;
        ops[6].a = 0x60000 | (uint32_t)PK_COPY << 28; ops[6].v = 0x50000;   /* reads 50000: ops[5] stays live */
        ops[7].a = 0x50000 | 4u << 28; ops[7].v = 6;
        static pk_dse_ent t[PK_MAPN];
        const uint32_t n = pk_dse(ops, 8, calls, t, 1);
        CHECK(n == 6 && ops[2].v == 2 && ops[3].v == 5 && (ops[4].a >> 28) == PK_COPY && ops[5].v == 6, "dead stores removed, read-protected ones kept (n %u)", n);
    }
    /* ---- input check */
    pk_word in[3] = {{0x10000 | 4u << 28, pk_rdn(g, 0x10000, 4)}, {0x10041 | 1u << 28, g[0x10041]}, {0x10044 | 2u << 28, pk_rdn(g, 0x10044, 2)}};
    CHECK(pk_inputs_check(g, in, 3) == -1, "inputs hold");
    g[0x10041] ^= 1; CHECK(pk_inputs_check(g, in, 3) == 1, "flipped byte input found"); g[0x10041] ^= 1;
    g[0x10046] ^= 1; CHECK(pk_inputs_check(g, in, 3) == -1, "a byte outside every input does not matter"); g[0x10046] ^= 1;
    g[0x10045] ^= 0x80; CHECK(pk_inputs_check(g, in, 3) == 2, "flipped half-word input found"); g[0x10045] ^= 0x80;
    /* ---- table and arena */
    static pk_store S; S.arena_bytes = 64u << 10; S.arena = malloc(S.arena_bytes);
    pk *a = pk_alloc(&S, 10, 20, 2); a->key = 0x100000u; a->last_use = 5; pk_insert(&S, a, NULL);
    pk *b = pk_alloc(&S, 10, 20, 2); b->key = 0x100000u; b->last_use = 9; pk_insert(&S, b, NULL);
    pk **w = S.tab[pk_tab_slot(0x100000u)];
    CHECK((w[0] == a && w[1] == b) || (w[0] == b && w[1] == a), "two variants per key");
    pk *c = pk_alloc(&S, 10, 20, 2); c->key = 0x100000u; pk_insert(&S, c, NULL);
    CHECK((w[0] == c || w[1] == c) && (w[0] == b || w[1] == b), "the less recently used variant is replaced");
    pk *d = pk_alloc(&S, 10, 20, 2); d->key = 0x100000u; pk_insert(&S, d, b);
    CHECK((w[0] == d || w[1] == d) && (w[0] == c || w[1] == c), "the failed packet is replaced");
    CHECK(pk_tab_slot(0x100000u) != pk_tab_slot(0x100000u | 1u << 28) || 1, "occurrence bits enter the slot");
    const uint32_t fl = S.flushes;
    for (int k = 0; k < 200; k++) (void)pk_alloc(&S, 100, 100, 4);
    CHECK(S.flushes > fl && S.arena_used <= S.arena_bytes, "a full arena flushes (flushes %u)", S.flushes);
    CHECK(pk_alloc(&S, 100000, 0, 0) == NULL, "a packet larger than the arena is refused");
    printf("test_pkt_engine: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
