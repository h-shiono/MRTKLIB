#!/usr/bin/env python3
"""craft_sim_events.py - Schedules of slips and outages for the tests of `mrtk sim`.

Writes slips.csv, outages.csv, rise.csv (docs/reference/sim-input.md section 3.2)
and rcv_phase_bias.csv for the period 2026-05-01 00:26:00 to 01:05:00 and the
stations ST01 to ST03, and two pairs of schedules for a period with a gap of the
clock product (gap_all_*.csv, gap_one_*.csv). The rows are not in time order: the order has no
meaning. --reverse writes the same rows from the last to the first.

What the schedules hold is said next to the rows. rcv_phase_bias.csv has a step
at each receiver reset, to be read with `hold`: the way in which the bias of a
receiver changes at a reset.
"""

import argparse
import os

DAY = "2026-05-01T"

SLIPS = [
    # two signals at one epoch, one of them without the indicator
    ("00:32:00", "ST01", "G01", "L1C", "5", "true"),
    ("00:32:00", "ST01", "G01", "L2W", "random", "false"),
    # between two epochs: at the next one, 00:33:01
    ("00:33:00.400", "ST02", "*", "*", "random", "true"),
    # the same size on every satellite
    ("00:34:00", "ST02", "*", "L1C", "3", "false"),
    # an ambiguity far outside the range of a new one, and back
    ("00:35:00", "ST03", "G01", "*", "-1000000", "true"),
    ("00:36:00", "ST03", "G01", "*", "999999", "false"),
    # two epochs in a row, and the last epoch of the period
    ("00:50:01", "ST02", "G07", "L2W", "-1", "true"),
    ("00:50:00", "ST02", "G07", "L2W", "2", "true"),
    ("01:04:59", "ST02", "G02", "L1C", "11", "true"),
    # at the boundary of two parts
    ("00:52:16", "ST01", "G01", "*", "random", "false"),
    # not injected: the first epoch of an arc, at the period start and after an
    # outage or a reset, a satellite that is not tracked, a station in an outage
    ("00:26:00", "ST01", "*", "L2W", "7", "true"),
    ("00:40:00", "ST01", "G03", "L1C", "9", "true"),
    ("00:52:16", "ST03", "*", "L1C", "4", "true"),
    ("00:37:00", "ST01", "G32", "*", "random", "true"),
    ("00:45:30", "ST02", "*", "*", "random", "true"),
    # not used: outside the period, another station, system or signal
    ("00:25:59.900", "ST01", "*", "*", "random", "true"),
    ("01:05:00", "ST01", "*", "*", "random", "true"),
    ("00:32:00", "FAR1", "*", "*", "random", "true"),
    ("00:32:00", "ST01", "E05", "*", "random", "true"),
    ("00:32:00", "ST01", "*", "L5Q", "random", "true"),
]

# a schedule of its own, for a dataset without an outage at that time: G17 rises at
# ST02 at 00:26:16, the first epoch of its arcs, where a slip is not injected
RISE = [
    ("00:26:16", "ST02", "G17", "L1C", "5", "true"),
    ("00:26:17", "ST02", "G17", "L2W", "-6", "true"),
]

OUTAGES = [
    # G17 rises at ST02 during the first one, G10 sets there at the start of the
    # second one, and a reset follows the third one at once
    ("ST02", "00:26:10", "00:26:30", "maintenance"),
    ("ST02", "00:43:32", "00:43:40", "data_gap"),
    ("ST02", "00:45:00", "00:46:10.5", "maintenance"),
    ("ST02", "00:46:10.5", "00:46:10.5", "receiver_reset"),
    # resets without a lost epoch; G27 sets at ST03 at the epoch of the second one
    ("ST01", "00:40:00", "00:40:00", "receiver_reset"),
    ("ST03", "00:43:43", "00:43:43", "receiver_reset"),
    # a reset that takes time, with a start between two epochs
    ("ST03", "00:48:00.5", "00:48:20", "receiver_reset"),
    # around the boundary of two parts, and with its first epoch after it there
    ("ST02", "00:51:00", "00:53:00", "data_gap"),
    ("ST03", "00:52:00", "00:52:16", "data_gap"),
    # over the start and the end of the period
    ("ST03", "00:20:00", "00:26:05", "data_gap"),
    ("ST01", "01:04:30", "01:10:00", "maintenance"),
    # not used: at the period start, without an observation epoch, another station
    ("ST01", "00:26:00", "00:26:00", "receiver_reset"),
    ("ST03", "00:31:00.100", "00:31:00.900", "data_gap"),
    ("FAR1", "00:30:00", "00:40:00", "data_gap"),
]

