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
  2. A system listed with --used has a finite, non-zero clock and a standard
     deviation in (0, --max-std] in at least --min-ratio of the records.
  3. A system listed with --unused is 0 in every record.

Usage
-----
    check_stat_clk.py FILE.stat --used E [--unused G R] [options]
    check_stat_clk.py --selftest

Exit status: 0 on PASS, 1 on FAIL.
"""

import argparse
import math
import sys

SYSTEMS = ["G", "R", "E", "C", "I", "J", "C2"]


def read_clk(path):
    """Return the $CLK records as lists of fields."""
    with open(path) as f:
        return [line.strip().split(",") for line in f if line.startswith("$CLK,")]


def check(recs, used, unused, min_records=1, min_ratio=0.95, max_std=100.0):
    """Run the checks on $CLK records; return True on PASS."""
    nsys = len(SYSTEMS)
    ok = True

    print(f"$CLK records: {len(recs)} (min {min_records})")
    if len(recs) < min_records:
        print("FAIL: too few $CLK records")
        return False

    bad = [r for r in recs if len(r) != 5 + 2 * nsys]
    if bad:
        print(
            f"FAIL: {len(bad)} records do not have {5 + 2 * nsys} fields, first: {','.join(bad[0])}"
        )
        return False

    for name in used:
        i = SYSTEMS.index(name)
        n = 0
        for r in recs:
            clk, std = float(r[5 + i]), float(r[5 + nsys + i])
            if math.isfinite(clk) and clk != 0.0 and 0.0 < std <= max_std:
                n += 1
        ratio = n / len(recs)
        res = "ok" if ratio >= min_ratio else "FAIL"
        print(
            f"  {name:<2} estimated in {n}/{len(recs)} records ({ratio:.3f}, min {min_ratio}) {res}"
        )
        ok = ok and ratio >= min_ratio

    for name in unused:
        i = SYSTEMS.index(name)
        n = sum(1 for r in recs if float(r[5 + i]) != 0.0 or float(r[5 + nsys + i]) != 0.0)
        res = "ok" if n == 0 else "FAIL"
        print(f"  {name:<2} non-zero in {n} records (must be 0) {res}")
        ok = ok and n == 0

    print("PASS" if ok else "FAIL")
    return ok


def selftest():
    """Run the checks on synthetic records; return 0 if each case is judged right."""

    def recs(clk, std, epochs=100, bad=0, bad_clk=None, bad_std=None):
        """Records with the given clocks; the first `bad` ones get bad_clk / bad_std."""
        out = []
        for t in range(epochs):
            c, s = (bad_clk or clk, bad_std or std) if t < bad else (clk, std)
            vals = [c.get(n, "0.000") for n in SYSTEMS] + [s.get(n, "0.000") for n in SYSTEMS]
            out.append(["$CLK", "2416", f"{t}.000", "6", "1"] + vals)
        return out

    clk = {"G": "12.345", "E": "42611316.117"}
    std = {"G": "0.500", "E": "9.000"}
    kw = {"used": ["G", "E"], "unused": ["R", "C", "I", "J", "C2"]}
    cases = [
        ("valid", recs(clk, std), kw, True),
        ("too few records", recs(clk, std, epochs=10), {**kw, "min_records": 50}, False),
        (
            "record of the old layout",
            recs(clk, std) + [["$CLK", "2416", "0", "6", "1"] + ["0"] * 4],
            kw,
            False,
        ),
        ("used clock zero", recs({"G": "12.345"}, std), kw, False),
        ("used clock nan", recs({**clk, "E": "nan"}, std), kw, False),
        ("used clock inf", recs({**clk, "E": "inf"}, std), kw, False),
        ("used std zero", recs(clk, {"G": "0.500"}), kw, False),
        ("used std of the initial state", recs(clk, {**std, "E": "200.000"}), kw, False),
        ("used std nan", recs(clk, {**std, "E": "nan"}), kw, False),
        (
            "4 % of the records bad",
            recs(clk, std, bad=4, bad_std={**std, "E": "200.000"}),
            kw,
            True,
        ),
        (
            "6 % of the records bad",
            recs(clk, std, bad=6, bad_std={**std, "E": "200.000"}),
            kw,
            False,
        ),
        ("unused clock set", recs({**clk, "J": "3.000"}, std), kw, False),
        ("unused std set", recs(clk, {**std, "J": "3.000"}), kw, False),
        (
            "unused set in one record",
            recs(clk, std, bad=1, bad_clk={**clk, "R": "1.000"}),
            kw,
            False,
        ),
    ]
    nfail = 0
    for name, rs, args, want in cases:
        print(f"--- {name} (want {'PASS' if want else 'FAIL'})")
        if check(rs, **args) != want:
            print(f"SELFTEST FAIL: {name}")
            nfail += 1
    print(f"selftest: {len(cases) - nfail}/{len(cases)} cases judged right")
    return 1 if nfail else 0


def main(argv=None):
    """Run the checks; return the exit status."""
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("stat", nargs="?", help="solution status file of mrtk post")
    ap.add_argument("--used", nargs="+", default=[], choices=SYSTEMS, metavar="SYS")
    ap.add_argument("--unused", nargs="+", default=[], choices=SYSTEMS, metavar="SYS")
    ap.add_argument("--min-records", type=int, default=1)
    ap.add_argument("--min-ratio", type=float, default=0.95)
    ap.add_argument("--max-std", type=float, default=100.0, help="ns")
    ap.add_argument(
        "--selftest", action="store_true", help="check the checker on synthetic records"
    )
    args = ap.parse_args(argv)

    if args.selftest:
        return selftest()
    if not args.stat:
        ap.error("a status file is required")
    ok = check(
        read_clk(args.stat), args.used, args.unused, args.min_records, args.min_ratio, args.max_std
    )
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
