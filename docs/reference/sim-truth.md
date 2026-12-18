# Simulation Truth Specification (`mrtk sim`) — v0.2 (draft)

Status: draft. `mrtk sim` is under development: this page specifies the interface it is built to, and parts of it are not implemented yet. The [CLI reference](../guide/cli.md#mrtk-sim) says what the current version does.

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
| `rho` | geometric range between the satellite reference point at transmit time and the station at receive time, in ECEF including the Earth-rotation (Sagnac) term | m |
| `dt_r` | receiver clock: receiver clock reading minus GPST | s |
| `dt^s` | effective satellite clock = `clk_s + dt_rel`, where `clk_s` is the product clock (the value of the truth table, §5.2) and `dt_rel = -2 (r . v) / c^2` is the periodic relativistic term | s |
| `T` | slant tropospheric delay | m |
| `I` | slant ionospheric delay on the reference frequency L1 (1575.42 MHz) | m |
| `mu_j` | `(f_L1 / f_j)^2` | - |
| `d_r,j`, `d_j^s` | receiver / satellite code bias | m |
| `N` | integer ambiguity of the current arc | cycles |
| `b_r,j`, `b_j^s` | receiver / satellite phase bias (real valued) | cycles |
| `m_P`, `m_L` | multipath (time-correlated) | m |
| `e_P`, `e_L` | thermal noise (white) | m |

`I` relates to STEC by `I = 40.3e16 * STEC / f_L1^2` with STEC in TECU.

**Epoch tag.** As in a real receiver, the epoch written with an observation is the receiver clock reading `t_tag`, which lies on the nominal epoch grid. The observation is taken at the true receive time `t = t_tag - dt_r`: the geometry (`rho`, satellite clock, atmosphere) is evaluated for that `t`, and `c dt_r` enters the ranges as written above. Nothing is corrected for the receiver clock afterwards: the RINEX header has no `RCV CLOCK OFFS APPL` record, which means that no offset is applied.

## 3. Conventions (must match between simulator and estimator)

Each convention is recorded in the manifest (`conventions` object). The estimator must refuse or warn on a mismatch.

| Key | v0 value | Notes |
|---|---|---|
| `time_system` | `GPST` | |
| `frame` | frame of the orbit product (e.g. `IGS20`) | station coordinates must be in the same frame |
| `epoch_tag` | `receiver-clock` | the observation epoch is the receiver clock reading (§2) |
| `sat_reference_point` | `APC` | satellite positions are treated as antenna phase centre; satellite PCO/PCV off |
| `rcv_reference_point` | `ARP` | receiver PCO/PCV off |
| `relativity_periodic` | `on` (`-2 r.v / c^2`) | applied identically by both sides; added to `clk_s`, never contained in it. Mode `none` uses the broadcast form (§4) |
| `shapiro` | `off` | |
| `phase_windup` | `off` | |
| `solid_tide`, `ocean_loading`, `pole_tide` | `off` | true station coordinates are static |
| `clock_datum` | `IF(C1W,C2W)` | product clock is the clock of the ionosphere-free combination of these codes; simulated satellite code biases satisfy `IF(d_C1W^s, d_C2W^s) = 0` |
| `tropo_mapping` | name of the mapping function (e.g. `GMF`) | |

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
  tropo.csv              (builtin sources only)
  arcs.csv
  slips.csv
  outages.csv            (not when the outages component is none)
  link.csv               (optional, builtin link-level components only)
  obs/<station>.<ext>    observations (RINEX and/or RTCM3 MSM)
```

### Principles

1. **Observations and truth are different things.** Observations go to RINEX or RTCM3 (§5.3). Truth tables describe how each observation was composed; no observation format can carry them.
2. **Do not write what can be derived.** Elevation/azimuth (from geometry), slant tropospheric delay (from zenith delays and the recorded mapping function) and `iono_m` (from STEC) are never written.
3. **External inputs are their own truth.** For a component with `source = "external"`, the input file plus its declared interpolation method *is* the truth. The simulator does not write it back; the manifest records the input file name and SHA-256, and matching tools read the input file directly.
4. **Builtin random components are regenerated, not stored.** Link-level multipath and noise are not quantities an estimator of network corrections estimates, and they are not used for matching. They are written only on request (`link.csv`, diagnostic) and can be regenerated deterministically at any rate from the manifest.
5. Consequently the only link-level tables that are always written are `arcs.csv` and `slips.csv`, which are event records and stay small. `slips.csv` has only its header row when no slip was injected.

Format: CSV with a header row, UTF-8, comma separated, optionally gzip-compressed (`.csv.gz`). Epoch column `epoch` is GPST as ISO 8601 with milliseconds, e.g. `2026-01-15T00:00:00.000`. Rows are sorted by `epoch`, then by the key columns in the order listed. A table without an `epoch` column is sorted by its key columns in the order listed (`arcs.csv`: `station, sat, signal, arc_id`).

### 5.1 `manifest.json`

```json
{
  "spec": "sim-truth-v0",
  "generator": {"name": "mrtk sim", "version": "", "git": ""},
  "scenario": {"name": "", "source": "", "commit": ""},
  "seed": 0,
  "period": {"start": "", "end": "", "interval_s": 1.0},
  "systems": ["GPS"],
  "signals": ["L1C", "L2W"],
  "conventions": {},
  "orbit_clock": {"mode": "final-product", "sp3_interp": "lagrange-10", "clk_interp": "linear", "clock_hf_noise": "off"},
  "components": {"<component>": {"source": "builtin|external|none", "params_sha256": ""}},
  "inputs": [{"role": "sp3|clk|nav|external", "file": "", "sha256": ""}],
  "table_rates_s": {"sat_orbit_clock": 30.0, "sat_bias": 30.0, "rcv_bias": 30.0, "tropo": 30.0},
  "link_diagnostics": false,
  "observation_outputs": [{"format": "rinex-3.05", "files": []}, {"format": "rtcm3-msm7", "files": []}]
}
```

- `components` lists every component of the input specification, each with the source actually used; a component omitted from the configuration appears with `"source": "none"`.
- `params_sha256` of a builtin component is the SHA-256 of its effective parameters, defaults included, written as one `key=value` line per parameter, sorted by key. It is an empty string for the other sources and for a builtin model without parameters.
- `scenario` identifies what the configuration was generated from. v0.2 has no configuration key for it and writes empty strings.
- `link_diagnostics` is a boolean, as in the configuration.
- The manifest holds no wall-clock time and no absolute path, so that two runs of the same configuration write the same bytes.

### 5.2 Tables

| File | Columns |
|---|---|
| `stations.csv` | `station, x_m, y_m, z_m, antenna, receiver, tier` |
| `sat_orbit_clock.csv` | `epoch, sat, x_m, y_m, z_m, clk_s, iode, bx_m, by_m, bz_m, bclk_s, d_radial_m, d_along_m, d_cross_m, d_clk_m` |
| `iode_changes.csv` | `epoch, sat, iode_old, iode_new` |
| `sat_bias.csv` | `epoch, sat, signal, role, code_bias_m, phase_bias_cyc` |
| `rcv_clock.csv` | `epoch, station, clk_s` |
| `rcv_bias.csv` | `epoch, station, signal, code_bias_m, phase_bias_cyc` |
| `tropo.csv` | `epoch, station, zhd_m, zwd_m, grad_n_m, grad_e_m` |
| `link.csv` (optional) | `epoch, station, sat, signal, stec_tecu, mp_code_m, mp_phase_m, noise_code_m, noise_phase_m` — only columns of builtin components; `stec_tecu` only when the ionosphere is builtin |
| `arcs.csv` | `station, sat, signal, arc_id, start, end, n_cyc, start_reason, end_reason` |
| `slips.csv` | `epoch, station, sat, signal, arc_from, arc_to, delta_n_cyc, lli_flagged` |
| `outages.csv` | `station, start, end, kind` |

Definitions:

- `sat_orbit_clock.csv` has one row per satellite of the selected systems and per epoch of its own grid (`table_rates_s.sat_orbit_clock`, default 30 s, starting at the period start), whether or not a station observes the satellite. Positions and clocks are those of the satellite at that GPST epoch (not at a transmit time), in ECEF at that epoch.
- `x/y/z_m`, `clk_s`: truth (product, interpolated). `bx/by/bz_m`, `bclk_s`: computed from the broadcast record identified by `iode` (§4).
- `clk_s` and `bclk_s` do not contain the periodic relativistic term, like the clocks of a clock product and of an SSR correction. The effective satellite clock of the observation equations is `dt^s = clk_s + dt_rel` (§2).
- `d_*`: truth minus broadcast. Position difference in the satellite radial / along-track / cross-track frame built from the broadcast position and velocity. `d_clk_m = c (clk_s - bclk_s)`. These are the true SSR orbit and clock corrections with respect to the given IODE (the sign of a correction message is applied by the encoder, not here).
- `iode_changes.csv`: one row per change of the current broadcast record of a satellite, looked for at every observation epoch whatever the table rates. `epoch` is the first observation epoch at which `iode_new` is current.
- Tables marked "builtin sources only" are written only when that component's source is `builtin`; for `external` sources the input file is the truth (principle 3).
- `sat_bias.csv`: `role` is `obs` for a signal of `observables.signals` and `datum` for a signal that is written only because the clock datum names its code (`L1W` when the observed signals are L1C and L2W). A `datum` row has an empty `phase_bias_cyc`. With these rows the condition `IF(d_C1W, d_C2W) = 0` can be checked from the table alone.
- `rcv_clock.csv` has one row per station and observation epoch; `epoch` is the epoch tag and `clk_s` is `dt_r` of that observation (§2).
- `arcs.csv`: `arc_id` numbers the arcs of one station, satellite and signal from 1. `start_reason` / `end_reason` ∈ `start, rise, set, slip, outage, receiver_reset, end`. `n_cyc` is the integer `N` of the arc. `start` and `end` are the first and last observation epochs of the arc (both inclusive). The epoch of a slip is the first epoch of the new arc.
- `slips.csv`: one row per injected slip. `lli_flagged` is `true` if the loss-of-lock indicator was set in the RINEX output.
- `outages.csv`: `kind` ∈ `maintenance, receiver_reset, data_gap`.

### 5.3 Observation outputs

- `rinex-3.05` (default) for post-processing, and/or `rtcm3-msm7` for streaming. Conversion between the two may use existing MRTKLIB tools; the manifest lists every observation file with its format.
- RINEX files are `obs/<station>.rnx`, one per station. v0.2 writes the code and the phase of every signal (`C1C L1C C2W L2W` for the v0 signals); Doppler and signal strength are not written.
- The `DATE` field of the RINEX header is the period start (in UTC, as the format asks), not the time of the run, so that two runs write the same bytes. `TIME OF FIRST OBS` and `TIME OF LAST OBS` are the first and the last epoch of the file that have an observation.
- **Quantization**: RINEX and RTCM3 have finite resolution. Truth values are defined *before* quantization; the rounding error is part of the observation noise. It is far below a cycle, so a check of double-differenced ambiguities against integers is not affected.
- Loss-of-lock indicators follow `slips.csv` (`lli_flagged`).

## 6. Versioning

- Adding a column, table or convention key with a default: minor (v0.x).
- Changing a sign convention, a unit, a column meaning or the layout: major (v1).

### Changes

- v0.2 (2026-12-17). The `spec` identifier stays `sim-truth-v0`.
    - `clk_s` and `bclk_s` exclude the periodic relativistic term; `dt^s = clk_s + dt_rel` is stated in §2 and §5.2.
    - `sat_bias.csv` gains the column `role` and the rows of the clock-datum signals (§5.2).
    - `sat_orbit_clock.csv` has its own rate, `table_rates_s.sat_orbit_clock`; `rcv_clock.csv` is written at every observation epoch (§5.2).
    - The manifest lists every component with the source actually used; `link_diagnostics` is a boolean; `params_sha256` is defined (§5.1).
    - New convention key `epoch_tag` (§2, §3).
    - Defined: the broadcast form of the relativistic term in mode `none` and the rule that selects the broadcast record of an epoch (§4), the sort order of tables without an `epoch` column and the scope of `arc_id` (§5, §5.2), which satellites `sat_orbit_clock.csv` holds and how `iode_changes.csv` is built (§5.2), RINEX file names, observation types and header date (§5.3), when `slips.csv` and `outages.csv` are written (§5).
    - Reworded: the RINEX header has no `RCV CLOCK OFFS APPL` record, which means that no offset is applied (§2). Defined: the header date is in UTC, and `TIME OF FIRST OBS` / `TIME OF LAST OBS` are the first and the last epoch with an observation (§5.3).
    - The rules for matching an estimator's output against the truth are no longer part of this specification; §7 (versioning) became §6 and §5.4 became §5.3.
- v0.1 (2026-12-04): defined the arc boundaries in `arcs.csv` (§5.2).
