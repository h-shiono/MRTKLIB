# Release Notes — v0.7.19

## RTK, kinematic benchmarks and Kalman-filter stability

**Release date:** 2026-11-30
**Type:** Feature and maintenance release: kinematic-RTK fixes against
RTKLIB 2.4.3 / demo5, two new kinematic benchmark datasets, Joseph-form
Kalman covariance updates, PPP satellite antenna fixes, Galileo HAS and CLAS
fixes, DATAGNSS DGS L6 input.
**ABI change:** `prcopt_t` gains `semicodeless_fact` and `maxinno_code`.
**Branch:** `release/v0.7.19`

---

### Overview

v0.7.19 was planned as the RTK and benchmark release. A review of the PPC
benchmark against demo5 found several places where MRTKLIB's kinematic RTK
had drifted from RTKLIB 2.4.3 / demo5, and the benchmark grew two held-apart
datasets to judge such changes on. Contributed PPP fixes and a numerical
stability problem in the Kalman filter joined during the cycle.

- **Kinematic RTK:** relative modes seed with the broadcast ionosphere model,
  `glonass_ar = "off"` is honoured, the first pre-fit pass gets the predicted
  covariance, hold reads its variance option, an unset third-frequency ratio
  no longer weights L5 phase like a pseudorange, and the pseudorange
  innovation threshold can be set apart from the phase one.
- **Benchmarks:** UrbanNav Tokyo and GICI Shanghai (with a frozen held-out
  sequence) next to the PPC-Dataset; the PPC official score and
  fix-reliability metrics; JSON run records.
- **Kalman filter:** the covariance update is in Joseph form in `filter()`
  and in the CLAS / VRS-RTK `filter2_()`; a failed update leaves the state
  unchanged.
- **PPP:** satellite PCV is applied again, uncombined IGS PPP uses a
  per-frequency satellite PCO, and a new option de-weights GPS semi-codeless
  P(Y) codes.
- **Galileo HAS:** Galileo code biases are applied, so Galileo is used again;
  first real-time replay test.
- **CLAS:** DATAGNSS DGS L6 input (MA-10P); one observation-slot layout for
  `mrtk run` and `mrtk post`; two-channel VRS-RTK post-processing uses both
  VRS files.

