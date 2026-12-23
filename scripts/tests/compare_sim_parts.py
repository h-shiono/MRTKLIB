#!/usr/bin/env python3
"""compare_sim_parts.py - Parts of a dataset of `mrtk sim` against the whole dataset.

`mrtk sim --stations` and `--span` generate a part of the dataset that a
configuration defines (docs/reference/sim-input.md section 5). A part must hold
what a run of the whole configuration holds for it, whatever the order and the
division of the runs.

Checks, for every part
----------------------
  tables    each table is the table of the whole dataset reduced to the
            stations and the span of the part: rows with a station only of
            those stations, and the arcs with an epoch in the span, with the
            bounds they have in the whole dataset. A table with a rate has the
            rows from the last grid point before the first observation epoch
            of the part to the first one at or after its last epoch,
            iode_changes.csv the changes within the rows of
            sat_orbit_clock.csv, and any other table with an epoch the rows
            inside the span
  rinex     the observation records of each station are those of the whole
            dataset inside the span, byte for byte; the header is the same
            except for the first and the last observation time
  manifest  equal to the manifest of the whole dataset except for `subset` and
            the list of observation files

Check with --union, for the parts together
------------------------------------------
  union     the rows of the parts, without duplicates, are the rows of the
            whole dataset, and so are the observation records
"""

import argparse
import csv
import datetime
import json
import os
import sys

errors = []

# tables written on a grid, and the key of their rate in table_rates_s
GRID_TABLES = {
    "sat_orbit_clock.csv": "sat_orbit_clock",
    "sat_bias.csv": "sat_bias",
    "rcv_bias.csv": "rcv_bias",
    "tropo.csv": "tropo",
    "iono.csv": "iono",
}


def fail(msg):
    """Record a failed check."""
    errors.append(msg)
    print("FAIL: " + msg)


def read_manifest(path):
    """Return the manifest of a dataset."""
    with open(os.path.join(path, "manifest.json")) as fp:
        return json.load(fp)


def read_table(path):
    """Return the header and the rows of a CSV table as tuples."""
    with open(path, newline="") as fp:
        rows = list(csv.reader(fp))
    return tuple(rows[0]), [tuple(r) for r in rows[1:]]


def read_rinex(path):
    """Return the header lines and {epoch: record text} of a RINEX 3 observation file."""
    with open(path) as fp:
        lines = fp.readlines()
    end = next(i for i, line in enumerate(lines) if "END OF HEADER" in line) + 1
    blocks, epoch = {}, None
    for line in lines[end:]:
        if line.startswith(">"):
            f = line[1:].split()
            sec = float(f[5])
            epoch = "{}-{}-{}T{}:{}:{:02d}.{:03d}".format(
                f[0], f[1], f[2], f[3], f[4], int(sec), round((sec - int(sec)) * 1e3)
            )
            blocks[epoch] = ""
        blocks[epoch] += line
    header = [
        x for x in lines[:end] if "TIME OF FIRST OBS" not in x and "TIME OF LAST OBS" not in x
    ]
    return header, blocks


def offset_ms(man, epoch):
    """Milliseconds of an epoch string from the period start."""
    delta = datetime.datetime.fromisoformat(epoch) - datetime.datetime.fromisoformat(
        man["period"]["start"]
    )
    return round(delta.total_seconds() * 1e3)


