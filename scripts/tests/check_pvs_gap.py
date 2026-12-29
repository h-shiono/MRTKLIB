#!/usr/bin/env python3
"""PPP keeps its ambiguities through a short gap of the corrections (#764).

``cut`` removes the messages of DURATION seconds from a .sbs file, START
seconds after its first message. ``check`` compares the solution made with the
cut file with the one of the whole file, over the epochs after the gap: with
the ambiguities kept the two are the same to centimetres; when they are dropped
the filter converges again and they differ by decimetres to metres.

``slip`` writes the observations with a slip of 4 cycles on L1 and 3 on the
second frequency, which the geometry-free and Melbourne-Wubbena tests do not
see, at each TIME for the satellites given. The loss-of-lock indicators are set
and the codes are missing in that epoch, so the bias cannot be set again there
and the slip must be remembered. ``--second-only`` leaves L1 alone.
``--no-code none`` keeps the codes, ``--no-code all`` removes those of every
satellite in the epoch, so that there is no single point position.

Usage:
    check_pvs_gap.py cut IN.sbs OUT.sbs --start S --duration S
    check_pvs_gap.py slip IN.obs OUT.obs --at HH:MM:SS [HH:MM:SS ...] --sats G18 E10 ...
                     [--second-only] [--no-code none|all]
    check_pvs_gap.py check CUT.pos WHOLE.pos (--after HH:MM:SS | --before HH:MM:SS) --max-rms M
"""

import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _geo import blh2xyz  # noqa: E402


def cut(args):
    with open(args.infile) as f:
        lines = f.readlines()
    t0 = float(lines[0].split()[1]) + args.start
    kept = [ln for ln in lines if not t0 <= float(ln.split()[1]) < t0 + args.duration]
    if len(kept) == len(lines):
        sys.exit("FAIL: no message in the gap")
    with open(args.outfile, "w") as f:
        f.writelines(kept)
    print(f"removed {len(lines) - len(kept)} of {len(lines)} messages")


def slip(args):
    types, hour, n = {}, None, 0
    out, header = [], True
    with open(args.infile) as f:
        for ln in f:
            if header:
                if "SYS / # / OBS TYPES" in ln and ln[0] != " ":
                    types[ln[0]] = ln[6:60].split()
                header = "END OF HEADER" not in ln
            elif ln[0] == ">":
                p = ln.split()
                hour = f"{int(p[4]):02d}:{int(p[5]):02d}:{int(float(p[6])):02d}"
            elif ln[:3] in args.sats or (args.no_code == "all" and hour in args.at):
                done = sum(hour >= t for t in args.at) if ln[:3] in args.sats else 0
                ln = ln.rstrip("\n").ljust(3 + 16 * len(types[ln[0]]))
                for k, code in enumerate(types[ln[0]]):
                    a = 3 + 16 * k
                    fld = ln[a : a + 16]
                    slips = done and not (args.second_only and code[1] == "1")
                    if code[0] == "L" and slips and fld[:14].strip():
                        value = float(fld[:14]) + done * (4 if code[1] == "1" else 3)
                        fld = f"{value:14.3f}{'1' if hour in args.at else fld[14]}{fld[15]}"
                        n += hour in args.at
                    elif code[0] == "C" and hour in args.at and args.no_code != "none":
                        fld = " " * 16
                    ln = ln[:a] + fld + ln[a + 16 :]
                ln = ln.rstrip() + "\n"
            out.append(ln)
    expected = (1 if args.second_only else 2) * len(args.at) * len(args.sats)
    if n != expected:
        sys.exit(f"FAIL: {n} phases slipped, expected {expected}")
    with open(args.outfile, "w") as f:
        f.writelines(out)
    print(f"{n} phases slipped")


def read_pos(path):
    """{time of day string: ECEF position} of a .pos file in llh degrees."""
    out = {}
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if not ln.startswith("%") and len(p) > 5:
                out[p[1]] = blh2xyz(float(p[2]), float(p[3]), float(p[4]))
    return out


def check(args):
    pos, ref = read_pos(args.cut), read_pos(args.whole)
    # The flagged epoch itself belongs to the later side of a slip.
    if args.before is not None:
        window = f"before {args.before}"
        times = [t for t in sorted(pos) if t in ref and t < args.before]
    else:
        window = f"after {args.after}"
        times = [t for t in sorted(pos) if t in ref and t >= args.after]
    diff = [math.dist(pos[t], ref[t]) for t in times]
    if len(diff) < args.min_epochs:
        sys.exit(f"FAIL: {len(diff)} common epochs {window}, expected {args.min_epochs}")
    rms = math.sqrt(sum(d * d for d in diff) / len(diff))
    print(f"{window}: {len(diff)} epochs, 3D difference rms {rms:.3f} m, max {max(diff):.3f} m")
    if rms > args.max_rms:
        sys.exit(f"FAIL: rms {rms:.3f} m > {args.max_rms} m")
    print("PASS")


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("cut")
    p.add_argument("infile")
    p.add_argument("outfile")
    p.add_argument("--start", type=float, required=True)
    p.add_argument("--duration", type=float, required=True)
    p.set_defaults(func=cut)
    p = sub.add_parser("slip")
    p.add_argument("infile")
    p.add_argument("outfile")
    p.add_argument("--at", nargs="+", required=True)
    p.add_argument("--sats", nargs="+", required=True)
    p.add_argument("--second-only", action="store_true")
    p.add_argument("--no-code", choices=("none", "slipped", "all"), default="slipped")
    p.set_defaults(func=slip)
    p = sub.add_parser("check")
    p.add_argument("cut")
    p.add_argument("whole")
    window = p.add_mutually_exclusive_group(required=True)
    window.add_argument("--after", help="at or after this epoch")
    window.add_argument("--before", help="strictly before this epoch (backward pass)")
    p.add_argument("--max-rms", type=float, required=True)
    p.add_argument("--min-epochs", type=int, default=1000)
    p.set_defaults(func=check)
    args = ap.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
