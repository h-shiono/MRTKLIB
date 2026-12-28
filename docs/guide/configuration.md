# Configuration (TOML)

Since v0.5.0, MRTKLIB uses [TOML](https://toml.io/) for all configuration files, replacing the legacy RTKLIB `key=value` `.conf` format.

## File Structure

A TOML configuration file is organized into sections:

```toml
[positioning]
mode = "ppp-rtk"
satellite_ephemeris = "brdc+ssrapc"
elevation_mask = 15.0
systems = ["GPS", "Galileo", "QZSS"]

[positioning.corrections]
satellite_antenna = false
receiver_antenna = true
phase_windup = "on"
tidal_correction = "solid+otl-clasgrid+pole"

[positioning.atmosphere]
ionosphere = "est-adaptive"
troposphere = "off"

[ambiguity_resolution]
mode = "fix-and-hold"

[kalman_filter]
# ...

[output]
format = "llh"
# ...
```

## Key Sections

| Section | Description |
|---------|-------------|
| `[positioning]` | Mode, frequency, elevation mask, constellations |
| `[positioning.corrections]` | Antenna models, phase windup, tidal corrections |
| `[positioning.atmosphere]` | Ionosphere and troposphere models |
| `[positioning.snr_mask]` | SNR mask thresholds per frequency |
| `[positioning.clas]` | CLAS-specific settings (grid, receiver type) |
| `[positioning.clas.ambiguities]` / `[positioning.relative]` | CLAS ambiguity and relative-positioning settings |
| `[positioning.madoca]` / `[positioning.ppp]` | MADOCA and PPP bias-product settings |
| `[input.*]` | RINEX, RTCM, and SBAS decoder options |
| `[ambiguity_resolution]` | AR mode, thresholds, GLONASS/BDS AR |
| `[kalman_filter]` | Process noise, measurement noise |
| `[output]` | Solution format, time format, output paths |
| `[streams]` | Real-time stream configuration (rtkrcv only) |
| `[files]` | Antenna, DCB, geoid, ionosphere files |
| `[server]` / `[console]` | Real-time server runtime and console options (rtkrcv) |

## Constellation Selection

Use the `systems` string list for human-readable constellation selection:

```toml
[positioning]
systems = ["GPS", "Galileo", "QZSS"]
```

Supported constellation names (case-insensitive):

| Name | Aliases | Bitmask |
|------|---------|---------|
| GPS | G | 0x01 |
| SBAS | S | 0x02 |
| GLONASS | GLO, R | 0x04 |
| Galileo | GAL, E | 0x08 |
| QZSS | QZS, J | 0x10 |
| BeiDou | BDS, CMP, C | 0x20 |
| NavIC | IRNSS, IRN, I | 0x40 |

!!! note "Backward Compatibility"
    The legacy numeric `constellations` key is still supported:

    ```toml
    constellations = 25  # GPS(1) + Galileo(8) + QZSS(16) = 25
    ```

    When both `systems` and `constellations` are present, `systems` takes priority.

!!! warning "BeiDou: set `bds2_sats`"
    Since the BeiDou PRN reassignment of April 2026, BDS-3 satellites also use PRN
    1–18, and MRTKLIB cannot tell BDS-2 from BDS-3 there by itself. When BeiDou is
    enabled, list the BDS-2 satellites in `[positioning] bds2_sats`:
    `["C09", "C10"]` for data after 2026-04-21, `["C01-C18"]` for data before
    2026-04-10. See [BeiDou PRN Reassignment](beidou-prn-reassignment.md).

## Satellite Exclusion

Exclude specific satellites using a string list:

```toml
[positioning]
excluded_sats = ["G01", "G02", "+E05"]
```

A `+` prefix inverts the entry: that satellite is force-included, and is kept even
when it would otherwise be dropped as unhealthy or for an excessive ephemeris
variance (URA). Satellites absent from the list are unaffected — the list is not a
whitelist.

Force-inclusion is not absolute. A satellite whose ephemeris is unavailable is still
dropped, because that check precedes the exclusion list; `+` cannot conjure an orbit
that was never decoded.

The legacy space-separated string form (`excluded_sats = "G01 G02 +E05"`) is still
accepted.

## Bundled Configuration Files

MRTKLIB ships with ready-to-use configuration files for common use cases:

### MADOCALIB (PPP / PPP-AR)

| File | Mode |
|------|------|
| `conf/madocalib/rnx2rtkp.toml` | PPP (post-processing) |
| `conf/madocalib/rnx2rtkp_pppar.toml` | PPP-AR (post-processing) |
| `conf/madocalib/rnx2rtkp_pppar_iono.toml` | PPP-AR + Ionosphere (post-processing) |

### CLASLIB (PPP-RTK / VRS-RTK)

| File | Mode |
|------|------|
| `conf/claslib/rnx2rtkp.toml` | PPP-RTK single-channel (post-processing) |
| `conf/claslib/rnx2rtkp_vrs.toml` | VRS-RTK (post-processing) |
| `conf/claslib/rnx2rtkp_L1CL5_vrs.toml` | VRS-RTK with QZS L1C + L5 (post-processing) |
| `conf/claslib/ssr2obs.toml` | VRS observation generation (`mrtk ssr2obs`) |
| `conf/claslib/ssr2obs_L1CL5.toml` | VRS observation generation with QZS L1C (`-JL1X`) |
| `conf/claslib/rtkrcv.toml` | PPP-RTK single-channel (real-time) |
| `conf/claslib/rtkrcv_2ch.toml` | PPP-RTK dual-channel (real-time) |

### MALIB (General)

| File | Mode |
|------|------|
| `conf/malib/rnx2rtkp.toml` | General post-processing |
| `conf/malib/rtkrcv.toml` | General real-time |

### IGS Products (`correction = "igs"` / `"igs-rts"`)

| File | Mode |
|------|------|
| `conf/igs/rnx2rtkp_ppp.toml` | Float PPP, precise SP3/CLK files |
| `conf/igs/rnx2rtkp_igspppar.toml` | Integer PPP-AR, GPS+Galileo |
| `conf/igs/rnx2rtkp_igspppar_gps.toml` | Integer PPP-AR, GPS-only |
| `conf/igs/rnx2rtkp_igsrts.toml` | Float PPP, real-time RTCM-SSR stream |

#### GLONASS with IGS products

GLONASS works in float PPP with the iono-free model (`ionosphere = "dual-freq"`). Add it to `systems` (`conf/igs/rnx2rtkp_iflc_glonass.toml`). The RINEX reader takes GLONASS L2 C/A when the file has it and L2P otherwise, so a receiver with L2 C/A such as the u-blox F9P needs no `signals` entry for GLONASS. `signals` chooses the GLONASS L2 code only where raw receiver data is decoded (see [`signals`](../reference/config-options.md#positioning)). Two things decide whether it helps.

**The antenna file must hold the GLONASS satellites.** Without their phase centre offsets GLONASS makes the solution worse. On the hour of the `igs_iflc_ppp_glo` test (ECJ02, F9P, CODE MGEX final products) the 3D error (1σ) is 7.5 cm with GPS, Galileo and QZSS, 5.5 cm with GLONASS added, and 23.6 cm with GLONASS added and an antenna file that lacks the GLONASS satellites. The full `igs20.atx` has them; a trimmed copy may not. `mrtk post` and `mrtk run` name each satellite that a solution uses without an antenna entry, once, on standard error (`warning : no satellite antenna entry loaded for R15, used without its phase centre offset`). The satellite is still used. The warning needs a configured `satellite_atx` and a `satellite_ephemeris` of `precise` or `brdc+ssrcom`, the two that apply the offset. When it names every satellite, the file was not loaded: `mrtk post` does not read it with `mode = "single"`, and `mrtk run` does not read it without a `receiver_atx`.

**The receiver code inter-frequency bias is not estimated.** Each GLONASS satellite transmits on its own frequency channel, and the receiver delays the code differently on each. The COD MGEX OSB file has no satellite GLONASS biases (only station-satellite pairs for the IGS stations), and the float model does not estimate the receiver bias: it adds (0.6 m)² to the variance of GLONASS code, as upstream RTKLIB does. On the F9P the mean iono-free code residual grows by about 0.8 m per frequency channel, from −2.2 m to +3.1 m over the satellites in view; the carrier phase residuals are normal. In a forward-only run of the same hour the solution with GLONASS is worse for the first 3 minutes (2.4 m against 0.9 m at the first epoch); after that it is better at most epochs and never more than 1.5 cm worse. Convergence (horizontal error within 30 cm and vertical within 50 cm for 5 minutes) takes 330 s instead of 450 s. Estimating the bias is [#795](https://github.com/h-shiono/MRTKLIB/issues/795).

GLONASS has no integer ambiguity resolution (FDMA).

#### Integer PPP-AR with IGS products

Resolving integer ambiguities from IGS precise products needs a satellite
**phase-bias** product and the **uncombined** measurement model:

```toml
[positioning]
correction = "igs"
satellite_ephemeris = "precise"

[positioning.atmosphere]
ionosphere = "est-stec"     # uncombined -- per-frequency ambiguity states

[ambiguity_resolution]
mode = "continuous"

[files]
# COD MGEX IAR Bias-SINEX (carries L* phase + C* code OSB). Use bias_sinex=,
# NOT dcb= (the legacy CODE-DCB parser ignores Bias-SINEX files).
bias_sinex = "COD0MGXFIN_<yyyyddd>0000_01D_01D_OSB.BIA"
```

The float iono-free config (`ionosphere = "dual-freq"`) **cannot** resolve
integers — it carries a single ambiguity per satellite, not per frequency, so
`ambiguity_resolution` is a no-op there. Galileo (or more constellations) is
recommended: GPS-only often has too few satellites for reliable narrow-lane
fixing on short sessions, though the wide-lane still fixes.

The float solution itself is cross-validated against RTKLIB 2.4.3: on the
GEONET FUJISAWA dataset both reach ≈8.4 cm 3D (1σ) versus the GSI F5
coordinate — i.e. MRTKLIB's IGS float PPP shows no meaningful degradation
relative to RTKLIB. (RTKLIB has no integer PPP-AR, so the fixed solution has no
upstream counterpart to compare against.)

**Semi-codeless GPS code.** Geodetic receivers track GPS L2 P(Y) as a
semi-codeless code (`C2W`), and on some receivers it is clearly noisier than
`C1C`. By default the code weights do not tell the two apart. When `C2W` is the
noisier code, an epoch with only the wide-lane fixed moves the position by
several centimetres on a sparse GPS-only geometry. Setting

```toml
[kalman_filter.measurement_error]
semicodeless_code_factor = 1.5
```

multiplies the code standard deviation of the GPS P(Y) codes (`C1P/Y/W`,
`C2P/Y/W/D`) in the PPP engine. Other signals, including Galileo E5a and
BeiDou B2a, keep `code_phase_ratio_L2`. It applies to the uncombined model
(`ionosphere = "est-stec"`) only and has no effect with `ionosphere = "dual-freq"`.
The default 1.0 is identical to upstream MADOCALIB
([#616](https://github.com/h-shiono/MRTKLIB/issues/616)).

Whether to set it depends on the receiver and the site, so check the data
first. The multipath ratio MP2/MP1 of `C2W` against `C1C` is a guide. The
values below are only indicative: a few stations, one day each, and the site
multipath is part of the ratio (one station gave 1.33 and 2.54 on two days).

| Receiver | Stations | MP2/MP1 (`C2W`/`C1C`) |
|---|---|---|
| Trimble Alloy (GEONET 3034, 2 h) | 1 | 1.66 |
| Leica GR30 / GR50 | 3 | 2.5–3.1 |
| Septentrio PolaRx5 family | 16 | 0.6–1.4 |

With a ratio near 1 (most Septentrio stations) leave the factor at 1.0.

**Code/phase ratio.** `conf/igs/rnx2rtkp_igspppar.toml` and `conf/igs/rnx2rtkp_igspppar_gps.toml` set `code_phase_ratio_L1` and `code_phase_ratio_L2` to 200 instead of the default 100. The code carries biases that persist per station and satellite, while the filter treats the code error as white noise, so a lower code weight gives the better solution. On 196 station-days of 20 IGS stations (static, GPS+Galileo, 30 s data, COD MGEX products) the median 3D RMS after two hours is 2.70 cm at 100, 1.64 cm at 150 and 1.19 cm at 200 ([#621](https://github.com/h-shiono/MRTKLIB/issues/621)). Two cases call for another value:

- **Kinematic mode:** 200 gives little more than 150 there, and the worst station-day gets worse (38.0 cm instead of 33.3 cm). Prefer 150. This was measured at fixed stations; a moving receiver has not been tested.
- **Coarse data:** with observations every 120 s, 200 and 100 give about the same kinematic solution: the median 3D RMS is 0.06 cm lower with 200, better on 69 station-days and worse on 29 ([#802](https://github.com/h-shiono/MRTKLIB/issues/802)).

**GPS `C1C` bias and receiver type.** The satellite code bias for GPS `C1C` in a Bias-SINEX product does not fit every receiver type. The COD, GRG, EMR and IGS products agree with each other within 3 cm, and WUM differs from them by about 11 cm per satellite. In the stations checked for [#621](https://github.com/h-shiono/MRTKLIB/issues/621), Trimble receivers were nearer to COD, and Septentrio, Leica and most Javad receivers nearer to WUM. A mismatch mainly slows the convergence: with the WUM values for `C1C`, the non-Trimble stations converged in 5.0 instead of 8.5 minutes, while the error of a Trimble station (GPS only, 2 h) grew from 17 to 52 cm (95 %). If the convergence is slow, compare a second product. Take orbits, clocks and biases from the same product: code and phase biases belong to the clocks they were estimated with.

**Constellations.** Ambiguity resolution covers GPS, Galileo, QZSS and BeiDou
(BDS-2/BDS-3), selected with the `[ambiguity_resolution].systems` bitmask
(GPS=1, Galileo=8, QZSS=16, BeiDou=32). GLONASS is float-only (FDMA has no
integer AR). Whether a constellation actually fixes also depends on the OSB
product carrying phase biases for the **signals you process**: the COD MGEX OSB
provides GPS and Galileo phase biases on the nominal `l1+2` pair, but its QZSS
phase biases are L1/L5 only (no L2) and it carries no BeiDou phase biases —
so GPS+Galileo is the dependable combination with that product today.

## Migration from pre-v0.7.6 TOML layouts

v0.7.6 re-organized the section taxonomy (the `[receiver]` and `[server]`
grab-bag sections were dismantled, and `[adaptive_filter]` moved to
`[positioning.clas.adaptive_filter]`). Old paths still load: the loader applies
the value and prints a warning pointing at the new location, and any key it
does not recognize is warned about instead of silently ignored. The full
old→new table is in the
[v0.7.6 changelog entry](https://github.com/h-shiono/MRTKLIB/blob/main/CHANGELOG.md);
the aliases are planned for removal in a future minor release, so update
configs when convenient.

## Migration from .conf

Use the included conversion script to migrate legacy `.conf` files:

```bash
python scripts/tools/conf2toml.py old_config.conf -o new_config.toml
```

The script maps legacy `key=value` pairs to their TOML equivalents. After conversion, format the output with `taplo`:

```bash
taplo format new_config.toml
```

!!! warning "Legacy Format Support"
    While `loadopts()` still accepts `.conf` files at runtime, all bundled configurations
    and tests use TOML exclusively since v0.5.0.
    For legacy `.conf` files, use the [`support/v0.4.x`](https://github.com/h-shiono/MRTKLIB/tree/support/v0.4.x) branch.

## Full Reference

See [Configuration Options](../reference/config-options.md) for a complete list of all available options.
