# Release Notes — v0.7.21

## IGS-product PPP, SouthPAN PVS against Ginan, and MRTKLIB as a library

**Release date:** 2026-12-28
**Type:** Algorithm and maintenance release. It brings IGS-product PPP / PPP-AR fixes, SouthPAN PVS checked against Geoscience Australia's Ginan, library use from other CMake projects, the first stages of `mrtk sim`, `mrtk run` console fixes and RINEX navigation fixes.
**ABI change:** `nav_t`, `ssat_t`, `rtksvr_t`, `has_t`, `has_mask_t`, `has_iodset_t` and `mrtk_ctx_t` change layout. The structs that embed them change too: `raw_t`, `rtcm_t`, `rnxctr_t` and `rtksvr_t` embed `nav_t`, and `rtk_t` holds `ssat_t`. See Upgrade notes.
**Branch:** `release/v0.7.21`

---

### Overview

v0.7.21 was planned around IGS-RTS integer PPP-AR with CNES phase biases and the Galileo HAS absolute accuracy. Both wait for external data: a two-week CNES capture with its final products, and access to the EUSPA HAS reference algorithm. They move to v0.7.22, which is now "MADOCA-PPP and PPP". What shipped here is the work that did not wait:

- **IGS-product PPP:** the receiver antenna model is applied. GLONASS is tested in float PPP. A large receiver inter-system bias no longer drops a system. PPP-AR keeps its fix with 120 s and 300 s observations. The PPP-AR configurations use a code/phase ratio of 200. A Bias-SINEX OSB of another code of the same signal is used.
- **SouthPAN PVS against Ginan v4.1.4:** the corrected orbits and clocks agree with Ginan to 1.2 mm, its print resolution. The correction rates count from the time of applicability. PPP keeps its ambiguities while only the corrections are missing. `.ems` input works, and the tests gate the 95th percentile. The 1 m offset at ALIC comes from the date of the data, not from MRTKLIB.
- **MRTKLIB as a library:** another CMake project links `mrtklib::mrtklib` through `add_subdirectory()`, `FetchContent` or `find_package(mrtklib)`. An optional trace sink delivers `trace()` messages to the embedding program.
- **`mrtk sim`:** the first stages of a network-scale observation simulator. It writes GPS L1C / L2W observations of many stations with their truth, and can add atmosphere, multipath, cycle slips, outages and receiver resets.
- **`mrtk run` console:** the console commands share one server lifecycle. `mrtk run` exits while a console is busy and releases its memory at exit. A disconnected telnet client gives its slot back.
- **Checks on input and configuration:** a `satellite_ephemeris` that contradicts `correction` is refused. `mrtk post` exits with an error when a session cannot run. Galileo HAS relates orbit and clock by Mask ID and IOD Set ID. RINEX navigation fixes for BeiDou D1 / D2, the GLONASS group delay and the GLONASS time offset.

