#!/usr/bin/env python3
"""check_sim_truth.py - A dataset of `mrtk sim` against its own truth tables.

`mrtk sim` writes observations and the truth they were composed from
(docs/reference/sim-truth.md). This script rebuilds every observation from the
tables and compares it with the observation file. The geometry is computed
here, not taken from MRTKLIB: satellite positions are interpolated from
`sat_orbit_clock.csv`, the light time is iterated, and the Earth rotation
during the light time is applied as a rotation.

Checks
------
  manifest  the hashes of the configuration, of the inputs, of the outputs and
            of the parameters of the builtin models are the ones computed
            here. The hash of the configuration is rebuilt from the TOML file
            by the procedure of docs/reference/sim-input.md section 1.6 and
            from nothing of MRTKLIB; a real parameter is a real number in the
            JSON text
  tables    rows are sorted; a table with a rate has the rows from the last
            grid epoch at least 0.1 s before the first observation epoch to the
            first one at or after the last, except that the satellite tables have none
            between the two times of a --no-truth; the satellite code biases
            satisfy the clock
            datum; d_clk_m and d_radial, d_along, d_cross are truth minus
            broadcast as defined, computed from the other columns
  arcs      the epochs with an observation in each RINEX file are the arcs of
            `arcs.csv`, and the reasons agree with the bounds of the period
  mask      a satellite with a truth is observed at exactly the epochs at
            which its elevation, computed here, is above the elevation mask.
            The rows of `sat_orbit_clock.csv` stand for the truth: a gap of
            the truth that is shorter than the rate of that table leaves no
            row out, and this check would then fail a correct dataset
  obs       code and phase minus the model built from the tables: within the
            rounding when the noise is off, and distributed as the configured
            noise when it is on (mode final-product; in mode none the clock
            carries the broadcast form of the relativistic term, which the
            tables do not hold, so the bound is --max-none-m). No record may
            have its transmit time outside the rows of `sat_orbit_clock.csv`,
            unless --max-outside allows a share of them (next to a gap of the
            truth); those are left to the next check
  atmosphere
            tropo.csv and iono.csv are the builtin models of
            docs/reference/sim-input.md section 1.5, computed in
            sim_model.py, and iono.csv has the satellites above the horizon
  events    outages.csv, slips.csv, the reasons and the ambiguities of the arcs
            and the loss-of-lock indicators of the RINEX files are those that
            sim_model.py computes from the configuration: the schedule or the
            random numbers of the builtin models
  dd        double differences of the phase minus the modelled range are the
            double differences of `n_cyc`: integers that the biases and the
            clocks cancel out of, whatever the bias tables say

Options name what a dataset is expected to hold (a rise, an arc, a satellite
without a broadcast record), so that a test fails when its case is not there.
"""

import argparse
import csv
import hashlib
import json
import math
import os
import sys
import tomllib
from datetime import datetime

import numpy as np
import sim_model as model

C_LIGHT = 299792458.0
OMGE = 7.2921151467e-5
FREQ = {"1": 1575.42e6, "2": 1227.60e6}
RE_WGS84 = 6378137.0
FE_WGS84 = 1.0 / 298.257223563

# defaults of the builtin models (docs/reference/sim-input.md section 1.5)
DEFAULTS = {
    "rcv_clock": {"sigma_s": 3.0e-8, "tau_s": 3600.0},
    "sat_code_bias": {"sigma_m": 1.0, "intra_freq_sigma_m": 0.3},
    "rcv_code_bias": {"sigma_m": 1.0},
    "ionosphere": {"vtec_min_tecu": 5.0, "vtec_amplitude_tecu": 15.0},
    "troposphere": {"sigma_m": 0.02, "tau_s": 21600.0, "grad_n_m": 0.0, "grad_e_m": 0.0},
    "multipath": {
        "code_sigma_m": 0.3,
        "phase_sigma_m": 0.003,
        "tau_s": 100.0,
        "elevation_dependence": "none",
    },
    "noise": {"code_sigma_m": 0.3, "phase_sigma_m": 0.003, "elevation_dependence": "cosecant"},
    "slips": {
        "signal_rate_per_h": 0.02,
        "satellite_rate_per_h": 0.05,
        "station_rate_per_h": 0.01,
        "max_delta_cyc": 100,
        "lli_fraction": 1.0,
    },
    "outages": {"rate_per_day": 1.0, "mean_length_s": 300.0, "reset_rate_per_day": 0.0},
}

# components in the order of the manifest, and those whose external file is
# not a time series: parameters per station, or a schedule
COMPONENTS = (
    "sat_code_bias",
    "sat_phase_bias",
    "rcv_clock",
    "rcv_code_bias",
    "rcv_phase_bias",
    "ionosphere",
    "troposphere",
    "multipath",
    "noise",
    "slips",
    "outages",
)
NOT_SERIES = ("multipath", "noise", "slips", "outages")

# the keys of the configuration that name input files, and the integers
# (docs/reference/sim-input.md section 1.6)
FILE_KEYS = ("stations.file", "orbit_clock.nav", "orbit_clock.sp3", "orbit_clock.clk")
INTEGER_KEYS = ("seed", "components.slips.max_delta_cyc")
SPEC_VERSION = "0.5"

# Elevations within this of the mask are not judged (rad). The simulator takes
# the line of sight of geodist(), to the satellite position without the Earth
# rotation of the light time, and this script the rotated one: up to 7e-6 rad
# apart. An elevation changes by up to 1.5e-4 rad/s, so few epochs fall here.
EL_TOL = 2e-5

errors = []


def fail(msg):
    """Record a failed check."""
    errors.append(msg)
    print("FAIL: " + msg)


def sha256_file(path):
    """Return the SHA-256 of a file as hexadecimal digits."""
    with open(path, "rb") as fp:
        return hashlib.sha256(fp.read()).hexdigest()


def real_str(val):
    """Write a real number as the manifest and the hashes hold it: %.17g with a decimal point."""
    text = "%.17g" % val
    if "." in text:
        return text
    mant, sep, exp = text.partition("e")
    return mant + ".0" + sep + exp


def config_sha256(config, base):
    """Return the hash of a configuration: its keys as sorted `key=value` lines."""
    lines = {}

    def walk(table, prefix):
        for key, val in table.items():
            name = prefix + key
            if isinstance(val, dict):
                walk(val, name + ".")
            elif name == "output.dir":
                continue
            elif name in FILE_KEYS or (name.startswith("components.") and key == "file"):
                files = val if isinstance(val, list) else [val]
                lines[name] = ",".join(sha256_file(os.path.join(base, f)) for f in files)
            elif isinstance(val, list):
                lines[name] = ",".join(val)
            elif isinstance(val, bool):
                lines[name] = "true" if val else "false"
            elif isinstance(val, str):
                lines[name] = val
            elif name in INTEGER_KEYS:
                lines[name] = str(val)
            else:
                lines[name] = real_str(float(val))

    walk(config, "")
    text = "".join("{}={}\n".format(k, lines[k]) for k in sorted(lines))
    return hashlib.sha256(text.encode()).hexdigest()


