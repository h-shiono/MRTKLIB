# Release Notes — v0.7.20

## Signal plan per engine, mechanical defect survey and prebuilt binaries

**Release date:** 2026-12-07
**Type:** Refactoring and maintenance release: every positioning engine reads observations through one signal-plan resolver, a survey with sanitizers, fuzzing, compiler warnings and a test-gate audit, memory reductions, Quectel LG290P input, prebuilt Linux binaries and an experimental WebAssembly build.
**ABI change:** `nav_t`, `prcopt_t`, `raw_t`, `rtk_t` and `pppiono_t` change layout (and `rtcm_t`, `rnxctr_t`, `rtksvr_t`, which embed `nav_t`). Declarations without an implementation are removed from the public headers. See Upgrade notes.
**Branch:** `release/v0.7.20`

---

### Overview

v0.7.20 was planned as the refactoring release. The observation slot layout and the ephemeris selection, which were process-global, became part of each solver, and every engine now reads its observations through one resolver. A survey of mechanical defects ran next to it: sanitizers on every test (real-time replays included), fuzz harnesses for every wire decoder, stricter compiler warnings, a comparison of the copies of the engine functions, and an audit of what each test gate can detect. The survey found the defects listed under Fixed; most of them only show on damaged input, a few changed positioning.

- **Signal plan per engine:** SPP, PPP / PPP-AR, CLAS PPP-RTK / OSR, RTK and VRS-RTK read observations through `mrtk_sigplan_resolve()`; the slot layout (`mrtk_sigplan_t`) and the ephemeris selection are per solver. The engine moves are byte-identical on the deterministic build.
- **Defect survey:** 23 fuzz harnesses, ASan + UBSan on every test including the real-time replays, `-Wshadow` / `-Wconditional-uninitialized` gated, sibling copies of the engine functions compared, every test gate checked on damaged input.
- **Memory:** `mrtk run` about 48 MiB less resident at start, the CLAS correction bank 106 → 34 MiB per L6 channel, the MADOCA-PPP L6D ionosphere struct 124.7 MiB → 9 KiB plus 0.49 MiB per decoded region.
- **Positioning fixes:** RTK uses Galileo with `ionosphere = "dual-freq"`; dynamic RTK keeps its motion states in place when a velocity is zero (GICI 5.2 score 0 → 73.3 %); VRS-RTK gets the filter fixes of the other engines; CLAS no longer outputs a Single solution at the Earth's centre.
- **Input:** Quectel LG290P (`format = "qgc"`): MADOCA-PPP, Galileo HAS and PPP-B2b frames with RTCM3 observations on one port.
- **Distribution:** every GitHub Release carries `mrtk` for Linux x86_64 and aarch64, and an experimental WebAssembly build that runs `mrtk post` in a browser tab.

