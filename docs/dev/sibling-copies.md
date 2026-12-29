# Sibling copies in the positioning engines

Several functions exist once per engine: RTK (`mrtk_rtkpos.c`), PPP (`mrtk_ppp.c`), CLAS PPP-RTK (`mrtk_ppp_rtk.c`), VRS-RTK (`mrtk_vrs.c`) and SPP (`mrtk_spp.c`). They share a name and an origin, but a fix made in one copy does not reach the others. This page lists how the copies differ and why.

**In review:** when a change touches a function listed here, check the same place in the other copies. Either apply the change there too, or add a row that says why it does not apply.

## Origin of each copy

| Engine | Closest upstream |
|---|---|
| RTK | RTKLIB 2.4.3 b34 / MALIB (`zdres` is identical to MALIB 1.3.0); `varerr`, `zdres_sat` from demo5 |
| PPP | MADOCALIB 2.2 |
| PPP-RTK | claslib 0.9.1 `ppprtk.c`; `filter2_` from `rtkcmn.c` |
| VRS-RTK | claslib 0.9.1 `rtkvrs.c`; `filter2_` from `rtkcmn.c` |
| SPP | RTKLIB 2.4.3 b34 |

Compare against the upstream tags, not a working checkout: an older claslib makes every later upstream change look like a local one.

## Status values

- **design**: the engines need different code.
- **upstream**: the difference comes from upstream and is harmless or intended.
- **latent**: wrong in one copy, but no current configuration reaches it.
- **open**: a fix is missing from at least one copy, and adding it changes the output. The issue is linked.
- **fixed**: was missing from one copy, now in all of them.

## `ddres` (RTK, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Reference-satellite retry: VRS-RTK cleared `flg` only once per search and skipped every satellite after the previous reference. Upstream `rtkvrs.c` still does | fixed |
| VRS-RTK did not zero the rows of `H` before filling them, so a retry kept coefficients of the previous reference satellite. Upstream `rtkvrs.c` still does not | fixed |
| Failed residual test with `iterations` above 1: PPP-RTK drops the epoch only after the last iteration, VRS-RTK after any. The bundled configurations use 1 | latent |
| `nb[]` was sized for 4 system groups in RTK; the loop runs 6 | fixed |
| `refsat2[]` index ran past the array for the last system group in VRS-RTK | fixed |
| `use_ch[]` in VRS-RTK was one element short for satellite number `MAXSAT` | fixed |
| Facility comparison with `l6_merge`: VRS-RTK read `obs[-1]` when one channel had no common satellites. PPP-RTK does not index the observations there | fixed |
| GPS L2C group (`test_sys` group 5): VRS-RTK never sets `ssat.code`, so the group stays empty. Upstream is the same | latent |
| `dtdxu` / `dtdxr` in VRS-RTK are shared by both L6 channels, so the second channel overwrites the first. Needs `l6_merge` with estimated troposphere; the bundled VRS configurations have `troposphere = "off"` | latent |
| With `qzs_ar = off`, PPP-RTK skipped QZSS entirely, so its observations left the float solution too. VRS-RTK and upstream keep them | fixed |
| Option to exclude QZSS as reference satellite: upstream only. It needs QZSS AR mode 2 (GPS and QZSS combined), which MRTKLIB does not offer | design |
| L2 phase noise factor 2.55/1.55: PPP-RTK looks up the band of the slot, VRS-RTK assumes slot 1 is L2. Equal under the CLAS slot layout | upstream |
| Clock age test (5 s) for the reference satellite: PPP-RTK with `l6_merge` only. Upstream also tests it with one channel; leaving it out there is deliberate. VRS-RTK has no such test upstream either | design |
| Balanced channel selection (`l6_merge = 2`), phase-bias slip correction: PPP-RTK only | upstream |
| PPP-RTK skips GLONASS when `glonass_ar = off`. CLAS has no GLONASS corrections | latent |
| Retry with another reference satellite after a failed update: the CLAS engines only | upstream |
| Moving-baseline length constraint: RTK only. Iono-free phase-bias term: RTK and VRS-RTK | upstream |
| `ssat.vs` set for satellites the filter uses: VRS-RTK left satellites that the SPP seed dropped out of the `$SAT` records | fixed |
| GLONASS receiver bias terms: VRS-RTK only | upstream |
| Innovation threshold, half-cycle variance, `vsat` from code differences: RTK only. The CLAS engines reject outliers in `residual_test()` | design |

## `zdres` and `zdres_sat` (RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Iono-free combination: `zdres_sat` in RTK passed `NF(opt)` (always 1) to `seliflc()`, while `udbias` passes `opt->nf`, so Galileo was not used with two frequencies | fixed |
| Elevation mask pattern and satellite position variance in the exclusion test: RTK only | upstream |
| Frequency pair per system, L2C quarter-cycle correction: VRS-RTK only | design |

## `udion` (RTK, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Time step: RTK passes the signed `tt` and uses `fabs(tt)` for process noise. VRS-RTK passes the signed `tt` to `udpos` only (its transition had the wrong sign in backward runs) and `fabs(tt)` to the rest. PPP-RTK passes `fabs(tt)` everywhere; it cannot run backward, because L6 decoding runs forward | fixed |
| Noise scaled by baseline length: RTK. Adaptive noise: the CLAS engines | design |
| Reset on outage: RTK needs both frequencies out, the CLAS engines any used one | upstream |

