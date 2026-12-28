#!/usr/bin/env python3
"""craft_sim_inputs.py - Edited copies of orbit and clock files for the tests of `mrtk sim`.

The test data has every GPS satellite healthy, with a broadcast record and a
clock at every epoch. The cases `mrtk sim` must handle otherwise are made from
it at test time, so that no edited product is stored:

  nav_edit.rnx   the navigation file without the records of --drop-nav and with
                 the health of --unhealthy set to 63
  clk_gap.clk    the clock file without the records of --clk-gap SAT START END
                 (inclusive, hh:mm:ss)
  clk_epochs.clk the clock file without the epochs of --clk-epochs START END
                 (inclusive): the records of all satellites and stations
  sp3_epochs.sp3 the orbit file without the epochs of --sp3-epochs START END
                 (inclusive)
  clk_far.clk, sp3_far.sp3
                 --far-gap CLK_END CLK_NEXT SP3_END: the clock file up to
                 CLK_END, whose records are repeated at CLK_NEXT, and the orbit
                 file up to SP3_END
  sp3_a.sp3, sp3_b.sp3, clk_a.clk, clk_b.clk
                 the orbit and the clock file cut in two at --split hh:mm:ss:
                 the epochs before it and the epochs from it on
  sp3_odd.sp3, sp3_even.sp3, clk_odd.clk, clk_even.clk
                 the orbit and the clock file cut in two by satellite: every
                 epoch is in both files, and each satellite in one of them
                 (in the SP3 file of the other half its position is the zero
                 that marks a missing one)
  sp3_shift.sp3, clk_shift.clk
                 the orbit and the clock file with every position moved by
                 1 km and every clock by 1 microsecond: read before the files
                 above, none of its values may be left in the result
  sp3_empty.sp3, clk_empty.clk
                 the headers alone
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


def sp3_position(line, shift_km=None):
    """Return a position line of an SP3 file moved along x, or marked missing without a shift."""
    if shift_km is None:
        return line[:4] + "{:14.6f}{:14.6f}{:14.6f}{:14.6f}".format(0, 0, 0, 999999.999999) + "\n"
    return line[:4] + "{:14.6f}".format(float(line[4:18]) + shift_km) + line[18:]


def clk_shift(line, shift_s):
    """Return a satellite clock line of a RINEX clock file with the clock moved."""
    f = line.split()
    end = line.index(f[9], line.index(f[7]) + len(f[7])) + len(f[9])
    value = "{:.12E}".format(float(f[9]) + shift_s)
    return line[: end - len(value)] + value + line[end:]


def clk_at(line, hms):
    """Return a data line of a RINEX clock file with another time of the same day."""
    f = line[8:].split()
    return line.replace(" ".join(f[3:6]), "{} {} {}.000000".format(*hms.split(":")), 1)


def write_overlap(out, clk_header, clk_data, sp3_header, blocks):
    """Write the files that repeat the epochs of the products; return 0 when a half is empty."""
    sats = sorted({line[1:4] for b in blocks for line in b[1] if line[0] == "P"})
    halves = {"odd": set(sats[0::2]), "even": set(sats[1::2])}
    as_lines = [x for x in clk_data if x.startswith("AS ")]
    for name, half in halves.items():
        clk = [x for x in as_lines if x.split()[1] in half]
        if not half or not clk:
            return 0
        sp3 = [
            x if x[0] != "P" or x[1:4] in half else sp3_position(x) for b in blocks for x in b[1]
        ]
        with open(os.path.join(out, "clk_{}.clk".format(name)), "w") as fp:
            fp.writelines(clk_header + clk)
        with open(os.path.join(out, "sp3_{}.sp3".format(name)), "w") as fp:
            fp.writelines(sp3_header + sp3 + ["EOF\n"])
    with open(os.path.join(out, "clk_shift.clk"), "w") as fp:
        fp.writelines(clk_header + [clk_shift(x, 1e-6) for x in as_lines])
    with open(os.path.join(out, "sp3_shift.sp3"), "w") as fp:
        # a position of zero marks a missing one and stays so
        lines = [
            sp3_position(x, 1.0) if x[0] == "P" and float(x[4:18]) else x
            for b in blocks
            for x in b[1]
        ]
        fp.writelines(sp3_header + lines + ["EOF\n"])
    with open(os.path.join(out, "clk_empty.clk"), "w") as fp:
        fp.writelines(clk_header)
    with open(os.path.join(out, "sp3_empty.sp3"), "w") as fp:
        fp.writelines(sp3_header + ["EOF\n"])
    return 1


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
        "--clk-epochs", nargs=2, metavar=("START", "END"), help="clock epochs to remove"
    )
    ap.add_argument(
        "--sp3-epochs", nargs=2, metavar=("START", "END"), help="orbit epochs to remove"
    )
    ap.add_argument(
        "--far-gap",
        nargs=3,
        metavar=("CLK_END", "CLK_NEXT", "SP3_END"),
        help="clock gap that ends long after the last orbit epoch",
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
    if args.clk_epochs:
        t1, t2 = map(seconds, args.clk_epochs)
        kept = [x for x in data if not t1 <= clk_seconds(x) <= t2]
        if len(kept) == len(data):
            print("no clock epoch to remove in " + args.clk)
            return 1
        with open(os.path.join(args.out, "clk_epochs.clk"), "w") as fp:
            fp.writelines(header + kept)
    if args.sp3_epochs:
        t1, t2 = map(seconds, args.sp3_epochs)
        kept = [b for b in blocks if not t1 <= b[0] <= t2]
        if len(kept) == len(blocks):
            print("no orbit epoch to remove in " + args.sp3)
            return 1
        with open(os.path.join(args.out, "sp3_epochs.sp3"), "w") as fp:
            fp.writelines(sp3_header + [line for b in kept for line in b[1]] + ["EOF\n"])
    if args.far_gap:
        t1, t2, t3 = map(seconds, args.far_gap)
        kept = [x for x in data if clk_seconds(x) <= t1]
        last = [clk_at(x, args.far_gap[1]) for x in kept if clk_seconds(x) == t1]
        far = [b for b in blocks if b[0] <= t3]
        if not last or t2 <= t1 or not far:
            print("no clock epoch at the start of the far gap, or no orbit epoch before its end")
            return 1
        with open(os.path.join(args.out, "clk_far.clk"), "w") as fp:
            fp.writelines(header + kept + last)
        with open(os.path.join(args.out, "sp3_far.sp3"), "w") as fp:
            fp.writelines(sp3_header + [line for b in far for line in b[1]] + ["EOF\n"])
    sp3_parts = ([b for b in blocks if b[0] < cut], [b for b in blocks if b[0] >= cut])
    if not all(parts) or not all(sp3_parts):
        print("the split leaves a file without records")
        return 1
    for name, part, sp3_part in zip("ab", parts, sp3_parts, strict=True):
        with open(os.path.join(args.out, "clk_{}.clk".format(name)), "w") as fp:
            fp.writelines(header + part)
        with open(os.path.join(args.out, "sp3_{}.sp3".format(name)), "w") as fp:
            fp.writelines(sp3_header + [line for b in sp3_part for line in b[1]] + ["EOF\n"])
    if not write_overlap(args.out, header, data, sp3_header, blocks):
        print("a half of the satellites has no record")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