def read_csv(path):
    """Return the rows of a CSV file as dictionaries, or None when it does not exist."""
    if not os.path.exists(path):
        return None
    with open(path, newline="") as fp:
        return list(csv.DictReader(fp))


class Epochs:
    """Epoch strings of a dataset as milliseconds from the period start."""

    def __init__(self, start):
        """Remember the period start."""
        self.start = self.parse(start)

    @staticmethod
    def parse(text):
        """Parse `YYYY-MM-DDThh:mm:ss.sss`."""
        return datetime.strptime(text, "%Y-%m-%dT%H:%M:%S.%f")

    def ms(self, text):
        """Milliseconds from the period start."""
        return round((self.parse(text) - self.start).total_seconds() * 1e3)


def read_rinex(path, epochs):
    """Return a RINEX 3 file: observations, types and loss-of-lock indicators.

    {sat: {ms: {type: value}}}, the observation types, and
    {(sat, ms, type): character after the value} where that is not blank.
    """
    types, obs, lli = [], {}, {}
    with open(path) as fp:
        for line in fp:
            if line[60:].startswith("SYS / # / OBS TYPES") and line[0] == "G":
                types = line[7:60].split()
            if "END OF HEADER" in line:
                break
        ms = None
        for line in fp:
            if line.startswith(">"):
                f = line[1:].split()
                sec = float(f[5])
                text = "{}-{}-{}T{}:{}:{:02d}.{:03d}".format(
                    f[0], f[1], f[2], f[3], f[4], int(sec), round((sec - int(sec)) * 1e3)
                )
                ms = epochs.ms(text)
                continue
            val = {}
            for i, t in enumerate(types):
                field = line[3 + 16 * i : 17 + 16 * i].strip()
                if field:
                    val[t] = float(field)
                if line[17 + 16 * i : 18 + 16 * i].strip():
                    lli[line[:3], ms, t] = line[17 + 16 * i]
            obs.setdefault(line[:3], {})[ms] = val
    return obs, types, lli


def geodetic_up(rr):
    """Return the unit vector to the zenith (ellipsoidal normal) at an ECEF position."""
    e2 = FE_WGS84 * (2.0 - FE_WGS84)
    r2 = rr[0] ** 2 + rr[1] ** 2
    z = rr[2]
    for _ in range(10):
        sinp = z / math.sqrt(r2 + z * z)
        v = RE_WGS84 / math.sqrt(1.0 - e2 * sinp * sinp)
        z = rr[2] + v * e2 * sinp
    lat = math.atan2(z, math.sqrt(r2))
    lon = math.atan2(rr[1], rr[0])
    return np.array([math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat)])


