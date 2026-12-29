#!/usr/bin/env python3
"""Stratified-sample estimate of the Vita code size of the whole recompiled game (evidence/codesize-01).

Steps (each is a subcommand; run from the repo root):
  classify   build/size-sample/text.dis (GNU objdump of .text, made in the sa2v-remill container) + function map
             -> evidence/codesize-01/population.csv  (va,size,ninstr,nx87,stratum)
  sample     fixed-seed stratified draw -> evidence/codesize-01/sample.csv
  run        lift (lift.sh), then pipeline.sh ... vita (plain and SA2V_SPEC=1); resumable
             -> evidence/codesize-01/results.csv   (one row per function)
  report     per-stratum bytes-per-x86-byte, bootstrap extrapolation to all 10,293 functions and to 4.6 MB .text
Functions are lifted one by one (calls stay __remill_function_call), so whole-program linking effects are excluded.
"""
import csv, json, os, random, re, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
MAP = 'research/OpenSA2/private/map-run-seedfinal/private/generated/function-map.json'
DIS = 'build/size-sample/text.dis'
EV = 'evidence/codesize-01'
POP, SAMP, RES = f'{EV}/population.csv', f'{EV}/sample.csv', f'{EV}/results.csv'
SEED = 20261022
BUCKETS = [(0, 32), (33, 128), (129, 512), (513, 2048), (2049, 10**9)]
PER_STRATUM = {True: 14, False: 10}  # x87 strata sampled a bit more heavily (they dominate size)
LIFT_TIMEOUT = 600


def bucket(sz):
    for i, (a, b) in enumerate(BUCKETS):
        if a <= sz <= b:
            return i


def classify():
    funcs = sorted(((int(f['address'], 16), f['size']) for f in json.load(open(MAP))['functions']))
    starts = [a for a, _ in funcs]
    import bisect
    n = [0] * len(funcs); x = [0] * len(funcs)
    pat = re.compile(r'^\s*([0-9a-f]+):\t(?:[0-9a-f]{2} )+\s*\t?([a-z0-9]+)')
    for line in open(DIS):
        m = pat.match(line)
        if not m:
            continue
        va = int(m.group(1), 16)
        i = bisect.bisect_right(starts, va) - 1
        if i < 0 or va >= funcs[i][0] + funcs[i][1]:
            continue
        n[i] += 1
        if m.group(2).startswith('f') and m.group(2) not in ('fs',):
            x[i] += 1
    os.makedirs(EV, exist_ok=True)
    with open(POP, 'w', newline='') as fh:
        w = csv.writer(fh); w.writerow(['va', 'size', 'ninstr', 'nx87', 'stratum'])
        for (a, s), ni, nx in zip(funcs, n, x):
            w.writerow([f'0x{a:08X}', s, ni, nx, f'b{bucket(s)}_{"x87" if nx else "int"}'])


def sample():
    rows = list(csv.DictReader(open(POP)))
    rng = random.Random(SEED)
    by = {}
    for r in rows:
        by.setdefault(r['stratum'], []).append(r)
    out = []
    for k in sorted(by):
        pool = by[k]
        want = PER_STRATUM[k.endswith('x87')]
        # stratum 0 (<=32 B) is tiny: sample fewer
        if k.startswith('b0'): want = 6
        if k in ('b2_x87', 'b3_x87'): want = 16
        out += rng.sample(pool, min(want, len(pool)))
    with open(SAMP, 'w', newline='') as fh:
        w = csv.DictWriter(fh, rows[0].keys()); w.writeheader(); w.writerows(out)
    print(len(out), 'sampled')


def sh(cmd, env=None, timeout=LIFT_TIMEOUT):
    e = dict(os.environ); e.update(env or {})
    p = subprocess.run(cmd, shell=True, capture_output=True, text=True, env=e, timeout=timeout)
    return p.returncode, p.stdout + p.stderr


