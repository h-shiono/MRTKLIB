#!/usr/bin/env python3
"""check_sim_position.py - Positions from simulated observations vs the station truth.

`mrtk sim` writes observations of stations whose coordinates are given. When
`mrtk post` models exactly what the simulator composed, the position it finds
is the given one, up to the rounding of the observation file. This script
compares a .pos file (ECEF output) with the station file of the simulation.

Checks
------
  epochs   every epoch of the observation file has a solution. The time of a
           solution is the epoch minus the receiver clock that was estimated,
           so the two are matched within --max-clock-s
  ns       every solution uses all satellites of its epoch: a simulator that
           drops a signal or a satellite still gives the right position
  mean     the mean offset per ECEF component is within --max-mean-mm: a
           modelling difference shows here first, the rounding averages out
  3D       the largest 3D offset is within --max-3d-mm

Positioning reads the code only: the phase is checked by check_sim_truth.py.
"""

import argparse
import bisect
import csv
import math
import sys
from datetime import datetime


def read_obs_epochs(path):
    """Return {epoch: number of satellites} of a RINEX 3 observation file."""
    epochs = {}
    with open(path) as fp:
        for line in fp:
            if line.startswith(">"):
                f = line[1:].split()
                key = "{}/{}/{} {}:{}:{:06.3f}".format(f[0], f[1], f[2], f[3], f[4], float(f[5]))
                epochs[datetime.strptime(key, "%Y/%m/%d %H:%M:%S.%f")] = int(f[7])
    return epochs


def read_pos(path):
    """Return {time: (x, y, z, ns)} of a .pos file in ECEF format."""
    sol = {}
    with open(path) as fp:
        for line in fp:
            if line.startswith("%") or not line.strip():
                continue
            f = line.split()
            time = datetime.strptime(f[0] + " " + f[1], "%Y/%m/%d %H:%M:%S.%f")
            sol[time] = (float(f[2]), float(f[3]), float(f[4]), int(f[6]))
    return sol


def match_epochs(obs, sol, tol):
    """Return {observation epoch: solution time} for the solutions within tol seconds."""
    times = sorted(sol)
    pairs = {}
    for epoch in obs:
        i = bisect.bisect_left(times, epoch)
        near = [t for t in times[max(i - 1, 0) : i + 1] if abs((t - epoch).total_seconds()) <= tol]
        if near:
            pairs[epoch] = min(near, key=lambda t: abs((t - epoch).total_seconds()))
    return pairs


def main():
    """Compare a .pos file with the station truth; exit 1 when a check fails."""
    p = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    p.add_argument("--stations", required=True, help="station file of the simulation (CSV)")
    p.add_argument("--station", required=True, help="station name")
    p.add_argument("--obs", required=True, help="simulated RINEX observation file")
    p.add_argument(
        "--max-mean-mm", type=float, default=0.2, help="bound of the mean offset per component"
    )
    p.add_argument("--max-3d-mm", type=float, default=3.0, help="bound of the largest 3D offset")
    p.add_argument(
        "--max-clock-s", type=float, default=0.05, help="bound of epoch minus solution time"
    )
    p.add_argument("pos", help=".pos file of mrtk post, ECEF format")
    args = p.parse_args()

    with open(args.stations, newline="") as fp:
        rows = {r["station"]: r for r in csv.DictReader(fp)}
    if args.station not in rows:
        sys.exit(f"FAIL: station {args.station} is not in {args.stations}")
    ref = [float(rows[args.station][k]) for k in ("x_m", "y_m", "z_m")]

    obs = read_obs_epochs(args.obs)
    sol = read_pos(args.pos)
    ok = True

    pairs = match_epochs(obs, sol, args.max_clock_s)
    missing = sorted(set(obs) - set(pairs))
    if not obs or missing or len(set(pairs.values())) != len(pairs):
        print(
            f"FAIL: {len(missing)} of {len(obs)} observation epochs have no solution"
            f" (first: {missing[:1]})"
        )
        ok = False
    short = [t for t, ts in pairs.items() if sol[ts][3] != obs[t]]
    if short:
        t = short[0]
        print(
            f"FAIL: {len(short)} solutions do not use every satellite"
            f" (first: {t}, {sol[pairs[t]][3]} of {obs[t]})"
        )
        ok = False
    if not sol:
        sys.exit("FAIL: no solution")

    diff = [[v[i] - ref[i] for i in range(3)] for v in sol.values()]
    mean = [sum(d[i] for d in diff) / len(diff) * 1e3 for i in range(3)]
    max3d = max(math.sqrt(sum(c * c for c in d)) for d in diff) * 1e3
    print(f"{args.station}: {len(sol)} epochs, {sum(obs.values())} satellite records")
    print(
        f"  mean offset x/y/z : {mean[0]:+.3f} {mean[1]:+.3f} {mean[2]:+.3f} mm"
        f" (bound {args.max_mean_mm})"
    )
    print(f"  largest 3D offset : {max3d:.3f} mm (bound {args.max_3d_mm})")
    if max(abs(m) for m in mean) > args.max_mean_mm:
        print("FAIL: mean offset")
        ok = False
    if max3d > args.max_3d_mm:
        print("FAIL: 3D offset")
        ok = False
    print("PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
