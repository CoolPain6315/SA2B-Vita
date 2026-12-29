/* test_padring.c: host tests of runtime/input/sa2v_padring.c. cc -O2 -pthread -Iruntime/input -o build/test_padring runtime/tests/test_padring.c runtime/input/sa2v_padring.c (TSan: -fsanitize=thread).
 * T1 order and cursor, T2 newest-N window with skipped count, T3 lapped producer, T4 two threads: every sample the consumer returns is intact (ts, buttons, axes consistent) and strictly increasing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include "sa2v_padring.h"
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static sa2v_ctrl_s mk(uint64_t ts) { sa2v_ctrl_s s; s.ts = ts; s.buttons = (uint32_t)(ts * 7u); s.lx = (uint8_t)ts; s.ly = (uint8_t)(ts + 1); s.rx = (uint8_t)(ts + 2); s.ry = (uint8_t)(ts + 3); return s; }
static int ok(const sa2v_ctrl_s *s) { return s->buttons == (uint32_t)(s->ts * 7u) && s->lx == (uint8_t)s->ts && s->ly == (uint8_t)(s->ts + 1) && s->rx == (uint8_t)(s->ts + 2) && s->ry == (uint8_t)(s->ts + 3); }
static sa2v_padring R;
static int stop;
static void *prod(void *a) { (void)a; for (uint64_t t = 1; !__atomic_load_n(&stop, __ATOMIC_RELAXED); t++) { sa2v_ctrl_s s = mk(t); sa2v_padring_push(&R, &s); if ((t & 0x3FF) == 0) usleep(50); } return NULL; }
int main(void) {
    sa2v_ctrl_s o[SA2V_PADRING_N + 8]; uint32_t cur = 0, sk = 0; sa2v_padring_init(&R);
    for (uint64_t t = 1; t <= 5; t++) { sa2v_ctrl_s s = mk(t); sa2v_padring_push(&R, &s); }
    unsigned n = sa2v_padring_read(&R, &cur, o, 16, &sk);
    CHECK(n == 5 && o[0].ts == 1 && o[4].ts == 5 && sk == 0, "T1 order n=%u", n);
    CHECK(sa2v_padring_read(&R, &cur, o, 16, &sk) == 0, "T1 nothing new");
    for (uint64_t t = 6; t <= 30; t++) { sa2v_ctrl_s s = mk(t); sa2v_padring_push(&R, &s); }
    n = sa2v_padring_read(&R, &cur, o, 16, &sk);
    CHECK(n == 16 && o[0].ts == 15 && o[15].ts == 30 && sk == 9, "T2 window n=%u first=%llu skipped=%u", n, (unsigned long long)o[0].ts, sk);
    for (uint64_t t = 31; t <= 200; t++) { sa2v_ctrl_s s = mk(t); sa2v_padring_push(&R, &s); }
    sk = 0; n = sa2v_padring_read(&R, &cur, o, 16, &sk);
    CHECK(n == 16 && o[15].ts == 200 && sk == 170 - 16, "T3 lapped n=%u skipped=%u", n, sk);
    sa2v_padring_init(&R); cur = 0; __atomic_store_n(&stop, 0, __ATOMIC_RELAXED);
    pthread_t th; pthread_create(&th, NULL, prod, NULL);
    uint64_t last = 0; unsigned long reads = 0, got = 0; sk = 0;
    for (int i = 0; i < 400000; i++) {
        n = sa2v_padring_read(&R, &cur, o, 16, &sk); reads++;
        for (unsigned k = 0; k < n; k++) { CHECK(ok(&o[k]), "T4 torn sample ts=%llu", (unsigned long long)o[k].ts); CHECK(o[k].ts > last, "T4 order %llu after %llu", (unsigned long long)o[k].ts, (unsigned long long)last); last = o[k].ts; got++; }
    }
    __atomic_store_n(&stop, 1, __ATOMIC_RELAXED); pthread_join(th, NULL);
    printf("T4: %lu reads, %lu samples, last ts %llu, skipped %u\n", reads, got, (unsigned long long)last, sk);
    printf("test_padring: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
