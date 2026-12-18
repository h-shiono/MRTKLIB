#!/usr/bin/env python3
"""craft_sim_inputs.py - Edited copies of orbit and clock files for the tests of `mrtk sim`.

The test data has every GPS satellite healthy, with a broadcast record and a
clock at every epoch. The cases `mrtk sim` must handle otherwise are made from
it at test time, so that no edited product is stored:

  nav_edit.rnx   the navigation file without the records of --drop-nav and with
                 the health of --unhealthy set to 63
  clk_gap.clk    the clock file without the records of --clk-gap SAT START END
                 (inclusive, hh:mm:ss)
  sp3_a.sp3, sp3_b.sp3, clk_a.clk, clk_b.clk
                 the orbit and the clock file cut in two at --split hh:mm:ss:
                 the epochs before it and the epochs from it on
"""

import argparse
import os
import sys

GPS_NAV_LINES = 8  # lines of a GPS LNAV record in RINEX 3
HEALTH_LINE, HEALTH_COL = 6, 23  # the health is the second field of the seventh line


def seconds(hms):
    """Return the seconds of day of hh:mm:ss."""
    h, m, s = hms.split(":")
    return int(h) * 3600 + int(m) * 60 + float(s)


def edit_nav(src, dst, drop, unhealthy):
    """Write a navigation file without some satellites and with others unhealthy."""
    with open(src) as fp:
        lines = fp.readlines()
    out, i, ndrop, nflag = [], 0, 0, 0
    while i < len(lines):
        sat = lines[i][:3]
        if lines[i][:1] == "G" and lines[i][3] == " " and sat in drop:
            i += GPS_NAV_LINES
            ndrop += 1
            continue
        if lines[i][:1] == "G" and lines[i][3] == " " and sat in unhealthy:
            rec = lines[i : i + GPS_NAV_LINES]
            line = rec[HEALTH_LINE]
            rec[HEALTH_LINE] = line[:HEALTH_COL] + " 6.300000000000e+01" + line[HEALTH_COL + 19 :]
            out += rec
            i += GPS_NAV_LINES
            nflag += 1
            continue
        out.append(lines[i])
        i += 1
    with open(dst, "w") as fp:
        fp.writelines(out)
    return ndrop, nflag


def clk_seconds(line):
    """Return the seconds of day of a data line of a RINEX clock file."""
    f = line[8:].split()
    return int(f[3]) * 3600 + int(f[4]) * 60 + float(f[5])


def read_clk(src):
    """Return the header lines and the data lines of a RINEX clock file."""
    with open(src) as fp:
        lines = fp.readlines()
    end = next(i for i, line in enumerate(lines) if "END OF HEADER" in line) + 1
    return lines[:end], lines[end:]


def read_sp3(src):
    """Return the header lines and the epoch blocks [(seconds of day, lines)] of an SP3 file."""
    with open(src) as fp:
        lines = fp.readlines()
    first = next(i for i, line in enumerate(lines) if line.startswith("*  "))
    blocks = []
    for line in lines[first:]:
        if line.startswith("EOF"):
            break
        if line.startswith("*  "):
            f = line.split()
            blocks.append((int(f[4]) * 3600 + int(f[5]) * 60 + float(f[6]), []))
        blocks[-1][1].append(line)
    return lines[:first], blocks


def main():
    """Write the edited files; return 1 when an edit finds nothing to change."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--nav", required=True, help="RINEX 3 navigation file")
    ap.add_argument("--sp3", required=True, help="SP3 file")
    ap.add_argument("--clk", required=True, help="RINEX clock file")
    ap.add_argument("--out", required=True, help="output directory")
    ap.add_argument(
        "--drop-nav", action="append", default=[], help="satellite to remove from the nav file"
    )
    ap.add_argument("--unhealthy", action="append", default=[], help="satellite to mark unhealthy")
    ap.add_argument(
        "--clk-gap", nargs=3, metavar=("SAT", "START", "END"), help="clock records to remove"
    )
    ap.add_argument(
        "--split", required=True, help="time of day that cuts the SP3 and clock files in two"
    )
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    ndrop, nflag = edit_nav(
        args.nav, os.path.join(args.out, "nav_edit.rnx"), args.drop_nav, args.unhealthy
    )
    if (args.drop_nav and not ndrop) or (args.unhealthy and not nflag):
        print("no record of the satellites to edit in " + args.nav)
        return 1

    header, data = read_clk(args.clk)
    if args.clk_gap:
        sat, t1, t2 = args.clk_gap[0], seconds(args.clk_gap[1]), seconds(args.clk_gap[2])
        kept = [x for x in data if not (x.startswith("AS " + sat) and t1 <= clk_seconds(x) <= t2)]
        if len(kept) == len(data):
            print("no clock record of {} to remove in {}".format(sat, args.clk))
            return 1
        with open(os.path.join(args.out, "clk_gap.clk"), "w") as fp:
            fp.writelines(header + kept)

    cut = seconds(args.split)
    parts = ([x for x in data if clk_seconds(x) < cut], [x for x in data if clk_seconds(x) >= cut])
    sp3_header, blocks = read_sp3(args.sp3)
    sp3_parts = ([b for b in blocks if b[0] < cut], [b for b in blocks if b[0] >= cut])
    if not all(parts) or not all(sp3_parts):
        print("the split leaves a file without records")
        return 1
    for name, part, sp3_part in zip("ab", parts, sp3_parts, strict=True):
        with open(os.path.join(args.out, "clk_{}.clk".format(name)), "w") as fp:
            fp.writelines(header + part)
        with open(os.path.join(args.out, "sp3_{}.sp3".format(name)), "w") as fp:
            fp.writelines(sp3_header + [line for b in sp3_part for line in b[1]] + ["EOF\n"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
