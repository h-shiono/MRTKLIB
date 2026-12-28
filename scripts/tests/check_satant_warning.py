#!/usr/bin/env python3
"""check_satant_warning.py - satellites used without a satellite antenna entry.

``mrtk post`` names each satellite once on stderr when a solution uses it and
the configured satellite antenna file has no entry for it (#797):

    warning : no satellite antenna entry loaded for R15, used without its ...

The script runs ``mrtk post`` with a copy of an ANTEX file that lacks some
satellites and compares the satellites named with those the status file reports
as used ($SAT records with the valid flag set).

Cases
-----
  --drop R        the copy lacks the satellites of these system letters
  --drop all      the copy has no satellite at all (receiver antennas only)
  --no-file       no satellite antenna file is configured: nothing is named

Usage
-----
    check_satant_warning.py --atx FILE.atx --drop R --work DIR -- mrtk post ARGS
    check_satant_warning.py --no-file --work DIR -- mrtk post ARGS

The options -k (antenna file), -y 2 and -o are added to ARGS. Exit status: 0 on
PASS, 1 on FAIL.
"""

import argparse
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

WARNING = re.compile(r"no satellite antenna entry loaded for (\w+)")
SATELLITE = re.compile(r"[GRECJI]\d\d$")


def trim_atx(source, target, drop):
    """Copy an ANTEX file without the dropped satellites; return those kept."""
    lines = source.read_text(encoding="utf-8", errors="replace").splitlines(keepends=True)
    kept, block, out = set(), [], []
    in_header = True
    for line in lines:
        if in_header:
            out.append(line)
            in_header = "END OF HEADER" not in line
            continue
        block.append(line)
        if "END OF ANTENNA" not in line:
            continue
        serial = next(item for item in block if "TYPE / SERIAL NO" in item)[20:40].strip()
        is_sat = SATELLITE.match(serial) is not None
        if not is_sat or (drop != "all" and serial[0] not in drop):
            out.extend(block)
            if is_sat:
                kept.add(serial)
        block = []
    target.write_text("".join(out), encoding="utf-8")
    return kept


def used_satellites(stat):
    """Return the satellites with a valid $SAT record."""
    used = set()
    with stat.open(encoding="utf-8") as f:
        for line in f:
            fields = line.split(",")
            if fields[0] == "$SAT" and fields[9] == "1":
                used.add(fields[3])
    return used


def main():
    """Run mrtk post and compare the satellites named with those used."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--atx", type=Path, help="ANTEX file to trim")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--drop", help="system letters to leave out, or 'all'")
    group.add_argument("--no-file", action="store_true", help="configure no antenna file")
    parser.add_argument("--work", type=Path, required=True, help="directory for the files written")
    parser.add_argument("command", nargs="+", help="mrtk post and its arguments")
    args = parser.parse_args()
    if args.drop and not args.atx:
        parser.error("--drop needs --atx")

    args.work.mkdir(parents=True, exist_ok=True)
    pos = args.work / "out.pos"
    stat = args.work / "out.pos.stat"
    overlay = args.work / "atx.toml"
    for path in (pos, stat):
        path.unlink(missing_ok=True)

    kept, atx = set(), ""
    if args.drop:
        atx = (args.work / "trimmed.atx").resolve().as_posix()
        kept = trim_atx(args.atx, Path(atx), args.drop)
    overlay.write_text(f'[files]\nsatellite_atx = "{atx}"\n', encoding="utf-8")

    binary, subcommand, *rest = args.command
    # The overlay goes last: a later -k wins.
    split = max((i + 2 for i, arg in enumerate(rest) if arg == "-k"), default=0)
    extra = ["-k", str(overlay), "-y", "2", "-o", str(pos)]
    run = subprocess.run(
        [binary, subcommand, *rest[:split], *extra, *rest[split:]],
        capture_output=True,
        text=True,
        errors="replace",
        check=False,
    )
    if run.returncode != 0:
        print(f"FAIL: mrtk exited with {run.returncode}\n{run.stderr[-2000:]}")
        return 1
    if not stat.exists():
        print(f"FAIL: no status file {stat}")
        return 1

    named = Counter(WARNING.findall(run.stderr))
    used = used_satellites(stat)
    expected = set() if args.no_file else used - kept
    print(f"used {len(used)}: {' '.join(sorted(used))}")
    print(f"named {len(named)}: {' '.join(sorted(named))}")

    ok = True
    if not used:
        print("FAIL: the solution uses no satellite")
        ok = False
    if args.drop and not expected:
        print("FAIL: every satellite used has an antenna entry, nothing is tested")
        ok = False
    if set(named) != expected:
        print(
            f"FAIL: missing {sorted(expected - set(named))}, extra {sorted(set(named) - expected)}"
        )
        ok = False
    repeated = sorted(sat for sat, count in named.items() if count > 1)
    if repeated:
        print(f"FAIL: named more than once: {repeated}")
        ok = False
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
