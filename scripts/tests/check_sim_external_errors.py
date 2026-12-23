#!/usr/bin/env python3
"""check_sim_external_errors.py - External files that `mrtk sim` must refuse.

The file of an external component with its interpolation is the truth of that
component (docs/reference/sim-input.md section 2), so a value that is not in it
must stop the run and never be replaced by a guess. Each case changes one thing
in a set of valid files and expects the exit status 1 and a message that names
the cause. The cases without a message, and the one with a warning, expect a
dataset.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys


def lines_where(text, keep):
    """Return a CSV text with its header and the rows for which keep(fields) is true."""
    rows = text.splitlines(keepends=True)
    return rows[0] + "".join(r for r in rows[1:] if keep(r.rstrip("\n").split(",")))


def clock_of(epoch):
    """Return hh:mm:ss of an epoch."""
    return epoch[11:19]


# file, change of its text, message, change of the configuration
CASES = {
    "valid": (None, None, None),
    "later_start": (
        "iono.csv",
        lambda t: lines_where(t, lambda f: clock_of(f[0]) > "00:30:00"),
        r"iono.csv: no ionosphere for station ST01, satellite G\d\d at "
        r"2026-05-01T00:30:00.000: its first record is later",
    ),
    "earlier_end": (
        "tropo.csv",
        lambda t: lines_where(t, lambda f: clock_of(f[0]) < "00:40:00"),
        r"tropo.csv: no troposphere for station ST01 at 2026-05-01T00:39:01.000: "
        r"its last record is earlier",
    ),
    "satellite_missing": (
        "iono.csv",
        lambda t: lines_where(t, lambda f: f[1] != "ST02" or f[2] != "G14"),
        r"iono.csv: no ionosphere for station ST02, satellite G14 at "
        r"2026-05-01T00:30:00.000: the file has no record of it",
    ),
    "signal_missing": (
        "sat_phase_bias.csv",
        lambda t: lines_where(t, lambda f: f[2] != "L2W"),
        r"no sat_phase_bias for satellite G\d\d, signal L2W at .*: the file has no record of it",
    ),
    "gap": (
        "rcv_code_bias.csv",
        lambda t: lines_where(t, lambda f: clock_of(f[0]) != "00:35:00"),
        r"no rcv_code_bias for station ST01, signal L1C at 2026-05-01T00:34:31.000: "
        r"it is in a gap between two records",
    ),
    "cubic_segment": (
        "rcv_clock.csv",
        lambda t: lines_where(t, lambda f: clock_of(f[0]) not in ("00:30:30", "00:30:40")),
        r"no rcv_clock for station ST01 at 2026-05-01T00:30:01.000: "
        r"the cubic interpolation needs four records without a gap",
    ),
    "repeated_epoch": (
        "rcv_clock.csv",
        lambda t: t + [r for r in t.splitlines(keepends=True) if ",ST03," in r][-1],
        r"rcv_clock.csv:\d+: the epochs of a station, satellite and signal must increase",
    ),
    "header": (
        "tropo.csv",
        lambda t: t.replace("zwd_m", "ztd_m", 1),
        r"tropo.csv:1: the header is epoch,station,zwd_m,grad_n_m,grad_e_m",
    ),
    "columns": (
        "tropo.csv",
        lambda t: t.replace("\n", ",0\n").replace(",0\n", "\n", 1),
        r"tropo.csv:2: a row has the 5 fields",
    ),
    "value": (
        "iono.csv",
        lambda t: re.sub(r"[^,]*\n$", "nan\n", t),
        r"iono.csv:\d+: 'nan' is not a number",
    ),
    "epoch": (
        "iono.csv",
        lambda t: t.replace("2026-05-01T00:30:00.000", "2026-05-01 00:30:00", 1),
        r"iono.csv:2: '2026-05-01 00:30:00' is not a GPST time",
    ),
    "satellite": (
        "iono.csv",
        lambda t: t.replace(",G01,", ",X01,", 1),
        r"iono.csv:2: 'X01' is not a satellite",
    ),
    "satellite_number": (
        "iono.csv",
        lambda t: t.replace(",G01,", ",1.5,", 1),
        r"iono.csv:2: '1.5' is not a satellite",
    ),
    "satellite_tail": (
        "iono.csv",
        lambda t: t.replace(",G01,", ",G01x,", 1),
        r"iono.csv:2: 'G01x' is not a satellite",
    ),
    "station": (
        "iono.csv",
        lambda t: t.replace(",ST01,", ",ST 0!1,", 1),
        r"iono.csv:2: 'ST 0!1' is not a station name",
    ),
    # rows that the run does not use: their order is not checked
    "unused_rows": (
        "iono.csv",
        lambda t: t + "".join(r for r in t.splitlines(True) if ",FAR1," in r or ",E05," in r),
        None,
    ),
    # generated, with a warning that names the station and the smallest value
    "negative_wet": (
        "tropo.csv",
        lambda t: re.sub(r"(00:35:00.000,ST02,)[^,]*", r"\g<1>-0.0125", t),
        r"warning: station ST02: the zenith wet delay is negative at \d+ of 600 epochs, "
        r"smallest value -0.0125 m at 2026-05-01T00:35:00.000\n",
        [],
    ),
    # a part needs what it observes, and the receiver clock of the whole period
    "part_series": (
        "iono.csv",
        lambda t: lines_where(t, lambda f: "00:32:00" <= clock_of(f[0]) <= "00:37:00"),
        None,
        ["--span", "2026-05-01T00:33:10", "2026-05-01T00:36:00"],
    ),
    "part_clock": (
        "rcv_clock.csv",
        lambda t: lines_where(t, lambda f: "00:32:00" <= clock_of(f[0]) <= "00:37:00"),
        r"no rcv_clock for station ST01 at 2026-05-01T00:30:00.000: its first record is later",
        ["--span", "2026-05-01T00:33:10", "2026-05-01T00:36:00"],
    ),
    # above 75 degrees ST02 has no satellite in the first minutes: the generation of
    # the part ends before the epoch without a clock, and must not hide it
    "part_clock_end": (
        "rcv_clock.csv",
        lambda t: lines_where(t, lambda f: clock_of(f[0]) <= "00:35:00"),
        r"no rcv_clock for station ST02 at 2026-05-01T00:35:01.000: its last record is earlier",
        ["--stations", "ST02", "--span", "2026-05-01T00:30:00", "2026-05-01T00:31:00"],
        ("elevation_mask_deg = 10.0", "elevation_mask_deg = 75.0"),
    ),
    "signal": (
        "rcv_phase_bias.csv",
        lambda t: t.replace(",L1C,", ",C1C,", 1),
        r"rcv_phase_bias.csv:2: 'C1C' is not a signal",
    ),
    "nul": (
        "iono.csv",
        lambda t: t.replace(",G01,", ",G01\0,", 1),
        r"iono.csv: the file holds a NUL character",
    ),
    "no_record": (
        "iono.csv",
        lambda t: t.splitlines(keepends=True)[0],
        r"iono.csv: the file has no record",
    ),
    "datum_missing": (
        "sat_code_bias.csv",
        lambda t: lines_where(t, lambda f: f[1] != "G03" or f[2] != "L1W"),
        r"sat_code_bias.csv: satellite G03 has no bias of L1W, a signal of the clock datum",
    ),
    "datum_value": (
        "sat_code_bias.csv",
        lambda t: re.sub(r"(G05,L2W,)[^\n]*", r"\g<1>7.0", t, count=1),
        r"the biases of satellite G05 at 2026-05-01T00:30:00.000 do not satisfy the clock datum",
    ),
    "datum_epochs": (
        "sat_code_bias.csv",
        lambda t: lines_where(
            t, lambda f: f[1:3] != ["G05", "L2W"] or clock_of(f[0]) != "00:32:00"
        ),
        r"the biases of L1W and L2W of satellite G05 have different epochs",
    ),
    "parameter_station": (
        "multipath.toml",
        lambda t: t.replace("ST02", "ST20"),
        r"multipath.toml: 'stations.ST20' is not a station of the station file",
    ),
    "parameter_missing": (
        "multipath.toml",
        lambda t: t.replace("tau_s = 15\n", ""),
        r"multipath.toml: 'stations.ST02.tau_s' is required",
    ),
    "parameter_unknown": (
        "multipath.toml",
        lambda t: t.replace("tau_s = 15\n", "tau_s = 15\ntau = 1\n"),
        r"multipath.toml: 'stations.ST02.tau' is not a key of the specification",
    ),
    "parameter_no_default": (
        "multipath.toml",
        lambda t: t[t.index("[stations") :],
        r"multipath.toml: no table for station 'ST01' and no \[default\]",
    ),
    "parameter_negative": (
        "multipath.toml",
        lambda t: t.replace("0.5", "-0.5"),
        r"multipath.toml: 'default.code_sigma_m' must not be negative",
    ),
}


def main():
    """Run the cases; return 1 when one of them does not end as expected."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--mrtk", required=True, help="mrtk executable")
    ap.add_argument("--config", required=True, help="configuration that names the valid files")
    ap.add_argument("--inputs", required=True, help="directory of the valid files")
    ap.add_argument("--work", required=True, help="working directory, replaced")
    args = ap.parse_args()

    with open(args.config) as fp:
        config = fp.read()
    failed = 0
    shutil.rmtree(args.work, ignore_errors=True)
    for name, (file, change, message, *more) in CASES.items():
        options = more[0] if more else []
        setting = more[1] if len(more) > 1 else None
        work = os.path.join(args.work, name)
        shutil.copytree(args.inputs, os.path.join(work, "inputs"))
        if file:
            path = os.path.join(work, "inputs", file)
            with open(path) as fp:
                old = fp.read()
            new = change(old)
            if new == old:
                print("FAIL: {}: the case changes nothing".format(name))
                failed += 1
            with open(path, "w") as fp:
                fp.write(new)
        with open(os.path.join(work, "sim.toml"), "w") as fp:
            text = config.replace(args.inputs, "inputs")
            if setting:
                assert setting[0] in text, setting[0]
                text = text.replace(*setting)
            fp.write(text)
        run = subprocess.run(
            [args.mrtk, "sim", os.path.join(work, "sim.toml")] + options,
            capture_output=True,
            text=True,
        )
        if message is None:
            ok = run.returncode == 0
        else:
            ok = (
                run.returncode == int(not message.startswith("warning"))
                and re.search(message, run.stderr) is not None
            )
        # the receiver clock is checked before the dataset is started
        if file == "rcv_clock.csv" and os.path.exists(os.path.join(work, "out")):
            print("FAIL: {}: an output directory was written".format(name))
            ok = False
        print("{}: {}: {}".format("ok  " if ok else "FAIL", name, run.stderr.strip()[:300]))
        failed += not ok
    print("PASS" if not failed else "{} case(s) failed".format(failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
