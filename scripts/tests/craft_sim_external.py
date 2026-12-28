#!/usr/bin/env python3
"""craft_sim_external.py - External inputs for the tests of `mrtk sim`.

Writes the files of docs/reference/sim-input.md section 3 in one of two ways:

  (default)       analytic series that vary fast enough for the interpolation
                  to matter, with their first record at the period start, so
                  that the cubic interpolation is one-sided there. The STEC is
                  negative for a part of the links. Rows of a station, a
                  satellite and a signal that the test does not simulate are
                  in the files as well: the simulator does not use them.
  --from-dataset  the truth tables of a dataset with builtin sources: the
                  dataset that these files give is the one they came from

Output: iono.csv, tropo.csv, rcv_clock.csv, sat_code_bias.csv,
sat_phase_bias.csv, rcv_code_bias.csv, rcv_phase_bias.csv, and in the first
way multipath.toml and noise.toml.
"""

import argparse
import csv
import math
import os
from datetime import datetime, timedelta

GAMMA = (1575.42 / 1227.60) ** 2
MULTIPATH = """# parameters of the stations of a test
[default]
code_sigma_m = 0.5
phase_sigma_m = 0.004
tau_s = 60.0
elevation_dependence = "none"

[stations.ST02]
code_sigma_m = 0.2
phase_sigma_m = 0.002
tau_s = 15
elevation_dependence = "cosecant"
"""
NOISE = """# parameters of the stations of a test
[default]
code_sigma_m = 0.25
phase_sigma_m = 0.002
elevation_dependence = "cosecant"

[stations.ST01]
code_sigma_m = 0.8
phase_sigma_m = 0.006
elevation_dependence = "none"
"""


def write(path, header, rows):
    """Write a CSV file."""
    with open(path, "w", newline="") as fp:
        out = csv.writer(fp, lineterminator="\n")
        out.writerow(header.split(","))
        out.writerows(rows)


def analytic(args):
    """Write the analytic series."""
    start = datetime.fromisoformat(args.start)
    stations = ["ST01", "ST02", "ST03", "FAR1"]
    sats = ["G{:02d}".format(i) for i in range(1, 33)] + ["E05"]

    def times(step):
        n = math.ceil(args.duration / step)
        for i in range(n + 1):
            yield i * step, (start + timedelta(seconds=i * step)).isoformat(timespec="milliseconds")

    write(
        os.path.join(args.out, "iono.csv"),
        "epoch,station,sat,stec_tecu",
        (
            (e, r, s, "{:.6f}".format(6.0 * math.sin(t / 97.0 + 1.7 * i + 0.9 * j) + 0.1 * j))
            for t, e in times(30)
            for i, r in enumerate(stations)
            for j, s in enumerate(sats)
        ),
    )
    write(
        os.path.join(args.out, "tropo.csv"),
        "epoch,station,zwd_m,grad_n_m,grad_e_m",
        (
            (
                e,
                r,
                "{:.6f}".format(0.15 + 0.03 * math.sin(t / 211.0 + i)),
                "{:.6f}".format(1e-3 * math.cos(t / 150.0 + i)),
                "{:.6f}".format(-5e-4 * (i + 1)),
            )
            for t, e in times(60)
            for i, r in enumerate(stations)
        ),
    )
    write(
        os.path.join(args.out, "rcv_clock.csv"),
        "epoch,station,clk_s",
        (
            (e, r, "{:.12e}".format(2e-6 * (i - 1) + 1e-7 * math.sin(t / 31.0 + i)))
            for t, e in times(10)
            for i, r in enumerate(stations)
        ),
    )

    def sat_code(t, j, sig):
        c1w = math.sin(1.1 * j) + 0.02 * math.sin(t / 200.0 + j)
        return {"L1W": c1w, "L2W": GAMMA * c1w, "L1C": c1w + 0.3 * math.cos(j)}[sig]

    write(
        os.path.join(args.out, "sat_code_bias.csv"),
        "epoch,sat,signal,code_bias_m",
        (
            (e, s, g, "{:.6f}".format(sat_code(t, j, g)))
            for t, e in times(120)
            for j, s in enumerate(sats)
            for g in ("L1C", "L1W", "L2W")
        ),
    )
    write(
        os.path.join(args.out, "sat_phase_bias.csv"),
        "epoch,sat,signal,phase_bias_cyc",
        (
            (e, s, g, "{:.6f}".format(0.4 * math.sin(t / 60.0 + j + 2 * k)))
            for t, e in times(30)
            for j, s in enumerate(sats)
            for k, g in enumerate(("L1C", "L2W", "L5Q"))
        ),
    )
    for name, col, amp in (
        ("rcv_code_bias", "code_bias_m", 0.5),
        ("rcv_phase_bias", "phase_bias_cyc", 0.3),
    ):
        write(
            os.path.join(args.out, name + ".csv"),
            "epoch,station,signal," + col,
            (
                (e, r, g, "{:.6f}".format(amp * math.cos(t / 80.0 + i + 3 * k)))
                for t, e in times(30)
                for i, r in enumerate(stations)
                for k, g in enumerate(("L1C", "L2W"))
            ),
        )
    for name, text in (("multipath.toml", MULTIPATH), ("noise.toml", NOISE)):
        with open(os.path.join(args.out, name), "w") as fp:
            fp.write(text)


def from_dataset(args):
    """Write the truth tables of a dataset as external files."""

    def table(name):
        with open(os.path.join(args.from_dataset, name), newline="") as fp:
            return list(csv.DictReader(fp))

    def convert(name, header, rows, keep=lambda r: True):
        cols = header.split(",")
        path = os.path.join(args.out, name)
        write(path, header, ([r[c] for c in cols] for r in rows if keep(r)))

    convert("iono.csv", "epoch,station,sat,stec_tecu", table("iono.csv"))
    convert("tropo.csv", "epoch,station,zwd_m,grad_n_m,grad_e_m", table("tropo.csv"))
    convert("rcv_clock.csv", "epoch,station,clk_s", table("rcv_clock.csv"))
    sat, rcv = table("sat_bias.csv"), table("rcv_bias.csv")
    convert("sat_code_bias.csv", "epoch,sat,signal,code_bias_m", sat)
    convert(
        "sat_phase_bias.csv", "epoch,sat,signal,phase_bias_cyc", sat, lambda r: r["role"] == "obs"
    )
    convert("rcv_code_bias.csv", "epoch,station,signal,code_bias_m", rcv)
    convert("rcv_phase_bias.csv", "epoch,station,signal,phase_bias_cyc", rcv)


def main():
    """Write the files."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", required=True, help="output directory")
    ap.add_argument("--start", help="period start (ISO 8601)")
    ap.add_argument("--duration", type=float, help="length of the period (s)")
    ap.add_argument("--from-dataset", help="dataset whose truth tables to convert")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    if args.from_dataset:
        from_dataset(args)
    else:
        analytic(args)


if __name__ == "__main__":
    main()