def grid_range(man, subset, table):
    """First and last grid point (ms) of the rows a part has in a table with a rate."""
    interval = round(man["period"]["interval_s"] * 1e3)
    rate = round(man["table_rates_s"][GRID_TABLES[table]] * 1e3)
    first = -(-offset_ms(man, subset["start"]) // interval) * interval
    last = (-(-offset_ms(man, subset["end"]) // interval) - 1) * interval
    return -(-first // rate) * rate - rate, -(-last // rate) * rate


def in_part(man, table, header, row, subset):
    """Whether a row of a table of the whole dataset belongs to a part."""
    val = dict(zip(header, row, strict=True))
    if "station" in val and val["station"] not in subset["stations"]:
        return False
    if table in GRID_TABLES:
        first, last = grid_range(man, subset, table)
        return first <= offset_ms(man, val["epoch"]) <= last
    if table == "iode_changes.csv":
        # after the first row of sat_orbit_clock.csv, to the first observation
        # grid epoch at or after its last row
        interval = round(man["period"]["interval_s"] * 1e3)
        first, last = grid_range(man, subset, "sat_orbit_clock.csv")
        return first // interval < offset_ms(man, val["epoch"]) / interval <= -(-last // interval)
    if "epoch" in val:
        return subset["start"] <= val["epoch"] < subset["end"]
    if "start" in val:  # arcs.csv: an arc with an epoch in the span, bounds inclusive
        return val["start"] < subset["end"] and val["end"] >= subset["start"]
    return True


def main():
    """Compare the parts with the whole dataset; return 1 when a check fails."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("whole", help="dataset of a run of the whole configuration")
    ap.add_argument("parts", nargs="+", help="datasets of partial runs")
    ap.add_argument("--union", action="store_true", help="the parts together are the whole dataset")
    args = ap.parse_args()

    man = read_manifest(args.whole)
    if man.get("status") != "complete" or man["subset"]["partial"]:
        fail("{}: not a complete dataset of the whole configuration".format(args.whole))
    whole_tab = {t: read_table(os.path.join(args.whole, t)) for t in man["tables"]}
    whole_obs = {
        f: read_rinex(os.path.join(args.whole, f)) for f in man["observation_outputs"][0]["files"]
    }
    union_tab = {t: set() for t in man["tables"]}
    union_obs = {f: set() for f in whole_obs}

    for part in args.parts:
        pm = read_manifest(part)
        sub = pm["subset"]
        if pm.get("status") != "complete":
            fail("{}: the run that wrote the part did not finish".format(part))
        if not sub["partial"]:
            fail("{}: the subset of a part is not marked partial".format(part))
        skip = ("subset", "observation_outputs", "outputs")
        if {k: v for k, v in pm.items() if k not in skip} != {
            k: v for k, v in man.items() if k not in skip
        }:
            fail("{}: the manifest differs outside subset and the files".format(part))
        files = pm["observation_outputs"][0]["files"]
        if files != ["obs/{}.rnx".format(s) for s in sub["stations"]] or sub["stations"] != sorted(
            sub["stations"]
        ):
            fail("{}: the observation files are not those of the subset".format(part))

        for name, (header, rows) in whole_tab.items():
            ph, pr = read_table(os.path.join(part, name))
            want = [r for r in rows if in_part(man, name, header, r, sub)]
            if ph != header or pr != want:
                fail(
                    "{}: {} has {} rows, the whole dataset {} for this part".format(
                        part, name, len(pr), len(want)
                    )
                )
            union_tab[name] |= set(pr)
        for name in files:
            if name not in whole_obs:
                fail("{}: {} is not a file of the whole dataset".format(part, name))
                continue
            header, blocks = read_rinex(os.path.join(part, name))
            want = {e: b for e, b in whole_obs[name][1].items() if sub["start"] <= e < sub["end"]}
            if header != whole_obs[name][0]:
                fail("{}: the header of {} differs".format(part, name))
            if blocks != want:
                fail(
                    "{}: {} has {} epochs, the whole dataset {} in the span".format(
                        part, name, len(blocks), len(want)
                    )
                )
            union_obs[name] |= set(blocks.items())
        print(
            "{}: {} stations, {} to {}".format(part, len(sub["stations"]), sub["start"], sub["end"])
        )

    for name, (_, rows) in whole_tab.items():
        if args.union and union_tab[name] != set(rows):
            fail(
                "{}: the rows of the parts together are not those of the whole dataset".format(name)
            )
    for name, (_, blocks) in whole_obs.items():
        if args.union and union_obs[name] != set(blocks.items()):
            fail(
                "{}: the records of the parts together are not those of the whole dataset".format(
                    name
                )
            )

    nrow = sum(len(r) for _, r in whole_tab.values())
    nrec = sum(len(b) for _, b in whole_obs.values())
    print("{} table rows and {} observation epochs in {} parts".format(nrow, nrec, len(args.parts)))
    if errors:
        print("{} check(s) failed".format(len(errors)))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
