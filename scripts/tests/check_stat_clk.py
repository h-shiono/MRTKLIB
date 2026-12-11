#!/usr/bin/env python3
"""check_stat_clk.py - receiver clocks in the $CLK record of a PPP status file.

``mrtk post -y 1`` (or 2) writes one ``$CLK`` record per epoch. In PPP it
holds the receiver clock of every system and then the standard deviations:

    $CLK,week,tow,stat,rcv,clkG,clkR,clkE,clkC,clkI,clkJ,clkC2,
         stdG,stdR,stdE,stdC,stdI,stdJ,stdC2          (one line, ns)

A system with no satellite in the solution is 0 in both. Before #520 the
record held the GPS and GLONASS states only, so a run without GPS reported the
unobserved initial state (value of the SPP seed, standard deviation 200 ns)
and not the clock that was estimated.

Checks
------
  1. Every ``$CLK`` record has the 5 + 14 fields.
  2. A system listed with --used has a non-zero clock and a standard deviation
     in (0, --max-std] in at least --min-ratio of the records.
  3. A system listed with --unused is 0 in every record.

Usage
-----
    check_stat_clk.py FILE.stat --used E [--unused G R] [options]

Exit status: 0 on PASS, 1 on FAIL.
"""

import argparse
import sys

SYSTEMS = ["G", "R", "E", "C", "I", "J", "C2"]


def read_clk(path):
    """Return the $CLK records as lists of fields."""
    with open(path) as f:
        return [line.strip().split(",") for line in f if line.startswith("$CLK,")]


def main(argv=None):
    """Run the checks; return the exit status."""
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("stat", help="solution status file of mrtk post")
    ap.add_argument("--used", nargs="+", default=[], choices=SYSTEMS, metavar="SYS")
    ap.add_argument("--unused", nargs="+", default=[], choices=SYSTEMS, metavar="SYS")
    ap.add_argument("--min-records", type=int, default=1)
    ap.add_argument("--min-ratio", type=float, default=0.95)
    ap.add_argument("--max-std", type=float, default=100.0, help="ns")
    args = ap.parse_args(argv)

    recs = read_clk(args.stat)
    nsys = len(SYSTEMS)
    ok = True

    print(f"$CLK records: {len(recs)} (min {args.min_records})")
    if len(recs) < args.min_records:
        print("FAIL: too few $CLK records")
        return 1

    bad = [r for r in recs if len(r) != 5 + 2 * nsys]
    if bad:
        print(
            f"FAIL: {len(bad)} records do not have {5 + 2 * nsys} fields, first: {','.join(bad[0])}"
        )
        return 1

    for name in args.used:
        i = SYSTEMS.index(name)
        n = sum(
            1
            for r in recs
            if float(r[5 + i]) != 0.0 and 0.0 < float(r[5 + nsys + i]) <= args.max_std
        )
        ratio = n / len(recs)
        res = "ok" if ratio >= args.min_ratio else "FAIL"
        print(
            f"  {name:<2} estimated in {n}/{len(recs)} records ({ratio:.3f}, min {args.min_ratio}) {res}"
        )
        ok = ok and ratio >= args.min_ratio

    for name in args.unused:
        i = SYSTEMS.index(name)
        n = sum(1 for r in recs if float(r[5 + i]) != 0.0 or float(r[5 + nsys + i]) != 0.0)
        res = "ok" if n == 0 else "FAIL"
        print(f"  {name:<2} non-zero in {n} records (must be 0) {res}")
        ok = ok and n == 0

    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
