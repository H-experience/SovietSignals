#!/usr/bin/env python3
"""Compares lab.csv files: how far trains got and who stands still. compare.py FILE.."""
import sys, collections
for fn in sys.argv[1:]:
    T = collections.defaultdict(list)
    for l in open(fn):
        c = l.strip().split(',')
        if len(c) == 10: T[int(c[1])].append((float(c[0]), c[2], float(c[3]), float(c[4]), int(c[5]), int(c[6])))
    if not T: print(fn, "empty"); continue
    t0 = min(v[0][0] for v in T.values()); end = max(v[-1][0] for v in T.values()); tot = 0; hops = 0; still = []; arr = 0
    for k, v in T.items():
        last = v[0][0]; d = 0
        for a, b in zip(v, v[1:]):
            if a[1] == b[1]: s = abs(b[2] - a[2])
            else: s = a[3] - a[2] + b[2]; hops += 1; arr += b[4] == 2 and a[4] != 2
            d += max(s, 0)
            if s > .3: last = b[0]
        tot += d
        if v[-1][0] - last > 120: still.append((k, round(v[-1][0] - last), 'station' if v[-1][4] == 2 else 'line', v[-1][5]))
    still.sort(key=lambda x: -x[1])
    print(f"{fn}: {len(T)} trains, {end-t0:.0f} game s, {tot/1000:.1f} km, {hops} pieces, into platforms {arr}, standing >120 s: {len(still)} (on the line {sum(x[2]=='line' for x in still)})")
    print("   on the line, id/seconds/waits for:", [(x[0], x[1], x[3]) for x in still if x[2] == 'line'][:25])
