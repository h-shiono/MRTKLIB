#!/usr/bin/env python3
"""compare_sim_obs.py - Observations of two datasets of `mrtk sim`, value by value.

For two configurations that describe the same dataset in two ways, one with
builtin sources and one with the truth tables of the first as external files.
The tables are rounded and interpolated, so the values agree within a bound and
not byte for byte; the records and their satellites are the same.
"""

import argparse
import os
import sys


def read(path):
    """Return {(epoch line, satellite): [values]} of a RINEX 3 observation file."""
    obs, epoch, body = {}, None, False
    with open(path) as fp:
        for line in fp:
            if not body:
                body = "END OF HEADER" in line
            elif line.startswith(">"):
                epoch = line.strip()
            else:
                val = line[3:].rstrip("\n")
                obs[epoch, line[:3]] = [float(val[i : i + 14]) for i in range(0, len(val), 16)]
    return obs


def main():
    """Compare the observation files; return 1 when they differ by more than the bound."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("first", help="dataset")
    ap.add_argument("second", help="dataset")
    ap.add_argument(
        "--max-diff", type=float, default=0.0021, help="bound (m for code, cycles for phase)"
    )
    args = ap.parse_args()

    names = [sorted(os.listdir(os.path.join(d, "obs"))) for d in (args.first, args.second)]
    if names[0] != names[1] or not names[0]:
        print("FAIL: the observation files are not the same: {}".format(names))
        return 1
    worst, n = 0.0, 0
    for name in names[0]:
        a, b = (read(os.path.join(d, "obs", name)) for d in (args.first, args.second))
        if a.keys() != b.keys():
            print("FAIL: {}: {} records and {}, not the same".format(name, len(a), len(b)))
            return 1
        for key, val in a.items():
            if len(val) != len(b[key]):
                print("FAIL: {}: {}: not the same number of values".format(name, key))
                return 1
            worst = max(worst, max(abs(x - y) for x, y in zip(val, b[key], strict=True)))
            n += len(val)
    print("{} values in {} files, largest difference {:.4f}".format(n, len(names[0]), worst))
    if not n or worst > args.max_diff:
        print("FAIL: the bound is {}".format(args.max_diff))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
