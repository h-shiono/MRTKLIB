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
| Reference-satellite retry: PPP-RTK clears `flg` for every satellite, VRS-RTK only once per search. After a match, VRS-RTK skips every later satellite | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |
| PPP-RTK and RTK zero each row of `H` before filling it, VRS-RTK does not. A retry leaves coefficients of the previous reference satellite. Fix together with `flg`: fixing `flg` alone makes the result worse | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |
| `nb[]` was sized for 4 system groups in RTK; the loop runs 6 | fixed |
| `refsat2[]` index ran past the array for the last system group in VRS-RTK | fixed |
| `use_ch[]` in VRS-RTK was one element short for satellite number `MAXSAT` | fixed |
| Facility comparison with `l6_merge`: VRS-RTK read `obs[-1]` when one channel had no common satellites. PPP-RTK does not index the observations there | fixed |
| GPS L2C group (`test_sys` group 5): VRS-RTK never sets `ssat.code`, so the group stays empty. Upstream is the same | latent |
| `dtdxu` / `dtdxr` in VRS-RTK are shared by both L6 channels, so the second channel overwrites the first. Needs `l6_merge` with estimated troposphere; the bundled VRS configurations have `troposphere = "off"` | latent |
| PPP-RTK skips QZSS when `qzs_ar = off`, so its observations leave the float solution too. VRS-RTK and upstream keep them | open ([#678](https://github.com/h-shiono/MRTKLIB/issues/678)) |
| `exclude_qzs_ref`: VRS-RTK and upstream test it, PPP-RTK does not. It needs QZSS AR mode 2, which the boolean `qzs_ar` cannot select | latent |
| L2 phase noise factor 2.55/1.55: PPP-RTK looks up the band of the slot, VRS-RTK assumes slot 1 is L2. Equal under the CLAS slot layout | upstream |
| Clock age test (5 s) for the reference satellite: PPP-RTK with `l6_merge` only. Upstream also tests it with one channel; leaving it out there is deliberate. VRS-RTK has no such test upstream either | design |
| Balanced channel selection (`l6_merge = 2`), phase-bias slip correction: PPP-RTK only | upstream |
| PPP-RTK skips GLONASS when `glonass_ar = off`. CLAS has no GLONASS corrections | latent |
| Retry with another reference satellite after a failed update: the CLAS engines only | upstream |
| Moving-baseline length constraint: RTK only. Iono-free phase-bias term: RTK and VRS-RTK | upstream |
| `ssat.vs` set for satellites the filter uses: PPP-RTK only. From the code, VRS-RTK leaves satellites that the SPP seed dropped out of the `$SAT` records (not tested) | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |
| GLONASS receiver bias terms: VRS-RTK only | upstream |
| Innovation threshold, half-cycle variance, `vsat` from code differences: RTK only. The CLAS engines reject outliers in `residual_test()` | design |

## `zdres` and `zdres_sat` (RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Iono-free combination: `zdres_sat` in RTK passes `NF(opt)` (always 1) to `seliflc()`, while `udbias` passes `opt->nf`. Galileo then reads slot 2 and is not used with two frequencies | open ([#676](https://github.com/h-shiono/MRTKLIB/issues/676)) |
| Elevation mask pattern and satellite position variance in the exclusion test: RTK only | upstream |
| Frequency pair per system, L2C quarter-cycle correction: VRS-RTK only | design |

## `udion` (RTK, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Time step: RTK passes the signed `tt` and uses `fabs(tt)` for process noise. The CLAS engines pass `fabs(tt)` from `udstate` to every update, so the noise is correct, but the `udpos` transition has the wrong sign in a backward run with `dynamics`. VRS-RTK can run backward; PPP-RTK cannot, because L6 decoding runs forward | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |
| Noise scaled by baseline length: RTK. Adaptive noise: the CLAS engines | design |
| Reset on outage: RTK needs both frequencies out, the CLAS engines any used one | upstream |

## `resamb_LAMBDA` (RTK, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| When `lambda()` fails, RTK and PPP-RTK return 0 ambiguities. VRS-RTK returns the number it tried, and the caller goes on with a fixed state that was never computed | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |
| `alpha = "0.1%"` (value 0): VRS-RTK uses it, PPP-RTK treats 0 as "not set" and uses 5% | open ([#677](https://github.com/h-shiono/MRTKLIB/issues/677)) |
| More than 60 ambiguities: VRS-RTK keeps the last table entry, PPP-RTK uses 1.5 | latent |
| Minimum number of ambiguities: PPP-RTK and RTK check it here, VRS-RTK in the caller (`nb > 1`) | upstream |
| Ratio threshold: F-test table in the CLAS engines, fixed or ambiguity-count dependent in RTK | design |

## `filter2_` (PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Joseph-form update and no write-back after a failed inversion: both copies | fixed |
| `Qp_` (allocated in `filter2`) was read uninitialised when every measurement was rejected: both copies | fixed |
| More than 3 frequencies: `residual_test()` in both copies reads past `lam_carr[3]` | latent |
| Filter failure on the last retry: PPP-RTK drops the epoch, VRS-RTK keeps the prediction as a float solution (in the caller) | open ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)) |

## `detslp_ll` and `detslp_gf` (RTK, PPP, PPP-RTK, VRS-RTK)

| Difference | Status |
|---|---|
| Slip threshold 0: RTK turns the geometry-free test off. The other engines compare with 0 and flag a slip at every epoch | open ([#679](https://github.com/h-shiono/MRTKLIB/issues/679)) |
| Geometry-free test skipped when another test already found a slip: RTK only | upstream |
| `detslp_ll`: RTK keeps the previous flags of rover and base and handles half-cycle changes. The others treat bit 0 or bit 1 as a slip | upstream |
| PPP compares every frequency with the first; the CLAS engines compare L1-L2 and L1-L5 | upstream |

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
