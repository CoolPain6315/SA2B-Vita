#!/usr/bin/env python3
"""trcmp.py A.log B.log [kinds]: compare the TNTR trace lines (ticknat host trace) of two runs in call order."""
import sys
def load(p, k):
    return [l.split()[2:4] for l in open(p, errors='replace') if l.startswith('TNTR %s ' % k)]
for k in (sys.argv[3].split(',') if len(sys.argv) > 3 else ['ring', 'fish', 'coll']):
    a, b = load(sys.argv[1], k), load(sys.argv[2], k); c = min(len(a), len(b))
    d = [i for i in range(c) if a[i] != b[i]]
    print('trace %s: A %d B %d common %d differ %d%s' % (k, len(a), len(b), c, len(d), (' first at call %s' % a[d[0]][0]) if d else ''))
