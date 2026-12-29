#!/usr/bin/env python3
"""Print r0-r12/sp/lr/pc/cpsr of the sa2v_main thread (and the others) from a Vita .psp2dmp (gzip'd ELF core), and the
nearest symbol of the game ELF. Usage: crashregs.py DUMP.psp2dmp [game.elf]. (Layout found by inspection, UNVERIFIED for
other cases: THREAD_REG_INFO holds 0x178-byte records: size, uid, then r0..r12, sp, lr, pc, cpsr from word 2.)"""
import gzip, struct, subprocess, sys
d = gzip.open(sys.argv[1]).read()
elf = sys.argv[2] if len(sys.argv) > 2 else "build/sa2v-vita/cmake/sa2v_game"
i = d.find(b'THREAD_REG_INFO')
# thread names: THREAD_INFO records of 0xc8 bytes: size, uid, name[32] (words 2..)
names = {}
t = d.find(b'THREAD_INFO')
for k in range(t, t + 0x1000, 4):
    s, u = struct.unpack_from('<II', d, k)
    if s == 0xc8 and (u >> 16) in (0x4001, 0x4003, 0x4004):
        names[u] = d[k + 8:k + 40].split(b'\0')[0].decode('latin1')
for k in range(i, i + 0x2000, 4):
    s, u = struct.unpack_from('<II', d, k)
    if s == 0x178 and u in names:
        w = struct.unpack_from('<%dI' % (0x178 // 4), d, k)
        r = w[2:19]
        names_r = ['r%d' % n for n in range(13)] + ['sp', 'lr', 'pc', 'cpsr']
        print('%-14s uid %08x ' % (names[u], u) + ' '.join('%s=%08x' % (a, b) for a, b in zip(names_r, r)))
        for a, b in zip(names_r, r):
            if a in ('pc', 'lr') and 0x81000000 <= (b & ~1) < 0x811e0000:
                out = subprocess.run(['/usr/local/vitasdk/bin/arm-vita-eabi-addr2line', '-f', '-e', elf, hex(b & ~1)], capture_output=True, text=True).stdout.split('\n')[0]
                print('    %s -> %s' % (a, out))
