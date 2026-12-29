#!/usr/bin/env python3
"""triage.py NEPROF_TOP40.txt [N]: for each NEPROF row, is the function already native (a runtime/native file defines sub_VA / body_VA / names it
in a registry), its listing size, jump tables and distinct callees (x86c fitness). Reads the unpacked exe (objdump), never writes."""
import re, subprocess, sys, glob, os
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
X = os.path.join(ROOT, 'game-files/steam/sonic2app.exe.unpacked.exe')
src = {p: open(p, errors='replace').read() for p in glob.glob(os.path.join(ROOT, 'runtime/native/*.c')) + glob.glob(os.path.join(ROOT, 'runtime/native/*.inc'))}
def native(va):
    hits = []
    for p, s in src.items():
        if re.search(r'void \*sub_%s\(void \*state|body_%s\(|\.va = 0x%s\b|0x%sU?\b.*NE_SLOT' % (va, va, va.upper(), va.upper()), s, re.I): hits.append(os.path.basename(p))
    return ','.join(sorted(set(hits))) or '-'
def listing(va):
    a = int(va, 16)
    out = subprocess.run(['objdump', '-d', '--x86-asm-syntax=intel', '--no-show-raw-insn', '--start-address=0x%x' % a, '--stop-address=0x%x' % (a + 0x4000), X], capture_output=True, text=True).stdout.splitlines()[6:]
    body = []
    for l in out:
        if 'int3' in l: break
        body.append(l)
    jt = sum(1 for l in body if re.search(r'jmp\s+dword ptr \[4\*', l))
    calls = set(re.findall(r'call\s+0x([0-9a-f]+)', '\n'.join(body)))
    return len(body), jt, len(calls)
n = int(sys.argv[2]) if len(sys.argv) > 2 else 40
for l in open(sys.argv[1]).readlines()[:n]:
    m = re.search(r'NEPROF (\w+) ([0-9a-f]+) .*?([0-9.]+)/frame .*?us/frame ([0-9.]+)', l)
    if not m: continue
    slot, va, cpf, usf = m.groups()
    ln, jt, nc = listing(va)
    print('%-4s %06x %8s us/f %7s calls/f  insns %4d  jt %d  callees %2d  native: %s' % (slot, int(va, 16), usf, cpf, ln, jt, nc, native(va)))
