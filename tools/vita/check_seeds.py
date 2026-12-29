#!/usr/bin/env python3
"""check_seeds.py: fail when a link table lacks a VA from tools/vita/required_seeds.txt.

Why (2026-11-13, playtest-1113g "Chao Karate threw me out"): rel56 was linked against build/link-vita-pgotx600e (table
made 2026-11-12, 27627 rows), which predates 57e2b6c2 (the 216 jump-table labels of native-replaced owners such as
0x53fcf0). A Chao wearing the cardboard box (headgear 6) sends the native Chao display walker's fallback to label
0x53fffb by address, the table has no row, and the glue stops the game ("TRAP glue: jump to 0x0053fffb").
ov_build.sh now runs this check before every build so a stale link dir cannot ship again.

Usage: check_seeds.py TABLE_C [SEEDS]   (SEEDS default tools/vita/required_seeds.txt)
Exit 0 = every seed has a row; 1 = missing rows (listed); 2 = unreadable input. Host only.
"""
import os, re, sys


def table_vas(text):
    return {int(x, 16) for x in re.findall(r'^\s*\{0x([0-9a-fA-F]+),', text, re.M)}


def seed_vas(text):
    out = []
    for line in text.splitlines():
        line = line.split('#', 1)[0].strip()
        if re.fullmatch(r'0x[0-9a-fA-F]+', line):
            out.append(int(line, 16))
    return out


def missing(table_text, seeds_text):
    t = table_vas(table_text)
    return [v for v in seed_vas(seeds_text) if v not in t]


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[-2]); return 2
    seeds = argv[2] if len(argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'required_seeds.txt')
    try:
        tt, st = open(argv[1]).read(), open(seeds).read()
    except OSError as e:
        print('check_seeds: %s' % e); return 2
    m = missing(tt, st)
    n = len(seed_vas(st))
    if m:
        print('check_seeds: %s lacks %d of %d required seeds (first: %s); relink with tools/x87sem/glue/link_table.py '
              'or pick a link dir made after the seed list changed' % (argv[1], len(m), n, ' '.join('0x%x' % v for v in m[:8])))
        return 1
    print('check_seeds: %s has all %d required seeds' % (argv[1], n))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