def run():
    rows = list(csv.DictReader(open(SAMP)))
    done = set()
    fields = ['va', 'size', 'ninstr', 'nx87', 'stratum', 'll_bytes', 'plain_text', 'spec_text', 'lift_s', 'plain_s', 'spec_s', 'status']
    if os.path.exists(RES):
        done = {r['va'] for r in csv.DictReader(open(RES))}
    new = not os.path.exists(RES)
    fh = open(RES, 'a', newline=''); w = csv.DictWriter(fh, fields)
    if new: w.writeheader()
    L = 'build/x87sem/lift'
    for r in rows:
        if r['va'] in done: continue
        va = r['va']; name = f'size_{va[2:]}'; out = dict(r, status='ok', ll_bytes='', plain_text='', spec_text='', lift_s='', plain_s='', spec_s='')
        t = time.time()
        try:
            rc, o = sh(f'tools/x87sem/lift.sh build/x87sem/sa2v {va} {name} 0x{int(r["size"]) + 16:x}')
            out['lift_s'] = round(time.time() - t, 1)
            ll = f'{L}/{name}.sa2v.ll'
            if rc or not os.path.exists(ll) or os.path.getsize(ll) < 1000:
                out['status'] = 'lift_fail'
            else:
                out['ll_bytes'] = os.path.getsize(ll)
                for tag, env in (('plain', {}), ('spec', {'SA2V_SPEC': '1'})):
                    t = time.time()
                    rc, o = sh(f'tools/x87sem/pipeline.sh {ll} {L}/{name}_{tag[0]} vita', env)
                    out[f'{tag}_s'] = round(time.time() - t, 1)
                    m = re.search(r'text_bytes=(\d+)', o)
                    if rc == 0 and m: out[f'{tag}_text'] = m.group(1)
                    else: out['status'] = (out['status'] if out['status'] != 'ok' else '') + f' {tag}_fail:' + o.strip().splitlines()[-1][:80].replace(',', ';') if o.strip() else f' {tag}_fail'
        except subprocess.TimeoutExpired:
            out['status'] = 'timeout'
        w.writerow(out); fh.flush()
        print(va, r['size'], r['stratum'], out['plain_text'], out['spec_text'], out['status'], flush=True)
        for f in os.listdir(L):  # keep disk small: drop intermediates of this function
            if f.startswith(name) and not f.endswith(('.o', '.json')): os.remove(f'{L}/{f}')


def report():
    pop = list(csv.DictReader(open(POP)))
    res = list(csv.DictReader(open(RES)))
    rng = random.Random(SEED)
    tot_map = sum(int(r['size']) for r in pop)
    TEXT = 4849664 - 0  # mapped file .text size is ~4.6 MB; scale the map's coverage up to it
    TEXT = 4.6e6
    print(f'functions {len(pop)}, mapped bytes {tot_map}, .text 4.6e6 (map covers {tot_map/TEXT:.0%})')
    strata = sorted({r['stratum'] for r in pop})
    for tag in ('plain', 'spec'):
        est = 0.0; boot = [0.0] * 2000
        print(f'\n== {tag} ==\nstratum  Npop  Nbytes  ns(ok/fail)  ratio(arm/x86 B)  est_MB')
        for k in strata:
            P = [r for r in pop if r['stratum'] == k]; nb = sum(int(r['size']) for r in P)
            S = [r for r in res if r['stratum'] == k]; ok = [r for r in S if r[f'{tag}_text']]
            if not ok:
                print(k, len(P), nb, f'0/{len(S)}', 'n/a'); continue
            a = [int(r[f'{tag}_text']) for r in ok]; x = [int(r['size']) for r in ok]
            ratio = sum(a) / sum(x); est += ratio * nb
            for i in range(2000):
                idx = [rng.randrange(len(ok)) for _ in ok]
                boot[i] += sum(a[j] for j in idx) / sum(x[j] for j in idx) * nb
            print(f'{k:9}{len(P):6}{nb:8}  {len(ok)}/{len(S)-len(ok)}  {ratio:8.1f}  {ratio*nb/1e6:8.2f}')
        boot.sort(); lo, hi = boot[100], boot[1900]
        print(f'TOTAL over mapped functions: {est/1e6:.1f} MB  (90% bootstrap {lo/1e6:.1f}-{hi/1e6:.1f});  scaled to 4.6 MB .text: {est/tot_map*TEXT/1e6:.1f} MB ({lo/tot_map*TEXT/1e6:.1f}-{hi/tot_map*TEXT/1e6:.1f})')


if __name__ == '__main__':
    {'classify': classify, 'sample': sample, 'run': run, 'report': report}[sys.argv[1]]()
