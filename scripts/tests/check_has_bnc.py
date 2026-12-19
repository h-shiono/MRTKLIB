#!/usr/bin/env python3
"""Check a BNC broadcast-correction text file written by `mrtk dump --has-bnc`.

Checks the layout BNC wrote before 2026-08 (epoch record with 11 fields, no
ORBIT source-format record, two indicators after the PHASE_BIAS epoch record),
the column widths of each record, the record count of each block, satellites
unique within a block, the HAS validity interval index (0-14) in the
update-interval field, the mountpoint, and epochs that never go back within a
block type. With --expect TYPE=N the number of blocks of each type is checked.

Exit status 0 when every check passes, 1 otherwise.
"""

import argparse
import re
import sys

EPOCH = re.compile(
    r"^> (ORBIT|CLOCK|CODE_BIAS|PHASE_BIAS) (\d{4}) (\d\d) (\d\d) (\d\d) (\d\d) (\d\d\.\d) (\d+) (\d+) (\S+)$"
)
VAL = r" *-?\d+\.\d{4}"
ORBIT = re.compile(
    r"^([GE]\d\d) {1,11}\d{1,10}" + (r" " + VAL) * 3 + r"   " + (r" " + VAL) * 3 + "$"
)
CLOCK = re.compile(r"^([GE]\d\d) {1,11}\d{1,10}" + (r" " + VAL) * 3 + "$")
CODE_BIAS = re.compile(r"^([GE]\d\d)   ([ \d]\d)((?:   \d[A-Z] " + VAL + r")*)$")
PHASE_BIAS = re.compile(
    r"^([GE]\d\d) +-?\d+\.\d{8} +-?\d+\.\d{8}   ([ \d]\d)((?:   \d[A-Z] "
    + VAL
    + r"(?: +\d+){3})*)$"
)
WIDTH = {"ORBIT": 84, "CLOCK": 48}


def check(path, mountpoint):
    """Return (errors, blocks per type) for the file at path."""
    errors = []
    nblk = {}
    last = {}
    with open(path, encoding="ascii") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    i = 0
    while i < len(lines):
        m = EPOCH.match(lines[i])
        if not m:
            errors.append(f"line {i + 1}: not an epoch record: {lines[i]!r}")
            i += 1
            continue
        typ = m.group(1)
        epoch = tuple(m.group(k) for k in range(2, 8))
        vi, n, mp = int(m.group(8)), int(m.group(9)), m.group(10)
        nblk[typ] = nblk.get(typ, 0) + 1
        if not 0 <= vi <= 14:
            errors.append(f"line {i + 1}: validity interval index {vi}")
        if mp != mountpoint:
            errors.append(f"line {i + 1}: mountpoint {mp}")
        if n <= 0:
            errors.append(f"line {i + 1}: block without records")
        if typ in last and epoch < last[typ]:
            errors.append(f"line {i + 1}: {typ} epoch goes back")
        last[typ] = epoch
        i += 1
        if typ == "PHASE_BIAS":
            if i >= len(lines) or lines[i] != " 0   0":
                errors.append(f"line {i + 1}: PHASE_BIAS indicator record")
            i += 1
        sats = set()
        for k in range(n):
            if i >= len(lines):
                errors.append(f"{typ} block: {n - k} records missing at end of file")
                break
            line = lines[i]
            rx = {"ORBIT": ORBIT, "CLOCK": CLOCK, "CODE_BIAS": CODE_BIAS, "PHASE_BIAS": PHASE_BIAS}[
                typ
            ]
            r = rx.match(line)
            ok = r is not None
            if ok and typ in WIDTH:
                ok = len(line) == WIDTH[typ]
            if ok and typ in ("CODE_BIAS", "PHASE_BIAS"):
                seg = 16 if typ == "CODE_BIAS" else 28
                ok = len(r.group(3)) == int(r.group(2)) * seg
            if not ok:
                errors.append(f"line {i + 1}: {typ} record: {line!r}")
            elif r.group(1) in sats:
                errors.append(f"line {i + 1}: {r.group(1)} twice in the block")
            else:
                sats.add(r.group(1))
            i += 1
    return errors, nblk


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("file")
    ap.add_argument("--mountpoint", default="HASIS")
    ap.add_argument("--expect", action="append", default=[], metavar="TYPE=N")
    args = ap.parse_args()

    errors, nblk = check(args.file, args.mountpoint)
    for e in args.expect:
        typ, n = e.split("=")
        if nblk.get(typ, 0) != int(n):
            errors.append(f"{typ}: {nblk.get(typ, 0)} blocks, expected {n}")
    print("blocks: " + ", ".join(f"{k} {v}" for k, v in sorted(nblk.items())))
    for e in errors[:20]:
        print("FAIL: " + e)
    if errors:
        print(f"{len(errors)} error(s)")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
