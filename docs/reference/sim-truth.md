# Simulation Truth Specification (`mrtk sim`) — v0.5

Status: v0.5, fixed as §6 says. `mrtk sim` is under development: this page specifies the interface it is built to, and parts of it are not implemented yet. The [CLI reference](../guide/cli.md#mrtk-sim) says what the current version does.

Defines the truth output of `mrtk sim`, the network-scale observation simulator, and the conventions that both the simulator and an estimator validated against it must follow. Inputs to the simulator are specified in [Simulation Input Specification](sim-input.md).

## 1. Scope of v0

- Systems: GPS. Signals: L1C, L2W (others added in minor versions).
- Purpose: validate estimation logic (filter, datum, ambiguity resolution, stations joining and leaving) against a known truth. An estimator that uses the same physical models as the simulator cannot validate those models this way: that takes real data.

## 2. Observation equations (sign conventions)

For station `r`, satellite `s`, signal `j` with frequency `f_j`, at receive time `t` (GPST):

```
P_r,j^s = rho + c (dt_r - dt^s) + T + mu_j I + d_r,j - d_j^s + m_P + e_P
L_r,j^s = rho + c (dt_r - dt^s) + T - mu_j I + lambda_j (N + b_r,j - b_j^s) + m_L + e_L     (L in metres)
```

| Symbol | Meaning | Unit |
|---|---|---|
| `rho` | geometric range between the satellite reference point at transmit time and the station at receive time, in ECEF including the Earth-rotation (Sagnac) term. The simulator uses the first-order form of that term, `omega_e (x^s y_r - y^s x_r) / c` added to the distance between the two ECEF positions, as MRTKLIB's `geodist()` does; it is within about 0.1 mm of an exact rotation of the satellite position by the light time | m |
| `dt_r` | receiver clock: receiver clock reading minus GPST | s |
| `dt^s` | effective satellite clock = `clk_s + dt_rel`, where `clk_s` is the product clock (the value of the truth table, §5.2) and `dt_rel = -2 (r . v) / c^2` is the periodic relativistic term | s |
| `T` | slant tropospheric delay (below) | m |
| `I` | slant ionospheric delay on the reference frequency L1 (1575.42 MHz) | m |
| `mu_j` | `(f_L1 / f_j)^2` | - |
| `d_r,j`, `d_j^s` | receiver / satellite code bias | m |
| `N` | integer ambiguity of the current arc | cycles |
| `b_r,j`, `b_j^s` | receiver / satellite phase bias (real valued) | cycles |
| `m_P`, `m_L` | multipath (time-correlated) | m |
| `e_P`, `e_L` | thermal noise (white) | m |

`I` relates to STEC by `I = 40.3e16 * STEC / f_L1^2` with STEC in TECU.

**Epoch tag.** As in a real receiver, the epoch written with an observation is the receiver clock reading `t_tag`, which lies on the nominal epoch grid. The observation is taken at the true receive time `t = t_tag - dt_r`: the geometry (`rho`, satellite clock, azimuth and elevation) is evaluated for that `t`, and `c dt_r` enters the ranges as written above. Nothing is corrected for the receiver clock afterwards: the RINEX header has no `RCV CLOCK OFFS APPL` record, which means that no offset is applied.

What varies in time by itself is taken at `t_tag`: the zenith delays and gradients, the time of the mapping functions, the local time of the ionosphere, the biases, the multipath, the receiver clock, and every external series ([sim-input.md §2.1](sim-input.md#21-evaluation-of-a-time-series)). A value of a table or of an input file at the epoch of an observation is therefore the value in that observation.

**Troposphere.** With the azimuth `a`, the elevation `e` and the hydrostatic and wet mapping functions `m_h`, `m_w` of the convention `tropo_mapping`:

```
T = m_h(e) ZHD + m_w(e) ZWD + m_w(e) cot(e) (G_N cos(a) + G_E sin(a))
```

`ZHD`, `ZWD`, `G_N` and `G_E` are in metres (`zhd_m`, `zwd_m`, `grad_n_m`, `grad_e_m`). The gradients are delays: an estimator whose gradients are factors of the zenith wet delay, like the PPP engine of MRTKLIB, multiplies its values by `ZWD` before the comparison.

**Height.** The mapping functions and the hydrostatic delay take the **ellipsoidal height** of the station, not the height above mean sea level ([sim-input.md §1.5](sim-input.md#15-components-and-builtin-models)). An estimator must use the same definition, or its zenith hydrostatic delay differs from the truth by about 0.3 mm per metre of geoid height.

**Azimuth and elevation.** Those of the straight line from the station at receive time to the satellite position at transmit time, both in ECEF, in the local frame of the ellipsoid. The rotation of the Earth during the light time is not applied to the direction, as in MRTKLIB's `geodist()` and `satazel()`; it would change the direction by at most 7 microradians, which is about 0.5 mm of tropospheric delay at an elevation of 10 degrees.

## 3. Conventions (must match between simulator and estimator)

Each convention is recorded in the manifest (`conventions` object). The estimator must refuse or warn on a mismatch.

| Key | v0 value | Notes |
|---|---|---|
| `time_system` | `GPST` | |
| `frame` | frame of the truth: the coordinate system that the SP3 header names in `final-product` mode (e.g. `IGS20`), `WGS84` in `none` mode | not a configuration key, so it cannot contradict the product. The simulator transforms no coordinates: station coordinates must be given in this frame |
| `epoch_tag` | `receiver-clock` | the observation epoch is the receiver clock reading (§2) |
| `sat_reference_point` | `APC` | satellite positions are treated as antenna phase centre; satellite PCO/PCV off |
| `rcv_reference_point` | `ARP` | receiver PCO/PCV off |
| `relativity_periodic` | `on` (`-2 r.v / c^2`); `broadcast` in `none` mode (the form of §4) | applied identically by both sides; added to `clk_s`, never contained in it |
| `shapiro` | `off` | |
| `phase_windup` | `off` | |
| `solid_tide`, `ocean_loading`, `pole_tide` | `off` | true station coordinates are static |
| `clock_datum` | `IF(C1W,C2W)` | product clock is the clock of the ionosphere-free combination of these codes; simulated satellite code biases satisfy `IF(d_C1W^s, d_C2W^s) = 0` |
| `tropo_mapping` | `GMF` (default) or `NMF`, from the configuration | mapping functions of the troposphere: the Global Mapping Function (Boehm et al. 2006) or the Niell Mapping Function (Niell 1996), with the ellipsoidal height (§2). Written whether or not the troposphere is on. The GMF of `mrtk sim` is derived from software of the IERS Conventions Center, whose licence asks for an acknowledgement in published work ([licences](../index.md#license)) |

Turning a `off` item `on` is a minor version change and both sides must support it.

## 4. Orbit and clock modes

| Mode | Truth position / clock | Broadcast given to the user | Use |
|---|---|---|---|
| `final-product` (default) | interpolated final product (SP3 + CLK) | real broadcast navigation file | normal validation; same-day comparison with real data |
| `broadcast+synthetic` | broadcast + synthetic error | real broadcast navigation file | controlled error magnitudes (ablation) |
| `none` | broadcast itself | real broadcast navigation file | orbit/clock errors switched off |
| `propagated` (reserved) | numerical propagation | broadcast fitted to the propagated orbit | validation of orbit determination, new constellations |

In `final-product` mode the truth is **defined** as the product interpolated with the recorded method; product errors are irrelevant inside the simulation. Optional synthetic high-frequency clock noise may be added (recorded in the manifest).

In `none` mode the truth is the broadcast ephemeris exactly as MRTKLIB evaluates it for a user. The periodic relativistic term is then the one of the broadcast user algorithm (`F e sqrt(A) sin E` of the interface specification), not `-2 r.v / c^2` computed from the position and velocity. The two forms differ slightly, and the choice makes observations of this mode agree with broadcast positioning by MRTKLIB to the rounding of the observation file.

**Broadcast record of an epoch.** The record that the truth tables call current (`iode`) is, in v0, the record of the navigation file whose time of ephemeris is closest to the epoch: the rule of MRTKLIB's `seleph()`. A user in real time holds the latest record received so far, which can be a different one; that rule may be added as an option in a later minor version.

**Satellites without truth.** A satellite is observed only while the mode has a truth for it. In `final-product` mode that takes an orbit and a clock in the products at the transmit time, as MRTKLIB interpolates them: a satellite that the SP3 files do not hold has none, and neither has one whose clock records are missing around the epoch. No satellite has a truth before the first or after the last record of the orbit or of the clock product, nor between two records of one of them that have missing epochs between them ([sim-input.md §1.4](sim-input.md#14-orbit-and-clock)), although MRTKLIB gives a value there. An observation is generated only when its transmit time has a truth: one whose signal left the satellite before the first record is not. In `none` mode it takes a broadcast record that is valid at the epoch. When the truth of a tracked satellite goes missing, its arcs end with the reason `no_orbit_clock`; when it returns, new arcs start with the same reason (§5.2).

**Satellites a user cannot use.** In `final-product` mode a satellite is observed whether or not the navigation file has a record for it, and in every mode whether or not its record says that it is healthy: a real receiver tracks such a satellite too. `sat_orbit_clock.csv` leaves `iode` and the broadcast columns empty when there is no record, and gives the health word of the record in `health`. Excluding the satellite is the decision of the estimator.

## 5. Output layout

A truth dataset is a directory:

```
<dataset>/
  manifest.json
  stations.csv
  sat_orbit_clock.csv
  iode_changes.csv
  sat_bias.csv           (builtin sources only)
  rcv_clock.csv          (builtin sources only)
  rcv_bias.csv           (builtin sources only)
  tropo.csv              (not when the troposphere component is none)
  iono.csv               (builtin sources only)
  arcs.csv
  slips.csv
  outages.csv            (not when the outages component is none)
  link.csv               (optional, builtin link-level components only)
  obs/<station>.<ext>    observations (RINEX and/or RTCM3 MSM)
```

### Principles

1. **Observations and truth are different things.** Observations go to RINEX or RTCM3 (§5.3). Truth tables describe how each observation was composed; no observation format can carry them.
2. **Do not write what can be derived.** Elevation/azimuth (from geometry), slant tropospheric delay (from zenith delays and the recorded mapping function) and `iono_m` (from STEC) are never written.
3. **External inputs are their own truth.** For a component with `source = "external"`, the input file plus its declared interpolation method *is* the truth. The simulator does not write it back; the manifest records the input file name and SHA-256, and matching tools read the input file directly. One quantity is not in such a file: the zenith hydrostatic delay of an external troposphere, which is always that of the simulator. `tropo.csv` is therefore written for an external source as well, with `zhd_m` alone. Schedules of slips and outages are the other exception: `slips.csv`, `outages.csv` and the reasons of `arcs.csv` say what became of the rows of the schedule in this dataset, on which arcs a slip acted, how large a `random` one was, and which rows had no effect.
4. **Builtin random components are regenerated, not stored.** Link-level multipath and noise are not quantities an estimator of network corrections estimates, and they are not used for matching. They are written only on request (`link.csv`, diagnostic) and can be regenerated deterministically at any rate from the manifest.
5. Consequently the only link-level tables that are always written are `arcs.csv` and `slips.csv`, which are event records and stay small. `iono.csv` is the one link-level table with a rate: the ionosphere is a quantity that an estimator of network corrections estimates, and a builtin one is in no input file. `slips.csv` has only its header row when no slip was injected.
6. **A part holds its own rows.** A run that generates a part of a dataset ([sim-input.md §5](sim-input.md#5-partial-generation)) writes a dataset directory of its own: a manifest, the observation files of its stations, and in each table the rows of its stations and its span and no other. Every row is the same as in one run of the whole configuration. A part can be read without the others: the rows of a table with a rate enclose the observations of the part (§5.2), so two parts that follow each other both hold the rows around the boundary, as they both hold an arc that the boundary cuts. Whether the parts of a dataset together have all rows of the one run is said for each table in §5.2 ("Rows of the parts together").

Format: CSV with a header row, UTF-8, comma separated, optionally gzip-compressed (`.csv.gz`). A field without a value is empty. Epoch column `epoch` is GPST as ISO 8601 with milliseconds, e.g. `2026-01-15T00:00:00.000`. Rows are sorted by `epoch`, then by the key columns in the order listed. A table without an `epoch` column is sorted by its key columns in the order listed (`arcs.csv`: `station, sat, signal, arc_id`).

### 5.1 `manifest.json`

```json
{
  "spec": "sim-truth-v0",
  "spec_version": "0.5",
  "status": "complete",
  "generator": {"name": "mrtk sim", "version": "", "git": ""},
  "scenario": "",
  "config_sha256": "",
  "seed": 0,
  "period": {"start": "", "end": "", "interval_s": 1.0},
  "subset": {"partial": false, "stations": [], "start": "", "end": ""},
  "systems": ["GPS"],
  "signals": ["L1C", "L2W"],
  "conventions": {},
  "orbit_clock": {"mode": "final-product", "sp3_interp": "lagrange-10", "clk_interp": "linear", "clock_hf_noise": "off"},
  "components": {"<component>": {"source": "builtin|external|none", "params": {}, "params_sha256": "", "interp": "hold|linear|cubic"}},
  "inputs": [{"role": "stations|nav|sp3|clk|external", "file": "", "path": "", "sha256": "", "component": ""}],
  "table_rates_s": {"sat_orbit_clock": 30.0, "sat_bias": 30.0, "rcv_bias": 30.0, "tropo": 30.0, "iono": 30.0},
  "link_diagnostics": false,
  "tables": ["stations.csv", "sat_orbit_clock.csv"],
  "observation_outputs": [{"format": "rinex-3.05", "files": []}, {"format": "rtcm3-msm7", "files": []}],
  "outputs": [{"file": "stations.csv", "sha256": ""}]
}
```

- `spec` names this specification and its major version. `spec_version` is the version of this page that the dataset follows (`0.5`): a reader checks `spec`, and learns from `spec_version` which additions of the minor versions (§6) the dataset has.
- `status` is `complete` when every file of the dataset is written, and `incomplete` before. The simulator writes the manifest first, with `incomplete` and the files the run is going to write, and replaces it at the end of the run; it also marks the manifest of a dataset `incomplete` before `--overwrite` removes a file of it. **A reader must not use a dataset whose `status` is not `complete`**: the run that wrote it stopped, and files that the manifest lists are missing or cut short. A manifest is replaced as a whole (written as `manifest.json.tmp` and renamed), so the directory never holds a part of one. `manifest.json.tmp` is a working name of the simulator: a file or a link of that name in the output directory is removed, of a link the link only, and does not make the directory count as not empty.
- `generator` identifies the program: `version` is the MRTKLIB version and `git` is the description of the source it was built from, as `mrtk --version` prints it (`git describe --always --dirty --tags --match 'v*'`: the last version tag, the number of commits since, the abbreviated commit, and `-dirty` when the working tree had uncommitted changes). It is `unknown` for a build outside a git checkout. A dataset is determined by the configuration, its inputs, the seed and the generator; the bytes of the manifest therefore differ between two builds.
- `components` lists every component of the input specification, each with the source actually used; a component omitted from the configuration appears with `"source": "none"`.
- `params` of a builtin component holds the effective parameters of its model, every key of [sim-input.md §1.5](sim-input.md#15-components-and-builtin-models) with the value that was used, in alphabetical order of the keys: the value of the configuration, or the default of the generator where the configuration has none. Defaults can change between versions of the generator, so the values are written, not only their hash. It is an empty object for the other sources and for a builtin model without parameters.
- A parameter is written with its type ([sim-input.md §1.5](sim-input.md#15-components-and-builtin-models)). A real number is written as C's `%.17g` writes it, with `.0` added when that text has no decimal point, before the exponent if it has one: `1.0`, `3600.0`, `1.0e-08`, and `0.29999999999999999` for `0.3`. Seventeen significant digits give the same double back, and the decimal point makes the value a real number for every reader of JSON, also when the configuration wrote an integer. An integer parameter (`max_delta_cyc`) is written without a decimal point.
- The manifest holds the values that were used, also where the configuration left a key out and a default applied (`orbit_clock.mode`, the table rates, `params`). `orbit_clock` has `sp3_interp` and `clk_interp` only in the mode that uses them.
- `config_sha256` is the hash of the configuration as [sim-input.md §1.6](sim-input.md#16-hash-of-the-configuration) defines it: of its keys in a fixed order, with the value of a number and not its spelling, and with the content of an input file in place of its path. It does not depend on the directory of the configuration file or of its inputs, nor on `output.dir`, and it is the same for every part of a dataset.
- `subset` says which part of the dataset the directory holds: `stations` in the order of their names, and the span `start` <= epoch < `end`. `partial` is `true` when the run generated a part of the dataset (`--stations` or `--span` left out a station or an epoch), and `false` for a run of the whole configuration, in which the stations are all those of the station file and the span is the period. It says nothing about whether the run finished: that is `status`.
- `tables` lists the truth tables of the directory, and `observation_outputs` the observation files by format, only the formats that were written. Together with the manifest they are the files of the dataset; `mrtk sim --overwrite` removes these and no other.
- `outputs` lists every file of the dataset but the manifest, the tables in the order of `tables` and then the observation files in the order of `observation_outputs`, each with the SHA-256 of its content. The list is written when the status becomes `complete`; the manifest that a run writes first has an empty list. It says something only under the status `complete`: a manifest that `--overwrite` marked `incomplete` still holds the hashes of the files being removed.
- `inputs` lists the station file, the orbit and clock files (roles `nav`, `sp3`, `clk`) in the order of the configuration, and the files of the components with an external source (role `external`) in the order of `components`, each with `file`, the name of the file without its directory, `path`, the path exactly as the configuration writes it, and the SHA-256 of its content. A relative path stays relative (to the directory of the configuration file, [sim-input.md §1](sim-input.md#1-configuration-file-simtoml)); nothing is made absolute. An input of the role `external` has the key `component` with the name of its component; the others do not have the key.
- A component whose external source is a time series has the key `interp` with its interpolation method ([sim-input.md §2.1](sim-input.md#21-evaluation-of-a-time-series)); no other component has it.
- `params_sha256` of a builtin component is the SHA-256 of the parameters of `params`, written as one `key=value` line per parameter, each ended by a line feed, sorted by key. A number is written as in `params` (`sigma_m=1.0`), a string without quotes. It is an empty string for the other sources and for a builtin model without parameters.
- `scenario` is the string of the key `scenario` of the configuration, a label that the simulator copies and does not interpret; it is empty when the configuration has no such key.
- `link_diagnostics` is a boolean, as in the configuration.
- The manifest holds no wall-clock time, and no path but those of `inputs`, which are the strings of the configuration: two runs of the same configuration file with the same build write the same bytes.

### 5.2 Tables

| File | Columns |
|---|---|
| `stations.csv` | `station, x_m, y_m, z_m, antenna, receiver, tier` |
| `sat_orbit_clock.csv` | `epoch, sat, x_m, y_m, z_m, clk_s, iode, health, bx_m, by_m, bz_m, bclk_s, d_radial_m, d_along_m, d_cross_m, d_clk_m` |
| `iode_changes.csv` | `epoch, sat, iode_old, iode_new` |
| `sat_bias.csv` | `epoch, sat, signal, role, code_bias_m, phase_bias_cyc` |
| `rcv_clock.csv` | `epoch, station, clk_s` |
| `rcv_bias.csv` | `epoch, station, signal, code_bias_m, phase_bias_cyc` |
| `tropo.csv` | `epoch, station, zhd_m, zwd_m, grad_n_m, grad_e_m` |
| `iono.csv` | `epoch, station, sat, stec_tecu` |
| `link.csv` (optional) | `epoch, station, sat, signal, mp_code_m, mp_phase_m, noise_code_m, noise_phase_m` — only columns of builtin components |
| `arcs.csv` | `station, sat, signal, arc_id, start, end, n_cyc, start_reason, end_reason` |
| `slips.csv` | `epoch, station, sat, signal, arc_from, arc_to, delta_n_cyc, lli_flagged` |
| `outages.csv` | `station, start, end, kind` |

Definitions:

- A table with a rate (`sat_orbit_clock.csv`, `sat_bias.csv`, `rcv_bias.csv`, `tropo.csv`, `iono.csv`) is written on its own grid, the epochs `period.start + m * rate` with `m` an integer, whatever the observation interval. A rate is a multiple of 0.001 s. The rows go from the last grid epoch that is at least 0.1 s before the first observation epoch to the first grid epoch at or after the last observation epoch, so that the truth of every observation lies between two rows. The 0.1 s are there because the satellite quantities of an observation belong to the transmit time, a light time (0.07 s to 0.09 s for GPS) and the receiver clock offset before the epoch tag. The first row is therefore earlier than `period.start` (`m = -1` at a rate of 0.1 s or more). There are three exceptions. An external receiver clock can have an offset for which 0.1 s are not enough: more than 0.01 s, or less than -0.06 s, where the last observation can be later than the last row. A satellite has no row at a grid epoch at which it has no truth (§4), so its observations of up to one rate before a gap of the truth and after it can lie outside its rows. In `iono.csv` a satellite has no row while it is below the horizon either: with an elevation mask near 0, or with a rate that is long compared with the time from the horizon to the mask, the first and the last observations of a pass can lie outside its rows. The last row is later than `period.end` when the period is not a multiple of the rate. In a part of a dataset the observation epochs are those of the part.
- **Rows of the parts together.** The parts of a dataset that one configuration defines ([sim-input.md §5](sim-input.md#5-partial-generation)), when they cover all stations and the whole period, have together and without duplicates these rows of the run of the whole configuration:

    | Table | Parts by station | Parts by span |
    |---|---|---|
    | `stations.csv`, `rcv_clock.csv`, `iode_changes.csv`, `arcs.csv`, `slips.csv`, `outages.csv` | all rows | all rows |
    | `sat_orbit_clock.csv`, `sat_bias.csv`, `rcv_bias.csv`, `tropo.csv`, `iono.csv` | all rows | all rows when the rate of the table is at least half of `interval_s`; with a shorter rate, rows between two parts can be missing |

    The missing rows lie between the last observation epoch of one part and the first one of the next, where no observation needs them: at an interval of 5 s and a rate of 1 s they are those of three grid epochs at each boundary, at most `ceil(interval_s / rate) - 2`. Whatever the rates, each part has every row that its own observations need and that the whole dataset has.
- **Choice of a rate.** The two rows around an observation are enough where the values are interpolated linearly. The orbit is not linear: it takes a polynomial through several rows of `sat_orbit_clock.csv`, and a short period, or a short part of a dataset, has few of them. For GPS at the default rate of 30 s the largest position error of a polynomial through all rows was 151 mm with three rows, 0.5 mm with four and 0.01 mm with five. A period or a part that is at least four times as long as the rate has five rows; for a shorter one choose a smaller rate. The clock of a product is linear between the records of the product, so linear interpolation of `clk_s` is exact only when the rows fall on those records: when the rate divides their interval and `period.start` lies on a record or a multiple of the rate from one. Otherwise the error grows with the rate: with a clock product of 30 s it reached 3 mm at a rate of 2 s, 16 mm at 10 s and 49 mm at 30 s, and 98 mm at 60 s, which is longer than the interval of the records. The observations do not depend on the rates. (Measured on 10 minutes of one final product with 31 satellites.)
- `sat_orbit_clock.csv` has one row per epoch of its grid (`table_rates_s.sat_orbit_clock`, default 30 s) and per satellite of the selected systems that has a truth at that epoch (§4), whether or not a station observes the satellite. A row outside the period is written like any other; a satellite without a truth there has none, and before the first and after the last record of the orbit or of the clock product no satellite has one. Positions and clocks are those of the satellite at that GPST epoch (not at a transmit time), in ECEF at that epoch.
- `x/y/z_m`, `clk_s`: truth (product, interpolated). `bx/by/bz_m`, `bclk_s`: computed from the broadcast record identified by `iode` (§4). `health` is the health word of that record (GPS: 0 is healthy). `iode`, `health` and the columns after them are empty when the navigation file has no record that is valid at the epoch.
- `clk_s` and `bclk_s` do not contain the periodic relativistic term, like the clocks of a clock product and of an SSR correction. The effective satellite clock of the observation equations is `dt^s = clk_s + dt_rel` (§2).
- `d_*`: truth minus broadcast. Position difference in the satellite radial / along-track / cross-track frame built from the broadcast position `r` and velocity `v`, both in ECEF: `v` is the velocity in the Earth-fixed frame (the time derivative of the ECEF position), not the inertial velocity. Along-track `v / |v|`, cross-track `r x v / |r x v|`, radial = along-track x cross-track. These are the axes with which MRTKLIB applies an SSR orbit correction (`satpos_ssr()`). `d_clk_m = c (clk_s - bclk_s)`. These are the true SSR orbit and clock corrections with respect to the given IODE (the sign of a correction message is applied by the encoder, not here).
- `iode_changes.csv`: one row per change of the current broadcast record of a satellite, looked for at every epoch of the observation grid (`period.start + k * interval_s`) whatever the table rates, for every satellite of the selected systems. `epoch` is the first such epoch at which `iode_new` is current. The table covers the rows of `sat_orbit_clock.csv`: the epochs after its first row, to the first one at or after its last row, so that every change of `iode` between two of those rows has its time here, also one at `period.end`. `iode_old` or `iode_new` is empty when there is no record before or after the change.
- Tables marked "builtin sources only" are written only when that component's source is `builtin`; for `external` sources the input file is the truth (principle 3). `tropo.csv` is written for both.
- `sat_bias.csv`: `role` is `obs` for a signal of `observables.signals` and `datum` for a signal that is written only because the clock datum names its code (`L1W` when the observed signals are L1C and L2W). A `datum` row has an empty `phase_bias_cyc`. With these rows the condition `IF(d_C1W, d_C2W) = 0` can be checked from the table alone. The table has the satellites of `sat_orbit_clock.csv` at each epoch of its grid. It is written when the code or the phase bias is builtin; the column of the one that is not is empty, and there are no `datum` rows when the code bias is not builtin. `rcv_bias.csv` follows the same rule for its two columns.
- `rcv_clock.csv` has one row per station and observation epoch; `epoch` is the epoch tag and `clk_s` is `dt_r` of that observation (§2).
- `tropo.csv` has one row per station and epoch of its grid (`table_rates_s.tropo`, default 30 s). The builtin zenith wet delay is linear between nodes every 30 s from the period start ([sim-input.md §1.5](sim-input.md#15-components-and-builtin-models)), so the rows of the default rate, interpolated linearly, give the value in every observation. The slant delay follows from the row, the geometry and the mapping functions (§2). When the source is external, `zwd_m`, `grad_n_m` and `grad_e_m` are empty and the input file has them (principle 3).
- `iono.csv` has one row per station, satellite and epoch of its grid (`table_rates_s.iono`, default 30 s) for which the satellite has a truth (§4) and is above the horizon of the station, whatever the elevation mask. `stec_tecu` is the STEC of the link at that epoch, and `I = 40.3e16 * stec / f_L1^2` (§2). It varies with the geometry, so the values between the rows are an interpolation. At the default rate, linear interpolation reproduces the delay on L1 to 0.1 mm for 99 % of the links with the default parameters (measured over 22 hours and three stations). The exception is the kink of the builtin model at the local times 8 h and 20 h of the pierce point: there the error reaches 4.5 mm above an elevation of 10 degrees and 9 mm at the horizon, in the one interval that holds the kink. The errors grow with `vtec_amplitude_tecu` (29 mm and 58 mm at 95 TECU). A smaller rate reduces them. In `none` mode the satellite position jumps when the current broadcast record changes, and the STEC with it, so the interval that holds a row of `iode_changes.csv` has an error of its own: at most 0.9 mm in the same measurement, and more when the two records describe different orbits. Such an interval is better left out of a comparison.
- `arcs.csv`: `arc_id` numbers the arcs of one station, satellite and signal from 1. `start_reason` / `end_reason` ∈ `start, rise, set, no_orbit_clock, slip, outage, receiver_reset, end`. `n_cyc` is the integer `N` of the arc. `start` and `end` are the first and last observation epochs of the arc (both inclusive). The epoch of a slip is the first epoch of the new arc.
- `n_cyc` lies between -1000 and 1000 for an arc that does not start with a slip. One that does has the `n_cyc` of the arc before it plus the `delta_n_cyc` of the slip, which can lie outside that range. Between two arcs of a signal there is an epoch without an observation, except where the second one starts with a slip or with a reset that lost no epoch.
- An arc starts with `start` at the first epoch of the period, with `rise` when the satellite comes above the elevation mask, and with `no_orbit_clock` when the truth of the satellite returns, or begins after the start of the period (§4). It ends with `set`, with `no_orbit_clock` when the truth goes missing, and with `end` at the last epoch of the period. It ends with `slip` before a slip and starts with `slip` at it. It ends with `outage` or `receiver_reset` before an outage, by the kind of the outage, and every arc that starts at the first epoch after the outage has the reason of that outage, also of a satellite that rose during it. When several outages follow each other without an observation between them, the first and the last one give the two reasons ([sim-input.md §4](sim-input.md#4-arc-rules-simulator-internal-stated-for-reference) says which reason is written when causes meet). The elevation is that at the true receive time of the epoch (§2).
- Arcs are a property of the whole period. A part of a dataset lists the arcs that have an epoch in its span, each with the `arc_id`, the `n_cyc`, the reasons and the `start` and `end` it has in the whole period, also when they lie outside the span. An arc that a boundary between two parts cuts is therefore the same row in both.
- `slips.csv`: one row per injected slip and signal, from the builtin model or from a schedule. `epoch` is the first epoch of the new arc `arc_to`, which is `arc_from + 1`, and `delta_n_cyc` is the `n_cyc` of `arc_to` minus that of `arc_from`. `lli_flagged` is `true` if the loss-of-lock indicator was set in the RINEX output. A slip of a schedule that was ignored has no row. In a part, `arc_from` can be an arc that ends before the part and is not in its `arcs.csv`.
- `outages.csv`: one row per outage that acts on an observation epoch of the period, from the builtin model or from a schedule. `kind` ∈ `maintenance, receiver_reset, data_gap`. `start` and `end` are the times of the schedule, `end` not included, and can lie outside the period or between two epochs; those of the builtin model are observation epochs, or the end of the period for an `end`. A `receiver_reset` that loses no epoch acts on the first observation epoch at or after its `end`. A part has the outages that act on an epoch of its span, with the times they have in the whole period. The columns are those of the schedule ([sim-input.md §3](sim-input.md#3-external-input-formats)): the table can be given back to the simulator as one.

### 5.3 Observation outputs

- `rinex-3.05` (default) for post-processing, and/or `rtcm3-msm7` for streaming. Conversion between the two may use existing MRTKLIB tools; the manifest lists every observation file with its format.
- RINEX files are `obs/<station>.rnx`, one per station. This version writes the code and the phase of every signal (`C1C L1C C2W L2W` for the v0 signals); Doppler and signal strength are not written.
- The `DATE` field of the RINEX header is the period start (in UTC, as the format asks), not the time of the run, so that two runs write the same bytes. `TIME OF FIRST OBS` and `TIME OF LAST OBS` are the first and the last epoch of the file that have an observation, so they differ between a part and the whole dataset; the rest of the header and the observation records do not.
- **Quantization**: RINEX and RTCM3 have finite resolution. Truth values are defined *before* quantization; the rounding error is part of the observation noise. It is far below a cycle, so a check of double-differenced ambiguities against integers is not affected.
- **Loss-of-lock indicator.** Bit 0 is set (`1` after the phase value) on a signal at the epoch of a slip whose `lli_flagged` is `true`, and at the first epoch of an arc whose `start_reason` is `outage` or `receiver_reset`. No other phase has an indicator: not a slip with `lli_flagged` `false`, which an estimator has to find by itself, and not an arc that starts with a rise or with the period. The other bits are not used.

## 6. Versioning

- Adding a column, table or convention key with a default: minor (v0.x).
- Changing a sign convention, a unit, a column meaning or the layout: major (v1).
- v0.2 is fixed by the merge of the first implementation of `mrtk sim` into the `develop` branch of MRTKLIB. Before that merge it was a draft, amended in place, each amendment with its date under Changes. Every later change to this specification or to the input specification takes a new version number, common to both and fixed by the merge that brings it, and a dataset names the version it follows in `spec_version` of its manifest (§5.1).

### Changes

- v0.5 (2026-12-24). The `spec` identifier stays `sim-truth-v0`.
    - `slips.csv` holds the injected slips, and `outages.csv` is written when the outages are not `none`, both also for an external schedule (§5, §5.2). A dataset without slips has the header row alone, as before.
    - `arcs.csv`: `n_cyc` after a slip, arcs that follow each other without a lost epoch, and when the reasons `slip`, `outage` and `receiver_reset` apply (§5.2).
    - The loss-of-lock indicator of the RINEX files: at the flagged slips, and at the first epoch of every arc that starts after an outage or a reset; v0.4 named only the slips (§5.3).
    - The first row of a table with a rate is at least 0.1 s before the first observation epoch. v0.4 took the last grid epoch before it, which did not enclose the first observation when the rate was shorter than a light time, or when a part started less than a light time after a grid epoch (§5.2). Every other dataset keeps its rows.
    - Corrected: which rows the parts of a dataset have together. v0.4 said that they are always those of the whole dataset; tables with a rate shorter than half the observation interval can lack rows between two parts, in v0.4 as well (§5, §5.2).
    - How the rate of a table limits the interpolation of the orbit and the clock (§5.2).
    - `params` can hold an integer (`max_delta_cyc` of `slips`) (§5.1).
    - A dataset without slips and outages is the same as in v0.4, except for the manifest and for the first rows named above.
- v0.4 (2026-12-23). The `spec` identifier stays `sim-truth-v0`.
    - The composition of the slant tropospheric delay with its gradients, the ellipsoidal height, and the azimuth and elevation are defined (§2).
    - The atmosphere, the biases and the external series are taken at the epoch tag; v0.3 said that the atmosphere is evaluated at the true receive time (§2). No generator of v0.3 had an atmosphere.
    - `tropo_mapping` is `GMF` or `NMF` (§3).
    - New table `iono.csv` (§5, §5.2). `tropo.csv` is also written when the troposphere is external, with `zhd_m` alone (§5, §5.2).
    - `link.csv`, which no generator has written yet, loses the column `stec_tecu`: `iono.csv` has the STEC (§5, §5.2).
    - New manifest keys: `component` of an external input and `interp` of a component with an external time series (§5.1).
    - Reworded: `sat_bias.csv` has no `datum` rows when the code bias is not builtin; v0.3 could be read as empty rows (§5.2).
    - A dataset without a troposphere, an ionosphere, multipath and external sources is the same as in v0.3, except for the manifest.
- v0.3 (2026-12-23). The `spec` identifier stays `sim-truth-v0`.
    - A satellite has no truth between two product records with missing epochs between them; v0.2 interpolated across the gap (§4).
    - A satellite has no truth outside the records of the products. An observation whose transmit time is there is not generated; v0.2 held the clock of the first record for it (§4). `sat_orbit_clock.csv` and `sat_bias.csv` have no row there; the generator of v0.2 wrote rows with held or extrapolated values up to 15 minutes outside (§5.2).
    - A dataset whose products have no missing epochs and enclose its period and its table rows is the same as in v0.2, except for the manifest.
- v0.2 (2026-12-17). The `spec` identifier stays `sim-truth-v0`.
    - `clk_s` and `bclk_s` exclude the periodic relativistic term; `dt^s = clk_s + dt_rel` is stated in §2 and §5.2.
    - `sat_bias.csv` gains the column `role` and the rows of the clock-datum signals (§5.2).
    - `sat_orbit_clock.csv` has its own rate, `table_rates_s.sat_orbit_clock`; `rcv_clock.csv` is written at every observation epoch (§5.2).
    - The manifest lists every component with the source actually used; `link_diagnostics` is a boolean; `params_sha256` is defined (§5.1).
    - New convention key `epoch_tag` (§2, §3).
    - Defined: the broadcast form of the relativistic term in mode `none` and the rule that selects the broadcast record of an epoch (§4), the sort order of tables without an `epoch` column and the scope of `arc_id` (§5, §5.2), which satellites `sat_orbit_clock.csv` holds and how `iode_changes.csv` is built (§5.2), RINEX file names, observation types and header date (§5.3), when `slips.csv` and `outages.csv` are written (§5).
    - Reworded: the RINEX header has no `RCV CLOCK OFFS APPL` record, which means that no offset is applied (§2). Defined: the header date is in UTC, and `TIME OF FIRST OBS` / `TIME OF LAST OBS` are the first and the last epoch with an observation (§5.3).
    - The rules for matching an estimator's output against the truth are no longer part of this specification; §7 (versioning) became §6 and §5.4 became §5.3.
    - Added with the generation of the builtin components (2026-12-18): the manifest keys `config_sha256`, `subset` and `tables`, the input role `stations`, the rate `iono` and the number format behind `params_sha256` (§5.1); the column `health` of `sat_orbit_clock.csv` and its empty broadcast columns (§4, §5.2); the reason `no_orbit_clock` and when each reason applies (§4, §5.2); what a part of a dataset holds (§5, §5.2, §5.3); the grids of the tables, the axes of `d_*`, the empty columns of the bias tables (§5.2); `frame` comes from the product and `relativity_periodic` is `broadcast` in `none` mode (§3).
    - Amended (2026-12-18): `subset.complete` is renamed `subset.partial`, with the opposite value (`true` for a part), so that it is not read as the `complete` of `status` (§5.1).
    - Amended (2026-12-18): the manifest keys `status` and `params`, the content of `generator.git`, and how a manifest is replaced (§5.1).
    - Amended (2026-12-18): the rows of a table with a rate enclose the observations, from the grid epoch before the first observation epoch to the one at or after the last, instead of the grid epochs inside the period, and `iode_changes.csv` covers the rows of `sat_orbit_clock.csv` (§5, §5.2); the form of the Earth-rotation term (§2); the velocity behind the axes of `d_*` is the Earth-fixed one (§5.2); when v0.2 becomes fixed (§6).
    - Amended (2026-12-18), the last amendments before v0.2 is fixed: the manifest keys `spec_version` and `outputs`; `scenario` is a string copied from the configuration, no longer an object; `config_sha256` is the hash of the configuration in a canonical form and no longer that of the file; an input has its `path` as the configuration writes it; `params` are in alphabetical order, as they were written, and a real number has a decimal point, in `params` and in the lines behind `params_sha256` (§5.1).
    - Amended (2026-12-18): what becomes of an entry named `manifest.json.tmp` in the output directory (§5.1).
- v0.1 (2026-12-04): defined the arc boundaries in `arcs.csv` (§5.2).
