#!/usr/bin/env python3
"""rz_split.py JOBS.csv [--gap-us 40]: per-frame GPU split of a Razor live capture (rzlv.py --csv output).

rzlv.py turns the PA busy counters into per-core TA (vertex processing + tiling) and 3D (fragment: ISP/HSR, pixel shading, texture
fetch, blend, tile store) intervals. Here, per frame (heartbeat bucket):
  TA busy / 3D busy / GPU busy = union over the 4 cores (ms), TA+3D overlap,
  bursts: 3D intervals merged when closer than --gap-us; the longest 3D burst is taken as the back-buffer scene, the rest as
  render-target scenes (shadow masks). Same for TA. Labels are HYPOTHESIS (Razor live has no scene ids; the order is the GXM order).
Prints mean / p50 / p90 over frames and the per-core sum (core_us: how parallel the work was)."""
import csv, statistics, sys


def union(iv):
    iv = sorted(iv); out = []
    for s, e in iv:
        if out and s <= out[-1][1]: out[-1][1] = max(out[-1][1], e)
        else: out.append([s, e])
    return out


def total(iv): return sum(e - s for s, e in iv)


def inter(a, b):
    i = j = t = 0
    while i < len(a) and j < len(b):
        s, e = max(a[i][0], b[j][0]), min(a[i][1], b[j][1])
        if s < e: t += e - s
        if a[i][1] < b[j][1]: i += 1
        else: j += 1
    return t


def bursts(u, gap):
    out = []
    for s, e in u:
        if out and s - out[-1][1] <= gap: out[-1][1] = e
        else: out.append([s, e])
    return out


def main():
    path = sys.argv[1]; gap = int(sys.argv[sys.argv.index('--gap-us') + 1]) if '--gap-us' in sys.argv else 40
    fr = {}
    for r in csv.DictReader(open(path)):
        if r['frame'] == '': continue
        f = fr.setdefault(int(r['frame']), {'TA': [], '3D': [], 'core': {'TA': 0, '3D': 0}})
        if r['stage'] in ('TA', '3D'):
            f[r['stage']].append((int(r['start_us']), int(r['end_us']))); f['core'][r['stage']] += int(r['duration_us'])
    keys = sorted(fr)[1:-1]   # first / last bucket can be partial
    rows = []
    for k in keys:
        f = fr[k]; ta, td = union(f['TA']), union(f['3D'])
        bt, bd = bursts(ta, gap), bursts(td, gap)
        mt = max((e - s for s, e in bt), default=0); md = max((e - s for s, e in bd), default=0)
        rows.append(dict(ta=total(ta), d3=total(td), gpu=total(union(f['TA'] + f['3D'])), ov=inter(ta, td),
                         ta_main=mt, ta_rt=total(ta) - mt, d3_main=md, d3_rt=total(td) - md, n3d=len(bd), nta=len(bt),
                         core_ta=f['core']['TA'], core_3d=f['core']['3D']))
    if not rows: print('no complete frames'); return
    span = (keys[-1] - keys[0] + 1)
    print('frames %d (heartbeat %d..%d)' % (len(rows), keys[0], keys[-1]))
    print('%-26s %8s %8s %8s' % ('ms per frame', 'mean', 'p50', 'p90'))
    for k, n in (('gpu', 'GPU busy (TA u 3D)'), ('ta', 'TA busy (vertex+tiling)'), ('d3', '3D busy (fragment)'), ('ov', 'TA/3D overlap'),
                 ('ta_main', 'TA main burst'), ('ta_rt', 'TA other bursts'), ('d3_main', '3D main burst'), ('d3_rt', '3D other bursts'),
                 ('core_ta', 'TA sum over 4 cores'), ('core_3d', '3D sum over 4 cores')):
        v = sorted(r[k] / 1000 for r in rows)
        print('%-26s %8.2f %8.2f %8.2f' % (n, statistics.mean(v), v[len(v) // 2], v[int(len(v) * 0.9)]))
    print('bursts per frame: 3D %.1f, TA %.1f (gap %d us); frames in capture span %d' % (
        statistics.mean(r['n3d'] for r in rows), statistics.mean(r['nta'] for r in rows), gap, span))


if __name__ == '__main__':
    main()
