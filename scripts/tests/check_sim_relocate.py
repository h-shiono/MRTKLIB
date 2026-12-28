#!/usr/bin/env python3
"""check_sim_relocate.py - The hash of a `mrtk sim` configuration does not depend on where it lies.

`config_sha256` of the manifest is the hash of what is configured: the keys of
the configuration file in a fixed order, a number as its value and not as its
spelling, and the content of an input file in place of its path
(docs/reference/sim-input.md section 1.6). The script writes the same
configuration twice and generates both:

  a   relative paths, the inputs under their own names next to the file
  b   another directory, the tables and the keys in another order, comments,
      other spellings of the same values (`1` for `1.0`, a table for an inline
      table, literal strings), the inputs under other names in a third
      directory and named by absolute paths, another output directory

The two runs must give the same `config_sha256`, the same tables and
observation files and the same `outputs`. So that the test does not pass with
a hash of nothing, three more runs change one thing each, and the hash must
change: a byte of an input file, a parameter, the scenario label.
"""

import argparse
import filecmp
import json
import os
import shutil
import subprocess
import sys

CONFIG_A = """\
spec = "sim-input-v0"
seed = 7
scenario = "relocation \\"α\\" r1"

[period]
start = "2026-05-01T00:30:00"
end = "2026-05-01T00:31:00"
interval_s = 1.0

[observables]
systems = ["GPS"]
signals = ["L1C", "L2W"]
elevation_mask_deg = 10.0

[stations]
file = "in/stations.csv"

[orbit_clock]
mode = "final-product"
nav = ["in/{nav}"]
sp3 = ["in/{sp3}"]
clk = ["in/{clk}"]

[components.rcv_clock]
source = "builtin"
sigma_s = 1.0e-8
tau_s = 3600.0
[components.sat_code_bias]
source = "builtin"
sigma_m = 1.0
[components.sat_phase_bias]
source = "builtin"
[components.rcv_code_bias]
source = "builtin"
[components.rcv_phase_bias]
source = "builtin"

[output]
dir = "out"
table_rates_s = {{ sat_orbit_clock = 1.0, sat_bias = 30.0 }}
"""

CONFIG_B = """\
# the configuration of `a`, written another way
scenario = 'relocation "α" r1'
seed = 7
spec = "sim-input-v0"

[output.table_rates_s]
sat_bias = 30          # an integer for a real number
sat_orbit_clock = 1

[output]
dir = "../result"

[components.rcv_phase_bias]
source = 'builtin'
[components.rcv_code_bias]
source = "builtin"
[components.sat_phase_bias]
source = "builtin"
[components.sat_code_bias]
sigma_m = 1
source = "builtin"
[components.rcv_clock]
tau_s = 3_600
sigma_s = 0.00000001
source = "builtin"

[orbit_clock]
clk = ["{data}/c.clk"]
sp3 = ["{data}/b.sp3"]
nav = ["{data}/a.rnx"]
mode = "final-product"

[stations]
file = "{data}/points.csv"

[observables]
elevation_mask_deg = 1e1
signals = ['L1C', 'L2W']
systems = ["GPS"]

[period]
interval_s = 1
end = "2026-05-01T00:31:00"
start = "2026-05-01T00:30:00"
"""

SCENARIO = 'relocation "α" r1'

errors = []


def fail(msg):
    """Record a failed check."""
    errors.append(msg)
    print("FAIL: " + msg)


