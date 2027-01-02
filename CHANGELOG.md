# Changelog

All notable changes to MRTKLIB are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- **The MADOCA-PPP decoder state belongs to the stream instead of the process** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359)). The L6E decoder state is now a member of `rtcm_t` (`mcssr`) and the L6D ionosphere state a member of `mdcl6d_t` (`st[]`), so several streams, files or servers in one process decode independently. Results of a run with one L6E stream are unchanged. In `mrtk run` each input has its own decoders: with MADOCA-PPP L6E in two inputs both are decoded and the later correction of a satellite is used, where the same PRN in two inputs used to lose messages (fixture `l6route_g5.sbf` in two inputs: 5 and 1 messages before, 5 and 5 now) and a second PRN was ignored. The trace (level 2) reports such a configuration once per server start.
- **API and ABI of the MADOCA-PPP decoders** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359)). `init_mcssr()` and `set_mcssr_ftag()` take the `rtcm_t`, `init_miono()` takes the `mdcl6d_t`; both init functions now clear the whole decoder state, and `init_rtcm()` sets up the L6E part, so a program that does not call `init_mcssr()` no longer gets "decoded" (10 or 15) without any satellite for the messages before the first satellite mask. `set_mcssr_ch()` and `get_mcssr_ch()` are removed. `rtcm_t`, `mdcl6d_t`, `rtksvr_t` and the structs that contain them have a new layout: programs that use the library must be rebuilt.

### Tests

- **New test `utest_madoca_ctx`** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359)): two L6E and two L6D decoders fed in turn give the results of one alone, nothing of a previous stream is left after the init functions, and the RTK server decodes the same file in two inputs and restarts with empty decoders. New test `utest_madoca_session`: several `postpos()` sessions in one process, two rovers in one call, and the L6E file wrapped into RTCM3 type 4050. `utest_dgs` now expects one rejected frame in both of its L6E fixtures (the message cut by the start of the slice); the second fixture passed with none because it continued the decoder state of the first. `utest_qgc` sets up the decoder as after a satellite mask, which its fixture does not hold: its messages counted as decoded only because the decoder was not initialized.

### Fixed

- **`postpos()` starts each session with new MADOCA-PPP decoders and closes the L6 files** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359)). This concerns programs that use the library: with a unit time (`tu`) or a second call in one process, a session used the satellite mask, the PRN lock and the GPS week of the one before, L6D input of an earlier time was not read, and the L6E and L6D files stayed open. On the MIZU hour of the MADOCALIB test data, the first half hour processed again after the second had 2 epochs instead of 58; it now has all 58, at the positions of a run alone. `mrtk post` runs one session and is not affected. A restart of `mrtk run` clears the L6E decoders and takes the week from the new start as well.
- **`postpos()` with several rovers or base stations (`%r`, `%b`) uses the corrections for each of them** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359), [#716](https://github.com/h-shiono/MRTKLIB/issues/716)). The correction files (MADOCA-PPP L6E and L6D, RTCM3 SSR, Galileo HAS, PPP-B2b, CLAS, `.stat`) were opened once per unit time and read to the end by the first rover, so a later one had no corrections until the last minutes. With the same observations as two rovers, the second one had 2 of 58 epochs with MADOCA-PPP, 63 of 841 with HAS and 4 of 116 with PPP-B2b; both now have the same solution. With CLAS both have all epochs, but their positions still differ, because the CLAS engine keeps state between runs in one process. The files are now opened for each rover and base station, and the corrections held in memory are cleared before the next one and when `postpos()` returns (the L6D ionosphere regions were never released). Consecutive unit times still start from the corrections of the one before; with several rovers or base stations only the first one of each unit time does. `mrtk post` does not use these keywords.
- **`mrtk post` and `mrtk bias` decode MADOCA-PPP L6E in an RTCM3 file (type 4050) in the week of the observations** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359)). The decoder was set up only for `.l6` / `.l6e` files, so the L6E frames of a `.rtcm3` file got the week of the computer clock and no correction of recorded data was used. The MIZU hour of the MADOCALIB test data with its L6E file wrapped into type 4050 had no solution; `mrtk post` now gives the solution of the `.l6` file, byte for byte. `mrtk bias` wrote no bias for it; it now writes the same nine as for the `.l6` file, within 0.002 ns.
- **`mrtk run` takes the GPS week of MADOCA-PPP L6E and L6D from the rover, also when the start time is wrong** ([#359](https://github.com/h-shiono/MRTKLIB/issues/359), [#365](https://github.com/h-shiono/MRTKLIB/issues/365)). L6 messages have the time of week only. The decoders took the week once at the start: for a network or serial input that is the computer clock, so recorded data replayed over TCP had all L6E corrections in the week of the replay and no solution. A decoder more than half a week from the rover observations is now moved to their time. This needs a rover format with the week (SBF, UBX and other receiver formats); RTCM3 observations have none, so a replay with an RTCM3 rover still needs `-rst`. The MALIB sample hour (2024-08-22) replayed over TCP without `-rst`: 0 epochs before, 3586 now, as with `-rst` (3580). L6D from a UBX receiver, whose L6 messages have no week, takes the week of the rover as well. A live run and a replay of tagged files with a correct clock use the same week as before. `utest_madoca_ctx` covers both decoders.
- **RTK: `snr_error` adds no term for a receiver without C/N0.** `varerr()` took `SNR = 0` (no C/N0 in the observations) as 0 dBHz, so with `snr_max = 50` the term was multiplied by 10^5 and ambiguity resolution lost most of its fixes. The term is now added for each receiver only when its C/N0 is known, as SPP already does. The weighting is off by default, and with C/N0 at both receivers the variance is unchanged. Bundled `07590920.05o` / `30400920.05o` (no `S`), static, `snr_error = 0.003`: fixed epochs 25 → 120 of 120. `utest_rtk_varerr` covers the term ([#873](https://github.com/h-shiono/MRTKLIB/issues/873)).
- **The solution header names the CLAS modes** ([#864](https://github.com/h-shiono/MRTKLIB/issues/864)). The `% pos mode` line was empty for `ppp-rtk`, `ssr2osr` and `ssr2osr-fixed`, and for `vrs-rtk` it read past the end of the name table and showed other text, for example `L1`. It now shows `PPP-RTK`, `SSR2OSR`, `SSR2OSR-fixed` and `VRS-RTK`, the names of the `status` command of `mrtk run`, and `?` for a value that is no mode. New test `utest_sol_mode`.
- **The IODE of an SBF GLONav ephemeris (4004) is in 15-minute units** ([#875](https://github.com/h-shiono/MRTKLIB/issues/875)). It was stored in minutes, so a GLONASS ephemeris from GLONav never matched the IODE of a correction and MADOCA-PPP did not use GLONASS, or lost it for a while after each update when the stream also had GLORawCA (4026). GLORawCA, RINEX and RTCM are unchanged.
- **SBF BDSNav (4081) gives the ephemerides of C41 and above, and every hourly update** ([#877](https://github.com/h-shiono/MRTKLIB/issues/877)). The decoder refused the satellite numbers 223-245, which are C41-C63, and dropped an ephemeris whose AODE equalled the stored one. AODE is an age and often stays at 1, so most updates were lost. It compares `toe` now, as the decoder of BDSRaw (4047) does.

## [v0.7.21] - 2026-12-28

**IGS-product PPP, SouthPAN PVS against Ginan, and MRTKLIB as a library.** IGS-product PPP applies the receiver antenna model ([#619](https://github.com/h-shiono/MRTKLIB/issues/619)), is tested with GLONASS ([#141](https://github.com/h-shiono/MRTKLIB/issues/141)), keeps a system with a large receiver inter-system bias ([#521](https://github.com/h-shiono/MRTKLIB/issues/521)) and keeps its PPP-AR fix with 120 s and 300 s observations (kinematic, median 3D RMS after 2 h: 9.85 → 2.38 cm and 151.71 → 2.97 cm, [#802](https://github.com/h-shiono/MRTKLIB/issues/802)); the PPP-AR configurations use a code/phase ratio of 200 (static 2.70 → 1.19 cm, [#621](https://github.com/h-shiono/MRTKLIB/issues/621)), and a Bias-SINEX OSB of another code of the same signal is used ([#711](https://github.com/h-shiono/MRTKLIB/pull/711)). SouthPAN PVS was checked against Geoscience Australia's Ginan v4.1.4: the corrected orbits and clocks agree to 1.2 mm, the correction rates count from the time of applicability, PPP keeps its ambiguities while only the corrections are missing (kinematic 95 % horizontal 0.10–0.34 → 0.06–0.14 m), `.ems` files are read, and the tests gate the 95th percentile ([#764](https://github.com/h-shiono/MRTKLIB/issues/764), [#462](https://github.com/h-shiono/MRTKLIB/issues/462)). Another CMake project links `mrtklib::mrtklib` through `add_subdirectory()`, `FetchContent` or `find_package(mrtklib)` ([#808](https://github.com/h-shiono/MRTKLIB/issues/808)), with an optional trace sink ([#759](https://github.com/h-shiono/MRTKLIB/pull/759)). First stages of `mrtk sim`, a network-scale observation simulator. `mrtk run` console commands share one server lifecycle ([#789](https://github.com/h-shiono/MRTKLIB/pull/789)), and `mrtk run` exits while a console is busy and releases its memory ([#792](https://github.com/h-shiono/MRTKLIB/issues/792), [#715](https://github.com/h-shiono/MRTKLIB/issues/715)). A `satellite_ephemeris` that contradicts `correction` is refused ([#172](https://github.com/h-shiono/MRTKLIB/issues/172), [#837](https://github.com/h-shiono/MRTKLIB/issues/837)); `mrtk post` exits with an error when a session cannot run ([#646](https://github.com/h-shiono/MRTKLIB/issues/646)); Galileo HAS relates orbit and clock by Mask ID and IOD Set ID ([#805](https://github.com/h-shiono/MRTKLIB/issues/805)); RINEX navigation fixes for BeiDou D1 / D2, the GLONASS group delay and `GLUT` ([#488](https://github.com/h-shiono/MRTKLIB/issues/488), [#502](https://github.com/h-shiono/MRTKLIB/issues/502), [#836](https://github.com/h-shiono/MRTKLIB/issues/836)). The internal matrix backend is 1.75–4.5× faster in `mrtk post` ([#817](https://github.com/h-shiono/MRTKLIB/pull/817)). Contributions by @hal1278 (10), @badaboom (4), @daoyyy7777 (2), @lucifer-135 (2), @offlineartisan, @yasunorioi and @Zeyphers. New dataset `igs_iflc-v1`. `nav_t`, `ssat_t`, `rtksvr_t`, `has_t` and `mrtk_ctx_t` change layout (ABI change), and the `$CLK` record of the solution status changes format. The regression suite is 695 / 695.

### Added

- **MRTKLIB can be used as a static library by another CMake project.** A project that brings MRTKLIB in with `add_subdirectory()` or `FetchContent` links the target `mrtklib::mrtklib`, which carries the include directories, the compile definitions that fix the layout of the public structs and the libraries `mrtklib` needs; a C++17 program includes the public headers directly. Embedded, only the library is built by default; the new options `MRTK_BUILD_APPS`, `MRTK_BUILD_TESTS`, `MRTK_BUILD_DOCS`, `MRTK_BUILD_UTILS`, `MRTK_INSTALL` and `MRTK_USE_LAPACK` are ON when MRTKLIB is configured on its own (`MRTK_BUILD_UTILS` OFF) and OFF when it is embedded, and `MRTK_BUILD_TESTS=ON` is an error when embedded. `MRTK_USE_LAPACK=OFF` uses the internal matrix operations without searching for BLAS/LAPACK or touching the `BLA_*` variables; `MRTK_DETERMINISTIC_BLAS=ON` needs `MRTK_USE_LAPACK=ON`. The library gains default `showmsg()`, `settspan()` and `settime()` (no output, never abort), one per object file, so a program that calls `postpos()` or `convrnx()` links without defining them and can still replace any of them. `mrtk_foundation.h` stops the compilation with `#error` when a program compiled through CMake sees other values of `NFREQ`, `NEXOBS`, `MAXOBS` or `ENA*` than the library was built with (`MRTK_USE_BUILD_CONFIG`, generated `mrtklib/mrtk_build_config.h`); a compilation outside CMake is not checked, as before. The version header, the git hash and the Doxygen configuration use the directories of MRTKLIB itself, so an embedded copy never reports the git hash of the enclosing project. Standalone builds compile the same code as before (the preprocessed output of every translation unit is unchanged): `TRACE` is no longer passed on to programs that link the library, the Doxygen target is `mrtk_doc` (`doc` remains standalone), `-DBUILD_UTILS=ON` still works standalone, and under Emscripten the link settings of the `mrtk` executables are directory options instead of interface options of `mrtklib`. New guide [Using MRTKLIB as a Library](docs/guide/library.md) and tests `consumer_*` (C++-only projects through `add_subdirectory` and `FetchContent`: settings of the parent unchanged, no BLAS/LAPACK symbol in the library, `satpos()` of G02 against the IGS final orbit within 10 m, linking `postpos()`/`convrnx()` with no callback, some or all callbacks, struct sizes and offsets equal in C and C++17, and the layout check failing on purpose).
- **MRTKLIB installs as a CMake package for `find_package(mrtklib CONFIG)`** ([#808](https://github.com/h-shiono/MRTKLIB/issues/808)). The new `library` preset builds the library alone with the internal matrix operations and `cmake --install build-library` installs `libmrtklib.a`, the public headers with the generated `mrtk_version.h` and `mrtk_build_config.h`, and `lib/cmake/mrtklib/` (directories from GNUInstallDirs); a project then links `mrtklib::mrtklib` after `find_package(mrtklib X.Y.Z EXACT CONFIG REQUIRED)`, with `CMAKE_PREFIX_PATH` or `mrtklib_DIR`. The package holds no path of the build machine and can be moved. Its version file accepts the installed version only (ExactVersion). A library built with an external BLAS/LAPACK records it by name (Apple Accelerate, a shared OpenBLAS, the shared LAPACK and BLAS of a Linux distribution) and `find_package` looks it up again where the package is used, without `FindBLAS`/`FindLAPACK` and without touching the project's `BLA_*`, `LAPACK::LAPACK` or `BLAS::BLAS`; known ILP64 library names are refused, and a test program run at the MRTKLIB build and at `find_package` rejects a library that does not have the LP64 interface (`idamax_` for BLAS and `dgetrf_` for LAPACK, so that a LAPACK and a BLAS found as two libraries are each checked, and `openblas_get_config()` for OpenBLAS). Other BLAS/LAPACK builds (static OpenBLAS, MKL) link as before but get no package, with a warning. `mrtklib_MATRIX_BACKEND`, `mrtklib_LAPACK_PROVIDER`, `mrtklib_DETERMINISTIC_BLAS` and `mrtklib_LAPACK_LIBRARIES` tell a project what it links. The install rules have the components `Runtime` (`mrtk`) and `Development` (the library package); the library package is never installed into the MRTKLIB source tree, which configure and `cmake --install` both check (prefix, `--prefix`, `DESTDIR`, symbolic links), so the default preset, whose prefix is the source tree, still installs only `bin/mrtk`. A standalone configure with another prefix (`/usr/local` when none is given) now installs the library package beside `bin/mrtk`; `cmake --install build --component Runtime` installs `mrtk` alone. The standalone build links the same libraries in the same order as before. New tests `consumer_package_*`: the rules, the refusal on a copy of the sources, and packages with the internal operations and with the BLAS/LAPACK of the build, installed in two layouts, moved and found through both variables by C++17 programs that run `satpos()`, `solve()`, `matinv()` and `matmul()`, and the LP64 check on stand-in libraries (LP64, ILP64 under a neutral name, an ILP64 LAPACK beside an LP64 BLAS, OpenBLAS-like with and without `USE64BITINT` or `openblas_set_num_threads`), directly and through `find_package`; the build workflow runs them against the LAPACK and BLAS of Ubuntu.
- **`mrtk sim`, a network-scale observation simulator (first stages).** The new subcommand reads a configuration file (`sim.toml`) and writes the observations of many stations from the same orbit and clock inputs, together with the truth they were composed from; its interface is specified in the two new reference pages [Simulation Input](docs/reference/sim-input.md) and [Simulation Truth](docs/reference/sim-truth.md) (v0.4). A key the specification does not define is an error, not a warning, and so is a value this version does not implement. This version generates GPS L1C and L2W code and phase in the orbit and clock modes `final-product` (SP3 and clock product) and `none` (broadcast ephemeris), with builtin models of the receiver clock, the satellite and receiver code and phase biases and the noise, and an integer ambiguity per arc; atmosphere, multipath and external inputs are in the next entry, slips and outages in the one after it. It writes RINEX 3.05, one file per station, the truth tables (`stations`, `sat_orbit_clock`, `iode_changes`, `sat_bias`, `rcv_clock`, `rcv_bias`, `arcs`, `slips`) and `manifest.json`. A dataset is a function of its configuration: every random value depends on the seed and on the station, satellite, signal, arc and epoch it belongs to (SHA-256 for the stream keys, Threefry-2x64-20 for the values, both implemented in `apps/sim`), so two runs write the same bytes, and a part generated with `--stations` or `--span` holds the records and the table rows that a run of the whole configuration holds for it. An output directory that is not empty is refused; `--overwrite` removes the files its manifest lists and no other. The files of a dataset are created and never written over or through a link, so of two runs that start on one empty directory at most one finishes; one run at a time writes to a directory. A NUL character in the configuration or the station file, or its escape in the configuration, is an error: the parsers would stop reading there. The manifest holds the effective parameters of the builtin models, defaults included, the git description of the build that wrote the dataset, the `scenario` label of the configuration, the SHA-256 of every input file (with its path as the configuration writes it) and of every output file, and `config_sha256`, a hash of the configuration in a canonical form: it does not depend on where the files lie or on how the file spells a value. Its `status` is `incomplete` from the start of a run until every file is written, so a run that stops leaves a directory that says so, which a reader must not use and which `--overwrite` replaces. Tests `sim_*` and `utest_t_sim_rng` (published values of SHA-256 and Threefry): three simulated stations positioned with `mrtk post` return the given coordinates (mean offset per component at most 0.05 mm, largest 3D offset 1.2 mm), also with a receiver clock of 1 ms; `check_sim_truth.py` rebuilds every observation from the truth tables with a geometry of its own (without noise: code within 0.63 mm and phase within 0.0012 cycles; with noise: residuals with the configured standard deviation within 0.4 %), the double differences of the phase are those of the integers of `arcs.csv`, and every satellite with a truth is observed at exactly the epochs at which the elevation computed in the script is above the mask; parts by station and by span equal the whole dataset; the same configuration written another way, in another directory and with its inputs elsewhere, has the same hash and gives the same files; edited inputs made at test time cover a satellite without a broadcast record, an unhealthy satellite, a clock gap (arcs end and start with `no_orbit_clock`), products in two files, and products in files that hold the same epochs, of which the later one is used. `util/simobs` is not used.
- **`mrtk sim` simulates the troposphere, the ionosphere and multipath, and takes external inputs** (specification v0.4). Builtin models: Saastamoinen zenith delays with a Gauss-Markov process in the wet part and constant gradients, mapped with the Global Mapping Function (default) or the Niell Mapping Function; a single-layer ionosphere with a daily variation; Gauss-Markov multipath per station, satellite and signal, which runs from the period start so that a part has the values of the whole. The heights in these models are ellipsoidal heights, as the specification says for an estimator to use the same. `source = "external"` reads a CSV time series for the ionosphere, the troposphere, the receiver clock and the four biases (`hold`, `linear` or `cubic` interpolation), and a TOML file with the parameters of each station for multipath and noise; the run stops with an error where a series has no value for an observation. A zenith wet delay below zero is generated as configured, with a warning that names the station and the smallest value. New truth tables `tropo.csv` and `iono.csv`. A dataset without the new components keeps its tables and observations byte for byte. The Global Mapping Function (`apps/sim/sim_gmf.c`) is a derived work of the IERS Conventions software and has the licence of that software, listed in the README, on the documentation site and in the notices of the prebuilt archives, which now hold its source (the release workflows unpack each archive and check that); `utest_t_sim_gmf` checks the test case of the original. `check_sim_truth.py` rebuilds every observation with models written independently in Python, apart from the GMF coefficients, which it reads from the source file (code within 0.64 mm, phase within 0.0012 cycles without noise), and the truth tables of a dataset given back as external files give the same observations to 1 mm and 0.001 cycles.
- **`mrtk sim` injects cycle slips, outages and receiver resets** (specification v0.5). `source = "external"` reads a CSV schedule: a slip names a station, a satellite and a signal, or all with `*`, its size in cycles or `random`, and whether the loss-of-lock indicator is set; an outage names a station, its start and end and its kind (`maintenance`, `data_gap`, `receiver_reset`). The builtin models draw slips of one signal, one satellite or a whole station at separate rates, with the share that has the indicator, and data gaps and resets of a station. A slip continues the ambiguity of its arc, an outage ends it, and the first phases after an outage or a reset always have the indicator. What was injected is in `slips.csv`, in the new table `outages.csv` and in the reasons of `arcs.csv`. Random sizes and events depend on the station, satellite, signal and epoch only, so neither the order of the rows of a schedule nor the division into parts changes a dataset. The command warns of the slips of a schedule that found no arc to act on. A reset leaves the receiver clock and biases as they are; the specification says how to add a step. No further builtin error model is added after this version: a new error is given as an external input. The first row of a table with a rate is now at least 0.1 s before the first observation, so that the rows enclose it also when a part starts just after a row or the rate is shorter than a light time; the specification says for each table which rows the parts of a dataset have together, and how the rate limits an interpolation. A dataset without slips and outages keeps its observations byte for byte, and its tables too unless one of those two cases applies.
- **CMake option `MRTK_BUILD_SIM` (default `ON`) leaves `mrtk sim` out of the application.** With `OFF` the sources under `apps/sim`, the subcommand and its tests are not built; the release archives keep it. All tests of the simulator now have the label `sim` (`ctest -L sim`, `ctest -LE sim`), the two unit tests included, and are defined in `tests/cmake/sim_tests.cmake`, split from `CMakeLists.txt`. The new CI job `test-no-sim` builds and tests with `OFF`.
- **`mrtk dump --has-bnc` writes Galileo HAS corrections as BNC broadcast-correction text** ([#763](https://github.com/h-shiono/MRTKLIB/issues/763)). The EUSPA HAS reference user algorithm (HAS-UA) reads HAS corrections only in this format; the option converts a `.has` file from `mrtk l6extract` into ORBIT, CLOCK, CODE_BIAS and PHASE_BIAS blocks, each decoded message once (the 15-minute has-v2 file: 874 decodes, 109 messages, 128 blocks; a repeat decoded after the orbit of its IOD set writes the clocks the first copy had to leave out), with the HAS validity interval index in the update-interval field and the mountpoint `HASIS` (`--mountpoint`). The layout is BNC's before 2026-08, the orbit keeps the RTCM-SSR sign of `ssr_t`, GPS L2 P is written as `2W`, and a clock marked "shall not be used" is left out; these choices are provisional until they are checked against HAS-UA ([docs/design/gal-has.md](docs/design/gal-has.md) §12). Reading the text in `mrtk post` is not part of this change. The decoder now keeps the last decoded message in `has_t.msg` (raw values, validity interval of each block, IODref of each satellite) and takes the IODref of a clock-only message from the IOD-set cache only when that cache was read with the same satellite list and less than 30 minutes before the clock (HAS SIS ICD 7.6.1); the corrections it applies are unchanged. New library functions `has_read_record()`, `has_write_bnc()` and `has_conv_bnc()`. **ABI change:** `has_t`, `has_mask_t` and `has_iodset_t` gain members, so a program that allocates `has_t` itself instead of calling `has_new()` must be rebuilt. New tests `utest_has_bnc` (golden text derived from the ICD fields of synthetic messages), `utest_has_bnc_data`, `has_bnc` and `has_bnc_write_error`, and `scripts/tests/check_has_bnc.py`.
- **Optional trace sink callback for embedding programs** ([#759](https://github.com/h-shiono/MRTKLIB/pull/759), part of [#326](https://github.com/h-shiono/MRTKLIB/issues/326)). `tracesink()` registers a callback once for a context's lifetime and `tracesinklevel()` sets its level atomically from any thread, independently of the trace file and its level (`mrtk_trace_level_t`, `MRTK_TRACE_SINK_MSGLEN`). `trace()` and `tracet()` format once and deliver to the file, the sink, or both; the sink receives messages without the `tracet()` time prefix, truncated to `MRTK_TRACE_SINK_MSGLEN - 1` bytes, after the trace file lock is released, while the file gets the full text. `traceopen()` and `traceclose()` synchronize with concurrent tracers and dump functions take the same file lock. `mrtk_ctx_t` gains a `trace_sink` member, so a program that allocates the structure itself instead of calling `mrtk_ctx_create()` must be rebuilt.
- **GLONASS in IGS-products float PPP is tested** ([#141](https://github.com/h-shiono/MRTKLIB/issues/141)). New test `igs_iflc_ppp_glo` (with `_check` and `_clk_check`) adds GLONASS L1/L2 C/A to the `igs_iflc_ppp` hour (ECJ02, u-blox F9P, CODE MGEX final products) through the overlay `conf/igs/rnx2rtkp_iflc_glonass.toml`: 20.1 satellites instead of 14.5, 3D 1σ 5.5 cm / 95% 7.9 cm instead of 7.5 / 11.5 cm, gates 0.15 m and a mean of at least 18 satellites. `compare_pos_abs.py` gains `--min-mean-ns` for that gate: a run that keeps only one GLONASS satellite meets the tolerance with 15.5. The test data moves from the committed `tests/data/igs/igs_iflc_testdata.tar.gz` to the new dataset `igs_iflc-v1`, whose antenna file adds the nine GLONASS satellites of `igs20_2417.atx`; without them GLONASS degraded the solution to 23.6 / 25.5 cm. The outputs of `igs_iflc_ppp` and `igs_iflc_ppp_gal` do not change. The configuration guide describes the two limits: the antenna file must hold the GLONASS satellites, and the receiver code inter-frequency bias is not estimated (COD MGEX has no satellite GLONASS OSB; on the F9P the iono-free code residuals grow about 0.8 m per frequency channel). In a forward-only run GLONASS makes the first 3 minutes worse and converges in 330 s instead of 450 s (horizontal within 30 cm and vertical within 50 cm, held 5 minutes). Estimating the bias is [#795](https://github.com/h-shiono/MRTKLIB/issues/795).
- **Warning for a satellite used without a satellite antenna entry** ([#797](https://github.com/h-shiono/MRTKLIB/issues/797)). A satellite that `satellite_atx` does not hold was used with a zero phase centre offset, and only a level 3 trace line of `mrtk post` said so. On the `igs_iflc_ppp_glo` hour an antenna file without the GLONASS satellites gives a 3D error (1σ) of 23.6 cm instead of 5.5 cm. `mrtk post` and `mrtk run` now name each such satellite once per process on standard error, when a solution first uses it, with `satellite_ephemeris` `precise` or `brdc+ssrcom`. Solutions do not change. ABI: `nav_t` has a new member `satant`. New tests `igs_iflc_satant_*`.
- **`peph2pos_ex()` tells how a precise orbit and clock were obtained** ([#818](https://github.com/h-shiono/MRTKLIB/issues/818)). `peph2pos()` returns success without a sign when it extrapolates, holds the last clock, interpolates across epochs that a product misses for all satellites, or takes the clock of the SP3 file. The new function gives the same values and a status for the orbit and for the clock (`PEPH_ORB_EXT`, `PEPH_ORB_GAP`, `PEPH_CLK_EXT`, `PEPH_CLK_GAP`, `PEPH_CLK_SP3`); `peph2pos()` and positioning are unchanged. `mrtk sim` uses it: between two records with missing epochs between them no satellite has a truth (arcs end and start with `no_orbit_clock`), where the truth was off by up to 0.14 m for a clock gap of 5 minutes and 5 mm for an orbit gap of 20 minutes, and it warns of the gap. Outside the products there is no truth either: the satellite tables have no rows there, and an observation whose transmit time is before the first record is not generated.
- **`mrtk run` warns when `signals` lists a code that SBF input never has** ([#653](https://github.com/h-shiono/MRTKLIB/issues/653)). With Septentrio SBF input the decoder keeps only the listed code of a band, so `J2X` (Septentrio outputs QZSS L2C as `J2L`) removed QZSS L2 from every epoch without a message. At each server start, `mrtk run` now names on standard error the listed code, the stream (rover, or the base in the relative and `vrs-rtk` modes) and the SBF codes of that band. Systems that are not enabled are not checked, and a code that SBF has but the receiver model does not track is not detected. The new `sbf_has_code()` tells whether the SBF decoder can output a code. Observations and solutions do not change.

### Changed

- **Faster internal matrix operations and LAMBDA ambiguity resolution** ([#817](https://github.com/h-shiono/MRTKLIB/pull/817)). In the non-LAPACK matrix backend (`src/core/mrtk_mat.c`), `matmul()` uses 4×4 register-blocked `NN`/`NT` kernels (with a transposed `A` buffer for `TN`/`TT` when `k >= 4`), `ludcmp_buf()` blocks 4 rows per column elimination, `matinv()` solves 4 columns at a time via `lubksb_x4()`, and `matmul()`/`matinv()`/`solve()`/`lsq()` use small stack scratch buffers for `n <= 32` with heap fallback above 32. `matmul()` in the internal backend now returns without writing `C` when `m <= 0`, matching the LAPACK implementation (previously it scaled `C` by `beta`). In `src/pos/mrtk_lambda.c`, `LD()` and `search()` use row-major transposed scratch matrices with unit-stride inner loops and stack buffers for `n <= 32` (and `m <= 8` in `lambda()`). Outputs are bit-identical when floating-point contraction is disabled (`-ffp-contract=off`); with default contraction enabled, `matmul("TN")` for `k >= 4` may use FMA in the internal backend. End-to-end `mrtk post` CPU time improves on the internal backend (e.g., 1.75–4.5× across MADOCA PPP-AR, CLAS VRS-RTK, and CLAS PPP-RTK); LAPACK/Accelerate builds are essentially unchanged end-to-end. Extended `utest_t_matrix` (`utest10`, `utest11`, including row-pivoting matrices with `n >= 5`) and `utest_t_lambda`.
- **`mrtk run` telnet commands share one server lifecycle** ([#789](https://github.com/h-shiono/MRTKLIB/pull/789), part of [#326](https://github.com/h-shiono/MRTKLIB/issues/326)). While one console starts, stops, or restarts the server, the others get `rtk server busy (starting)` or `(stopping)` for these commands and `rtk server busy` for `load` and for `set` on processing options; at other times `set` and `load` work as before and take effect at the next start or restart. The status displays reply `rtk server busy` only while the server itself is started or stopped, not during an overwrite confirmation or `misc-startcmd`/`misc-stopcmd`. Shutdown waits for that transition, and with a local console it stops the server before waiting for the console, so a console blocked on output or a `!command` no longer keeps the server running. Each console reads its own solutions and RTK/VRS messages, and geodetic heights keep the run's geoid after a stop. The `status` display shows the server thread ID without truncating it to `int`. At trace level 2, a stream open error at start no longer includes the stream path, which can carry credentials; level 3 keeps it.
- **IGS PPP-AR configurations use a code/phase ratio of 200** ([#621](https://github.com/h-shiono/MRTKLIB/issues/621)). `conf/igs/rnx2rtkp_igspppar.toml` and `conf/igs/rnx2rtkp_igspppar_gps.toml` set `code_phase_ratio_L1` and `code_phase_ratio_L2` to 200; they used the engine default of 100. On 196 station-days of 20 IGS stations (static, GPS+Galileo, 30 s) the median 3D RMS after two hours goes from 2.70 to 1.19 cm, better on 190 station-days and worse on 6. In kinematic mode 150 is the safer value. Engine defaults and all other configurations are unchanged. The configuration guide also describes that the GPS `C1C` satellite bias of a Bias-SINEX product may not fit the receiver type.
- **Claude Code harness: the shared hook covers the destructive git commands, and `.env` is ignored.** The permission rules of `.claude/settings.json` match a command by its first words, so `git -C <dir> reset --hard`, `sh -c 'git clean -fd'` and `... | xargs git branch -D` passed them. `guard_bash.py` now refuses `reset --hard`, a forced push (including `+<refspec>`), `branch -D`, `filter-branch`, `filter-repo`, `update-ref -d` and `clean` with `--force` behind those spellings as well, and a pull-request merge through `gh api` as it did for `gh pr merge`. Commands that throw away uncommitted work (`checkout -- <path>`, `checkout .`, `restore` without `--staged`, `--force` on `checkout` or `switch`, `stash drop` / `clear`, `worktree remove`) are refused as well, and become a question to the user with the `MRTK_GUARD_ASK=1` prefix. `.env` and `.env.*` are in `.gitignore`, and `settings.json` denies reading them at the repository root. The hook now reads every command the shell would run from the text, which also closes gaps in the rules it already had: a `ctest`, a `--no-verify` or a merge in the body of a loop or a conditional (`for t in ...; do ctest -R $t; done`), on a line continued with a backslash or inside `"$(...)"` was not seen, and neither was `gh pr -R <repo> merge`. It follows wrapper words (`env`, `sudo`, `timeout`, `xargs`, a shell with `-c`) and a program given by its path, takes a long option by any prefix (`--har`), does not read an option value as flags (`restore -sRELEASE`), and lets `--no-staged` or `--no-dry-run` take the harmless reading back. Behind a first word it does not know (`stdbuf`, `ssh host`, `exec -a name`) every word that names git, gh or a shell counts as a command, so a doubt stops the command; `echo git reset --hard` is stopped as well. A newline inside quotes no longer ends the command, so a commit message or a comment body that names one of these commands passes, and `ctest --show-only=json-v1` passes as the listing it is. The hook has the command text only: what runs behind `eval`, a variable, a git alias or a script is outside its reach. `python3 .claude/hooks/guard_bash.py --selftest` has a row for each of these commands and for the look-alikes that must pass.
- **Claude Code harness: a local list of terms that stay out of public text.** A checkout may hold `.claude/private-terms.local` (ignored by git), one regular expression a line. `.claude/hooks/guard_bash.py` then searches what a `git commit`, a `git push` or a `gh` command would publish: the message (also one reused from another commit or prepared by a merge), the added lines of the tracked files and of the index, the files a `git add` of the same line brings in, the commits the remote it goes to does not have, the names and tag messages that are pushed, and text given inline, in a here-document or in a file. A match stops the command, and with the prefix `MRTK_GUARD_ASK=1` the user is asked. The check lets a command pass in silence only when it has read all of what goes out. What it cannot read stops the command in the same way, with the reason: text from a pipe or a command substitution, a variable whose value is not on the line, a file that is missing, larger than it reads or written by another command of the same line, a directory or a loop value it cannot follow (behind a `cd` that may not run, behind the `done` of the loop), a push whose destination or refs it cannot resolve, a list that cannot be read, and a search that does not end in its time. A `gh` command that only reads is left alone. A clone without the file is not affected, and a worktree uses the list of the main checkout. A here-document is searched as the shell sends it: a line that ends with a backslash is joined to the next one, so a term cannot hide across the two. The self-test builds its own repositories with made-up terms (327 rows).
- **Claude Code harness: the shared hook covers the `gh` commands an edit does not take back.** `.claude/hooks/guard_bash.py` now stops `gh release create`, `edit` and `upload`, `gh issue close` and `delete`, `gh pr close`, and `gh project item-edit`, `item-archive` and `item-delete`, with the same requests through `gh api` (a `releases` endpoint, `state=closed`, the GraphQL mutations): with the prefix `MRTK_GUARD_ASK=1` the user is asked for that one command. Deleting a release and deleting or replacing one of its files (`gh release delete`, `delete-asset`, `upload --clobber`, `DELETE` on a `releases` endpoint) are refused with the prefix too: a published asset is never replaced. So is setting the label `gate-change`, the maintainer's sign-off on changed test gates, with `gh pr edit` / `gh issue edit`, at creation, through the REST endpoints, or through the GraphQL mutation that adds a label by its id. Replayed over the Bash commands of past sessions (about 19 600), the new rules stop 21, all of them a release, a project item edit or a close, and no other command. In a `gh api` request the value of an option is no longer read as the endpoint, which also ends a false stop of the merge rule (a comment whose text names `pulls/<n>/merge`). The self-test has 456 rows.
- **CI: one check, `build-and-test`, reports the build and test result on every pull request.** `build.yaml` skipped documentation-only pull requests with a path filter, and a workflow that a filter skips never reports, so its jobs could not be required checks: only `format` was required, and GitHub allowed a merge with failing tests. The workflow now starts on every pull request; a `changes` job decides from the changed files whether to build and test (the same file patterns as before), and `build-and-test` fails unless every build and test job passed, or all were skipped for a documentation-only change. Nothing changes for a contributor except the two extra entries in the list of checks.
- **The documentation site shows the MRTKLIB logo in the header and as the browser tab icon.** Both files are generated by `scripts/docs/gen_logo.py`; `docs/dev/logo.md` says how the projects built around MRTKLIB take a copy.

### Tests

- **The SouthPAN PVS tests gate the 95th percentile and the satellite count** ([#764](https://github.com/h-shiono/MRTKLIB/issues/764), [#462](https://github.com/h-shiono/MRTKLIB/issues/462)). `pvs_ppp_check`, `rtkrcv_pvs_check`, `pvs_alby_kin_check` and `pvs_alby_static_check` gated the mean error of the last 20 minutes, in which errors of both signs cancel: each of the three post-processing checks passed with GPS or Galileo missing, and `pvs_ppp_check` also with half of the clock correction. They now gate the 95th percentile of the horizontal and vertical error at twice the measured value, and the mean satellite count. `pvs_alic_kin_check` has no accuracy gate any more and checks the epoch and satellite count: its solution is about 1 m off because the PVS corrections of 2025-04 were about four times noisier than those of 2025-08 and later. The design document gives the comparison with CODE final products by date.
- **CI fails on a stack frame over 1 MiB in the library or the application.** Both are compiled with `-Wframe-larger-than=1048576`, and the warning gate of `build.yaml` adds `-Werror=frame-larger-than`, next to the warning classes it already holds at zero. The rule that the large types (`rtcm_t`, `has_t`, `clas_corr_t`) are never local variables was an instruction and a pitfall entry (P-10) until now. The largest frame today is 0.56 MiB (`mrtk bias`), the same within 4 % with Apple clang 21, LLVM clang 23 and GCC 16. Not covered: an `osb_t` (0.54 MiB), static arrays, and the unit tests.
- **CI refuses a pull request that brings a file of 1 MB or more into the history, and one that changes an existing test without a maintainer's sign-off.** A new job, `repo-checks`, compares the pull request with its base without building anything. `scripts/tools/check_blob_size.py` reads the commits of the pull request and reports every file content of 1 MB or more they bring, also one that a later commit deletes again (content the base already holds, moved or copied, is not counted, and the large files already tracked stay until someone changes them). `scripts/tools/gate_diff.py` reads the test list CMake generates for two configured trees and reports the tests whose command, pass / fail properties or labels differ, such as `--tolerance 0.15` → `--tolerance 0.05`, and the tests that were removed. The job fails on such a change until a maintainer sets the label `gate-change` on the pull request; added tests are listed and do not fail it. Replayed over the last 60 commits on `develop`, it asks for the label 9 times. Not seen: a default inside a comparison script, a threshold inside a C unit test, and a reference file that changes under an unchanged command. Both scripts have a `--selftest`, registered as `gate_diff_selftest` and `check_blob_size_selftest`.
- **CI runs the self-test of the Claude Code Bash guard.** The `format` job runs `python3 .claude/hooks/guard_bash.py --selftest`, with the Python of the job and again with Python 3.9, the `python3` of macOS. The hook lets every command pass when it raises, so a rule broken by an edit, or syntax that only a newer Python accepts, switched it off without a sign. The step is in `format` because `.claude/**` counts as documentation in `build.yaml`: behind that filter it would be skipped on the pull requests that change the hook.
- **Coverage job: atomic profile counters for the `mrtk run` console and server code** ([#822](https://github.com/h-shiono/MRTKLIB/issues/822)). The `coverage` job on `develop` failed once while every test passed: gcovr stopped with `NegativeHitsError` at `vt_stopped()` in `apps/rtkrcv/vt.c`, which the console threads and the main thread call at the same time. The cause is the one fixed for `mrtk_geoid.c` in v0.7.20: concurrent increments of plain gcov counters are lost, and GCC derives some counts as differences of others. In coverage builds `vt.c`, `rtkrcv.c`, `rcvcmd.c`, `rcvevent.c`, `mrtk_rtksvr.c` and `mrtk_stream.c` are now compiled with `-fprofile-update=atomic`. Measured with Apple clang, four threads calling `vt_stopped()` 8 million times in total: plain counters recorded about half of the calls, atomic counters all of them. No change to other builds.

### Fixed

- **Claude Code harness: a `<<` that starts no here-document no longer hides the rest of the command from the hook, and a here-document the hook cannot place stops the command.** `.claude/hooks/guard_bash.py` took every `<<` on a line for a here-document and skipped the following lines as its body. After a here-string (`cat <<< "x"`), a `<<` inside quotes (`python3 -c 'print(1 << n)'`), in arithmetic (`$((1 << n))`), in a parameter expansion (`${v:-a <<b}`) or in a comment, the lines that followed were read by no rule: a `git reset --hard`, a forced push or a bare `ctest` there passed. The same held after a here-document whose delimiter is not a plain name (`<<E-1`), and for a command continued with a backslash after the operator. The hook now follows quotes, command substitution, arithmetic, parameter expansion and comments to find the operators, and reads the delimiter as the shell does, over a backslash at the line end too. It also reads what the shell runs from a body: behind an unquoted delimiter a `$(...)` or a pair of backquotes in the body is a command (`cat <<EOF` with `$(git reset --hard)` in the text passed before), and it ends where the shell ends it, not at a `)` in a comment, in quotes or behind a pattern of `case`. The lines of a body are hidden from every rule, so none is taken out on a guess: a here-document without its closing line, with a `$` or a backquote in its delimiter, between backquotes, or with a closing line that only some shells see is refused, with or without `MRTK_GUARD_ASK=1`. An escaped backquote between backquotes is read as the command it nests, outside here-documents too. Inside double quotes the same rule holds for the end of a `$(...)`: one that is not there, and a quote inside a `${...}` that itself stands in double quotes (shells do not agree on what it quotes), stop the command. A reading that grows with the square of the input (thousands of continued lines) is cut off the same way, and the hook stops a command it has not finished reading after six seconds: the harness waits ten and lets a command pass when the hook has not answered. The search for listed terms shares that clock and ends a second earlier. One hundred and twenty-one self-test rows (577 in the table of commands, 904 with those of the term list), sixty-eight of which failed before. Of 7 488 generated commands with a here-document and 3 443 without one, each run in bash, zsh, dash and ksh with a stand-in for `git`, the hook lets none pass that a shell runs (2 172 and 26 before); over the Bash commands of past sessions (about 19 000) no decision changes.
- **SouthPAN PVS: the correction rates refer to the time of applicability `tD`** ([#764](https://github.com/h-shiono/MRTKLIB/issues/764)). The orbit and clock rates of MT32 were applied from the reception time of the message; Geoscience Australia's Ginan v4.1.4 applies them from `tD`, 27 s earlier in the median of 8 hours of its demo data. 7 % of the messages there have an orbit rate that is not zero, and the correction changes by 4.7 cm per component at most. The 95 % errors of the converged kinematic positions change by 8 mm at most, too little to show which of the two is right; while the filter converges, single epochs change by up to 27 cm. The 100 s validity still counts from the reception.
- **PPP keeps its ambiguities while only the corrections are missing** ([#764](https://github.com/h-shiono/MRTKLIB/issues/764)). A satellite without a valid correction or ephemeris was counted as a carrier outage, so after `out_count` epochs (default 5, that is 5 s at 1 Hz) its phase bias was reset although the receiver had tracked it all the time, and the filter converged again. The epoch is no longer counted when the carrier is tracked and only the satellite position is missing. In 7 hours of SouthPAN PVS data at four stations, one loss of 65 s of messages did this: with the change the 95 % errors of the kinematic solution over hours 2 to 7 go from 0.10–0.34 m to 0.06–0.14 m horizontally and from 0.12–0.58 m to 0.10–0.24 m vertically. The rule applies to every PPP service; in the BeiDou PPP-B2b hour of the test data the mean 3D error of the last 20 minutes goes from 0.31 m to 0.15 m. A slip that cannot be repaired in its own epoch, because the code is missing or because there are too few satellites for a single point position, now drops the phase bias; before, it was forgotten. With IGS products the second carrier of the iono-free pair can come from a higher slot, for example Galileo E5b on a receiver without E5a. A loss of lock on that carrier was not seen in any epoch; forward processing now sets the bias anew. New tests `pvs_alby_gap`, `pvs_alby_gap_slip`, `pvs_alby_gap_slip_spp`, `igs_iflc_slip_code`, `igs_iflc_slip_drop` and `igs_iflc_slip_skip`.
- **The GLONASS time offset of a RINEX 3.00 to 3.02 navigation file keeps its sign** ([#836](https://github.com/h-shiono/MRTKLIB/issues/836)). The `GLUT` line of the header holds τ_C up to RINEX 3.02 and -τ_C from 3.03 on. The writer switched the sign, but the reader took -τ_C for every version, so `mrtk convert -ot` wrote the opposite sign when it converted a file of an older version. Positioning does not use the value.
- **`mrtk convert`, `ssr2obs`, `dump` and `cssr2rtcm3` write their trace file** ([#827](https://github.com/h-shiono/MRTKLIB/issues/827)). The four subcommands accepted a trace level but did not create the runtime context, so nothing was written. With a trace level they now write `convbin.trace`, `ssr2obs.trace`, `dumpcssr.trace` and `cssr2rtcm3.trace` in the working directory, as `mrtk relay` does since #79. New tests `convert_trace`, `ssr2obs_trace`, `dump_trace`, `dump_has_bnc_trace` and `cssr2rtcm3_trace` check that the file is there and not empty.
- **Trace messages print the values they name** ([#748](https://github.com/h-shiono/MRTKLIB/issues/748)). In VRS-RTK without `l6_merge` the `ddres` line (level 2) printed an unset `dt[1]`, and the `readrnxobs` line (level 4) printed a pointer as the time system, so the trace files of two identical runs differed. The compiler now checks the format of every `trace()` and `tracet()` call, which showed more calls whose arguments did not match. Two of them, at level 2, read a string from an argument that is missing or not a string, which is undefined behaviour and can end the program: the port error of a UDP server stream (`udpsvr`), and the station list of the RINEX conversion. The others printed a wrong value or left one out: port of an NTRIP caster that cannot open, satellite of a JAVAD L2C/L5 CNAV preamble error, time of a MADOCA L6E alert, grid pitch error, GLONASS string error, file position and file handles of file streams. The CI warning gate has `-Werror=format`, so a mismatch fails the build. Solutions do not change.
- **An external BLAS/LAPACK links with CMake 3.15 to 3.17.** MRTKLIB linked `LAPACK::LAPACK`, which `FindLAPACK` defines only from CMake 3.18, so with an older CMake a configure that found LAPACK stopped at the generate step. The library now links a target of its own, `mrtklib::lapack`, with the libraries `FindLAPACK` found, on every CMake version from 3.15; from 3.18 on the link line is the same as before.
- **Galileo HAS relates orbit and clock corrections by Mask ID and IOD Set ID** ([#805](https://github.com/h-shiono/MRTKLIB/issues/805)). The decoder linked them through `ssr_t.iod[]` with the IOD Set ID only, but the broadcast restarts it at 0 under every new Mask ID (11 Mask ID changes in an hour of has-v2, 4 of them from set 0 to set 0), so a clock of the previous mask could pass the `iod[0] == iod[1]` gate against the orbit of the new one. `iod[]` now holds Mask ID × 32 + IOD Set ID (HAS SIS ICD 7.6.1: messages relate only when both coincide). A cached mask is also used only for 30 minutes after the message that last carried it: after that a Mask ID may roll over (ICD 7.6.1), and a body read against a mask that was redefined while its message was lost would be applied to other satellites. In has-v2 the Mask ID changes four times from set 0 to set 0; at each change the previous clocks are no longer paired with the new orbit, and the new orbit is applied with the first clock of its own mask, 7 s later. `has296_ppp` (1 h) changes from 20:08:24 on by at most 2 cm per epoch: horizontal 95 % 0.532 → 0.536 m, vertical 95 % 0.557 → 0.555 m, the last 5 minutes unchanged (0.154 / 0.273 m); `has_ppp` (15 min) is byte-identical. The 30-minute limit never applies in has-v2 (orbit messages carry the mask every 50 s and none is missing). **ABI change:** `has_mask_t` gains `t0`, so a program that allocates `has_t` itself instead of calling `has_new()` must be rebuilt. New cases K and L in `utest_has_mt1`.
- **PPP keeps its ambiguities with observations every 120 s or 300 s** ([#802](https://github.com/h-shiono/MRTKLIB/issues/802)). The geometry-free slip test flagged a slip when the geometry-free phase changed by more than `[slip_detection] threshold` since the previous value, whatever the time in between. At 120 s and 300 s the ionosphere alone moves it by more than the 0.05 m of `conf/igs`, so the ambiguities were reset at many epochs and PPP-AR lost its fix. When the current and the previous interval of a satellite are both longer than 30 s, a jump above the threshold is now a slip only if the rate of the previous interval does not explain it either; otherwise the test is that of upstream MADOCALIB. The rule can only withdraw detections and has no option. Measured on 98 station-days of 20 IGS stations (`conf/igs/rnx2rtkp_igspppar.toml`, kinematic, fixed stations), median 3D RMS after 02:00: 120 s 9.85 → 2.38 cm, 300 s 151.71 → 2.97 cm, with synthetic one-cycle slips 12.94 → 2.61 cm and 152.91 → 6.90 cm; static 120 s 1.30 → 0.88 cm and 300 s 4.35 → 0.99 cm; with `frequency = "l1+2+3"` at 120 s 17.79 → 4.41 cm; MADOCA PPP-AR (MIZU, 1 h, threshold 0.15 m) at 120 s 2D 95 % 4.5 → 2.4 cm; 30 s data are unchanged on 93 of 98 station-days (the other five by less than 0.01 cm). A few high-latitude station-days get worse (KIRU 2026/125 at 300 s, kinematic: 24.0 → 43.4 cm), and equal one-cycle slips on both bands, which change the geometry-free phase by only 5.4 cm, are found less often at 120 s (61 → 44 %). Gaps in data at 30 s or faster are not covered. The RTK, PPP-RTK and VRS-RTK engines keep the fixed test. **ABI change:** `ssat_t` gains `gft` and `gfr`, so a program that allocates `rtk_t` or `ssat_t` itself must be rebuilt. New tests `utest_t_ppp_gfslip` and `igs_pppar_ge_ti120` (3034 at 120 s with a steady ionospheric change; before: Q=1 0 %, 95 % 3D 2.16 m), and `scripts/tests/shift_rinex_obs.py` gains `--iono-rate` and accepts several systems in `--sys`. The configuration guide no longer says that a code/phase ratio above 100 makes 120 s data worse: with this fix 200 is 0.06 cm better than 100 in the median (69 station-days better, 29 worse).
- **A `satellite_ephemeris` that contradicts `correction` is an error** ([#172](https://github.com/h-shiono/MRTKLIB/issues/172)). Only `igs-rts`, `gal-has`, `bds-b2b` and `southpan-pvs` were checked. Other contradictory pairs ran, and most gave no solution or a wrong one: CLAS `ppp-rtk` with `brdc` reports 95 % fixed epochs on the 2019/239 test hour with a horizontal error of 2.7 m (95 %), against 4.5 cm with `brdc+ssrapc`. `mrtk post` and `mrtk run` now refuse such a pair and name both values and the accepted ones. `igs` takes `precise`; `igs-rts` and `qzs-madoca` take `brdc+ssrapc` or `brdc+ssrcom`; `gal-has`, `bds-b2b`, `southpan-pvs` and `qzs-clas` with `ppp-rtk` take `brdc+ssrapc` only, because their orbits refer to the antenna phase centre ([#837](https://github.com/h-shiono/MRTKLIB/issues/837)); `qzs-clas` takes `brdc` or `precise` with `vrs-rtk`; `none` takes any. `ppp-rtk` and `vrs-rtk` are checked also when `correction` is omitted, because the mode alone implies `qzs-clas`; a PPP mode without `correction` is not checked. **A configuration with `mode = "ppp-rtk"`, or one that sets `correction` to a PPP source, now fails when it leaves `satellite_ephemeris` out, because the default is `brdc`: add the key. `correction = "igs"` with `brdc+ssrapc` or `brdc+ssrcom` did work when an RTCM-SSR file or stream was given, and is now refused too: use `correction = "igs-rts"`. `gal-has`, `bds-b2b` and CLAS `ppp-rtk` with `brdc+ssrcom` are refused as well: change it to `brdc+ssrapc`, which gives the same solution unless a `satellite_atx` file is loaded; with one, `brdc+ssrcom` counted the satellite antenna offset twice (CLAS: 69 cm instead of 4.5 cm, 95 %, still reported as fixed).** All bundled configurations pass, and a new unit test loads each of them.
- **`mrtk post` exits with an error when a session cannot run** ([#646](https://github.com/h-shiono/MRTKLIB/issues/646)). With no observation data, no navigation data, an output file that cannot be opened, or no position of the base station (of the rover in the fixed modes), `mrtk post` printed the error and exited 0, so a script or a test could not tell that nothing was written. `postpos()` now returns −1 in these cases (exit status 255), also for a start time after the end time; when a run has several sessions, the other sessions still run and the error is returned at the end. `mrtk ssr2osr` calls `postpos()` and changes in the same way. **Behaviour change:** a script that ran `mrtk post` on missing input and went on because of the exit status 0 now sees the failure. New tests `post_no_obs_exit`, `post_no_nav_exit` and `utest_t_postpos_status` (a failed session before and after a good one, for processing units, rovers and base stations); the inputs of `has_ppp` are a fixture, so the test runs its conversion steps when it is selected alone.
- **`mrtk run` reclaims the console slot of a telnet client that disconnects without `exit`** ([#772](https://github.com/h-shiono/MRTKLIB/pull/772)). The slot stayed taken, so after 31 such disconnects every new connection to `-p` was refused. The new `rtkrcv_console_slots` test drops 40 console sessions without `exit` and requires a prompt on each. The console state the console thread and the main thread share is now a C11 atomic, and `apps/rtkrcv/rtkrcv.c` compiles with `-std=c11` instead of the global `-ansi`.
- **`mrtk run` closes a console connection it fails to open**. A telnet client that reset the connection before `mrtk run` accepted it made the telnet option negotiation fail, and the socket was never closed: each such connection cost a file descriptor until `accept()` failed and no console could connect. `con_open()` now takes a console opened by `vt_open()`, and its callers clean up on failure: `accept_sock()` closes the socket when `vt_open()` fails and closes the console when `con_open()` fails, as the local console does. Before, a console whose thread could not be started was not closed either. The new `rtkrcv_console_reset` test runs `mrtk run` with an open-file limit of 32, resets 80 connections and requires a prompt afterwards.
- **`mrtk run` with a local console exits on SIGTERM, SIGINT or SIGUSR2 while the console waits for input.** The shutdown joins the console thread, which kept waiting at the command prompt, at a `set` value prompt, at an overwrite confirmation or in a repeating display such as `status 1`, so `mrtk run` did not exit until someone typed on the console. Closing a console now sets a stop request that ends these waits at the console's next input check (about 1 ms at a prompt, at most one refresh cycle in a repeating display); an unanswered overwrite confirmation counts as "no". The new `rtkrcv_console_stop` test sends SIGTERM in each of these four waits. `apps/rtkrcv/vt.c` compiles with `-std=c11` as well.
- **`mrtk run` exits while a console is busy, and releases its memory at exit** ([#792](https://github.com/h-shiono/MRTKLIB/issues/792), [#715](https://github.com/h-shiono/MRTKLIB/issues/715)). A local console kept `mrtk run` from exiting while its terminal was not read, while a `!command` ran, and between two refreshes of a repeating display (up to 60 s with `status 60`). Remote consoles (`-p`) were not waited for: a `!command` started there stayed behind as an orphan process, and the server, the trace and the contexts were left allocated because the console threads could still read them. Console output no longer blocks in `write()`, output a terminal has not read is dropped at exit, every wait of a console sees the stop request, and the exit joins all consoles and then releases everything (64.7 MB still allocated at exit → 0.1 MB, no streams, macOS). **Behaviour change:** break (ctrl-C) ends a `!command` at once, also one that prints nothing, and so does the exit of `mrtk run`: the command and the processes it started get `SIGTERM`, and `SIGKILL` after 2 s, and the exit also ends what a finished `!command` left in the background (it kept the port of `-p` in use); the command's standard input is empty instead of the terminal. A client that disconnects does not end its command, as before: the next output is dropped and output after that fails. `rtkrcv_console_stop` now covers ten console states on the default terminal, on a `-d` device and on a remote console and does not read the console after SIGTERM; `utest_vt_stop` tests the output to a client that does not read.
- **`mrtk run` console `navidata` shows each GLONASS satellite's own health flag** ([#774](https://github.com/h-shiono/MRTKLIB/pull/774)). The `SVH` column of a GLONASS row was read from the ephemeris of the next slot, and for slot 27 from beyond the end of the copied ephemeris array. The `OK` column already used the satellite's own flag.
- **The real-time server starts and stops in one step and frees what a failed start allocated** ([#739](https://github.com/h-shiono/MRTKLIB/pull/739), part of [#326](https://github.com/h-shiono/MRTKLIB/issues/326)). `rtksvrstart()` returned success before the server thread had set `state` and allocated its observation buffer, so a second `rtksvrstart()` right after the first could succeed and an immediate `rtksvrstop()` could hang; when that allocation failed, the thread ended silently after the start had reported success, with the streams left open. The buffer is now allocated in `rtksvrstart()`, `state` and the thread handle are set under `rtksvrlock()` with the thread start, and every failure path (allocation, `init_raw()`, `init_rtcm()`, `stropen()`, `pthread_create()`) releases what was allocated before it. `rtksvrstop()` on a stopped server does nothing instead of joining a thread that does not exist or was already joined, and a `buffsize` below 4096 allocates the 4096 bytes the server uses instead of the smaller size given. **ABI change:** `rtksvr_t` gains `obsdata`, so a program that allocates `rtksvr_t` itself instead of calling `rtksvrnew()` must be rebuilt. New tests `utest_rtksvr_lifecycle_*` (six cases).
- **An NTRIP server stream sends its password when no user name is given** ([#771](https://github.com/h-shiono/MRTKLIB/pull/771)). A caster takes the mountpoint password of an NTRIP server with an empty user name, as in `ntrips://:<password>@host:port/mnt`. For NTRIP 2.0 the request carried the `Authorization: Basic` header only when a user name was set, so this path sent no credentials and the caster answered 401; NTRIP 1.0 (`?ver=1`) was not affected. The header is now sent when a user name or a password is set, with an empty user name encoded as `:<password>`. Client requests without credentials are unchanged.
- **The output of a `!command` on the `mrtk run` console is shown as it is** ([#793](https://github.com/h-shiono/MRTKLIB/issues/793)). Each line of the output was passed to `vt_printf()` as the format string, so a `%` in it was read as a conversion: the text was garbled, values from the stack were printed (the console password among them), and a line such as `%5000d` overflowed the 4097-byte buffer and ended `mrtk run`. The line is now written without formatting, `vt_printf()` cuts a longer result at its buffer, and the compiler checks the format of every `vt_printf()` call. `rtkrcv_console` covers the command output and the new `utest_vt` the buffer limit.
- **`status` of `mrtk run` lists every counted RTCM message type without overrunning a buffer**. The `# of rtcmN messages` line was built in a 1024-byte stack buffer, which an input stream with about a hundred RTCM 3 message types overran, and then formatted again into the 4097-byte buffer of `vt_printf()`. The counts are now written to the console one by one. The new `rtkrcv_status_rtcm` test feeds 123 message types and requires all of them in the line.
- **Bias-SINEX reports stations dropped by the full station table** ([#765](https://github.com/h-shiono/MRTKLIB/pull/765)). `readbsnx()` still stores the first 255 stations and now prints how many further stations were discarded. Stored biases and the exit status are unchanged.
- **Level-2 trace messages no longer log credentials, request text or shell commands** ([#759](https://github.com/h-shiono/MRTKLIB/pull/759), part of [#326](https://github.com/h-shiono/MRTKLIB/issues/326)). `openntripc()` reports the port instead of the stream path; `rsp_ntripc()` (rejected mountpoint and protocol errors) and `ftpthread()` (`execcmd error` and `file uncompact error`) log fixed text or safe fields at level 2 (`openntripc()`, `execcmd()`, `rtk_uncompress()` and `rsp_ntripc()` already log the details at levels 3 and 5). `startsvr()` and `stopsvr()` in `mrtk run` log only the return value at level 2 and move the configured start / stop shell commands to level 3. `docs/dev/pitfalls-public.md` P-03 states this log-hygiene guideline for new trace calls.
- **`mrtk post -sys` replaces the systems of the configuration file** ([#522](https://github.com/h-shiono/MRTKLIB/issues/522)). The option OR-ed its letters into the `[positioning] systems` loaded with `-k`, so it could add systems but never narrow them: `-k conf/benchmark/single.toml -sys J` ran with all four systems of the file. The letters are now collected and, when the option is given, replace the configured set; a repeated `-sys` still accumulates, and without `-k` nothing changes. An unknown letter (`-sys X`) or letters without a comma (`-sys GE`, which meant GPS alone) are an error instead of being ignored. The other `mrtk post` options were checked and already assign after the file is loaded. **Behaviour change:** a script that passes `-sys` together with `-k` now gets only the listed systems. New test `post_sys_override`.
- **`mrtk run` shutdown signal handler no longer calls `trace()`** ([#759](https://github.com/h-shiono/MRTKLIB/pull/759)). `sigshut()` previously called `trace()`, which is not async-signal-safe and would deadlock if the signal arrived while the interrupted thread held the trace file lock.
- **The IGS-products configs apply the receiver antenna model** ([#619](https://github.com/h-shiono/MRTKLIB/issues/619)). `conf/igs/rnx2rtkp_ppp.toml`, `rnx2rtkp_igspppar.toml`, `rnx2rtkp_igspppar_gps.toml`, `rnx2rtkp_igspppar_gps_recvbias.toml`, `rnx2rtkp_igspppar_gps_unbias.toml` and `rnx2rtkp_igsrts.toml` set `receiver_antenna = true` but no `[antenna.rover] type`, so no receiver PCO/PCV was applied, without a message. They now set `type = "*"` (antenna type and delta from the RINEX header); the comment there lists what `"*"` does when the radome has no calibration or the header has no antenna name. The GEONET 3034 tests set `TRM159900.00    NONE` through a test overlay (the header names `GSI6`, which has no IGS calibration). Measured on 3034, 2026-01-21 00:00–02:00, before → after: `igs_ppp` (float) Up RMS 7.70 → 0.33 cm, 3D 95% 8.25 → 0.76 cm; `igs_pppar_ge` Up RMS 5.53 → 4.23 cm, 3D 95% 9.15 → 8.84 cm, fix rate 100 %; `igs_pppar_gps` fixed-epoch Up +8 to +9 cm → +1 to +2 cm, fix rate 73.5 → 75.8 %. Test gates: `igs_ppp_check` tolerance 0.15 → 0.05 m, so that it fails without the antenna model; the three GPS-only PPP-AR checks skip 60 instead of 30 epochs (min epochs 200 → 170), because with 6 satellites the float Up before the first narrow-lane fix is about −19 cm, which the missing +9 cm antenna offset had half cancelled (3D 95% at skip 30: 11.5 → 20.0 cm; at skip 60: 10.4 → 10.0 cm).
- **PPP: `$CLK` of the solution status file holds the receiver clock of every system** ([#520](https://github.com/h-shiono/MRTKLIB/issues/520)). The record of `mrtk post -y 1` / `-y 2` and of the `stat` output of `mrtk run` held the GPS and GLONASS clock states only, so a run without GPS (for example `systems = ["Galileo"]`) reported an unobserved state: 0 with the initial standard deviation of 200 ns. In the PPP modes (`ppp-kinematic`, `ppp-static`, `ppp-fixed`) it is now `$CLK,week,tow,stat,rcv,` followed by the seven receiver clocks (GPS, GLONASS, Galileo, BDS-3, NavIC, QZSS, BDS-2; ns, each the estimated state and not an offset to GPS) and then their seven standard deviations; a system with no satellite in the solution is 0 in both. **Format change:** the GPS and GLONASS clocks keep their columns (6 and 7), the standard deviations move from columns 8–9 to 13–19, and a GPS or GLONASS state that is not observed is now 0. `$CLK` of the RTK, VRS-RTK and SSR2OSR modes is unchanged (PPP-RTK writes none), and no positioning output changes. New script `scripts/tests/check_stat_clk.py`, new tests `stat_clk_checker_selftest`, `igs_iflc_ppp_gal_clk_check` and `has296_ppp_clk_check`.
- **IGS PPP keeps a system whose receiver inter-system bias exceeds the innovation gate** ([#521](https://github.com/h-shiono/MRTKLIB/issues/521)). With precise ephemerides, `udclk_ppp()` initialized every receiver clock state from the SPP GPS clock alone and dropped the SPP inter-system terms. When the receiver bias between GPS and another system was larger than `[rejection] innovation` (30 m in `conf/igs/`), the prefit gate rejected every satellite of that system in every epoch. The inter-system term is now added, as the broadcast / SSR branch and the no-GPS case ([#476](https://github.com/h-shiono/MRTKLIB/issues/476)) already did. This departs from every upstream (RTKLIB, demo5, MALIB, MADOCALIB, CLASLIB keep the GPS clock alone), so an upstream sync must not bring the branch back. Below the gate only the 60 m clock prior changes: on the IGS regressions (receiver biases up to 9 m) GPS-only and Galileo-only runs are byte-identical, and multi-GNSS runs move by at most 0.7 cm with the same quality flags and satellite counts. Fujisawa 3034 with 50 m added to every Galileo code and phase: PPP-AR fixed epochs 42 → 100 % after 30 epochs, 3D 95 % 28.7 → 8.8 cm, float PPP 3D 1σ 4.3 → 0.53 cm, the same as without the shift. New `igs_pppar_ge_isb` with `_check`, and `scripts/tests/shift_rinex_obs.py` with `shift_rinex_obs_selftest`.
- **A damaged Bias-SINEX is reported by the reader** ([#767](https://github.com/h-shiono/MRTKLIB/pull/767)). `readbsnx()` skips a record with a bad date, a non-numeric or non-finite value, or an unknown satellite, and prints why. A missing header or an unclosed block rejects the file. A file that cannot be opened leaves the previous biases in place, so a date keyword with no file for that day does not stop processing. `mrtk post` does not change its exit status for this; a second `postpos()` in the same process reads the bias file again.
- **`.gz` input is read with zlib** ([#768](https://github.com/h-shiono/MRTKLIB/pull/768)). `rtk_uncompress()` inflates `.gz` in process. When the input directory is read-only (the browser `workerfs` mount of `/in`), the inflated file is written in the working directory. `.Z`, `.zip`, tar and Hatanaka still use external commands. Release builds link zlib statically so `mrtk` still needs only glibc at run time.
- **FTP/HTTP stream: passwordless `user@host/file` paths no longer crash `stropen()`** (refs [#152](https://github.com/h-shiono/MRTKLIB/issues/152)). `decodeftppath()` had a stray `*q = '\0'` after the `if ((q = strchr(buff, ':')))` block, so any `STR_FTP` or `STR_HTTP` path with `@` and no preceding `:` dereferenced a `NULL` pointer and exited with `SIGSEGV`. Removing the redundant write leaves the password empty and copies the username and host as intended (new `utest_stream_ftp_path`).
- **IGS PPP-AR takes the Bias-SINEX OSB of another code of the same signal.** `corr_meas()` looked up the satellite OSB under the observed code only. A product gives one tracking mode per signal (GFZ MGEX: Galileo `C1X` / `L1X`, `C5X` / `L5X`; the COD test product gives both), so with a receiver that logs another mode (`C1C` / `C5Q` for Septentrio and Leica, `C1X` for Trimble) Galileo had no phase bias and never fixed, with no message. The new `osb_sel_code()` takes the observed code (the code the signal-plan resolver selected for the slot), then the combined code, then a component code of the same signal (`has_sel_biascode()`, as the HAS path since #473); each fallback prints `warning : Bias-SINEX has no <phase|code> bias <code> for <sat>, the bias of <code> is used` once per satellite, code and bias type (and trace level 2). Phase biases of one signal are equal in the COD MGEX products that give both modes; code biases are not (C1C − C1X, C5Q − C5X up to 0.46 ns = 0.14 m per Galileo satellite), so the code fallback is an approximation. The receiver OSB lookup is unchanged. Remeasured on develop (`cfd10c6`), public IGS data 2026/300, GFZ MGEX rapid, Galileo-only PPP-AR, 00:00–06:00: BRUX00BEL Q=1 0 → 492 of 720 epochs, WTZR00DEU 0 → 405 of 720. 3034 with a Bias-SINEX reduced to the Galileo C / Q codes: new `igs_pppar_ge_cqbias` with `_check` and `_warning`.
- **RINEX 4 navigation files: BeiDou D1/D2 records with unpadded headers and the STO fields** ([#488](https://github.com/h-shiono/MRTKLIB/issues/488)). A header line without trailing spaces (`> EPH C26 D1`, as Septentrio `sbf2rin` writes it) was not recognised, so every D1/D2 record of the file was skipped. The system time offset records were read one field off: the transmission time went into A0 and A0 into A1, with Tot and the week left at 0, and `GLGP` overwrote tau_C. Tot and the week now come from the reference epoch of the record, tau_C has the sign the RINEX 3 header reader gives it, and tau_GPS is negated because RINEX 4 gives -tau_GPS. New test in `t_rinex4`.
- **GLONASS navigation records of RINEX 3.05 and later give the L1/L2 group delay** ([#502](https://github.com/h-shiono/MRTKLIB/issues/502), [#854](https://github.com/h-shiono/MRTKLIB/pull/854)). The reader took the status flags, the accuracy index and the extended health flags from BROADCAST ORBIT-4 but not the group delay, so `dtaun` stayed 0 for an ephemeris read from RINEX, while the raw-receiver and RTCM paths set it, and single point positioning with GLONASS G1 used no group delay correction. When the record has all 19 values, the signed delay is now read; a missing ORBIT-4 line or a value out of range (the rounded "unknown" marker of R17 in the DLR product) leaves it at 0, and the short records of [#482](https://github.com/h-shiono/MRTKLIB/issues/482) still read. Measured by the contributor on 11 GeoNet and NOAA CORS stations, 2026-03-09, 30 s, single point: GPS + GLONASS L1 3D RMS 3.247 → 3.072 m; GLONASS G1 alone 22.94 → 12.43 m (7.13 → 6.06 m over the epochs with five satellites or more). GPS-only and dual-frequency ionosphere-free outputs are byte-identical. New cases in `t_rinex_glo305`.
- **`mrtk post` reads the SouthPAN L5 messages and the one-digit message types of an EMS file** ([#764](https://github.com/h-shiono/MRTKLIB/issues/764)). The reader of `.ems` files (EGNOS Message Server form, also the form of the SouthPAN logs Ginan uses) did not pass the message type on, so every L5 message was taken as L1 and `correction = "southpan-pvs"` gave no solution; the band now follows from the type, as in a `.sbs` file. It also expected a one-digit type without padding: in a file that pads it to two columns the messages of types 0 to 9 were read half a byte off, 2363 of 3600 in an hour of SouthPAN L1 messages. Both forms are read now. In 15 minutes of four stations in Australia and New Zealand an `.ems` file gives the same solution as the same messages in a `.sbs` file.

## [v0.7.20] - 2026-12-07

**Signal plan per engine, mechanical defect survey and prebuilt binaries.** The observation slot layout and the ephemeris selection are per solver instead of process-global, and every positioning engine (SPP, PPP / PPP-AR, CLAS PPP-RTK / OSR, RTK, VRS-RTK) reads observations through the signal-plan resolver, byte-identical on the deterministic build ([#598](https://github.com/h-shiono/MRTKLIB/issues/598), [#600](https://github.com/h-shiono/MRTKLIB/issues/600), [#469](https://github.com/h-shiono/MRTKLIB/issues/469)). A mechanical defect survey ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)) added ASan + UBSan on every test including the real-time replays, 23 fuzz harnesses for the wire decoders, stricter compiler warnings, a comparison of the engine function copies and an audit of the test gates; it fixed out-of-bounds accesses and endless loops on damaged input in most decoders and ported missing filter fixes to VRS-RTK. Positioning fixes: RTK uses Galileo with `ionosphere = "dual-freq"` ([#676](https://github.com/h-shiono/MRTKLIB/issues/676)), dynamic RTK keeps its motion states with a zero velocity (GICI 5.2 score 0 → 73.3 %, [#645](https://github.com/h-shiono/MRTKLIB/issues/645)), CLAS no longer outputs a Single solution at the Earth's centre ([#717](https://github.com/h-shiono/MRTKLIB/issues/717)). Memory: `mrtk run` about 48 MiB less resident, the CLAS correction bank 106 → 34 MiB per channel, the L6D ionosphere struct 124.7 MiB → 9 KiB plus 0.49 MiB per region ([#698](https://github.com/h-shiono/MRTKLIB/issues/698), [#329](https://github.com/h-shiono/MRTKLIB/issues/329), [#331](https://github.com/h-shiono/MRTKLIB/issues/331)). Quectel LG290P input (`format = "qgc"`, [#571](https://github.com/h-shiono/MRTKLIB/issues/571)). Every GitHub Release now carries `mrtk` for Linux x86_64 and aarch64 ([#708](https://github.com/h-shiono/MRTKLIB/issues/708)) and an experimental WebAssembly build that runs `mrtk post` in a browser ([#709](https://github.com/h-shiono/MRTKLIB/issues/709)). Five contributions by @hal1278, one by @thetengda and one by @badaboom. New dataset `lg290p-v1`. `nav_t`, `prcopt_t`, `raw_t`, `rtk_t` and `pppiono_t` change layout, and declarations without an implementation are removed (ABI / API change). The regression suite is 391 / 391.

### Added

- **Experimental WebAssembly build for the browser, attached to each GitHub Release** ([#709](https://github.com/h-shiono/MRTKLIB/issues/709), part of [#114](https://github.com/h-shiono/MRTKLIB/issues/114)). `mrtk-<version>-wasm.tar.gz` holds `mrtk` compiled with Emscripten (`mrtk.js`, `mrtk.wasm`), an example Web Worker and a minimal example page: `mrtk post` runs in a browser tab, without installation, and the data stays on the computer. The new preset `wasm` (`emcmake cmake --preset wasm`) builds it with the internal LU solver and no source change, together with a Node build of `mrtk` and of the unit tests, so the test suite runs on WebAssembly; the two builds share one `.wasm`, and the new workflow `release-wasm.yaml` (Emscripten 7.0.2, pinned) checks that before it runs the suite and attaches the archive. Measured against the native build without LAPACK (MADOCA-PPP PPP / PPP-AR / PPP-AR + L6D iono, CLAS PPP-RTK one and two channels, one hour each): solution status identical epoch by epoch, positions within about 1 mm, the same run time; about 2× (CLAS) to 9× (PPP-AR) slower than the native binary with LAPACK. Not supported: compressed input, `run` / `relay` / `cssr2rtcm3`; a full day of 1 Hz data does not fit above about 48 satellites. Usage and limits: `docs/getting-started/browser.md`.

- **Quectel LG290P input, `format = "qgc"`** ([#571](https://github.com/h-shiono/MRTKLIB/issues/571)). The LG290P (03) has no raw observation message of its own: observations and ephemerides come as RTCM3, and the correction service frames as Quectel QGC binary messages, mixed with NMEA on one port. The `qgc` format reads that stream as one input: RTCM3 frames are decoded and handed on as for any receiver, NMEA is skipped, and the QGC frames are decoded:
  - QZSS L6 frames (QGC-RAW-QZSSL6) that passed Reed-Solomon are routed by their L6 header like the UBX / SBF L6 messages (MADOCA-PPP, QZNMA, CLAS); frames the receiver flags as failed are dropped.
  - PPP-B2b messages (QGC-RAW-PPPB2B) go to the PPP-B2b decoder. The receiver sends no B-CNAV1 ephemeris (RTCM 1042 only), so the BeiDou corrections cannot be matched and the LG290P alone gives no PPP-B2b solution.
  - Galileo HAS (QGC-RAW-HASE6) arrives as the message the receiver has already Reed-Solomon decoded; the new `has_input_msg()` decodes it without the page collection.
  - None of the raw messages carries a time: NAV-TIME (0x08 0x21) gives the frame times and the RTCM3 MSM week, so enable it on the receiver. The L6 frame-gap check needs NAV-TIME every second or faster; at a slower rate the L6 frames go untagged and the check is off.

  `mrtk run` (`format = "qgc"`), `mrtk convert -r qgc` (RINEX OBS / NAV from the RTCM3 part) and `mrtk l6extract -r qgc` (`.l6d` / `.l6e` and `.b2b`; HAS is not written, the `.has` records hold encoded pages) read it. On an LG290P03 with firmware `LG290P03AANR02A02S` the L6 channels carried L6E only (no CLAS). On a 6-hour static capture MADOCA-PPP float reached 2.6 cm / 10 cm and Galileo HAS float 17 cm / 21 cm (horizontal / vertical, 95 %, after 1 hour). Two replay tests (`rtkrcv_lg290p_madoca`, `rtkrcv_lg290p_has`) run on the new dataset `lg290p-v1`. Receiver setup and usage: `docs/hardware/lg290p.md`; real-time MADOCA-PPP float configuration `conf/madocalib/rtkrcv_lg290p_madoca.toml`.

- **Prebuilt Linux binaries on every GitHub Release** ([#708](https://github.com/h-shiono/MRTKLIB/issues/708), first step of [#114](https://github.com/h-shiono/MRTKLIB/issues/114)). Publishing a Release starts the new workflow `.github/workflows/release.yaml`, which attaches `mrtk-vX.Y.Z-linux-x86_64.tar.gz`, `mrtk-vX.Y.Z-linux-aarch64.tar.gz` and `SHA256SUMS`; the release procedure itself is unchanged. Each archive holds `mrtk`, `conf/`, `LICENSE`, `THIRD_PARTY_NOTICES.txt` and a short `README.txt`. The binaries are built on native runners inside manylinux_2_28 and run on glibc 2.28 or later (Debian 10, Ubuntu 20.04, RHEL 8, Raspberry Pi OS Bullseye and later; on Windows under WSL2, on a Raspberry Pi with a 64-bit OS); they need no library besides glibc. OpenBLAS 0.3.29 is linked statically as the matrix backend: built with run-time kernel selection (`DYNAMIC_ARCH`), so the binary is not tuned to the CI machine, and single-threaded, so results do not depend on the thread count and `MRTK_DETERMINISTIC_BLAS` is not needed. The internal LU solver would have given a binary without any dependency, but it is too slow for real time on a small ARM board: on the GitHub x86_64 runner (ctest `-j4`), `madocalib_pppar` takes 18.1 s with the internal LU solver (`build.yaml`) and 2.8 s with this build, `claslib_ppp_rtk` 67 vs 40 s, `claslib_vrs_rtk` 111 vs 52 s; the aarch64 build: 2.8, 31 and 40 s. An archive is attached only after `ctest -LE realtime` passed on that same build (335 of 335 on both architectures, first run of the suite with OpenBLAS on aarch64, no tolerance changed). The job also fails if the binary needs a symbol newer than `GLIBC_2.28` or any shared library other than libc / libm / libpthread / librt / libdl. On a Raspberry Pi Zero 2 W (Cortex-A53, 512 MB) the aarch64 binary ran CLAS PPP-RTK in real time (`mrtk run`, two L6 channels merged, replayed at 2×: 3594 of 3600 epochs, fix 99.05 %, 74 MiB, about 14 % of one core at 1×) and the post-processing test cases within their tolerances (at most 98 MiB, 0.14 s per 1 Hz epoch). New `release` CMake preset: the compile flags of the default preset with OpenBLAS linked statically; the archive's binary is stripped. Install instructions: `docs/getting-started/install.md`. macOS, native Windows ([#636](https://github.com/h-shiono/MRTKLIB/issues/636)) and 32-bit ARM are not built.

### Changed

- **Declarations without an implementation removed from `mrtk_const.h`** ([#722](https://github.com/h-shiono/MRTKLIB/issues/722)). The header declared 14 RTKLIB functions that MRTKLIB never implemented, so a program calling one compiled and failed at link time: datum (`loaddatump`, `tokyo2jgd`, `jgd2tokyo`), NORAD TLE (`tle_read`, `tle_name_read`, `tle_pos`), KML / GPX (`convkml`, `convgpx`), downloader (`dl_readurls`, `dl_readstas`, `dl_exec`, `dl_test`) and GIS (`gis_read`, `gis_free`). They are removed with the types and constants only they used: `tled_t`, `tle_t`, `url_t`, `gis_pnt_t`, `gis_poly_t`, `gis_polygon_t`, `gisd_t`, `gis_t`, `DLOPT_FORCE` / `DLOPT_KEEPCMP` / `DLOPT_HOLDERR` / `DLOPT_HOLDLST` and `MAXGISLAYER` (`mrtk_foundation.h`). Nothing in the library, the applications or the tests used them, and no struct of the library held one of the types, so no layout changes. Code that names one of the types or constants no longer compiles. `convrnx()`, which is implemented, stays and gets its documentation comment.

- **`mrtk run` no longer writes the zeroed server block at startup: about 48 MiB less resident memory** ([#698](https://github.com/h-shiono/MRTKLIB/issues/698), part of [#590](https://github.com/h-shiono/MRTKLIB/issues/590)). `rtksvrinit()` cleared the navigation data and the three receiver and RTCM control blocks of `rtksvr_t` (about 51 MB) right after `calloc()` had returned them zeroed, which made every page resident, used or not. The new `rtksvrnew()` allocates the server and initializes it without writing that block; `mrtk run` uses it. `rtksvrinit()` stays for a server in memory of any content and now clears the whole struct first, so the members it never set (`sstat`, `sbsmsg`, the observation counts) no longer depend on the caller. Peak resident memory of `mrtk run` file replays (macOS arm64): MADOCA-PPP 87 → 39 MiB, Galileo HAS 71 → 23 MiB, CLAS one channel 214 → 166 MiB, CLAS two channels 322 → 275 MiB. `mrtk post` does not use the server and is unchanged. No positioning change.

- **`pppiono_t` allocates a MADOCA-PPP L6D region when it is decoded: 124.7 MiB → 9 KiB plus 0.49 MiB per region** ([#331](https://github.com/h-shiono/MRTKLIB/issues/331)). The struct held all 256 regions by value and was allocated whenever the L6D ionospheric corrections were on, although a run decodes a few of them (5 in the MADOCALIB sample data). `re[]` now holds pointers: the new `pppiono_set_region()` allocates a region the first time it is decoded, the area search skips the ids never received, and the new `pppiono_free()` releases the regions with the struct (`freenav()`, `rtksvrfree()` and `rtksvrstart()` use it). Most of the old block was never written, so the gain is mainly reserved (virtual) memory: on the `mrtk post` PPP-AR + iono sample the heap in use at exit went from 125.3 to 3.1 MiB and peak resident memory from about 90 to about 87 MiB (macOS arm64, which counts the pages the area search read). After a console `stop` / `start` of `mrtk run` the re-allocated block was fully resident: 174 → 49 MiB on a replay with L6D frames. No positioning change (`.pos` of the sample byte-identical). `pppiono_t` ABI change: code that reads `re[]` must be rebuilt and take a pointer, and must release the struct with `pppiono_free()`.

- **CLAS correction bank: 106 → 34 MiB per L6 channel, and a new bank is no longer zero-filled** ([#329](https://github.com/h-shiono/MRTKLIB/issues/329), part of [#590](https://github.com/h-shiono/MRTKLIB/issues/590)). `clas_trop_bank_t.prn` / `.iono` hold the satellites of a grid point as a list in message order, but were sized by the satellite number (`MAXSAT`, 221); they are now sized by the capacity of the decoder's list (`CSSR_MAX_LOCAL_SV`, 32), which cuts `TropBank` from 85.6 to 13.6 MiB. `clas_ctx_init()` no longer clears the banks it has just taken from `calloc()`, and the first message on a channel no longer clears the bank as if the facility had changed; both wrote zeros over zeros and made the whole bank resident. A real facility change clears the bank as before. Peak resident memory (macOS arm64): `mrtk run` CLAS one channel 166 → 83 MiB, two channels merged 275 → 106 MiB; `mrtk post` CLAS one channel 178 → 96 MiB, two channels 296 → 126 MiB. After a facility change a channel holds up to its full bank again, now 34 MiB. No positioning change. The layout of `clas_bank_ctrl_t` changes: code that embeds the CLAS headers must be rebuilt.

- **`exclude_qzs_ref` removed from `[positioning.corrections]`** ([#678](https://github.com/h-shiono/MRTKLIB/issues/678)). The key had no effect: it applied only when GPS and QZSS are combined in ambiguity resolution, a mode that cannot be selected. A configuration that still lists it gets an unknown-key warning and gives the same result; delete the line.

- **GLONASS L2: SBF, NovAtel and Javad decoders take L2C/A first, L2P when a satellite has no L2C/A** ([#665](https://github.com/h-shiono/MRTKLIB/issues/665), [#657](https://github.com/h-shiono/MRTKLIB/issues/657)). These decoders put GLONASS L2P in the second-frequency slot and L2C/A in an extended slot (the legacy RTKLIB default), while the RINEX reader, RTCM3 MSM and BINEX take L2C/A first. The same receiver data thus used L2P in `mrtk run` and L2C/A in `mrtk post`, and a receiver that outputs L2C/A only (mosaic-CLAS: 8 of 8 GLONASS satellites in a MCLA286a epoch) had GLONASS single-frequency in `mrtk run` unless `signals` listed `R2C`. The decoders now follow the code priority table per satellite and epoch (new `mrtk_raw_selglol2()` / `mrtk_obs_selcode()`). A GLONASS L2 code listed in `[positioning].signals` takes precedence on all three decoders (before, NovAtel and Javad ignored it). Without `signals`, the receiver option `-RL2P` keeps the legacy placement (`mrtk convert -ro`, `mrtk relay -opt`); `mrtk run` has no key for receiver options, so in real time list `R2P` in a full `signals` list instead. When the code in a slot changes between epochs (L2C/A lost or regained while L2P continues), the observation there gets LLI_SLIP, so slot-keyed state downstream restarts with the new signal: the RTCM3 MSM / 1012 encoder phase offset and lock time (`mrtk relay`), the slip cache of `mrtk convert -ti`. PPP and RTK already treat a code change in a slot as a cycle slip. `mrtk convert` writes byte-identical RINEX for the MALIB and G5P3296u SBF captures; RTCM3 1012 written by `mrtk relay` carries L2C/A (code indicator 0) where it carried L2P; MSM cells are the same signals. `conf/madocalib/rtkrcv_madoca_pppar_iono.toml` drops the `[input.rinex] option_1 = "-RL2P"` of #657, so both paths use L2C/A. Measured on the MALIB SBF data set (one hour, no surveyed coordinate; first 600 epochs skipped; against the upstream MALIB post solution): `mrtk run` replay with `conf/malib/rtkrcv.toml` minus `signals`, 3D RMS 11.11 → 11.10 cm, Q=1 84.94 → 82.93 % (replay repeat within 0.2 points), agreement with the `mrtk post` twin 2.99 → 3.23 cm; `mrtk post` with `conf/madocalib/rtkrcv_madoca_pppar_iono.toml` (L2P → L2C/A by the revert; no L6D on this data), 16.81 → 15.47 cm, Q=1 42.38 → 47.16 %. RINEX input (the RTK benchmarks, all post-processing tests) does not go through these decoders and is unchanged. Shipped confs that list GLONASS in `signals` are unaffected. `raw_t` ABI change (new `selcode` array, ~1.7 KB).

- **`conf/malib/` fixes ambiguities: Galileo E1/E5a and PPP-AR on GPS + Galileo + QZSS** ([#656](https://github.com/h-shiono/MRTKLIB/issues/656), [#655](https://github.com/h-shiono/MRTKLIB/issues/655)). `conf/malib/rtkrcv.toml` and `conf/malib/rnx2rtkp.toml` kept the values of the upstream MALIB confs (`pos2-arsys = 1`, Galileo E1/E5b), which were tuned for the MALIB per-frequency ILS. Since the PPP engine was replaced by the MADOCALIB wide-lane / narrow-lane engine they never fixed an ambiguity: with GPS alone the narrow-lane search has 4 or 5 candidates, for which the ratio threshold is inflated from 3 to 15. `rtkrcv.toml` in addition did not use Galileo at all, because its `signals` list selected E5b and MADOCA-PPP carries no E5b code bias (`rnx2rtkp.toml` has no `signals` list and already ran Galileo on E1/E5a). Both confs now set `[ambiguity_resolution] systems = 25`, and `rtkrcv.toml` lists `E5Q` in place of `E7Q`; GPS-only PPP-AR still does not fix on this data set with this engine. On the MALIB data set (2024-08-22 11:00, 1 h): `mrtk run` 0 → 69.1 % of epochs fixed, 12.5 → 18.4 satellites; `mrtk post` 0 → 69.9 %, 18.7 satellites (upstream MALIB: 78.8 %, 18.5). North / east / up scatter (1σ) of the fixed epochs of the post solution, antenna static, 0.8 / 1.6 / 2.1 cm, against 1.9 / 8.4 / 5.3 cm for the upstream MALIB solution. New gates `malib_ppp_twin_check` (post twin vs the upstream `rnx2rtkp` reference: 3D RMS 9.8 cm, gate 15 cm; fix rate −10.6 points, gate −15) and `rtkrcv_rt_check` (replay vs post twin: 3.2 cm, gate 6 cm; −1.2 points, gate −5); `rtkrcv_rt` gated only the count of output lines before. The reference scripts `tests/data/malib/generate_reference_*.sh` handed the upstream binaries a TOML they cannot read; they now run them with `upstream/MALIB/bin/*.conf`, which reproduces the committed `rnx2rtkp` references byte for byte (the `rtkrcv` script needs Linux and was not re-run).

- **`conf/malib/rtkrcv.toml` uses GLONASS L2C/A** ([#642](https://github.com/h-shiono/MRTKLIB/issues/642)). The conf now lists `signals = ["G1C", "G2W", "R1C", "R2C", "E1C", "E7Q", "J1C", "J5Q"]`. Without it, the SBF decoder of `mrtk run` took GLONASS L2P for the second frequency and the RINEX reader of `mrtk post` took L2C/A, so the two paths used different signals with the same conf. `mrtk post` output is byte-identical. In the `rtkrcv_rt` replay (one hour, ppp-kine) H95 moves 0.345 → 0.354 m and V95 0.350 → 0.366 m (reference: mean of the last 10 min of the post solution); the replay repeats to within 1 mm, so this is the effect of the signal, and the data set has no independent truth to rank L2P against L2C/A.

- **Solution status: `$SAT` records carry the observation code** ([#603](https://github.com/h-shiono/MRTKLIB/issues/603)). A 17th field at the end of each `$SAT` record names the observation code the engine used on that slot (`1C`, `2L`, `5Q`, ...). It is filled where the engine records the code it used (CLAS PPP-RTK, and PPP since [#640](https://github.com/h-shiono/MRTKLIB/issues/640), where the one record of iono-free PPP names both codes of the combination, slot 0 first: `1C+5Q`; VRS-RTK and RTK leave it empty for now) and empty elsewhere; the first 16 fields are unchanged, and `mrtk run -r 2` writes the same records as `mrtk post`.

- **Ephemeris selection is per solver, not per process** ([#469](https://github.com/h-shiono/MRTKLIB/issues/469)). The selection of ephemeris type (Galileo I/NAV or F/NAV, BeiDou D1/D2 or B-CNAV1) moved from a process-global array in `mrtk_eph.c` into `nav_t.eph_sel`, so two solvers in one process (for example an `rtksvr_t` for SouthPAN PVS next to one for HAS or CLAS) no longer set it for each other. `setseleph()` / `getseleph()` take the `nav_t` they act on; `postpos()` sets it on its navigation data, `rtksvrstart()` on the server's and on each receiver decoder's (the SBF `BDSCNav1` decoder reads its own `raw_t` nav). `init_raw()`, `init_rtcm()` and `init_rnxctr()` reset the selection to the default. `mrtk run` and `mrtk post`, one solver per process, are unchanged: the post-processing regression outputs are identical apart from header lines (deterministic OpenBLAS build, before/after). `nav_t` gains a field, so `raw_t`, `rtcm_t`, `rnxctr_t` and `rtksvr_t`, which embed it, change layout too (ABI change); `setseleph()` / `getseleph()` take the `nav_t` (API change).

- **Signal-plan resolver; single-point positioning reads observations through it** ([#604](https://github.com/h-shiono/MRTKLIB/issues/604), part of [#598](https://github.com/h-shiono/MRTKLIB/issues/598)). New in `mrtk_obs.h`: `mrtk_sigplan_t` (the band of each engine slot, per system), `mrtk_sigplan_freq_num()`, `mrtk_sigplan_resolve()` (engine slot → observation entry) and `mrtk_obs_entry_freq_num()` (band of an entry from its observed code). `pntpos()` reads pseudorange, phase, Doppler, C/N0, LLI and code through the resolver (the satellite positions it computes still come from `satposs()`, which reads `obsd_t` directly). While `obsd_t` keeps its layout the entry of slot `f` is `f`, so the output is unchanged; the plan is that of the solver's navigation data ([#600](https://github.com/h-shiono/MRTKLIB/issues/600)). No ABI change.

- **PPP and PPP-AR read observations through the signal-plan resolver** ([#605](https://github.com/h-shiono/MRTKLIB/issues/605), [#496](https://github.com/h-shiono/MRTKLIB/issues/496)). PPP-AR takes the wavelength of each ambiguity from the observed signal instead of the slot layout; a signal with no observation at the epoch keeps the band the layout gives it. No positioning change.

- **CLAS PPP-RTK and the OSR code read observations through the signal-plan resolver; the claslib slot layout follows the engine** ([#606](https://github.com/h-shiono/MRTKLIB/issues/606)). `mrtk_ppp_rtk.c` and `mrtk_clas_osr.c` read observations through the resolver; in the SSR2OSR modes (`ssr2obs`, `ssr2osr`, `cssr2rtcm3`) an index of the OSR code is a CSSR signal, not a slot, and stays as it is. The claslib slot layout (GPS / QZSS L1, L2, L5; Galileo E1, –, E5a) and the claslib QZSS L1 code order, which the CLAS engines address by slot, are now selected by the engine and not by the application: `mrtk_apply_obsdef()` builds them for `mode = "ppp-rtk"` and `"vrs-rtk"` without being asked. `resolve_correction()` accepts `qzs-clas` for exactly these two modes, so `mrtk post` and `mrtk run` get the plan they had; `ssr2obs`, `ssr2osr` and `cssr2rtcm3` run in an SSR2OSR mode and keep the order of the signals list as before. No positioning change. API change: `MRTK_OBSDEF_CLAS` is removed; drop it from the flags passed to `mrtk_apply_obsdef()`. A caller that left the flag out for one of the two modes now gets the claslib layout.

- **RTK and VRS-RTK read observations through the signal-plan resolver** ([#607](https://github.com/h-shiono/MRTKLIB/issues/607), part of [#598](https://github.com/h-shiono/MRTKLIB/issues/598)). Every read of pseudorange, phase, Doppler, C/N0, LLI and code in `mrtk_rtkpos.c` and `mrtk_vrs.c` goes through the entry that `mrtk_sigplan_resolve()` returns; satellite state, SNR mask indices and antenna offsets stay indexed by slot. With SPP, PPP and CLAS PPP-RTK above, every positioning engine now reads observations this way. No positioning change: the post-processing outputs (about 20 VRS-RTK cases included) and the PPC RTK benchmark are byte-identical on the deterministic build.

- **Signal plan (observation slot layout) is per solver, not per process** ([#600](https://github.com/h-shiono/MRTKLIB/issues/600), part of [#598](https://github.com/h-shiono/MRTKLIB/issues/598)). The band layout that maps an observation code to its slot moved from the process-global `obsdef` tables, which `set_obsdef()` rewrote in place, into a `mrtk_sigplan_t`: `mrtk_apply_obsdef()` builds it into `prcopt_t.sigplan`, `postpos()` copies it into its navigation data (and into the decoders it uses for BINEX, RTCM3 and L6E input), `rtksvrstart()` into the server's and each receiver and RTCM3 decoder's `nav_t`, and every reader takes it from the `nav_t` at hand. Two solvers in one process (for example CLAS next to MADOCA) can now have different layouts, and the claslib QZSS L1 code order travels with the plan instead of a global switch. A `nav_t` whose plan was never built, and a `NULL` plan, stand for the default layout. As before, a band without a slot has no frequency (`code2freq()`, `sat2freq()` and `freq_num2freq()` return 0 for it, now per plan): several decoders place codes without consulting the layout and rely on that to drop them. `mrtk run` and `mrtk post`, one solver per process, are unchanged: the post-processing regression outputs are identical apart from header lines (deterministic OpenBLAS build, before/after), and the `mrtk run` replays of HAS, PPP-B2b, PVS and the d9c handover give identical solutions. `prcopt_t` and `nav_t` gain a field, so `raw_t`, `rtcm_t`, `rnxctr_t` and `rtksvr_t`, which embed `nav_t`, change layout too (ABI change). `init_raw()`, `init_rtcm()` and `init_rnxctr()` reset the plan to the default. An application that calls `mrtk_apply_obsdef()` and decodes or solves through its own `nav_t`, `raw_t` or `rtcm_t` must copy `prcopt_t.sigplan` into it, or it gets the default layout. The FCB reader converts cycles to metres with the frequency of the band, as its store is shared by every solver in the process. API change: `code2freq_idx()`, `freq_idx2freq_num()`, `freq_num2freq_idx()`, `freq_idx2ant_idx()`, `code2freq()`, `freq_num2freq()`, `getcodepri()`, `mrtk_get_signal_priority()`, `mrtk_sigcfg_freq_idx()` and `clas_osr_bias_smode()` take the plan; `set_obsdef()`, `apply_pppsig()`, `apply_claslib_ppprtk_obsdef()` and `mrtk_sigcfg_to_obsdef()` build into one; new `mrtk_sigplan_default()`; removed `reset_obsdef()`, `mrtk_use_claslib_qzs_l1_priority()` and `mrtk_sigplan_from_obsdef()`.

### Tests

- **Test gates: lost epochs, line counts and stale limits** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671), [#544](https://github.com/h-shiono/MRTKLIB/issues/544)). Every check was rerun on damaged copies of its input (empty, first 10 % of the epochs, every fix turned into float, position moved up by 0.1 m and 1 m). An output cut to 10 % of its epochs passed 17 of the 28 reference comparisons and 3 absolute checks, because the RMS covers the common epochs only. `compare_pos.py` and `compare_nmea.py` now fail when more than 1 % of the reference epochs are missing (`--max-missing`; most measured: 14 of 3600; 5 % for `rtkrcv_rt_check`, where the replay loses epochs on a loaded host), `compare_nmea.py` takes the fix rate over the reference epochs as `compare_pos.py` does, applies the missing-epoch gate in its `--expect-min-rms` mode too and has a `--selftest` (`compare_nmea_selftest`), and the 11 absolute checks whose file no other check counts have `--min-epochs` (95 % of the measured count, 90 % for the replay). `run_rtkrcv_test.sh` counts GGA sentences for NMEA output: 10 replays compared the line count (about 10 lines per epoch) with an epoch count, so a replay with 8 % of its epochs passed. New `rtkrcv_rt_clas_abs_check` and `rtkrcv_rt_clas_2ch_merge_abs_check` gate the CLAS replays, which passed on their line count alone, against the GSI F5 position: 68th and 95th percentile of the horizontal error (4.7 cm against 9 cm, 7.2 cm against 12 cm), fix rate of at least 90 % (measured 98.7 % and 98.5 %) and the epoch count; `compare_nmea_abs.py` has `--min-fix-rate` for it, and `rtkrcv_rt_clas_rtcm3_abs_check` uses it too. A comparison with the post-processing twin by 3D RMS (2.7 cm) was tried and dropped: in one of five replays the L6 file stream ran 85 s ahead of the observations for a while, the solution was Single for 30 s and the RMS 16 cm. `claslib_ssr2obs_vrs_rtk_check` has its fix-rate check back (`--skip-fixrate` removed, difference 0.00 points). Limits set from behaviour that has since been fixed are tightened: `rtkrcv_handover_d9c_m` / `d9c_s` to 30 s recovery and 10 non-fixed epochs (were 60 s and 50 / 20; measured 0 s and 0 in three replays), `post_handover_mcla_a` to 30 s / 10 (was 165 s / 20; measured 0), `igs_pppar_ge` and `igs_pppar_ge_tsonly` to a fix rate of 90 % (was 10 %; measured 100.00 %), `claslib_ppp_rtk_2ch_scatter` to 10 cm (was 40 cm; measured 2.1 cm at 1σ, 3.8 cm at 95 %). The unused `tests/cmake/compare_pos.cmake` is removed.

- **Every epoch of the CLAS replays bounded against the truth** ([#717](https://github.com/h-shiono/MRTKLIB/issues/717)). The absolute checks gate the 68th and 95th percentiles, which 4 epochs at the Earth's centre out of 3599 do not move. `compare_nmea_abs.py` has `--max-error` (metres, every evaluated epoch, Single included), set to 30 m on `rtkrcv_rt_clas_abs_check`, `rtkrcv_rt_clas_rtcm3_abs_check` and `rtkrcv_rt_clas_2ch_merge_abs_check` (Single epochs reach 1.9 m and 5.2 m there; the epochs at the Earth's centre are 37.6 km off horizontally), and `check_clas_l6gap.py` bounds the horizontal error of every epoch, not only Fix and Float after the first fix, to 30 m (`--max-herr-any`). `check_handover.py` does the same against the CR-G5 reference point (`--llh`, `--max-herr` 30 m) for the real-time and post handover windows (measured 0.1 to 1.6 m in real time, 0.7 to 24.7 m in post). All three fail on the outputs from before the fix. The DGS and empty-epoch replays have no absolute check; they run the same code path. `check_handover.py` also counted the time from the window start to the first solution as a freeze gap (5 s); the epochs at the Earth's centre had filled it. Without them the real-time replays start 10 to 36 s into the window, while the ephemerides arrive, so the start now has a gate of its own, `--max-first` (60 s), and the freeze gate covers the gaps after the first solution and at the end of the window. `claslib_ppp_rtk_snrmask_check` required a mean satellite-count drop of 4.0 under the 45 dBHz mask and is now at 2.0, as for VRS: the 164 epochs written with 0 satellites made up the difference, and the drop over the epochs that remain is 3.12 (0.00 before [#479](https://github.com/h-shiono/MRTKLIB/issues/479)).

- **Fuzz harnesses for the wire decoders, and malformed-input tests** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671), [#297](https://github.com/h-shiono/MRTKLIB/issues/297)). `tests/fuzz/` has one libFuzzer harness per decoder, 23 in all: RTCM 2 and 3, every receiver format of `input_raw()` (u-blox, Septentrio SBF, NovAtel OEM4 and OEM3, Javad, BINEX, NVS, SkyTraq, Superstar II, Crescent, RT17, DGS, QGC), CLAS L6, MADOCA-PPP L6E and L6D, Galileo HAS, PPP-B2b, SBAS / SouthPAN PVS, RINEX and the TOML loader. A harness rewrites the frame checksums of its input, so the mutated bytes reach the message decoders and not only the frame synchronisation. The new `fuzz` preset builds them with libFuzzer (clang); in every other build each harness replays its corpus (`tests/fuzz/corpus/`: about 328 seeds, mostly single frames cut from the test data, plus 29 inputs that crashed or hung a decoder before the fixes below; sources in its `README.md`) as a `fuzz_replay_<target>` test, which the sanitizer job runs. `utest_decode_negative` damages real frames the way a stream does (last byte missing, a bit flipped, the length field at its maximum, garbage with sync patterns, a file cut at any point) and checks that each decoder rejects the frame and decodes the next valid one (12 framed formats; CLAS, MADOCA, HAS, PPP-B2b, RINEX and TOML get damaged content and truncation). How to run the fuzzer and add a crash input: `docs/dev/fuzzing.md`. The `asan` preset no longer checks `float-cast-overflow`, which only clang's UBSan has: a damaged time field of the corpus does not fit an `int`.

- **MADOCA-PPP post-processing twin of `rtkrcv_rt`** ([#642](https://github.com/h-shiono/MRTKLIB/issues/642)). `malib_ppp_twin` runs `mrtk post` with `conf/malib/rtkrcv.toml` on the same SBF files as the `rtkrcv_rt` replay (observations by `mrtk convert`, L6E frames by `mrtk l6extract`), and `rtkrcv_rt_sat_usage_check` compares the observation codes per slot of the two paths with `--require-code`. Keys GPS 1C/2W, GLONASS 1C/2C, QZSS 1C/5Q, count difference 0.000 on every key. Galileo is not gated: the L6E stream carries no E5b bias, so the conf's E1/E5b leaves Galileo without a valid record on both paths.

- **`mrtk run` checked against `mrtk post` per slot and signal** ([#603](https://github.com/h-shiono/MRTKLIB/issues/603)). The real-time replays gated liveness and position only, so a slot-layout difference between the two paths passed unnoticed (#535). `scripts/tests/check_sat_usage.py` compares the valid `$SAT` records of a replay and its post-processing twin by (system, slot, observation code) over the (epoch, satellite) pairs both have: each system must keep at least 90 % of the twin's satellite-epochs, the same keys must be in use and their counts must agree within 5 % (measured at most 2.8 %, from the replay's later first corrections and the fix loss after a handover, #389). Pairs: `rtkrcv_rt_clas` ↔ `claslib_ppp_rtk` and the five QZSS L6 handover cases (`rtkrcv_handover_*` ↔ `post_handover_*`); `post_handover_mcla_o_qzs_l1l5` is the negative control (QZSS without L2 must fail the check) and `sat_usage_checker_selftest` runs the gates on synthetic records (other code on a slot, unused slot, system not positioned, missing code). `run_rtkrcv_test.sh` takes an 11th argument to save the replay's status file.

- **Handover test configs list `J2L` instead of `J2X`** ([#603](https://github.com/h-shiono/MRTKLIB/issues/603)). The receivers of the captures (TOPCON CR-G5, mosaic-CLAS) output QZSS L2C as `2L`. With `J2X`, the Septentrio decoder of `mrtk run`, which keeps only the listed code ([#189](https://github.com/h-shiono/MRTKLIB/issues/189) phase 1), dropped QZSS L2 on every epoch while the RINEX reader of `mrtk post` fell back to `2L`; positions stayed inside every gate. Post-processed NMEA is byte-identical; the RT handover and L6-gap gate metrics are unchanged.

- **Checks of a real-time replay run the replay when selected alone** ([#659](https://github.com/h-shiono/MRTKLIB/issues/659)). The checks that read the output of an `rtkrcv_*` replay were tied to it by `DEPENDS`, which only orders tests already selected: `ctest -R rtkrcv_has_sat_usage_check` ran the post twin but not the replay, and read a missing status file on a clean build or an old one after an earlier run. Every replay (`rtkrcv_rt_clas`, `_2ch`, `_2ch_merge`, `_sf1gap`, `_rtcm3`, `_empty_epoch`, `_dgs_clas`, `rtkrcv_has`, `rtkrcv_b2b`, `rtkrcv_pvs`, `rtkrcv_handover_*`, `rtkrcv_clas_l6gap_*`) is now the setup of a fixture `<replay>_out`, and the 25 checks that read their output require that fixture, as `rtkrcv_rt` did since #658. A check whose replay fails is now reported "Not Run" instead of failing on its own; the count of tests and the suite result do not change.

- **Sanitizer and coverage CI** ([#298](https://github.com/h-shiono/MRTKLIB/issues/298)). `.github/workflows/sanitizers.yaml` builds with the new `asan` preset (AddressSanitizer + UndefinedBehaviorSanitizer, every report fatal, leak checking on) and runs every non-real-time test; any sanitizer report fails the job. A `coverage` job (gcov + gcovr, develop pushes and manual runs) publishes an HTML report as an artifact. Both presets scale every test timeout (`MRTK_TEST_TIMEOUT_SCALE`). The default build stays the merge gate. `t_time` had unterminated test strings.

- **CLAS fuzz target: larger masks and the bank read** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671), [#545](https://github.com/h-shiono/MRTKLIB/issues/545)). `clas_ctx_init()` no longer clears the correction banks (#329), so the target runs about 1200 inputs per second with 10 processes, where one process ran 30 per second. Two gaps of the first campaign are closed. The seeds had masks of at most 20 satellites, and the fuzzer never reported the known defect of masks over 32 (#545): `tests/fuzz/gen_clas_seeds.py` writes ten subframes with masks of 33, 40 and 64 satellites, network masks at and above the 32 satellites the per-network arrays hold, every signal of the code tables, and a full 64-satellite epoch. And the harness stopped at the decoder: with a network in the first input byte it now reads the bank after a decoded message as the real-time server does (`clas_bank_get_close()`, `clas_update_global()`, `clas_check_grid_status()`), which takes `mrtk_clas.c` from 67 % to 83 % of its lines (76 % with the committed seeds alone). Three runs with the fix below (10, 10 and 30 minutes with 10 processes, 3.8 million inputs) ended without a crash, a timeout or an out-of-memory report.

- **Real-time replays under the sanitizers** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). The sanitizer job runs the `realtime` tests too, with the sanitizer reports as the only verdict: the replays pace against the wall clock, so their epoch and fix gates are not valid on a loaded runner. `ASAN_OPTIONS=handle_segv=2` keeps the sanitizer's SIGSEGV handler in place of the one `mrtk run` installs. Locally (Apple clang, macOS arm64, `-j8`) all 21 replays run to their last epoch under ASan + UBSan with the same epoch counts as the default build, and with no report after the two fixes listed under Fixed. The job runs as three parallel shards, each with its own build: the non-real-time tests with the `vrs` label (the CLAS VRS-RTK runs are about half of the time under the sanitizers), the other non-real-time tests, and the real-time replays. The unsplit job took 40 and 60 minutes on its first two runs; the shards measured 10 to 19 minutes of test time each. `claslib_vrs_rtk_snrmask` and its check now carry the `vrs` label, so the check stays with the runs it reads.

- **Pull-request CI: one run per commit.** A commit pushed to a pull-request branch started every workflow twice, once for `push` and once for `pull_request`. `push` now runs CI on `develop` and `main` only, and a new push to a pull request cancels its older run (`concurrency`); a `develop` / `main` run is never cancelled or replaced, so every merge keeps its result. A branch pushed without a pull request gets no CI run; open the pull request (a draft is enough) or start the workflow by hand.

- **Coverage job: atomic profile counters for `mrtk_geoid.c`.** The `coverage` job on `develop` failed on most pushes since `utest_geoid_threads` ([#735](https://github.com/h-shiono/MRTKLIB/pull/735)) while every test passed: gcovr stopped with `NegativeHitsError` at `src/models/mrtk_geoid.c:300`. The test calls `geoidh()` from four threads, and the gcov counters were incremented without atomics, so concurrent increments were lost; GCC derives some counts as differences of others, and a lost increment made one negative. In coverage builds `mrtk_geoid.c` is now compiled with `-fprofile-update=atomic`. Measured with Apple clang, where the same race shows as counts on lines never run: without it, 485 to 1620 hits on the two error returns of `geoidh()` and entry and exit counts that differ; with it, zero and equal. Atomic counters for every file made the coverage test run 6.5 times slower (466 s to over 3000 s, with timeouts), so they are limited to the files that tests run on threads. No change to the library or the tests in other builds.

- **Sanitizer CI in six shards; documentation-only pull requests skip the build and tests.** The three asan shards each took 16 to 21 min and set the pull-request wall time. Each is now cut in two by a test-name regex, balanced on the summed test times of an asan run on `develop` (vrs 1460 / 1689 s, other 2098 / 1987 s, realtime 1993 / 2115 s against 3147, 4083 and 4107 s unsplit); a check is named after the run it reads, so the two stay in one half and no run is repeated as a fixture. A test named in `DEPENDS` is not added to a selection the way a fixture setup is, so each shard first checks that it holds the `DEPENDS` producer of every test it runs and fails naming the pair otherwise. Pull requests that change only documentation (`docs/`, Markdown files, `mkdocs.yml`, `.claude/`, `LICENSE`, `CITATION.cff`) no longer start the build or the sanitizer workflow; the formatter check, the required one, still runs. Runs other than pull requests now have a concurrency group of their own, so dispatching the same commit twice no longer cancels the waiting run.

- **Release builds cancel superseded pull-request runs.** `release.yaml` (Linux binaries) and `release-wasm.yaml` (WebAssembly) run on pull requests that touch their files, and a new push to such a pull request now cancels the older run, as the other workflows do. A run for a published Release is never cancelled, so its assets are always uploaded in full.

- **Unbuilt files removed from `tests/utest/`** ([#178](https://github.com/h-shiono/MRTKLIB/issues/178)). Files inherited from RTKLIB that the CMake build never compiled or read are deleted: `t_corrperf.c` (MATLAB pseudo-code, not C), `t_filter.c` (two debug print helpers that `t_matrix.c` also holds, no `main()`; `filter()` is tested in `t_matrix`), `t_tle.c` with its data `tests/data/rtklib/tle/` (the library has no TLE implementation), the RTKLIB `makefile` (its source paths no longer exist) and `figtest1.jpg`–`figtest3.jpg`. No test is added or removed.

- **Unit test output files moved out of the source tree** ([#723](https://github.com/h-shiono/MRTKLIB/issues/723)). `t_preceph`, `t_ionex` and `t_gloeph` wrote five plot data files (`testpeph1.out`, `testpeph2.out`, `testgloeph.out`, `testionex3.m`, `testionex4.m`, 1.9 MB) into `tests/utest/`, where they were tracked: a `ctest` run left `testpeph2.out` modified, because its committed copy was older than the test. The tests now take the output directory as their first argument (default: the current directory), `ctest` passes `build/utest_plot/`, and the five files are removed from the repository. The files written are byte-identical to those the tests wrote before. No test reads them; `scripts/plotting/plot_peph.py` and `plot_gloeph.py` take the file to plot as an argument. Other unit tests still create temporary input files in `tests/utest/` and remove them before they end.

- **One test run per host, enforced** (`scripts/tools/run_exclusive.sh`). The real-time replays use host-wide console ports and pace against the wall clock, and the fixtures extract and delete data under `tests/data/`; two runs at once, from two worktrees or two terminals, failed in ways that looked like regressions. The wrapper takes a host-wide lock (a directory: macOS has no `flock`), waits for the run in progress and says who holds the lock, takes over a lock whose holder is gone, and also waits for a ctest started without it. Once it holds the lock the wrapper replaces itself with the command, so the lock lasts exactly as long as that process and stdin, signals and the exit status are the command's own. `scripts/tools/setup_worktree.sh` prepares a new `git worktree` (Python environment with numpy, `build/` configured with it) and checks the pinned formatter versions and the free disk space.

- **Claude Code harness committed** (`.claude/`). `settings.json`, the hook `guard_bash.py`, the `test` skill and the `test-summarizer` agent are now part of the repository, so every checkout, worktree and cloud session gets the same ones. The hook refuses a ctest outside the lock wrapper, `--no-verify` / `--no-gpg-sign`, a push to `main` and a pull-request merge, with the reason; `python3 .claude/hooks/guard_bash.py --selftest` runs its table of commands that must be stopped and commands that must pass. `.claude/settings.local.json` and everything else under `.claude/` stay local. **If you use Claude Code and keep files of your own under `.claude/` (the directory was ignored as a whole until now), move them aside before you pull:** git overwrites an ignored file without a warning when a tracked file arrives at the same path. `CONTRIBUTING.md`, "Working with Claude Code", has the details.

- **Review and upstream-sync helpers** (`.claude/agents/`, `.claude/skills/`, `docs/dev/upstream-map.md`). The `algorithm-safety` agent reviews a diff for changes to the positioning math and for the traps of the pitfalls catalog: fixed frequency slots and the signal plan (P-20), ephemeris lookup (P-21, P-22), a satellite number 0 used as an index (P-14), the `antmodel()` output width (P-15), a covariance update that is not in Joseph form (P-29), per-channel CLAS state (P-27), the owner of `nav->ssr_ch[0]` (P-32) and sibling copies (P-28). `/review` runs it on the staged diff and adds the checks that are not about math. `/upstream-diff` and the `upstream-classifier` agent compare MRTKLIB with an upstream library and classify the differences; `docs/dev/upstream-map.md` says which upstream file corresponds to which MRTKLIB file and which differences exist by design. `/docgen` writes Doxygen comments for undocumented public functions. The agents are limited to reading and the shell, and every rule they cite is a P-number of the pitfalls catalog or a section of `CLAUDE.md`.

- **Pull-request workflow skills** (`.claude/skills/`). `/pre-pr` reviews a finished branch for what reviews have repeatedly found afterwards: an issue read without its comments, a test that re-implements the rule it should test, a script that only works from the repository root, a mean reported without its spread, a size measured outside the project's build. `/pr-open` drafts the pull request (title, body, labels, milestone) and creates it after approval; `/review-reply <url>` reads every thread of a review, judges and fixes the findings and drafts the replies; `/post-merge <N>` brings the local state in line after the maintainer has merged. The three that post, push or remove something run only when typed and show their draft first.

- **Status, handoff, release and byte-compare skills** (`.claude/skills/`). `/milestone-status` reports where a version stands from GitHub and the repository: what is left, what is done and waits for the release (issues stay open until then), which of those must be closed by hand, open pull requests, and merged changes without a CHANGELOG entry. `/handoff` writes a document from which another session or host can continue. `/release <version>` walks the four stages of the release procedure with the checks around them. `/byte-compare [base]` builds both revisions with `MRTK_DETERMINISTIC_BLAS`, runs the post-processing tests on each and compares every file the runs wrote byte for byte, which is the evidence behind "no positioning change". `CLAUDE.md` §6 said that `-FC .` keeps the fixtures' data; that holds for a run filtered with `-R` only, and a full run needs `-E '_cleanup$'`.

- **`scripts/tools/setup_worktree.sh --install` works on a bare Linux machine.** Without `uv` it builds the Python environment of the test scripts as a plain venv from the dependencies in `scripts/pyproject.toml`, and installs the pinned clang-format and ruff into a venv of their own (a system Python refuses `pip install` on current distributions), linked into `~/.local/bin`. It skips what is already at the pinned version, finishes an environment that an earlier failed run left incomplete, and says when `~/.local/bin` is not on `PATH`. A CI job runs it on Ubuntu with and without `uv`, checks the tree with the formatters it installed, and compares the versions it pins (`--print-pins`) with those of the `format` job and of `CLAUDE.md`.

### Fixed

- **CLAS: no solution at the Earth's centre when the single-point position fails** ([#717](https://github.com/h-shiono/MRTKLIB/issues/717)). The CLAS PPP-RTK, VRS-RTK and SSR2OSR engines report a Single solution whenever they give no Fix or Float (no correction or grid, filter reset or failure), with the single-point position of the epoch as its position. When that single-point position had failed too (TDCP jump rejection included) there was none: the solution was written anyway, with 0 satellites at (0, 0, 0) ECEF before the first position (in NMEA a GGA at 90° S, altitude −6378107 m; in a `.pos` file `-90.000000000 0.000000000 -6378137.0000 Q=5 ns=0`), or at the position of an earlier epoch. `rtkpos()` now drops such an epoch, at start-up or later in a session. `mrtk run` lost 4 to 36 of these epochs at the start of nearly every CLAS replay of the suite, before the ephemerides had arrived; `mrtk post` wrote them when the single-point position failed for other reasons: the first 164 epochs of `claslib_ppp_rtk_snrmask` (45 dBHz mask). Every other epoch is unchanged, and the CLAS post-processing outputs are byte-identical apart from `claslib_ppp_rtk_snrmask`. The behaviour came from upstream claslib.

- **Legacy observation decoders place L1 / L2 at the slot of their band in the signal plan** ([#649](https://github.com/h-shiono/MRTKLIB/issues/649), P-20). RTCM3 1002 / 1004 / 1010 / 1012, RTCM2 18 / 19, Trimble RT17, Hemisphere / Crescent bin 76 / 66 and NovAtel OEM3 RGEB / RGED wrote the first band into slot 0 and the second into slot 1 whatever the plan, unlike the MSM, SBF, UBX, NovAtel OEM4+, Javad and BINEX decoders, which look the slot up ([#600](https://github.com/h-shiono/MRTKLIB/issues/600)). With a plan that does not put L2 in slot 1 (for example `pppsig` GPS L1-L5, where slot 1 is L5), the L2 observation sat in the L5 slot and was dropped downstream; it now goes to the L2 slot when the plan has one and is dropped otherwise. In the default layout L1 and L2 stay in slots 0 and 1, so the bundled configurations give the same output; an SBAS satellite in a 1004 message or an OEM3 record no longer gets an L2 observation in slot 1, the SBAS L5 slot. `satantoff()` takes the GLONASS frequencies from the bands of plan slots 0 / 1 instead of G1 / G2 (same result in the default layout). New test `utest_legacy_l2_slot`: 1004 / 1012 round trips and a synthetic Crescent bin 76 frame under the default plan, a plan with L2 in slot 2 and a plan without L2.

- **Wire decoders: out-of-bounds accesses and endless loops on damaged input, found by fuzzing** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671), [#297](https://github.com/h-shiono/MRTKLIB/issues/297)). Each of these read or wrote past an array, or never returned, on a message a stream can deliver after a bit error or from a hostile caster. Output for valid data is unchanged.
  - RTCM3 1007 / 1008 / 1033: a descriptor or serial-number length above 63 wrote past the 64-character station fields (the count on the wire goes to 255).
  - RTCM3 MSM: a GLONASS satellite ID above the 27 slots (the mask allows 64) read past the ephemeris table and wrote past the frequency-number table.
  - RTCM3 local corrections (2001–2016, MADOCA): a message shorter than its station and satellite counts was read past the buffer, and a 33rd block wrote past the block table.
  - MADOCA-PPP L6E mask: a mask that repeats a GNSS ID listed more satellites than the tables hold.
  - CLAS: the ST12 bit-width check indexed past its table for troposphere type 3 (the decoder reads it as type 2); a combined correction for network 0 shifted by −1.
  - SBAS message types 6 and 7: with more than 51 satellites in the PRN mask they read past the message and past the 4 IODF.
  - NovAtel OEM4 `RANGECMP` / `RANGE` and OEM3 `RGEB`: the observation count overflowed the length check.
  - Javad: `[GD]`-type messages with element size 0 divided by zero; `[TC]` indexed the lock-time table with an empty observation slot.
  - BINEX 0x00 (site metadata): a field longer than the record was read past the buffer, and with `raw_t.outtype` set (the `mrtk` commands do not set it) a record with many fields overran the message-type text.
  - Trimble RT17: a GSOF or RAWDATA page shorter than its page frame gave a length near 4 GB to `memmove()`; a GSOF record longer than its message was walked past the buffer, and a record length of 254 or 255 never ended.
  - RINEX observations: an epoch that lists more than 96 satellites indexed past the satellite list. In RINEX 2, which names the satellites on the epoch line, the data lines after the 96th are now read and dropped; RINEX 3 is read as before.
  - `mrtk convert` on a RINEX clock file never returned (`input_rnxctr()` reported "no message" without consuming input; it now reports the end of the file).
  - Configuration (TOML and legacy): a string longer than its option buffer (64 to 1024 characters, for example an antenna type, an SNR mask or a file path) overran it; such a value is now reported as invalid.

- **CLAS: network satellite masks of more than 32 satellites** ([#545](https://github.com/h-shiono/MRTKLIB/issues/545), [#671](https://github.com/h-shiono/MRTKLIB/issues/671)). A network satellite mask (ST6, ST8, ST9, ST11, ST12) has one bit per satellite of the ST1 mask, up to 64, and was read through the 32-bit `getbitu()`. With 33 or more satellites in the ST1 mask the leading ones were lost, so the corrections of a network went to the wrong satellites, and ST6 and ST11 shifted a 32-bit value by up to 63 bits (undefined behaviour). The masks are read as 64 bits. ST8, ST9 and ST12 keep up to 32 satellites per network (`CSSR_MAX_LOCAL_SV`); a message that selects more is dropped together with the rest of its subframe, as a mask over 64 satellites is. The fuzzer had not reported this: no seed had more than 20 satellites. The decoded corrections of the five one-hour L6 files of the CLAS test data (`mrtk dump`) are byte-identical before and after. `utest_clas_mask` checks ST6, ST8 and ST11 with a 40-satellite mask and the dropped message; case (2) of `utest_clas_trop_list`, which expected a 32-satellite entry from a network mask that selects 40, now expects the first 32 of 40 to be stored and all 40 to be dropped. `mrtk dump --parse` has its own parser and still reads 32 bits.

- **CLAS: the messages after an ST10 are no longer lost** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). The Auxiliary Frame Data of the service information message (ST10) is Data Size + 1 blocks of 40 bits (IS-QZSS-L6 Table 4.1.2-31). `decode_cssr_si()` read Data Size blocks, as upstream claslib 0.9.1 does, while the length check counted Data Size + 1: the bit cursor stopped 40 bits short, the next message was not found and the rest of the subframe was dropped, and the last block was not stored. It reads Data Size + 1 blocks now. CLAS does not broadcast service information today (its content is still to be defined), so no real stream is affected: `mrtk dump` of the five one-hour L6 files of the CLAS test data is byte-identical. Seen when a generated fuzz seed did not get its ST12 decoded after an ST10; new `utest_clas_si` (Data Size 0 to 3, 8 checks, all fail on the old loop). `mrtk dump --parse` has its own parser and reads as upstream.

- **VRS-RTK and CLAS PPP-RTK with four or five frequencies no longer read past the wavelength table** ([#697](https://github.com/h-shiono/MRTKLIB/issues/697)). `residual_test()` reads one carrier wavelength per slot below `nf`, but the table had three entries (L1, L2, L5), so VRS-RTK with `mrtk post -f 4` / `-f 5` read past it at the first epoch, and gave the outlier test a meaningless wavelength. The table now has the six entries of upstream claslib (L1, L2, L5, L6, L7, L8), and VRS-RTK reads it only for a satellite with residuals in both slots, as PPP-RTK does. Runs with three frequencies or fewer are unchanged; the new `claslib_vrs_rtk_nf5` test runs VRS-RTK with `-f 5` under the sanitizer CI.

- **`mrtk convert`: a decode error before the first message no longer sets the start time.** `input_strfile()` took the first non-zero stream time as the conversion start even when the message failed to decode, i.e. the initial time (`-tr` or the clock). A stream that opens with an error, such as a Reed-Solomon failed L6 frame of an LG290P log, was then converted from the wrong week (1 of 257 epochs written in the test case). The start time is now taken from the first decoded message.

- **macOS: serial bit rates above 230400 bps are accepted.** macOS defines no `B460800` / `B921600`, so `openserial()` rejected `:460800` (the LG290P UART default) with "bitrate error"; rates above 230400 are now set with the `IOSSIOSPEED` ioctl after `tcsetattr()`. Other platforms are unchanged.

- **SBF MeasEpoch: Type-2 Doppler kept when the Type-1 band is not selected** ([#600](https://github.com/h-shiono/MRTKLIB/issues/600)). A Type-2 Doppler is coded relative to the Type-1 Doppler and scaled by the ratio of their frequencies, and the decoder took the Type-1 frequency from the slot layout, which had none for a band left out of the signal selection. On a mosaic-G5 MeasEpoch decoded with GPS L1 left out of the selection, 11 of the 26 GPS L2 / L5 Doppler values were dropped (new `utest_sbf_type2_doppler`). The Type-1 frequency now comes from its band; the other frequency lookups still return 0 for a band outside the plan, which several decoders rely on to drop codes they place without the plan. Decoded with the configurations of the `mrtk run` replays of the test suite, the d9c handover capture had GPS Doppler on 3600 of 8304 slot-0 signals before and on all after, and the HAS / PPP-B2b capture BeiDou Doppler on 39673 of 61730 slot-0 signals before and on all after (codes kept in extended slots outside the plan still get none); the solutions of those replays are unchanged, as their configurations do not use Doppler beyond the single-point stage.

- **`conf/claslib/rtkrcv_sbf_l6d.toml` lists `J2L` instead of `J2X`** ([#643](https://github.com/h-shiono/MRTKLIB/issues/643)). The Septentrio (SBF) decoder keeps only the code listed in `signals` for a band, and Septentrio receivers output QZSS L2C as `2L`, so with `J2X` `mrtk run` dropped QZSS L2 on every epoch while `mrtk post` on RINEX of the same data fell back to `2L`. Decoded with the configuration's signal list, its SBF capture (`MALIB_OSS_data_obsnav_240822-1100.sbf`, 3660 epochs) had no QZSS record on the L2 slot with `J2X` and 14640 with `J2L`; every other system and slot is unchanged. No other bundled real-time configuration pairs SBF input with a code the receiver does not output (`rtkrcv_mosaic_g5.toml` already lists `J2L`); the test template of `rtkrcv_rt_empty_epoch` did, and lists `J2L` too. The configurations with UBX or RTCM3 input that list `G2W` / `J2X` are unaffected, as those decoders do not filter by the listed code. The `signals` entry of the configuration reference now says that this code selection applies only to SBF input in `mrtk run`.

- **CLAS: networks 13–19 of old L6 data no longer write past the trop/STEC arrays** ([#298](https://github.com/h-shiono/MRTKLIB/issues/298), [#671](https://github.com/h-shiono/MRTKLIB/issues/671)). The CLAS bank arrays hold networks 1–12 of the grid definition (`CLAS_MAX_NETWORK` = 13), but the decoder accepted network IDs up to 31. IS-QZSS-L6-001 to -003 defined networks 13–19 as well; IS-QZSS-L6-004 (July 2021) deleted them, and the 2019/239 test data still carries ST9 messages of networks 14–19 (one grid point, no satellite, invalid troposphere). `set_cssr_latest_trop()` and `set_cssr_bank_trop()` wrote such a row past the end of each array: with valid values, into the STEC and trop rows of network 1, the next TropBank slot, and the bank's `Facility` / `NextTrop` fields. `decode_cssr_grid()` / `decode_cssr_atmos()` read its grid positions past `grid_pos`. Networks above 12 are now skipped there; nothing reads them (grid selection uses networks 1–12), and the TropBank ring advances as before. All test outputs are unchanged, and current broadcasts (networks 1–12) are not affected. `utest_clas_net14` feeds network 1 then network 14 through ST9 and ST12 and checks the network-1 rows, the bank fields and the ring slots (without the guards it crashes).

- **Undefined behaviour and out-of-bounds accesses found by ASan/UBSan** ([#298](https://github.com/h-shiono/MRTKLIB/issues/298), [#671](https://github.com/h-shiono/MRTKLIB/issues/671)). `setbits()` and the BeiDou D1/D2 `getbits2()` / `getbits3()` / `merge_two_s()` shifted signed values (`1 << 31`, negative left shifts); they shift `uint32_t` now, with the same bits. The SBF GLONASS string decoder stored a `gtime_t` at an unaligned offset of the subframe buffer (now `memcpy`). `mrtk relay` passed a 5-element option array to `strsetopt()`, which reads 8. The CLAS SSR age loop read `ssr_ch[ch][-1]` for an observation with no satellite number. Memory leaks reported by LeakSanitizer: `mrtk post` dropped the SBAS ephemeris slots of `readpreceph()` without freeing them (every post-processing run), and `freenav()` and `readtec()` freed the IONEX map array but not the maps (`mrtk bias`); `readtec()` also left a file open on a header format error. No output changes.

- **Out-of-bounds indexes and an uninitialised covariance in the RTK, VRS-RTK and CLAS PPP-RTK engines** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). The block counter of the RTK double differences is sized for the 6 system groups it loops over (was 4), the reference-satellite tables of VRS-RTK no longer run past their end, two-channel VRS-RTK no longer reads before the observation array when one channel has no common satellites (new `claslib_vrs_rtk_2ch_empty`), and the innovation covariance of the CLAS engines is zero instead of uninitialised when every measurement of an epoch is rejected. The VRS-RTK, PPP-RTK and RTK runs compared before and after are byte-identical.

- **RTK: Galileo is used with `ionosphere = "dual-freq"`** ([#676](https://github.com/h-shiono/MRTKLIB/issues/676)). With two frequencies, the iono-free residuals read the second Galileo frequency from the wrong slot, so no Galileo satellite was used. In float RTK on the PPC, UrbanNav and GICI benchmarks (17 cases), the 1-sigma 2D error is smaller in every case, for example 4.62 → 2.10 m on PPC Tokyo run1, and no case solves fewer epochs. Other ionosphere modes are unchanged.

- **VRS-RTK: filter fixes that the other engines already had** ([#675](https://github.com/h-shiono/MRTKLIB/issues/675), [#623](https://github.com/h-shiono/MRTKLIB/issues/623)). When the float solution fails its residual test, the engine tries another reference satellite; that retry skipped every satellite after the failed reference and kept its coefficients in the design matrix. With a phase outlier on the reference satellite (2019/239), the affected epochs now use 10 satellites instead of 6. Backward runs (`solution_type = "backward"`) with `dynamics` on moved the position in the wrong direction between epochs; on the six PPC driving runs, they now solve 4 to 41 % more epochs. A failed ambiguity search no longer counts as a fix (the fixed-solution path ran on an unset integer vector, #623), an epoch whose filter update fails on the last retry is dropped, and the `$SAT` records include satellites that the single-point solution left out. Output of the existing VRS-RTK test cases is unchanged, apart from 6 more `$SAT` records in the two-channel case. Upstream claslib 0.9.1 has the same problems, apart from the `$SAT` records.

- **CLAS PPP-RTK: `qzs_ar = off` keeps QZSS in the float solution** ([#678](https://github.com/h-shiono/MRTKLIB/issues/678)). The setting removed the QZSS observations from the filter instead of only leaving their ambiguities float. On 2019/239 the mean number of satellites goes from 8.1 back to 10.9 and the 2D RMS from 3.7 to 3.5 cm. Output with `qzs_ar = on`, the value in the bundled CLAS configurations, is unchanged.

- **`[slip_detection] threshold = 0` turns the geometry-free slip test off in every engine** ([#679](https://github.com/h-shiono/MRTKLIB/issues/679)). Only RTK did so. PPP, CLAS PPP-RTK and VRS-RTK flagged a cycle slip at nearly every epoch instead: with 0, neither CLAS engine fixed any of the 3580 epochs of the 2019/239 test, and now both fix 3575. Other threshold values are unchanged.

- **VRS-RTK: filter resets in backward runs, and the status of a failed epoch** ([#682](https://github.com/h-shiono/MRTKLIB/issues/682)). In a backward run (`solution_type = "backward"` or the backward pass of `"combined"`), a cycle slip flagged by the receiver (LLI) was applied one epoch late, and `reset_interval` had no effect. On the six PPC driving runs processed backward, fixes within 0.3 m go from 22952 to 23287 epochs and wrong fixes from 5525 to 5261 (one run, Tokyo run2, has 116 fewer correct fixes). An epoch whose update failed right after a filter reset (facility change, or `float_count` exceeded) was output as Float at the predicted position; it is now treated like any other failed epoch. Forward runs change only by those epochs (8 over the six PPC runs). `rtk_t` gains the field `treset` (ABI change): the `reset_interval` timer of PPP-RTK and VRS-RTK now belongs to the filter and starts with it.

- **`alpha` has one default, and `"0.1%"` works in CLAS PPP-RTK** ([#677](https://github.com/h-shiono/MRTKLIB/issues/677)). PPP-RTK ran `alpha = "0.1%"` (`[ambiguity_resolution.thresholds]`) as 5 %. A configuration without `alpha` ran at 5 % in PPP-RTK and at 0.1 % in VRS-RTK; both now use 5 %. **VRS-RTK configurations without `alpha` therefore accept more fixes than before; set `alpha = "0.1%"` to keep the old behaviour.** The bundled CLAS positioning configurations set `"10%"` and are unchanged.

- **Defects found by compiler warnings** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). `mrtk convert` wrote uninitialised values as the antenna delta of a "new site" event when the station gives the delta in XYZ and has no position. `mrtk bias -sta` with a name of 32 characters or more left the name unterminated, an input path that expands to 1024 characters or more overran a buffer in `expath()`, and a geoid file that ends early gave a wrong height instead of 0. Positioning output is unchanged. The library and the application now build with `-Wshadow` and, with clang, `-Wconditional-uninitialized`; both are at zero and CI turns them into errors.

- **`mrtk run` releases its server at exit** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). `mrtk run` freed the `rtksvr_t` block without `rtksvrfree()`, so the CLAS context, the filter matrices, the ephemeris arrays and the observation buffers (about 100 MB in a CLAS session) were left to the operating system; `rtksvrfree()` also did not free the ISB table (`nav.isb`) and the precise ephemeris and clock arrays. Harmless in a process that exits, but every real-time replay would fail the leak check of the sanitizer job. `rtksvrstart()` formed a pointer past the two solution options (`svr->solopt + i - 3` with `i` = 3, 4), which UBSan stops on at start-up; the address used was the right one.

- **PPP-AR: partial ambiguity resolution after a failed integer search** ([#611](https://github.com/h-shiono/MRTKLIB/issues/611)). When `lambda()` failed in the narrow-lane search, the satellite to exclude was chosen from the flags of the previous attempt, or from uninitialised memory on the first one. The lowest-elevation pair of the failed subset is now excluded (QZSS, BDS-2 and BDS-3 IGSO first, as in every other exclusion). A NaN input, for which `lambda()` reports success without a result, now counts as a failure. The failure did not occur in the MADOCA and IGS PPP-AR regressions, and their outputs are unchanged.

- **`mrtk post -f`, `postpos()` and `rtksvrstart()` reject a frequency count outside 1..NFREQ** ([#705](https://github.com/h-shiono/MRTKLIB/pull/705), contributed by @badaboom). The engines index their per-frequency arrays up to `nf`, so `mrtk post -f 0` and `-f -1` crashed, and `-f 6` in the default build (`NFREQ = 5`) read past the arrays. `mrtk post -f` / `--freq` now prints `error : number of frequencies N is outside 1..5` and exits with an error, `postpos()` returns -1, and `rtksvrstart()` returns 0 with the message in `errmsg`, which `mrtk run` prints. A value in range runs as before. New `utest_nf_reject`.

- **`mrtk run` console: `save <file>.toml` writes the positioning options** ([#342](https://github.com/h-shiono/MRTKLIB/issues/342), [#690](https://github.com/h-shiono/MRTKLIB/pull/690), contributed by @hal1278). `save` wrote the receiver options and then appended the positioning options, but for TOML the append wrote nothing while reporting success: the file held only `[server]`, the streams, `[console]` and the command files, and loading it later fell back to the defaults (a PPP-RTK configuration came back as `single`). Both tables are now written as one document, each section once (`[files]` holds keys of both). Saving the positioning options alone writes the same file as before, and the legacy `.conf` output was not affected. Round-trip case in `utest_t_toml`.

- **`seleph()` returns the message type an SSR correction refers to** ([#547](https://github.com/h-shiono/MRTKLIB/issues/547), [#692](https://github.com/h-shiono/MRTKLIB/pull/692), contributed by @hal1278). Looked up with an SSR IODE, `seleph()` could return a GPS / QZSS CNAV or CNAV-2 ephemeris, or a BeiDou CNAV-1/2/3 one, from a RINEX 4 navigation file: their IODE (derived from `toe`) can equal that of the LNAV or D1 record, and they may sort first. CLAS and MADOCA-PPP (`anme = 0`) corrections refer to LNAV and D1. With an IODE, `seleph()` now takes only LNAV for GPS / QZSS and D1 / D2 for BeiDou, with no fallback to another type; PPP-B2b keeps matching B-CNAV1. Selection without an IODE is unchanged, and the test data has no RINEX 4 CNAV records, so the regression outputs are unchanged. New `utest_t_seleph_ssr`.

- **Geoid models: access serialized across threads** ([#735](https://github.com/h-shiono/MRTKLIB/pull/735), contributed by @hal1278; [#326](https://github.com/h-shiono/MRTKLIB/issues/326)). The active geoid model and its file handle were file-scope globals without a lock. With a file model (EGM96, EGM2008, GSI2000), two threads calling `geoidh()` shared one `FILE*` across `fseek()` / `fread()` and could read at each other's offset, and `opengeoid()` / `closegeoid()` could close the file while `geoidh()` was reading it. A module mutex now covers the three functions. Single-threaded use is unchanged. New `utest_geoid_threads`.

- **RTK with `dynamics`: a zero velocity component no longer shifts the states after it** ([#645](https://github.com/h-shiono/MRTKLIB/issues/645), [#651](https://github.com/h-shiono/MRTKLIB/pull/651), contributed by @thetengda). `udpos()` built the predicted state from the states with a non-zero value only, so a velocity component that was exactly zero (as after a single-point solution without a velocity estimate) was left out, and the acceleration and ambiguity states moved into the wrong slots: one acceleration was predicted as 24 m/s² instead of 2 m/s². The nine position, velocity and acceleration states are now always kept, as in demo5. GICI Shanghai 5.2 (10 Hz): benchmark score 0 → 73.3 %, 3D RMS 77.5 → 1.12 m; of the 17 kinematic cases checked, 15 are byte-identical. New `utest_rtk_dynamic_state`.

- **`mrtk run`: server fields that the console reads are written under the server lock** ([#693](https://github.com/h-shiono/MRTKLIB/pull/693), contributed by @hal1278). The server thread wrote the input byte counts, the base-position averaging (`nave`, `rb_ave`, `rtk.opt.rb`), the overload count and the CPU time without `svr->lock`, while the console status reads them under it, and `writesol()` tested the solution-buffer count outside the lock, so a solution written just after a reader emptied the buffer could be dropped. These writes, and the reset of the buffer counters at shutdown, now take the lock; the overload count is stored once per cycle. Solutions are unchanged.

- **Portability: `<sys/select.h>` leaves the public header, `gmtime()` gets a `time_t`** ([#685](https://github.com/h-shiono/MRTKLIB/pull/685), contributed by @hal1278; [#636](https://github.com/h-shiono/MRTKLIB/issues/636)). `rtklib.h` no longer includes `<sys/select.h>`; the three source files that call `select()` include it themselves, and so must an application that relied on the header for it. `timeget()` passed `&tv.tv_sec` (a `long`) to `gmtime()`, which reads past it where `long` is 32 bits and `time_t` 64 bits (Windows LLP64); it now passes a `time_t`. `mrtk dump --parse` no longer prints `uint64_t` masks with `%lx`. No change on Linux or macOS.

### Documentation

- **Documentation site builds with Zensical instead of Material for MkDocs** ([#667](https://github.com/h-shiono/MRTKLIB/issues/667)). Material for MkDocs reaches end of life on 2027-05-05, and Zensical is its successor from the same team. `mkdocs.yml` is unchanged; `docs/requirements.txt` pins `zensical~=0.1.4` and the Pages workflow runs `zensical build --clean`. All 88 pages keep the same text. Search now uses Zensical's own engine, and minification is built in, so `mkdocs-minify-plugin` is gone. Zensical resolves relative paths in raw HTML and in links to non-Markdown files from the `.md` file, where MkDocs left them as written (relative to the page URL). Two places relied on the MkDocs behaviour and now use file-relative paths: the five `<img>` screenshots in `docs/hardware/cssr2rtcm3-mosaic-g5.md` and the Open API Reference button in `docs/reference/api.md`.

- **Broken links fixed: 8 in-page anchors and 26 links to repository files** ([#667](https://github.com/h-shiono/MRTKLIB/issues/667)). Seven anchors in `docs/design/spp-accuracy.md` and one in `docs/guide/quickstart-clas.md` pointed at heading ids that do not exist (a doubled `-`, a missing `-implemented`, `l1-2` for `l12`). Links from the design notes, `docs/reference/test-accuracy-methodology.md` and the v0.6.5 / v0.6.6 release notes to files outside `docs/` (`src/`, `conf/`, `include/`, `scripts/`, `CMakeLists.txt`) are not part of the published site and returned 404; they now point at the files on GitHub.

- **How to size a test gate** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). `docs/dev/test-gates.md` holds the rules that the survey of the test gates used: gate values and not line counts, gate missing epochs (1 % of the reference epochs, or `--min-epochs`), gate accuracy by percentiles against a truth position and bound every epoch besides, and take the margin from the measured value, the run-to-run spread and the spread between matrix backends. A gate more than 10 times the worst measured value needs its reason in the comment above the test. The listing of every gate against its measured value stays a comment of the issue.

- **Differences between the copies of the engine functions** ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)). `docs/dev/sibling-copies.md` lists how `ddres`, `zdres`, `udion`, `resamb_LAMBDA`, `filter2_`, `detslp_*` and `varerr` differ between the engines, and which fixes are missing from a copy.

- **Developer pitfalls: four more entries, and `CLAUDE.md` brought in line with the tree.** `docs/dev/pitfalls-public.md` gains P-14 (satellite number 0 used as an array index), P-15 (`antmodel()` writes `NFREQPCV` elements), P-29 (Joseph-form covariance update, and a failed update leaves the state untouched) and P-32 (which decoder owns `nav->ssr_ch[0]` in `mrtk run`). `CLAUDE.md`: the source directories that were missing from the tree, the `NFREQ` / `NEXOBS` values the build really uses, the release table cut to the last three versions, and the rules on commits, pushes, merges and GitHub posts written down. `CONTRIBUTING.md` pointed at the wrong section for the coding standards.

## [v0.7.19] - 2026-11-30

**RTK, kinematic benchmarks and Kalman-filter stability.** Kinematic RTK is aligned with RTKLIB 2.4.3 / demo5 where MRTKLIB had drifted: relative modes seed with the broadcast ionosphere model, so a rover with sparse L2 gets a solution ([#577](https://github.com/h-shiono/MRTKLIB/issues/577)), `glonass_ar = "off"` keeps GLONASS out of the integer search, the first pre-fit pass gets the predicted covariance, hold reads `[ambiguity_resolution.hold] variance`, an unset third-frequency ratio no longer weights L5 phase like a pseudorange, and the new `[rejection] code_innovation` separates the pseudorange threshold from the phase one. The kinematic benchmark adds UrbanNav Tokyo and GICI Shanghai (with a frozen held-out sequence), the PPC official score and fix-reliability metrics. The Kalman covariance update is in Joseph form in `filter()` and in the CLAS / VRS-RTK `filter2_()`, which keeps the covariance positive definite where the simple form lost it: uncombined PPP-AR, and CLAS at 30 s (2019/239 PPP-RTK: 2–59 → 114 of 119 fixed epochs, now the same on every BLAS backend) ([#602](https://github.com/h-shiono/MRTKLIB/issues/602), [#617](https://github.com/h-shiono/MRTKLIB/issues/617)). PPP applies the satellite PCV again and, in uncombined IGS PPP, a per-frequency satellite PCO (200 station-days, PPP-AR medians: fixed epochs 77.74 → 99.44 %, 3D RMS after 2 h 3.49 → 2.32 cm); `semicodeless_code_factor` de-weights the GPS P(Y) codes ([#616](https://github.com/h-shiono/MRTKLIB/issues/616)). Galileo HAS uses Galileo again: its code biases had never been applied since v0.7.0 ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)), and HAS has its first real-time replay test. CLAS: DATAGNSS DGS L6 input (MA-10P), one observation-slot layout for `mrtk run` and `mrtk post` ([#535](https://github.com/h-shiono/MRTKLIB/issues/535)), and two-channel VRS-RTK post-processing on both VRS files ([#622](https://github.com/h-shiono/MRTKLIB/issues/622)). Six contributions by @thetengda (among them the Joseph form and the PPP PCV / PCO) and two by @hal1278. New datasets `has-v2` and `ma10p_dgs-v1`. `prcopt_t` gains two fields (ABI change).

### Added

- **DGS QZSS L6 input (DATAGNSS QZS-6C / MA-10P).** DGS is the vendor's name for the Allystar binary message `F1 D9 02 10`, one 250-byte L6 frame per message with the L6 PRN, GPS week, time of week and status flags. `mrtk l6extract -r dgs` (or a `*.dgs` file) writes the per-PRN `.l6d` / `.l6e` files that `mrtk post` reads, and `format = "dgs"` is a real-time input format of `mrtk run`, routed by the L6 header like the UBX / SBF L6 messages (CLAS, MADOCA-PPP, MADOCA-PPP ionosphere). The NMEA and RTCM3 messages the receiver mixes into the same stream are skipped; frames flagged Reed-Solomon failed, or with an unconfirmed week or time of week, are dropped. The week and time of week are big-endian in an otherwise little-endian container, which the vendor notes do not state. Verified on an MA-10P: observations and ephemerides from its RTCM3 port, CLAS from its L6 port. New `STRFMT_DGS`, `dgs_decode_l6()` and `input_dgs()`.

- **Semi-codeless GPS code weight for PPP** ([#616](https://github.com/h-shiono/MRTKLIB/issues/616)). New `[kalman_filter.measurement_error] semicodeless_code_factor` (`stats-semicodeless`) multiplies the code standard deviation of the GPS P(Y) codes (`C1P/Y/W`, `C2P/Y/W/D`) in the PPP engine. The default 1.0 keeps the result identical to upstream MADOCALIB (all regression outputs byte-identical on the deterministic OpenBLAS build).

  On the GEONET Fujisawa GPS-only data (Trimble Alloy, L2 tracked as `C2W`, MP2/MP1 = 1.66), equal `C1C`/`C2W` code weights make a wide-lane-only PPP-AR fix move the position by about E +4, N +3, U −5 cm, although the wide-lane integers are correct. With 1.5 the shift is gone (E −0.4, N −0.1, U −0.2 cm), and the 3D P95 after the first 30 epochs is 11.51 cm with the wide-lane-only output and 12.10 cm without it (21.20 / 13.47 cm at 1.0). Raising `code_phase_ratio_L2` has the same effect on GPS but also de-weights Galileo E5a and BeiDou B2a, which share that ratio.

  The ratio is receiver- and site-dependent, so the default stays 1.0. Indicative MP2/MP1 values (one day per station): Septentrio PolaRx5 family 0.6–1.4 (16 stations), Leica GR30 / GR50 2.5–3.1 (3). On the 200 station-day GEC archive of #601 (170 of them Septentrio) a factor of 1.5 gives a median 3D RMS after 02:00 of 2.29 cm against 2.32 cm and a fix rate of 99.48 against 99.44 %, with the median convergence 6.00 against 5.75 min. Not applied in the iono-free (`dual-freq`) model, and not in RTK, SPP, PPP-RTK or VRS. `prcopt_t` gains `semicodeless_fact` (ABI change). New `utest_t_ppp_varerr` checks which code variances the factor scales.

- **RTK: separate innovation thresholds for carrier phase and pseudorange** ([#563](https://github.com/h-shiono/MRTKLIB/issues/563)). New `[rejection] code_innovation` (`pos2-rejcode`, `prcopt_t.maxinno_code`) is the pseudorange double-difference threshold; `innovation` (`maxinno`) stays the phase threshold in RTK and also accepts demo5's `pos2-rejphase`. Unset (default) inherits `innovation`, so existing configurations are unchanged, and `innovation = 0` still disables both tests. `code_innovation = 0` disables the pseudorange test only, and a positive `code_innovation` keeps it on when `innovation = 0` disables the phase test. PPP and PPP-RTK keep one threshold. `prcopt_t` gains one field (ABI change). Phase 1 m / code 10 m against a single 1 m: PPC 58.9 → 61.0 %, UrbanNav 56.0 → 63.3 %; no benchmark default changes (#565).

- **Benchmark: PPC official score and fix reliability** ([#559](https://github.com/h-shiono/MRTKLIB/issues/559), [#582](https://github.com/h-shiono/MRTKLIB/issues/582)). `run_benchmark.py` and `compare_ppc.py` print the PPC-Dataset official score (hold-based, distance-weighted share of 3D error ≤ 0.5 m, `overall, sum` and `overall, mean`) with `missing` / `misfix3d` / `longest` counted on the rover observation grid, and a fix-reliability table (correct-fix rate, misfixed distance, misfix events with span and recovery time). Each run writes JSON run records (solver, configuration and input hashes). The GSDC benchmark scores every ground-truth epoch.

- **Benchmark: UrbanNav Tokyo RTK cases** ([#560](https://github.com/h-shiono/MRTKLIB/issues/560)). Odaiba and Shinjuku, u-blox F9P and Trimble NetR9 rovers (`--dataset urbannav`, `download_urbannav.py`). The reference is corrected by a constant offset of about 0.7 m, estimated from demo5 solutions and documented with its checks.

- **Benchmark: GICI Shanghai RTK cases** ([#580](https://github.com/h-shiono/MRTKLIB/issues/580), [#583](https://github.com/h-shiono/MRTKLIB/issues/583)). Seven validation sequences (3.1–3.3, 4.1–4.3, 5.2) and one frozen held-out sequence (5.1, `--held-out`, run only for the release decision on a benchmark default). `prepare_gici.py` converts the hand-downloaded zips and moves the ground truth to the antenna with the lever arm of the `ground_truth.txt` header, turned by the attitude of each epoch.

- **Plotting: RTKLIB `.pos` input and a fixed ENU origin** ([#630](https://github.com/h-shiono/MRTKLIB/pull/630)). `scripts/plotting/plot_pos.py` reads RTKLIB / MRTKLIB `.pos` solutions in lat/lon degrees besides NMEA and SBF, in either time format, with or without a header; UTC / JST times are shifted to GPST with the same fixed 18 s as the NMEA reader. A `.pos` that is not WGS84 with ellipsoidal height, or in DMS / ECEF / ENU, is rejected with a message. The format is detected from the content (an SBF sync anywhere in the first 4 KiB, `$`, `%` or a leading digit), since receiver logs saved as `.nmea` often hold `.pos` records; before, a `.pos` file went to the NMEA reader. DGPS / SBAS and PPP points are plotted in their own colours. `--llh` / `--xyz` set the ENU origin, so several plots share one origin (default: the median of the reference file). Tooling only.

### Changed

- **Kalman covariance update in Joseph form** ([#602](https://github.com/h-shiono/MRTKLIB/issues/602)). The shared `filter()` now computes `Pp = A*P*A' + K*R*K'` with `A = I - K*H'`, in place of `(I - K*H')*P`.

  The simple form lost positive definiteness in the many-state uncombined PPP-AR filter. In the MADOCA PPP-AR / PPP-AR-iono / MDC-005 PPP-AR and IGS PPP-AR regressions (OpenBLAS), the minimum eigenvalue of the correlation-scaled covariance was negative (−4e-3 to −2.5e-2) after 57–98 % of the updates, from the first five epochs on. With the Joseph form it stays positive (≥ 2e-8) there. Float PPP, RTK and the hold steps stayed positive definite with the simple form as well, in every regression test and benchmark.

  Positioning is essentially unchanged:
  - In the regression suite, the fix counts are identical. Post-processed positions move by ≤ 0.1 cm with the internal LU and by < 1 cm with OpenBLAS. Every regression gate stays within its tolerance; none was changed. The real-time replays vary between runs of the same binary, so they were not used for this comparison.
  - In the PPC (CLAS / MADOCA float PPP / RTK), UrbanNav and GICI benchmarks, the only change is one PPC CLAS case at −0.05 pt fix rate. These benchmarks do not exercise PPP-AR.
  - In a 24-hour GEC IGS float PPP / PPP-AR replay of 200 station-days (20 IGS stations, 2026 DOY 123–132; data and configurations from the contributor), the medians are unchanged: 3D RMS after 2 h 3.49 cm, fixed epochs 77.74 %, convergence 11.5 min (PPP-AR). The fixed / float status changes on 7 station-days, the largest by +4.3 pt fix rate and −0.44 cm RMS on one of them.
  - CLAS PPP-RTK and VRS-RTK go through `filter()` only in their hold step, so their post-processed output moves by at most 1 mm. Their float update (`filter2_()`) is changed separately, see the next entry ([#617](https://github.com/h-shiono/MRTKLIB/issues/617)).

  The update costs one more n×n×n product. `mrtk post` wall time was +0–19 % with single-threaded OpenBLAS (the default Accelerate backend was not timed), and +18–56 % with the internal LU fallback (no LAPACK). Contributed by @thetengda.

- **CLAS PPP-RTK / VRS-RTK float update in Joseph form** ([#617](https://github.com/h-shiono/MRTKLIB/issues/617)). `filter2_()`, the float measurement update of both engines, now computes `Pp = A*P*A' + K*R*K'` with `A = I - K*H'` (R of the measurements that pass the residual test), as `filter()` does since #602. Upstream claslib uses the simple form `(I - K*H')*P`.

  The simple form lost positive definiteness when the prior position variance is large: with dynamics on, the bundled accel noise (0.2 / 0.1 m/s², `conf/claslib/rnx2rtkp.toml`) gives about 1.8e5 m² at a 30 s interval, and one update reduces it about 1e9-fold. The minimum eigenvalue of the correlation-scaled posterior was −5e-3 to −0.1 at 15 s and −4.7 to −68 at 30 s, with negative position variances after up to 72 % of the updates. At 1 s it stayed positive, at 10 s in all but one update. With the Joseph form it is ≥ 1e-8 at every interval.

  At 30 s the fixed epochs scattered over the BLAS backend with the simple form. With the Joseph form the fix / float sequence is the same on Accelerate, OpenBLAS and the internal LU (fixed epochs, simple form on the three backends → Joseph form):
  - PPP-RTK 2019/239 (1 h): 2–59 → 114 of 119;
  - VRS-RTK 2019/239 (1 h): 41–68 → 114 of 119;
  - PPP-RTK 2025/157 two-channel (1 h): 106–108 → 115 of 120;
  - VRS-RTK 2025/157 two-channel (1 h): 95–114 → 114 of 119;
  - PPP-RTK on the 2023/309 storm day (24 h, #225; measured before #622 on the same engine code): 2050–2216 → 2674 of 2880 (92.85 %). With accel noise 0.01 / 0.005 (upstream `kinematic_p30.conf`) the simple form gave 92.36 %, so the result no longer depends on that setting.

  At 1 s the NMEA output moves by one epoch in the last printed digit in four regression cases (`claslib_ppp_rtk_l6mrg_1file`, `claslib_ppp_rtk_sf`, `claslib_vrs_rtk`, `claslib_vrs_rtk_l1cl5`; single-thread OpenBLAS, the Accelerate output varies between runs); fix rates are unchanged, `claslib_vrs_rtk_2ch` is byte-identical, and the PPC CLAS benchmark metrics are identical. The claslib comparisons stay within their tolerances; none was changed. New `claslib_ppp_rtk_30s` gates the fixed epochs of 2019/239 at 30 s (≥ 100 of 120). Wall time +0–2 % with Accelerate and OpenBLAS, +4–13 % with the internal LU fallback.

  Open: VRS-RTK on the storm day at 30 s holds more partial-AR fixes through the storm peak, among them more misfixes (#624).

- **RTK: relative modes seed with the broadcast ionosphere model** ([#577](https://github.com/h-shiono/MRTKLIB/issues/577)). The SPP seed of DGPS / kinematic / static / moving-base / fixed used the ionosphere-free combination whenever two frequencies were configured (the MADOCALIB choice), so a rover with sparse L2 got no seed and RTK no solution (UrbanNav F9P with `rtk.toml`: 0 %). It now uses the broadcast model, as RTKLIB 2.4.3, MALIB and demo5 do; PPP, PPP-RTK and VRS keep the ionosphere-free seed. PPC (`rtk.toml`) 37.7 → 47.1 %, UrbanNav 58.5 → 57.5 % (misfix3d about +1 pt per case); demo5 configurations PPC 82.7 → 83.0 %, UrbanNav 64.1 → 70.2 %.

### Fixed

- **CLAS VRS-RTK: two-channel post-processing uses both VRS files** ([#622](https://github.com/h-shiono/MRTKLIB/issues/622)). With `-l6msg 1` and two VRS observation files, the second file is receiver 3, which `inputobs()` never passed on, so `mrtk post` ran on the first channel only. The facility check then read the observation slot past the valid ones, because the RINEX reader did not set `obsd_t.facility` either; when that memory changed, the filter reset (all ambiguities, 5 float epochs), so the result depended on the build (`claslib_vrs_rtk_2ch` fix 98.86 % on one internal-LU build, 99.86 % elsewhere). `inputobs()` now passes receiver 3 forward and backward as upstream claslib does, the reader takes the facility id from the RINEX 3 epoch line (columns 36–37, 0 when blank), and the facility check skips a channel without observations. The phase history that `relposvrs()` stores per satellite keeps the rover and the first base only: receiver 3 would index past `pt[2]` / `ph[2]` into the SPP TDCP history (the same loop is in upstream `rtkvrs.c`). `claslib_vrs_rtk_2ch`: satellites per fixed epoch 14.62 → 15.57 (upstream 15.58), fix 99.86 % (= upstream), 3D RMS against the upstream output 2.33 → 2.31 cm. New `claslib_vrs_rtk_2ch_nsat_check` and `utest_t_rinex_facility`; `claslib_vrs_rtk_2ch_check` now also checks the fix rate. `mrtk ssr2obs` still writes no facility id, so a facility change in VRS files it generates does not reset the filter.

- **CLAS: one observation-slot layout for `mrtk run` and `mrtk post`** ([#535](https://github.com/h-shiono/MRTKLIB/issues/535), [#584](https://github.com/h-shiono/MRTKLIB/issues/584), [#585](https://github.com/h-shiono/MRTKLIB/issues/585)). The CLAS PPP-RTK and VRS-RTK engines address observation slots (GPS / QZSS L1, L2, L5; Galileo E1, –, E5a). `mrtk post` applied that claslib layout over the `signals` list, `mrtk run` kept the list order, so the same configuration paired different bands in the two paths. On a GPS / QZSS L1 + L5 receiver (DATAGNSS MA-10P) post-processing ran GPS and QZSS on L1 alone and fixed 0.3–2 m off, and real time needed a placeholder `E7Q` to put Galileo E5a in slot 2. `mrtk run` now applies the layout too, through one helper `mrtk_apply_obsdef()` that both call (and `cssr2rtcm3` / `ssr2obs` / `ssr2osr` for their signals list); loading options no longer rewrites the running tables, so `set` / `load` in the `mrtk run` shell cannot change them under a running server. For CLAS, `nf` follows the highest slot (0–2) the listed bands occupy, and `gps_frequency` / `qzs_frequency` have a documented `auto` default: L5 without L2 in the list gives `l1+l5`, L1 only gives `l1`, otherwise the claslib default (L2); one line says when the pair was derived, and a warning names an explicit pair whose band is not listed. MA-10P post-processing (vendor dataset, 24 min): 2D 95 % 36.0 → 7.4 cm, Fix 98.6 → 99.65 %. Real time now uses Galileo E1 + E5a and, where L2 is listed, QZSS L1 + L2 like post-processing: on the bundled replays 3D 95 % moves to the post-processing values (handover MCLA-A 8.7 → 14.2 cm vs 14.6 cm in post-processing, D9C-S 12.2 → 15.0 vs 16.0 cm, MCLA-E 14.3 → 15.6 vs 12.3 cm, D9C-M 4.9 → 4.5 cm, MCLA-O 5.8 → 5.6 cm), the 2025/157 two-channel replay fixes 99.36 → 98.53 % at 2D 95 % 7.0 → 7.2 cm, the subframe-1 gap replay 2D 95 % 112.9 → 96.2 cm, and `rnx2rtkp_L1CL5.toml` (QZSS L1 + L5 listed) runs QZSS on L1 + L5 like the claslib configuration of the same name (3D RMS vs claslib 40.22 → 40.17 mm). Other post-processing outputs are byte-identical (deterministic BLAS). The handover losses come from the SPP seed, not from the PPP-RTK signals: for CLAS it takes the Galileo second frequency from slot 2 (E5a), so a receiver without E5a (the mosaic-CLAS captures log E1 + E5b) seeds without Galileo (17 → 8 satellites on MCLA-A); the list order had put E5b there in real time. Post-processing already behaved this way.

- **RTK: an unset 3rd-frequency error ratio no longer inflates carrier-phase noise by 100²** ([#556](https://github.com/h-shiono/MRTKLIB/issues/556)). `prcopt_default` leaves `eratio[2]` at 0, and `varerr()` fell back to `eratio[0]` (100) for carrier phase as well as for code, so non-IFLC 3-frequency RTK without `code_phase_ratio_L5` weighted L5 phase like a pseudorange (reporter's 1.2 m static baseline: 0/258 → 255/258 Fixed). Phase now falls back to 1.0, as before v0.4.1; code still falls back to `eratio[0]`. Regression from v0.4.1, `mrtk post` and `mrtk run`.

- **RTK: `glonass_ar = "off"` keeps GLONASS out of the integer search** ([#561](https://github.com/h-shiono/MRTKLIB/issues/561)). `ddidx()` skipped GLONASS only through an argument that fix-and-hold sets to 1, so `off` behaved like `on` (inherited from demo5). The RTKLIB 2.4.3 / MALIB check on the option is restored; GLONASS stays in the float solution. PPC with GLONASS (AR off) 25.0 → 36.8 %; the benchmark configurations (no GLONASS) are unchanged.

- **RTK: the first pre-fit pass gets the predicted covariance** ([#562](https://github.com/h-shiono/MRTKLIB/issues/562)). `relpos()` passed an all-zero covariance to the first `ddres()` pass, so the 10× phase innovation gate for newly initialized biases never opened there. `rtk->P` is now copied first, as in demo5; the moving-base baseline constraint sees the values it saw before. A mechanism fix: PPC 37.6 → 37.7 %, UrbanNav 59.1 → 58.5 %, single runs both ways.

- **RTK: fix-and-hold uses `[ambiguity_resolution.hold] variance`** ([#564](https://github.com/h-shiono/MRTKLIB/issues/564)). RTK `holdamb()` used the constant 0.001 cycle² and ignored the option. It now reads the option, whose default is 0.001 (was 0, unused), and falls back to 0.001 for values ≤ 0 or not finite. VRS-RTK configurations without the key now hold with 0.001 instead of 0; the bundled ones set it. Benchmark results without the key are unchanged.

- **`mrtk post`: `[positioning].signals` takes precedence over `pppsig`** ([#555](https://github.com/h-shiono/MRTKLIB/issues/555)). `apply_pppsig()` ran unconditionally for every correction except `igs` and overwrote the obsdef built from `signals`; it now runs only when `signals` is not set, as in `mrtk run`. The claslib slot layout for `qzs-clas` still applies (#535). `conf/benchmark/rtk.toml` declared a triple-frequency `signals` list that had never taken effect; it is pinned to the dual-frequency layout it actually ran (GPS L1/L2, QZS L1/L5, GAL E1/E5a, BDS B1/B3), so the PPC score is unchanged at 37.6 %. Enabling the triple-frequency list gives 29.9 %, tracked in #557.

- **Galileo HAS: Galileo code biases are applied, so Galileo is used** ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)). The HAS decoder stores each bias under the code of its mask signal (E1-C → `C1C`, E5a-Q → `C5Q`), but `corr_meas()` looked it up under the combined code (`C1X`, `C5X`), so every Galileo pseudorange was dropped and HAS float PPP ran on GPS only, in `mrtk post` and `mrtk run`, since v0.7.0. The new `has_sel_bias()` takes the observed code when HAS provides it, then another code of the same signal (component ↔ combined); different signals of one band (GPS L2 P / L2C, L1 C/A / L1C) are never mixed, and code and phase biases are selected on their own valid flags. The decoder resets a satellite's code and phase biases at each bias block, so a signal that leaves the mask keeps no stale bias that the selection would prefer. GPS receivers that track L2C had the same miss. has-v1, last 5 min: Galileo 0 → 4.97 satellites per epoch, horizontal mean offset 0.575 → 0.230 m, H95 0.610 → 0.270 m, V95 0.456 → 0.652 m (vertical investigation: #215). Other correction sources are unchanged.

- **`mrtk run`: the Galileo HAS context is freed on restart** ([#459](https://github.com/h-shiono/MRTKLIB/issues/459)). After a console `load` of another correction source and `restart`, the HAS decoder kept decoding the SBF GALRawCNAV pages and wrote HAS corrections into `nav.ssr_ch[0]` over the selected service. `rtksvrstart()` now frees the previous context and creates one only for `correction = "gal-has"`, as for PPP-B2b; a restart back into HAS starts clean. Replay of has-v1, `gal-has` → `load` MADOCA → `restart`: HAS MT1 decodes after the restart 274 → 0.

- **PPP: satellite antenna phase-center variation applied again** ([#601](https://github.com/h-shiono/MRTKLIB/pull/601), contributed by @thetengda). `satantpcv()` returned before computing anything, a `disable for madoca-ppp` stub inherited from MADOCALIB, so `satellite_antenna = true` applied no satellite PCV in any PPP mode. It is applied now, on the SSR / APC paths as well: outputs change for configurations with the option on (the bundled IGS, MALIB and PPC MADOCA benchmark configurations). ANTEX `NOAZI` rows are now resampled with the file's `ZEN1 / ZEN2 / DZEN` instead of an assumed 0–90° (receiver) / 0–18° (satellite) grid, lines up to 2048 bytes are read and longer ones skipped, and an invalid `DZEN` drops the row. New ANTEX grid case in `utest_t_antenna`.

- **PPP: per-frequency satellite PCO in uncombined IGS PPP** ([#613](https://github.com/h-shiono/MRTKLIB/pull/613), contributed by @thetengda). The precise satellite position refers to the ionosphere-free antenna phase center, and the uncombined model used it for every signal. With `correction = "igs"`, precise ephemerides and estimated ionosphere, each signal now gets the line-of-sight projection of its own ANTEX PCO relative to that center (new `satantpco()`; computed once per epoch). The difference is large for GPS Block IIIA (L1 / L2 z-offsets about 0.5 m apart in IGS20), Galileo and BeiDou. 24 h GEC replay of 200 station-days (20 IGS stations, 2026 DOY 123–132, WUM rapid products), PPP-AR medians: 3D RMS after 2 h 3.49 → 2.32 cm, convergence 11.5 → 5.75 min, fixed epochs 77.74 → 99.44 %; fixed epochs more than 10 cm off the reference 5033 → 1954. Float PPP 4.05 → 3.94 cm. Other correction sources are unchanged.

- **PPP-AR: a failed Kalman update no longer writes back an undefined state** ([#612](https://github.com/h-shiono/MRTKLIB/pull/612), contributed by @thetengda; [#602](https://github.com/h-shiono/MRTKLIB/issues/602)). When the innovation covariance could not be inverted, `filter()` copied an uninitialized posterior covariance back to the caller, and the PPP-AR narrow-lane step did not check the result: a NaN covariance passed the position-std test and the fix was accepted. `filter()` and the CLAS / VRS `filter2()` copies now leave `x` and `P` unchanged on failure, and the narrow-lane step falls back to the wide-lane or float solution. Successful updates are bit-identical. New `utest7` in `utest_t_matrix`.

- **`satposs()`: broadcast-clock fallback variance on the right satellite** ([#614](https://github.com/h-shiono/MRTKLIB/pull/614), contributed by @thetengda). When a precise clock was missing and the broadcast clock was used instead, the fallback variance was written to the first observation (`var[0]`) instead of the satellite's own entry, so one satellite was down-weighted by mistake and the fallback one kept its precise-clock weight. Fujisawa 3034 float PPP with one satellite's SP3 clock removed: 3D RMS 7.43 → 5.69 cm; unchanged when no clock is missing.

- **RTCM3 MSM: a signal whose band is not in obsdef is dropped** ([#548](https://github.com/h-shiono/MRTKLIB/issues/548), PR [#549](https://github.com/h-shiono/MRTKLIB/pull/549)). `sigindex()` used the −1 that `code2freq_idx()` returns for such a band as an index into its local arrays (out of bounds under ASan; in a GCC build the signal landed in slot 5). It now leaves the signal unsaved, as the NovAtel decoder and `mrtk_sigcfg_freq_idx()` do, and the cells after it stay aligned. The RINEX reader still keeps such a code in an extended slot. `rtkrcv_rt_clas_rtcm3` (GPS 5X / Galileo 8X outside obsdef) is byte-identical. New `utest_msm_unselected_band`.

- **Galileo E5a+b I is named `8I`, not `8L`** ([#550](https://github.com/h-shiono/MRTKLIB/pull/550)). `obscodes[]` mapped `CODE_L8I` to `"8L"`, which is not a RINEX code, so `obs2code("8I")` returned `CODE_NONE`: RTCM3 MSM signal ID 18 was skipped on decoding, `CODE_L8I` observations were left out of encoded MSM, RINEX / Bias-SINEX `C8I` / `L8I` columns were not read, and RINEX output wrote `C8L`. Inherited from RTKLIB 2.4.3 and MALIB; demo5 made the same correction. The numeric code is unchanged. No test input carries this signal; `t_freqidx` checks the mapping.

- **PPP-AR: partial-AR exclusion flag no longer truncated to 0** ([#609](https://github.com/h-shiono/MRTKLIB/pull/609), contributed by @thetengda). When the two LAMBDA candidates differed by one cycle, `lambda()` could return the difference as 0.99999… and `(int)fabs()` cast it to 0, so the conflicting satellite was not flagged. Partial AR then excluded the first pair of the list and searched the same subset again on every later iteration. The flag is now set to 1. This intentionally differs from upstream MADOCALIB, which keeps the cast. `madocalib_pppar` gains one Q=1 epoch (fix rate 98.28 → 100 %; parity vs the upstream reference 0.40 → 1.22 cm 3D RMS, tolerance 2.0 cm). On the IGS PPP-AR cases only the ratio and iteration columns change.

### Documentation

- Hardware guide `docs/hardware/clas-ma10p.md`: bundled configurations `conf/claslib/rnx2rtkp_ma10p.toml` and `rtkrcv_ma10p.toml`, post-processing results, no placeholder signal.
- **Real-time Galileo HAS sample opens its file input** ([#456](https://github.com/h-shiono/MRTKLIB/issues/456)). `conf/has/run_gal_has.toml` gave the rover as `file:///path/to/rover.sbf`, which `mrtk run` takes as a file name and cannot open; it is now a plain path, with `::T::x10` and the `.tag` file for real-time replay noted. The usage line says `mrtk run -o` (not `-k`), and the Galileo HAS quick start says what to put in `[streams.input.rover] path`.

### Tests

- `utest_t_obsdef_clas`: slot layout, nf, frequency pair and table reset of `mrtk_apply_obsdef()` (#535). `claslib_ppp_rtk_ma10p` (+ `_abs_check`): MA-10P post-processing on `ma10p_dgs-v1` through `mrtk l6extract` and `mrtk convert`, 2D 95 % against 15 cm (#585). `rtkrcv_rt_dgs_clas` runs without the `E7Q` placeholder (#584).
- **`has_ppp_check` gates the 95th percentile and the systems used** ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)). The mean-position gates (1.0 m horizontal / 1.5 m 3D) are replaced by twice the HAS service targets over the last 5 minutes: H95 ≤ 0.40 m, V95 ≤ 0.80 m (measured 0.270 / 0.652 m). `has_ppp` writes a solution status file (`-y 2`), and the check requires a mean of ≥ 4 GPS and ≥ 3 Galileo satellites used per epoch (measured 5.84 / 4.97), so a system that silently drops out fails. New `utest_has_mt1` case H covers the bias signal selection.

- **Second Galileo HAS dataset and the first real-time HAS test** ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)). The new dataset `has-v2` keeps the has-v1 file and adds one hour of a mosaic-G5 capture of 2026-10-23 (CR-G5 antenna, the handover reference coordinate), cut by `scripts/tests/make_has_v2_fixture.py`; its PPP is bit-identical to the full capture's. `has296_*` run it in `mrtk post`, `rtkrcv_has` replays it in `mrtk run` at x20 (console port 52024). Gates as `has_ppp_check` (H95 ≤ 0.40 m, V95 ≤ 0.80 m over the last 5 min; post: GPS ≥ 4 / Galileo ≥ 3 satellites per epoch; replay: mean ns ≥ 9, new `check_has_ppp.py --min-mean-ns`). Measured: post H95 0.154 m / V95 0.273 m, Galileo 5.65; replay H95 0.153 m / V95 0.273 m, mean ns 11.85. Without the #473 fix both fail (Galileo 0.00, mean ns 6.21).

- **Work directories of two ctests no longer accumulate** ([#524](https://github.com/h-shiono/MRTKLIB/issues/524)). `claslib_l6_null_drop_*` and `l6extract_names` created a new `tempfile.mkdtemp()` directory under the build tree on every run and never removed it (about 17 MB per case and 36 MB per `ctest` run for the former; 2 GB had accumulated and a full `ctest` aborted with `ENOSPC`). Each test now uses a fixed directory that it clears at the start of the run: `build/claslib_l6_null_drop/<L6 file name>/` (`2019239Q`, `2025157U_ch1`) and `build/l6extract_names/`. The files of the last run stay there for inspection. Directories left by earlier runs in an existing build tree are not removed: `rm -rf build/claslib_l6_null_drop/l6null_*` once (those under `build/l6extract_names/` go with the next run).

- **The three GPS-only IGS PPP-AR accuracy tests set `semicodeless_code_factor = 1.5`** ([#613](https://github.com/h-shiono/MRTKLIB/pull/613), [#616](https://github.com/h-shiono/MRTKLIB/issues/616)). With the per-frequency PCO, `igs_pppar_gps`, `_recvbias` and `_recvbias_unbias` accept wide-lane integers earlier on the sparse Fujisawa geometry, and the wide-lane-only output raised the 3D P95 from 13.50 to 21.19 cm against the 15 cm gate, while narrow-lane fixes went from 0 to 43.6 % of epochs. The cause is the equal `C1C`/`C2W` code weight (see Added). The three tests now layer `tests/cmake/igs_pppar_semicodeless.toml` and keep the wide-lane-only output: P95 11.48 / 11.54 / 11.54 cm, from 13.44 / 13.52 / 13.52 cm with `-AR_NOFIX_WL`. The tolerance is unchanged; `igs_pppar_ge` and the shipped configurations keep the default. New `utest_t_satantpco`.

## [v0.7.18] - 2026-11-20

**CLAS remnants and claslib 0.9.x alignment.** The VRS-RTK engine selects the frequency pair per system as claslib 0.9.0 does: `qzs_frequency` takes effect, and `l1+l2+l5` uses the third frequency ([#346](https://github.com/h-shiono/MRTKLIB/issues/346), [#534](https://github.com/h-shiono/MRTKLIB/issues/534)). `mrtk ssr2obs` builds QZS L1C + L5 VRS observations (2025/022: fix 99.86 %, 2D 95 % 4.52 cm, claslib 0.9.1 99.83 % / 4.97 cm) ([#349](https://github.com/h-shiono/MRTKLIB/issues/349)). PPP-RTK keeps its states across a correction gap of up to 5 s (4.9-day RT replay: fix 93.91 → 96.10 %, misfix > 0.3 m 2511 → 1605) ([#389](https://github.com/h-shiono/MRTKLIB/issues/389)), and CLAS applies satellite health and the SNR mask as claslib does. `mrtk post` accepts several L6D files per CLAS channel. In real time, epochs with no rover observations are skipped, and an RTCM3 rover no longer loses the CLAS corrections after 60 s. Fixes in the input decoders: u-blox and RTCM3 MSM half-cycle flags in RTK, the LLI of a blank RINEX phase, RINEX 3.05 GLONASS records, SBF QZSS J08–J10, and QZS-1R / QZS-6 no longer excluded as unhealthy. IGS PPP: Bias-SINEX is read with `-ts` alone, and Galileo-only runs start. The unit tests run with `assert()` enabled. New dataset `rtksvr_empty-v1`. No ABI change.

### CLAS VRS-RTK (claslib 0.9.0)

- **Frequency pair selected per system** ([#346](https://github.com/h-shiono/MRTKLIB/issues/346)). The VRS-RTK engine (`src/pos/mrtk_vrs.c`) kept the claslib selection from before 0.9.0: it read `gps_frequency` (`posopt[10]`) for every system and always took slot 2 for Galileo. `udion()` and `zdres_sat()` now call `clas_osr_selfreqpair()`, the selection of claslib 0.9.0 `rtkvrs.c` / `cssr2osr.c`. QZS follows `qzs_frequency` (`posopt[12]`) and no longer `gps_frequency`. A rover with Galileo E1 but no E5a keeps its Galileo ionosphere state instead of re-initializing it on every epoch. Two deviations from upstream: `udion()` skips a satellite with no observation in the epoch, as the PPP-RTK `udion()` does, and `zdres_sat()` falls back to slot 1 for Galileo when slot 2 is empty. With both options unset (all bundled configurations) the output is byte-identical. With `qzs_frequency = "l1+l5"` on 2019/239: QZS on L1 + L5, fix 99.86 %, 2D 95 % 3.35 cm (default 3.51 cm). New `claslib_vrs_rtk_qzs_l1l5` with `_check` and `_gps_check`.
- **`l1+l2+l5` uses the third frequency in VRS-RTK** ([#534](https://github.com/h-shiono/MRTKLIB/issues/534)). An MRTKLIB-only fallback in `zdres_sat()` read the slot bitmask as an index (`obs->L[qj]`). `l1+l2+l5` (mask 3) read the empty slot 3 and always ran as L1 + L2, and `l1+l5` used L2 for a satellite without L5, where claslib runs it on L1 alone. The fallback is removed. Bundled configurations are byte-identical (it never triggered). 2019/239 with `l1+l2+l5`: 2D 95 % 4.37 → 5.21 cm, which is the upstream behaviour of the option; the default stays L1 + L2. New `claslib_vrs_rtk_l1l2l5` and `claslib_vrs_rtk_gps_l1l5` with `_check`.
- **QZS L1C + L5 VRS from `mrtk ssr2obs`** ([#349](https://github.com/h-shiono/MRTKLIB/issues/349)). In the SSR2OSR modes (`ssr2obs`, `cssr2rtcm3`, `mrtk ssr2osr`) the signal index is the j-th CSSR signal of the satellite, not a frequency slot, as in upstream `CSSR2OSR_VRS`. The port had merged that path into the PPP-RTK one. On 2025/022 (QZS sends L1C/A, L1C, L2C and L5), QZS came out as L1C/A + L2C without L5, GPS L5 was missing on every dataset, and the carrier phase of QZS was NaN in 1,488 values of the hour (`clas_osr_compensatedisp()` took the wavelength by frequency number, so a satellite with two L1 signals got `1 - fi^2 = 0`). The signal loops now run over the satellite's CSSR signals, the wavelength ratio follows the signal order, and one L1 signal is output with the SSR ionosphere compensation (claslib 0.9.0 `getL1idx`: L1C/A, or L1C with `-JL1X`). The `ssr2obs` RINEX header lists the codes of every satellite in the corrections, not those of the first output epoch, so a satellite missing at the start is still written. New configurations `conf/claslib/ssr2obs_L1CL5.toml` and `conf/claslib/rnx2rtkp_L1CL5_vrs.toml`. 2025/022, 1 h, `ssr2obs` → VRS-RTK, against GSI F5 (TSUKUBA3): fix 99.86 %, 2D 95 % 4.52 cm (claslib 0.9.1: 99.83 %, 4.97 cm), 3D RMS to the upstream solution 4.67 cm. `cssr2rtcm3` on `clas_l6gap` is byte-identical, and `mrtk ssr2osr` 2019/239 is identical. The bundled 2019/239 `ssr2obs` → VRS-RTK case now has GPS L5 and the Galileo compensation: 3D RMS to upstream 5.33 → 4.87 cm (tolerance 0.20 m unchanged). 10 new tests (`claslib_ssr2obs_l1cl5`, `_l1ca`, `_l1cl5_latesat`, `claslib_vrs_rtk_l1cl5` and their checks). **New tolerances:** parity with upstream 0.10 m (as the other VRS parity checks), absolute 0.085 m. New test files `ref_L6_L1CL5_VRS.nmea` (587 KB) and `brdc_0627022Q.nav` (36 KB), rebuilt by `tests/data/claslib/generate_reference_l1cl5_vrs.sh` from claslib 0.9.1. The remaining parity gap (4.67 cm, against 2.3–3.2 cm for the other VRS cases) is an ambiguity-resolution divergence in the last 20 minutes of the dataset, tracked in [#538](https://github.com/h-shiono/MRTKLIB/issues/538).

### CLAS PPP-RTK and CSSR decoding

- **PPP-RTK states kept across short correction gaps** ([#389](https://github.com/h-shiono/MRTKLIB/issues/389)). When the CLAS corrections dropped out for a few epochs while the rover still had observations (for example at an L6 handover), `ppp_rtk_pos()` counted every carrier as an outage and ran the reset-on-failure of claslib `ppprtk.c`, so the filter re-converged from scratch. Within 5 s (`CLAS_GAP_BRIDGE`) of the last measurement update, the outage counters of the observed carriers are now restored and the reset is skipped. Longer gaps are unchanged, and the status during the gap is unchanged. The 26 claslib post-processing outputs are byte-identical (without the 5 s limit, 14 changed and the F9P case misfixed). `mcla_a` RT handover: non-fix 82 → 14 epochs, fix 90.4 → 98.4 %, gate tightened to `--max-nonfix 30`. 4.9-day RT replay (416,004 epochs): `l6_merge = 1` fix 93.91 → 96.10 %, misfix > 0.3 m 2511 → 1605; `l6_merge = 0` 93.78 → 95.86 %, 1835 → 1547. The remaining `mcla_a` epochs are 2 Single ([#416](https://github.com/h-shiono/MRTKLIB/issues/416) policy) and 11 s of Float from ambiguity-resolution acceptance (#394). The other handover cases (`d9c_m`, `d9c_s`) are unchanged.
- **`l6_merge = 1` keeps fix after a single-channel pattern change** ([#390](https://github.com/h-shiono/MRTKLIB/issues/390)). When the old pattern's channel went silent, `clas_clear_current()` zeroed its facility, and `check_same_fac()` then compared facility 0 with the new channel's, found them different and re-initialized the phase biases of every satellite that changed channel. A channel without corrections in the epoch now takes its last known facility, as the stale `CurrentCSSR` entry does in claslib. `mcla_e_merge` RT handover: non-fix 5 → 0, gate tightened to 30 s / 10. The 4.9-day replay and the `l6_merge` post-processing case are unchanged.
- **Satellite health in `clas_osr_zdres()`** ([#285](https://github.com/h-shiono/MRTKLIB/issues/285)). A satellite was rejected only without an ephemeris, so an unhealthy satellite that CSSR still corrected was used in PPP-RTK and written by VRS / `ssr2obs`. The health half of claslib `satsigexclude()` is ported as `clas_osr_healthexclude()`: `svh != 0` excludes a non-QZS satellite. For QZS, bits 0x20 (L1), 0x08 (L2C) and 0x04 (L5) remove that signal, chosen by the band of the observation code because MRTKLIB orders the QZS slots L1 / L5 / L2 (claslib L1 / L2 / L5). Force-included satellites (`excluded_sats = ["+Gnn"]`) skip the check. No bundled data reaches the check with a non-zero effect, so all references are unchanged. New `utest_clas_health` and `claslib_ppp_rtk_health_gate` (health injected into a copy of the navigation file at test time).
- **SNR mask in SNR_UNIT on the CLAS PPP-RTK and VRS paths** ([#479](https://github.com/h-shiono/MRTKLIB/issues/479)). The CLAS OSR and VRS mask checks scaled `obsd_t.SNR` by claslib's 0.25 dBHz. MRTKLIB decoders store `SNR_UNIT` (0.001 dBHz), so 45 dBHz was tested as ~11,250 dBHz and the mask never rejected a satellite. Bundled outputs are byte-identical (their masks reject nothing on this data). With a 45 dBHz rover mask on 2019/239, the mean VRS satellite count goes 10.64 → 7.52. New `claslib_ppp_rtk_snrmask` and `claslib_vrs_rtk_snrmask` with `_check`.
- **SSR ionosphere compensation with two L1 signals** ([#345](https://github.com/h-shiono/MRTKLIB/issues/345)). With `iono_compensation = "ssr"` and a CSSR mask holding QZS L1C/A and L1C, `clas_osr_compensatedisp()` divided by `1 - fi^2 = 0` and dropped the satellite on a NaN. The L1–L1 pair is skipped, as claslib 0.9.0 does. 2025/022 L1C + L5: J03 used in 20 → 3375 of 3600 epochs, 2D 95 % 4.94 → 4.74 cm. All bundled configurations use `"meas"` and are unchanged. New `claslib_ppp_rtk_l1cl5_iono_ssr` with `_check`.
- **CSSR ST1 mask bounded** ([#276](https://github.com/h-shiono/MRTKLIB/issues/276)). `decode_cssr_mask()` did not check the mask: more than 64 satellites wrote past `cellmask[]` and past the stack array of every ST2–ST12 decoder, a GNSS ID given twice misaligned `cellmask[]`, and a satellite without a number indexed `dec_ssr[-1]`. Such a mask is now dropped whole (IOD invalidated, rest of the subframe skipped) with a trace level 1 message, and `svmask2sat()` is capped at `CSSR_MAX_SV`. `mrtk dump --parse` applies the same check. Real CLAS streams are unaffected. New `utest_clas_mask`.
- **No crash when the selected CLAS grid count drops** ([#481](https://github.com/h-shiono/MRTKLIB/pull/481), contributed by @hal1278). `output_selected_grid()` compared the grid identifiers up to the previous selection count, so a smaller selection read an uninitialized entry of `gridindex` (segmentation fault in `mrtk post`). The comparison now runs only when both counts are equal. Positioning is unchanged.

### Real time

- **Rover epochs with no observations skipped** ([#382](https://github.com/h-shiono/MRTKLIB/issues/382)). `mrtk run` called `rtkpos()` with `n = 0` for a rover epoch that decoded with no observations (an SBF MeasEpoch during a ~50 s signal blockage). `rtkpos()` read a stale `obs[0]` and the solution was written again under the previous epoch's time: 51 GGA at the same time. These epochs are now skipped, as `mrtk post` does, and nothing is written during the gap. New `rtkrcv_rt_empty_epoch` with `_check` (port 52022) on the new dataset `rtksvr_empty-v1` (`FUET284f_200s.sbf`, 352 KB).
- **CLAS L6 paths on the rover's own clock** ([#365](https://github.com/h-shiono/MRTKLIB/issues/365)). `decoderaw()` read the rover time from `raw[0]`, but an RTCM2/3 rover decodes into `rtcm[0]`, so with an RTCM3 rover the clock stayed at the start time. The 60 s rate limit of `STRFMT_CLAS` then held the L6 frames once they ran 60 s ahead and the corrections aged out. The rate limit, the two CLAS week anchors and the handover demux now take the clock by rover format (`rtcm[0]` for RTCM2/3, `raw[0]` otherwise). 2019/239 CLAS RT replay with the rover as RTCM3 MSM7: fix 55 → 3553 epochs, 2D 95 % 122 → 4.56 cm (BINEX rover: 4.55 cm). Raw rovers are unchanged. New `rtkrcv_rt_clas_rtcm3` with `_abs_check` (port 52023; the RTCM3 rover is converted from the bundled BINEX at test time). The MADOCA part of the issue is left to [#359](https://github.com/h-shiono/MRTKLIB/issues/359).

### Post-processing

- **Several CLAS L6D files per channel** ([#373](https://github.com/h-shiono/MRTKLIB/issues/373)). `mrtk l6extract` writes one file per L6 PRN (#362), so a channel that hands over from one QZS to another is split over two files, and `mrtk post` silently used only one file per channel. It now pre-scans the files (`src/clas/mrtk_clas_l6seq.c`) and builds the channels from their contents: with `l6_merge = 1` one channel per transmit pattern in order of first appearance, as the RT demux does; with `l6_merge = 0` all files go to channel 0. Within a channel the files are read by 30 s CSSR block in time order, and blocks that would step back in time are skipped. The new grouping applies with more than two CLAS files, two files of one pattern, or `l6_merge = 0` with two or more files; otherwise file i still goes to channel i. Unused files give a warning. The files of one run must span less than 3.5 days (ST1 carries only the time of week). New `utest_clas_l6seq` and `post_handover_*_prn` (five cases, byte-identical to the concatenated-channel runs).
- **Bias-SINEX and FCB loaded for every `-ts` / `-te` combination** ([#475](https://github.com/h-shiono/MRTKLIB/issues/475), reported by @badaboom). `postpos()` set the `.bia` / `.fcb` paths only when both `-ts` and `-te` were given. With `-ts` alone or no time limits, IGS PPP-AR loaded no phase bias and never fixed, with no message. Upstream MALIB has the same gap (fixed in v1.3.0). `igs_pppar_ge` with `-ts` only: Q=1 epochs 0 → 77, as with both limits. New `igs_pppar_ge_tsonly` with `_check`.
- **IGS PPP without GPS** ([#476](https://github.com/h-shiono/MRTKLIB/issues/476), reported by @badaboom). With precise ephemerides, `udclk_ppp()` initialized every receiver clock state from the SPP GPS clock term, which is ~0 when SPP uses no GPS satellite. On a receiver with a large clock bias every measurement was then rejected and no epoch was written (Galileo-only, or any set of systems without GPS). The clock now comes from the GPS term plus the inter-system term when SPP used no satellite of the reference group, as the broadcast / SSR branch already does. GPS-only and mixed runs are byte-identical. ECJ02 (u-blox, clock ~43 ms) Galileo-only: 0 → 119 of 119 epochs. New `igs_iflc_ppp_gal` with `_check` and the overlay `conf/igs/rnx2rtkp_iflc_galileo.toml`. **New tolerance: 0.25 m** (measured 3D 1σ 8.1 cm, 95 % 15.0 cm).

### Fixed

- **QZS-1R / QZS-6 no longer excluded as unhealthy** ([#512](https://github.com/h-shiono/MRTKLIB/issues/512), [#485](https://github.com/h-shiono/MRTKLIB/issues/485)). `satexclude()` ignored only QZS LNAV health bit 0, which it called LEX health. In IS-QZSS-PNT-006 bit 0 is L1C/B health and bit 4 is L1C/A health. The two signals are broadcast exclusively, and the bit of the one not broadcast is 1, so QZS-1R/6 (L1C/B) send 0x10 and were dropped from SPP, RTK, PPP and VRS. As in MALIB v1.3.0, the bit is now ignored when exactly one of 0x01 / 0x10 is set. 0x11 and every other bit still exclude the satellite. Live mosaic-G5 2026-07-05 (J04/J08 at 0x10), 1 h at 1 Hz: SPP GPS+QZS +2.0 satellites, 2D rms 1.19 → 1.07 m, U rms 1.36 → 1.12 m. QZS-only SPP 0 → 100 % of epochs. MADOCA-PPP kinematic +1.0 satellite, converged accuracy unchanged. Of the bundled regressions, only the `clas_l6gap` RT replays see a QZS at 0x10 (through the CLAS SPP seed), and their GGA output is identical. The PPC data carries no 0x10. `claslib_ppp_rtk_health_gate` now requires an injected 0x10 to leave the solution byte-identical. New `utest_qzs_health`.
- **RTK: no more half-cycle slip on every epoch with raw u-blox observations** ([#160](https://github.com/h-shiono/MRTKLIB/issues/160), upstream [RTKLIB #673](https://github.com/tomojitakasu/RTKLIB/issues/673), reproduced on F9P / F10N captures by @dj1711572002). `ssat[].slip[]` holds the slip and half-cycle flags of the epoch in bits 0x03 and the previous LLI of the rover and of the base in 0xC0 / 0x30. `detslp_ll()` ORed the whole observation LLI into that byte. The u-blox RXM-RAWX decoder sets `LLI_HALFS` (0x80) on every epoch while the receiver reports a half cycle subtracted from the phase. At the rover or at the base, it was read back as a previous LLI of 2, so a half-cycle slip was flagged and the ambiguity of that signal reset on every epoch. For the same reason a change to `LLI_HALFC` under 0x80 flagged no slip. Only `LLI_SLIP | LLI_HALFC` now reach the byte. This affects relative positioning in `mrtk run` with raw u-blox input. The reporter's F10N capture went from 0 to 1,326 fixed epochs of 1,800 (their measurement, the capture is not in the repository). NovAtel `LLI_HALFA` (0x40) and the RT17 encrypted-code bit (0x04) are kept out as well. They caused no slip in forward processing. RINEX and BINEX input carry none of these bits, so `mrtk post` is unchanged: on the six PPC RTK runs the fix status and satellite count of every epoch are identical, and positions differ by at most 1 mm (last printed digit), as two runs of the same binary do. New `utest_rtk_lli`.
- **RTCM3 MSM: half-cycle ambiguity indicator decoded as `LLI_HALFC`** ([#531](https://github.com/h-shiono/MRTKLIB/issues/531)). For an MSM cell with the indicator set, `save_msm_obs()` added 3 to the loss-of-lock flag. The indicator alone gave LLI 3, a slip on every epoch while it stayed set. With a loss of lock on the same epoch it gave LLI 4, which carries neither flag, so the slip was left to the other detectors and RTK took the half cycle as resolved. The LLI is now `LLI_SLIP` for a loss of lock ORed with `LLI_HALFC` for the indicator, as in demo5 since 2019 (RTKLIB 2.4.3, MALIB, MADOCALIB and claslib add 3). With MSM4 to MSM7 input:
  - RTK no longer resets the ambiguity on every epoch of a signal with the indicator set. It flags a slip when the indicator changes, in either direction, and keeps the signal out of ambiguity resolution in between.
  - PPP, PPP-RTK and VRS-RTK treat `LLI_HALFC` as a slip, as before, and now also on the epoch where a loss of lock came with the indicator.
  - SPP TDCP (opt-in, also the CLAS SPP seed) takes its slip mask from `LLI_SLIP` alone. It no longer drops an L1 phase for the indicator alone (the phase-rate check against Doppler still applies), and it now drops the epoch where a loss of lock came with the indicator.
  - `mrtk relay` re-encoding RTCM3 to RTCM3 no longer restarts the MSM lock time on every epoch with the indicator set, and no longer drops both the lock-time restart and the indicator when they coincide.
  - `mrtk convert` writes RINEX LLI 2 / 3 where it wrote 3 / 4.

  No RTCM3 file of the regression tests has the indicator set (466,900 MSM cells), so their results do not change, and the effect on a receiver's own MSM output is not measured. One hour of mosaic-G5 SBF had the half-cycle flag alone on 19 of 723,416 phase observations and together with a slip on 4. New `utest_msm_half_lli` (MSM4 to MSM7 encode / decode round trip).
- **RINEX: the slip of a blank phase carried to the next valid phase** ([#504](https://github.com/h-shiono/MRTKLIB/issues/504), reported by @njkasdasd). `decode_obsdata()` dropped a blank field together with its LLI. A receiver that flags a slip only on an epoch whose phase is empty and writes the next phase with LLI 0 (Trimble Alloy 6.40 on QZSS L6) therefore lost the slip in `mrtk post`. `LLI_SLIP` of a blank phase is now kept, and `restslips()` holds it until the next valid phase of the same signal, as `mrtk convert` already did. Of the bundled RINEX files only ECJ02 has such slips, and `igs_iflc_ppp` is byte-identical (GF / MW detection caught them on the same epoch). New `utest_t_rinex_lli`.
- **RINEX 3.05 navigation files with 3-line GLONASS records** ([#482](https://github.com/h-shiono/MRTKLIB/issues/482), reported by @njkasdasd). `readrnxnavb()` took the GLONASS record length from the header version alone. IGS `BRDC00IGS_R_20220600000_01D_MN.rnx` is labelled 3.05 but has the 3.04 layout, so the next record's epoch line was read as BROADCAST ORBIT-4: every second record was lost and the GLONASS satellites were marked unhealthy for the day. A 3.05 record now ends after three lines when the next line starts with a satellite ID (or `>`), and the ORBIT-4 fields are set only when present. Conformant files are unchanged. New `utest_t_rinex_glo305`.
- **SNR mask with no C/N0 in the observations** ([#477](https://github.com/h-shiono/MRTKLIB/issues/477), reported by @badaboom). `testsnr()` compared `SNR = 0` (no C/N0: RINEX without `S`, RTCM MSM1–3) with the mask as 0 dBHz, so with the mask on a rover RINEX without `S` lost every satellite and `mrtk post` wrote no solution. An unknown C/N0 is no longer masked, in `mrtk post` and `mrtk run`. `mrtk post` prints a warning once when the mask is on and a receiver's observations carry no C/N0. `07590920.05o` single with mask: 0 → 230 solutions. CLAS PPP-RTK outputs are byte-identical; the 2025/157 2-channel VRS case uses the observations with `SNR = 0` again (fix 98.86 → 99.86 %, 2D 95 % 8.11 → 8.02 cm). New `utest_t_snrmask`.
- **SBF QZSS SVID 188–190 decoded as J08–J10** ([#471](https://github.com/h-shiono/MRTKLIB/issues/471), [#505](https://github.com/h-shiono/MRTKLIB/pull/505) contributed by @hal1278). `svid2sat()` returned 0 for SVID 188–190, so the MeasEpoch, QZSRawL1CA and QZSNav blocks of J08–J10 (QZS-6 among them) were dropped. `mrtk convert -r sbf` of a 20 min mosaic-G5 capture now writes J08 and J09 (0 → 1185 epochs each). The `clas_l6gap` RT replays are byte-identical (their CLAS corrections cover J02 / J03 only). New `utest_sbf_qzss_svid` with two small SBF fixtures.

### Tools

- **CLAS antenna and ERP files can be regenerated** ([#478](https://github.com/h-shiono/MRTKLIB/pull/478)). claslib 0.9.1 replaced `igs14_L5copy.atx` and `igu00p01.erp` without saying how they were built. `scripts/tools/make_clas_atx.py` takes an `igs20` ANTEX and copies G02 to G05 on 12 ground antennas (on `igs20_2437.atx` the output differs from the claslib 0.9.1 file only by the satellite `BLOCK IIA` G01 entry, left out on purpose). `scripts/tools/update_igu_erp.py` extends the cumulative ERP with the 6-hourly ultra-rapid issues from BKG (`--full` gives the 36,060 epochs of claslib 0.9.1; 5 rows that do not follow the rule are documented). The provenance is in the new page `docs/design/clas-support-files.md`. The bundled test files stay the claslib 0.9.0 versions (#358).

### Tests

- **CLAS RT replay L6 tags in step with the observations** ([#515](https://github.com/h-shiono/MRTKLIB/issues/515)). The `.tag` files of `rtkrcv_rt_clas`, `rtkrcv_rt_clas_2ch(_merge)` and `rtkrcv_rt_clas_sf1gap` timed the L6 frames from the file name as a UTC hour, but the files start at the GPST hour. The L6 stream therefore lagged the BINEX observations by 20 s (2019/239), or by 18 s falling to 1 s over the hour (2025/157, from a 0.5 % tick scale), and the engine used clocks 22 s (2019) / 11 s (2025) old at the median instead of 3 s. `gen_l6_tag.py` now takes each frame's time from the CSSR ST1 epoch in the file, releases it at epoch + 1 s (as a receiver does), and writes the tag on the master tag's timeline. `--sync-tag` is now required. The `claslib_setup` fixture rebuilds the three tags of `claslib_testdata.tar.gz`. New `rtkrcv_rt_clas_tag_sync_check` replays the `strsync()` / `readfile()` timing offline (`scripts/tests/check_l6_tag_sync.py`). Fix rate (the replays repeat identically): `rt_clas` 98.19 → 98.72 %, `rt_clas_2ch` and `_2ch_merge` 98.89 → 99.36 %, epoch counts unchanged. With the tags in step, a lost subframe 1 costs no Single in `rtkrcv_rt_clas_sf1gap` (19 s before), and 17 s without the #406 fix, which the old 25 s gate let pass. `--max-single` is now 8 s. `gen_l6_tag.py` skips an ST1 whose TOW jumps back (or more than a day ahead of its frames) instead of taking it as a week rollover, which would delay every later frame by a week; the bundled tags are unchanged.
- **`assert()`-based unit tests run with their asserts** ([#277](https://github.com/h-shiono/MRTKLIB/issues/277), [#509](https://github.com/h-shiono/MRTKLIB/pull/509) contributed by @hal1278). The `t_*` unit tests check with `assert()`, which `-DNDEBUG` removed in the default `RelWithDebInfo` preset: 300 asserts in 17 of 21 tests never ran. They are now compiled with `-UNDEBUG` (the library is not). The four tests that then failed are fixed: `t_geoid` checks the embedded model only (the file models are not in the repository, #507), `t_rinex4` accepts BDS CNAV-1 IODC = IODE = 0, `t_rinex` expects 120 epochs (`DTTOL` 0.025 s) and allocates its `nav_t` on the heap (clang builds overflowed the 8 MiB stack), and `t_preceph` reads `igs20_trim.atx` from the `igs_data` fixture.
- **RT console ports** now run 52003–52023 (`rtkrcv_rt_empty_epoch` 52022, `rtkrcv_rt_clas_rtcm3` 52023).
- Suite: 220 → 271 tests.

### Documentation

- **CLAS SSR orbit / clock validity** ([#416](https://github.com/h-shiono/MRTKLIB/issues/416)). New design page `docs/design/clas-ssr-validity.md`. It records why CLAS keeps the 60 s orbit / 60 s clock age limits and the upstream orbit / clock pairing, rather than the IS-QZSS-L6 nominal validity (60 / 10 s) or the claslib limits (240 / 120 s). It includes the correction change against age on two clean hours (about 5 cm RMS at 60 s) and the probe of lossy streams. No code change.
- New design page `docs/design/clas-l6-multi-file.md` and a `docs/guide/cli.md` section: several L6D files per CLAS channel (#373). `docs/guide/configuration.md` lists the new L1C + L5 VRS configurations (#349). `docs/reference/rtkrcv-clas-realtime.md` updated for the replay tag timing (#515). `quickstart-clas.md`: refreshing the CLAS antenna / ERP files (#478); the "CLAS requires IGS14" statements are removed from `quickstart-clas.md` and `quickstart-madoca-ppp.md` (IS-QZSS-L6-008 defines ITRF2020).

### API / ABI

- **No ABI change.** No public struct changes layout.
- **API:** new `clas_l6_scan_file()`, `clas_l6_free_file()`, `clas_l6seq_build()`, `clas_l6seq_input()`, `clas_l6seq_free()` with `clas_l6blk_t`, `clas_l6file_t`, `clas_l6seg_t`, `clas_l6seq_t` (`mrtk_clas.h`, #373); `clas_osr_vrs_codes()` (`mrtk_clas.h`, #349); `mrtk_claslib_qzs_l1_priority()` (`mrtk_obs.h`, #349).
- **Behaviour:** `testsnr()` never masks an unknown C/N0 (`snr <= 0`); `satexclude()` ignores the QZS health bit of the L1 signal that is not broadcast.

## [v0.7.17] - 2026-11-07

**SouthPAN PVS.** `correction = "southpan-pvs"` runs float PPP with the PPP via SouthPAN corrections (DFMC L5 MT32 of GEO PRN 122) on GPS L1 C/A + L5 and Galileo E1 + E5a, in `mrtk post` and `mrtk run` ([#418](https://github.com/h-shiono/MRTKLIB/issues/418)). With it MRTKLIB runs all five open satellite-broadcast PPP / PPP-RTK services (QZSS CLAS, QZSS MADOCA-PPP, Galileo HAS, BeiDou PPP-B2b, SouthPAN PVS) in post-processing and in real time; a new reference page lists their capabilities ([#419](https://github.com/h-shiono/MRTKLIB/issues/419)). On ALBY (Albany) 2025-08-21, last 20 min of one hour: kinematic 6.0 cm 2D / 12.6 cm U rms, static 8.0 / 6.4 cm. SBAS messages carry their band (L1 / L5) and SBF `GEORawL5` (4021) is decoded. Fixes: SBF `GALNav` F/NAV no longer overwrites the I/NAV ephemeris; in `mrtk run`, MADOCA or RTCM3 SSR no longer overwrites Galileo HAS / PPP-B2b corrections ([#464](https://github.com/h-shiono/MRTKLIB/issues/464)); `[output] geoid_model` is read again (broken in v0.7.16). New dataset `southpan-v1`. No ABI break (`sbsmsg_t.band` uses a padding byte); new API `sbsmsgtype()`, `sbsupdatepvs()`.

### SouthPAN PVS

- **New correction source `southpan-pvs`** ([#418](https://github.com/h-shiono/MRTKLIB/issues/418)): float PPP with the PPP via SouthPAN corrections, the DFMC L5 MT32 messages of GEO PRN 122 with odd `tD/16`, on GPS L1 C/A + L5 (LNAV) and Galileo E1 + E5a (F/NAV), in `mrtk post` and `mrtk run`. The ECEF orbit / clock corrections go to the SSR store with vendor `SSR_VENDOR_PVS`. `satpos_ssr()` adds them without the radial/along/cross rotation, accepts them for 100 s from reception and removes the GPS TGD: the DFMC clock refers to the L1/L5 iono-free clock, and without it GPS-only PPP on ALBY 2025-233 has a 5.7 m vertical bias. `corr_meas()` applies no satellite bias. Needs `satellite_ephemeris = "brdc+ssrapc"`, two frequencies and the GPS L1/L5 + Galileo E1/E5a signal pairs. `brdc+ssrcom` is rejected: the corrected broadcast orbit already refers to the antenna phase centre, so the satellite antenna offset would be added twice. Ambiguity resolution, other signal pairs, a single frequency and, in `mrtk post`, backward / combined solutions (a correction is valid only after its reception) are rejected. The PVS corrections own the SSR store: in `mrtk run` MADOCA or RTCM3 SSR on the same streams is not applied, and `mrtk post` ignores `.rtcm3` and L6E files with a warning. Only PRN 122 is used: other DFMC GEOs (BDSBAS PRN 130/143/144 in Japan) send MT32 for their own service.
- **SBAS L5 messages.** `sbsmsg_t` gains `band` (`SBS_BAND_L1` / `SBS_BAND_L5`) in its padding byte, so `sizeof` is unchanged. SBF `GEORawL5` (4021) is decoded (raw return code 3, as `GEORawL1`). `sbsmsgtype()` reads the L5 type at bit 4. `sbsoutmsg()` writes it to the `.sbs` type column, so `mrtk convert -s` now also writes L5 messages, and the `.sbs` reader marks a message L5 when the type column matches the L5 field and not the L1 field, or matches both and the frame has no L1 preamble (an L5 MT0 with bits 4–13 zero; cssrlib `*_sbas.txt` files read as well). L5 messages never reach the L1 decoders (`sbsupdatecorr()` returns −1), and `mrtk post` applies them from their reception time, independent of the L1 messages of the same second. New `sbsupdatepvs()`.
- **DAS logs:** `scripts/tests/das2sbs.py` converts SouthPAN Data Access Service logs (SISNeT `*MSG` lines, SINCA) to `.sbs`. The DAS path is not validated (#462) and a real-time DAS input is not implemented.
- **Configurations:** `conf/pvs/ppp_southpan_pvs.toml` (post) and `conf/pvs/run_southpan_pvs.toml` (real time). Guide `docs/guide/quickstart-southpan-pvs.md`; design `docs/design/southpan-pvs.md`.
- **Validation** (last 20 min of one hour vs the RINEX header position): ALBY 2025-233 h kinematic 6.0 cm 2D / 12.6 cm U rms, static 8.0 / 6.4 cm, 11.7 satellites. ALIC 2025-110 f (DAS log) ends about 1 m off in MRTKLIB and in cssrlib; the reference positions agree with IGS SINEX to ~1 cm and CODE-products PPP of the same observations ends within 0.17 m, so the offset is in the DAS-logged corrections of that hour (#462).
- **Tests:** `utest_pvs`; `pvs_sbs_check`, `pvs_ppp`, `rtkrcv_pvs` on `g5p3_296u-v1` (Tokyo, out of the service area: pipeline only); new dataset `southpan-v1` (ALBY / ALIC from cssrlib-data, MIT; SouthPAN data CC BY 4.0) for `pvs_alby_kin`, `pvs_alby_static`, `pvs_alic_das2sbs`, `pvs_alic_kin`.

### Fixed

- **SBF `GALNav` (4002) F/NAV** is stored in ephemeris set 1, as `GALRawFNAV` does. It used set 0 and overwrote the I/NAV ephemeris; `mrtk convert` of a one-hour mosaic-G5 capture wrote 1 F/NAV record instead of 29.
- **Galileo I/NAV and F/NAV records of one IODnav** are no longer merged by the ephemeris de-duplication (`uniqeph()`) when they sort next to each other, which dropped one of them. With both fixes the HAS and CLAS regression outputs are bit-identical, and the MADOCA ones stay within their ≤ 6 mm run-to-run variation (fix quality unchanged); tolerances unchanged.
- **`mrtk run` with `correction = "gal-has"` or `"bds-b2b"`** no longer lets MADOCA L6E SSR (UBX / SBF L6 frames, raw L6E stream) or RTCM3 SSR overwrite the HAS / PPP-B2b corrections in `nav.ssr_ch[0]` ([#464](https://github.com/h-shiono/MRTKLIB/issues/464)), as for SouthPAN PVS. The L6 decoders deliver MADOCA frames whatever the correction source, so one mosaic-G5 SBF stream logging GALRawCNAV and QZSRawL6E switched satellites to MADOCA orbit / clock while the HAS biases were applied: a one-hour HAS replay (G5P3 2026-286 p) ended −11.8 / −0.3 / −31.1 m dENU, now −0.11 / −0.13 / −0.17 m, the same as the capture without its L6 blocks. `mrtk post` now follows the same rule: with `gal-has`, `bds-b2b` or `southpan-pvs` it ignores `.rtcm3` and L6E files with a warning, and reads a `.has` file only with `gal-has` (as `.b2b` only with `bds-b2b`).
- **`[output] geoid_model`** is read again. v0.7.16 defined the value list of the new `bds_geo_sats` option under the same macro name as the geoid model list (`GEOOPT`), so `geoid_model` was checked against the BeiDou GEO list: every value was rejected with `TOML: invalid value for output.geoid_model` and the default (`internal`) was used. The bundled configurations all set `internal`, so their output is unchanged; `egm96`, `egm08_2.5`, `egm08_1` and `gsi2000` take effect again.

### Documentation

- New reference page `docs/reference/correction-services.md`: capability matrix of the open correction services (post / real time, modes, constellations, receiver inputs, release history, regression tests) ([#419](https://github.com/h-shiono/MRTKLIB/issues/419)), linked from the README and the docs site.
- README and docs home: the introduction names all five satellite-broadcast services; "Key Architectural Overhauls" becomes "Changes from RTKLIB", with the platform statement matched to what is tested (CI on Linux without the real-time replays, full suite on macOS Apple Silicon); SouthPAN PVS no longer listed as planned; emoji removed from the README headings.
- README: the build badge shows the `build.yaml` workflow status (it was a static "success" image); the other open-source projects are linked; Known Limitations covers Galileo HAS, BeiDou PPP-B2b and SouthPAN PVS; the "Running Applications" commands run on the bundled CLAS sample; the AI-assistance statement describes the actual process (Claude Code `Co-Authored-By` trailers; the author reviews, tests and merges). The LP64 BLAS/LAPACK details move to the installation guide.

### API / ABI

- **No ABI break:** `sbsmsg_t` gains `band` in a padding byte; `sizeof` is unchanged.
- **API:** new `sbsmsgtype()`, `sbsupdatepvs()` (`mrtk_sbas.h`), `SBS_BAND_L1` / `SBS_BAND_L5`, `SSR_VENDOR_PVS`, `CORR_SOUTHPAN_PVS`.

## [v0.7.16] - 2026-11-06

**BeiDou PPP-B2b.** `correction = "bds-b2b"` runs BeiDou-only float PPP with the PPP-B2b corrections of the BDS-3 GEOs, in `mrtk post` and `mrtk run` ([#417](https://github.com/h-shiono/MRTKLIB/issues/417)). The GEOs are on C01–C04 since the April 2026 PRN reassignment (C59–C62 before) and are configured by the new `[positioning] bds_geo_sats`. In real time the B-CNAV1 ephemeris the corrections refer to comes from SBF `BDSCNav1` (4251). The decoder takes one GEO stream at a time, because the GEOs send two streams with different IOD SSR. On a 2 h live capture (Tokyo, mosaic-G5) after 60 min: static 1.8 cm 2D / 3.9 cm U rms, kinematic 15.8 / 10.8 cm, real-time replay 14.8 / 10.7 cm. Two contributed fixes: the single-frequency NavIC L5 group delay in SPP ([#384](https://github.com/h-shiono/MRTKLIB/pull/384)), and the NTRIP v2 source handshake, which sent a raw stream after advertising chunked transfer ([#385](https://github.com/h-shiono/MRTKLIB/pull/385)). New dataset `g5p3_296u-v1`, shared with the SouthPAN PVS work. ABI changes in `prcopt_t`, `raw_t` and `rtksvr_t`; new public API in `mrtk_b2b.h` and `set_bdsgeo()` / `is_bdsgeo()`.

### BeiDou PPP-B2b

- **New correction source `bds-b2b`** ([#417](https://github.com/h-shiono/MRTKLIB/issues/417)). The decoder (`src/b2b/mrtk_b2b.c`, `include/mrtklib/mrtk_b2b.h`) reads MT1–7 per BDS-SIS-ICD-PPP-B2b-1.0 with the CRC-24Q, IOD SSR, IOD Corr and IODP rules, bit-exact against cssrlib on a 2025 capture. It needs `satellite_ephemeris = "brdc+ssrapc"` (or `brdc+ssrcom`). PPP-B2b has no phase biases, so it runs as float PPP. The broadcast has no GPS code biases, so the bundled configurations use BeiDou only.
- **Post-processing.** `mrtk l6extract` writes the SBF `BDSRawB2b` (4242) frames of the GEOs to `<input-basename>.b2b` (new options `-no-b2b`, `-b2b-geo LIST`). `mrtk post` reads `.b2b` input and selects the B-CNAV1 / B-CNAV2 ephemeris (RINEX 4 `CNV1` / `CNV2`) for BeiDou, matching the correction IODN. A `.b2b` input is read only with `correction = "bds-b2b"`, so it cannot replace the corrections of another selected service. A RINEX 4 broadcast file with CNV1 records is needed (e.g. `BRD400DLR_S`); `mrtk convert` writes none.
- **Real time.** The SBF decoder stages `BDSRawB2b` messages (raw return code
  14) for the rtksvr B2b decoder. It also decodes `BDSCNav1` (4251, mosaic-G5 Firmware v1.1.0 Reference Guide pp. 245–246) into ephemeris set 1 as type CNAV-1, only while the BeiDou selection is B-CNAV. The D1/D2 record of `BDSNav` (4081) in set 0, other modes and `mrtk convert` are unchanged. `rtksvrstart()` sets the selection as `postpos()` does, and frees a B2b context left by a previous run.
- **`[positioning] bds_geo_sats`** (legacy `pos2-bdsgeo`): the BDS-3 GEO PRNs whose B2b-I frames are PPP-B2b, default `["C01-C04"]`; use `["C59-C62"]` for data before 2026-04-17. IGSO / MEO B2b-I frames (B-CNAV3 navigation) pass the same CRC and reuse message types 1/4/5, and no header bit separates them, so the GEOs cannot be told from the frames. Applied by `set_bdsopt()` together with `bds2_sats` / `bds3_igso_sats`.
- **One GEO stream at a time.** On 2026-10-23, C01–C03 sent IOD SSR 1 and C04 IOD SSR 2 with the same mask (2025-08-21: C59 / C60 and C62). The decoder takes the first GEO that sends a mask, until it is silent for 10 s, so the orbit of one stream is never combined with the clock of the other. An IOD SSR change clears every staged correction (published to the positioning channel in real time too), and a withdrawn code bias (−2048 / −2047) is removed. A code bias older than its 86400 s validity, or never received, drops the pseudorange.
- **Clock age limit 30 s for PPP-B2b** (`SSR_VENDOR_B2B`; other sources keep 60 s). The ICD's 12 s nominal validity is not usable as an age limit: live clocks arrive 6–8 s after their epoch and are renewed every 6 s.
- **Shared code** (`mrtk_eph.c`): `eph2pos()` applies the CNAV `Adot` / `ndot` terms (BDS B1C ICD Table 7-2). D1/D2 and LNAV ephemerides have both at zero, so they are unchanged. RINEX 4 CNAV records are now computed correctly in every mode. `satpos_ssr()` accepts an orbit correction up to its `udi[0]` when that exceeds 60 s, capped at 120 s (PPP-B2b orbits are valid for 96 s). Sources whose `udi[0]` is 60 s or less (MADOCA-PPP, HAS, CLAS, typical RTCM-SSR streams) keep the 60 s limit.
- **Configurations:** `conf/b2b/ppp_bds_b2b.toml` (post) and `conf/b2b/run_bds_b2b.toml` (real time), with the PRN lists for data after 2026-04-21.
- **Validation** (BeiDou-only float PPP, mosaic-G5 + TOPCON CR-G5, Tokyo, 2026-10-23 20:00–22:00 GPST, against the PPP-AR reference of the handover dataset, after 60 min, 2D rms / U rms / 3D 95 %):

  | | static | kinematic |
  |---|---|---|
  | `mrtk post` | 1.8 / 3.9 / 6.4 cm | 15.8 / 10.8 / 30.9 cm |
  | `mrtk run` replay | — | 14.8 / 10.7 / 27.9 cm |

  About 9 BeiDou satellites per epoch.

### SPP

- **NavIC L5-only group delay** ([#384](https://github.com/h-shiono/MRTKLIB/pull/384), contributed by @badaboom). `prange()` derived γ for the single-frequency NavIC TGD correction from the two observation codes. With no S-band code the second frequency was zero and the correction non-finite: an infinite residual, then NaN and an LSQ failure once a NavIC ephemeris was available. With an S-band code present, γ was the inverse of the ICD value and the correction about 20× too small. γ is now the nominal (f_S / f_L5)² of ISRO SPS ICD 1.1 §6.2.1.5 for single-frequency NavIC. The iono-free branch and other constellations are unchanged.

### Streams

- **NTRIP v2 source handshake** ([#385](https://github.com/h-shiono/MRTKLIB/pull/385), contributed by @badaboom). A caster answering the v2 `POST` with `HTTP/1.1 200 OK` matched the legacy `OK\r\n` first. The stream was then taken as v1, and the NTRIP server stream (e.g. `mrtk relay` output to a caster) sent a raw body although the request had advertised `Transfer-Encoding: chunked`. HTTP responses now stay in the HTTP parser until the headers end. Chunked output is used only after a v2 request answered with HTTP 200; a v1 `SOURCE` answered with an HTTP status line stays raw. Bare `OK` / `ICY 200 OK` stay v1.

### Build

- `mrtklib` links the thread library (`Threads::Threads`, PUBLIC). The stream code calls `pthread_create`, and with glibc < 2.34 the utests that pull it in through the static library did not link (#385 review).

### Tests and test data

- **New dataset `g5p3_296u-v1`** (9.2 MB): one hour of the kubolab mosaic-G5 capture of 2026-10-23 (19:59:30–21:00 GPST), with GEO `BDSRawB2b`, `BDSCNav1`, SouthPAN `GEORawL5` PRN 122 (for v0.7.17) and a RINEX 4 navigation file cut from BRD400DLR. Built reproducibly by `scripts/tests/make_g5p3_296u_fixture.py`; see `tests/data/g5p3_296u/README.md`.
- New tests: `b2b_extract`, `b2b_convert`, `b2b_ppp`, `b2b_ppp_check`, `rtkrcv_b2b`, `rtkrcv_b2b_check` (replay at ×20, ~190 s). The gates catch regressions, not the service accuracy (performance baseline: [#457](https://github.com/h-shiono/MRTKLIB/issues/457)).
- New unit tests: `utest_b2b` (decoder, GEO list, a real `BDSCNav1` block against BRD400DLR CNV1, IOD SSR change, withdrawn bias, GEO stream lock), `utest_navic_l5_tgd` (#384) and `utest_ntrip_server_response` (#385).

### Documentation

- New guide: Quick Start: BeiDou PPP-B2b.
- BeiDou PRN Reassignment guide: `bds_geo_sats`.
- Design document `docs/design/bds-b2b.md` updated for the real-time path, the GEO PRNs and the two streams.
- Configuration reference: `bds_geo_sats`.

### API / ABI

- **ABI:** `prcopt_t` gains `bdsgeo[256]` (appended). `raw_t` gains `b2b_msg[61]`, `b2b_prn` and `b2b_time`. `rtksvr_t` gains `b2b`.
- **API:** new `b2b_new()`, `b2b_free()`, `b2b_input_msg()`, `b2b_input_file()`, `b2b_sel_biascode()` (`mrtk_b2b.h`), `set_bdsgeo()`, `is_bdsgeo()`; `SSR_VENDOR_B2B`; `input_raw()` return code 14.

## [v0.7.15] - 2026-11-06

**CLAS real-time robustness, part 2: phase-bias discontinuities, L6 channel management and partial-AR integrity.** PPP-RTK honours the CSSR phase discontinuity indicator, the leading cause of Single epochs in 5.9 days of live data (#393). With `l6_merge`, a channel resuming across a GPS week rollover no longer stops the corrections until restart (#436), and a silent channel no longer counts as a correction source (#443). A single-channel L6 lock moves from a degraded PRN to a clean one (#414). Partial AR restores a satellite's pre-trial valid flags (#413), and VRS-RTK partial AR no longer writes `rtk->ssat[-1]` (#412). MADOCA-PPP L6E / L6D-iono messages are no longer decoded across a lost frame (#363). `mrtk cssr2rtcm3` bridges a lost correction set with the last good one, outputs the latest PVT epoch, and takes SBF input only (**breaking CLI change**: raw L6 input, `-2ch` and `-pos` removed) (#442). The NMEA GGA station id names the CLAS L6 source. RT replay tests run concurrently, each in its own working directory (#448). claslib post-processing is byte-identical except `st12` / `l1cl5` (< 0.1 mm, #393); VRS-RTK, `ssr2obs` and `ssr2osr` are byte-identical. ABI changes in `clas_ctx_t`, `clas_l6buf_t`, `clas_bias_bank_t`, `clas_corr_t`, `clas_clock_bank_t`, `sol_t`, `solopt_t` and `mdcl6d_t`; API changes in `clas_route_l6frame()` and `decode_qzss_l6frame()`. The
#381 reset loop is gone on current data without a change of its own (fixed by
the v0.7.14 #363 fix).

### CLAS

- **Real-time L6 demux leaves a degraded PRN** ([#414](https://github.com/h-shiono/MRTKLIB/issues/414)). A CLAS channel stays locked to one QZS PRN and released the lock only after that PRN had been silent for 10 s. A PRN that degrades at low elevation keeps sending some frames while others fail RS decoding, so the lock was kept, no subframe was complete, and PPP-RTK fell to Single when the corrections aged out, while the other CLAS PRNs were clean. `clas_route_l6frame()` now tracks the subframe completeness of every CLAS PRN from the receiver frame time tags. When the locked PRN has delivered no complete subframe for more than 10 s (`CLAS_L6_DEGRADE_TIMEOUT`) and another PRN has delivered two complete subframes in a row (`CLAS_L6_CLEAN_NSF`), the channel moves to that PRN at the first frame of its next subframe, so the subframe assembly restarts cleanly. The silence timeout is unchanged, and a degraded lock is kept if no other PRN is clean. RT replay of a mosaic-G5 capture (2026-10-23 → 10-28, network 7, `l6_merge = 0`) with the lock started on the PRN that degrades: at 2026-10-26 20:47 UTC the 47 Single epochs (correction age up to 83 s) are gone, and the solution stays Fix (age ≤ 28 s). Nine more windows set up the same way (lock forced at the start onto the PRN 194 or 196 that degrades later): Single epochs 1022 → 611, misfixes 247 → 168, no window worse. The setting-satellite handovers also relock earlier, without waiting 10 s of silence. The full 4.9-day replay keeps its fix rate (93.74 % → 93.78 %); Single epochs 7312 → 7254, Fix→Single events 866 → 872, misfixes 1840 (unchanged). The demux now relocks at four handovers of a setting satellite during its degradation (30–75 s of lost corrections before). Of the +6 Fix→Single events, +4 are in days whose lock sequence is identical in both builds (RT replay timing); +2 are on 2026-10-24, when the new build moved from a degraded 199 to 194, which later lost single frames that 196 / 199 did not. The candidate is the first qualifying PRN, not the best one. API change: the function takes the L6 header and the frame time tag (`const l6_header_t*`, `double tag`) instead of the PRN and pattern. ABI change: `clas_ctx_t` gains `l6sfok_time[]` and `l6health[]`.
- **`l6_merge = 1` no longer counts a silent L6 channel as a correction source** ([#443](https://github.com/h-shiono/MRTKLIB/issues/443)). In real time the merge channels are keyed by transmit pattern. When the only PRN of one pattern sets or is not yet steadily received, that channel has no source, but its bank lookup in `ppp_rtk_pos()` still succeeded: first at the observation time within the 180 s orbit age, then at the `l6buf[ch].time` fallback, which stays at the time of the last frame. When the live channel then lost a subframe at an input gap (#363), the silent channel still counted, so the BackupCSSR bridge was not used and the live channel's set was cleared. The silent channel's troposphere was too old, and PPP-RTK fell to Single for ~17 s, where `l6_merge = 0` kept Fix. A merge channel whose locked PRN has sent no frame for more than `CLAS_L6_RELOCK_TIMEOUT` (`clas_l6_silent()`) is now skipped, and merge falls back to single-channel behaviour. RT replay of a mosaic-G5 capture (2026-10-23 → 10-28, network 7, `l6_merge = 1`): on 2026-10-27, while PRN 194 (the only pattern-1 PRN) was lost, 20:45–21:23 UTC Single epochs 168 → 6. Over 4.9 days, Fix→Single events 875 → 860 (`l6_merge = 0`: 872), Single epochs 7123 → 6900, fix rate 93.80 % → 93.90 %, Fix epochs with a horizontal error > 0.3 m unchanged (2511). All 16 Fix→Single events that only `l6_merge = 1` had are gone. The one new event (10-27 22:58) is part of the same Single period as in the baseline, which started 30 s earlier. Post-processing and `l6_merge = 0` are unaffected: only the RT demux sets the lock time.
- **`l6_merge = 1`: a BackupCSSR restore no longer applies the stale set of a channel without a usable backup.** When both merge channels fail to supply corrections in an epoch (or the grid lookup fails), PPP-RTK restores the last good set of each channel whose backup is usable. A channel whose backup was skipped, because its facility had changed since (new in this release, #442) or because the backup was older than 180 s, kept its `current` set from an earlier epoch, since a failed bank fetch leaves it untouched, and that set was then applied to `nav->ssr_ch`: after a facility change, the previous facility's corrections. The skipped channel is now cleared, as a channel that fails a normal fetch already is. `l6_merge = 0`, `mrtk cssr2rtcm3`, `ssr2obs` and `ssr2osr` are not affected (one channel: no restore without a usable backup). New case (8) in `utest_clas_bank` (fails without the fix). Reported in a cross-review of the release candidate.
- **Partial AR restores a satellite as it was before the trial exclusion** ([#413](https://github.com/h-shiono/MRTKLIB/issues/413)). Both CLAS engines try excluding one satellite at a time; after a failed trial they set every frequency of it valid, so a frequency that was invalid before the trial (one is allowed per candidate) became valid for the rest of the epoch. The pre-trial `vsat[]` is now saved and restored. This happens often (claslib regressions: 0–985 times per PPP-RTK run, 66–197 per VRS run), but every claslib PPP-RTK / VRS NMEA output and the six PPC CLAS runs are byte-identical; only the per-satellite valid flags in the `.stat` output change. Upstream claslib 0.9.0 has the same behaviour.
- **VRS-RTK partial AR no longer writes `rtk->ssat[-1]`** ([#412](https://github.com/h-shiono/MRTKLIB/issues/412)). When no trial exclusion gave a ratio, the partial-AR loop in `mrtk_vrs.c` cleared `vsat[]` of satellite index −1, overwriting the end of `ambc[MAXSAT-1]` in `rtk_t`. This happened in every claslib VRS regression (20 times per run, at the start-up epochs). The loop now stops when nothing can be excluded; the remaining iterations would only have repeated the same trials. The PPP-RTK engine already had the guard. Upstream claslib 0.9.0 has the same defect in both engines. VRS-RTK and `ssr2obs` outputs are byte-identical.
- **PPP-RTK honours the CSSR phase discontinuity indicator** ([#393](https://github.com/h-shiono/MRTKLIB/issues/393)). CLAS advances the 2-bit indicator of a signal in ST5 / ST6 when its phase bias steps. The decoder read it, but the bias bank, `clas_corr_t` and `clas_update_global()` dropped it (upstream claslib ignores it too). The filter therefore kept ambiguities estimated against the old bias. When CLAS stepped the network phase biases of every satellite at once, all phase residuals (0.5–1.5 m) were rejected and the epoch fell to Single, then again when the biases stepped back. In 5.9 days of live data from a receiver in network 7 this happened about 2.9 times a day and was the leading cause of Single epochs. The network (ST6) and global (ST5) indicators now travel with the phase bias to `nav->ssr_ch[].discnt`. `ppp_rtk_pos()` compares them per L6 channel, satellite and frequency after the epoch's corrections are applied, and re-initializes the phase bias state of each signal whose indicator changed. RT replay of the two issue captures (mosaic-G5, 2026-10-24 01:00:30 / 07:30:30 GPST): the two Single epochs of each event are gone, the solution stays Float through both bias steps and re-fixes at the same epoch as before (event 1: 2 epochs earlier); the re-fix still waits for the step back 30 s later. claslib post-processing: 8 of 10 PP outputs byte-identical; `st12` and `l1cl5` (single-satellite indicator changes) move by < 0.1 mm 3D RMS with unchanged fix rate. VRS-RTK, `ssr2obs` and `ssr2osr` are byte-identical.
- `clas_bias_bank_t` and `clas_corr_t` gain `discnt[MAXSAT][MAXCODE]` (ABI change, +9.4 KB each with the default preset, +0.3 MB per L6 channel bank); new API `clas_osr_bias_smode()`.
- **The NMEA GGA station id now names the CLAS L6 source of the solution.** In PPP-RTK mode, GGA field 14 (differential reference station id, until now always `0000`) carries `P1*100 + P2*10 + F`, within the NMEA range 0000–1023: `P1`/`P2` = L6 PRN − 192 of channel 1/2 (0 when the channel carries no corrections), `F` = facility id + 1, or 9 when the two `l6_merge` channels carry different facilities. Examples: `0201` = 1 ch, PRN 194, facility 1; `0243` = PRN 194 + 196 merged, facility 3; `0000` = no CLAS corrections (Single). The PRN is the one that delivered the clock set in use, so a QZSS handover or a facility switch is visible in the NMEA alone. The facility is the pattern-normalized id, not the raw header bits, which differ between transmit patterns for the same facility. On by default; `[output] clas_nmea_source_id = false` writes `0000` again. VRS-RTK is not covered, and the GGA that `mrtk run` sends to an NTRIP caster still writes `0000`. No positioning change.
- `sol_t`, `solopt_t`, `clas_clock_bank_t` and `clas_corr_t` gain fields (ABI change); new API `clas_nmea_refid()`.
- **Real-time `l6_merge`: a channel resuming across a GPS week rollover no longer stops the CLAS corrections until restart** ([#436](https://github.com/h-shiono/MRTKLIB/issues/436)). CSSR messages carry the time of week only, and the decoder follows the week from each subtype's TOW sequence. That state (`week_ref`, `tow_ref`) was shared by both channels, whereas upstream keeps it per L6 stream. A channel silent across the rollover resumes with the previous week's `tow0`, so its first clock before an ST1 is dated near the end of that week. The next clock of the other channel then looked like a rollover, and the shared week moved one week ahead. Every clock was then newer than the observation time and never found again (`clock not found`), so the output stayed Single. The state is now per channel, in `clas_l6buf_t`. On the 5.9-day live mosaic-G5 RT replay with `l6_merge = 1`, the fix rate goes 38.85 % → 98.95 % (Single 308,884 → 166 epochs; 98.87 % without merge). With `l6_merge = 0` and in claslib post-processing the output is byte-identical. New API `clas_set_week_ref()` / `clas_week_ref_isset()`. `week_ref`, `tow_ref` and the unused `obs_ref` leave `clas_ctx_t` (API/ABI change). The week is set once, at startup, so a channel first received after a later rollover has no earlier TOW to detect it from: its first ST1 now takes the week of the channel already decoding (Greptile #454).

### MADOCA-PPP

- **Real-time L6E and L6D-iono messages are no longer decoded across a lost frame** ([#363](https://github.com/h-shiono/MRTKLIB/issues/363), the MADOCA side of the v0.7.14 CLAS fix). The decoders assemble a message from the frames after its subframe indicator and never checked that they were consecutive. When a receiver input loss of 1–2 s took the last frame of one message and the head of the next, the next message's second frame completed the first one, which was then decoded from shifted bits. On 5.9 days of mosaic-G5 SBF this happened 158–359 times per L6E PRN and 53 times on L6D PRN 200, in almost every hour. The SBF / UBX decoders now pass the receiver frame time to the L6E decoder (`decode_qzss_l6frame()`) and `rtksvr` passes it to the L6D-iono decoder (`mdcl6d_t.ftag`); a frame that continues a message but does not follow the previous frame by 1 s discards the message until the next subframe indicator. Every MADOCA-PPP message starts with one and QZNMA frames on the same PRN fall between messages, so a clean stream decodes as before. RT replay of four 2-hour windows (`qzs-madoca-ppp` preset, PPP-AR + L6D iono, first 30 min excluded): the metre-level excursions that followed a shifted decode by 4–6 s are gone (maximum horizontal / vertical error 2.34 / 4.41 m → 0.09 / 0.20 m over all windows); H95 improves in 3 of 4 windows (e.g. 10.1 → 4.0 cm) and the fix rate changes by +13.4, +1.6, +1.4 and −3.4 pt. `.l6e` / `.l6d` files and L6E streams carry no frame time and decode as before; MADOCA post-processing is byte-identical. API change: `decode_qzss_l6frame()` gains a `tag` argument, new `set_mcssr_ftag()`, `mdcl6d_t` gains `ftag`.

### cssr2rtcm3

- **OSR corrections bridge a lost correction set with the last good one** ([#442](https://github.com/h-shiono/MRTKLIB/issues/442)). `clas_ssr2osr()` (`mrtk cssr2rtcm3`, `mrtk ssr2obs`, `mrtk ssr2osr`) produced no output for an epoch whose grid or complete correction set was not available. This happens, for example, when the #363 frame-time check discards a subframe after a lost L6 frame. Upstream claslib `cssr2osr.c` and the MRTKLIB PPP-RTK engine (v0.7.4) instead use the last good set (BackupCSSR) for up to 180 s; the OSR path had lost this in the port. It now does the same, single-channel. On `clas_l6gap-v1` the converter outputs 1164 instead of 1067 epochs, and its five outages of 13–33 s are gone. Through `mrtk post` VRS-RTK with the rover observations of the same capture, Fix goes 96.5 % → 99.5 % (Float 35 → 5 epochs), 2D95 stays 3.0 cm, no misfix, and the former outage windows stay Fix (maximum horizontal error 20.2 → 2.8 cm). On a 4.9-day replay of a live SBF capture, converter output availability goes 92.30 % → 95.82 % (outages 2809 → 1408, 32266 → 17779 s; sub-10 s outages 807 → 36). claslib `ssr2obs` / `ssr2osr` regression outputs are byte-identical (the path does not fire on the bundled data). A backup is no longer restored after an L6 facility change: the change clears the correction bank but not the backup, so the previous facility's orbit, bias and atmosphere were combined with a clock from the new facility's bank. This also applies to PPP-RTK, which shares the backup (upstream claslib has the same gap). New test `cssr2rtcm3_clas_l6gap` gates the converter on `clas_l6gap-v1` (at least 1150 epochs, no interval over 5 s; 1067 epochs and 33 s without the bridge).

- **Raw L6 input removed; `mrtk cssr2rtcm3` takes SBF only** ([#442](https://github.com/h-shiono/MRTKLIB/issues/442)). Breaking CLI change: `-in` must be `sbf://URI`, and `-2ch` / `-pos` are gone. These now exit with an error that points to `sbf://`. The raw L6 path (`-in` without `sbf://`, a second L6 stream on `-2ch`, position from NMEA GGA on `-pos`) had emitted no RTCM3 since v0.6.5: output is triggered by the SBF PVT block (95d58ca), which that path never received. On the `clas_l6gap-v1` window the SBF input gives 1067 epochs and the same L6D frames as a raw `.l6d` file give none. A raw L6 byte stream also carries no frame time, so the #363 check for a frame lost inside a subframe (`clas_set_l6tag()`) cannot work on it. `-nav` is optional (bootstrap before the SBF navigation data arrives), and the CSSR week reference always comes from the first SBF time stamp. SBF output on `clas_l6gap-v1` is byte-identical.

- **Output epoch follows the receiver instead of stepping behind after input gaps** ([#442](https://github.com/h-shiono/MRTKLIB/issues/442)). The converter output at most one epoch per read, one interval after the last one. After an input gap it therefore produced virtual observations for past epochs, 2–10 s behind the receiver, and when the lag passed 10 s it reset and the output time jumped forward by 10 s or more. That explains the 10–19 s output gaps that remained after the BackupCSSR bridge (29 resets = 29 gaps on three hours of a live capture). The epoch is now the time of the latest valid PVT, saved when the PVT block is decoded (`raw->time` moves with every SBF block), truncated to the `-t` grid in GPS week seconds (`-t` must be > 0). A PVT on or before the last output epoch (duplicate or backward time) is skipped and counted as `stale`; the 10 s reset is gone. On a 4.9-day replay of a live SBF capture, output gaps of 10–19 s go 1276 → 132 and outage time 17779 → 9206 s. Counted against the seconds in which the receiver had a valid PVT (days 296–298), the output covers 97.8–98.3 % instead of 95.4–96.2 %, and no epoch is output at a second without a PVT (the old scheduler output 1054–2079 a day). The remaining ≥ 10 s gaps on day 297 (60) all follow an input loss within 30 s and are OSR failures after a discarded subframe (#363), not the scheduler. On `clas_l6gap-v1`: 1162 epochs, longest interval 3 s (was 11 s), output epoch = PVT second. `mrtk post` VRS-RTK on that window is unchanged within noise (Fix 98.5 → 98.1 %, 2D95 3.0 → 3.1 cm), because post-processing pairs base and rover by time and does not see the delay. In a real-time replay (`mrtk run` VRS-RTK fed by the converter at ×1, rtkrcv started first) on three hours of the live capture, the age of differential goes from a mean of about 6 s (p95 11 s) to 1.1 s (p95 4 s), while Fix (95.0 → 94.4 %) and the fixed-solution scatter (2D95 16.8 → 17.1 cm) stay within run-to-run noise. The late output therefore did not limit RT positioning on this data, and the post-processing / RT Fix gap of #97 / #98 is not explained by it. New unit test `utest_cssr2rtcm3_sched` (grid, gaps, duplicate / backward PVT, week rollover, `-t 5` / `-t 0.5`); `cssr2rtcm3_clas_l6gap` also checks that the RTCM3 MSM epochs equal the logged epochs, increase strictly and lie within one interval before their PVT, and gains a `-t 5` variant.

### Tests and test data

- RT replay tests run each `mrtk run` in its own empty working directory. `mrtk run` reads `rtkrcv.nav` from its working directory at start and rewrites it at exit, and all replays shared the source tree as working directory, so each one started with the broadcast ephemerides the previous one had left (the test order decided the initial navigation data), and concurrent replays would race on the file.
- RT replay tests run concurrently: the `rtkrcv_port` resource lock and `RUN_SERIAL` on the handover / L6-gap replays are removed (each replay already has its own console port). The replays mostly sleep (~6 % CPU), so they were the whole wall time of a run: full suite on 8 cores 2281 s → 476–482 s at `-j16` (3 runs, all passing). Every RT output keeps the serial run's epoch count, first / last epoch and maximum gap, and all but one keep its fix share. `rtkrcv_rt_clas_sf1gap` re-fixes ~150 s later after one long float stretch (16:40:49, fix share 32.7 → 27.7–28.4 %): that epoch is a marginal AR decision that load alone moves (8 busy cores and a single replay reproduce it), and the test gates the subframe-1 recovery, which is unchanged: the same three loss events are evaluated in every run (Single 18–19 s, limit 25 s), and with the #406 fix disabled the check still fails all three at `-j16`. `-j24` oversubscribes the host and `rtkrcv_rt` drops epochs, so the documented default is `-j16` on this 8-core host. CI is unchanged (`-j4 -LE realtime`). No change to the positioning algorithms; RT replay results can differ under load as above.

### Documentation

- BeiDou PRN reassignment guide: cites the official China Satellite Navigation Office table (2026-03-20), adds the GEO orbital slots and the C59 ↔ C62 swap of 2026-03-31 that matters for PRN-based GEO matching (PR #440).
- `docs/reference/icd/`: the ICD catalog is grouped by issuer, lists the newly held documents (IS-QZSS-PNT-006, MDC-005 / SAS-002 drafts, Galileo OSNMA, SouthPAN SDDs, RINEX 3.01–4.02), and `.gitignore` now covers PDFs in the issuer subdirectories (PR #441).

## [v0.7.14] - 2026-11-02

**CLAS real-time robustness: L6 frame losses and the two-channel merge.** Four real-time CLAS PPP-RTK faults found on live mosaic-G5 data are fixed. A lost subframe 1 no longer costs ~17 s of Single (#406). A lost L6 frame inside a subframe is detected from the receiver frame time and the subframe discarded, instead of decoding shifted bits as garbage corrections that drove metre-level Float, false fixes and the #381 reset loop (#363); the ST1 mask width check, wrong in the same way in upstream claslib since 0.8.0, is fixed for this. A lost top-of-hour ST1 no longer dates the following messages one hour old (#392). With `l6_merge`, an epoch in which one channel already carries the new clock no longer finds no reference satellite (#380). claslib post-processing is byte-identical. `raw_t` and `clas_l6buf_t` gain fields (ABI change); new API `clas_set_l6tag()`. New dataset `clas_l6gap-v1`.

### CLAS

- **Losing subframe 1 of a CLAS frame no longer costs ~17 s of Single** ([#406](https://github.com/h-shiono/MRTKLIB/issues/406), [#242](https://github.com/h-shiono/MRTKLIB/issues/242)). Subframe 1 carries the only code bias (ST4) of networks whose ST6 is phase-only. When it was lost for frame T, the correction set for T+30 looked for a code bias no newer than the phase bias T, found T−30 (past its 60 s validity) and failed, so PPP-RTK fell back to the previous set, whose orbit had expired, until the next network phase bias (~T+47). The code bias of frame T+30 is now used, as the existing consistency check (code bias up to 30 s newer than phase bias) allows, and the OSR check accepts the same window. On three hours of live mosaic-G5 replay, 13 of 15 such outages shrink from 17 s to 1–3 s (the orbit T−30 itself expires at T+31); the other two had no valid corrections (IOD SSR change in the lost mask, consecutive losses). Output on loss-free data is byte-identical. Upstream claslib has the same lookup. New tests `utest_clas_bank` and `rtkrcv_rt_clas_sf1gap`. The correction set now pairs code and phase biases by signal, not by bank slot: a slot order follows the mask of its own epoch, so a code bias from another mask (newer here, or up to 30 s older as upstream allows) could be applied to a different signal. Output on the replayed data is byte-identical.
- **A CLAS L6 frame lost inside a subframe no longer decodes as shifted bits** ([#363](https://github.com/h-shiono/MRTKLIB/issues/363)). The subframe is assembled by counting frames after the subframe indicator, and the L6 header has no frame counter, so after a lost frame (RS failure or a 1–2 s input loss) the following frames were appended at the wrong offset. The garbage that decoded from them, such as STEC of several hundred TECU or code biases metres off, drove the #381 reset loop, metre-level Float and false fixes. The receiver time of each frame (SBF QZSRawL6 TOW, UBX-RXM-QZSSL6 time tag) is now passed to the CLAS decoder through the new `clas_set_l6tag()`, and the rest of a subframe with a frame missing is discarded. Raw L6 byte streams and files carry no time and are unchanged. Two fixes were needed for this to pay off:
  - The ST1 mask width check counted the header from the wrong bit and read ngnss from the satellite mask, and for a GNSS with a cell mask it read the satellite and signal masks again from the cell-mask bits. A mask that fits in the first frame waited for the second one, and a frame lost right after it cost the whole mask. It is now decoded from the first frame. Upstream claslib has had the same check since 0.8.0 (0.7.5 was right).
  - When the code bias was lost in two consecutive frames, no code bias older than the phase bias was left and the correction set failed before the #406 substitution of the next one was reached; it now substitutes in that case too.

  On three hours of live mosaic-G5 replay: Fix 92.2 % → 98.4 % (hour with five #381 loops; Float max error 58 m → 0.16 m) and 90.1 % → 92.5 % with 42 false fixes over 30 cm → 0 (Float max 5.4 m → 0.20 m); the third hour has no such loss and is byte-identical. Where subframe 1 was damaged in two consecutive frames, the solution is now Single for ~30 s while no code bias within its 60 s validity exists, instead of a metre-off Float. claslib post-processing (no time tags) is byte-identical.
- **Losing the ST1 mask at the top of the hour no longer dates the CSSR messages one hour old** ([#392](https://github.com/h-shiono/MRTKLIB/issues/392)). ST2–ST12 carry only the hourly epoch, and the full TOW base advanced only on ST1. An hourly epoch more than 30 min older than the last decoded one now advances the base by an hour (and wraps at the end of the week). Without this, the #406 recovery cannot apply at the top of the hour. Covered by unit tests only: none of the replayed hours has a loss at the hour top.
- **With `l6_merge`, an epoch where one L6 channel is one clock update behind no longer drops to Single** ([#380](https://github.com/h-shiono/MRTKLIB/issues/380)). The real-time reference-satellite search took ch0 whenever ch0 was valid and skipped the satellite if ch0's clock was 5 s old, without trying ch1. When the other channel's frame with the new clock was decoded first, no reference satellite was found ("no double-differenced residual"): 2 epochs of Single and a Float re-convergence. The first channel that is both valid and fresh is now used; the 5 s threshold is unchanged. On a 1-hour live mosaic-G5 replay (simpleRTK4 Pro), `l6_merge = 1` goes from 97.48 % to 99.07 % Fix, the same as `l6_merge = 0`, which is byte-identical. Post-processing reads both channels ahead and is unaffected. No regression test: the race reproduced only on the full-rate capture from its start, not on shorter or block-filtered slices.
- New tests `utest_clas_l6` (frame continuity with synthetic and captured frames, hourly and weekly epoch wrap) and `rtkrcv_clas_l6gap_{nomerge,merge}` (RT replay of 20 min of the live capture, dataset `clas_l6gap-v1`: Fix and Float within 1 m, fix rate ≥ 95 %; the old decoder had Float at 6–27 m). ABI: `raw_t` gains `l6tag`, `clas_l6buf_t` gains `ftag`, `ftag_last` and `tow_last`.

## [v0.7.13] - 2026-10-31

**MADOCALIB 2.2 sync: the BeiDou PRN reassignment.** Between 2026-04-10 and 04-21 BeiDou moved BDS-3 satellites onto PRN 1–18 and the BDS-3 IGSO satellites from C38–C40 to C06–C08; MRTKLIB treated every PRN below 19 as BDS-2. The BDS-2 / BDS-3 split is now configured — `[positioning] bds2_sats` and `[ambiguity_resolution] bds3_igso_sats`, defaults as MADOCALIB 2.2 (no BDS-2, IGSO C06–C08), with a warning when BeiDou is enabled and `bds2_sats` is absent — and the MADOCA-PPP decoder reads BDS-3 satellites sent in GNSS ID 3 with the BDS-3 signal table (IS-QZSS-MDC-005) ([#401](https://github.com/h-shiono/MRTKLIB/issues/401)). **Configurations that enable BeiDou should set `bds2_sats`** (`["C09", "C10"]` after 2026-04-21, `["C01-C18"]` before 2026-04-10); bundled configurations are pinned to their data. `prcopt_t` gains three fields (ABI change). Also: three MADOCA ST4 / ST5 decoder faults (two still present in MADOCALIB 2.2), `mrtk bias -bds2prn` (#403), and an MDC-005 regression on the MADOCALIB 2.2 sample.

### MADOCA-PPP

- **IS-QZSS-MDC-005: BeiDou signal masks in GNSS ID 3** (MADOCALIB 2.2, [#401](https://github.com/h-shiono/MRTKLIB/issues/401)). Since the BeiDou PRN reassignment of April 2026, MDC-005 may send BDS-3 satellites on PRN 1–18 in GNSS ID 3; their code / phase biases are now read with the BDS-3 (GNSS ID 7) signal table. A signal mask bit undefined in the table in use is skipped. Before, it indexed `cbias[-1]` / `pbias[-1]` (an out-of-bounds stack write, confirmed under ASan).
- **ST4 / ST5 cell mask kept in step after a skipped cell.** A cell skipped as undefined (or for an unsupported satellite) left the cell-mask cursor on that cell; with a sparse cell mask the decoder then read a bias for an absent cell and every later bias of the message was shifted. MADOCALIB 2.2 has the same loop; MRTKLIB now advances the cursor on every cell. No change on the bundled data (outputs byte-identical).
- **ST4 / ST5 no longer store biases for an unsupported satellite** ([#402](https://github.com/h-shiono/MRTKLIB/issues/402)). A masked satellite that `satno()` rejects (sat 0, e.g. a GPS PRN above 32) had its code / phase biases written to `ssr[-1]`, over the `rtcm_t` members before `ssr[]`. Its cells are still read, then skipped, as ST2 / ST3 / ST7 already did. Inherited from MADOCALIB (2.1 and 2.2).

### BeiDou PRN reassignment

- **BDS-2 / BDS-3 classification of PRN 1–18 is now configured, not inferred from the PRN** (MADOCALIB 2.2, [#401](https://github.com/h-shiono/MRTKLIB/issues/401)). Between 2026-04-10 and 04-21 BeiDou moved BDS-3 satellites onto PRN 1–18 (C01–C08, C11–C14). Two BDS-2 IGSO satellites remain, on C09 and C10. The BDS-3 IGSO satellites moved from C38–C40 to C06–C08, and C38–C40 are now MEO. MRTKLIB treated every PRN below 19 as BDS-2, so current data used the wrong signal model, clock group and PPP-AR grouping for those satellites.
  - New `[positioning] bds2_sats` (legacy `pos2-bds2prn`): the BDS-2 satellites in PRN 1–18. Default: none (as MADOCALIB 2.2).
  - New `[ambiguity_resolution] bds3_igso_sats` (legacy `pos2-bds3igso`): the BDS-3 IGSO satellites, which PPP-AR never takes as the reference. Default `C06-C08`; it replaces the hard-coded C38–C40.
  - `mrtk post` and `mrtk run` warn when BeiDou is enabled and `bds2_sats` is not set. `bds2_sats = []` states "no BDS-2" and silences the warning. A malformed entry (`C09x`, `C09-C10-C11`) or a list longer than 255 characters is rejected with a warning, not partly applied (`mrtk bias -bds2prn`: a list over 1023 characters is an error).
  - Bundled configurations are pinned to their data. Pre-reassignment data (MADOCALIB 2.0 sample, PPC / GSDC benchmarks) uses `C01-C18` / `C38-C40`; live and post-April data uses `C09, C10`.
  - `mrtk bias` gains `-bds2prn LIST` (`--bds2-sats`; the name of MADOCALIB 2.2's `cssr2ssr` option), since it reads no configuration file ([#403](https://github.com/h-shiono/MRTKLIB/issues/403)). Without it, PRN 1–18 is all BDS-3 and a warning is printed.
  - New guide: [BeiDou PRN Reassignment](docs/guide/beidou-prn-reassignment.md).

  **Migration.** If your configuration enables BeiDou, add `bds2_sats`: `["C09", "C10"]` for data after 2026-04-21, `["C01-C18"]` (plus `bds3_igso_sats = ["C38-C40"]` for PPP-AR) for data before 2026-04-10. `prcopt_t` gains `bds2prn`, `bds3igso` and `bds2prn_set` (appended; ABI change for external drivers). New API: `set_bds2prn()`, `is_bds2prn()`, `set_bds3igso()`, `is_bds3igso()`, `bds_gen()`, `set_bdsopt()`.

### Tests and test data

- MDC-005 regression: MADOCALIB 2.2 sample (MIZU 2026/03/28, L6E PRN 207), new dataset `madocalib_mdc005-v1`. PPP and PPP-AR are checked for parity with upstream 2.2 (the internal-LU build is bit-identical to upstream on the same platform) and for absolute accuracy against the IGS week-2411 SINEX. Parity tolerances: PPP 0.16 m, PPP-AR 0.090 m. The references are macOS upstream output; upstream built on Linux differs from them by up to 3D RMS 12.07 cm (PPP float, still converging), so the tolerances cover the platform difference and the absolute checks gate accuracy. Plus `utest_mcssr_bd3`, a synthetic ST1/ST4/ST5 message that covers the undefined-bit skip, the GNSS ID 3 BDS-3 decode, and the BeiDou generation API. `utest_t_toml` covers `bds2_sats` / `bds3_igso_sats` and the "not set" flag.
- `madocalib_pppar_ion_l6d_template` no longer compares two runs byte for byte, which failed intermittently on Accelerate ([#404](https://github.com/h-shiono/MRTKLIB/issues/404)). It checks that no `.l6d` input is reported as ignored, that the solution has the same epochs as the legacy-name run, and compares it within the `pppar_ion` tolerance (Accelerate run-to-run: up to 0.08 cm 3D RMS; iono files ignored: 33 cm).

## [v0.7.12] - 2026-10-29

**QZSS L6 service routing.** QZSS L6 frames are now classified by their header (vendor ID + MADOCA service ID) everywhere — UBX, SBF, raw streams, `mrtk post` — instead of by PRN or receiver container, fixing lost QZS5 (PRN 197) CLAS frames, MADOCA iono frames in the CLAS demux, and MADOCA SSR overwriting CLAS ([#351](https://github.com/h-shiono/MRTKLIB/issues/351)). `mrtk l6extract` names its output by header PRN (`{prefix}.{PRN}.l6d` / `.l6e`; **file names change**, #362), CLAS drops L6 null messages (#344), and the first QZSS L6 **handover regression tests** cover real-time replay (including the single-channel relock path) and post-processing with absolute accuracy (#372). Large test datasets move to release assets of [h-shiono/mrtklib-data](https://github.com/h-shiono/mrtklib-data) (#386). Also: stream fixes (`SO_REUSEADDR` #367, serial write count #343, **64-bit byte counters with a public API change** #368), claslib 0.9.0 guards (#347, #348, #364), and an interim fix for TOML `save` (#342).

### QZSS L6 routing and decoding

- **QZSS L6 frames are classified by their header, not by PRN or receiver container ([#351](https://github.com/h-shiono/MRTKLIB/issues/351), epic [#356](https://github.com/h-shiono/MRTKLIB/issues/356)).** New `include/mrtklib/mrtk_l6.h` / `src/data/mrtk_l6.c`: one stateless parser for the 49-bit L6 header (`l6_parse_header()`); the service comes from the vendor ID and the MADOCA correction service ID (IS-QZSS-L6-008, IS-QZSS-MDC-004, IS-QZSS-SAS-001), never from the PRN. It replaces six duplicated header extractions ([PR #366](https://github.com/h-shiono/MRTKLIB/pull/366), no behaviour change). On top of it, UBX and SBF L6 frames are routed by service ([PR #369](https://github.com/h-shiono/MRTKLIB/pull/369)):
  - UBX (NEO-D9C) MADOCA-PPP ionospheric frames (L6D PRN 200/201) no longer enter the CLAS demux (return 16); with `l6_merge = 0` an iono PRN could hold the CLAS channel.
  - SBF no longer treats **PRN 197 (QZS5, CLAS since IS-QZSS-MDC rev 002)** as ionospheric, so QZS5 CLAS frames are no longer lost (also reaches `mrtk cssr2rtcm3`).
  - CLAS inputs skip MADOCA-PPP / QZNMA / reserved-vendor frames.
  - `format = "l6e"` in CLAS / PPP-RTK mode no longer overwrites CLAS SSR with MADOCA SSR.
  - QZNMA frames get their own return code **17** (for the future CLAS CMA consumer, #353).

  `mrtk post` accepts the claslib 0.9.0 extensions `.l6d` (routed by content: CLAS, or MADOCA iono for PRN 200/201) and `.l6e` (MADOCA-PPP L6E; reserved for CLAS CMA in CLAS mode), and no longer hands L6 files to the RINEX reader ([PR #370](https://github.com/h-shiono/MRTKLIB/pull/370)). New tests `utest_l6_header`, `utest_l6_route` and `claslib_ppp_rtk_2023` (upstream claslib 0.9.0 parity with CMA off, 3D RMS 3.0 cm).

- `mrtk post` `.l6d` classification fixes (found in the v0.7.12 release review): a time-keyword path (`%Y%n…`) is expanded at the session start for the content check, so a generically named MADOCA ionosphere `.l6d` template is no longer ignored outside CLAS mode; and `l6_file_service()` reads the file until the first classifiable frame instead of only the first 64 KB, so a long leading run of null messages no longer hides the service. New ctest `madocalib_pppar_ion_l6d_template` (solution identical to the legacy `*.200/201.l6` run; the old code ignored both files) and `utest_l6_header` cases across the read-chunk boundary.

- **`mrtk l6extract` output file names changed ([#362](https://github.com/h-shiono/MRTKLIB/issues/362)).** QZSS L6 frames are now written to `{prefix}.{PRN}.l6d` / `{prefix}.{PRN}.l6e` (e.g. `l6.199.l6d`, `l6.205.l6e`) instead of `{prefix}_J{PRN}_{l6d|l6e}.l6`. Scripts that pick up the old names must be updated. The new names follow the official MADOCA L6E naming and are read by `mrtk post` directly (`.l6d` is routed by content, so a `*.200.l6d` / `*.201.l6d` file goes to the MADOCA iono decoder). The signal (L6D/L6E) and PRN now come from the L6 frame header instead of the receiver container, which fixes three misclassifications:
  - mosaic-CLAS SBF block 4069 (L6D, `Source = 1`) was written as L6E;
  - L6E header PRNs 210/211 (QZS6/QZS7) were dropped;
  - UBX L6E frames were named by the satellite PRN (e.g. 195) instead of the L6E PRN (205). Frames with a bad L6 preamble are skipped and counted in the summary. Galileo HAS `.has` output is unchanged.

- **CLAS: L6 null messages are dropped ([#344](https://github.com/h-shiono/MRTKLIB/issues/344)).** A null message (message type ID 0, alert flag 1, data all `0xAA`; IS-QZSS-L6-008 5.4.4: CLAS must not be used) was spliced into the CLAS subframe being assembled and, from a UBX/SBF receiver, routed to the CLAS demux as transmit pattern 0. `clas_input_cssr()` now skips it without touching the subframe assembly or the delivery state (as upstream claslib 0.9.0), and UBX/SBF L6D null frames are no longer returned as CLAS frames. Corrections already decoded are kept. L6E null frames still go to the MADOCA decoder, which reports the alert without clearing corrections (IS-QZSS-MDC-004 5.4.2). No capture contains a null message, so the new ctests `claslib_l6_null_drop_*` insert synthetic null frames into the 2019 and 2025 CLAS files and require `mrtk dump` output identical to the clean file; `utest_l6_route` covers the receiver paths.

- RINEX 2 navigation: QZSS PRNs 98/99 (J198/J199) were read as GPS and dropped; the 2-digit QZSS extension range is now 93..99 as in claslib 0.9.0 ([#347](https://github.com/h-shiono/MRTKLIB/issues/347)). New unit test `utest_t_rinex2_qzs`.

- CLAS: `clas_update_global()` skips a signal mode outside 1..`MAXCODE` instead of indexing the bias arrays with it (defensive, as claslib 0.9.0; [#348](https://github.com/h-shiono/MRTKLIB/issues/348)).

- u-blox: the `-OUT_QZSSL6` debug counter of UBX-RXM-QZSSL6 no longer writes out of bounds for svId ≥ 16 ([#364](https://github.com/h-shiono/MRTKLIB/issues/364)).

### Tests and test data

- **Test datasets move to release assets ([#386](https://github.com/h-shiono/MRTKLIB/issues/386)).** Large regression datasets are published as immutable release assets of [h-shiono/mrtklib-data](https://github.com/h-shiono/mrtklib-data), pinned by SHA256 in `tests/data/datasets.cmake`, and fetched by the ctest fixtures on first use into `~/.cache/mrtklib-data` (`-DMRTK_TEST_DATA_CACHE`, offline: `-DMRTK_TEST_DATA_DIR`). New build target `fetch-test-data`. Configure and build stay offline. The Galileo HAS dataset is the first one moved (`has-v1`; payload byte-identical); the other datasets follow one per PR. New ctest `dataset_fetch_selftest`.

- **QZSS L6 handover dataset ([#372](https://github.com/h-shiono/MRTKLIB/issues/372)).** New test dataset `handover-v1` (release asset, #386): five 15-minute windows around CLAS L6 satellite handovers (NEO-D9C UBX L6 + mosaic-G5 SBF observations; mosaic-CLAS SBF, including both transmit-pattern changes), with synthetic file-stream time tags for synchronised `mrtk run` replay. Built by `scripts/tests/make_handover_fixtures.py` (new `scripts/tests/ubx_filter.py`; `sbf_filter.py` now also returns per-block tag records). New ctests `handover_setup` / `handover_dataset_check`; the RT and post-processing handover tests follow.

- **RT replay tests through QZSS L6 handovers ([#372](https://github.com/h-shiono/MRTKLIB/issues/372)).** Six `rtkrcv_handover_*` ctests replay the `handover-v1` dataset with `mrtk run`: NEO-D9C UBX L6 as a correction stream next to mosaic-G5 SBF observations (2 channels, through the pattern-keyed demux), and mosaic-CLAS single-stream with `l6_merge = 0` (all three handovers) and `= 1` (pattern 1 → 2). `scripts/tests/check_handover.py` gates behaviour, not RMS: no solution freeze, fix before the handover, fix held again within a per-case limit (the loss is typically ~30 s late, when the old satellite's corrections age out), bounded non-fixed epochs, satellite count. Configs come from `tests/data/handover/rtkrcv_handover.toml.in`; `run_rtkrcv_test.sh` accepts an expected line count instead of a reference file. Found while measuring: #389 (single-channel 195 → 199 outage ~80 s) and #390 (`l6_merge = 1` worse after a single-channel pattern change).

- **Post-processing tests through QZSS L6 handovers ([#372](https://github.com/h-shiono/MRTKLIB/issues/372)).** Five `post_handover_*` ctests run the `handover-v1` windows through `mrtk convert` + `mrtk l6extract` + per-channel concatenation of the per-PRN `.l6d` files (time order from `handover_manifest.json`) + `mrtk post` (`scripts/tests/run_handover_post.py`, config `tests/data/handover/rnx2rtkp_handover.toml.in`), gated by `check_handover.py`. They run in CI (not `realtime`). Post-processing holds fix through the handovers where the RT replays lose it for ~30–80 s; #389 now tracks that RT-only fix loss.

- **Handover tests: correct antenna and absolute accuracy ([#372](https://github.com/h-shiono/MRTKLIB/issues/372)).** The DOY 2026-286 captures use a TOPCON CR-G5 without radome (`TPSCR.G5 NONE`), not the ZED-F9P's Trimble Zephyr 2; the RT and post configs and `tests/data/handover/README.md` are corrected. New `post_handover_*_abs_check` (3D 1σ ≤ 0.25 m after 120 epochs) against the antenna reference point from a 24 h static PPP-AR with CODE MGEX finals (JAXA finals agree within 1.5 cm); provenance in the README.

### Streams and configuration

- **Stream byte counters are 64-bit (public API change, [#368](https://github.com/h-shiono/MRTKLIB/issues/368)).** The `mrtk relay` status line went negative after 2 GiB and wrapped at 4 GiB (a few days at ~100 kbps). `stream_t.inb` / `outb` / `inbt` / `outbt` are now `uint64_t`, and the byte arguments of `strsum()` and `strsvrstat()` change from `int*` to `uint64_t*`: `void strsum(stream_t*, uint64_t* inb, int* inr, uint64_t* outb, int* outr)`, `void strsvrstat(strsvr_t*, int* stat, int* log_stat, uint64_t* byte, int* bps, char* msg)`. Code calling these functions must update its variables. The `mrtk run` console `stream` command now reads the counters through `strsum()` (under the stream lock) and prints them as unsigned 64-bit values, as does the `mrtk relay` status line. New unit test `utest_stream_bytes`.

- `mrtk relay` / `mrtk run`: server sockets (`tcpsvr://`, UDP server) now set `SO_REUSEADDR`, so a restart while a client is still connected no longer fails with "stream server start error" for ~60 s. The `SVR_REUSEADDR` define was set on the `mrtk` executable, but the code that checks it is in the library ([#367](https://github.com/h-shiono/MRTKLIB/issues/367)). New ctest `stream_tcpsvr_rebind`.

- Serial streams: `strwrite()` returned 0 for every successful serial write, so the `mrtk run` console showed 0 output bytes/bps for serial outputs and write-only serial outputs never became active. `writeserial()` now returns the bytes written; a full output buffer (`EAGAIN`) or a short write no longer marks the port as failed ([#343](https://github.com/h-shiono/MRTKLIB/issues/343)). The `strwrite()` doc now states the byte-count return. New unit test `utest_stream_serial` (pseudo-terminal pair).

- `saveopts()` now returns an error for a `.toml` file in append mode instead of reporting success without writing anything. In the `mrtk run` console, `save <file>.toml` therefore reports "options save error" instead of "options saved" for a file that lacks every positioning option (interim fix for [#342](https://github.com/h-shiono/MRTKLIB/issues/342); saving the full configuration to TOML follows in v0.7.13). Use a `.conf` file to save the full configuration until then.

## [v0.7.11] - 2026-09-29

**MADOCA regression tests: build-independent upstream parity plus absolute accuracy for every case ([#302](https://github.com/h-shiono/MRTKLIB/issues/302)).** `madocalib_pppar_ion_check` failed on every LAPACK build while CI (no BLAS) ran an 8× looser tolerance selected by `LAPACK_FOUND`. The cause was not nondeterminism: the `pppar` / `pppar_ion` references came from an upstream Accelerate build that no longer reproduces on the current toolchain, and any matrix-backend change flips PPP-AR fix decisions at marginal epochs of this dataset (one flip is 17–24 cm). MRTKLIB itself had not regressed (0.236 cm vs a same-backend upstream build).

- References: all MADOCALIB references now come from upstream as shipped (internal LU, no `-DLAPACK`). `generate_reference_madocalib.sh` was passing MRTKLIB TOML to upstream `rnx2rtkp`; it now uses upstream-format configs in `tests/data/madocalib/upstream_conf/` and writes `reference_provenance.txt`. `pp` / `pppar_003` are unchanged; `pppar` / `pppar_ion` moved by 1.51 / 3.78 cm (3D RMS).
- Parity tolerances are the same in every build: `madocalib_pppar_check` 0.020 m, `madocalib_pppar_ion_check` 0.050 m (others unchanged).
- The PPP-AR parity checks now gate the integer-fix rate (Q = 1, at most −5 %, one-sided). The previous criterion counted float PPP as fixed and could not see a fix→float regression. `compare_pos.py` gains `--fix-q` and `--max-fix-drop`.
- Absolute checks for all four MADOCA cases against a MIZU-only extract of the week-2360 IGS SINEX (contains the data epoch), replacing the 15 MB week-2383 file five months after the data (MIZU moved 2.26 cm in between): `ppp` 0.50 m, `pppar` 0.100 → 0.06 m, `pppar_003` 0.08 m, `pppar_ion` 0.06 m (2D, after 60 epochs).
- The fix rate is computed over the reference timeline, so an epoch missing from the test output counts as not fixed (the solver writes no line for an epoch without a solution).
- CI pins the regression job to the internal LU backend (`-DCMAKE_DISABLE_FIND_PACKAGE_LAPACK=TRUE`); configure prints the matrix backend in use.

## [v0.7.10] - 2026-09-22

**BDS-3 B2b (`7D`/`7P`/`7Z`) MSM signal IDs restored — RTCM3 signal IDs 25–27 were silently dropped in both directions.** `msm_sig_cmp[32]`, the BeiDou MSM signal-ID → RINEX code table in `src/rtcm/mrtk_rtcm3.c`, is byte-identical to the MALIB parent and left IDs 25–27 empty; RTCM 10403.3 Amendment 2 assigns those IDs to the BDS-3 B2b signals, so every B2b cell in a live MSM stream was dropped by the decoder with only a level-2 trace (`unknown signal id=N`). The RTCM3 encoder's `to_sigid()` in `src/rtcm/mrtk_rtcm3e.c` dispatches to the same table, so RTCM3 output re-encoded from SBF / NovAtel / BINEX input (whose decoders already emit `CODE_L7D`) also lost B2b ([#333](https://github.com/h-shiono/MRTKLIB/issues/333), reported by @philippebourcier with RENAG / mosaic-X5 field comparisons). The fix adds the three missing entries. New `utest_msm_bds_b2b` — the first MSM encode→decode round-trip coverage for BDS B2b (related [#296](https://github.com/h-shiono/MRTKLIB/issues/296)) — fails on the old table and passes on the new one. **Slot behaviour note:** the MSM decoder's `sigindex()` applies the per-band code priority (B2b band: `7D > 7I > 7Q > 7X`, `src/data/mrtk_obs.c`) across the signal list of each message, so `7D` now takes the B2 slot (index 2) and, in a message that also carries BDS-2 `7I`, `7I` moves to an extended slot — the same placement the RINEX reader (`set_index()`) already produces for `C7D`/`C7I` from the same receiver, so RTCM input now matches the RINEX path. Positioning use of B2b is tracked in [#189](https://github.com/h-shiono/MRTKLIB/issues/189)/[#234](https://github.com/h-shiono/MRTKLIB/issues/234). No positioning change in the existing regression suite (no bundled stream carries BDS MSM).

## [v0.7.9] - 2026-08-25

**Memory footprint: `rtcm_t` shrinks 314 MB → 7.5 MB — a real-time solver now runs in tens of MB instead of ~1.2 GB.** `rtcm_t` embedded the MADOCA local-correction block (`lclblock_t`, ~307 MB — 97.6 % of the struct, dominated by `istat[MAXBLK][MAXTRPSTA]`) by value. Every `mrtk run` server paid it three times (`rtksvr_t.rtcm[3]`), every stream converter twice more (`strconv_t.rtcm`/`.out`), yet only the local-correction feature (RTCM3 message types 2001–2016) ever touches it. The block is now lazily heap-allocated on the first local-correction message (`rtcm_lclblk()`); decoders allocate on demand, encoders and `block2stat()` treat a missing block exactly like the legacy all-zeros state, and `free_rtcm()` releases it ([#295](https://github.com/h-shiono/MRTKLIB/issues/295), reported with production measurements from a containerized CLAS deployment; [PR #323](https://github.com/h-shiono/MRTKLIB/pull/323)). Results (default preset, NFREQ=5, all constellations): `rtcm_t` 314.4 → 7.5 MB, `rtksvr_t` 971.7 → 51.1 MB, `strconv_t` 635.8 → 22.1 MB; measured `mrtk run` startup peak RSS **808 MiB → 84 MiB (−89.5 %)** — memory stops being the binding constraint on solvers per host. **Zero positioning change**: outside the inserted allocation guards the migration is byte-identical (verified by reverse-rewrite diff), and the regression gate matches the develop baseline — 121 tests with the single documented environment-only failure (`madocalib_pppar_ion_check`, LAPACK tolerance). Also fixed on the way: `strconvnew()` allocated `strconv_t` with `malloc`, so `strconvfree()` freed an uninitialized `lclblk` pointer (latent UB, now `calloc`). Behavior note: decoded local-correction blocks no longer survive a server restart — the legacy code kept the stale array and re-stamped stale blocks with the current time. New `utest_lclblk` adds the first direct coverage of the 2001–2016 encode/decode path. External embedders of `rtcm_t` must rebuild (struct layout change); upstream-sync adaptation notes are in `docs/dev/pitfalls-public.md` P-13.

## [v0.7.8] - 2026-08-04

**Kinematic RTK: rover cycle-slip detection restored (regression since v0.6.10).** The v0.6.10 SPP TDCP work ([#116](https://github.com/h-shiono/MRTKLIB/issues/116) P4) made `pntpos()` unconditionally overwrite the `ssat[]` previous-carrier-phase bookkeeping (`ph[0]`/`pt[0]`) with the *current* epoch every call. `rtkpos()` runs `pntpos()` on `rtk->ssat` for the rover SPP seed, so by the time `relpos()` ran its detectors the `timediff < DTTOL` guard skipped every rover satellite: rover-side LLI (`detslp_ll`) **and** Doppler (`detslp_dop`) cycle-slip detection were silently dead in relative RTK for six minor releases (only `detslp_gf` survived; the base side was unaffected). Undetected slips carried integer-cycle phase-bias errors into fix-and-hold — wrong-integer fixes with clean residuals (tokyo_run2 1.3 cm 1σ / 240 m 95th percentile, the false-fix mode v0.4.0 had eliminated) and fix-availability collapse (nagoya_run3 10.1 % → 0.5 %). Root-caused by per-tag bisect in [#318](https://github.com/h-shiono/MRTKLIB/issues/318), fixed in [PR #320](https://github.com/h-shiono/MRTKLIB/pull/320): the TDCP snapshot moves to pntpos-private `spt[]`/`sph[]` fields in `ssat_t`, so the seed reads identical values from its own slots and the engines' bookkeeping is never touched. **Kinematic RTK returns to the v0.4.1 record on all six PPC benchmark cases** (nagoya_run2 fix 7.4 % → 28.3 %, nagoya_run3 0.5 % → 10.1 %, tokyo_run2 misfix 11.1 % → 0.6 %); CLAS and MADOCA are verified metric-identical (their engines never read those slots). PPP configurations with `[slip_detection] doppler > 0` — whose `detslp_dop` reads the same slots — get their Doppler slip detection back as well.

### Fixed

- **SPP TDCP snapshot no longer clobbers engine slip-detection state** (`src/pos/mrtk_spp.c`, `include/mrtklib/mrtk_sol.h`): pntpos-private `spt[]`/`sph[]` fields replace the v0.6.10 unconditional write to `ssat[].ph[0]`/`pt[0]`; standalone SPP and the CLAS `enhanced_spp_seed` TDCP profile are behaviour-identical ([#318](https://github.com/h-shiono/MRTKLIB/issues/318), [PR #320](https://github.com/h-shiono/MRTKLIB/pull/320)).
- **Benchmark harness: hourly L6 archive sessions are concatenated per stream**, so runs crossing a UTC hour boundary keep their corrections (`mrtk post` keeps only the first L6E file and mis-assigns a second CLAS file to a new channel; the decoders resynchronise on the 250-byte frame preamble, so concatenation is safe). Restores the second half of three benchmark drives, e.g. tokyo_run3 MADOCA 2 855 → 14 430 epochs ([#316](https://github.com/h-shiono/MRTKLIB/issues/316), [PR #317](https://github.com/h-shiono/MRTKLIB/pull/317)).
- `run_benchmark.py` passes `-ts`/`-te` in the `y/m/d h:m:s` form `mrtk post` actually parses (the previous week/TOW pair was silently discarded) ([PR #317](https://github.com/h-shiono/MRTKLIB/pull/317)).

### Added

- **Benchmark `<30cm` per-tier accuracy column**: fraction of each tier's own epochs within 30 cm 2D; on the FIX row its complement is the misfix rate — the column that made the #318 false fixes visible ([PR #317](https://github.com/h-shiono/MRTKLIB/pull/317)).
- `scripts/benchmark/plot_track_2d.py`: side-by-side 2D track plots coloured by solution quality; MADOCA L6D download support and UTC-date session fetch in `download_l6.py`; sustained-run TTFF / PPP convergence and satellite-count / TTFF columns in the comparison tooling ([PR #317](https://github.com/h-shiono/MRTKLIB/pull/317)).

### Documentation

- `docs/reference/benchmark.md`: v0.7.7 full-suite results recorded; the RTK warning is replaced by the #318 root-cause note and the corrected post-fix RTK table (all six cases back at the v0.4.1 record).

## [v0.7.7] - 2026-07-29

**CLAS dual-channel correction merge — post-processing and real-time.** CLAS is broadcast in two transmit patterns whose correction schedules are complementary: each pattern alone carries only ~93 % of their union, about one satellite's atmospheric corrections per epoch existing in only one pattern. MRTKLIB decoded both patterns into separate channels since v0.3.0, but the PPP-RTK engine processed channel 0 only — with `l6_merge` set, the solution was bit-identical to a single-channel run. This release ports upstream claslib's multi-channel merge into the engine ([#303](https://github.com/h-shiono/MRTKLIB/issues/303), PRs [#304](https://github.com/h-shiono/MRTKLIB/pull/304)/[#305](https://github.com/h-shiono/MRTKLIB/pull/305)/[#308](https://github.com/h-shiono/MRTKLIB/pull/308)) and turns it on by default in the real-time dual-pattern configurations ([#309](https://github.com/h-shiono/MRTKLIB/issues/309), PR [#311](https://github.com/h-shiono/MRTKLIB/pull/311)). Merge decisions are verified **byte-identical to an upstream claslib build** across the full 2025/157 dataset (per-epoch channel selection and all 10 795 DD calls); the `l6mrg=0` path is byte-identical to the previous release. Measured effect: **+0.94 satellites per fixed epoch** (14.64 → 15.58, matching upstream to two decimals), vertical accuracy vs GSI F5 truth 3.02 → 2.71 cm RMS, horizontal / TTFF / fix rate unchanged on the clean benchmark; one pattern dropping out no longer sinks the epoch.

### Added

- **PPP-RTK dual-channel merge** (`src/pos/mrtk_ppp_rtk.c`): per-channel satellite positions and zero-difference residuals, priority-channel selection by valid-observation count, per-satellite channel assignment with cross-channel fallback, same-facility detection with per-channel reference-satellite search and phase-bias reset on channel switches when facilities differ ([#303](https://github.com/h-shiono/MRTKLIB/issues/303), [PR #305](https://github.com/h-shiono/MRTKLIB/pull/305)).
- **OR-semantics correction fetch with graceful degradation**: a channel that cannot supply corrections for an epoch is skipped (upstream `get_close_cssr()` behaviour); `l6_merge` with a single L6 source runs single-channel with a one-shot notice instead of degrading every epoch to Single ([PR #304](https://github.com/h-shiono/MRTKLIB/pull/304)).
- **Real-time merge enabled by default** in `rtkrcv_2ch.toml`, `rtkrcv_ubx_clas.toml`, `rtkrcv_rtcm3_ubx.toml` and `rtkrcv_mosaic_g5.toml`. The transmit pattern is the channel identity in the L6 demux, so operation is adaptive without runtime switching: merge when both patterns are visible, single-channel otherwise. The mosaic-G5 single-SBF path was validated against a live NTRIP feed (dual-pattern channel lock, both channels assembling CSSR; Single-quality epochs 41 → 25 on a 40-minute capture) ([#309](https://github.com/h-shiono/MRTKLIB/issues/309), [PR #311](https://github.com/h-shiono/MRTKLIB/pull/311)).
- `compare_nmea.py --expect-min-rms`: inverse assertion (two solutions must differ by at least the given 3D RMS); non-positive thresholds rejected.
- `run_rtkrcv_test.sh`: `save_output` / `toml_overrides` arguments and a bounded SIGTERM wait with a diagnostic before SIGKILL escalation.

### Fixed

- `ddres()` `nb[]` sized for all six system groups as upstream does; latent overflow only reachable with `nf ≥ 4` ([#307](https://github.com/h-shiono/MRTKLIB/issues/307), [PR #310](https://github.com/h-shiono/MRTKLIB/pull/310)).

### Changed

- **Deliberate test-tolerance change**: `claslib_ppp_rtk_2ch_check` tightened from 0.21 m to 0.10 m (measured 4.54 cm, ~2.2× headroom) and its fix-rate check enabled — mandated by [#303](https://github.com/h-shiono/MRTKLIB/issues/303) A-4; the old gate could not detect a dead merge. A new differential check asserts the merged and single-channel solutions differ (≥ 2 mm; a disabled merge measures 0.015 cm and fails). The real-time merge regression asserts the structural satellite-count gain (+0.5 threshold vs +0.96 measured) because RT replay position scatter (3.0–3.3 cm between identical runs) exceeds the merge signal's discrimination margin.
- One-shot single-channel notice reworded to informational tone (normal operation under default-on real-time merge).

### Documentation

- `l6_merge` reference row rewritten (0/1/2 semantics, per-mode applicability); real-time CLAS guide dual-channel section rewritten with measured numbers; historical clarifications added to the v0.4.4 / v0.6.14 release notes (PPP-RTK correction merging landed here, not there).

### Known / open

- [#306](https://github.com/h-shiono/MRTKLIB/issues/306): channel-2 correction stream diverges from upstream ~1.8× more than channel 1's — floors merged-solution consistency with upstream at ~4.5 cm on 2025/157; absolute accuracy unaffected (MRTKLIB ahead of upstream on every variant).
- [#312](https://github.com/h-shiono/MRTKLIB/issues/312): the L6 pattern demux has no CI replay coverage (replay streams bypass it; the bundled 2ch dataset has no PRN handover) — a raw UBX/SBF handover fixture is the open item.

## [v0.7.6] - 2026-07-12

**TOML configuration redesign.** The configuration vocabulary introduced with the v0.5.0 TOML migration is re-organized end to end ([PRs #270–#290](https://github.com/h-shiono/MRTKLIB/pull/290)): sections are regrouped by the engine that consumes them, inaccurate names are renamed, dead keys are removed, and several option-slot collisions — where two unrelated settings shared one storage slot in the positioning code — are fixed. **Old configs keep working**: every renamed path is accepted through a deprecation alias that warns with the new location, and unknown keys now warn instead of being silently ignored (see the migration table under *Deprecated*). The generated configuration reference (`docs/reference/config-options.md`) is now CI-gated against drift. The release also adds receiver code-bias support and an opt-in uncorrected-pseudorange gate to IGS PPP-AR ([#263](https://github.com/h-shiono/MRTKLIB/issues/263)), and ports the claslib periodic filter reset to post-processing PPP-RTK ([#264](https://github.com/h-shiono/MRTKLIB/issues/264)).

### Added

- **Deprecation aliases + unknown-key warning in the TOML loader.** Every section/key renamed by this series still loads at its old path; the loader applies the value and prints a one-line warning pointing at the new location (the new path wins when both are present). Keys the loader does not recognize now produce `TOML: unknown key [section].key (ignored)` instead of silently falling back to defaults. Locked in by a new `t_toml` unit test ([#286](https://github.com/h-shiono/MRTKLIB/issues/286), [PR #288](https://github.com/h-shiono/MRTKLIB/pull/288)–[#290](https://github.com/h-shiono/MRTKLIB/pull/290)).
- **Generated configuration reference with a CI drift gate.** `docs/reference/config-options.md` is produced by `scripts/docs/gen_config_ref.py`; a new `config-ref` CI job fails when the committed reference no longer matches a fresh generator run ([PR #256](https://github.com/h-shiono/MRTKLIB/pull/256)).
- **Receiver code bias in IGS PPP-AR.** Station-level OSB records in a Bias-SINEX product (matched against the RINEX marker name) are now applied to pseudoranges in the uncombined PPP-AR engine, with satellite-specific and system-wide fallback paths; products without station records are unaffected ([PR #274](https://github.com/h-shiono/MRTKLIB/pull/274)).
- **`[positioning.ppp].drop_uncorrected_code`** (opt-in, default off) — port of the MADOCALIB unbias gate: pseudoranges without an applicable code bias are excluded instead of entering the solution uncorrected; carrier phase is kept ([PR #274](https://github.com/h-shiono/MRTKLIB/pull/274)).
- **`[positioning.clas.resilience].reset_interval`** (opt-in, default off) — claslib's periodic full-filter reset ported to post-processing `ppp_rtk_pos()`, with a trace-checked regression test ([PR #284](https://github.com/h-shiono/MRTKLIB/pull/284)).

### Changed

- **Configuration sections regrouped by consumer** ([PR #272](https://github.com/h-shiono/MRTKLIB/pull/272), [#273](https://github.com/h-shiono/MRTKLIB/pull/273), [#287](https://github.com/h-shiono/MRTKLIB/pull/287)): the grab-bag `[receiver]` and `[server]` sections are dismantled into `[positioning.ppp]`, `[positioning.relative]`, `[positioning.spp]`, `[positioning.madoca]`, `[positioning.clas.*]` and `[input.*]`, and `[adaptive_filter]` is nested as `[positioning.clas.adaptive_filter]` (it is consumed by the CLAS PPP-RTK/VRS engines only). All shipped `conf/` samples and docs use the new layout; old paths load via the aliases below.
- `excluded_sats` is now a string list (`excluded_sats = ["G05", "+G26"]`); the old single-string form still loads ([PR #270](https://github.com/h-shiono/MRTKLIB/pull/270)). `+` cannot force-include a satellite that has no ephemeris.
- `[input.sbas].satellite` is an integer PRN selector, and `[positioning.corrections].snr_fixed` (ex-`reserved`) is an integer dB-Hz value routed to its own option slot ([PR #271](https://github.com/h-shiono/MRTKLIB/pull/271), [#273](https://github.com/h-shiono/MRTKLIB/pull/273)).
- Config-reference metadata audited: per-option mode-applicability corrected (phase windup and Shapiro delay are PPP-family options, etc.) ([PR #281](https://github.com/h-shiono/MRTKLIB/pull/281)).
- RT CLAS test reference files moved out of the source tree into the build directory so parallel ctest invocations no longer collide ([PR #282](https://github.com/h-shiono/MRTKLIB/pull/282)).

### Deprecated

The old paths below still load with a one-line warning; they are planned for removal in a future minor release. Re-saving a config always writes the new layout.

| Old path | New path |
|---|---|
| `[receiver].phase_shift` / `isb` / `reference_type` | `[positioning.clas.ambiguities]` (same key) |
| `[receiver].iono_correction` | `[positioning.madoca].iono_correction` |
| `[receiver].ignore_chi_error` | `[positioning.spp].ignore_chi_error` |
| `[receiver].ppp_sat_clock_bias` / `ppp_sat_phase_bias` | `[positioning.ppp].satellite_clock_bias` / `satellite_phase_bias` |
| `[receiver].max_bias_dt` | `[positioning.ppp].max_bias_dt` |
| `[receiver].uncorr_bias` | `[positioning.ppp].drop_uncorrected_code` |
| `[receiver].max_age` / `baseline_length` / `baseline_sigma` | `[positioning.relative]` (same key) |
| `[server].max_obs_loss` / `float_count` | `[positioning.clas.resilience]` (same key) |
| `[server].l6_margin` | `[positioning.clas.resilience].l6_merge` |
| `[server].regularly` | `[positioning.clas.resilience].reset_interval` |
| `[server].ppp_option` | `[positioning.ppp].options` |
| `[server].time_interpolation` | `[positioning.relative].time_interpolation` |
| `[server].rinex_option_1` / `rinex_option_2` | `[input.rinex].option_1` / `option_2` |
| `[server].rtcm_option` | `[input.rtcm].options` |
| `[server].sbas_satellite` | `[input.sbas].satellite` |
| `[adaptive_filter].*` | `[positioning.clas.adaptive_filter].*` (same keys) |

### Removed

Dead configuration keys ([PR #271](https://github.com/h-shiono/MRTKLIB/pull/271), [#280](https://github.com/h-shiono/MRTKLIB/pull/280), [#283](https://github.com/h-shiono/MRTKLIB/pull/283)) — none of these had any effect (or, for `position_uncertainty_*`, a wrong one), so there is no replacement; setting them now triggers the unknown-key warning:

- `[ambiguity_resolution.thresholds].ratio2` / `ratio3` / `ratio4` (unread)
- `[ambiguity_resolution.hold].gain` (no consumer)
- `[kalman_filter].sync_solution`, `[receiver].bds2_bias`, `[receiver].satellite_mode` (unread)
- `[files].elevation_mask_file` / `geexe` / `solution_stat` (unread)
- `[positioning.clas].position_uncertainty_x` / `_y` / `_z` — miswired: they overwrote the rover ECEF position used by fixed-position modes instead of setting any uncertainty. Fixed-mode rover coordinates remain settable via the antenna-position options.

### Fixed

- **Option-slot collisions in the positioning code.** Several unrelated settings shared one storage slot; each now has its own. None of these changes the results of shipped/default configurations:
  - CLAS OSR gated the Shapiro delay on the *phase windup* option instead of `shapiro_delay`; `cssr2rtcm3` / `ssr2obs` explicitly enable the correct option so converter behavior is unchanged ([PR #267](https://github.com/h-shiono/MRTKLIB/pull/267)).
  - `osr[].relatv` could carry a stale cross-epoch relativity term when the option was off ([PR #267](https://github.com/h-shiono/MRTKLIB/pull/267)).
  - CLAS/VRS position process noise fell back to the *IFB* process-noise slots; `[kalman_filter.process_noise].position_h` / `position_v` / `ifb` are now independent ([PR #275](https://github.com/h-shiono/MRTKLIB/pull/275)).
  - The PPP day-boundary clock-jump compensation shared a slot with CLAS `iono_compensation`; it is now its own `[positioning.ppp].clock_jump` option (default off, as before) ([PR #278](https://github.com/h-shiono/MRTKLIB/pull/278)).
  - The CLAS atmosphere variance terms shared slots with the SPP C/N0 error model (`snr_max` / `snr_error`); they are now dedicated `[kalman_filter.measurement_error].ionosphere` / `troposphere` options, and the ionosphere variance is applied in `est-adaptive` mode too ([PR #279](https://github.com/h-shiono/MRTKLIB/pull/279)).
- rtkrcv printed every unknown-key warning twice (it loads the options file once for server options and once for system options); the sweep now runs once per file fingerprint ([PR #290](https://github.com/h-shiono/MRTKLIB/pull/290)).

## [v0.7.5] - 2026-07-06

**Single-band CLAS PPP-RTK — regression coverage and capability record.** Not a feature release: no positioning code changes. Two configurations the v0.7.4 engine already handles are locked in by tests anchored to independent truth, and `docs/design/sf-ppp-rtk.md` records the mechanics — including that the capability is conditional on the ionosphere Gauss-Markov decay, and the post-mortem of the explicit SF iono constraint that was prototyped, subsumed by v0.7.4, and deliberately not shipped ([PR #253](https://github.com/h-shiono/MRTKLIB/pull/253)).

### Added

- **Regression coverage for single-band CLAS PPP-RTK configurations.** Two new claslib test triples lock in behavior the v0.7.4 engine already provides without dedicated machinery (the ionosphere Gauss-Markov decay bounds the unobservable per-satellite iono residual): **single-frequency (nf=1) configs** (new `conf/claslib/rnx2rtkp_sf.toml`; 2019/239 dataset, vs GSI F5 truth 2D 1σ 2.5 cm / 95 % 3.9 cm) and the **Galileo E1/E5b band mismatch** (u-blox ZED-F9P-class receivers tracking E1+E5b under CLAS E5a-only biases; self-collected ECJ02 dataset, vs an independent IGS-products coordinate 3D 1σ 18.5 cm / 95 % 20.6 cm — the mismatched satellites run E1-only, so the solution is bounded at dm-level, not DF-equivalent). Each triple pairs a consistency reference with an absolute check against independent truth. `compare_nmea_abs.py` gains a `--llh` fixed-coordinate option. Behavior record and the not-shipped SF iono-constraint post-mortem: `docs/design/sf-ppp-rtk.md`. No positioning code is changed.

## [v0.7.4] - 2026-07-04

**CLAS PPP-RTK accuracy — claslib parity.** A five-part sync series aligns the CLAS PPP-RTK engine with upstream claslib across the correction-stream timing, measurement-model, and SPP-seed layers, closing the storm-day fix-rate gap tracked in [#225](https://github.com/h-shiono/MRTKLIB/issues/225). On the deterministic-BLAS storm benchmark the kinematic fix rate rises **89.44 % → 93.54 %**, now **exceeding upstream claslib's 92.88 %** on the same data. The single largest contributor is the BackupCSSR/BackupGrid port that bridges short correction gaps (+118 fixed epochs, 5-cell ablation). A new opt-in `MRTK_DETERMINISTIC_BLAS` build links single-thread OpenBLAS so these ±0.1 pp comparisons are bit-reproducible run-to-run. The release also carries several independent bug fixes (l6extract overflow, all-GNSS solution status, `traceopen` path handling).

### Added

- **Opt-in `MRTK_DETERMINISTIC_BLAS` build** — CMake option that links a deterministic LP64 single-thread OpenBLAS instead of Apple Accelerate, whose non-deterministic FP reductions scatter storm-day fix rates run-to-run (the AR ratio test amplifies ULP noise into fix/float flips). Intended for benchmarking / CI reproducibility; **no positioning-code change and the default build is unaffected**. A configure-time check verifies OpenBLAS is the resolved LAPACK provider ([PR #244](https://github.com/h-shiono/MRTKLIB/pull/244)).
- **BackupCSSR / BackupGrid gap bridging** — CLAS bridges correction gaps (≤ 180 s) with the last usable CSSR/grid snapshot instead of dropping epochs to single, ported from claslib. Largest single contributor on the #225 storm benchmark (+118 fixed epochs) ([PR #246](https://github.com/h-shiono/MRTKLIB/pull/246)).
- **`pos2-rejethres` / `pos2-rejeminsat`** — upstream SPP large-residual exclusion. Default `0` keeps standalone SPP bit-compatible; the CLAS PPP-RTK/VRS private seed maps `0` to upstream's 20 m / 7-sat defaults ([PR #248](https://github.com/h-shiono/MRTKLIB/pull/248)).
- **`pos1-frequency = l1+l2+l5`** config alias for the CLAS three-frequency observation slot layout ([PR #247](https://github.com/h-shiono/MRTKLIB/pull/247)).
- **ICD & academic-paper reference catalogs** — `docs/reference/icd/` and `docs/reference/papers/` index pages added to the MkDocs Reference nav (link-only rows; collected PDFs held locally) ([PR #238](https://github.com/h-shiono/MRTKLIB/pull/238)).

### Changed

- **CLAS PPP-RTK correction-stream timing** — read CSSR through the correction set whose mask time equals the observation epoch and stop at the first future mask (fixes one-epoch-stale correction selection and a startup epoch lost to an empty grid); bootstrap grid status by network scan on the first epoch. `mrtk ssr2osr` now refreshes the bank snapshot every epoch instead of only on network change (it previously served the first correction set until it aged out ~60 s and stopped) ([PR #246](https://github.com/h-shiono/MRTKLIB/pull/246)).
- **CLAS PPP-RTK measurement model** — claslib observation slot layout (GPS {L1,L2,L5} / GAL {E1,–,E5a,E6,E5b,E5ab} / QZS {L1,L2,L5,L6}), OSR ambiguity index for est-adaptive ionosphere, facility-change filter-reset guard, residual wavelength-ratio parity, and CPC freq-major persistence across `zdres` passes — all applied for CLAS only. QZSS L1 signal priority (C > S > L > X > Z) is a **CLAS-scoped runtime override**: claslib and MADOCALIB genuinely disagree on the order, so it is enabled only from `mrtk post` while `correction = CLAS`, leaving MADOCA-PPP references unaffected ([PR #247](https://github.com/h-shiono/MRTKLIB/pull/247)).
- **Ionosphere Gauss-Markov decay** — the est-adaptive ionosphere time constant was parsed but never wired into `udion()` state propagation; the AR(1) decay now matches claslib ([PR #245](https://github.com/h-shiono/MRTKLIB/pull/245)).
- **CLAS SPP velocity seed** — GAL/SBS iono-free second frequency taken from slot 2 (E5a), restoring Galileo rows to the seed like upstream ([PR #248](https://github.com/h-shiono/MRTKLIB/pull/248)).
- **Solution-status (`.stat`) output** now emits all GNSS, not just GPS ([PR #240](https://github.com/h-shiono/MRTKLIB/pull/240)).

### Fixed

- **Galileo E5a antenna PCV error (~0.10 m)** — receiver PCV slot mapping now uses claslib-compatible ANTEX compaction. The stale offset had been cascading into ambiguity resets (the E34 case in the #225 ledger) ([PR #247](https://github.com/h-shiono/MRTKLIB/pull/247)).
- **`mrtk l6extract` 2-byte stack overflow** in `sbf_extract_l6_payload` ([PR #237](https://github.com/h-shiono/MRTKLIB/pull/237)).
- **`traceopen` filename handling** — guard path length before `reppath` and expand time keywords in the trace filename ([#83](https://github.com/h-shiono/MRTKLIB/issues/83), [PR #239](https://github.com/h-shiono/MRTKLIB/pull/239)).
- **Test harness** — BSD `mktemp` suffix collision in `run_rtkrcv_test.sh` ([#194](https://github.com/h-shiono/MRTKLIB/issues/194), [PR #241](https://github.com/h-shiono/MRTKLIB/pull/241)).

### Validation

- **Storm-day CLAS kinematic PPP-RTK (deterministic OpenBLAS):** fix rate **89.44 % → 93.54 %**, above upstream claslib's **92.88 %** on the same data. The BackupCSSR contribution (+118 epochs) is confirmed by a 5-cell ablation.
- **claslib label 34/34** (including RT replay and F5 absolute-accuracy checks); MADOCA-PPP references unaffected (the QZSS L1 priority change is CLAS-scoped).
- Full `ctest` suite green apart from the two perennial environment failures on the maintainer's machine (`rtkrcv_rt` headless RT replay, `madocalib_pppar_ion_check` LAPACK-vs-reference tolerance), both of which reproduce identically on a clean `develop`.
- All five #225 PRs (#244–#248) passed CI and Copilot review.

## [v0.7.3] - 2026-06-29

**Real-time MADOCA-PPP PPP-AR/IONO.** The MADOCA-PPP L6D wide-area ionospheric augmentation (QZS PRN 200/201) is now wired into the real-time `mrtk run` path, so `ionosphere = est-stec` + `iono_correction = on` applies the same STEC constraint in real time as in post-processing. Previously this mode was post-processing only — L6E SSR was decoded in real time but the L6D iono augmentation was never routed into the server, so an `est-stec` real-time run silently degraded to plain PPP-AR. SBF-first (mosaic-G5): a single SBF stream carries observations, L6E SSR and L6D iono in one slot.

### Added

- **Real-time PPP-AR/IONO** — `rtksvr` decodes the L6D ionospheric frames (QZSRawL6D, PRN 200/201) into `nav.pppiono` and applies the wide-area STEC constraint live, mirroring `update_qzssl6d()` in the post-processing path. Gated on `correction = qzs-madoca` + `ionosphere = est-stec` + `iono_correction = on`. The GPST week is anchored lazily from the first stream time (the CLAS `week_ref` pattern) so recorded-stream replay decodes in the correct week ([#223](https://github.com/h-shiono/MRTKLIB/issues/223), [PR #233](https://github.com/h-shiono/MRTKLIB/pull/233)).
- **`conf/madocalib/rtkrcv_madoca_pppar_iono.toml`** — real-time single-SBF MADOCA-PPP PPP-AR/IONO sample configuration, plus a real-time subsection in the MADOCA-PPP quickstart.

### Changed

- **Septentrio SBF L6D routing** — the `Source = 1` (L6D) branch now returns a dedicated decoder code for PRN 200/201/197 (MADOCA ionosphere) so the frame is steered to the iono decoder instead of the CLAS redirect. The discriminator is the PRN: 200/201 carry the iono augmentation and are disjoint from CLAS (193–199) per IS-QZSS-MDC-004 Table 3-1. No effect on CLAS (in MADOCA mode the CLAS context is absent; in CLAS mode PRN 200/201 were already rejected).

### Validation

- Offline decode of a mosaic-G5 SBF capture: 3660 L6D iono frames → 366 complete decodes → `nav.pppiono` regions populated, alongside 89 L6E SSR satellites from the same stream.
- **Live mosaic-G5 hardware** (over TCP): the real-time iono path fires (`pppiono` regions filled), L6E SSR age ≈ 1 s, and PPP-AR/IONO reached a fixed solution (Q=1) ≈ 1 minute after start, holding continuous Q=1 at ~1.2 cm horizontal / ~3.4 cm vertical std — the fast fix is the L6D ionospheric augmentation working as intended.

## [v0.7.2] - 2026-06-29

**CLAS PPP-RTK accuracy/robustness fixes and a CSSR dump tool.** The PPP-RTK adaptive-ionosphere process noise is restored under storm-day conditions, CLAS falls back to global orbit/clock corrections when a network partition goes stale, and `mrtk dump` gains a `--parse` mode that reproduces the upstream claslib `dumpcssr` per-subtype CSV output byte-identically.

### Added

- **`mrtk dump --parse`** — dumps decoded CLAS L6D / Compact SSR to the upstream-format per-subtype CSV files (`parse_cssr_type1..12*.csv` and `parse_cssr_header.csv`). Implemented as a self-contained vendored parser (`apps/dumpcssr/cssr_parse.c`) ported from claslib 082; the production CLAS decoder is left untouched. Requires `-grid FILE`.
- **`mrtk dump -grid/--grid FILE`** — pass the CLAS grid definition directly on the command line (replacing the `-k`/config indirection, see Changed).
- **CLAS absolute-accuracy regression tests** — F5 (GSI daily-coordinate) geodetic-truth checks for all CLAS PPP-RTK/VRS datasets (TSUKUBA3 / station 0627), guarding geodetic accuracy in addition to consistency-vs-claslib ([PR #227](https://github.com/h-shiono/MRTKLIB/pull/227)).

### Changed

- **`mrtk dump` grid input** — the grid definition is now taken via `-grid` instead of the `-k`/`--config` file (which existed in `dump` only to read the grid path). The redundant config handling is removed.

### Fixed

- **PPP-RTK adaptive-ionosphere process noise** — restore the compacted→full-`nx` `Qp` scatter-back that had been lost, so the adaptive ionosphere noise is actually applied. Storm-day CLAS fix rate improves from 77% to 85% (+8 pp) ([#225](https://github.com/h-shiono/MRTKLIB/issues/225), [PR #226](https://github.com/h-shiono/MRTKLIB/pull/226)).
- **CLAS stale network partition** — fall back to global orbit/clock corrections when the close-network orbit/clock partition is stale, instead of dropping corrections ([#218](https://github.com/h-shiono/MRTKLIB/issues/218), [PR #228](https://github.com/h-shiono/MRTKLIB/pull/228)).

### Validation

- `mrtk dump --parse` output is **byte-identical** to upstream claslib 082 `dumpcssr` / `ssr2osr -dump` on `2026121A.l6` across all per-subtype CSVs (data fields; the only difference is an upstream version delta in one header column label) ([PR #230](https://github.com/h-shiono/MRTKLIB/pull/230)).
- CLAS PPP-RTK absolute accuracy: 2D 95% ≈ 4.2–4.3 cm vs GSI F5 truth (TSUKUBA3, 2019/08/27).

## [v0.7.1] - 2026-06-21

**Two-receiver QZSS L6 support (mosaic-CLAS / mosaic-G5) and single-SBF MADOCA-PPP.** The SBF/UBX raw decoders now route the QZSS L6 stream by the Septentrio SBF `Source` field (1 = L6D, 2 = L6E) rather than by block ID, so both the older generic `QZSRawL6` (4069, mosaic-CLAS) and the signal-split `QZSRawL6D` (4270) / `QZSRawL6E` (4271, mosaic-G5) blocks are handled. MADOCA L6E SSR carried in a raw SBF stream is now applied in real-time, so a single mosaic-G5 SBF stream (L6D + L6E) drives both `mrtk run` PPP-RTK (CLAS via L6D) and MADOCA-PPP (L6E SSR). Confirmed on mosaic-G5 hardware: MADOCA-PPP converges to ~3 cm horizontal float std with corrections applied continuously.

### Added

- **QZSS L6E from SBF `QZSRawL6E` (block 4271)** — the mosaic-G5 L6E block is decoded by the existing MADOCA decoder (identical NavBits layout to `QZSRawL6`).
- **`Source`-field routing for the QZSRawL6 family** — `decode_qzsrawl6` dispatches on the SBF `Source` byte: `Source = 1` → CLAS L6D redirect, `Source = 2` → MADOCA L6E. Handles the legacy generic block (4069, mosaic-CLAS) and the split blocks (4270 / 4271, mosaic-G5) uniformly; the duplicate `decode_qzsrawl6d` helper is removed.
- **Real-time MADOCA L6E SSR from a raw SBF/UBX stream** — the L6 decoders return a dedicated code (15) for "L6E SSR decoded", which `rtksvr` applies via `update_ssr` into `nav->ssr_ch[0]` (the same path as RTCM3 / IGS-RTS SSR), outside CLAS/PPP-RTK mode. A single SBF stream can now serve as the MADOCA-PPP correction source for `mrtk run`.

### Fixed

- **CLAS from a raw mosaic-CLAS SBF stream** — CLAS L6D in the generic 4069 block was previously sent to the MADOCA decoder, rejected by vendor ID and dropped, so `mrtk run` PPP-RTK and `mrtk cssr2rtcm3` decoded nothing from a mosaic-CLAS raw SBF stream. The `Source`-field routing fixes this.
- **L6E leak into `mrtk cssr2rtcm3`** — with both signals present in a mixed mosaic-G5 stream, completed L6E messages previously returned the same code (10) as an "L6D frame ready" and, with a stale satellite id, could feed L6E frames into the CLAS decoder. The dedicated L6E code (15) keeps cssr2rtcm3 (which acts on 10 only) limited to the L6D frames.

### Validation

- Real captures replayed through `input_sbff`: `G5P3100d.sbf` (mosaic-G5) reports the L6D path matching the exact `QZSRawL6D` block count (no L6E leak), the L6E path decoding 93 satellites of MADOCA SSR; `MCLA100e` (mosaic-CLAS, L6D only) now decodes CLAS CSSR sets that were previously dropped.
- **mosaic-G5 hardware, single SBF stream, `mrtk run` MADOCA-PPP**: SSR continuously applied (the `ssr` counter climbs steadily), correction age ~4 s, float std converging to ~3 cm horizontal / ~2 cm vertical ([#219](https://github.com/h-shiono/MRTKLIB/issues/219), [PR #220](https://github.com/h-shiono/MRTKLIB/pull/220)).
- No positioning-algorithm or numerical changes; existing test suite unchanged (the two pre-existing environment-dependent failures are unrelated).

## [v0.7.0] - 2026-06-12

**Galileo HAS (High Accuracy Service) float PPP.** Opens the v0.7.x series themed around global SSR correction services. MRTKLIB now decodes Galileo HAS corrections broadcast on the E6-B C/NAV signal and applies them in float PPP for GPS+Galileo, in both post-processing (`mrtk post`) and real-time (`mrtk run`). HAS is a free, global high-accuracy SSR service (orbit / clock / code bias) in the GTRF/ITRF2020 frame; the HAS Initial Service broadcasts no phase biases or ionosphere/troposphere corrections, so this release targets float PPP. The decoder was cross-validated bit-exact against the cssrlib reference implementation. (BDS PPP-B2b is planned next in the series.)

### Added

- **Galileo HAS E6-B C/NAV decoder** (`src/has/`, [PR #214](https://github.com/h-shiono/MRTKLIB/pull/214)) — a new decoder collects HAS pages (keyed by Message ID / page ID), runs the **RS(255,32,224)** erasure decoder over GF(256) to recover each HAS message, and decodes Mask + Orbit + Clock + Code-bias + Phase-bias (MT1) blocks into `ssr_t`, feeding the existing `satpos_ssr()` / `corr_meas()` SSR application path. The RS decoder builds its systematic generator matrix at init (no embedded tables) and was validated against ICD Annex C; the MT1 decoder was cross-validated **bit-exact against cssrlib** over 428 MT1 messages on a live mosaic-G5 capture.
- **`correction = "gal-has"`** for PPP modes — wires HAS corrections through the SSR branch (orbit, clock, code bias) with a HAS-specific bias-code selector (same-frequency fallback). Supported in post-processing and real-time, with `satellite_ephemeris = "brdc+ssrapc"`. Sample configs `conf/has/ppp_gal_has.toml` (post) and `conf/has/run_gal_has.toml` (real-time).
- **`mrtk l6extract` HAS extraction** — extracts Galileo HAS pages from SBF **GALRawCNAV** (block 4024) into a `.has` file consumed by `mrtk post`. The same release also adds mosaic-G5 QZSS **L6E** extraction from SBF block **4271** (byte-identical to L6D block 4270 apart from the Source field), written per-PRN +10 above the L6D PRN.
- **Bundled HAS regression tests** — `tests/data/has/has_testdata.tar.gz` (~2.1 MB) ships a block-filtered 15-minute mosaic-G5 slice (`G5P3162a_15m.sbf`) plus a `has_*` ctest pipeline (extract → convert → float PPP → accuracy gate). A trim-equivalence proof shows the trimmed slice is byte-identical to the corresponding full-hour window (`.has` records and OBS records identical; PPP solutions bit-identical over all common epochs).

### Known limitations

- **Float PPP only** — the HAS Initial Service broadcasts no phase biases, so integer PPP-AR is not yet possible; it is planned for when HAS reaches Full Operational Capability (FOC) with phase biases.
- **No ionosphere / troposphere corrections** — HAS carries none; troposphere is estimated (`est-ztd`) and the iono-free combination is used, as in MADOCA-PPP.
- **Absolute accuracy under investigation** — over 1 h of live data the HAS float solution sits ~0.5–0.6 m horizontal from a cm-grade ITRF reference, larger than mature PPP would give; the accuracy investigation is open ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)). Day-to-day repeatability is good (RMS E 7.5 / N 7.3 / U 38 cm).
- **GPS + Galileo only** — the constellations HAS corrects.

### References

- Galileo HAS SIS ICD, Issue 1.0 (May 2022).
- cssrlib (MIT License, © 2021 Rui Hirokawa,
  <https://github.com/hirokawa/cssrlib>), used as an independent development-time
  cross-reference only — not bundled with or linked into MRTKLIB.

## [v0.6.14] - 2026-06-10

**Real-time CLAS handover robustness + cssr2rtcm3 / VRS carrier-phase quality.** Two real-time reliability fixes. (1) Real-time CLAS PPP-RTK (`mrtk run`) no longer drops permanently to Single after a QZSS L6 satellite handover — the single-stream L6D demux now keeps each channel locked to one coherent PRN and re-locks across a handover for every rover format (the re-lock clock previously stalled for RTCM2/RTCM3 rovers). (2) The `mrtk cssr2rtcm3` VRS/OSR carrier phase no longer leaks phase-bias-wrap jumps or stale-slot carrier glitches, removing the cycle slips behind the downstream RTK fix-rate gap and vertical sawtooth.

### Fixed

- **Real-time CLAS no longer freezes on a QZSS satellite handover** ([#197](https://github.com/h-shiono/MRTKLIB/issues/197), [#205](https://github.com/h-shiono/MRTKLIB/issues/205); PRs [#200](https://github.com/h-shiono/MRTKLIB/pull/200), [#201](https://github.com/h-shiono/MRTKLIB/pull/201), [#209](https://github.com/h-shiono/MRTKLIB/pull/209)) — in real-time PPP-RTK the UBX/SBF single-stream L6D demux locked channel 0 to the first PRN it saw and never released it, so when that QZS set below the horizon corrections froze and the solution dropped to Single (`age=1e4`) permanently until a restart. The demux now (a) keeps each CLAS channel locked to a single coherent active-source PRN (no multi-PRN subframe-interleave corruption on a D9C-class 2-channel receiver) and (b) re-locks to a live PRN after the locked one goes silent (handover). The re-lock timeout clock now advances for **RTCM2/RTCM3 rovers** too (it was driven by `raw[0].time`, which a decoded-RTCM rover never updates, so the timeout never fired — the root cause of the "drops to Single and never recovers" reports). Verified by replaying a captured stream that froze on a real handover: the channel now re-locks within ~14 s and stays Fix instead of freezing.
- **cssr2rtcm3 / VRS phase-bias-wrap repair applied to the output carrier** ([#97](https://github.com/h-shiono/MRTKLIB/issues/97), [#98](https://github.com/h-shiono/MRTKLIB/issues/98); PR [#207](https://github.com/h-shiono/MRTKLIB/pull/207)) — the ±100-cycle CLAS phase-bias-wrap repair (`clas_osr_zdres()`) was computed but never applied to the synthesized VRS/OSR carrier phase (the port kept only the PPP-RTK ambiguity-state half of upstream's two output variants). On a CLAS phase-bias (ST5) wrap, ~100 cycles (~19 m at L1) leaked into the base carrier, forcing a cycle slip on the downstream RTK rover. Now applied to `obs[].L` in the VRS fill — prime suspect for the cssr2rtcm3 fix-rate gap vs mosaic-CLAS (#98) and vertical sawtooth (#97).
- **cssr2rtcm3 / VRS signal-slot desync and dead-satellite emission** ([#98](https://github.com/h-shiono/MRTKLIB/issues/98); PR [#208](https://github.com/h-shiono/MRTKLIB/pull/208)) — the reused VRS dummy obs buffer could carry a stale per-signal code from a previous epoch, desyncing the OSR signal-slot order from `smode` and leaking a stale carrier value (observed as single-epoch ~1153 m carrier-phase glitches on Galileo E5a when the receiver-tracked signal set differed from the CLAS-corrected set). VRS obs codes are now set unconditionally from `smode`, unused slots cleared, and satellites with no usable observation (invalid MSM rough range 255) are no longer advertised. CLAS RTCM3 output is byte-identical for `nf=2`.
- **`mrtk relay -t` now writes a trace file** ([#79](https://github.com/h-shiono/MRTKLIB/issues/79); PR [#204](https://github.com/h-shiono/MRTKLIB/pull/204)) — `relay` did not create the runtime context, so `trace*()` no-opped and `-t <level>` produced no file. The context is now created when a trace level is requested and torn down on both exit paths (including the `strsvrstart` failure path, which also now frees its stream converters).

### Added

- **cssr2rtcm3 OSR carrier-phase self-consistency analyzer** ([#206](https://github.com/h-shiono/MRTKLIB/pull/206)) — `scripts/analysis/osr_residual.py`, a no-ephemeris diagnostic that decodes the RTCM3 (MSM7 + 1005) emitted by `mrtk cssr2rtcm3` and, per satellite, tracks geometry-free phase, code-minus-carrier and lock-time to surface carrier discontinuities (slips, bias-wrap, glitches) and satellites advertised with an invalid rough range. Used to root-cause the #97/#98 OSR-quality defects above.

### Changed

- **Documentation**: single-port relay-back VRS setup guide for cssr2rtcm3 ([#117](https://github.com/h-shiono/MRTKLIB/issues/117), PR [#202](https://github.com/h-shiono/MRTKLIB/pull/202)); CI retries transient `taplo` download failures ([#203](https://github.com/h-shiono/MRTKLIB/pull/203)).

## [v0.6.13] - 2026-06-07

**Enhanced PPP-RTK SPP seed; RINEX converter frequency unification.** The CLAS PPP-RTK / VRS-RTK per-epoch single-point seed now uses the v0.6.10 SPP error model (C/N0 weighting + TDCP jump-reject) by default, improving kinematic fix rate and the fixed-epoch error tail while leaving static positioning unchanged. Separately, `mrtk convert` (RINEX converter) unifies its frequency indexing on the obsdef tables, reordering some observation-type columns (no positioning impact).

### Added

- **Enhanced a-priori SPP seed for PPP-RTK/VRS** ([#196](https://github.com/h-shiono/MRTKLIB/pull/196)) — the single-point fix that seeds (and, on a filter reset, re-seeds) the CLAS/VRS precise filter can apply the proven v0.6.10 SPP error model. New `[positioning.clas] enhanced_spp_seed` profile (`off` / `cn0+tdcp` / `cn0+tdcp+robust`), applied to a **private** SPP option copy so the CLAS measurement model is untouched (`err[5]/err[6]` mean C/N0 in SPP but iono/trop in the CLAS engine). On the PPC urban benchmark: mean fix rate +1.0 pp, fixed-epoch p95 3.23 m → 3.02 m. IGG-III robust is an explicit open-sky opt-in (it can trip fix-and-hold mis-fixes in deep urban canyons). Applies to real-time (`mrtk run`) too.

### Changed

- **Enhanced SPP seed on by default** (`cn0+tdcp`) ([#196](https://github.com/h-shiono/MRTKLIB/pull/196)) — `prcopt_default` now enables the C/N0 + TDCP seed for PPP-RTK/VRS. **Positioning change** for those modes (kinematic improves; the static regression suite is byte-close and within tolerances). Set `enhanced_spp_seed = "off"` to restore prior behaviour. Plain PPP / PPP-AR are unaffected (the seed coupling there was investigated and found inert).
- Removed 31 deprecated commented `# constellations` / `# frequency` keys from the shipped configs (superseded by the active `systems` / `signals` keys); no value change.
- **RINEX converter unified on obsdef frequency indexing** ([#71](https://github.com/h-shiono/MRTKLIB/issues/71)) — `mrtk convert` (convrnx) now derives observation-type frequency indices from `code2freq_idx()`, the obsdef-based mapping already used by every receiver decoder, the RINEX parser, RTCM3 and CLAS. The legacy fixed per-band `code2idx()` / `band2idx_fixed()` are removed. **Output change (converter only, no positioning impact):** RINEX obs-type columns now follow obsdef band order, so Galileo lists **E5a before E5b** and QZSS lists **L5 before L2** (BeiDou columns reorder similarly). The `-f` / `--freq N` band count keeps its meaning but now selects the same N bands the positioning engines use. Positioning output is byte-identical (the obsdef tables are untouched).

### Known limitations

`mrtk convert` does not emit two rare signals that have no slot in the obsdef frequency tables. Adding slots for them would perturb GLONASS / BeiDou positioning, so the tables are intentionally left as-is ([#71](https://github.com/h-shiono/MRTKLIB/issues/71)):

- **GLONASS G3 (CDMA, GLONASS-K2 only)** — no `obsdef_GLO` slot.
- **BeiDou B2a+b (AltBOC)** — maps to the 6th obsdef slot, beyond the converter's 5-band `--freq` mask.

### Tests

- `utest_t_freqidx` — pins the `code2freq_idx()` (sys, code) → frequency-index contract for GPS/GLONASS/Galileo/QZSS/BeiDou, including the GLONASS G3 regression guard.

## [v0.6.12] - 2026-06-03

**Real-time MADOCA-PPP multi-GNSS signal selection.** Brings the real-time (`mrtk run`) path up to parity with post-processing for non-GPS constellations: Galileo and QZSS are now used, GLONASS L2C/A can be selected, and the obsdef signal tables survive in-process restarts. **This is a positioning change** for real-time MADOCA-PPP (more constellations enter the solution); post-processing outputs are unchanged.

### Added

- **Non-GPS signals in real-time MADOCA-PPP** ([#184](https://github.com/h-shiono/MRTKLIB/issues/184), PR #185) — `rtkrcv` now applies the configured PPP signal selection (`apply_pppsig()`) at server start, mirroring the post-processing path. Without it the obsdef tables kept their defaults and the engine could only form the iono-free pair for GPS, silently dropping Galileo/QZSS/BeiDou. IGS-product PPP still skips it (#135) so the receiver's actual 2nd band survives.
- **`[positioning].signals` drives raw-decoder code selection** ([#187](https://github.com/h-shiono/MRTKLIB/issues/187), PR #190) — the signal list is now authoritative for which observation code occupies each band's slot during decoding, so e.g. **GLONASS L2C/A** can be used as the iono-free 2nd frequency on an L2C/A-only receiver (Septentrio mosaic-CLAS) without the legacy `-RL2C` option. New `mrtk_sigcfg_freq_idx()` helper; `raw_t` carries the resolved `sigcfg`. **Phase 1 covers the Septentrio (SBF) decoder**; other decoders, the RTCM3 obs path and `convbin` follow in [#189](https://github.com/h-shiono/MRTKLIB/issues/189). The `-R/-G` receiver options are retained as the fallback when `signals` is unset.
- **Unit tests** — `utest_t_obsdef` (obsdef idempotency/reset) and `utest_t_sigcfg_decode` (sigcfg-driven per-code slotting), both env-independent.

### Changed

- **obsdef signal selection is idempotent across `rtkrcv` restarts** ([#186](https://github.com/h-shiono/MRTKLIB/issues/186), PR #188) — `set_obsdef()` now rebuilds from a pristine default snapshot instead of mutating in place, and a new `reset_obsdef()` is applied before re-selecting signals at server start. A `load`+`restart` that changes the correction source or signal selection (including switching to `correction = "igs"`, which skips `apply_pppsig()`) can no longer inherit a trimmed obsdef. Bit-identical on the first/single configuration.
- **Docs** — `[positioning].signals` is documented as the recommended, authoritative signal-selection surface (overrides `frequency` / the `[signals]` presets, derives the frequency count, and drives decoder code selection). The `[signals]` preset section is marked **legacy** (coarse, no per-code control, no GLONASS entry). List every band you want — `signals = ["R2C"]` alone derives a single frequency.

### Fixed

- **`init_raw()` initializes the new `raw_t.sigcfg`/`sigcfg_set` fields** (PR #190 review) — `init_raw()` sets members individually, so the `malloc()`+`init_raw()` paths (stream converter, `convbin`) could otherwise evaluate the sigcfg-driven branch on uninitialized state. Defaults to the legacy path.

### Known limitations

- Decoder code-selection from `[positioning].signals` is **Septentrio/SBF only** in this release; the remaining decoders, RTCM3 observations and `convbin` are tracked in [#189](https://github.com/h-shiono/MRTKLIB/issues/189) (Phase 2).
- GLONASS in MADOCA-PPP requires dual-frequency observations (G1 + G2). On a GLONASS-L2C/A receiver, list `"R2C"` in `[positioning].signals`; an L2P-capable receiver works out-of-the-box.

## [v0.6.11] - 2026-05-25

**Tooling / developer experience** — no positioning change; all binaries and solution outputs are **bit-identical** to v0.6.10. Establishes an enforced formatter baseline, adds a smartphone SPP benchmark, and speeds up CI.

### Added

- **GSDC-2023 smartphone SPP benchmark** ([#165](https://github.com/h-shiono/MRTKLIB/issues/165)) — a harness to evaluate SPP on Google's GSDC-2023 smartphone dataset, where the v0.6.10 SPP accuracy work (#116) is meant to pay off. `run_gsdc_benchmark.py` runs `mrtk` SPP (`gsdc_to_rinex.py` converts `device_gnss.csv` → RINEX, `download_brdc.py` fetches broadcast ephemeris); `compare_gsdc.py` scores NMEA vs the GSDC `ground_truth.csv`, reporting the official GSDC score (mean of p50 & p95) and a coverage (`Cov%`) column. Config `conf/benchmark/gsdc_p0.toml`; docs [`docs/reference/benchmark-gsdc.md`](docs/reference/benchmark-gsdc.md).
- **CI formatter gate** ([#166](https://github.com/h-shiono/MRTKLIB/issues/166), PR #179) — a build-free `.github/workflows/format.yaml` runs `clang-format --dry-run --Werror`, `taplo fmt --check`, and `ruff format --check` on every push / PR. Check-only (no auto-apply push-back); pinned tool versions (clang-format 21.1.6 + ruff 0.15.2 via pip, taplo 0.10.0 release binary verified by SHA-256); reuses `.clang-format-ignore`. `ruff check` (lint) is not gated.

### Changed

- **Repo-wide format sweep** (#166, PR #177) — `clang-format` (48 files), `taplo fmt` (3), and `ruff format` (23) applied across the tree with **no functional change**. A new `.clang-format-ignore` excludes vendored `src/core/tomlc99` and RTKLIB-derived `util/`; `.git-blame-ignore-revs` records the three sweep commits so `git blame` skips them.
- **Faster, network-free regression CI** (#175) — `ctest` runs in parallel (`-j4`, BLAS pinned to one thread/process for deterministic PPP-AR), timeout raised to 20 min; the IONEX TEC fixture is vendored (`tests/cmake/download_tec.cmake`) with an integrity check, removing a per-run network download.

### Docs

- `CONTRIBUTING.md` and `CLAUDE.md` document the three pinned formatters, their config files, the vendored-code exclusions, and local fix commands.

## [v0.6.10] - 2026-05-24

**Feature** — single-point positioning (SPP) accuracy enhancements: C/N0 weighting, IGG-III robust estimation with a pre-robust acceptance gate, and time-differenced carrier phase (TDCP) velocity + jump rejection. All opt-in and **default-off**, so existing behaviour is bit-identical.

### Added

- **SPP C/N0 (Sigma-ε) pseudorange weighting** (#116) — `varerr()` gains an optional SNR-dependent variance term, identical in form to the RTK engine's. Exposed as `[kalman_filter.measurement_error] snr_max / snr_error` (legacy `stats-snrmax` / `stats-errsnr`); this also makes the RTK engine's previously-unreachable SNR term configurable. `snr_error = 0` (default) → off.
- **SPP IGG-III robust re-weighting** (#116) — `estpos()` down-weights/rejects pseudorange outliers via a three-segment equivalent-weight function on the MAD-standardised residual. Gated by `[positioning] robust = "igg3"` (`robust_k0` / `robust_k1`); `robust = "off"` (default) → bit-identical.
- **SPP pre-robust acceptance gate** (#116) — when robust is active, the chi-square gate runs on the pre-robust all-satellite residuals so the weighting cannot defeat it (the piece that turns C/N0 + robust into a clean win rather than a tail-inflating one).
- **SPP TDCP velocity, slip detection and jump rejection** (#116) — `resdop()` uses the time-differenced carrier-phase rate (mm/s-class) when locked and slip-free, falling back to Doppler; a SPP-local cycle-slip detector and a TDCP-vs-code jump-rejection QC remove position spikes. Gated by `[positioning] tdcp` / `tdcp_jump`; `tdcp = false` (default) → bit-identical.
- **Benchmark `single` mode** — `scripts/benchmark/run_benchmark.py` gains an SPP mode (and prefers the unified `mrtk post`, with `rnx2rtkp` fallback); `conf/benchmark/single.toml` enables the features for evaluation.
- **Design record** [`docs/design/spp-accuracy.md`](docs/design/spp-accuracy.md) — rationale, per-step before/after benchmarks, and the deferred P5/P6.

### Performance

- On the PPC-Dataset (six urban-driving runs, mean), enabling the features improves SPP vs the baseline: **<2 m fix rate 41.2 → 61.2 %**, median (p68) **5.61 → 2.83 m**, p95 **17.71 → 12.42 m**, RMS **17.07 → 7.54 m**.

### Notes

- P5 (common-mode clock-jump) and P6 (position EKF) are deferred to a smartphone benchmark follow-up ([#165](https://github.com/h-shiono/MRTKLIB/issues/165)), where clock jumps and large jitter actually occur.

## [v0.6.9] - 2026-05-24

**Feature** — IGS-product **integer PPP-AR**: resolve integer ambiguities for `correction = "igs"` using satellite phase biases from a Bias-SINEX OSB product (post-processing).

### Added

- **Integer PPP-AR for `correction = "igs"`** (#142) — in the uncombined measurement model (`ionosphere = "est-stec"`), `corr_meas()` applies the per-signal satellite **code bias to `P`** and **phase bias to `L`** from the Bias-SINEX OSB (e.g. COD MGEX IAR `OSB.BIA`), making the float ambiguity integer-recoverable so `ppp_amb_ILS` can fix wide-/narrow-lane. Gated on uncombined mode, so the float iono-free path stays bit-identical.
- **Bias-SINEX phase-bias source** in `udsatpb()` (`pppsatpb` gains `2:bia`) — previously only SSR/FCB fed `nav->osb.spb`, so file-based OSB phase biases were loaded then dropped. Only reached when no SSR/FCB phase bias exists, so MADOCA / CLAS / VRS are unaffected.
- **Configs** `conf/igs/rnx2rtkp_igspppar.toml` (GPS+Galileo) and `conf/igs/rnx2rtkp_igspppar_gps.toml` (GPS-only).
- **Regression tests** `igs_pppar_ge` (GPS+GAL, asserts integer-fix rate via the new `compare_pos_abs.py --min-fix-rate`) and `igs_pppar_gps` (GPS-only, accuracy + dual-frequency AR path). Validated on GEONET FUJISAWA vs the GSI F5 coordinate; the IGS float PPP is cross-checked against upstream RTKLIB 2.4.3 (≈8.4 cm 3D, equivalent).
- **IGS-RTS PPP quick-start guide** `docs/guide/quickstart-igs-rts.md` and real-time sample `conf/igs/rtkrcv_igsrts.toml` (#148).

### Fixed

- **PPP-AR zero-ambiguity Kalman update** — the extra-wide-lane step called the filter with `na = 0` on a dual-frequency setup, invoking LAPACK `DGETRF` with `n = 0` and aborting the whole AR before wide-/narrow-lane. Now guarded (`na <= 0` is a no-op). Latent bug; benefits any dual-frequency PPP-AR. Multi-frequency AR (MADOCA / CLAS) is unaffected.

### Changed

- `resolve_correction()` — `correction = "igs"` with ambiguity resolution now requires `ionosphere = "est-stec"` (the iono-free combination has one ambiguity per satellite, so AR would otherwise be a silent no-op).

### Files Changed

| File | Change |
|------|--------|
| `src/pos/mrtk_ppp.c` | apply OSB per-signal code/phase bias in `corr_meas` for uncombined `igs` |
| `src/pos/mrtk_rtkpos.c` | Bias-SINEX phase-bias source in `udsatpb` (+ stale-bias clearing) |
| `src/pos/mrtk_ppp_ar.c` | guard zero-ambiguity Kalman update (DGETRF n=0) |
| `src/pos/mrtk_opt.c`, `src/pos/mrtk_options.c`, `include/mrtklib/mrtk_opt.h` | `igs`+AR validity; `pppsatpb` `2:bia` |
| `conf/igs/rnx2rtkp_igspppar*.toml`, `tests/data/igs/igs_testdata.tar.gz`, `CMakeLists.txt` | PPP-AR configs + regression tests + trimmed OSB |
| `scripts/tests/compare_pos_abs.py` | `--min-fix-rate` integer-fix-rate assertion |
| `docs/guide/configuration.md`, `docs/guide/quickstart-igs-rts.md`, `conf/igs/rtkrcv_igsrts.toml` | PPP-AR + RTKLIB cross-val docs; IGS-RTS guide (#148) |

## [v0.6.8] - 2026-05-23

**Feature** — real-time **IGS-RTS float PPP** via the `correction = "igs-rts"` axis (RTCM-SSR / IGS-SSR), and the fix that routes it through the correct measurement model.

### Added

- **`correction = "igs-rts"`** (#138) — conventional float PPP driven by a real-time RTCM-SSR / IGS-SSR (MT4076) correction stream (IGS01/03, CNES `CLK9x`, BKG, etc.). The decode-and-apply pipeline was already inherited from the MADOCA-via-RTCM integration; this unlocks the axis. `resolve_correction()` removes `igs-rts` from the reserved-reject (`gal-has` / `bds-b2b` stay reserved), adds it to the PPP validity matrix, and requires `satellite_ephemeris = "brdc+ssrapc"` / `"brdc+ssrcom"`. It is **not** auto-inferred (it shares `brdc+ssrapc` with `qzs-madoca`), so it must be set explicitly.
- **`conf/igs/rnx2rtkp_igsrts.toml`** sample config.
- **`igsrts` regression test** — AIRA00JPN (Aira, Japan, IGS) GPS+GAL, IGS combined RTCM-SSR + broadcast eph, validated against an IGS final SINEX coordinate (3D 1σ ≈ 0.18 m float; cross-checked against upstream RTKLIB 2.4.3 `rnx2rtkp` on identical inputs).
- **`docs/releases/release-notes-v0.6.7.md`** — backfilled (was missing).

### Changed

- **`corr_meas()`** routes `igs-rts` through the **RTKLIB float-PPP measurement model** (shared with `correction = igs`), not the MADOCA SSR-bias path. The satellite orbit/clock still come from `satpos_ssr` (`EPHOPT_SSRAPC`); only the receiver measurement model changes. The per-signal RTCM-SSR code/phase bias is not applied — RTCM-SSR uses a different bias convention than MADOCA-CSSR (the code bias has the opposite sign), and applying it via the MADOCA path biases the solution by metres. The MADOCA / `gal-has` / `bds-b2b` SSR path is unchanged (bit-identical).

### Files Changed

| File | Change |
|------|--------|
| `src/pos/mrtk_opt.c` | unlock `CORR_IGS_RTS` in `resolve_correction()` (validity matrix + sateph guard) |
| `src/pos/mrtk_ppp.c` | route `igs-rts` through the RTKLIB float-PPP measurement model in `corr_meas` |
| `conf/igs/rnx2rtkp_igsrts.toml`, `conf/igs/rnx2rtkp_igsrts_test.toml` | sample + regression-test configs |
| `tests/data/igs/igsrts_testdata.tar.gz`, `CMakeLists.txt` | `igsrts` regression test |
| `docs/design/configuration.md`, `docs/reference/config-options.md` | `igs-rts` documented as implemented |

## [v0.6.7] - 2026-05-21

**Feature** — conventional **IGS precise-products float PPP** via a new `correction` configuration axis, plus a fix that lets **F9P-class multi-GNSS receivers** (GAL E5b / BDS B2I) actually use Galileo and BeiDou in iono-free PPP.

### Added

- **`correction` configuration axis** (#130, #136) — decouples the correction source from `mode`. Implemented values `none | igs | qzs-madoca | qzs-clas` (reserved, enum-only: `igs-rts | gal-has | bds-b2b`). `resolve_correction()` infers the source from `mode` + `satellite_ephemeris` when `correction` is omitted, and validates the (mode, correction) pair.
- **IGS precise-products float PPP path** — `corr_meas()` IGS branch applies optional P1-C1/P2-C2 DCB from `nav->cbias`, lets the float phase-ambiguity absorb the satellite phase bias, and never discards a measurement for a missing SSR bias. Reads SP3 / CLK / Bias-SINEX / ERP files.
- **IGS-products PPP regression test** (#137) — GSI GEONET station 3034 (FUJISAWA), GPS+GAL, validated against the published GSI daily coordinate (`igs_setup`/`igs_ppp`/`igs_ppp_check`/`igs_cleanup`).
- **IFLC frequency-fallback regression test** (#135) — ECJ02 u-blox F9P, 1 h window, exercising the GAL E5b / BDS B2I iono-free fallback against a full-day static-PPP reference coordinate (lightweight 0.9 MB data archive).
- **`compare_pos_abs.py`** — `--llh` and `--ecef` fixed-reference modes.

### Changed

- **`corr_meas()`** now branches by correction source (IGS files / SSR / none), replacing the previous SSR-only measurement path.
- For `correction = igs`, the iono-free pair is selected from the **available** observations (data-driven), and the legacy `pos2-sig` obsdef reshaping is skipped so a receiver's actual 2nd band survives. A one-line-per-system stderr notice reports any non-nominal 2nd-band auto-selection.

### Fixed

- **#135** — GAL E5b (`C7Q`) / BDS B2I (`C7I`) satellites are no longer silently dropped from iono-free IGS-product PPP on receivers without E5a/B3I (e.g. u-blox ZED-F9P). The fix is gated on `correction == igs`, is a no-op when the conventional slot-1 band is present (IGS geodetic regression `.pos` is bit-identical), and leaves MADOCA / CLAS / RTK paths unchanged.

### Files Changed

| File | Change |
|------|--------|
| `src/pos/mrtk_opt.c`, `include/mrtklib/mrtk_opt.h` | `correction` enum + `resolve_correction()` |
| `src/pos/mrtk_ppp.c` | `corr_meas` IGS/SSR/none branches; data-driven IFLC pair; auto-select notice |
| `src/pos/mrtk_spp.c` | data-driven IFLC 2nd-frequency for `correction=igs` |
| `apps/rnx2rtkp/rnx2rtkp.c` | `resolve_correction()` wiring; gate `apply_pppsig` off for IGS PPP |
| `conf/igs/*.toml` | IGS PPP sample configs |
| `tests/data/igs/*`, `CMakeLists.txt` | `igs_ppp` and `igs_iflc` regression tests |
| `scripts/tests/compare_pos_abs.py` | `--llh` / `--ecef` reference modes |
| `docs/design/configuration.md` | correction-axis design and validity matrix |

## [v0.6.6] - 2026-05-10

**Refactor** — unified `mrtk` subcommand help format and added GNU-style long-option aliases (`--config`, `--output`, `--start`, `--end`, `--interval`, `--trace`, `--input`, `--nav`, `--device`, `--port`, `--freq`, `--help`) across all 10 subcommands. No behavior change for existing scripts; no positioning-engine numerics modified.

### Added

- **Long-option aliases** for the most-used short flags in every `mrtk` subcommand. Implemented as a pre-pass that rewrites `argv[i]` pointers to existing short forms, so per-subcommand argument-parsing loops are untouched. Discoverable via `mrtk <subcommand> --help`.
- **`-h` / `--help` flag** added to eight subcommands that previously had no help flag at all (`run`, `ssr2obs`, `ssr2osr`, `bias`, `dump`). `relay`, `cssr2rtcm3`, and `l6extract` already supported `-h` / `--help`.
- **Shared CLI helpers** in `include/mrtklib/mrtk_cli.h` and `src/core/mrtk_cli.c`:
  - `mrtk_normalize_args()` — long→short alias pre-pass.
  - `mrtk_is_help_flag()` — recognises `-h` / `--help`.
- **`scripts/analysis/compare_rtcm3.py`** — RTCM3 byte-level diff utility preserved from the cssr2rtcm3 development workflow (PR #103).

### Changed

- **All subcommand help text** rewritten to a consistent `mrtk <subcommand>: <description>` header followed by a unified Usage / Options / Examples layout, replacing the legacy binary-name headers (`usage: rtkrcv`, `usage: rnx2rtkp`, `Synopsis convbin`, `NAME: recvbias`, etc.).
- **Help flags within subcommands**: nine subcommands now use `-h` / `--help`. Two intentional exceptions are preserved for backward compatibility:
  - `mrtk post`: `-h` remains the fix-and-hold AR flag; help is `-?` / `--help`.
  - `mrtk convert`: `-h FILE` remains the HNAV-output flag; help is `--help`.
- **`docs/guide/cli.md`** — option tables now show both `-short` and `--long` forms and call out the `-h` exceptions.
- **`docs/reference/rtkrcv-clas-realtime.md`** — retitled to "via `mrtk run`"; all in-text references to legacy `rtkrcv` / `rnx2rtkp` binaries updated to the unified-CLI form.

### Fixed

- N/A (refactor only, no functional bug fixes).

### Files Changed

| File | Change |
|------|--------|
| `apps/{convbin,cssr2rtcm3,dumpcssr,l6extract,recvbias,rnx2rtkp,rtkrcv,ssr2obs,ssr2osr,str2str}.c` | Unified help text, long-option aliases, help-flag handling |
| `include/mrtklib/mrtk_cli.h` | New — shared CLI helpers (long-alias map, help-flag recogniser) |
| `src/core/mrtk_cli.c` | New — implementation |
| `CMakeLists.txt` | Add `src/core/mrtk_cli.c`, version 0.6.5 → 0.6.6 |
| `docs/guide/cli.md` | Show both short and long forms; `-h` exceptions documented |
| `docs/reference/rtkrcv-clas-realtime.md` | "via `mrtk run`"; legacy binary refs updated |
| `scripts/analysis/compare_rtcm3.py` | New — RTCM3 byte-level diff (PR #103) |
| `CHANGELOG.md` | v0.6.6 entry |
| `mkdocs.yml` | v0.6.6 in Releases navigation |
| `README.md`, `CLAUDE.md` | v0.6.6 roadmap entry |

### Test Results

61/63 tests pass — identical to develop baseline. The two pre-existing failures (`rtkrcv_rt`, `madocalib_pppar_ion_check`) reproduce on the baseline with the same numerical signatures (3D RMS 0.016186 m on baseline vs 0.016324 m here, well within numerical noise). Verified by re-running the same two tests in a worktree at `origin/develop`'s pre-refactor commit. **Zero regressions introduced.**

### PRs

- [#104](https://github.com/h-shiono/MRTKLIB/pull/104) — `refactor(cli): unify subcommand help format and add long-option aliases`

## [v0.6.5] - 2026-05-10

**Feature** — first official release of `mrtk cssr2rtcm3` (real-time CSSR→RTCM3 converter) and `mrtk l6extract`, with a Septentrio mosaic-G5 P3 hardware integration guide and a 24-hour endurance test.

### Added

- **`mrtk cssr2rtcm3` — public release** of the real-time QZSS CLAS L6D (CSSR) → RTCM3 MSM7 converter. Lets RTCM3-capable receivers consume CLAS as a Virtual Reference Station source. Outputs `1005` / `1006` base-station messages and MSM7 for GPS / Galileo / QZSS, with configurable signal remap (`G2X→2W`, `E1X→1C`, `E5X→5Q`, `J2X→2L`), selectable SNR model (fixed or elevation-based), and mosaic-CLAS-compatible station ID. Default config in `conf/cssr2rtcm3.toml`.
- **Elevation-based L6D PRN auto-selection** in `cssr2rtcm3` with configurable threshold (`l6d_elmin`, default `10°`), 30-second timeout, and 5° hysteresis. `l6d_prn_fixed` available to lock the source PRN. The legacy `-prn` flag is deprecated.
- **`mrtk l6extract` subcommand** — offline L6D / L6E frame extractor for SBF and UBX logs.
- **Septentrio mosaic-G5 P3 hardware integration guide** (`docs/hardware/cssr2rtcm3-mosaic-g5.md`) covering RxTools setup, `cssr2rtcm3 → mosaic-G5` VRS-RTK wiring, the alternative `mrtk run` PPP-RTK path, and a published 24-hour static endurance result (Fix 72.05 % / Float 27.94 %, 87,839 epochs).
- **`module:cssr2rtcm3` GitHub label** for issue/PR triage along the module axis (PR #99).
- **Plotting helpers** under `scripts/plotting/`: `parse_pvt.py` (NMEA / SBF parser with rigorous ECEF→ENU), `plot_pos.py` (ENU comparison plotter, supports CSV save), `sbf_plot.py` (real-time SBF position monitor).
- **Positioning-engines reference** (`docs/guide/positioning-engines.md`) explaining RTK vs. VRS-RTK vs. PPP-RTK.

### Fixed

- **Long-running daemon stability** — `actualdist()` now caps satellite enumeration at `MAXOBS` and skips non-CLAS systems (`d028b0c`, `7fb497f`), eliminating the `MAXSAT` overflow / GLONASS RK4 hangs that would otherwise stall multi-day runs.
- **10-minute DGPS dips eliminated** — broadcast-ephemeris IODE rollover used to leave CLAS SSR pointing at a vanished IODE for ~55 s, causing RTK to fall back to DGPS. New `nav_t.eph_prev` slot bridges the gap (`3a8cc51`).
- **L5 / E5a OSR corrections** — `clas_ssr2osr()` now applies CLAS L5/E5a corrections instead of leaving them invalid (`361b6df`).
- **Galileo / QZSS in MSM output** — Galileo and QZSS are now emitted in the RTCM3 stream (`21f7b1f`, `985fc34`); Galileo ephemeris (1045) broadcast added (`f5f2748`); broadcast ephemeris resent every 30 s (`c2ba3b6`).
- **VRS base position latched on first SPP fix** (`4fa4d65`) — removes the dominant cause of Float-only RTK on the converter side.
- **`osr[]` per-epoch clearing** in `clas_ssr2osr()` (`0145c30`) — prevents stale P / Φ being carried forward when no new correction arrived for a satellite.
- **δBIAS discontinuity compensation** per IS-QZSS-L6-005 §5.5.3.2 (`2b7580e`).
- **Ephemeris lookup via `seleph()`** with IODE matching (`d64893b`).
- **Same-frequency code fallback** in `clas_osr_corrmeas()` so CLAS bias matching does not strand satellites that broadcast a different code on the same frequency (`d8d2f4b`).
- **VRS PP**: base position init enabled for VRS-RTK in post-processing, plus `selfreqpair` fallback in `zdres_sat` for E5a observations (`b034d48`, `ea296db`, `5295229` Galileo-only scope); regression dataset reaches 98.5 % Fix.
- **PVT-time-based RTCM3 pacing** at the 1 s grid (`e729983`) — RTCM3 delivery rate up to ~99.5 %.
- **SBF Type-2 sub-blocks** processed when the Type-1 signal is not in `obsdef` (#69 / `a3a1203`).

### Changed

- **`-prn` deprecated** in `cssr2rtcm3` in favour of `l6d_elmin` auto-selection. The flag is still accepted but emits a deprecation warning.

### Documentation

- **mosaic-G5 RTCMv3 input gotcha** documented after a 24h SPP-stuck diagnosis: on firmware `20250611b`, the receiver does not reliably auto-detect RTCMv3 — the receive-side port must be set to `RTCMv3` explicitly (`0ea0147`).
- **macOS serial setup**: use `/dev/cu.*` not `/dev/tty.*` for serial output (DCD blocking).

### Known limitations

- **Vertical-component dispersion (~30 s sawtooth)** — [#97](https://github.com/h-shiono/MRTKLIB/issues/97).
- **Fix-rate gap vs. mosaic-CLAS reference (~20 %)** — [#98](https://github.com/h-shiono/MRTKLIB/issues/98). Concentrated in two windows (h ≈ 04–05 and h ≈ 14–18 GPST); satellite count and correction age are healthy in both.

### Test Results

62/62 tests pass (no regressions).

## [v0.6.4] - 2026-04-16

**Patch** — rtkrcv stability fixes and GitHub Community Profile completion.

### Fixed

- **rtkrcv status-poll SIGSEGV** (#74) — `prstatus()` `mode[]` array had 8 entries but `PMODE_PPP_RTK`/`PMODE_VRS_RTK` etc. index beyond that. Expanded to 13 entries with bounds checks on both `mode[]` and `freq[]`.
- **rtkrcv status-path data race** (#74) — `prstatus()` shallow-copied `rtk_t` under lock, leaving `x`/`P`/`xa`/`Pa` aliased to heap buffers the processing thread keeps mutating via `rtkpos()`. Now extracts position + covariance diagonal into local variables under the lock and nulls the shared pointers after unlock.
- **rtkrcv SIGSEGV handler safety** (#82, #85) — Crash handler is now async-signal-safe (`write(2)` instead of `fprintf()`) and re-raises the signal after restoring the default handler, so OS core-dump capture still fires.

### Added

- **GitHub issue and PR templates** (#88) — Five issue templates (`bug_report`, `positioning_issue`, `feature_request`, `documentation`, `question`) plus a PR template with `ctest` slot and positioning-regression check.
- **Declarative label scheme** (#88, #90) — `.github/labels.yml` with 34 labels across six axes (type/module/mode/gnss/priority/status), synced to GitHub by `EndBug/label-sync@v2` on push to `main`.
- **CONTRIBUTING.md** (#92) — Issue reporting, fork + upstream-remote workflow, branch/PR conventions targeting `develop`, coding standards, positioning-regression guard, label reference, BSD 2-clause inbound=outbound.
- **SECURITY.md** (#92) — Private Vulnerability Reporting flow; scope explicitly also covers Code of Conduct reports via the same advisory channel.
- **CODE_OF_CONDUCT.md** (#92) — Contributor Covenant 2.1 verbatim.
- **Crash-diagnostic build flags** — `-rdynamic` on Linux for SIGSEGV backtrace symbolization.
- **CLAS real-time Grafana dashboard link** in README for users monitoring `mrtk run`.

### Test Results

62/62 tests pass (no regressions).

## [v0.6.3] - 2026-03-31

**Feature** — NTRIP v2 (HTTP/1.1) protocol support with auto-negotiation.

### Added

- **NTRIP v2 client** — HTTP/1.1 GET requests with `Host:` and `Ntrip-Version: Ntrip/2.0` headers; automatic `HTTP/1.1 200 OK` response parsing.
- **NTRIP v2 server** — HTTP/1.1 POST requests with `Transfer-Encoding: chunked` (replaces legacy `SOURCE` command).
- **Chunked transfer encoding** — Incremental, non-blocking decoder and stateless encoder in header-only `ntrip_chunk.h`.
- **Version auto-detection** — Tries v2 first, falls back to v1 transparently; per-stream `?ver=N` override.
- **`strsetntripver()`** — Public API for setting the global default NTRIP version.
- **URL percent-decoding** — `%XX` sequences in NTRIP user/password fields are now decoded (e.g., `%40` -> `@`).
- **NTRIP streams guide** — New documentation page (`docs/guide/ntrip.md`) with path format, version selection, TLS tunnel setup (stunnel/socat), and troubleshooting.
- **`t_ntrip` unit test** — 17 tests for chunked codec and HTTP helpers.

### Changed

- `ntrip_t` struct extended with version negotiation, chunked state, and host fields.
- `ntripc_con_t` struct extended with per-client NTRIP version tracking.
- NTRIP caster sends chunked encoding to v2 clients, raw data to v1 clients.

### Test Results

63/63 tests pass (62 existing + 1 new; no regressions).

## [v0.6.2] - 2026-03-13

**Enhancement** — Documentation site with MkDocs Material + Doxygen + GitHub Pages.

### Added

- **MkDocs Material documentation site** — Modern, responsive docs with dark mode toggle, search, and navigation tabs.
- **Documentation pages** — Landing page, installation guide, first-run tutorial, CLI reference, TOML configuration guide.
- **Configuration options reference** — Auto-generated from `conf2toml.py` MAPPING table via `scripts/docs/gen_config_ref.py`.
- **Doxygen API reference integration** — Separate HTML build linked from MkDocs site navigation.
- **GitHub Actions deployment** — `.github/workflows/docs.yaml` deploys to GitHub Pages on push to `main`.

### Changed

- `Doxyfile.in`: `HTML_OUTPUT` changed from `html` to `api` for MkDocs site integration.
- Existing technical docs (`benchmark.md`, `rtkrcv-clas-realtime.md`, `test-accuracy-methodology.md`) included in site navigation.

### Test Results

62/62 tests pass (no regressions).

## [v0.6.1] - 2026-03-12

**Enhancement** — TOML configuration UX improvements.

### Added

- **`positioning.systems` string list** — Human-readable constellation selection (e.g., `["GPS", "Galileo", "QZSS"]`) as alternative to numeric `constellations` bitmask.
- **`excluded_sats` string list** — Satellite exclusion as TOML array (e.g., `["G01", "G02", "+E05"]`) alongside legacy space-separated string.
- **`taplo` TOML formatter** — Project-wide formatter config (`taplo.toml`) with VSCode format-on-save integration via Even Better TOML extension.

### Changed

- `tidal_correction` moved from `[positioning.atmosphere]` to `[positioning.corrections]`.
- All 20 TOML config files formatted with `taplo` and migrated to `systems` string list.
- `conf2toml.py` updated: outputs `systems` list, adds `siglist` type, taplo-compatible output.

### Removed

- Obsolete `[unknown]` sections from `conf/malib/*.toml` (per-satellite-type signal options tracked in [#59](https://github.com/h-shiono/MRTKLIB/issues/59)).

### Test Results

62/62 tests pass (no regressions).

## [v0.6.0] - 2026-03-12

**Feature** — Unified `mrtk` single CLI binary.

### Added

- **Unified `mrtk` CLI** (`apps/mrtk/mrtk_main.c`) — BusyBox/Git-style single binary with subcommand routing: `run`, `post`, `relay`, `convert`, `ssr2obs`, `ssr2osr`, `bias`, `dump`.

### Changed

- All 8 app `main()` functions renamed to `mrtk_*()` entry points.
- `showmsg`/`settspan`/`settime` consolidated into single shared implementation.
- Large static variables (`rtksvr_t`, `rtcm_t`) converted to heap allocation, reducing `__DATA` segment from 3,032 MB to 34 MB.
- CMake: 8 individual build targets replaced by single `mrtk` target.
- Version bumped to 0.6.0.

### Removed

- Individual executables (`rnx2rtkp`, `rtkrcv`, `str2str`, `convbin`, etc.) replaced by `mrtk <subcommand>`.

### Test Results

62/62 tests pass (no regressions).

## [v0.5.7] - 2026-03-12

**Feature** — Port RTKLIB `convbin` and `str2str` CLI applications.

### Added

- **`convbin` CLI app** (`apps/convbin/convbin.c`) — Converts receiver binary log files (RTCM 2/3, NovAtel, u-blox, Septentrio, etc.) to RINEX obs/nav and SBAS message files.
- **`str2str` CLI app** (`apps/str2str/str2str.c`) — Stream-to-stream data relay with optional format conversion (serial, TCP, NTRIP, file).
- **`mrtk_convrnx.c`** — Core RINEX translation logic (library module), ported from upstream `convrnx.c`.
- **`mrtk_streamsvr.c`** — Stream server functions (library module), ported from upstream `streamsvr.c`.

### Removed

- All WIN32-specific code (`#ifdef WIN32`, `winsock2.h`, `WSAStartup`, etc.) removed from ported files; POSIX-only paths retained.
- Constellation enable macros (`ENAGLO`, `ENAGAL`, `ENACMP`, etc.) removed; all constellations unconditionally enabled.

### Test Results

59/59 tests pass (no regressions).

## [v0.5.6] - 2026-03-12

**Feature** — RINEX 4.00 CNAV/CNV2 navigation message support.

### Added

- **GPS/QZSS CNAV decoder** (`decode_eph_cnav()`) — Parses 8-orbit CNAV and 9-orbit CNV2 ephemeris records, including Adot, Delta_n0_dot, URAI indices, and ISC corrections (ISC_L1CA, ISC_L2C, ISC_L5I5, ISC_L5Q5, ISC_L1Cd).
- **BDS CNAV decoder** (`decode_eph_bds_cnav()`) — Parses CNV1 (B1C, 9 orbits), CNV2 (B2a, 9 orbits), and CNV3 (B2b, 8 orbits) ephemeris records with SISAI/SISMAI accuracy indices and BDS-specific TGD/ISC fields.
- **STO/ION CNVX support** — CNAV-source system time offset and ionosphere records (`STO Gxx CNVX`, `ION Cxx CNVX`, etc.) are now parsed alongside their LNAV/D1D2 equivalents.
- **RINEX 4 unit tests** — `t_rinex4.c` with 4 test cases verifying record counts and field sanity against DLR BRD400 merged broadcast data.

### Changed

- **EPH decode trigger** — Replaced the fixed `i >= 31` (7-orbit) threshold with v4type-aware logic: 35 fields for 8-orbit types (GPS/QZSS CNAV, BDS CNV3) and 39 fields for 9-orbit types (GPS/QZSS CNV2, BDS CNV1/CNV2).

### Test Results

62/62 non-realtime tests pass (59 existing + 3 new RINEX 4 tests).

## [v0.5.5] - 2026-03-11

**Bug fix** — CLAS real-time positioning via UBX does not work ([#31](https://github.com/h-shiono/MRTKLIB/issues/31)).

### Fixed

- **`decode_rxmqzssl6()`** — L6D frames (msg=0) were unconditionally sent to the MADOCA decoder which silently dropped them (vendor_id≠2).  Now branches on the `msg` field: L6D returns `ret=10` directly, routing to the CLAS decoder via the redirect block.
- **UBX 2-channel L6D demux** — UBX streams interleave L6D frames from two QZS satellites.  The redirect block now extracts the PRN from the L6 frame header and routes frames to separate CLAS channels (ch0/ch1), preventing subframe assembly corruption in `clas_input_cssr()`.
- **`l6delivery[]` initial value** — Channel assignment checked `== 0` but the field is initialized to `-1`.  Fixed to `< 0`.

### Added

- **`conf/claslib/rtkrcv_ubx_clas.toml`** — Template config for real-time CLAS PPP-RTK via u-blox UBX TCP streams (F9P obs + D9C L6D).
- **CSSR decode trace** — Diagnostic trace output for L6D redirect and CSSR epoch decode events.

## [v0.5.4] - 2026-03-11

**Signals architecture redesign** — Introduces `mrtk_band_t` enum (26 physical frequency bands), structured signal priority table (`SIG_PRIORITY_TABLE`), and explicit `signals = ["G1C", "G2W", ...]` TOML configuration.  Replaces the legacy string-based `codepris[]` system with a single, structured source of truth for signal priority.  No algorithmic changes; all positioning output is identical.

### Added

- **`mrtk_band_t` enum** (`mrtk_foundation.h`) — 26 per-constellation physical frequency bands (GPS L1/L2/L5, GLO G1/G2/G3, GAL E1/E5a/E5b/E6/E5ab, QZS L1/L2/L5/L6, SBS L1/L5, BDS B1I/B1C/B2a/B2b/B2ab/B3, IRN L5/S) plus `MRTK_BAND_UNKNOWN` and `MRTK_BAND_MAX` sentinels.
- **`SIG_PRIORITY_TABLE`** (`mrtk_obs.c`) — 26-entry structured priority table using C99 designated initializers and `CODE_*` constants, replacing the opaque `codepris[7][MAXFREQ][16]` string arrays.
- **`mrtk_rinex_freq_to_band()`** — RINEX frequency digit → `mrtk_band_t` conversion, including GLONASS CDMA aliases (freq 4→G1, freq 6→G2).
- **`mrtk_get_signal_priority()`** — Structured (sys, band) → priority-ordered code array lookup.
- **`mrtk_band2freq_hz()`** — Physical band → base carrier frequency (Hz).
- **`mrtk_band_to_freq_num()`** — Reverse mapping: band → RINEX frequency number.
- **`mrtk_parse_signal_str()`** — Parse RINEX3-style signal strings (e.g., "G1C" → `SYS_GPS`, `MRTK_BAND_GPS_L1`, `CODE_L1C`).
- **`mrtk_sigcfg_from_signals()`** — Build per-system signal config from a string array, auto-deriving `nf` (number of frequencies).
- **`mrtk_sigcfg_to_obsdef()`** — Bridge signal config to existing obsdef tables via `set_obsdef()`.
- **`mrtk_signal_t` / `mrtk_sigcfg_t` types** (`mrtk_obs.h`) — Signal configuration structures for per-constellation band + preferred code settings.
- **`prcopt_t.sigcfg[7]` / `sigcfg_set`** (`mrtk_opt.h`) — Processing option fields for explicit signal configuration.
- **TOML `signals` array support** (`mrtk_toml.c`) — `[positioning] signals` key accepts TOML string arrays (e.g., `["G1C", "G2W", "E1C", "E5Q"]`), converted to CSV for the existing opt_t pipeline.  When present, overrides `frequency` setting and auto-derives `nf`.

### Changed

- **`getcodepri()`** — Rewritten to use `mrtk_rinex_freq_to_band()` + `mrtk_get_signal_priority()` instead of the legacy `codepris[]` string scan.
- **`code2idx()`** — Rewritten as `code2freq_num()` → `mrtk_rinex_freq_to_band()` → `band2idx_fixed()` pipeline, replacing 7 per-system `code2freq_*()` static functions (~140 lines removed).
- **obsdef tables** (`mrtk_nav.c`) — Annotated with `mrtk_band_t` names in comments for readability (e.g., `/* 0:L1 (MRTK_BAND_GPS_L1) */`).

### Removed

- **`codepris[7][MAXFREQ][16]`** — Legacy string-based signal priority array.
- **`setcodepri()`** — Legacy function to modify string priority table.
- **`get_codepris()`** — Legacy function to read obsdef codepris strings.
- **`obsdef_t.codepris` field** — Removed from struct and all 8 obsdef table initializers; signal priority now served exclusively from `SIG_PRIORITY_TABLE`.
- **7 × `code2freq_*()` functions** — `code2freq_GPS/GLO/GAL/QZS/SBS/BDS/IRN` replaced by band-based lookup pipeline.

### Known Limitations

- **`positioning.signals` and `[signals]` section conflict** — Configs that use the MADOCALIB per-system signal selection (`[signals] gps`, `galileo`, `bds2`, `bds3`, etc., mapped to `pos2-sig*`) cannot use `positioning.signals` at the same time.  Both mechanisms call `set_obsdef()`, and the `[signals]` section overrides the obsdef ordering set by `positioning.signals`, causing incorrect frequency assignment.  Affected configs (MADOCALIB, MALIB, benchmark/madoca) retain `frequency` for now.  A future release will unify these two mechanisms.

### Test Results

56/56 non-realtime tests pass — unchanged from v0.5.3.

---

## [v0.5.3] - 2026-03-11

**Full clang-format release** — Applies `clang-format` (Google style, 4-space indent, 120-column limit) to the entire codebase.  No functional or algorithmic changes.

### Changed

- **Full clang-format application** — All 116 source and header files under `src/`, `apps/`, and `include/` formatted with `clang-format` using the project `.clang-format` configuration.  Excludes vendored `src/core/tomlc99/`.
- **Idempotency verified** — Re-running `clang-format --dry-run --Werror` produces zero violations.

### Scope

116 files, +48,027 / -46,636 lines.

### Test Results

56/56 non-realtime tests pass — unchanged from v0.5.2.

---

## [v0.5.2] - 2026-03-10

**Code quality release** — Enforces mandatory braces on all control flow statements and eliminates nested/complex ternary operators across 67 source files.  No functional or algorithmic changes.

### Changed

- **Mandatory braces on control flow** — 4,053 single-statement `if`/`for`/ `while`/`else` blocks wrapped in explicit `{}` braces, enforced by Clang-Tidy `readability-braces-around-statements`.
- **Nested ternary elimination** — 19 nested ternary operators (`a ? b ? c : d : e`) converted to `if`-`else` chains or `switch`-`case` statements.  Three `#define NT()` / `NT_RTK()` macros replaced by `static inline` functions.
- **Complex ternary cleanup** — 8 ternary operators with side-effect assignments or function-call branches refactored to explicit `if`-`else`.
- **Changed-line formatting** — All modified lines formatted with `git clang-format` (Google style, 4-space indent, 120-column limit).

### Scope

67 files, +12,727 / -5,085 lines.  Excludes vendored `src/core/tomlc99/`.

### Test Results

56/56 non-realtime tests pass — unchanged from v0.5.1.

---

## [v0.5.1] - 2026-03-10

**Dual-channel CLAS fix rate bug fix** — Resolves a significant performance degradation in dual-channel CLAS real-time PPP-RTK positioning.  RT fix rate improves from 67% to 93%; PP fix rate improves from 87% to 99%.

### Fixed

- **2ch CLAS frequency configuration** — `rtkrcv_2ch.toml` used `frequency = "l1+2+3"` (nf=3), but CLAS does not provide Galileo E5a bias corrections.  This caused false L1-L5 geometry-free cycle slip detection at every epoch, destroying Galileo ambiguities and preventing AR convergence. Changed to `frequency = "l1+2"` (nf=2).

### Improved

- **`gen_l6_tag.py` tick_scale calculation** — L6 tag file timing now always matches the master tag's scale, not only when the master appears compressed.
- **`gen_l6_tag.py` UTC→GPST time basis** — L6 tag `time_time` now includes GPS-UTC leap seconds to match the GPST basis used by `gen_bnx_tag.py` and RTKLIB's `strsync()`.  Previously ~18 s mismatch caused L6 data to replay slightly early relative to observations.

### 2ch CLAS performance (2025/157 dataset)

| Metric | v0.4.4 (nf=3) | v0.5.1 (nf=2) |
|--------|:---:|:---:|
| RT fix rate | 67.4% (2428/3600) | **92.6% (3335/3600)** |
| PP fix rate | 87.1% | **99.4%** |

### Test Results

59 tests — unchanged from v0.5.0.

---

## [v0.5.0] - 2026-03-10

**TOML configuration migration** — Replaces the legacy RTKLIB `key=value` `.conf` format with TOML v1.0.  All 19 configuration files converted to semantic TOML sections.  Zero-regression: all 59 tests pass with bit-identical positioning output.

### Added

- **TOML v1.0 parser** — [tomlc99](https://github.com/cktan/tomlc99) (MIT, C99) vendored at `src/core/tomlc99/`.
- **`mrtk_toml.c` / `mrtk_toml.h`** — C TOML loader with 230-entry mapping table. Navigates TOML tree, converts values to strings, and feeds them through the existing `searchopt()` + `str2opt()` infrastructure.
- **`scripts/tools/conf2toml.py`** — Python converter: legacy `.conf` → `.toml` with full enum resolution (bare integers → named strings), rtkrcv stream/console key support, and batch conversion mode.
- **19 TOML config files** — claslib (9), madocalib (3), malib (2), benchmark (5). Options grouped semantically: `[positioning]`, `[ambiguity_resolution]`, `[kalman_filter]`, `[streams.*]`, etc.

### Changed

- **`loadopts()` auto-detection** — Checks file extension; `.toml` dispatches to `loadopts_toml()`, other extensions use the legacy parser.
- **CTest** — All 59 test commands switched from `-k *.conf` to `-k *.toml`.
- **`run_rtkrcv_test.sh`** — TOML-aware config patching (Python regex for output path and playback speed).
- **`run_benchmark.py`** — References updated to `.toml`.
- **Reference generation scripts** — Updated to use `.toml` configs.

### Removed

- **19 legacy `.conf` files** — All configuration files under `conf/` replaced by `.toml` equivalents.
- **`toml11` vcpkg dependency** — Removed (C++17, incompatible with C11 codebase); replaced by vendored tomlc99.

### Test Results

59 tests — unchanged from v0.4.4.  Bit-identical output verified on CLAS PPP-RTK (7,160-line NMEA, 0 diff between `.conf` and `.toml`).

---

## [v0.4.4] - 2026-03-09

**Dual-channel CLAS real-time PPP-RTK** — Extends `rtkrcv` to process two independent CLAS L6D correction streams by repurposing the unused base-station stream slot for L6 ch2.  Achieves 67.4% fix rate on the 2025/157 dual-channel dataset (PP baseline: 88%).

### Added

- **2ch CLAS real-time via `rtkrcv`** — `inpstr2` (internal index 1, base slot, unused in PPP-RTK) carries L6 ch2; `inpstr3` (internal index 2) carries L6 ch1.  CLAS channel is derived from the 0-based stream index: `ch = (index == 1) ? 1 : 0`.
- **`rtkrcv_2ch.conf`** — Configuration for dual-channel BINEX+L6 file replay.
- **`rtkrcv_rt_clas_2ch` CTest** — Regression test replaying 1 hour of 2ch data at 10x speed (~372 s wall time).  Uses `RESOURCE_LOCK rtkrcv_port`.

### PP vs RT performance (2025/157 dual-channel dataset)

| Metric | PP (rnx2rtkp) | RT (rtkrcv) |
|--------|:---:|:---:|
| Fix (Q=4) | ~3,168 (88%) | 2,428 (67.4%) |
| Float (Q=5) | ~432 (12%) | 1,155 (32.1%) |
| SPP (Q=1) | 0 (0%) | 17 (0.5%) |

RT fix rate gap resolved in v0.5.1 (root cause: nf=3 config, not stream sync).

### Test Results

59 tests (58 from v0.4.3 + 1 new `rtkrcv_rt_clas_2ch`).

---

## [v0.4.3] - 2026-03-09

**Real-time CLAS PPP-RTK** — Enables `rtkrcv` to perform CLAS PPP-RTK positioning using BINEX/SBF observations and CLAS L6D corrections via file-stream replay. Achieves 97.7% fix rate on the 2019/239 reference dataset, matching post-processing steady-state accuracy after convergence.

### Added

- **Real-time CLAS PPP-RTK via `rtkrcv`** — The CLAS PPP-RTK engine now runs inside the rtksvr real-time pipeline.  Supported input stream combinations: BINEX+L6, SBF+L6, RTCM3+UBX.
- **L6 rate limiter** (`mrtk_rtksvr.c`) — Pauses L6 correction processing when it runs >60 s ahead of observations, protecting the CLAS bank ring buffer (32 entries) from overwrite during file replay.
- **`gen_bnx_tag.py`** — BINEX time-tag generator; parses 0x7F-05 observation records to extract epoch timestamps and create `.tag` files for `::T::xN` replay.
- **`gen_l6_tag.py`** — L6 time-tag generator with `--sync-tag` master synchronisation; auto-detects compressed master tags and adjusts tick_n scaling.
- **`rtkrcv_rt_clas` CTest** — Automated regression test replaying 1 hour of BINEX+L6 data at 10x speed (~370 s wall time).  Uses `RESOURCE_LOCK rtkrcv_port` to prevent parallel conflicts with the MADOCA `rtkrcv_rt` test.
- **rtkrcv configurations** — Three configs for different stream combinations: `rtkrcv.conf` (BINEX+L6), `rtkrcv_sbf_l6d.conf` (SBF+L6), `rtkrcv_rtcm3_ubx.conf` (RTCM3+UBX).
- **Documentation** ([docs/rtkrcv-clas-realtime.md](docs/rtkrcv-clas-realtime.md)) — Setup guide, PP vs RT comparison, architecture overview, troubleshooting.

### Changed

- **`run_rtkrcv_test.sh`** — Parameterised to accept config file path, port, and max timeout; previously hardcoded to the MADOCA test configuration.
- **Debug fprintf cleanup** — Removed temporary debug print statements from `mrtk_clas.c`, `mrtk_clas_grid.c`, `mrtk_clas_osr.c`, and `mrtk_ppp_rtk.c`.

### PP vs RT performance (2019/239 dataset)

| Metric | PP (rnx2rtkp) | RT (rtkrcv) |
|--------|:---:|:---:|
| Fix (Q=4) | 3,575 (99.86%) | 3,517 (97.72%) |
| Float (Q=5) | 5 (0.14%) | 5 (0.14%) |
| SPP (Q=1) | 0 (0.00%) | 77 (2.14%) |

77 Q=1 epochs = initial convergence period (~77 s). Steady-state fix rate identical to post-processing.

### Test Results

58 tests (57 from v0.4.2 + 1 new `rtkrcv_rt_clas`).

---

## [v0.4.2] - 2026-03-08

**PPP-RTK / PPP accuracy release** — Extends the [demo5](https://github.com/rtklibexplorer/RTKLIB) kinematic algorithm improvements from the RTK engine (v0.4.1) to the CLAS PPP-RTK and MADOCA PPP engines.  RTK and VRS-RTK engines are unchanged.

### Added

- **`detslp_dop()` for PPP-RTK and PPP** — Doppler-based cycle-slip detection with clock-jump mean removal, identical to the RTK implementation ported in v0.4.1. Activated by `pos2-thresdop > 0.0` (library default: 0 = disabled).
- **`detslp_code()` for PPP-RTK and PPP** — Observation-code-change cycle-slip detector; flags slips whenever a satellite's tracked signal code changes between epochs, indicating a receiver re-acquisition that shifts the integer ambiguity.
- **`ph[0][f]` / `pt[0][f]` update in PPP `update_stat()`** — PPP did not previously record phase observations needed by `detslp_dop()`; the update was added to enable Doppler slip detection on the next epoch.

### Changed

- **`ephpos()` GLONASS clock rejection** — Added `if (fabs(geph->taun) > 1.0) return 0` guard, matching the protection already present in `ephclk()`.  Corrupted GLONASS clock entries (`|taun| > 1 s`) could propagate incorrect `dts[0]` into PPP-RTK and PPP via `satpos_ssr()`.
- **PPP-RTK PAR — position variance gate (B2)** — `ppp_rtk_pos()` now skips AR when the mean diagonal of the 3 × 3 position covariance block exceeds `thresar[1]`, preventing premature fixing before filter convergence.
- **PPP-RTK PAR — arfilter (B3)** — After PAR fails, newly-locked satellites (lock count = 0) are backed off and LAMBDA is retried, matching the RTK `arfilter` behaviour (activated by `pos2-arfilter`).
- **Full per-constellation EFACT in `varerr()`** — Both `mrtk_ppp_rtk.c` and `mrtk_ppp.c` now expand the system error factor to all seven constellations (GAL/QZS/CMP/IRN) via `mrtk_const.h` constants; previously GPS/GLO/SBS only.
- **Adaptive outlier threshold in `residual_test()` (PPP-RTK only)** — The sigma-normalised rejection threshold is inflated 10× for phase residuals whose corresponding bias state was just initialised (`P[IB,IB] == SQR(std[0])`).

### Fixed

- **PPP adaptive outlier threshold regression** — An equivalent D2 threshold inflation applied to PPP's absolute-metres check (`|v| > maxinno`) caused a severe accuracy regression (tokyo_run1 MADOCA RMS: 1.8 m → 199 m).  Undifferenced PPP residuals can legitimately exceed tens of metres at initialisation; inflating the threshold by 10× admitted extreme outliers.  The change was reverted; PPP retains the original fixed-threshold check.

### CLAS benchmark summary (6-run PPC-Dataset, FIX tier, `--skip-epochs 60`)

| Run | Fix% (v0.3.3) | Fix% (v0.4.2) | RMS_2D fix (v0.3.3) | RMS_2D fix (v0.4.2) | 1σ (v0.4.2) |
|-----|:---:|:---:|:---:|:---:|:---:|
| nagoya_run1 | 17.0% | 17.0% | 1.105 m | 1.105 m | 0.402 m |
| nagoya_run2 | 26.9% | 23.4% | 1.088 m | 1.119 m | **0.461 m** |
| nagoya_run3 |  6.3% |  6.3% | 0.318 m | 0.318 m | 0.339 m |
| tokyo_run1  |  5.2% |  4.9% | 0.868 m | **0.747 m** | 0.244 m |
| tokyo_run2  | 21.7% | 21.7% | 0.590 m | **0.514 m** | 0.120 m |
| tokyo_run3  |  7.4% |  7.4% | 0.801 m | 0.801 m | 0.075 m |

2/6 Tokyo runs: FIX RMS_2D improved (−13–14%). MADOCA results unchanged across all 6 runs.

### Test Results

All 57 tests pass (unchanged from v0.4.1).

---

## [v0.4.1] - 2026-03-07

**RTK accuracy release** — Ports the [demo5](https://github.com/rtklibexplorer/RTKLIB) kinematic RTK algorithm improvements into MRTKLIB and resolves a false-fix persistence defect that caused 1σ accuracy to degrade to 1.4 m in urban-canyon scenarios.

### Added

- **`pos2-arminfixsats`** — Minimum satellites required for AR (`nb >= minfixsats-1` DD pairs); guards against rank-deficient LAMBDA decompositions (library default: 0 = disabled; benchmark conf: 4).
- **`pos2-arfilter`** — AR candidate filter: newly-locked satellites that degrade the ambiguity ratio are temporarily excluded and re-introduced epoch by epoch (library default: off; benchmark conf: on).
- **`pos2-thresdop`** — Doppler-based cycle-slip threshold in cycles/s; 0 = disabled (library default: 0; benchmark conf: 1.0).
- **`stats-eratio3`** — Phase/code variance ratio for L5 frequency, completing independent eratio configuration for triple-frequency processing.
- **Partial AR (`manage_amb_LAMBDA`)** — Multi-attempt LAMBDA with PAR satellite exclusion loop and polynomial ratio threshold scaled to number of satellite pairs.
- **`detslp_code()`** — Observation-code-change-based cycle-slip detector for receiver signal-tracking transitions.
- **`detslp_dop()`** restored — Doppler-based slip detection with clock-jump mean-removal fix that prevented false triggers.
- **RTK benchmark results** — Full six-run PPC-Dataset results (Phase 4A–4F) added to `docs/benchmark.md` with Fix%, RMS_2D, 1σ, 95%, and TTFF.

### Changed

- **`varerr()`** — Rewritten with per-constellation elevation factors (GAL/QZS/CMP/IRN), SNR-weighted noise term, and correct IFLC variance scaling.
- **Outlier rejection threshold** — Adaptive 10× inflation for first-epoch or recently-reset biases; added `rejc<2` guard to prevent premature bias reset.
- **`seliflc()`** — Carrier-smoothed pseudo-range selection included in observation pre-processing.
- **Acceleration coupling gate** — State-transition acceleration term (`F[pos,acc]`) is disabled when position variance exceeds `thresar[1]`, preventing premature dynamics coupling before the filter has converged.
- **Half-cycle variance inflation** — Adds +0.01 m² to phase measurement variance when the LLI half-cycle ambiguity flag is set.
- **`seph2clk()` parenthesis fix** — Corrected iteration guard for SBAS ephemeris clock computation.
- **GF slip detector** — Added `thresslip==0` early-out guard; replaced early `return` with `continue` to prevent skipping subsequent satellite pairs.

### Fixed

- **False-fix persistence in urban canyons** (Phase 4F) — `holdamb()` constrains the Kalman ambiguity covariance to VAR_HOLDAMB = 0.001 cy², making wrong integer solutions effectively permanent until a cycle-slip or satellite-loss event.  A Phase 4D change had made the lock counter conditional (`lock++` only when `nfix>0 && fix[f]≥2`), which froze lock counts during `nfix=0` epochs and forced re-selection of the same wrong integers immediately after every false-fix break.  Reverting to unconditional `lock++` allows the eligible satellite set to diversify between fix attempts, enabling escape from the false-fix cycle. **Effect**: nagoya_run3 1σ restored from 1.373 m → 0.135 m (baseline: 0.128 m).

- **GLONASS clock rejection** — Ephemeris entries with `|taun| > 1 s` are now discarded; corrupted GLO clock data was propagating into positioning.

- **GLONASS health check** — Switched from generic `svh!=0` to ICD-specific bit mask `(svh&9)!=0 || (svh&6)==4`; GPS/Galileo/QZSS retain the `svh!=0` check.

- **vsat set by phase DD** (Phase 4E revert) — A demo5 change that set `vsat=1` only from phase DD residuals caused AR bootstrap deadlock in urban canyons where satellites have valid code DD but noisy phase.  Reverted to code-DD-based `vsat` (original behaviour).

- **Conditional lock increment** (Phase 4E revert) — A demo5 change that gated `lock++` on `nfix>0` prevented bootstrap from `nfix=0` at session start, blocking AR entirely until the first integer fix was achieved.

### RTK benchmark summary (6-run PPC-Dataset, FIX tier)

All results use city conf (`nagoya.conf` / `tokyo.conf`) for precise base-station coordinates.  `--skip-epochs 60`.

| Run | Fix% (v0.3.3) | Fix% (v0.4.1) | 1σ (v0.3.3) | 1σ (v0.4.1) | TTFF (v0.4.1) |
|-----|:---:|:---:|:---:|:---:|---:|
| nagoya_run1 | 29.7% | 27.4% | 0.112 m | 0.112 m | 797 s |
| nagoya_run2 | 16.1% | **28.3%** | 0.154 m | 0.175 m | 0 s |
| nagoya_run3 |  8.2% | **10.1%** | 0.128 m | **0.135 m** | 74 s |
| tokyo_run1  |  3.4% |  2.9% | 0.027 m | **0.026 m** | 1841 s |
| tokyo_run2  | 18.3% | **22.1%** | 0.010 m | 0.020 m | 803 s |
| tokyo_run3  | 25.1% | **27.7%** | 0.013 m | 0.013 m | 658 s |

4/6 runs show improved fix rate vs v0.3.3; all runs maintain Phase-3-level 1σ accuracy.

### Test Results

All 57 tests pass (unchanged from v0.3.3):

| Test Suite | Tests |
|------------|-------|
| Unit tests | 12 |
| SPP / receiver bias / rtkrcv | 5 |
| MADOCA PPP / PPP-AR / PPP-AR+iono | 10 |
| CLAS PPP-RTK + VRS-RTK | 19 |
| ssr2obs / ssr2osr / BINEX | 4 |
| Tier 2 absolute accuracy | 2 |
| Tier 3 position scatter | 2 |
| Fixtures | 3 |

---

## [v0.3.3] - 2026-03-07

Minor release — kinematic positioning benchmark for urban driving evaluation. No functional changes to the library.

### Added

- **Kinematic benchmark infrastructure** (`scripts/benchmark/`) — End-to-end pipeline evaluating CLAS PPP-RTK, MADOCA PPP, and kinematic RTK against the PPC-Dataset urban driving data:
  - `cases.py` — Metadata for 6 PPC-Dataset runs (GPS week/TOW, city/run IDs)
  - `download_l6.py` — Auto-download QZSS L6D (CLAS) and L6E (MADOCA) archive files; MADOCA PRN auto-probed from candidates `[209, 193, 194, 195, 196, 199]`
  - `compare_ppc.py` — NMEA vs `reference.csv` comparison; three-tier accuracy breakdown (FIX/FF/ALL for CLAS & RTK; PPP for MADOCA); computes 2D/3D RMS, 1σ, 95%, TTFF, mean satellite count; optional PNG plots
  - `run_benchmark.py` — Orchestrator with result caching, layered `-k` conf support, and summary table; `--mode clas|madoca|rtk|both|all` (`both`=clas+madoca, `all`=clas+madoca+rtk, default `all`)
- **Benchmark configurations** (`conf/benchmark/`):
  - `clas.conf` — CLAS PPP-RTK: `ant1-anttype=*`, `pos2-isb=off`, NMEA output
  - `madoca.conf` — MADOCA PPP: `pos1-dynamics=on`, `ant1-postype=single`, NMEA
  - `rtk.conf` — Kinematic RTK: `pos1-frequency=l1+2+3`, `pos1-ionoopt=off`, `pos1-snrmask_r=on` (enables genuine triple-frequency AR)
  - `nagoya.conf` — City overrides: precise base LLH, antenna types, `ant2-antdelu`
  - `tokyo.conf` — City overrides: precise base LLH, antenna types, `ant2-antdelu`
- **Benchmark documentation** ([docs/benchmark.md](docs/benchmark.md)) — Dataset download instructions, L6 auto-download, three-mode execution walkthrough, three-tier metric definitions, result tables, and known limitations.

### Changed

- `.gitignore` — Added `data/benchmark/` exclusion (large L6/NMEA files).
- `ruff.toml` — Added `scripts/benchmark/*.py` to `D103` per-file-ignores.
- **PPC-Dataset attribution** — Corrected to credit the contest organiser: Precise Positioning Challenge 2024 (高精度測位チャレンジ2024) by the Institute of Navigation Japan (測位航法学会); data published by Prof. Taro Suzuki (Chiba Institute of Technology).
- **Benchmark disclaimer** — Added note that parameters are not tuned and results are for reference only.

### Fixed

- **`rnx2rtkp` multi-`-k` conf loading** — `resetsysopts()` was called inside the `-k` processing loop, resetting values already loaded by earlier conf files. Moved to before the loop so layered city overrides (`nagoya.conf`, `tokyo.conf`) take effect correctly.
- **`loadopts()` leading whitespace** — Values after the `=` separator now have leading whitespace stripped, preventing key lookup failures for entries like `ant1-anttype       = *`.
- **MADOCA `misc-timeinterp`** — Was inadvertently `off` in the benchmark conf; restored to `on`, matching upstream MADOCALIB behaviour.

### Dataset

The benchmark uses the **PPC-Dataset** from the Precise Positioning Challenge 2024 (高精度測位チャレンジ2024), organised by the Institute of Navigation Japan (測位航法学会). Data published by Prof. Taro Suzuki (Chiba Institute of Technology):
<https://github.com/taroz/PPC-Dataset>

Six urban vehicle runs (Nagoya × 3, Tokyo × 3) with 5 Hz triple-frequency multi-GNSS, 100 Hz IMU, and sub-centimetre Applanix POS LV 220 ground truth.

---

## [v0.3.2] - 2026-03-06

Patch release — three-tier test methodology with absolute accuracy and position scatter checks. No functional changes to the library.

### Added

- **Three-tier test methodology** ([docs/test-accuracy-methodology.md](docs/test-accuracy-methodology.md)) — Formalises Tier 1 (relative porting correctness), Tier 2 (absolute geodetic accuracy vs SINEX / GSI F5), and Tier 3 (position scatter / precision) layers.
- **Tier 2 absolute accuracy tests** (2 new CTest entries):
  - `madocalib_pppar_abs_check` — MADOCA PPP-AR vs IGS SINEX MIZU (GPS week 2383), 2D horizontal ≤ 0.100 m
  - `claslib_ppp_rtk_2ch_abs_check` — CLAS 2CH vs GSI F5 TSUKUBA3 2025/06/06, 2D horizontal ≤ 0.300 m
- **Tier 3 position scatter tests** (2 new CTest entries):
  - `madocalib_ppp_scatter` — MADOCA-PPP 2D scatter ≤ 0.150 m (1σ=7.4 cm, 95%=11.2 cm, skip=30)
  - `claslib_ppp_rtk_2ch_scatter` — CLAS 2CH scatter ≤ 0.400 m (1σ=5.8 cm, 95%=25.2 cm, skip=20)
- **New comparison scripts**: `compare_pos_abs.py`, `compare_nmea_abs.py` (Tier 2); `check_pos_scatter.py` (Tier 3).
- **`scripts/tests/_geo.py`** — Shared geodetic utilities (`blh2xyz`, `xyz2blh`, `xyz2enu`, `nmea_to_deg`) replacing 4× inline duplication across test scripts.
- **`ruff.toml`** at project root — Ruff linting for all Python scripts (`E`, `F`, `W`, `I`, `D` rules, Google docstring convention).
- **`.vscode/settings.json`** — Ruff format-on-save and `scripts/.venv` interpreter.

### Changed

- `scripts/pyproject.toml` — Reduced to package metadata only; ruff config moved to root `ruff.toml`.
- Three debug plot scripts moved from `scripts/tests/` to `scripts/plotting/` (`plot_gloeph.py`, `plot_igp.py`, `plot_peph.py`).

### Removed

- `scripts/fix_trace_fwd_decls.py`, `scripts/migrate_trace_ctx.py` — One-time migration tools no longer needed.
- `scripts/plotting/plot_lex_{eph,ion,ure}.py` — LEX service retired 2020.

### Fixed

- **NMEA ellipsoidal height** — `compare_nmea_abs.py` now correctly computes `h_ell = MSL + geoid_separation` from GGA fields [9] and [11]; previously field[11] was not summed, causing ~40 m Up errors.
- **Absolute check 2D mode** — `--use-2d` flag in `compare_pos_abs.py` now consistently governs both the reported metric and the pass/fail criterion.

### Test Results

All 57 tests pass (53 carried from v0.3.1 + 4 new):

| Test Suite | Tests |
|------------|-------|
| Unit tests | 12 |
| SPP / receiver bias / rtkrcv | 5 |
| MADOCA PPP / PPP-AR / PPP-AR+iono | 10 |
| CLAS PPP-RTK + VRS-RTK | 19 |
| ssr2obs / ssr2osr / BINEX | 4 |
| Tier 2 absolute accuracy | 2 ← new |
| Tier 3 position scatter | 2 ← new |
| Fixtures | 3 |

---

## [v0.3.1] - 2026-03-06

Patch release — MADOCALIB PPP-AR regression test quality improvement. No functional changes.

### Changed

- **MADOCALIB PPP-AR reference data** — Replaced `pppar` and `pppar_ion` reference `.pos` files with outputs from upstream MADOCALIB built with `-DLAPACK` (Accelerate framework). The previous LU-solver reference caused artificial 1.5–3.8 cm offsets unrelated to porting correctness.
- **Test tolerances tightened** (when `LAPACK_FOUND` is true):
  - `madocalib_pppar_check`: 0.020 m → **0.008 m**
  - `madocalib_pppar_ion_check`: 0.040 m → **0.005 m**
  - Fallback to original thresholds when LAPACK is unavailable (internal LU vs LAPACK reference diverges ~1.5–3.8 cm)

### Background

Investigation confirmed that upstream MADOCALIB already supports LAPACK via `#ifdef LAPACK` in `rtkcmn.c`. Building upstream with `-DLAPACK -framework Accelerate` reveals the true implementation difference: MRTKLIB vs upstream LAPACK is **0.41 cm** (pppar) and **0.25 cm** (pppar_ion), confirming the porting is correct. The 1.5–3.8 cm difference seen in v0.3.0 was entirely attributable to LU vs LAPACK numerical divergence within the upstream itself.

### Test Results

All 53 tests pass. Tolerances when built with LAPACK (tight) vs without (wide):

| Test | 3D RMS | Tolerance (LAPACK) | Tolerance (no LAPACK) |
|------|--------|-------------------|----------------------|
| madocalib_pppar | 0.41 cm | 0.008 m (~50% margin) | 0.020 m |
| madocalib_pppar_ion | 0.25 cm | 0.005 m (~50% margin) | 0.040 m |

---

## [v0.3.0] - 2026-03-06

CLASLIB integration — adds QZSS CLAS L6D augmentation (PPP-RTK and VRS-RTK) via [CLASLIB](https://github.com/QZSS-Strategy-Office/claslib) ver.0.8.2 (`9e714b9`). Includes the complete CSSR decoder, grid correction engine, PPP-RTK positioning, VRS double-differenced RTK, dual-channel L6 support, and SSR→OSR utilities.

### Added

- **CLAS CSSR decoder** (`mrtk_clas.c`) — Full ST1–ST12 Compact SSR message decoder supporting IS-QZSS-L6-007 two-channel L6 input.
- **CLAS grid correction engine** (`mrtk_clas_grid.c`) — Tropospheric and STEC grid interpolation derived from GSILIB v1.0.3 algorithms.
- **PPP-RTK positioning engine** (`mrtk_ppp_rtk.c`) — CLAS centimeter-level augmentation using double-differenced carrier-phase OSR corrections. Accuracy: **5.9 cm 3D RMS, 99.86% fix** (single-channel, DOY 239/2019).
- **VRS DD-RTK positioning engine** (`mrtk_vrs.c`, ~2050 lines) — Virtual Reference Station double-differenced RTK using CLAS OSR corrections. Accuracy: **3.3 cm 3D RMS, 99.86% fix** (DOY 239/2019).
- **Multi-L6E dual-channel support** — `nav->ssr_ch[SSR_CH_NUM][MAXSAT]` and `_mcssr[SSR_CH_NUM]` decoder array support two independent L6 channels (ST12 mode, IS-QZSS-L6-007). ST12 accuracy: **10.8 cm 3D RMS, 98.75% fix**.
- **BINEX file reading** — `readbnxt()` enables post-processing from Septentrio BINEX raw observation files.
- **Per-system frequency selection** (`posopt[10–12]`) — Independent L1/L2/L5 signal selection for GPS, GLONASS, Galileo, and QZSS.
- **`ssr2obs` utility** — Standalone tool converting CLAS L6 corrections to RINEX3 VRS pseudo-observations; also outputs OSR CSV and RTCM3 MSM4 format.
- **`ssr2osr` utility** — Post-processing OSR verification tool (SSR→OSR via `postpos()` with `PMODE_SSR2OSR`).
- **`dumpcssr` utility** — CSSR message dump tool for L6 stream inspection.
- **`clas_ssr2osr()` wrapper** — Public API for SSR→OSR conversion callable from within `rtkpos()`.
- **23 new regression tests** — PPP-RTK (10), VRS-RTK (9), ssr2obs/ssr2osr (3), BINEX (1); total test count raised from 30 to 53.
- **NMEA comparison infrastructure** (`scripts/tests/compare_nmea.py`) — GGA-based accuracy comparison for VRS-RTK regression testing.

### Changed

- **`rtkpos()` dispatch** — Added `PMODE_PPP_RTK`, `PMODE_VRS_RTK`, and `PMODE_SSR2OSR` branches; CLAS context initialised in `postpos()`.
- **`prcopt_t`** — Extended `err[5]→err[8]` (CLAS measurement noise model) and `posopt[6]→posopt[13]` (per-system frequency and PPP-RTK knobs).
- **`sat_lambda()` in PPP-RTK** — Switched from obsdef table lookup to direct obs-code→frequency mapping, fixing QZS L2 wavelength (0 → correct value) and raising fix rate from 97% → 99.86%.
- **`clas_osr_zdres()`** — When `y==NULL` (VRS mode), writes OSR directly to the caller's buffer without an intermediate `osrtmp` redirect.
- **`tidedisp()` call** — Corrected bitmask routing (1=solid, 2=OTL, 4=pole) for grid OTL displacement.
- **Unified copyright headers** — All source files (lib + apps, ~112 files) updated with full 9-party contributor lineage, SPDX identifier, and Doxygen `@file` blocks separated from license comments.
- **`LICENSE.txt`** — Added Mitsubishi Electric Corp. (2015–) and Geospatial Information Authority of Japan (2014–) copyright lines.
- **`README.md`** — CLASLIB marked Integrated (was Planned); License & Attributions table added.

### Fixed

- **`set_ssr_ch_idx()` / `set_mcssr_ch()`** — Added `[0, SSR_CH_NUM)` bounds guard to prevent out-of-bounds access on `nav->ssr_ch` and `_mcssr` arrays.
- **`memset` sizeof targets** — `biaosb->spb` and `biaosb->vspb` now use `sizeof` of their own member (previously used sibling member's size).
- **SIS/IODE boundary detection** — `clas_osr_satcorr_update()` uses `prev_orb_tow` to detect orbit-epoch advancement; removed incorrect `orb_tow == clk_tow` requirement that broke ST12 (orbit always 5 s ahead of clock in ST12 streams).
- **`clas_mode` gate in `postpos()`** — `PMODE_SSR2OSR` included in CLAS context initialisation check.
- **`compensatedisp()` SSR crash** — Fixed null pointer dereference when SSR corrections are not yet available.

### Known Limitations

- **Real-time CLAS**: `rtkrcv` supports a single CLAS stream (channel 0). Real-time dual-L6 channel switching is not yet implemented.
- **Real-time L6D**: Ionospheric STEC correction (L6D) is not available in real-time mode. PPP-AR+iono requires post-processing (`rnx2rtkp`).
- **Static mode**: PPP-RTK in static receiver mode is not yet validated (test data unavailable).

### Test Results

All 53 tests pass:

| Test Suite | Tests | Key Accuracy |
|------------|-------|-------------|
| Unit tests | 12 | — |
| SPP regression | 2 | — |
| Receiver bias | 2 | — |
| rtkrcv real-time | 1 | — |
| MADOCA PPP / PPP-AR / PPP-AR+iono | 10 | <0.5 cm / ~1.6 cm / ~3.8 cm 3D RMS |
| CLAS PPP-RTK (single-ch / dual-ch / ST12 / L1CL5) | 10 | 5.9 cm / — / 10.8 cm / — |
| CLAS VRS-RTK (single-ch / ST12 / dual-ch) | 9 | 3.3 cm / — / — |
| ssr2obs / ssr2osr | 3 | — |
| BINEX reading | 1 | — |
| Fixtures (setup/cleanup/download) | 3 | — |

### Upstream References

- **CLASLIB**: [claslib](https://github.com/QZSS-Strategy-Office/claslib) ver.0.8.2 (`9e714b9`)

---

## [v0.2.0] - 2026-03-02

MADOCALIB PPP engine integration — replaces the MALIB PPP engine with [MADOCALIB](https://github.com/QZSS-Strategy-Office/madocalib) ver.2.0 (`8091004`) for higher-accuracy PPP/PPP-AR processing with L6E and L6D correction support.

### Added

- **MADOCALIB PPP/PPP-AR engine** — Full integration of the MADOCALIB positioning algorithms (PPP, PPP-AR, PPP-AR+iono) from upstream ver.2.0, replacing the previous MALIB PPP stub.
- **L6E SSR decoder** (`mrtk_madoca.c`) — QZSS L6E orbit/clock/bias correction stream decoder (MCSSR format).
- **L6D ionospheric decoder** (`mrtk_madoca_iono.c`) — QZSS L6D wide-area STEC ionospheric correction decoder for PPP-AR+iono post-processing.
- **Real-time PPP** — `rtkrcv` now runs MADOCALIB PPP engine with L6E corrections via SBF file stream replay; verified with `rtkrcv_rt` regression test.
- **MADOCALIB regression tests** (8 tests) — PPP, PPP-AR (mdc-004/mdc-003), PPP-AR+iono accuracy checks against upstream reference data (MIZU station).
- **Python-based `.pos` comparison tool** (`tests/cmake/compare_pos.py`) — Configurable tolerance comparison for regression testing.
- **Unified copyright headers** — All 104 source files updated with full 7-party contributor lineage and SPDX-License-Identifier.

### Changed

- **PPP engine** — `pppos()` in `mrtk_ppp.c` is now the MADOCALIB implementation (previously MALIB). Includes PPP-AR (`mrtk_ppp_ar.c`) and ionospheric correction (`mrtk_ppp_iono.c`) modules.
- **Signal selection** — Unified to obsdef tables aligned with upstream MADOCALIB (`code2idx()` frequency index mapping).
- **SPP ISB model** — Aligned with upstream MADOCALIB observation selection.
- **BLAS guard** — Added zero-dimension guard in `matmul()` to prevent BLAS `dgemm` LDC=0 errors when filter state count is zero.
- **`prev_qr[]` state management** — Zero-initialized in `rtkinit()` and updated after `rtkpos()` in both `procpos()` and `rtksvrthread()` to ensure correct `const_iono_corr()` convergence detection.
- **File naming** — Renamed for consistency with `mrtk_madoca_*` convention:
  - `mrtk_rtcm3lcl.c` → `mrtk_rtcm3_local_corr.c`
  - `mrtk_mdciono.c` → `mrtk_madoca_iono.c`
- **CI workflow** — Updated accuracy analysis to use MADOCALIB PPP output (`out_madocalib_ppp.pos`) with MIZU station reference coordinates.
- **`prn[6]` documentation** — Corrected field comment from `dcb` to `ifb` (Inter-Frequency Bias); `stats-prndcb` retained as legacy alias.
- **`prcopt_t` cleanup** — Removed unused `ppp_engine` field and related constants/configuration (`pos1-ppp-engine`).

### Removed

- **`mrtk_ppp_madoca.c`** — Dead stub file (SOLQ_NONE output only); the actual MADOCALIB engine is integrated directly into `mrtk_ppp.c`.
- **`MRTK_PPP_ENGINE_*` constants** — Engine selection mechanism removed as MADOCALIB is now the sole PPP engine.

### Known Limitations

- **Real-time L6D**: Ionospheric STEC correction input is not available in real-time mode (`rtkrcv`). PPP-AR+iono requires post-processing (`rnx2rtkp`).
- **Single correction stream**: `rtkrcv` supports one correction input (`inpstr3`). Multiple L6E channels require receiver-side multiplexing.
- **LAPACK numerical difference**: MRTKLIB uses system LAPACK while upstream MADOCALIB uses an embedded LU solver, causing ~1.5–3.8 cm 3D RMS differences in PPP-AR solutions. Test tolerances are adjusted accordingly.

### Test Results

All 30 tests pass (12 unit + 18 regression):

| Test Suite | Tests | Status |
|------------|-------|--------|
| Unit tests | 12 | PASS |
| SPP regression | 2 | PASS |
| Receiver bias | 2 | PASS |
| rtkrcv real-time | 1 | PASS |
| MADOCA PPP | 2 | PASS |
| MADOCA PPP-AR (mdc-004) | 2 | PASS |
| MADOCA PPP-AR (mdc-003) | 2 | PASS |
| MADOCA PPP-AR+iono | 2 | PASS |
| Fixtures (setup/cleanup) | 5 | PASS |

### Upstream References

- **MALIB**: [JAXA-SNU/MALIB](https://github.com/JAXA-SNU/MALIB) feature/1.2.0 (`f006a34`)
- **MADOCALIB**: [madocalib](https://github.com/QZSS-Strategy-Office/madocalib) ver.2.0 (`8091004`)

## [v0.1.0] - 2026-02-23

Initial release — MALIB structural migration complete.

### Added

- **MRTKLIB core architecture** — Thread-safe `mrtk_ctx_t` context, POSIX/C11 pure implementation, CMake build system.
- **Domain-driven directory structure** — `src/core/`, `src/pos/`, `src/data/`, `src/rtcm/`, `src/models/`, `src/stream/`, `src/madoca/`.
- **Applications** — `rnx2rtkp` (post-processing), `rtkrcv` (real-time), `recvbias` (receiver bias estimation).
- **Regression test framework** — CTest-based SPP, receiver bias, and real-time PPP tests with reference data comparison.
- **MALIB integration** — Structural base from JAXA MALIB feature/1.2.0 (directory layout, threading, stream I/O).

[v0.5.4]: https://github.com/h-shiono/MRTKLIB/compare/v0.5.3...v0.5.4
[v0.5.3]: https://github.com/h-shiono/MRTKLIB/compare/v0.5.2...v0.5.3
[v0.5.2]: https://github.com/h-shiono/MRTKLIB/compare/v0.5.1...v0.5.2
[v0.5.1]: https://github.com/h-shiono/MRTKLIB/compare/v0.5.0...v0.5.1
[v0.5.0]: https://github.com/h-shiono/MRTKLIB/compare/v0.4.4...v0.5.0
[v0.4.4]: https://github.com/h-shiono/MRTKLIB/compare/v0.4.3...v0.4.4
[v0.4.3]: https://github.com/h-shiono/MRTKLIB/compare/v0.4.2...v0.4.3
[v0.4.2]: https://github.com/h-shiono/MRTKLIB/compare/v0.4.1...v0.4.2
[v0.4.1]: https://github.com/h-shiono/MRTKLIB/compare/v0.3.3...v0.4.1
[v0.3.3]: https://github.com/h-shiono/MRTKLIB/compare/v0.3.2...v0.3.3
[v0.3.2]: https://github.com/h-shiono/MRTKLIB/compare/v0.3.1...v0.3.2
[v0.3.1]: https://github.com/h-shiono/MRTKLIB/compare/v0.3.0...v0.3.1
[v0.3.0]: https://github.com/h-shiono/MRTKLIB/compare/v0.2.0...v0.3.0
[v0.2.0]: https://github.com/h-shiono/MRTKLIB/compare/v0.1.0...v0.2.0
[v0.1.0]: https://github.com/h-shiono/MRTKLIB/releases/tag/v0.1.0
