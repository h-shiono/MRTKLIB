#!/usr/bin/env python3
"""check_sim_position.py - Positions from simulated observations vs the station truth.

`mrtk sim` writes observations of stations whose coordinates are given. When
`mrtk post` models exactly what the simulator composed, the position it finds
is the given one, up to the rounding of the observation file. This script
compares a .pos file (ECEF output) with the station file of the simulation.

Checks
------
  epochs   every epoch of the observation file has a solution
  ns       every solution uses all satellites of its epoch: a simulator that
           drops a signal or a satellite still gives the right position
  mean     the mean offset per ECEF component is within --max-mean-mm: a
           modelling difference shows here first, the rounding averages out
  3D       the largest 3D offset is within --max-3d-mm
  phase    with --phase-equals-code, the phase of every signal times its
           wavelength is the code of that signal within --max-phase-mm: true
           while the simulator adds neither an ambiguity nor a bias, and the
           only check of the phase columns, which positioning does not read
"""

import argparse
import csv
import math
import sys

C_LIGHT = 299792458.0


def read_obs_epochs(path):
    """Return {epoch string: number of satellites} of a RINEX 3 observation file."""
    epochs = {}
    with open(path) as fp:
        for line in fp:
            if line.startswith(">"):
                f = line[1:].split()
                key = "{}/{}/{} {}:{}:{:06.3f}".format(f[0], f[1], f[2], f[3], f[4], float(f[5]))
                epochs[key] = int(f[7])
    return epochs


def read_phase_minus_code(path):
    """Return the largest |L * wavelength - C| (m) over the GPS records and their count."""
    freq = {"1": 1575.42e6, "2": 1227.60e6, "5": 1176.45e6}
    types = []
    worst, n = 0.0, 0
    with open(path) as fp:
        for line in fp:
            if line[60:].startswith("SYS / # / OBS TYPES") and line[0] == "G":
                types = line[7:60].split()
            if "END OF HEADER" in line:
                break
        for line in fp:
            if not line.startswith("G"):
                continue
            val = {}
            for i, t in enumerate(types):
                field = line[3 + 16 * i : 17 + 16 * i].strip()
                if field:
                    val[t] = float(field)
            for t, phase in val.items():
                if t[0] == "L" and "C" + t[1:] in val:
                    worst = max(worst, abs(phase * C_LIGHT / freq[t[1]] - val["C" + t[1:]]))
                    n += 1
    return worst, n


def read_pos(path):
    """Return {epoch string: (x, y, z, ns)} of a .pos file in ECEF format."""
    sol = {}
    with open(path) as fp:
        for line in fp:
            if line.startswith("%") or not line.strip():
                continue
            f = line.split()
            sol[f[0] + " " + f[1]] = (float(f[2]), float(f[3]), float(f[4]), int(f[6]))
    return sol


def main():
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
        "--phase-equals-code", action="store_true", help="require phase x wavelength = code"
    )
    p.add_argument(
        "--max-phase-mm", type=float, default=1.0, help="bound of |phase x wavelength - code|"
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

    missing = sorted(set(obs) - set(sol))
    if not obs or missing:
        print(
            f"FAIL: {len(missing)} of {len(obs)} observation epochs have no solution (first: {missing[:1]})"
        )
        ok = False
    short = [t for t in obs if t in sol and sol[t][3] != obs[t]]
    if short:
        t = short[0]
        print(
            f"FAIL: {len(short)} solutions do not use every satellite (first: {t}, {sol[t][3]} of {obs[t]})"
        )
        ok = False
    if not sol:
        sys.exit("FAIL: no solution")

    diff = [[v[i] - ref[i] for i in range(3)] for v in sol.values()]
    mean = [sum(d[i] for d in diff) / len(diff) * 1e3 for i in range(3)]
    max3d = max(math.sqrt(sum(c * c for c in d)) for d in diff) * 1e3
    print(f"{args.station}: {len(sol)} epochs, {sum(obs.values())} satellite records")
    print(
        f"  mean offset x/y/z : {mean[0]:+.3f} {mean[1]:+.3f} {mean[2]:+.3f} mm (bound {args.max_mean_mm})"
    )
    print(f"  largest 3D offset : {max3d:.3f} mm (bound {args.max_3d_mm})")
    if max(abs(m) for m in mean) > args.max_mean_mm:
        print("FAIL: mean offset")
        ok = False
    if max3d > args.max_3d_mm:
        print("FAIL: 3D offset")
        ok = False
    if args.phase_equals_code:
        worst, n = read_phase_minus_code(args.obs)
        print(
            f"  phase - code      : {worst * 1e3:.3f} mm at most over {n} pairs (bound {args.max_phase_mm})"
        )
        if n != 2 * sum(obs.values()) or worst * 1e3 > args.max_phase_mm:
            print("FAIL: phase")
            ok = False
    print("PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
