#!/usr/bin/env python3
"""Filter resets of the VRS-RTK engine in forward and backward runs (#682).

No VRS data set has a loss-of-lock flag or a facility change, so `slip` and
`facility` write modified copies of the 2019/239 files:

- `slip` adds a cycle slip to six satellites of the rover file every five minutes
  and sets the loss-of-lock flag there. The jump is 154 / 120 / 115 cycles on
  L1 / L2 / L5, the same distance on each, so the geometry-free test cannot see it.
- `facility` changes the CLAS facility of the VRS file every five minutes and
  leaves three satellites at that epoch, so the update after the reset fails.

`check` limits the number of epochs that are not fixed. A backward run that applies
the slip one epoch late has 25 of them, otherwise 5. With `--dropped` it also
expects no solution at the facility changes: they were output as Float.
"""

import argparse
import sys
from pathlib import Path

GPS_UTC = 18  # leap seconds in 2019: the NMEA output is in UTC
PERIOD = 300
CYCLES = {"1": 154, "2": 120, "5": 115}
SLIP_SATS = ("G25", "G26", "G29", "G31", "E27", "J 1")


def slip(args: argparse.Namespace) -> int:
    """Write a copy of the rover file with flagged cycle slips."""
    types: dict[str, list[str]] = {}
    out = []
    index = last = None
    flags: set[str] = set()
    count = 0
    for line in args.src.read_text(encoding="latin-1").splitlines():
        if line[60:79] == "SYS / # / OBS TYPES" and line[0] != " ":
            types[line[0]] = line[6:60].split()
        elif line.startswith(">"):
            f = line.split()
            index = int((int(f[4]) * 3600 + int(f[5]) * 60 + float(f[6]) + 0.5) // PERIOD)
            if last is not None and index != last:
                flags = set(SLIP_SATS)
            else:
                flags = set()
            last = index
        elif index is not None and line[:3] in SLIP_SATS:
            sat = line[:3]
            line = line.ljust(3 + 16 * len(types[sat[0]]))
            for k, code in enumerate(types[sat[0]]):
                a = 3 + 16 * k
                if code[0] != "L" or not line[a : a + 14].strip():
                    continue
                phase = float(line[a : a + 14]) + CYCLES[code[1]] * (index % 2)
                lli = "1" if sat in flags else line[a + 14]
                count += sat in flags
                line = f"{line[:a]}{phase:14.3f}{lli}{line[a + 15 :]}"
        out.append(line)
    args.dst.write_text("\n".join(out) + "\n", encoding="latin-1")
    print(f"{count} phase observations flagged")
    return 0 if count else 1


def facility(args: argparse.Namespace) -> int:
    """Write a copy of the VRS file with facility changes."""
    out = []
    index = last = None
    keep = None
    count = 0
    for line in args.src.read_text(encoding="latin-1").splitlines():
        if line.startswith(">"):
            f = line.split()
            index = int((int(f[4]) * 3600 + int(f[5]) * 60 + float(f[6]) + 0.5) // PERIOD)
            changed = last is not None and index != last
            last = index
            keep = 3 if changed else None
            count += changed
            nsat = 3 if changed else int(line[32:35])
            line = f"{line[:32]}{nsat:3d}{1 + index % 2:2d}"
        elif keep is not None:
            if keep == 0:
                continue
            keep -= 1
        out.append(line)
    args.dst.write_text("\n".join(out) + "\n", encoding="latin-1")
    print(f"{count} facility changes")
    return 0 if count else 1


def check(args: argparse.Namespace) -> int:
    """Check the fix quality, in total and at the events."""
    near: dict[int, int] = {}
    total: dict[int, int] = {}
    for line in args.nmea.read_text(encoding="ascii", errors="replace").splitlines():
        f = line.split(",")
        if not f[0].endswith("GGA") or not f[6]:
            continue
        t = int(f[1][:2]) * 3600 + int(f[1][2:4]) * 60 + float(f[1][4:]) + GPS_UTC
        q = int(f[6])
        total[q] = total.get(q, 0) + 1
        if round(t) % PERIOD == 0:
            near[q] = near.get(q, 0) + 1
    print(f"all epochs {dict(sorted(total.items()))}, event epochs {dict(sorted(near.items()))}")
    ok = (
        total.get(4, 0) >= args.min_fixed
        and sum(total.values()) - total.get(4, 0) <= args.max_other
    )
    if args.dropped:
        ok = ok and not near
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


def main() -> int:
    """Run the selected step."""
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(required=True)
    for func in (slip, facility):
        p = sub.add_parser(func.__name__, help=func.__doc__)
        p.add_argument("src", type=Path)
        p.add_argument("dst", type=Path)
        p.set_defaults(func=func)
    p = sub.add_parser("check", help=check.__doc__)
    p.add_argument("nmea", type=Path)
    p.add_argument("--min-fixed", type=int, required=True)
    p.add_argument("--max-other", type=int, required=True)
    p.add_argument("--dropped", action="store_true", help="no solution at the events")
    p.set_defaults(func=check)
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
