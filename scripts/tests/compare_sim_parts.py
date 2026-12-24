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
            those stations, and the arcs and the outages with an epoch in the
            span, with the bounds they have in the whole dataset. A table with
            a rate has the rows from the last grid point at least 0.1 s before
            the first observation epoch of the part to the first one at or
            after its last epoch, iode_changes.csv the changes within the rows
            of sat_orbit_clock.csv, and any other table with an epoch the rows
            inside the span
  rows      every observation of the part, and of the whole dataset, lies
            between two rows of each table with a rate (or on one): at its
            transmit time, from the pseudorange, in sat_orbit_clock.csv, and
            at its epoch in the others. This does not use the rule above.
            --expect-open says how many observations of the whole dataset do
            not, which happens next to a gap of the truth
  rinex     the observation records of each station are those of the whole
            dataset inside the span, byte for byte; the header is the same
            except for the first and the last observation time
  manifest  equal to the manifest of the whole dataset except for `subset` and
            the list of observation files

Check with --union, for the parts together
------------------------------------------
  union     the rows of the parts, without duplicates, are the rows of the
            whole dataset, and so are the observation records. A table with a
            rate shorter than half the observation interval can have rows that
            no part holds: --expect-absent says at how many epochs
"""

import argparse
import csv
import datetime
import json
import math
import os
import sys

C_LIGHT = 299792458.0

errors = []

# tables written on a grid, and the key of their rate in table_rates_s
GRID_TABLES = {
    "sat_orbit_clock.csv": "sat_orbit_clock",
    "sat_bias.csv": "sat_bias",
    "rcv_bias.csv": "rcv_bias",
    "tropo.csv": "tropo",
    "iono.csv": "iono",
}
# columns that name what a row of these tables belongs to, next to the epoch
GRID_KEYS = {
    "sat_orbit_clock.csv": ("sat",),
    "sat_bias.csv": ("sat",),
    "rcv_bias.csv": ("station",),
    "tropo.csv": ("station",),
    "iono.csv": ("station", "sat"),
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
    return (first - 100) // rate * rate, -(-last // rate) * rate


def grid_index(man, table, header, rows):
    """Return {(station or sat, ...): {grid point (ms)}} of a table with a rate."""
    cols = [header.index(c) for c in GRID_KEYS[table]]
    epoch, index, ms = header.index("epoch"), {}, {}
    for row in rows:
        t = row[epoch]
        if t not in ms:
            ms[t] = offset_ms(man, t)
        index.setdefault(tuple(row[c] for c in cols), set()).add(ms[t])
    return index


def observations(man, obs, sat_clk):
    """Return (station, sat, epoch, transmit time) of the records of a dataset, times in ms."""
    out = []
    for name, (header, blocks) in obs.items():
        sta = os.path.basename(name)[:-4]
        types = next(x for x in header if "OBS TYPES" in x)[6:60].split()
        col = 3 + 16 * next(i for i, t in enumerate(types) if t[0] == "C")
        for epoch, text in blocks.items():
            t = offset_ms(man, epoch)
            for line in text.splitlines()[1:]:
                # the pseudorange is c times the epoch tag minus the time of
                # the satellite clock at the transmission
                sat = line[:3]
                tau = float(line[col : col + 14]) / C_LIGHT + sat_clk[sat]
                out.append((sta, sat, t, t - 1e3 * tau))
    return out


def check_enclosed(man, path, obs, part, whole):
    """Check that the rows around every observation are in the tables of a dataset.

    part and whole hold the grid_index() of the tables. Return the number of
    observations without a row on both sides in the whole dataset either: next
    to a gap of the truth, or at the horizon for iono.csv.
    """
    total = 0
    for table, index in part.items():
        rate = round(man["table_rates_s"][GRID_TABLES[table]] * 1e3)
        lost, open_ = 0, 0
        for sta, sat, t, tx in obs:
            key = tuple({"station": sta, "sat": sat}[c] for c in GRID_KEYS[table])
            tq = tx if table == "sat_orbit_clock.csv" else t
            need = {math.floor(tq / rate) * rate, math.ceil(tq / rate) * rate}
            if not need <= index.get(key, set()):
                if need <= whole[table].get(key, set()):
                    lost += 1
                else:
                    open_ += 1
        if lost:
            fail(
                "{}: {} misses a row next to {} of {} observations that the whole dataset "
                "has".format(path, table, lost, len(obs))
            )
        total += open_
    return total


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
    if table == "outages.csv":
        # the end is not included, and a reset without a lost epoch acts on the
        # first observation epoch at or after it
        interval = round(man["period"]["interval_s"] * 1e3)
        first, last = (-(-offset_ms(man, subset[x]) // interval) for x in ("start", "end"))
        begin, end = (-(-offset_ms(man, val[x]) // interval) for x in ("start", "end"))
        return begin < last and max(begin, end - 1) >= first
    if "start" in val:  # arcs.csv: an arc with an epoch in the span, bounds inclusive
        return val["start"] < subset["end"] and val["end"] >= subset["start"]
    return True


def main():
    """Compare the parts with the whole dataset; return 1 when a check fails."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("whole", help="dataset of a run of the whole configuration")
    ap.add_argument("parts", nargs="+", help="datasets of partial runs")
    ap.add_argument("--union", action="store_true", help="the parts together are the whole dataset")
    ap.add_argument(
        "--expect-absent",
        action="append",
        default=[],
        metavar="TABLE=N",
        help="with --union: number of grid epochs of a table whose rows no part holds",
    )
    ap.add_argument(
        "--expect-open",
        type=int,
        default=0,
        metavar="N",
        help="number of observations of the whole dataset that are not between two rows",
    )
    args = ap.parse_args()
    absent = {k: int(v) for k, v in (x.split("=") for x in args.expect_absent)}

    man = read_manifest(args.whole)
    if man.get("status") != "complete" or man["subset"]["partial"]:
        fail("{}: not a complete dataset of the whole configuration".format(args.whole))
    whole_tab = {t: read_table(os.path.join(args.whole, t)) for t in man["tables"]}
    whole_obs = {
        f: read_rinex(os.path.join(args.whole, f)) for f in man["observation_outputs"][0]["files"]
    }
    whole_idx = {t: grid_index(man, t, *whole_tab[t]) for t in GRID_TABLES if t in whole_tab}
    header, rows = whole_tab["sat_orbit_clock.csv"]
    sat_clk = {r[header.index("sat")]: float(r[header.index("clk_s")]) for r in rows}
    nopen = check_enclosed(
        man, args.whole, observations(man, whole_obs, sat_clk), whole_idx, whole_idx
    )
    if nopen != args.expect_open:
        fail(
            "{}: {} observations are not between two rows of a table, {} expected".format(
                args.whole, nopen, args.expect_open
            )
        )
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

        part_idx, part_obs = {}, {}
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
            if name in GRID_TABLES:
                part_idx[name] = grid_index(man, name, ph, pr)
        for name in files:
            if name not in whole_obs:
                fail("{}: {} is not a file of the whole dataset".format(part, name))
                continue
            header, blocks = part_obs[name] = read_rinex(os.path.join(part, name))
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
        check_enclosed(man, part, observations(man, part_obs, sat_clk), part_idx, whole_idx)
        print(
            "{}: {} stations, {} to {}".format(part, len(sub["stations"]), sub["start"], sub["end"])
        )

    for name, (header, rows) in whole_tab.items():
        if not args.union:
            break
        left = set(rows) - union_tab[name]
        nleft = len({r[header.index("epoch")] for r in left}) if name in GRID_TABLES else len(left)
        if union_tab[name] - set(rows) or nleft != absent.get(name, 0):
            fail(
                "{}: the rows of the parts together are not those of the whole dataset: {} epochs "
                "or rows in no part, {} expected".format(name, nleft, absent.get(name, 0))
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