| | |
|:--|:--|
| IGS PPP-AR, 120 s data, kinematic, median 3D RMS after 2 h (98 station-days) | 9.85 → 2.38 cm |
| IGS PPP-AR, 300 s data, same | 151.71 → 2.97 cm |
| IGS PPP-AR, static, code/phase ratio 200, median 3D RMS after 2 h (196 station-days) | 2.70 → 1.19 cm |
| IGS float PPP with the receiver antenna model, GEONET 3034, Up RMS | 7.70 → 0.33 cm |
| IGS float PPP with GLONASS, ECJ02, 3D 95 % | 11.5 → 7.9 cm |
| SouthPAN PVS kinematic, four stations, 95 % horizontal, hours 2–7 | 0.10–0.34 → 0.06–0.14 m |
| Internal matrix backend, `mrtk post` CPU time | 1.75–4.5× faster |
| Regression suite | 391 → 695 tests, all passing |
| Contributors | @hal1278 (#739, #759, #770, #772, #774, #777, #778, #780, #788, #789); @badaboom (#711, #765, #767, #768); @daoyyy7777 (#854, #855); @lucifer-135 (#841, #848); @offlineartisan (#817); @yasunorioi (#771); @Zeyphers (#829) |

---

### IGS-product PPP

- **Receiver antenna model** ([#619](https://github.com/h-shiono/MRTKLIB/issues/619)). The configurations in `conf/igs/` set `receiver_antenna = true` but no antenna type, so no receiver PCO / PCV was applied, and nothing said so. They now set `[antenna.rover] type = "*"`, which takes the antenna type and delta from the RINEX header. GEONET 3034, float: Up RMS 7.70 → 0.33 cm, 3D 95 % 8.25 → 0.76 cm.
- **GLONASS in float PPP** ([#141](https://github.com/h-shiono/MRTKLIB/issues/141)). The new test `igs_iflc_ppp_glo` adds GLONASS L1 / L2 C/A to the ECJ02 hour: 20.1 satellites instead of 14.5, 3D 1σ 7.5 → 5.5 cm. Its data are in the new dataset `igs_iflc-v1`, whose antenna file has the GLONASS satellites.
- **Receiver inter-system bias** ([#521](https://github.com/h-shiono/MRTKLIB/issues/521)). With precise ephemerides, every receiver clock state started from the SPP GPS clock. When the bias between GPS and another system exceeded `[rejection] innovation`, every satellite of that system was rejected at every epoch. The SPP inter-system term is now added. This departs from every upstream library, so an upstream sync must not bring the old branch back.
- **Geometry-free slip test at 120 s and 300 s** ([#802](https://github.com/h-shiono/MRTKLIB/issues/802)). At long intervals the ionosphere alone moved the geometry-free phase past the threshold, so PPP-AR lost its fix. When the current and the previous interval of a satellite are both longer than 30 s, a jump is a slip only if the rate of the previous interval does not explain it. Kinematic, median 3D RMS after 2 h: 120 s 9.85 → 2.38 cm, 300 s 151.71 → 2.97 cm. 30 s data are unchanged on 93 of 98 station-days. A few high-latitude station-days get worse (KIRU 2026/125 at 300 s: 24.0 → 43.4 cm).
- **Code/phase ratio 200** ([#621](https://github.com/h-shiono/MRTKLIB/issues/621)) in `conf/igs/rnx2rtkp_igspppar.toml` and `rnx2rtkp_igspppar_gps.toml`. Static, median 3D RMS after 2 h: 2.70 → 1.19 cm, better on 190 of 196 station-days. For kinematic use, 150 is the safer value.
- **OSB of another code of the same signal** ([#711](https://github.com/h-shiono/MRTKLIB/pull/711), @badaboom). A product gives one tracking mode per signal, so a receiver that logs another one (`C1C` / `C5Q` against `C1X` / `C5X`) had no Galileo phase bias and never fixed. The observed code is tried first, then the combined code, then a component code. Each fallback prints a warning once.
- **`$CLK` holds every system's receiver clock** ([#520](https://github.com/h-shiono/MRTKLIB/issues/520)). See Upgrade notes for the format change.
- **Precise-ephemeris gaps are reported** ([#818](https://github.com/h-shiono/MRTKLIB/issues/818)). `peph2pos()` extrapolated, held the last clock or interpolated across missing epochs without a sign. The new `peph2pos_ex()` gives the same values with a status for the orbit and the clock. Positioning is unchanged; `mrtk sim` uses the status.
- **Satellites without an antenna entry** ([#797](https://github.com/h-shiono/MRTKLIB/issues/797)) are named in a warning.

### SouthPAN PVS against Ginan

Geoscience Australia's Ginan v4.1.4 decodes the SouthPAN L5 messages and computes PPP from them. It was used as the reference ([#764](https://github.com/h-shiono/MRTKLIB/issues/764)); its code was only read. Over 46 215 satellite epochs, the line-of-sight orbit and the clock corrected by MRTKLIB differ from Ginan's by 1.2 mm at most, which is Ginan's print resolution.

- **Rate reference time:** the MT32 orbit and clock rates count from the time of applicability `tD`, as in Ginan, not from the reception time. That is 27 s earlier in the median. The converged positions move by 8 mm at most. The 100 s validity still counts from the reception.
- **Ambiguities kept through correction gaps:** a satellite whose carrier is tracked but whose correction is missing no longer counts as a carrier outage. Before, a 65 s loss of messages reset every phase bias. Kinematic 95 % errors over hours 2–7 at four stations: horizontal 0.10–0.34 → 0.06–0.14 m, vertical 0.12–0.58 → 0.10–0.24 m. The rule applies to every PPP service: in the BeiDou PPP-B2b test hour, the mean 3D error of the last 20 minutes goes from 0.31 to 0.15 m.
- **`.ems` input:** `mrtk post` reads the SouthPAN L5 messages and the one-digit message types of an EMS file, the form of the logs Ginan uses.
- **Test gates:** the `pvs_*` checks gate the 95th percentile and the satellite count. Before, they gated a mean in which errors of both signs cancel, and they passed with GPS or Galileo missing.
- **ALIC** ([#462](https://github.com/h-shiono/MRTKLIB/issues/462)): the 1 m offset of the 2025-04 data comes from the corrections of that date, which were about four times noisier than those of 2025-08 and later. `pvs_alic_kin_check` checks epochs and satellites only.

The remaining difference, NEBO kinematic behind Ginan, is [#860](https://github.com/h-shiono/MRTKLIB/issues/860).

### MRTKLIB as a library

- **`add_subdirectory()` and `FetchContent`:** a project links `mrtklib::mrtklib`. The target carries the include directories, the compile definitions that fix the layout of the public structs, and the libraries `mrtklib` needs. A C++17 program includes the public headers directly. When MRTKLIB is embedded, only the library is built; the options `MRTK_BUILD_APPS`, `MRTK_BUILD_TESTS`, `MRTK_BUILD_DOCS`, `MRTK_BUILD_UTILS`, `MRTK_INSTALL` and `MRTK_USE_LAPACK` select the rest. `MRTK_USE_LAPACK=OFF` uses the internal matrix operations without searching for BLAS / LAPACK.
- **`find_package(mrtklib CONFIG)`** ([#808](https://github.com/h-shiono/MRTKLIB/issues/808)): the `library` preset builds the library alone, and `cmake --install` installs it with the public headers and `lib/cmake/mrtklib/`.
- **Layout check:** a program compiled through CMake with other values of `NFREQ`, `NEXOBS`, `MAXOBS` or `ENA*` than the library stops with `#error`.
- **Default progress callbacks:** the library has defaults for `showmsg()`, `settspan()` and `settime()`, so a program that calls `postpos()` or `convrnx()` links without defining them.
- **Trace sink** ([#759](https://github.com/h-shiono/MRTKLIB/pull/759), @hal1278): `tracesink()` and `tracesinklevel()` deliver `trace()` and `tracet()` messages to a callback of the program.

See [Using MRTKLIB as a Library](../guide/library.md).

### `mrtk sim`

The new subcommand reads a `sim.toml` and writes the observations of many stations from the same orbit and clock inputs, together with the truth they were made from. Its interface is in [Simulation Input](../reference/sim-input.md) and [Simulation Truth](../reference/sim-truth.md). This version generates GPS L1C and L2W code and phase from a final product or the broadcast ephemeris. It can add the troposphere, the ionosphere, multipath, external inputs, cycle slips, outages and receiver resets. A key the specification does not define is an error. `-DMRTK_BUILD_SIM=OFF` leaves the subcommand out.

### `mrtk run` console

- **One server lifecycle** ([#789](https://github.com/h-shiono/MRTKLIB/pull/789), @hal1278): while one console starts, stops or restarts the server, the others get `rtk server busy`. Shutdown waits for that transition.
- **Exit** ([#792](https://github.com/h-shiono/MRTKLIB/issues/792), [#715](https://github.com/h-shiono/MRTKLIB/issues/715)): `mrtk run` exits while a console is blocked on output or a `!command`, and it releases its memory at exit. With a local console it exits on SIGTERM, SIGINT or SIGUSR2 while the console waits for input.
- **Start and stop** ([#739](https://github.com/h-shiono/MRTKLIB/pull/739), @hal1278): the real-time server starts and stops in one step and frees what a failed start allocated.
- **Console fixes** (@hal1278): the slot of a telnet client that disconnects without `exit` is reclaimed ([#772](https://github.com/h-shiono/MRTKLIB/pull/772)). A connection that fails to open is closed ([#780](https://github.com/h-shiono/MRTKLIB/pull/780)). `navidata` shows each GLONASS satellite's own health flag ([#774](https://github.com/h-shiono/MRTKLIB/pull/774)). `status` lists every RTCM message type without overrunning a buffer ([#777](https://github.com/h-shiono/MRTKLIB/pull/777)). The output of a `!command` is shown as it is ([#793](https://github.com/h-shiono/MRTKLIB/issues/793)).
- **SBF signals** ([#653](https://github.com/h-shiono/MRTKLIB/issues/653)): a warning when `signals` lists a code that SBF input never has.

### Fixed

**Positioning and corrections**

- **A `satellite_ephemeris` that contradicts `correction` is an error** ([#172](https://github.com/h-shiono/MRTKLIB/issues/172), [#837](https://github.com/h-shiono/MRTKLIB/issues/837)) in `mrtk post` and `mrtk run`. Such pairs ran and mostly gave no solution or a wrong one: CLAS `ppp-rtk` with `brdc` reported 95 % fixed epochs with a horizontal error of 2.7 m. See Upgrade notes for the accepted pairs.
- **Galileo HAS** ([#805](https://github.com/h-shiono/MRTKLIB/issues/805)) relates orbit and clock corrections by Mask ID and IOD Set ID. The IOD Set ID alone restarts at 0 under every new Mask ID, so a clock of the previous mask could be applied to the orbit of the new one. A cached mask is used for 30 minutes after the message that last carried it.

**Input**

- **RINEX navigation:** BeiDou D1 / D2 records with unpadded headers and the STO fields of RINEX 4 ([#488](https://github.com/h-shiono/MRTKLIB/issues/488), [#829](https://github.com/h-shiono/MRTKLIB/pull/829), @Zeyphers). The GLONASS L1 / L2 group delay of RINEX 3.05 and later, which improves GLONASS single-point positioning ([#502](https://github.com/h-shiono/MRTKLIB/issues/502), [#854](https://github.com/h-shiono/MRTKLIB/pull/854), @daoyyy7777). The sign of the GLONASS time offset `GLUT` in RINEX 3.00 to 3.02 ([#848](https://github.com/h-shiono/MRTKLIB/pull/848), @lucifer-135).
- **Bias-SINEX:** the reader reports a damaged file ([#767](https://github.com/h-shiono/MRTKLIB/pull/767)) and stations dropped by a full station table ([#765](https://github.com/h-shiono/MRTKLIB/pull/765)) (@badaboom).
- **`.gz` input is read with zlib** in the process ([#768](https://github.com/h-shiono/MRTKLIB/pull/768), @badaboom), also in the WebAssembly build. `.Z`, `.zip`, tar and Hatanaka files still need the external commands.
- **Streams:** an FTP / HTTP path `user@host/file` without a password no longer crashes `stropen()` ([#770](https://github.com/h-shiono/MRTKLIB/pull/770), @hal1278). An NTRIP server stream sends its password when no user name is given ([#771](https://github.com/h-shiono/MRTKLIB/pull/771), @yasunorioi).

**Command line and trace**

- **`mrtk post` exits with an error when a session cannot run** ([#646](https://github.com/h-shiono/MRTKLIB/issues/646)). This covers missing observation or navigation data, a missing station position and an output file that cannot be opened.
- **`mrtk post -sys` replaces the systems of the configuration file** ([#522](https://github.com/h-shiono/MRTKLIB/issues/522)).
- **Trace:** `mrtk convert`, `ssr2obs`, `dump` and `cssr2rtcm3` write their trace file ([#827](https://github.com/h-shiono/MRTKLIB/issues/827), [#841](https://github.com/h-shiono/MRTKLIB/pull/841), @lucifer-135). Trace messages print the values they name ([#748](https://github.com/h-shiono/MRTKLIB/issues/748)). Level-2 messages no longer log credentials, request text or shell commands, and the shutdown signal handler no longer calls `trace()` ([#759](https://github.com/h-shiono/MRTKLIB/pull/759), @hal1278).
- **An external BLAS / LAPACK links with CMake 3.15 to 3.17.**

### Performance

- **Internal matrix operations and LAMBDA** ([#817](https://github.com/h-shiono/MRTKLIB/pull/817), @offlineartisan): blocked kernels for `matmul()`, the LU decomposition and `matinv()`, and row-major scratch matrices in LAMBDA. `mrtk post` CPU time on the internal backend is 1.75–4.5× lower for MADOCA PPP-AR, CLAS VRS-RTK and CLAS PPP-RTK. Builds with LAPACK / Accelerate are essentially unchanged. Outputs are bit-identical with `-ffp-contract=off`.

### Tools, tests and CI

- **Galileo HAS as BNC text** ([#763](https://github.com/h-shiono/MRTKLIB/issues/763)): `mrtk dump --has-bnc` writes the decoded corrections in the broadcast-correction text form of BNC. These files are meant for the comparison with the EUSPA HAS reference algorithm, which comes in v0.7.22.
- **CI:**
  - The `build-and-test` check reports the build and the tests on every pull request.
  - A stack frame over 1 MiB in the library or the application fails the build.
  - A pull request that adds a file of 1 MB or more, or changes an existing test without a maintainer's sign-off, is refused.
  - The coverage job uses atomic counters for the `mrtk run` console and server code ([#822](https://github.com/h-shiono/MRTKLIB/issues/822)).
- **Tests:** the BeiDou B2I ionosphere-free fallback is exercised ([#855](https://github.com/h-shiono/MRTKLIB/pull/855), @daoyyy7777). The console slots test runs on its own port ([#778](https://github.com/h-shiono/MRTKLIB/pull/778), @hal1278).
- **Claude Code harness:** the shared hook covers the destructive git commands and the `gh` commands an edit does not take back, reads here-documents as the shell does, and CI runs its self-test. A local list of terms can keep words out of public text.
- **Documentation:** the MRTKLIB logo in the site header and as the tab icon.

---

### Upgrade notes

- **ABI:** a program that allocates one of the structs below itself, or that was built against the v0.7.20 headers, must be rebuilt.
  - `nav_t` gains `satant`. `raw_t`, `rtcm_t`, `rnxctr_t` and `rtksvr_t` embed `nav_t`.
  - `ssat_t` gains `gft`, `gfr` and `iflc2`. `rtk_t` holds `ssat_t`.
  - `rtksvr_t` gains `obsdata`; allocate it with `rtksvrnew()`.
  - `has_t`, `has_mask_t` and `has_iodset_t` gain members, among them `has_t.msg` and `has_mask_t.t0`; allocate them with `has_new()`.
  - `mrtk_ctx_t` gains `trace_sink`; allocate it with `mrtk_ctx_create()`.
- **API, new:** `peph2pos_ex()` and `PEPH_*`, `pppskip()`, `has_read_record()`, `has_write_bnc()`, `has_conv_bnc()` and their types, `tracesink()`, `tracesinklevel()`, `sbf_has_code()`. The default `showmsg()`, `settspan()` and `settime()` are in the library; a program that defines them keeps its own.
- **API, changed:**
  - The Bias-SINEX reader returns −1 when it rejects the file structure, and 0 only when the file cannot be opened.
  - `postpos()` returns an error when one of its sessions cannot run.
  - In the internal backend, `matmul()` with `m <= 0` no longer writes `C`, as with LAPACK.
  - Galileo HAS `ssr_t.iod[]` holds Mask ID × 32 + IOD Set ID.
  - `TRACE` is no longer passed on to programs that link the library.
  - `trace()` and `tracet()` carry a printf `format` attribute: with GCC or clang, a call whose arguments do not match its format string now gets a `-Wformat` warning.
- **Configuration:**
  - **`correction` and `satellite_ephemeris` are checked against each other.** `igs` takes `precise`. `igs-rts` and `qzs-madoca` take `brdc+ssrapc` or `brdc+ssrcom`. `gal-has`, `bds-b2b`, `southpan-pvs` and `qzs-clas` with `ppp-rtk` take `brdc+ssrapc`. `qzs-clas` with `vrs-rtk` takes `brdc` or `precise`, and `none` takes any. A configuration that ran with a contradictory pair now fails at start and names both values. **A configuration with `mode = "ppp-rtk"`, or one that sets `correction` to a PPP source, now fails when it leaves `satellite_ephemeris` out, because the default is `brdc`: add the key.** `correction = "igs"` with an RTCM-SSR input is refused: use `igs-rts`. `gal-has`, `bds-b2b` and CLAS `ppp-rtk` with `brdc+ssrcom` are refused: use `brdc+ssrapc`, which gives the same solution unless a `satellite_atx` file is loaded; with one, `brdc+ssrcom` counted the satellite antenna offset twice (CLAS: 69 cm instead of 4.5 cm, 95 %, still reported as fixed). The bundled configurations all pass.
  - `conf/igs/` sets the receiver antenna type `"*"` and, for PPP-AR, the code/phase ratio 200: their outputs change.
- **Command line:**
  - `mrtk post` exits with 255 when a session cannot run.
  - `-sys` replaces the systems of the configuration file instead of adding to them.
- **Solution status, `$CLK`** ([#520](https://github.com/h-shiono/MRTKLIB/issues/520)): in the PPP modes the record holds seven receiver clocks (GPS, GLONASS, Galileo, BDS-3, NavIC, QZSS, BDS-2) and then their seven standard deviations. The GPS and GLONASS clocks keep columns 6 and 7. The standard deviations move from columns 8–9 to 13–19.
- **Positioning outputs that move:**
  - IGS-product PPP: receiver antenna, inter-system bias, slip test at intervals over 30 s, code/phase ratio.
  - PPP with correction gaps, with every service.
  - SouthPAN PVS, through the rate reference time.
  - Galileo HAS at Mask ID changes.
  - GLONASS single-point positioning from RINEX 3.05 navigation files.
  - The other regression outputs are unchanged.

### Test status

Full suite: **695 / 695** (macOS, Accelerate, `-j16`, 400 s). `utest_rtksvr_lifecycle_small_buffer` checks allocation sizes with glibc's `malloc_usable_size()` and skips that part on macOS; it runs in full on Linux CI. RT replay tests are timing-sensitive and can false-fail under CPU contention; re-run them in isolation.

### Known / open

- IGS-RTS integer PPP-AR with CNES phase biases ([#151](https://github.com/h-shiono/MRTKLIB/issues/151)) and the Galileo HAS absolute accuracy against the EUSPA reference ([#215](https://github.com/h-shiono/MRTKLIB/issues/215), [#763](https://github.com/h-shiono/MRTKLIB/issues/763)) wait for external data.
- SouthPAN PVS: the DAS input against the signal in space ([#462](https://github.com/h-shiono/MRTKLIB/issues/462)), NEBO kinematic behind Ginan ([#860](https://github.com/h-shiono/MRTKLIB/issues/860)), the sign of `GLGP` in a RINEX 3.04 header ([#836](https://github.com/h-shiono/MRTKLIB/issues/836)).
- CLAS PPP-RTK ambiguity-resolution quality ([#394](https://github.com/h-shiono/MRTKLIB/issues/394), [#306](https://github.com/h-shiono/MRTKLIB/issues/306)).

### Next

- **v0.7.22:** MADOCA-PPP and PPP: MADOCA remaining items, PPP / PPP-AR fixes, IGS-RTS integer PPP-AR with CNES phase biases ([#151](https://github.com/h-shiono/MRTKLIB/issues/151)), Galileo HAS accuracy against the EUSPA HAS-UA reference ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)), SouthPAN PVS DAS input ([#462](https://github.com/h-shiono/MRTKLIB/issues/462)).
- **v0.7.23:** CLAS PPP-RTK ambiguity-resolution quality ([#394](https://github.com/h-shiono/MRTKLIB/issues/394), [#306](https://github.com/h-shiono/MRTKLIB/issues/306)).
- **v0.7.24:** `cssr2rtcm3` items ([#453](https://github.com/h-shiono/MRTKLIB/issues/453), [#97](https://github.com/h-shiono/MRTKLIB/issues/97), [#98](https://github.com/h-shiono/MRTKLIB/issues/98)).
- **v0.8.x:** CLAS CMA authentication; MALIB v1.3.0 sync.