| | |
|:--|:--|
| Signal-plan resolver | all five engine families; post-processing outputs byte-identical on the deterministic build |
| Fuzz harnesses | 23 (every `input_raw()` format, RTCM 2 / 3, CLAS, MADOCA-PPP L6E / L6D, HAS, PPP-B2b, SBAS / PVS, RINEX, TOML) |
| `mrtk run` resident memory at start | about −48 MiB |
| CLAS correction bank, per L6 channel | 106 → 34 MiB |
| GICI 5.2, `rtk.toml`, PPC score | 0 → 73.3 % (3D RMS 77.5 → 1.12 m) |
| GICI validation, score sum | 25.6 → 48.7 % |
| Regression suite | 301 → 391 tests, all passing |
| Contributors | @hal1278 (#685, #690, #692, #693, #735); @thetengda (#651); @badaboom (#705) |

---

### Signal plan per engine

The observation slot layout (which band sits in which `obsd_t` slot) and the ephemeris selection were process-global and rewritten at run time. Two solvers in one process (for example SouthPAN PVS next to HAS or CLAS) set them for each other. Part of [#598](https://github.com/h-shiono/MRTKLIB/issues/598).

- **Per solver** ([#600](https://github.com/h-shiono/MRTKLIB/issues/600), [#469](https://github.com/h-shiono/MRTKLIB/issues/469)): the layout is a `mrtk_sigplan_t` in `prcopt_t` and `nav_t`, the ephemeris selection is `nav_t.eph_sel`. `postpos()` and `rtksvrstart()` hand them to their decoders.
- **Resolver** ([#604](https://github.com/h-shiono/MRTKLIB/issues/604), [#605](https://github.com/h-shiono/MRTKLIB/issues/605), [#606](https://github.com/h-shiono/MRTKLIB/issues/606), [#607](https://github.com/h-shiono/MRTKLIB/issues/607)): SPP, PPP / PPP-AR / PPP-iono, CLAS PPP-RTK and the OSR code, RTK and VRS-RTK read pseudorange, phase, Doppler, C/N0, LLI and code through `mrtk_sigplan_resolve()`. PPP-AR takes each ambiguity's wavelength from the observed signal ([#496](https://github.com/h-shiono/MRTKLIB/issues/496)). The claslib slot layout is selected by the engine, not by an application flag. The resolver still returns the slot itself; lookup by signal identity is [#608](https://github.com/h-shiono/MRTKLIB/issues/608).
- **Decoders** ([#649](https://github.com/h-shiono/MRTKLIB/issues/649), [#665](https://github.com/h-shiono/MRTKLIB/issues/665)): the legacy decoders (RTCM3 1002–1012, RTCM2 18 / 19, RT17, Crescent, OEM3) place L1 / L2 at the slot of their band; SBF, NovAtel and Javad take GLONASS L2C/A first, L2P when a satellite has no L2C/A, as the RINEX reader does.
- **`mrtk run` against `mrtk post`** ([#603](https://github.com/h-shiono/MRTKLIB/issues/603), [#640](https://github.com/h-shiono/MRTKLIB/issues/640), [#642](https://github.com/h-shiono/MRTKLIB/issues/642)): `$SAT` records carry the observation code as a 17th field, and the replays are compared with a post-processing twin per system, slot and code.

### Defect survey

The survey ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)) ran five ways of finding defects mechanically.

- **Sanitizers** ([#298](https://github.com/h-shiono/MRTKLIB/issues/298)): a CI job with ASan + UBSan (leak checking on) runs every test, the real-time replays included; a coverage job reports gcov.
- **Fuzzing** ([#297](https://github.com/h-shiono/MRTKLIB/issues/297), [#545](https://github.com/h-shiono/MRTKLIB/issues/545)): `tests/fuzz/` holds one libFuzzer harness per decoder, with malformed-input regression tests for what they found.
- **Compiler warnings:** the library and the application build with `-Wshadow` and, with clang, `-Wconditional-uninitialized`.
- **Sibling copies:** `docs/dev/sibling-copies.md` lists how `ddres`, `zdres`, `udion`, `resamb_LAMBDA`, `filter2_`, `detslp_*` and `varerr` differ between the engines; the fixes missing from a copy were ported ([#675](https://github.com/h-shiono/MRTKLIB/issues/675)–[#679](https://github.com/h-shiono/MRTKLIB/issues/679), [#682](https://github.com/h-shiono/MRTKLIB/issues/682)).
- **Test gates** ([#544](https://github.com/h-shiono/MRTKLIB/issues/544), [#717](https://github.com/h-shiono/MRTKLIB/issues/717)): every check was rerun on damaged copies of its input. The comparisons now fail on missing epochs, the replays count their epochs, every CLAS replay epoch is bounded against the truth, and `docs/dev/test-gates.md` says how to size a gate.

### Fixed

**Positioning**

- **RTK: Galileo with `ionosphere = "dual-freq"`** ([#676](https://github.com/h-shiono/MRTKLIB/issues/676)). The iono-free residuals read the second Galileo frequency from the wrong slot, so no Galileo satellite was used. Float RTK on the 17 PPC / UrbanNav / GICI cases: smaller 1σ 2D error in every case (PPC Tokyo run1 4.62 → 2.10 m).
- **RTK with `dynamics`: a zero velocity no longer shifts the states after it** ([#645](https://github.com/h-shiono/MRTKLIB/issues/645), [#651](https://github.com/h-shiono/MRTKLIB/pull/651), @thetengda). GICI 5.2 score 0 → 73.3 %, 3D RMS 77.5 → 1.12 m; 15 of the 17 benchmark cases are byte-identical. Seeding from a rejected SPP position is [#652](https://github.com/h-shiono/MRTKLIB/issues/652).
- **VRS-RTK: filter fixes of the other engines** ([#675](https://github.com/h-shiono/MRTKLIB/issues/675), [#623](https://github.com/h-shiono/MRTKLIB/issues/623), [#682](https://github.com/h-shiono/MRTKLIB/issues/682), [#697](https://github.com/h-shiono/MRTKLIB/issues/697)): reference-satellite retry, backward runs, the status of a failed epoch, a `lambda()` failure, four or five frequencies.
- **CLAS PPP-RTK:** `qzs_ar = off` keeps QZSS in the float solution ([#678](https://github.com/h-shiono/MRTKLIB/issues/678)); `alpha = "0.1%"` works, and a configuration without `alpha` runs at 5 % in both CLAS engines ([#677](https://github.com/h-shiono/MRTKLIB/issues/677)); network masks of more than 32 satellites ([#545](https://github.com/h-shiono/MRTKLIB/issues/545)); the messages after an ST10 are kept.
- **CLAS: no Single solution at the Earth's centre** ([#717](https://github.com/h-shiono/MRTKLIB/issues/717)) when the single-point position failed too; the epoch is not written. See Upgrade notes for the effect on the benchmark.
- **`[slip_detection] threshold = 0`** turns the geometry-free test off in every engine ([#679](https://github.com/h-shiono/MRTKLIB/issues/679)); PPP, CLAS and VRS flagged a slip at nearly every epoch.
- **PPP-AR:** the partial-AR exclusion after a failed integer search uses the failed subset ([#611](https://github.com/h-shiono/MRTKLIB/issues/611)).
- **`seleph()`** returns the ephemeris message type an SSR correction refers to (LNAV, D1 / D2), not a RINEX 4 CNAV record with the same IODE ([#547](https://github.com/h-shiono/MRTKLIB/issues/547), [#692](https://github.com/h-shiono/MRTKLIB/pull/692), @hal1278).

**Robustness**

- **Wire decoders:** out-of-bounds accesses and endless loops on damaged input in RTCM3 (1007 / 1008 / 1033, MSM GLONASS, local corrections), MADOCA-PPP L6E, CLAS, SBAS, NovAtel, Javad, BINEX, RT17, RINEX and the configuration loader, found by fuzzing. Output for valid data is unchanged.
- **Undefined behaviour** found by UBSan (signed shifts in `setbits()` and the BeiDou bit readers, an unaligned store in the SBF GLONASS decoder), CLAS networks 13–19 of old L6 data, and defects found by compiler warnings in `mrtk convert`, `mrtk bias` and `expath()`.
- **`mrtk run`:** frees its server at exit; writes the fields the console reads under the server lock ([#693](https://github.com/h-shiono/MRTKLIB/pull/693), @hal1278); `save <file>.toml` writes the positioning options ([#342](https://github.com/h-shiono/MRTKLIB/issues/342), [#690](https://github.com/h-shiono/MRTKLIB/pull/690), @hal1278).
- **Geoid models** are serialized across threads ([#735](https://github.com/h-shiono/MRTKLIB/pull/735), @hal1278).
- **`mrtk post -f`, `postpos()` and `rtksvrstart()`** reject a frequency count outside 1..NFREQ ([#705](https://github.com/h-shiono/MRTKLIB/pull/705), @badaboom).
- **Portability:** `<sys/select.h>` leaves the public header, `gmtime()` gets a `time_t` ([#685](https://github.com/h-shiono/MRTKLIB/pull/685), @hal1278).
- **Input:** SBF Type-2 Doppler kept when the Type-1 band is not selected; `mrtk convert` takes its start time from the first decoded message; macOS accepts serial rates above 230400 bps.

### Memory

- **`mrtk run`** allocates its server with the new `rtksvrnew()`, which does not write the 51 MB block that `calloc()` has already zeroed: about 48 MiB less resident memory at start ([#698](https://github.com/h-shiono/MRTKLIB/issues/698)).
- **CLAS correction bank** 106 → 34 MiB per L6 channel, and a new bank is not zero-filled ([#329](https://github.com/h-shiono/MRTKLIB/issues/329)).
- **`pppiono_t`** allocates a MADOCA-PPP L6D region when it is decoded: 124.7 MiB → 9 KiB plus 0.49 MiB per region ([#331](https://github.com/h-shiono/MRTKLIB/issues/331)).

### Input and configuration

- **Quectel LG290P, `format = "qgc"`** ([#571](https://github.com/h-shiono/MRTKLIB/issues/571)) in `mrtk run`, `mrtk convert` and `mrtk l6extract`: RTCM3 observations with QGC QZSS L6, PPP-B2b and Galileo HAS messages on one port. On a 6-hour static capture MADOCA-PPP float reached 2.6 / 10 cm and Galileo HAS float 17 / 21 cm (horizontal / vertical, 95 %, after 1 hour). New dataset `lg290p-v1` and two replay tests.
- **`conf/malib/`** fixes ambiguities: Galileo E1 / E5a and PPP-AR on GPS + Galileo + QZSS ([#655](https://github.com/h-shiono/MRTKLIB/issues/655), [#656](https://github.com/h-shiono/MRTKLIB/issues/656)); `mrtk run` replay 0 → 69.1 % fixed epochs (upstream MALIB 78.8 %).
- **CLAS SBF configurations** list `J2L` for QZSS L2C ([#643](https://github.com/h-shiono/MRTKLIB/issues/643)); MADOCA SBF configurations use GLONASS L2C/A on both paths ([#657](https://github.com/h-shiono/MRTKLIB/issues/657)).

### Distribution

- **Prebuilt Linux binaries** ([#708](https://github.com/h-shiono/MRTKLIB/issues/708)): publishing a Release attaches `mrtk-v0.7.20-linux-x86_64.tar.gz`, `mrtk-v0.7.20-linux-aarch64.tar.gz` and `SHA256SUMS`. Built inside manylinux_2_28 (glibc 2.28 or later) with a static OpenBLAS for a generic CPU, tested before they are attached. They run on 64-bit Raspberry Pi boards down to the Zero 2 W. See the [installation guide](../getting-started/install.md).
- **Experimental WebAssembly build** ([#709](https://github.com/h-shiono/MRTKLIB/issues/709)): `mrtk-v0.7.20-wasm.tar.gz` runs `mrtk post` in a browser tab, without installation; the data stays on the computer. Solution status is identical to the native build without LAPACK epoch by epoch. Not supported: compressed input, `run` / `relay` / `cssr2rtcm3`. See [Running in the browser](../getting-started/browser.md).

### Tools, tests and documentation

- **Documentation site** builds with Zensical instead of Material for MkDocs ([#667](https://github.com/h-shiono/MRTKLIB/issues/667)); 8 broken anchors and 26 links to repository files fixed.
- **Benchmark:** the [kinematic benchmark](../reference/benchmark.md) has the v0.7.20 results for PPC, UrbanNav and GICI.
- **Tests:** replay checks run their replay when selected alone ([#659](https://github.com/h-shiono/MRTKLIB/issues/659)); unbuilt RTKLIB files removed from `tests/utest/` ([#178](https://github.com/h-shiono/MRTKLIB/issues/178)); unit test plot data written to the build tree ([#723](https://github.com/h-shiono/MRTKLIB/issues/723)).
- **One test run per host:** `scripts/tools/run_exclusive.sh` holds a host-wide lock, since two runs at once failed in ways that looked like regressions.
- **CI:** one run per pull-request commit; the sanitizer job in six shards (wall time about 20 → 10 min); documentation-only pull requests skip the build and tests.
- **Claude Code harness** committed under `.claude/` (hooks, review, release and status skills, `docs/dev/upstream-map.md`). If you keep your own files under `.claude/`, move them before pulling; see `CONTRIBUTING.md`.
- **Developer docs:** `docs/dev/test-gates.md`, `docs/dev/sibling-copies.md`, four more pitfalls (P-14, P-15, P-29, P-32).

---

### Upgrade notes

- **ABI:** `nav_t` gains `eph_sel` and the signal plan, `prcopt_t` the signal plan, `raw_t` a `selcode` array, `rtk_t` the field `treset`; `raw_t`, `rtcm_t`, `rnxctr_t` and `rtksvr_t` embed `nav_t` and change layout too. `pppiono_t.re[]` holds pointers: release the struct with `pppiono_free()`. External drivers built against `libmrtklib` must be rebuilt.
- **API, removed:** 14 RTKLIB declarations that had no implementation (datum, TLE, KML / GPX, downloader, GIS) with their types, `DLOPT_*` and `MAXGISLAYER` ([#722](https://github.com/h-shiono/MRTKLIB/issues/722)); `MRTK_OBSDEF_CLAS` ([#606](https://github.com/h-shiono/MRTKLIB/issues/606)); `reset_obsdef()`, `mrtk_use_claslib_qzs_l1_priority()`, `mrtk_sigplan_from_obsdef()`.
- **API, changed:** `setseleph()` / `getseleph()` take the `nav_t`; `code2freq_idx()`, `freq_idx2freq_num()`, `freq_num2freq_idx()`, `freq_idx2ant_idx()`, `code2freq()`, `freq_num2freq()`, `getcodepri()`, `mrtk_get_signal_priority()`, `mrtk_sigcfg_freq_idx()` and `clas_osr_bias_smode()` take the signal plan. A program that decodes or solves through its own `nav_t`, `raw_t` or `rtcm_t` copies `prcopt_t.sigplan` into it. `rtklib.h` no longer includes `<sys/select.h>`.
- **API, new:** `rtksvrnew()`, `pppiono_set_region()`, `pppiono_free()`, `has_input_msg()`, `mrtk_sigplan_resolve()` and the `mrtk_sigplan_*` functions in `mrtk_obs.h`.
- **Configuration:** `[positioning.corrections] exclude_qzs_ref` is removed (it had no effect; delete the line). **VRS-RTK configurations without `alpha` now run at 5 % instead of 0.1 % and accept more fixes; set `alpha = "0.1%"` to keep the old behaviour.** The bundled CLAS configurations set `"10%"` and are unchanged.
- **Solution status:** `$SAT` records have a 17th field, the observation code used; the first 16 fields are unchanged.
- **CLAS output:** an epoch whose single-point position failed is no longer written (it was a Single solution at the Earth's centre, or a position from another epoch). In the PPC benchmark the CLAS `missing` share rises from 0.0–0.9 % to 8.1–12.1 % per run while Fix and Float are identical to v0.7.19 and the overall score stays at 37.1 %.
- **GLONASS L2 in `mrtk run`:** SBF, NovAtel and Javad input now uses L2C/A where the satellite has it, as `mrtk post` on RINEX does; results with GLONASS move.
- **`conf/malib/`:** the bundled MALIB configurations now fix ambiguities; their outputs change.
- **Positioning outputs that move:** RTK with `ionosphere = "dual-freq"` (Galileo is used), dynamic RTK with a zero velocity component, VRS-RTK, CLAS PPP-RTK with `qzs_ar = off` or `alpha = "0.1%"`, any engine with `[slip_detection] threshold = 0`. The other regression outputs are unchanged.

### Test status

Full suite: **391 / 391** (macOS, Accelerate, `-j16`, 401 s). RT replay tests are timing-sensitive and can false-fail under CPU contention; re-run them in isolation.

### Known / open

- The CLAS single-point seed uses the ionosphere-free combination: a satellite without the second frequency in its slot (BeiDou B2I, Galileo E5b) is not used, and adding GLONASS lowers the Single accuracy; signal lookup by identity is [#608](https://github.com/h-shiono/MRTKLIB/issues/608).
- RTK can seed or reset from a single-point position that failed validation ([#652](https://github.com/h-shiono/MRTKLIB/issues/652)).
- CLAS PPP-RTK ambiguity-resolution quality ([#394](https://github.com/h-shiono/MRTKLIB/issues/394), [#306](https://github.com/h-shiono/MRTKLIB/issues/306)), the HAS absolute-accuracy offset ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)).

### Next

- **v0.7.21:** IGS / CNES / Galileo HAS: IGS-RTS integer PPP-AR with CNES phase biases ([#151](https://github.com/h-shiono/MRTKLIB/issues/151)), [#215](https://github.com/h-shiono/MRTKLIB/issues/215).
- **v0.7.22:** MADOCA remaining items.
- **v0.7.23:** CLAS PPP-RTK ambiguity-resolution quality ([#394](https://github.com/h-shiono/MRTKLIB/issues/394), [#306](https://github.com/h-shiono/MRTKLIB/issues/306)).
- **v0.7.24:** `cssr2rtcm3` items ([#453](https://github.com/h-shiono/MRTKLIB/issues/453), [#97](https://github.com/h-shiono/MRTKLIB/issues/97), [#98](https://github.com/h-shiono/MRTKLIB/issues/98)).
- **v0.8.x:** CLAS CMA authentication; MALIB v1.3.0 sync.