| | |
|:--|:--|
| PPC RTK, `rtk.toml`, official score (overall, sum) | 37.6 → 47.1 % |
| CLAS PPP-RTK 2019/239 at 30 s, fixed epochs | 2–59 (by BLAS backend) → 114 of 119 on every backend |
| IGS PPP-AR, 200 station-days, medians | fixed epochs 77.74 → 99.44 %, 3D RMS after 2 h 3.49 → 2.32 cm |
| Galileo HAS, has-v1, last 5 min | Galileo 0 → 4.97 satellites, H95 0.610 → 0.270 m |
| DATAGNSS MA-10P CLAS post-processing, 24 min | 2D 95 % 36.0 → 7.4 cm, fix 98.6 → 99.65 % |
| Regression suite | 271 → 301 tests, all passing |
| Contributors | @thetengda (#601, #609, #612, #613, #614, Joseph form #602); @hal1278 (#549, #550) |

---

### Kinematic RTK

The changes come from a review of the PPC benchmark against demo5. Scores
are the PPC official score (`overall, sum`) with `conf/benchmark/rtk.toml`
unless noted; the benchmark configurations are not changed by this release.

- **SPP seed with the broadcast ionosphere model**
  ([#577](https://github.com/h-shiono/MRTKLIB/issues/577)). Relative modes
  seeded with the ionosphere-free combination whenever two frequencies were
  configured, so a rover with sparse L2 got no seed and no RTK solution
  (UrbanNav F9P: 0 %). They now use the broadcast model, as RTKLIB 2.4.3,
  MALIB and demo5 do. PPC 37.7 → 47.1 %, UrbanNav 58.5 → 57.5 %. PPP, PPP-RTK
  and VRS keep the ionosphere-free seed.
- **`glonass_ar = "off"`** keeps GLONASS out of the integer search
  ([#561](https://github.com/h-shiono/MRTKLIB/issues/561)); it behaved like
  `on` (inherited from demo5).
- **First pre-fit pass gets the predicted covariance**
  ([#562](https://github.com/h-shiono/MRTKLIB/issues/562)), so the 10× phase
  innovation gate for new ambiguities opens there.
- **Hold variance** reads `[ambiguity_resolution.hold] variance`, default
  0.001 cycle² ([#564](https://github.com/h-shiono/MRTKLIB/issues/564)).
- **Third-frequency phase noise**
  ([#556](https://github.com/h-shiono/MRTKLIB/issues/556)). An unset
  `code_phase_ratio_L5` made L5 phase as noisy as a pseudorange (100²); it
  falls back to 1.0 again, as before v0.4.1 (reporter's static baseline
  0 → 255 of 258 fixed).
- **`[rejection] code_innovation`**
  ([#563](https://github.com/h-shiono/MRTKLIB/issues/563)), demo5
  `pos2-rejcode`: the pseudorange threshold apart from the phase threshold
  `innovation`. Unset, it inherits `innovation`.
- **`mrtk post`: `signals` takes precedence over `pppsig`**
  ([#555](https://github.com/h-shiono/MRTKLIB/issues/555)), as in
  `mrtk run`.

### Benchmarks

- **UrbanNav Tokyo** (Odaiba, Shinjuku; u-blox F9P and Trimble NetR9) and
  **GICI Shanghai** (seven validation sequences, sequence 5.1 held out for
  release decisions on a benchmark default)
  ([#560](https://github.com/h-shiono/MRTKLIB/issues/560),
  [#580](https://github.com/h-shiono/MRTKLIB/issues/580),
  [#583](https://github.com/h-shiono/MRTKLIB/issues/583)).
- **PPC official score and fix reliability**
  ([#559](https://github.com/h-shiono/MRTKLIB/issues/559),
  [#582](https://github.com/h-shiono/MRTKLIB/issues/582)): hold-based,
  distance-weighted score, correct-fix rate, misfix events with span and
  recovery time, JSON run records.
- See the [kinematic benchmark](../reference/benchmark.md)
  for the current results.

### Kalman filter

- **Joseph form in `filter()`**
  ([#602](https://github.com/h-shiono/MRTKLIB/issues/602), @thetengda). The
  simple update `(I - K*H')*P` lost positive definiteness in the many-state
  uncombined PPP-AR filter (negative minimum eigenvalue after 57–98 % of the
  updates in the MADOCA / IGS PPP-AR regressions). Positioning is essentially
  unchanged; all fix counts in the regression suite are identical. `mrtk post`
  wall time +0–19 % (single-threaded OpenBLAS), +18–56 % with the internal LU.
- **Joseph form in the CLAS / VRS-RTK `filter2_()`**
  ([#617](https://github.com/h-shiono/MRTKLIB/issues/617)). With dynamics on
  and a 30 s interval the simple form produced negative position variances
  and fix decisions that depended on the BLAS backend. With the Joseph form
  the fix / float sequence is the same on Accelerate, OpenBLAS and the
  internal LU, and the 2023/309 storm day at 30 s fixes 92.85 %. New
  `claslib_ppp_rtk_30s`.
- **Failed update leaves the state unchanged**
  ([#612](https://github.com/h-shiono/MRTKLIB/pull/612), @thetengda). A
  NaN covariance no longer reaches the PPP-AR narrow-lane fix.

### PPP

- **Satellite PCV applied again**
  ([#601](https://github.com/h-shiono/MRTKLIB/pull/601), @thetengda).
  `satantpcv()` was a stub inherited from MADOCALIB; ANTEX `NOAZI` rows use
  the file's zenith grid.
- **Per-frequency satellite PCO in uncombined IGS PPP**
  ([#613](https://github.com/h-shiono/MRTKLIB/pull/613), @thetengda). 200
  station-days (20 IGS stations, GEC, WUM rapid): PPP-AR fixed epochs
  77.74 → 99.44 %, 3D RMS after 2 h 3.49 → 2.32 cm, convergence
  11.5 → 5.75 min.
- **`semicodeless_code_factor`**
  ([#616](https://github.com/h-shiono/MRTKLIB/issues/616)) multiplies the code
  sigma of GPS P(Y) codes. Default 1.0 (unchanged); 1.5 removes a 5 cm
  wide-lane-only position shift on a Trimble receiver.
- **Partial-AR exclusion flag**
  ([#609](https://github.com/h-shiono/MRTKLIB/pull/609), @thetengda) and
  **broadcast-clock fallback variance**
  ([#614](https://github.com/h-shiono/MRTKLIB/pull/614), @thetengda).

### Galileo HAS

- **Galileo code biases applied**
  ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)). The decoder stored
  the biases under the mask signal's code, the engine looked them up under
  the combined code, so every Galileo pseudorange was dropped since v0.7.0.
- **`mrtk run`** frees the HAS context on restart
  ([#459](https://github.com/h-shiono/MRTKLIB/issues/459)); the real-time
  sample configuration opens its file input
  ([#456](https://github.com/h-shiono/MRTKLIB/issues/456)).
- **Tests:** new dataset `has-v2`; `has296_*` (post) and `rtkrcv_has` (real
  time, the first HAS replay) gate H95 / V95 and the systems used.

### CLAS

- **DATAGNSS DGS L6 input**
  ([#570](https://github.com/h-shiono/MRTKLIB/issues/570)): `mrtk l6extract
  -r dgs` and `format = "dgs"` in `mrtk run`; see the
  [MA-10P hardware guide](../hardware/clas-ma10p.md).
  New dataset `ma10p_dgs-v1`.
- **One observation-slot layout for `mrtk run` and `mrtk post`**
  ([#535](https://github.com/h-shiono/MRTKLIB/issues/535),
  [#584](https://github.com/h-shiono/MRTKLIB/issues/584),
  [#585](https://github.com/h-shiono/MRTKLIB/issues/585)). The real-time
  CLAS replays now use the same bands as post-processing; see Upgrade notes.
- **Two-channel VRS-RTK post-processing uses both VRS files**
  ([#622](https://github.com/h-shiono/MRTKLIB/issues/622)): satellites per
  fixed epoch 14.62 → 15.57 (upstream 15.58), and the result no longer
  depends on the build.

### Other fixes

- RTCM3 MSM: a signal whose band is not in obsdef is dropped instead of
  indexing with −1 ([#548](https://github.com/h-shiono/MRTKLIB/issues/548),
  [#549](https://github.com/h-shiono/MRTKLIB/pull/549), @hal1278).
- Galileo E5a+b I is named `8I`, not `8L`
  ([#550](https://github.com/h-shiono/MRTKLIB/pull/550), @hal1278).

### Tools, tests and documentation

- **Plotting:** `scripts/plotting/plot_pos.py` reads RTKLIB `.pos`
  solutions, detects the format from the content, and takes a fixed ENU
  origin with `--llh` / `--xyz`
  ([#630](https://github.com/h-shiono/MRTKLIB/pull/630)).
- **ctest work directories** of the L6 null-drop and `l6extract` tests no
  longer accumulate ([#524](https://github.com/h-shiono/MRTKLIB/issues/524)).
  In an existing build tree, remove the old ones once:
  `rm -rf build/claslib_l6_null_drop/l6null_*`.
- **Correction services matrix** lists the new HAS and DGS tests.

---

### Upgrade notes

- **ABI:** `prcopt_t` gains `semicodeless_fact` and `maxinno_code`.
  External drivers built against `libmrtklib` must be rebuilt.
- **RTK:** relative modes seed with the broadcast ionosphere model, and
  `glonass_ar = "off"` now keeps GLONASS out of AR. Hold uses 0.001 cycle²
  when `[ambiguity_resolution.hold] variance` is absent (VRS-RTK
  configurations without the key held with 0 before). An explicit
  `innovation = 0` no longer disables the pseudorange test; set
  `code_innovation = 0` for that.
- **`mrtk post`:** `[positioning].signals` now takes precedence over
  `pppsig`.
- **PPP:** with `satellite_antenna = true` the satellite PCV is applied (the
  bundled IGS, MALIB and PPC MADOCA benchmark configurations change output).
  With `correction = "igs"` and estimated ionosphere, every signal gets its
  own satellite PCO.
- **Kalman filter:** outputs move slightly (≤ 0.1 cm with the internal LU,
  < 1 cm with OpenBLAS in post-processed regressions); the update costs one
  more n×n×n product.
- **CLAS in `mrtk run`:** the claslib slot layout now applies, so Galileo
  runs on E1 + E5a and, where L2 is listed, QZSS on L1 + L2, as in
  post-processing. Real-time results move to the post-processing values:
  some replays get better, some worse (handover MCLA-A 3D 95 % 8.7 → 14.2 cm,
  2025/157 two-channel fix 99.36 → 98.53 %). A placeholder `E7Q` in the
  signals list is no longer needed. `gps_frequency` / `qzs_frequency` default
  to `auto`.
- **PPP-AR partial AR** sets the exclusion flag where upstream MADOCALIB
  truncates it to 0; `madocalib_pppar` gains one fixed epoch.
- **RINEX:** Galileo E5a+b I is written as `C8I` / `L8I` (was `C8L`).
- **Galileo HAS** results change (Galileo is now used).

### Test status

Full suite: **301 / 301** (macOS, Accelerate, `-j16`, 457 s). RT replay
tests are timing-sensitive and can false-fail under CPU contention; re-run
them in isolation. The RT console ports are 52003–52025.

### Known / open

- The HAS absolute-accuracy offset
  ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)).
- A triple-frequency `signals` list lowers the PPC RTK score
  ([#557](https://github.com/h-shiono/MRTKLIB/issues/557)); remaining RTK
  differences from demo5
  ([#565](https://github.com/h-shiono/MRTKLIB/issues/565)).
- VRS-RTK at 30 s holds more partial-AR fixes through the storm peak, among
  them more misfixes ([#624](https://github.com/h-shiono/MRTKLIB/issues/624)).
- De-weighting the L2-slot code improves the GEC archive more than
  semi-codeless noise explains
  ([#621](https://github.com/h-shiono/MRTKLIB/issues/621)).
- The CLAS facility id is not written by `mrtk ssr2obs` and not set for
  RTCM3 VRS base observations in `mrtk run`
  ([#626](https://github.com/h-shiono/MRTKLIB/issues/626),
  [#627](https://github.com/h-shiono/MRTKLIB/issues/627)).
- VRS-RTK ambiguity resolution diverges from claslib at the end of 2025/022
  ([#538](https://github.com/h-shiono/MRTKLIB/issues/538)).

### Next

- **v0.7.20:** IGS / CNES / Galileo HAS remaining items (IGS-RTS integer
  PPP-AR with CNES phase biases, GLONASS IGS PPP, #215).
- **v0.7.21:** MADOCA remaining items.
- **v0.7.22:** CLAS PPP-RTK ambiguity-resolution quality (#394, #306).
- **v0.7.23:** `cssr2rtcm3` items (#453, #97, #98).
- **v0.8.x:** CLAS CMA authentication; MALIB v1.3.0 sync.
