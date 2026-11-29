#!/usr/bin/env python3
# Vmax: compare kbench result dirs; first dir is the baseline, all metrics are lower-is-better
import csv
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def load(d):
    rows = defaultdict(list)
    with open(Path(d) / "results.csv") as f:
        for r in csv.DictReader(f):
            rows[(r["test"], r["cluster"])].append(float(r["ns_per_op"]))
    perf = {}
    p = Path(d) / "perf.csv"
    if p.exists():
        with open(p) as f:
            for r in csv.DictReader(f):
                if r["event"] == "cpu-cycles:k" and float(r["ops"] or 0):
                    perf[(r["test"], r["cluster"])] = float(r["count"]) / float(r["ops"])
    return rows, perf


def summary(v):
    med = statistics.median(v)
    q = statistics.quantiles(v, n=4) if len(v) >= 4 else [min(v), med, max(v)]
    return med, (q[-1] - q[0]) / med * 100 if med else 0.0


def main(dirs):
    if len(dirs) < 2:
        sys.exit("usage: compare.py <baseline_dir> <dir> [dir...]")
    data = [load(d) for d in dirs]
    names = [Path(d).name for d in dirs]
    print("baseline:", names[0])
    for i, n in enumerate(names[1:], 1):
        print(f"  [{i}] {n}")
    keys = [k for k in data[0][0] if all(k in d[0] for d in data[1:])]
    hdr = f"{'test':<10} {'cluster':<7} {'base ns/op':>13} {'iqr%':>5}"
    for i in range(1, len(dirs)):
        hdr += f" | [{i}] {'delta':>7} {'iqr%':>5} {'':<7}"
    print(hdr)
    for k in keys:
        bm, bn = summary(data[0][0][k])
        line = f"{k[0]:<10} {k[1]:<7} {bm:>13.1f} {bn:>5.1f}"
        for d in data[1:]:
            m, n = summary(d[0][k])
            delta = (m - bm) / bm * 100
            noise = max(bn, n)
            verdict = "~" if abs(delta) < max(1.0, 1.5 * noise) else ("faster" if delta < 0 else "slower")
            line += f" |     {delta:>+6.1f}% {n:>5.1f} {verdict:<7}"
        print(line)
    pk = [k for k in keys if all(k in d[1] for d in data)]
    if pk:
        print("\nkernel cycles/op (simpleperf, single run):")
        for k in pk:
            b = data[0][1][k]
            print(f"{k[0]:<10} {k[1]:<7} {b:>13.0f}" + "".join(f" | {(d[1][k] - b) / b * 100:>+6.1f}%" for d in data[1:]))
    print("\ndelta < 0 = faster; '~' = within max(1%, 1.5x IQR spread of either run)")


if __name__ == "__main__":
    main(sys.argv[1:])
