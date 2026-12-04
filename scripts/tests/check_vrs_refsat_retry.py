#!/usr/bin/env python3
"""Reference-satellite retry of the VRS-RTK engine (#675).

When the float solution fails its residual test, ddres() runs again with another
reference satellite. The VRS data sets never trigger this, so `inject` adds a
phase outlier to the GPS reference satellite (2019/239, G14) for one epoch per
minute, and `check` reads the solution of that file.

Before the fix the retry skipped every satellite that came after the failed
reference satellite: 6 satellites used at the outlier epochs instead of 10. With
the skip alone fixed, coefficients left from the first try moved the position by
up to 0.38 m and lost epochs.
"""

import argparse
import math
import statistics
import sys
from pathlib import Path

CLIGHT = 299792458.0
FREQ = {"1": 1575.42e6, "2": 1227.60e6, "5": 1176.45e6}
GPS_UTC = 18  # leap seconds in 2019: the NMEA output is in UTC


def inject(args: argparse.Namespace) -> int:
    """Write a copy of a RINEX 3 file with the phase outliers."""
    types: list[str] = []
    second = -1.0
    count = 0
    out = []
    for line in args.src.read_text(encoding="latin-1").splitlines():
        if line[60:79] == "SYS / # / OBS TYPES" and line[0] == "G":
            types = line[6:60].split()
        elif line.startswith(">"):
            second = float(line.split()[6])
        elif line.startswith(args.sat) and round(second) % 60 == 0:
            line = line.ljust(3 + 16 * len(types))
            for k, code in enumerate(types):
                a = 3 + 16 * k
                if code[0] == "L" and line[a : a + 14].strip():
                    phase = float(line[a : a + 14]) + args.metres * FREQ[code[1]] / CLIGHT
                    line = f"{line[:a]}{phase:14.3f}{line[a + 14 :]}"
                    count += 1
        out.append(line)
    args.dst.write_text("\n".join(out) + "\n", encoding="latin-1")
    print(f"{count} phase observations changed")
    return 0 if count else 1


def check(args: argparse.Namespace) -> int:
    """Check satellite count, fix status and position of the solution."""
    rows = []
    for line in args.nmea.read_text(encoding="ascii", errors="replace").splitlines():
        f = line.split(",")
        if not f[0].endswith("GGA") or not f[2]:
            continue
        lat = float(f[2][:2]) + float(f[2][2:]) / 60
        lon = float(f[4][:3]) + float(f[4][3:]) / 60
        outlier = (round(float(f[1][4:])) + GPS_UTC) % 60 == 0
        rows.append((lat, lon, int(f[6]), int(f[7]), outlier))
    rows = rows[args.skip :]
    if len(rows) < args.min_epochs:
        print(f"FAIL: {len(rows)} epochs, expected at least {args.min_epochs}")
        return 1
    lat0 = statistics.median(r[0] for r in rows)
    lon0 = statistics.median(r[1] for r in rows)
    coslat = math.cos(math.radians(lat0))
    dev = max(math.hypot((r[0] - lat0) * 111e3, (r[1] - lon0) * 111e3 * coslat) for r in rows)
    fixed = sum(r[2] == 4 for r in rows)
    nsat = [r[3] for r in rows if r[4]]
    print(
        f"epochs={len(rows)} fixed={fixed} outlier epochs={len(nsat)} "
        f"min satellites there={min(nsat, default=0)} max 2D deviation={dev:.3f} m"
    )
    ok = nsat and min(nsat) >= args.min_nsat and fixed == len(rows) and dev <= args.max_dev
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


def main() -> int:
    """Run the selected step."""
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(required=True)
    p = sub.add_parser("inject", help="write the observation file with outliers")
    p.add_argument("src", type=Path)
    p.add_argument("dst", type=Path)
    p.add_argument("--sat", default="G14")
    p.add_argument("--metres", type=float, default=0.6)
    p.set_defaults(func=inject)
    p = sub.add_parser("check", help="check the solution")
    p.add_argument("nmea", type=Path)
    p.add_argument("--min-epochs", type=int, required=True)
    p.add_argument("--skip", type=int, default=60, help="epochs at the start (convergence)")
    p.add_argument("--min-nsat", type=int, default=9)
    p.add_argument("--max-dev", type=float, default=0.10)
    p.set_defaults(func=check)
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
