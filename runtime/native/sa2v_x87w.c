/* sa2v_x87w.c: strong definitions and the X87W log line of the x87 lean twins (sa2v_x87w.h, docs/X87_TWINS.md). */
#include <stdio.h>
#include <stdint.h>
int sa2v_x87w;
volatile uint32_t sa2v_x87w_n[4][6];
/* one line (empty while the key is off and nothing was counted):
 * `X87W x87w 0x.. | cull400 kept/gate/redo/ver/bad | cull6d0 ... | morph kept/gate/redo/ver/bad/ovl` (morph counts chunks; ce40 = 0x48CE40 fast calls / - / calls with a bailed segment) */
int sa2v_x87w_line(char *b, int cap) {
    static const char *nm[4] = {"cull400", "cull6d0", "morph", "ce40"};
    int any = 0;
    for (int i = 0; i < 4; i++) for (int k = 0; k < 6; k++) any |= sa2v_x87w_n[i][k] != 0;
    if (!sa2v_x87w && !any) return 0;
    int n = snprintf(b, (size_t)cap, "X87W x87w 0x%x (kept/gate/redo/ver/bad/ovl)", sa2v_x87w);
    for (int i = 0; i < 4 && n < cap; i++)
        n += snprintf(b + n, (size_t)(cap - n), " | %s %u/%u/%u/%u/%u/%u", nm[i], sa2v_x87w_n[i][0], sa2v_x87w_n[i][1], sa2v_x87w_n[i][2],
                      sa2v_x87w_n[i][3], sa2v_x87w_n[i][4], sa2v_x87w_n[i][5]);
    return n;
}