class SatTable:
    """Rows of one satellite in `sat_orbit_clock.csv`, cut into gap-free segments."""

    def __init__(self, t, pos, clk):
        """Split the rows where the spacing is not the table rate."""
        step = np.diff(t)
        self.rate = step.min() if len(step) else 1.0
        cuts = np.flatnonzero(step > 1.5 * self.rate) + 1
        self.seg = [
            (t[a:b], pos[a:b], clk[a:b])
            for a, b in zip(np.r_[0, cuts], np.r_[cuts, len(t)], strict=True)
        ]

    def _segment(self, tq):
        """Return the index of the segment nearest to each query time, -1 when none is near."""
        dist = np.array(
            [np.maximum(np.maximum(s[0][0] - tq, tq - s[0][-1]), 0.0) for s in self.seg]
        )
        best = dist.argmin(axis=0)
        best[dist.min(axis=0) > 1.5 * self.rate] = -1
        return best

    def eval(self, tq, npt=8):
        """Return position (n,3), clock (n) and "between two rows" (n) at the times tq (s).

        Position and clock are NaN without rows nearby. A time just outside the
        rows is extrapolated: fine for the orbit, not for the clock, which
        changes its rate at every record of the product.
        """
        pos = np.full((len(tq), 3), np.nan)
        clk = np.full(len(tq), np.nan)
        inside = np.zeros(len(tq), dtype=bool)
        which = self._segment(tq)
        for k, (t, p, c) in enumerate(self.seg):
            sel = np.flatnonzero(which == k)
            if not len(sel) or len(t) < 2:
                continue
            q = tq[sel]
            m = min(npt, len(t))
            i0 = np.clip(np.searchsorted(t, q) - m // 2, 0, len(t) - m)
            idx = i0[:, None] + np.arange(m)[None, :]
            tn = t[idx]
            out = np.zeros((len(sel), 3))
            for j in range(m):
                w = np.ones(len(sel))
                for i in range(m):
                    if i != j:
                        w *= (q - tn[:, i]) / (tn[:, j] - tn[:, i])
                out += w[:, None] * p[idx[:, j]]
            pos[sel] = out
            # the product clock is linear between its records, which the table rows fall on
            i = np.clip(np.searchsorted(t, q, side="right") - 1, 0, len(t) - 2)
            clk[sel] = c[i] + (c[i + 1] - c[i]) * (q - t[i]) / (t[i + 1] - t[i])
            inside[sel] = (q >= t[0]) & (q <= t[-1])
        return pos, clk, inside


def model_range(table, rr, t):
    """Return (rho, dts, elevation, clock interpolated, line of sight) for the receive times t (s).

    The line of sight is the unit vector to the satellite position at the
    transmit time, without the Earth rotation of the light time: the direction
    whose azimuth and elevation the atmosphere is mapped with
    (docs/reference/sim-truth.md section 2). `elevation` is that of the rotated
    position.
    """
    up = geodetic_up(rr)
    tau = np.full(len(t), 0.075)
    for _ in range(4):
        rs, clk, inside = table.eval(t - tau)
        ang = OMGE * tau
        rot = np.stack(
            [
                np.cos(ang) * rs[:, 0] + np.sin(ang) * rs[:, 1],
                -np.sin(ang) * rs[:, 0] + np.cos(ang) * rs[:, 1],
                rs[:, 2],
            ],
            axis=1,
        )
        los = rot - rr[None, :]
        rho = np.linalg.norm(los, axis=1)
        tau = rho / C_LIGHT
    # periodic relativistic term -2 r.v / c^2 with the velocity of the interpolated orbit
    half = 0.01
    vel = (table.eval(t - tau + half)[0] - table.eval(t - tau - half)[0]) / (2.0 * half)
    dts = clk - 2.0 * np.einsum("ij,ij->i", rs, vel) / C_LIGHT**2
    el = np.arcsin(np.einsum("ij,j->i", los, up) / rho)
    los = rs - rr[None, :]
    return rho, dts, el, inside, los / np.linalg.norm(los, axis=1)[:, None]


def expected_params(config):
    """Return {component: (parameters, SHA-256 of their `key=value` lines)} for the builtin ones."""
    out = {}
    for comp, tab in config.get("components", {}).items():
        if tab.get("source") != "builtin" or comp not in DEFAULTS:
            continue
        par = dict(DEFAULTS[comp])
        par.update({k: v for k, v in tab.items() if k != "source"})
        # a number is a real one, also when the file writes an integer, except for the integers
        par = {
            k: v
            if isinstance(v, str) or "components.{}.{}".format(comp, k) in INTEGER_KEYS
            else float(v)
            for k, v in par.items()
        }
        text = "".join(
            "{}={}\n".format(k, real_str(v) if isinstance(v, float) else v)
            for k, v in sorted(par.items())
        )
        out[comp] = (par, hashlib.sha256(text.encode()).hexdigest())
    return out


def check_manifest(man, config, config_path, dataset):
    """Check the manifest against the configuration and the files it names."""
    base = os.path.dirname(os.path.abspath(config_path))
    if man.get("status") != "complete":
        fail("manifest: status is {!r}: the dataset is not to be used".format(man.get("status")))
    if man.get("spec_version") != SPEC_VERSION:
        fail("manifest: spec_version is {!r}, not {}".format(man.get("spec_version"), SPEC_VERSION))
    if man.get("scenario") != config.get("scenario", ""):
        fail(
            "manifest: scenario is {!r}, not that of the configuration".format(man.get("scenario"))
        )
    sub, period = man["subset"], man["period"]
    if not sub["partial"] and (sub["start"], sub["end"]) != (period["start"], period["end"]):
        fail("manifest: subset.partial is false and the span is not the period")
    if not man["generator"]["version"] or not man["generator"]["git"]:
        fail("manifest: the generator has no version or no git description")
    if man["config_sha256"] != config_sha256(config, base):
        fail("manifest: config_sha256 is not the hash of the configuration " + config_path)
    oc = config["orbit_clock"]
    mode = oc.get("mode", "final-product")
    if man["orbit_clock"]["mode"] != mode:
        fail("manifest: orbit_clock.mode is not the effective mode " + mode)
    want = [("stations", config["stations"]["file"])]
    for role in ("nav", "sp3", "clk"):
        want += [(role, f) for f in oc.get(role, [])]
    want = [(r, f, None) for r, f in want]
    comps = config.get("components", {})
    for comp in COMPONENTS:
        if comps.get(comp, {}).get("source") == "external":
            want.append(("external", comps[comp]["file"], comp))
    got = [
        (i["role"], i["file"], i["path"], i["sha256"], i.get("component")) for i in man["inputs"]
    ]
    exp = [(r, os.path.basename(f), f, sha256_file(os.path.join(base, f)), c) for r, f, c in want]
    if got != exp:
        fail("manifest: inputs differ from the paths of the configuration and their SHA-256")
    files = man["tables"] + [f for o in man["observation_outputs"] for f in o["files"]]
    if [o["file"] for o in man["outputs"]] != files:
        fail("manifest: outputs are not the tables and the observation files, in that order")
    for out in man["outputs"]:
        path = os.path.join(dataset, out["file"])
        if not os.path.isfile(path) or out["sha256"] != sha256_file(path):
            fail("manifest: the SHA-256 of {} is not that of the file".format(out["file"]))
    if man["conventions"]["tropo_mapping"] != config.get("conventions", {}).get(
        "tropo_mapping", "GMF"
    ):
        fail("manifest: tropo_mapping is not that of the configuration")
    if list(man["components"]) != list(COMPONENTS):
        fail("manifest: components are not those of the specification")
    params = expected_params(config)
    for comp, entry in man["components"].items():
        source = config.get("components", {}).get(comp, {}).get("source", "none")
        if entry["source"] != source:
            fail(
                "manifest: component {} has source {}, configured {}".format(
                    comp, entry["source"], source
                )
            )
        if entry.get("interp") != comps.get(comp, {}).get("interp"):
            fail("manifest: interp of {} is not that of the configuration".format(comp))
        par, digest = params.get(comp, ({}, ""))
        if any(type(v) is not type(par.get(k)) for k, v in entry["params"].items()):
            fail("manifest: a parameter of {} is not written with its type".format(comp))
        if entry["params"] != par or list(entry["params"]) != sorted(par):
            fail(
                "manifest: params of {} are {}, effective parameters {}".format(
                    comp, entry["params"], par
                )
            )
        if entry["params_sha256"] != digest:
            fail(
                "manifest: params_sha256 of {} is not the hash of its effective parameters".format(
                    comp
                )
            )
    if "/" in "".join(i["file"] for i in man["inputs"]):
        fail("manifest: an input is listed with a directory")


def check_rac(by_sat, epochs):
    """Return the largest error (m) of d_radial/along/cross and the number of rows compared.

    Truth minus broadcast, in the axes built from the broadcast position and
    velocity: along = v / |v|, cross = r x v / |r x v|, radial = along x cross.
    The velocity is the central difference of the broadcast positions of the
    rows before and after, where both come from the same record.
    """
    worst, nrow = 0.0, 0
    for rows in by_sat.values():
        for a, r, b in zip(rows, rows[1:], rows[2:], strict=False):
            ta, tr, tb = (epochs.ms(x["epoch"]) for x in (a, r, b))
            if (
                not r["iode"]
                or a["iode"] != r["iode"]
                or b["iode"] != r["iode"]
                or tr - ta != tb - tr
            ):
                continue
            pos = [np.array([float(x[c]) for c in ("bx_m", "by_m", "bz_m")]) for x in (a, r, b)]
            vel = (pos[2] - pos[0]) / ((tb - ta) * 1e-3)
            along = vel / np.linalg.norm(vel)
            cross = np.cross(pos[1], vel)
            cross /= np.linalg.norm(cross)
            radial = np.cross(along, cross)
            d = np.array([float(r[c]) for c in ("x_m", "y_m", "z_m")]) - pos[1]
            want = np.array([radial @ d, along @ d, cross @ d])
            got = np.array([float(r[c]) for c in ("d_radial_m", "d_along_m", "d_cross_m")])
            worst = max(worst, np.abs(got - want).max())
            nrow += 1
    return worst, nrow


def check_arcs(key, lst, reasons, states, slips, seed, start):
    """Check the bounds, the reasons and the ambiguities of the arcs of one signal.

    `states` holds the reason of the lost epochs and of the first epochs after
    an outage, `slips` the slips that are injected where an arc continues, both
    computed from the configuration. `start` is the first epoch of the part.
    """
    lost, after = states
    prev = None
    for a, (first, last) in zip(lst, reasons, strict=True):
        ks, ke, arc, n = a
        where = "arcs.csv: {} {} {} {}: ".format(*key, arc)
        cut = prev is not None and prev[1] + 1 == ks
        # the arc before the first one of a part is not in its table: whether it
        # went on to a slip of the configuration is not known there
        open_ = prev is None and arc > 1 and 0 < ks <= start and ks in slips
        want = "start" if ks == 0 else after[ks] or ("slip" if cut or open_ else "")
        if first != want and not ((want == "" or open_) and first in ("rise", "no_orbit_clock")):
            fail(where + "starts with {}, not with {}".format(first, want or "a rise"))
        if first == "slip":
            size = slips.get(ks, (0, False))[0]
            if not size or (prev is not None and (not cut or n != prev[3] + size)):
                fail(where + "is not the arc before it with a slip of the configuration")
        elif n != model.ambiguity(seed, *key, arc):
            fail(where + "n_cyc is not the random integer of the arc")
        if any(lost[k] or after[k] or k in slips for k in range(ks + 1, ke + 1)):
            fail(where + "goes on through an outage or a slip")
        # the last epoch: the next one is lost, or the arc is cut there, or the satellite is gone
        k = ke + 1
        if k == len(lost) - 1:
            want = {"end"}
        elif lost[k]:
            want = {lost[k]}
        elif after[k]:
            want = {after[k], "set", "no_orbit_clock"}
        elif k in slips:
            want = {"slip", "set", "no_orbit_clock"}
        else:
            want = {"set", "no_orbit_clock"}
        if last not in want:
            fail(where + "ends with {}, not with {}".format(last, sorted(want)))
        if prev is not None:
            if ks <= prev[1] or cut != (prev[4] in ("slip", "receiver_reset") and not lost[ks - 1]):
                fail(where + "overlaps the arc before it, or touches it without a cause")
        prev = (*a, last)


def check_sorted(name, rows, keys):
    """Check that the rows of a table are sorted by their key columns and unique."""
    seq = [tuple(r[k] if k != "arc_id" else int(r[k]) for k in keys) for r in rows]
    if seq != sorted(seq) or len(set(seq)) != len(seq):
        fail("{}: rows are not sorted by {} or a key is repeated".format(name, ", ".join(keys)))


def main():
    """Check a dataset; return 1 when a check fails."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dataset", help="dataset directory")
    ap.add_argument("--config", required=True, help="the sim.toml the dataset was generated from")
    ap.add_argument("--max-code-mm", type=float, default=2.0, help="code residual without noise")
    ap.add_argument(
        "--max-phase-cyc", type=float, default=0.005, help="phase residual without noise"
    )
    ap.add_argument("--max-none-m", type=float, default=0.05, help="residual bound in mode none")
    ap.add_argument(
        "--max-outside", type=float, default=0.0, help="share of records not between table rows"
    )
    ap.add_argument(
        "--dd-min-epochs", type=int, default=30, help="epochs of a DD group that is gated"
    )
    ap.add_argument(
        "--expect-reason", action="append", default=[], help="a reason some arc must have"
    )
    ap.add_argument("--expect-arc", action="append", default=[], help="a row arcs.csv must hold")
    ap.add_argument(
        "--expect-iode", action="append", default=[], help="a row iode_changes.csv must hold"
    )
    ap.add_argument(
        "--no-brdc", action="append", default=[], help="observed satellite without a record"
    )
    ap.add_argument(
        "--health", action="append", default=[], help="SAT=VALUE of an observed satellite"
    )
    ap.add_argument(
        "--unobserved", action="append", default=[], help="satellite without any observation"
    )
    ap.add_argument(
        "--gmf-source",
        default=os.path.join(os.path.dirname(__file__), "../../apps/sim/sim_gmf.c"),
        help="source file with the coefficients of the Global Mapping Function",
    )
    ap.add_argument("--expect-slip", action="append", default=[], help="a row slips.csv must hold")
    ap.add_argument(
        "--expect-outage", action="append", default=[], help="a row outages.csv must hold"
    )
    ap.add_argument("--min-slips", type=int, default=0, help="smallest number of slips")
    ap.add_argument(
        "--no-truth",
        action="append",
        nargs=2,
        default=[],
        metavar=("FROM", "TO"),
        help="no satellite has a truth, and so no row, between these two times",
    )
    args = ap.parse_args()

    with open(os.path.join(args.dataset, "manifest.json"), encoding="utf-8") as fp:
        man = json.load(fp)
    with open(args.config, "rb") as fp:
        config = tomllib.load(fp)
    check_manifest(man, config, args.config, args.dataset)

    epochs = Epochs(man["period"]["start"])
    interval = round(man["period"]["interval_s"] * 1e3)
    nepoch = -(-epochs.ms(man["period"]["end"]) // interval)
    k0 = -(-epochs.ms(man["subset"]["start"]) // interval)
    k1 = -(-epochs.ms(man["subset"]["end"]) // interval)
    signals = man["signals"]
    final = man["orbit_clock"]["mode"] == "final-product"
    comps = config.get("components", {})
    source = {c: man["components"][c]["source"] for c in COMPONENTS}
    noise_on = source["noise"] != "none"
    base = os.path.dirname(os.path.abspath(args.config))
    series = {
        c: model.Series(os.path.join(base, comps[c]["file"]), comps[c]["interp"], epochs)
        for c in COMPONENTS
        if source[c] == "external" and c not in NOT_SERIES
    }

    def event_source(comp):
        """Return what the slips or the outages come from: parameters, a path, or None."""
        if source[comp] == "external":
            return os.path.join(base, comps[comp]["file"])
        return {**DEFAULTS[comp], **comps[comp]} if source[comp] == "builtin" else None

    events = model.Events(
        man["seed"],
        epochs.ms(man["period"]["end"]),
        interval,
        epochs,
        event_source("slips"),
        event_source("outages"),
    )

    def station_params(comp, sta):
        """Return the parameters of the noise or of the multipath of a station."""
        if source[comp] == "external":
            with open(os.path.join(base, comps[comp]["file"]), "rb") as fp:
                par = tomllib.load(fp)
            return par.get("stations", {}).get(sta) or par["default"]
        return {**DEFAULTS[comp], **comps.get(comp, {})}

    tab = {t[:-4]: read_csv(os.path.join(args.dataset, t)) for t in man["tables"]}
    for name in man["tables"]:
        if tab[name[:-4]] is None:
            fail("manifest: table {} is listed and missing".format(name))
    check_sorted("stations.csv", tab["stations"], ["station"])
    check_sorted("sat_orbit_clock.csv", tab["sat_orbit_clock"], ["epoch", "sat"])
    check_sorted("iode_changes.csv", tab["iode_changes"], ["epoch", "sat"])
    check_sorted("arcs.csv", tab["arcs"], ["station", "sat", "signal", "arc_id"])
    if tab.get("sat_bias"):
        check_sorted("sat_bias.csv", tab["sat_bias"], ["epoch", "sat", "signal"])
    if tab.get("rcv_clock"):
        check_sorted("rcv_clock.csv", tab["rcv_clock"], ["epoch", "station"])
    if tab.get("rcv_bias"):
        check_sorted("rcv_bias.csv", tab["rcv_bias"], ["epoch", "station", "signal"])
    if tab.get("tropo"):
        check_sorted("tropo.csv", tab["tropo"], ["epoch", "station"])
    if tab.get("outages"):
        check_sorted("outages.csv", tab["outages"], ["station", "start", "end"])
    if tab.get("iono"):
        check_sorted("iono.csv", tab["iono"], ["epoch", "station", "sat"])
    for name, comp, written in (
        ("rcv_clock", "rcv_clock", source["rcv_clock"] == "builtin"),
        ("tropo", "troposphere", source["troposphere"] != "none"),
        ("iono", "ionosphere", source["ionosphere"] == "builtin"),
        ("outages", "outages", source["outages"] != "none"),
    ):
        if (name in tab) != written or (written and name != "outages" and not tab[name]):
            fail("{}.csv: written or not, against the source of {}".format(name, comp))

    # --- a table with a rate: rows from the last grid point at least 0.1 s before the first
    # observation epoch to the first one at or after the last epoch
    for name, key in (
        ("sat_orbit_clock", "sat_orbit_clock"),
        ("sat_bias", "sat_bias"),
        ("rcv_bias", "rcv_bias"),
        ("tropo", "tropo"),
        ("iono", "iono"),
    ):
        if not tab.get(name):
            continue
        rate = round(man["table_rates_s"][key] * 1e3)
        first = (k0 * interval - 100) // rate * rate
        last = -(-(k1 - 1) * interval // rate) * rate
        got = sorted({epochs.ms(r["epoch"]) for r in tab[name]})
        gaps = (
            []
            if name in ("rcv_bias", "tropo")
            else [[epochs.ms(t) for t in gap] for gap in args.no_truth]
        )
        want = [t for t in range(first, last + 1, rate) if not any(t1 < t < t2 for t1, t2 in gaps)]
        if got != want:
            fail(
                "{}.csv: {} epochs from {} to {} ms of the period, expected {} from {} to {} every "
                "{} ms".format(name, len(got), got[0], got[-1], len(want), want[0], want[-1], rate)
            )

    # --- satellite tables
    by_sat = {}
    for r in tab["sat_orbit_clock"]:
        by_sat.setdefault(r["sat"], []).append(r)
        if r["iode"]:
            d = [float(r[c]) for c in ("d_radial_m", "d_along_m", "d_cross_m")]
            dx = [
                float(r[a]) - float(r[b])
                for a, b in (("x_m", "bx_m"), ("y_m", "by_m"), ("z_m", "bz_m"))
            ]
            dclk = C_LIGHT * (float(r["clk_s"]) - float(r["bclk_s"]))
            if (
                abs(math.hypot(*d) - math.hypot(*dx)) > 1e-5
                or abs(dclk - float(r["d_clk_m"])) > 1e-5
            ):
                fail(
                    "sat_orbit_clock.csv: d_* of {} {} disagree with the columns".format(
                        r["epoch"], r["sat"]
                    )
                )
                break
        elif any(r[c] for c in ("health", "bx_m", "bclk_s", "d_radial_m", "d_clk_m")):
            fail(
                "sat_orbit_clock.csv: {} {} has broadcast columns without an iode".format(
                    r["epoch"], r["sat"]
                )
            )
            break
    worst_rac, nrac = check_rac(by_sat, epochs)
    print(
        "tables: {} rows of sat_orbit_clock.csv, d_radial/along/cross within {:.6f} m "
        "in {} of them".format(len(tab["sat_orbit_clock"]), worst_rac, nrac)
    )
    if worst_rac > 1e-4 or not nrac:
        fail("sat_orbit_clock.csv: d_radial_m, d_along_m, d_cross_m are not truth minus broadcast")
    tables = {}
    for sat, rows in by_sat.items():
        t = np.array([epochs.ms(r["epoch"]) * 1e-3 for r in rows])
        pos = np.array([[float(r["x_m"]), float(r["y_m"]), float(r["z_m"])] for r in rows])
        tables[sat] = SatTable(t, pos, np.array([float(r["clk_s"]) for r in rows]))

    sat_code, sat_phase = {}, {}
    for r in tab.get("sat_bias") or []:
        key = (r["sat"], r["signal"])
        for col, store in (("code_bias_m", sat_code), ("phase_bias_cyc", sat_phase)):
            if r[col] and store.setdefault(key, float(r[col])) != float(r[col]):
                fail("sat_bias.csv: {} of {} {} changes".format(col, *key))
        if (r["role"] == "obs") != (r["signal"] in signals) or (
            r["role"] == "datum" and r["phase_bias_cyc"]
        ):
            fail("sat_bias.csv: role of {} {}".format(*key))
    if man["components"]["sat_code_bias"]["source"] == "builtin":
        f1, f2 = FREQ["1"] ** 2, FREQ["2"] ** 2
        for sat in {k[0] for k in sat_code}:
            comb = (f1 * sat_code[(sat, "L1W")] - f2 * sat_code[(sat, "L2W")]) / (f1 - f2)
            if abs(comb) > 1e-5:
                fail("sat_bias.csv: IF(d_C1W, d_C2W) of {} is {:.6f} m".format(sat, comb))
    rcv_code, rcv_phase = {}, {}
    for r in tab.get("rcv_bias") or []:
        key = (r["station"], r["signal"])
        for col, store in (("code_bias_m", rcv_code), ("phase_bias_cyc", rcv_phase)):
            if r[col] and store.setdefault(key, float(r[col])) != float(r[col]):
                fail("rcv_bias.csv: {} of {} {} changes".format(col, *key))
    rcv_clock = {
        (r["station"], epochs.ms(r["epoch"])): float(r["clk_s"]) for r in tab.get("rcv_clock") or []
    }
    if "rcv_clock" in series:
        for sta in man["subset"]["stations"]:
            for k in range(k0, k1):
                val = series["rcv_clock"].eval((sta,), k * interval)[0]
                rcv_clock[(sta, k * interval)] = val

    def bias(comp, table, name, sig, ms):
        """Bias of a satellite or a station at the epochs ms: of a table, or of a series."""
        if comp in series:
            return np.array([series[comp].eval((name, sig), int(m))[0] for m in ms])
        return table.get((name, sig), 0.0)

    # --- outages: those of the schedule or of the model that act on an epoch of the run
    states = {}
    want = []
    for sta in man["subset"]["stations"]:
        states[sta] = events.states(sta)
        for t1, t2, kind in events.outages(sta):
            first, last = -(-t1 // interval), max(-(-t2 // interval) - 1, -(-t1 // interval))
            if first < k1 and last >= k0:
                want.append((sta, t1, t2, kind))
    got = [
        (r["station"], epochs.ms(r["start"]), epochs.ms(r["end"]), r["kind"])
        for r in tab.get("outages") or []
    ]
    if got != want:
        fail("outages.csv: {} rows, expected {}: {}, {}".format(len(got), len(want), got, want))

    # --- arcs
    arcs = {}
    reasons_of = {}
    for r in tab["arcs"]:
        ks, ke = epochs.ms(r["start"]) // interval, epochs.ms(r["end"]) // interval
        arcs.setdefault((r["station"], r["sat"], r["signal"]), []).append(
            (ks, ke, int(r["arc_id"]), int(r["n_cyc"]))
        )
        reasons_of.setdefault((r["station"], r["sat"], r["signal"]), []).append(
            (r["start_reason"], r["end_reason"])
        )
        if (r["start_reason"] == "start") != (ks == 0) or (r["end_reason"] == "end") != (
            ke == nepoch - 1
        ):
            fail(
                "arcs.csv: reasons of {} {} {} {}".format(
                    r["station"], r["sat"], r["signal"], r["arc_id"]
                )
            )
        if ks > ke or ke < k0 or ks >= k1:
            fail(
                "arcs.csv: bounds of {} {} {} {}".format(
                    r["station"], r["sat"], r["signal"], r["arc_id"]
                )
            )
    for key, lst in arcs.items():
        ids = [a[2] for a in lst]
        if ids != list(range(ids[0], ids[0] + len(ids))):
            fail("arcs.csv: arc_id of {} {} {} does not count up".format(*key))
        check_arcs(key, lst, reasons_of[key], states[key[0]], events.slips(*key), man["seed"], k0)
        if not man["subset"]["partial"] and ids != list(range(1, len(ids) + 1)):
            fail("arcs.csv: arc_id of {} {} {} does not count from 1".format(*key))

    # --- slips.csv: the arcs that start with a slip, in the order epoch, station, sat, signal
    want, flagged = [], set()
    for key, lst in arcs.items():
        slips = events.slips(*key)
        for a, (first, _) in zip(lst, reasons_of[key], strict=True):
            if not k0 <= a[0] < k1:
                continue
            if first == "slip" and a[0] in slips:
                size, flag = slips[a[0]]
                want.append((a[0] * interval, *key, a[2] - 1, a[2], size, flag))
            else:
                flag = first in ("outage", "receiver_reset")
            if flag:
                flagged.add((*key[:2], a[0] * interval, "L" + key[2][1:]))
    got = [
        (
            epochs.ms(r["epoch"]),
            r["station"],
            r["sat"],
            r["signal"],
            int(r["arc_from"]),
            int(r["arc_to"]),
            int(r["delta_n_cyc"]),
            {"true": True, "false": False}[r["lli_flagged"]],
        )
        for r in tab["slips"]
    ]
    if got != sorted(want):
        fail("slips.csv: {} rows are not the {} slips of the arcs".format(len(got), len(want)))
    if len(got) < args.min_slips:
        fail("slips.csv: {} rows, at least {} expected".format(len(got), args.min_slips))
    nflag = 0

    # --- observations
    stations = {
        r["station"]: np.array([float(r[c]) for c in ("x_m", "y_m", "z_m")])
        for r in tab["stations"]
    }
    if sorted(stations) != man["subset"]["stations"]:
        fail("stations.csv: not the stations of the manifest subset")
    files = man["observation_outputs"][0]["files"]
    if files != ["obs/{}.rnx".format(s) for s in sorted(stations)]:
        fail("manifest: observation files are not those of the stations")

    # --- atmosphere: the tables against the models of the specification
    atmos = {}
    for sta, rr in stations.items():
        atmos[sta] = model.Atmosphere(
            man["period"]["start"], rr, man["conventions"]["tropo_mapping"], args.gmf_source
        )
    if tab.get("tropo"):
        worst = [0.0, 0.0]
        par = {**DEFAULTS["troposphere"], **comps["troposphere"]}
        for sta in stations:
            rows = [r for r in tab["tropo"] if r["station"] == sta]
            t = np.array([epochs.ms(r["epoch"]) for r in rows])
            zhd, wet = atmos[sta].saastamoinen()
            worst[0] = max(worst[0], max(abs(float(r["zhd_m"]) - zhd) for r in rows))
            if source["troposphere"] == "external":
                if any(r[c] for r in rows for c in ("zwd_m", "grad_n_m", "grad_e_m")):
                    fail("tropo.csv: a column of the external file is written")
                continue
            val = np.array([[float(r[c]) for c in ("zwd_m", "grad_n_m", "grad_e_m")] for r in rows])
            nodes = model.gauss_markov(
                model.stream(man["seed"], "troposphere", sta), int(t[-1] // 30000) + 2, 30.0, par
            )[0]
            want = wet + np.interp(t, np.arange(len(nodes)) * 30000.0, par["sigma_m"] * nodes)
            worst[1] = max(worst[1], np.abs(val[:, 0] - want).max())
            if np.abs(val[:, 1:] - [par["grad_n_m"], par["grad_e_m"]]).max() > 1e-6:
                fail("tropo.csv: the gradients of {} are not those configured".format(sta))
            atmos[sta].zenith = (t, zhd, val)
        print("tropo: zhd_m within {:.7f} m, zwd_m within {:.7f} m of the model".format(*worst))
        if max(worst) > 1e-6:
            fail("tropo.csv: the zenith delays are not those of the builtin model")
    iono_rows = {}
    for r in tab.get("iono") or []:
        row = (epochs.ms(r["epoch"]), float(r["stec_tecu"]))
        iono_rows.setdefault((r["station"], r["sat"]), []).append(row)
    if iono_rows:
        par = {**DEFAULTS["ionosphere"], **comps["ionosphere"]}
        rate = round(man["table_rates_s"]["iono"] * 1e3)
        grid = np.array(sorted({t for rows in iono_rows.values() for t, _ in rows}))
        worst, nrow = 0.0, 0
        for sta, rr in stations.items():
            for sat in tables:
                _, _, _, inside, los = model_range(tables[sat], rr, grid * 1e-3)
                inside &= tables[sat].eval(grid * 1e-3 - 0.075)[2]
                az, el = atmos[sta].azel(los)
                rows = dict(iono_rows.get((sta, sat), []))
                have = np.isin(grid, np.array(sorted(rows), dtype=np.int64))
                if np.any(inside & (np.abs(el) > EL_TOL) & (have != (el > 0.0))):
                    fail("iono.csv: {} {}: rows are not those above the horizon".format(sta, sat))
                want = atmos[sta].stec(grid, az, el, par)
                got = np.array([rows.get(int(t), np.nan) for t in grid])
                pick = have & inside
                nrow += int(pick.sum())
                if pick.any():
                    worst = max(worst, np.abs(got - want)[pick].max())
        print("iono: {} rows of iono.csv within {:.6f} TECU of the model".format(nrow, worst))
        if worst > 2e-5 or not nrow:
            fail("iono.csv: stec_tecu is not that of the builtin model")

    def delays(sta, sat, ms, az, el):
        """Slant tropospheric delay (m) and STEC (TECU) at the epochs ms, from tables and files."""
        trop, stec = np.zeros(len(ms)), np.zeros(len(ms))
        if source["troposphere"] == "external":
            val = np.array([series["troposphere"].eval((sta,), int(m)) for m in ms])
            trop = atmos[sta].slant(ms, az, el, atmos[sta].saastamoinen()[0], val)
        elif source["troposphere"] == "builtin":
            t, zhd, val = atmos[sta].zenith
            val = np.stack([np.interp(ms, t, val[:, i]) for i in range(3)], axis=1)
            trop = atmos[sta].slant(ms, az, el, zhd, val)
        if source["ionosphere"] == "external":
            stec = np.array([series["ionosphere"].eval((sta, sat), int(m))[0] for m in ms])
        elif source["ionosphere"] == "builtin":
            t, val = np.array(iono_rows[(sta, sat)]).T
            stec = np.interp(ms, t, val)
            gap = t[np.clip(np.searchsorted(t, ms), 0, len(t) - 1)] - ms
            if np.any(gap > rate) or np.any(ms < t[0]) or np.any(ms > t[-1]):
                fail("iono.csv: {} {}: an observation is not between two rows".format(sta, sat))
        return trop, stec

    amb = {}  # (station, sat, signal) -> (float ambiguity per epoch, arc id per epoch)
    seen, nobs, nout, nmask = set(), 0, 0, 0
    res_code, res_phase, z_code, z_phase = [], [], [], []
    mask = math.radians(config["observables"]["elevation_mask_deg"])
    run_ms = np.arange(k0, k1, dtype=np.int64) * interval
    for sta in sorted(stations):
        obs, types, lli = read_rinex(os.path.join(args.dataset, "obs", sta + ".rnx"), epochs)
        # the indicator at the first epoch after an outage and at the slips that say so, no other
        nflag += len(lli)
        if {(sta, *k) for k in lli} != {f for f in flagged if f[0] == sta} or set(lli.values()) - {
            "1"
        }:
            fail(
                "{}: the loss-of-lock indicators are not those of the slips and outages".format(sta)
            )
        lost = np.array([bool(states[sta][0][k]) for k in range(k0, k1)])
        if types != [k + s[1:] for s in signals for k in "CL"]:
            fail("{}: observation types {}".format(sta, types))
        noise = station_params("noise", sta) if noise_on else DEFAULTS["noise"]
        multi = station_params("multipath", sta) if source["multipath"] != "none" else None
        # every satellite with a truth, observed or not, at every epoch of the run
        run_dtr = np.array([rcv_clock.get((sta, int(m)), 0.0) for m in run_ms])
        for sat in sorted(tables):
            trx = run_ms * 1e-3 - run_dtr
            _, _, el, inside, _ = model_range(tables[sat], stations[sta], trx)
            # the simulator starts its light-time iteration at 0.075 s and
            # needs a truth there too: next to a gap the two can differ
            inside &= tables[sat].eval(trx - 0.075)[2]
            judged = inside & (np.abs(el - mask) > EL_TOL)
            observed = np.isin(run_ms, np.array(sorted(obs.get(sat, {})), dtype=np.int64))
            nmask += int(judged.sum())
            wrong = judged & (observed != ((el >= mask) & ~lost))
            if wrong.any():
                fail(
                    "{} {}: at {} epochs the satellite is observed below the elevation mask "
                    "or not observed above it, or in an outage".format(sta, sat, int(wrong.sum()))
                )
        for sat in set(obs) | {k[1] for k in arcs if k[0] == sta}:
            rec = obs.get(sat, {})
            ms = np.array(sorted(rec), dtype=np.int64)
            ks = ms // interval
            if len(ms) and (np.any(ms % interval) or ks.min() < k0 or ks.max() >= k1):
                fail("{} {}: an observation is not on an epoch of the run".format(sta, sat))
            for sig in signals:
                lst = arcs.get((sta, sat, sig), [])
                want = set()
                for a in lst:
                    want |= set(range(max(a[0], k0), min(a[1], k1 - 1) + 1))
                have = {
                    m // interval
                    for m in rec
                    if "C" + sig[1:] in rec[m] and "L" + sig[1:] in rec[m]
                }
                if want != have:
                    fail(
                        "{} {} {}: the observed epochs are not the arcs of arcs.csv".format(
                            sta, sat, sig
                        )
                    )
            if not len(ms):
                continue
            seen.add(sat)
            nobs += len(ms)
            if sat not in tables:
                fail("{} {}: observed and not in sat_orbit_clock.csv".format(sta, sat))
                continue
            dtr = np.array([rcv_clock.get((sta, int(m)), 0.0) for m in ms])
            rho, dts, el, inside, los = model_range(tables[sat], stations[sta], ms * 1e-3 - dtr)
            nout += int((~inside).sum())
            rng = rho + C_LIGHT * (dtr - dts)
            if np.any(np.isnan(rng)):
                fail(
                    "{} {}: no truth rows near {} observations".format(
                        sta, sat, int(np.isnan(rng).sum())
                    )
                )
                continue
            scale = (
                1.0 / np.sin(el)
                if noise["elevation_dependence"] == "cosecant"
                else np.ones(len(el))
            )
            az, el_atm = atmos[sta].azel(los)
            trop, stec = delays(sta, sat, ms, az, el_atm)
            for sig in signals:
                lam = C_LIGHT / FREQ[sig[1]]
                ion = 40.3e16 * stec / FREQ[sig[1]] ** 2
                rcode, rphase = rng + trop + ion, rng + trop - ion
                if multi:
                    # the process runs from the period start for every epoch
                    key = model.stream(man["seed"], "multipath", sta, sat, sig)
                    unit = model.gauss_markov(key, int(ks.max()) + 1, interval * 1e-3, multi)
                    fac = 1.0 / np.sin(el) if multi["elevation_dependence"] == "cosecant" else 1.0
                    rcode = rcode + multi["code_sigma_m"] * fac * unit[0][ks]
                    rphase = rphase + multi["phase_sigma_m"] * fac * unit[1][ks]
                code = np.array([rec[m].get("C" + sig[1:], np.nan) for m in ms])
                phase = np.array([rec[m].get("L" + sig[1:], np.nan) for m in ms])
                n = np.zeros(len(ms))
                arc = np.zeros(len(ms), dtype=np.int64)
                for a in arcs.get((sta, sat, sig), []):
                    in_arc = (ks >= a[0]) & (ks <= a[1])
                    n[in_arc], arc[in_arc] = a[3], a[2]
                flt = np.full(nepoch, np.nan)
                ids = np.zeros(nepoch, dtype=np.int64)
                flt[ks], ids[ks] = phase - rphase / lam, arc
                amb[(sta, sat, sig)] = (flt, ids)
                rc = code - (
                    rcode
                    + bias("rcv_code_bias", rcv_code, sta, sig, ms)
                    - bias("sat_code_bias", sat_code, sat, sig, ms)
                )
                rp = phase - (
                    rphase / lam
                    + n
                    + bias("rcv_phase_bias", rcv_phase, sta, sig, ms)
                    - bias("sat_phase_bias", sat_phase, sat, sig, ms)
                )
                res_code.append(rc[inside])
                res_phase.append(rp[inside])
                z_code.append((rc / (noise["code_sigma_m"] * scale))[inside])
                z_phase.append((rp * lam / (noise["phase_sigma_m"] * scale))[inside])
    if not nobs:
        fail("no observation in the dataset")
        return 1
    res_code, res_phase = np.concatenate(res_code), np.concatenate(res_phase)
    print("obs: {} satellite records, {} satellites".format(nobs, len(seen)))
    print("mask: {} satellite epochs with a truth, observed exactly above the mask".format(nmask))
    if not nmask:
        fail("mask: no satellite epoch was compared with the elevation mask")
    if nout:
        print(
            "obs: {} records outside the rows of sat_orbit_clock.csv, checked in dd only".format(
                nout
            )
        )
    if nout > args.max_outside * nobs:
        fail(
            "obs: more than {:.0%} of the records are outside the table rows".format(
                args.max_outside
            )
        )
    if noise_on:
        for name, z in (("code", np.concatenate(z_code)), ("phase", np.concatenate(z_phase))):
            mean, std, worst = z.mean(), z.std(), np.abs(z).max()
            print(
                "obs: {} residual / sigma: mean {:+.4f}, std {:.4f}, max {:.2f}".format(
                    name, mean, std, worst
                )
            )
            if not final:
                continue
            # the simulator adds the Earth rotation as the first-order term of
            # geodist() and this script as a rotation: up to 0.1 mm apart
            offset = 1e-4 / noise[name + "_sigma_m"]
            if abs(mean) > 5.0 / math.sqrt(len(z)) + offset or abs(std - 1.0) > 0.05 or worst > 6.0:
                fail("obs: the {} residuals are not the configured noise".format(name))
    else:
        worst_c, worst_p = np.abs(res_code).max(), np.abs(res_phase).max()
        print(
            "obs: largest residual: code {:.4f} mm, phase {:.5f} cycles".format(
                worst_c * 1e3, worst_p
            )
        )
        lim_c = args.max_code_mm * 1e-3 if final else args.max_none_m
        lim_p = args.max_phase_cyc if final else args.max_none_m / 0.19
        if worst_c > lim_c or worst_p > lim_p:
            fail(
                "obs: a residual exceeds {:.4f} m (code) or {:.4f} cycles (phase)".format(
                    lim_c, lim_p
                )
            )

    if tab["slips"] or tab.get("outages"):
        print(
            "events: {} slips, {} outages, {} phases with a loss-of-lock indicator".format(
                len(tab["slips"]), len(tab.get("outages") or []), nflag
            )
        )

    # --- double differences of the float ambiguities against those of n_cyc
    ngroup = nskip = 0
    worst_dd = 0.0
    names = sorted(stations)
    nint = {(k, a[2]): a[3] for k, lst in arcs.items() for a in lst}
    for sig in signals:
        for ia in range(len(names)):
            for ib in range(ia + 1, len(names)):
                sats = sorted(
                    s for s in seen if (names[ia], s, sig) in amb and (names[ib], s, sig) in amb
                )
                for i in range(len(sats)):
                    for j in range(i + 1, len(sats)):
                        quad = [
                            (names[ia], sats[i]),
                            (names[ia], sats[j]),
                            (names[ib], sats[i]),
                            (names[ib], sats[j]),
                        ]
                        f = [amb[(s, v, sig)] for s, v in quad]
                        dd = f[0][0] - f[1][0] - f[2][0] + f[3][0]
                        ok = ~np.isnan(dd)
                        key = np.stack([x[1] for x in f], axis=1)
                        for ids in np.unique(key[ok], axis=0):
                            pick = ok & np.all(key == ids, axis=1)
                            n4 = [
                                nint[((s, v, sig), int(a))]
                                for (s, v), a in zip(quad, ids, strict=True)
                            ]
                            want = n4[0] - n4[1] - n4[2] + n4[3]
                            if not noise_on:
                                worst_dd = max(worst_dd, np.abs(dd[pick] - want).max())
                            elif pick.sum() < args.dd_min_epochs:
                                nskip += 1
                                continue
                            else:
                                worst_dd = max(worst_dd, abs(dd[pick].mean() - want))
                            ngroup += 1
    print(
        "dd: {} groups, largest difference from the integer {:.4f} cycles".format(ngroup, worst_dd)
    )
    if len(names) > 1 and (not ngroup or worst_dd > (0.2 if noise_on else 0.01)):
        fail(
            "dd: the double differences of the phase are not those of n_cyc ({} groups)".format(
                ngroup
            )
        )
    if nskip:
        print("dd: {} groups shorter than {} epochs not gated".format(nskip, args.dd_min_epochs))

    # --- what the dataset is expected to hold
    reasons = {r["start_reason"] for r in tab["arcs"]} | {r["end_reason"] for r in tab["arcs"]}
    for reason in args.expect_reason:
        if reason not in reasons:
            fail("arcs.csv: no arc with the reason " + reason)
    lines = {",".join(r.values()) for r in tab["arcs"]}
    for row in args.expect_arc:
        if row not in lines:
            fail("arcs.csv: no row " + row)
    for name, rows in (
        ("iode_changes", args.expect_iode),
        ("slips", args.expect_slip),
        ("outages", args.expect_outage),
    ):
        lines = {",".join(r.values()) for r in tab.get(name) or []}
        for row in rows:
            if row not in lines:
                fail("{}.csv: no row {}".format(name, row))
    for sat in args.no_brdc:
        if sat not in seen or sat not in by_sat or any(r["iode"] for r in by_sat[sat]):
            fail("{}: expected observed and without a broadcast record".format(sat))
    for item in args.health:
        sat, value = item.split("=")
        if sat not in seen or sat not in by_sat or any(r["health"] != value for r in by_sat[sat]):
            fail("{}: expected observed and with health {}".format(sat, value))
    for sat in args.unobserved:
        if sat in seen:
            fail("{}: expected without observations".format(sat))

    if errors:
        print("{} check(s) failed".format(len(errors)))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