def generate(mrtk, config):
    """Run `mrtk sim` on a configuration file."""
    proc = subprocess.run([mrtk, "sim", config], capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        sys.exit("FAIL: mrtk sim {}: {}".format(config, proc.stdout + proc.stderr))


def manifest(dataset):
    """Return the manifest of a dataset directory."""
    with open(os.path.join(dataset, "manifest.json"), encoding="utf-8") as fp:
        return json.load(fp)


def variant(work, name, inputs, text):
    """Write a copy of configuration `a` with its inputs; return the path of the file."""
    base = os.path.join(work, name)
    os.makedirs(os.path.join(base, "in"))
    for path in inputs.values():
        shutil.copy(path, os.path.join(base, "in"))
    path = os.path.join(base, "sim.toml")
    with open(path, "w", encoding="utf-8") as fp:
        fp.write(text)
    return path


def main():
    """Generate the configurations and compare; return 1 when a check fails."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--mrtk", required=True, help="the mrtk executable")
    for role in ("stations", "nav", "sp3", "clk"):
        ap.add_argument("--" + role, required=True, help="input file")
    ap.add_argument("--work", required=True, help="work directory, removed first")
    args = ap.parse_args()

    work = os.path.abspath(args.work)
    shutil.rmtree(work, ignore_errors=True)
    inputs = {r: getattr(args, r) for r in ("stations", "nav", "sp3", "clk")}
    names = {r: os.path.basename(p) for r, p in inputs.items()}
    text_a = CONFIG_A.format(**names)

    conf_a = variant(work, "a", inputs, text_a)

    data = os.path.join(work, "b", "data", "x")
    os.makedirs(data)
    os.makedirs(os.path.join(work, "b", "conf"))
    for role, name in (
        ("stations", "points.csv"),
        ("nav", "a.rnx"),
        ("sp3", "b.sp3"),
        ("clk", "c.clk"),
    ):
        shutil.copy(inputs[role], os.path.join(data, name))
    conf_b = os.path.join(work, "b", "conf", "site.toml")
    with open(conf_b, "w", encoding="utf-8") as fp:
        fp.write(CONFIG_B.format(data=data))

    conf_c = variant(work, "c", inputs, text_a)
    with open(os.path.join(work, "c", "in", "stations.csv"), "a") as fp:
        fp.write("\n")  # an empty line: the same stations in another file
    conf_d = variant(work, "d", inputs, text_a.replace("sigma_m = 1.0", "sigma_m = 1.5"))
    conf_e = variant(work, "e", inputs, text_a.replace(" r1", " r2"))
    if text_a.count("sigma_m = 1.0") != 1 or text_a.count(" r1") != 1:
        sys.exit("FAIL: the configuration of the test changed")

    for conf in (conf_a, conf_b, conf_c, conf_d, conf_e):
        generate(args.mrtk, conf)
    out = {n: os.path.join(work, n, "out") for n in "acde"}
    out["b"] = os.path.join(work, "b", "result")
    man = {n: manifest(d) for n, d in out.items()}

    if man["a"]["config_sha256"] != man["b"]["config_sha256"]:
        fail("config_sha256 differs between the two places")
    if man["a"]["outputs"] != man["b"]["outputs"] or not man["a"]["outputs"]:
        fail("the hashes of the outputs differ between the two places")
    files = [o["file"] for o in man["a"]["outputs"]]
    _, mismatch, missing = filecmp.cmpfiles(out["a"], out["b"], files, shallow=False)
    if mismatch or missing:
        fail("files differ between the two places: {}".format(mismatch + missing))
    # a label with a quote and a character outside ASCII comes back as it was written
    if man["a"]["scenario"] != SCENARIO or man["b"]["scenario"] != SCENARIO:
        fail("scenario is {!r}".format(man["a"]["scenario"]))

    # the manifest holds the paths as each configuration writes them
    paths = {n: [i["path"] for i in man[n]["inputs"]] for n in "ab"}
    if paths["a"] != ["in/" + names[r] for r in ("stations", "nav", "sp3", "clk")]:
        fail("inputs of a: {}".format(paths["a"]))
    if paths["b"] != [os.path.join(data, n) for n in ("points.csv", "a.rnx", "b.sp3", "c.clk")]:
        fail("inputs of b: {}".format(paths["b"]))
    if [i["sha256"] for i in man["a"]["inputs"]] != [i["sha256"] for i in man["b"]["inputs"]]:
        fail("the hashes of the inputs differ between the two places")

    for name, what in (("c", "a byte of an input"), ("d", "a parameter"), ("e", "the scenario")):
        if man[name]["config_sha256"] == man["a"]["config_sha256"]:
            fail("config_sha256 does not change with " + what)
    # the empty line of `c` changes the hash of the input and not the dataset
    if man["c"]["outputs"] != man["a"]["outputs"]:
        fail("an empty line in the station file changed the outputs")
    if man["d"]["outputs"] == man["a"]["outputs"]:
        fail("a parameter of a builtin model did not change the outputs")

    print("config_sha256 {} in both places, {} files".format(man["a"]["config_sha256"], len(files)))
    if errors:
        print("{} check(s) failed".format(len(errors)))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