## `resamb_LAMBDA` (RTK, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| When `lambda()` fails, VRS-RTK returned the number of ambiguities it tried instead of 0, and the caller went on with a fixed state that was never computed | fixed |
| `alpha = "0.1%"` (value 0): VRS-RTK used it, PPP-RTK treated 0 as "not set" and used 5%. Both now default to 5% | fixed |
| More than 60 ambiguities: VRS-RTK keeps the last table entry, PPP-RTK uses 1.5 | latent |
| Minimum number of ambiguities: PPP-RTK and RTK check it here, VRS-RTK in the caller (`nb > 1`) | upstream |
| Ratio threshold: F-test table in the CLAS engines, fixed or ambiguity-count dependent in RTK | design |

## `filter2_` (PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Joseph-form update and no write-back after a failed inversion: both copies | fixed |
| `Qp_` (allocated in `filter2`) was read uninitialised when every measurement was rejected: both copies | fixed |
| More than 3 frequencies: `residual_test()` in both copies reads past `lam_carr[3]` | latent |
| Filter failure on the last retry (in the caller): VRS-RTK kept the prediction as a float solution, PPP-RTK drops the epoch | fixed |
| Status of a dropped epoch: PPP-RTK always reports Single, VRS-RTK keeps the status of the SPP seed, so the epoch is not output unless single solutions are. After a filter reset VRS-RTK reported Float | fixed |

## `detslp_ll` and `detslp_gf` (RTK, PPP, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Slip threshold 0 turns the geometry-free test off. The engines other than RTK compared with 0 and flagged a slip at every epoch | fixed |
| Geometry-free test skipped when another test already found a slip: RTK only | upstream |
| `detslp_ll`: RTK keeps the previous flags of rover and base and handles half-cycle changes. The others treat bit 0 or bit 1 as a slip | upstream |
| `detslp_ll` in a backward run: RTK, VRS-RTK and PPP ([#852](https://github.com/h-shiono/MRTKLIB/issues/852)) use the slip bit of the previously processed phase. PPP-RTK still uses the current flag, a latent defect while it runs forward only | fixed in VRS-RTK and PPP, latent in PPP-RTK |
| PPP compares every frequency with the first; the CLAS engines compare L1-L2 and L1-L5 | upstream |
| Intervals above 30 s: when the current and the previous interval are both longer, PPP flags a jump above the threshold only if the rate of the previous interval does not explain it either ([#802](https://github.com/h-shiono/MRTKLIB/issues/802)). The other engines compare the jump with the threshold whatever the interval. Not measured there: RTK takes single differences, in which most of the ionosphere cancels on short baselines | open |

## Outage counter `outc` (RTK, PPP, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| A satellite whose carrier is tracked but whose correction or ephemeris is missing: PPP does not count the epoch, for a gap of any length (`hold_outc()`, [#764](https://github.com/h-shiono/MRTKLIB/issues/764)). PPP-RTK does the same for a gap of up to 5 s that affects the whole epoch ([#389](https://github.com/h-shiono/MRTKLIB/issues/389)). RTK and VRS-RTK count it, as every upstream does | design |
| A slip in an epoch that cannot set the bias again (code or bias correction missing, or no single point position): PPP drops the bias (`udbias_ppp()`, `pppskip()`). The other engines were not checked for this | fixed in PPP |

## `varerr` (RTK, PPP, PPP-RTK, VRS-RTK, SPP)

| Difference | Status |
|---|---|
| Unset code/phase ratio of the third frequency: RTK and VRS-RTK fall back to the first. PPP uses the second for all others, PPP-RTK the first for all | design |
| C/N0 term: RTK and SPP only | upstream |
| Semi-codeless factor: PPP only | design |
| Optional constant terms for ionosphere and troposphere (default 0): PPP-RTK only | design |
| Extended error model: VRS-RTK only. Upstream also has it in PPP-RTK | upstream |

## Other functions with several copies

These were compared mechanically but the differences are not classified. The number is how many blocks differ between two copies, ignoring comments and formatting.

| Function | Blocks that differ |
|---|---|
| `holdamb` | RTK/PPP-RTK 10, RTK/VRS 6, PPP-RTK/VRS 7 |
| `restamb` | RTK/PPP-RTK 4, RTK/VRS 3, PPP-RTK/VRS 4 |
| `ddmat` | PPP-RTK/VRS 3 |
| `residual_test` | PPP-RTK/VRS 8 |
| `set_init_pb` | PPP-RTK/VRS 5 |
| `valid_zd_sig` | PPP-RTK/VRS 6 |
| `udbias_ppp` | PPP/PPP-RTK 9, PPP/VRS 10, PPP-RTK/VRS 11 |
| `udpos` | RTK/VRS 11 |
| `udpos_ppp` | PPP/PPP-RTK 13 |
| `detslp_dop` | RTK/PPP 9 |
| `detslp_code` | RTK/PPP 4 |
| `intpres` | RTK/VRS 8 |
| `filter2` | PPP-RTK/VRS 9 |

`initx`, `baseline`, `prectrop`, `elsort`, `errmsg` (every copy) and `test_sys` (PPP-RTK/VRS) are identical. The remaining shared functions differ in at most three blocks per pair.