# no satellite has a truth from 00:33:01 to 00:38:00 (dataset events_clkgap)
GAP_ALL_SLIPS = [
    # the last epoch before the gap: an arc of one epoch
    ("00:33:00", "ST01", "G01", "L1C", "5", "true"),
    # not injected: the first epoch without a truth, and the first one with it again
    ("00:33:01", "ST01", "*", "*", "random", "true"),
    ("00:38:01", "ST01", "*", "*", "random", "true"),
    ("00:38:02", "ST01", "G01", "L2W", "-3", "false"),
]
GAP_ALL_OUTAGES = [
    # resets at the first epoch without a truth and at the first one with it again
    ("ST02", "00:33:01", "00:33:01", "receiver_reset"),
    ("ST02", "00:38:01", "00:38:01", "receiver_reset"),
    # over the start and over the end of the gap
    ("ST03", "00:32:50", "00:35:00", "maintenance"),
    ("ST03", "00:37:00", "00:38:10", "data_gap"),
]
# G14 alone has no truth from 00:32:31 to 00:36:30 (dataset events_satgap)
GAP_ONE_SLIPS = [
    # every satellite but G14, whose arcs start there
    ("00:36:31", "ST01", "*", "*", "random", "true"),
    ("00:36:32", "ST01", "G14", "L1C", "4", "true"),
    ("00:34:00", "ST01", "G14", "L1C", "4", "true"),
]
GAP_ONE_OUTAGES = [
    # over the start of the gap, and over within it
    ("ST01", "00:32:00", "00:33:00", "data_gap"),
    # at its first epoch, and at the first one after it
    ("ST02", "00:32:31", "00:32:31", "receiver_reset"),
    ("ST02", "00:36:31", "00:36:31", "receiver_reset"),
    # the first epoch after the outage is the first one after the gap
    ("ST03", "00:36:00", "00:36:31", "maintenance"),
]

BIAS = [
    (epoch, sta, sig, value)
    for sta, steps in (
        ("ST01", (("00:26:00", 0.21, -0.35), ("00:40:00", -0.44, 0.12))),
        ("ST02", (("00:26:00", 0.05, 0.48), ("00:46:10.500", 0.31, -0.27))),
        ("ST03", (("00:26:00", -0.18, 0.09), ("00:43:43", 0.4, 0.33), ("00:48:20", 0.02, -0.5))),
    )
    # a series needs a record at or after the last epoch, also with `hold`
    for epoch, l1c, l2w in (*steps, ("01:05:00", *steps[-1][1:]))
    for sig, value in (("L1C", l1c), ("L2W", l2w))
]


def main():
    """Write the files."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", required=True, help="output directory")
    ap.add_argument("--reverse", action="store_true", help="write the schedules in reverse order")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)

    def write(name, header, rows):
        with open(os.path.join(args.out, name), "w", newline="") as fp:
            fp.write(header + "\n")
            fp.writelines(",".join(str(x) for x in row) + "\n" for row in rows)

    step = -1 if args.reverse else 1
    for name, slips in (
        ("slips.csv", SLIPS),
        ("rise.csv", RISE),
        ("gap_all_slips.csv", GAP_ALL_SLIPS),
        ("gap_one_slips.csv", GAP_ONE_SLIPS),
    ):
        write(
            name,
            "epoch,station,sat,signal,delta_n_cyc,lli",
            [(DAY + r[0], *r[1:]) for r in slips][::step],
        )
    for name, outages in (
        ("outages.csv", OUTAGES),
        ("gap_all_outages.csv", GAP_ALL_OUTAGES),
        ("gap_one_outages.csv", GAP_ONE_OUTAGES),
    ):
        write(
            name,
            "station,start,end,kind",
            [(r[0], DAY + r[1], DAY + r[2], r[3]) for r in outages][::step],
        )
    write(
        "rcv_phase_bias.csv",
        "epoch,station,signal,phase_bias_cyc",
        [(DAY + r[0], *r[1:]) for r in BIAS],
    )


if __name__ == "__main__":
    main()
