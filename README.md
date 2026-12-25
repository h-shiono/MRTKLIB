# MRTKLIB : Modernized RTKLIB for Next-Generation GNSS

[![License](https://img.shields.io/badge/License-BSD_2--Clause-blue.svg)](LICENSE)
[![Build](https://github.com/h-shiono/MRTKLIB/actions/workflows/build.yaml/badge.svg?branch=main)](https://github.com/h-shiono/MRTKLIB/actions/workflows/build.yaml)
[![C11](https://img.shields.io/badge/standard-C11-blue.svg)]()
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.20373746.svg)](https://doi.org/10.5281/zenodo.20373746)

**MRTKLIB** is a thread-safe C11 GNSS positioning library built on [RTKLIB](https://www.rtklib.com/). It processes the **open PPP / PPP-RTK correction services broadcast by satellites** — QZSS CLAS and MADOCA-PPP, Galileo HAS, BeiDou PPP-B2b and SouthPAN PVS — as well as IGS products and real-time streams, in one code base, for both post-processing (`mrtk post`) and real-time processing (`mrtk run`).

In the spirit of RTKLIB, it aims to be both a readable reference for how each service is applied and practical software for day-to-day and production use. The CLAS and MADOCA-PPP engines are regression-tested for parity with the official [CLASLIB](https://github.com/QZSS-Strategy-Office/claslib) / [MADOCALIB](https://github.com/QZSS-Strategy-Office/madocalib), and absolute accuracy is checked against independent truth (e.g. IGS SINEX). Standard positioning (SPP, RTK) is maintained alongside, with selected algorithm improvements from [demo5 RTKLIB](https://github.com/rtklibexplorer/RTKLIB).

To our knowledge, MRTKLIB is the first open-source positioning engine that runs all five of these services in real time, from the correction messages output by the receiver to the position solution, in one code base. [CSSRlib](https://github.com/hirokawa/cssrlib) provides Python processing examples for the same services; open-source tools for single services include [CLASLIB](https://github.com/QZSS-Strategy-Office/claslib) and [MADOCALIB](https://github.com/QZSS-Strategy-Office/madocalib), [HASlib](https://github.com/nlsfi/HASlib) and [HASPPP](https://github.com/ZhangRunzhi20/HASPPP) (Galileo HAS), and [B2bLIB](https://github.com/GCCLib/B2bLIB) and [RTKLIB-B2b](https://github.com/UCAS-Liuchunbo/RTKLIB-B2b) (PPP-B2b).

---

## Changes from RTKLIB

MRTKLIB keeps the RTKLIB algorithms and data structures where they work, and changes the parts that limited reuse:

* **Per-instance state:** a context structure (`mrtk_ctx_t`) holds state, error handling and logging for each instance, in place of global variables in the main processing paths, so that several solvers can run in one process (for example, several streams in one server).
* **POSIX / C11:** the library does not use the Win32 API. CI builds it and runs the regression tests, without the real-time replays, on Linux (Ubuntu, x86-64); the full suite, including the replays, is run on macOS (Apple Silicon).
* **CMake build:** a single CMake build replaces the per-platform Makefiles. LAPACK is located with `find_package(LAPACK)` instead of the bundled Intel MKL binaries; without it, the internal LU solver is used.
* **Source layout by function:** the flat source directory is split into `src/core/`, `src/pos/`, `src/rtcm/`, `src/models/` and others.

## Supported Correction Services

| Service | Delivery | Positioning modes | Post (`mrtk post`) | Real-time (`mrtk run`) |
|---------|----------|-------------------|:-:|:-:|
| **QZSS CLAS** | L6D (CSSR) | PPP-RTK; VRS-RTK (`mrtk cssr2rtcm3` for a real-time RTCM3 VRS stream) | ✅ 1ch / 2ch | ✅ 1ch / 2ch |
| **QZSS MADOCA-PPP** | L6E (SSR) + L6D wide-area ionosphere (PRN 200/201) | PPP, PPP-AR, PPP-AR + iono | ✅ | ✅ |
| **Galileo HAS** | E6-B C/NAV | Float PPP | ✅ | ✅ |
| **IGS products** | SP3 / CLK / Bias-SINEX files | Float PPP, integer PPP-AR (OSB phase biases) | ✅ | — |
| **IGS-RTS** | RTCM-SSR over NTRIP | Float PPP | ✅ (recorded stream) | ✅ |
| **BeiDou PPP-B2b** | BDS-3 GEO B2b-I | Float PPP (BeiDou) | ✅ | ✅ |
| **SouthPAN PVS** | SBAS L5 MT32 (PRN 122) | Float PPP (GPS L1/L5, Galileo E1/E5a) | ✅ | ✅ |

For each service's constellations, receiver inputs, release history and regression tests, see the [capability matrix](docs/reference/correction-services.md).

The service is selected with the `correction` configuration axis; see the [configuration guide](docs/guide/configuration.md) and the per-service quick starts under [`docs/guide/`](docs/guide/). The CLAS engine also handles single-band configurations (single-frequency signal sets and the Galileo E1/E5b mismatch of u-blox ZED-F9P-class receivers); see [`docs/design/sf-ppp-rtk.md`](docs/design/sf-ppp-rtk.md).

Standard positioning — SPP (C/N0 weighting, IGG-III robust estimation, TDCP) and RTK (demo5 back-ports) — is supported in both post-processing and real time.

### Lineage

MRTKLIB began by unifying the QZSS augmentation libraries into one code base on a modernized RTKLIB core; that integration is complete:

| Component | Version | Description | Status |
|-----------|---------|-------------|--------|
| **[MALIB](https://github.com/JAXA-SNU/MALIB)** | feature/1.2.0 (`f006a34`) | MADOCA-PPP structural base (directory layout, threading, streams), by JAXA and TOSHIBA | Integrated |
| **[MADOCALIB](https://github.com/QZSS-Strategy-Office/madocalib)** | ver.2.0 (`8091004`) | PPP/PPP-AR engine, L6E SSR decoder, L6D ionospheric decoder | Integrated |
| **[CLASLIB](https://github.com/QZSS-Strategy-Office/claslib)** | ver.0.8.2 (`9e714b9`) | Centimeter Level Augmentation Service (PPP-RTK, VRS-RTK, CSSR decoder) | Integrated |

Real-time CLAS PPP-RTK (`mrtk run`) has been available since v0.4.3 (March 2026); the release in which each service was added is listed in the [capability matrix](docs/reference/correction-services.md#release-history).

### Algorithm Improvements

MRTKLIB's positioning engines have been progressively modernized across releases
(community-fork back-ports, new correction sources, tooling). Per-version detail
is in the [CHANGELOG](CHANGELOG.md) and [release notes](docs/releases/):

| Era | Theme |
|-----|-------|
| **v0.4.x** | demo5 RTK / PPP-RTK algorithm port (PAR, `detslp_dop` / `detslp_code`, full-constellation `varerr`, false-fix fixes); real-time CLAS PPP-RTK (1ch / 2ch) |
| **v0.5.x** | TOML configuration; code-quality sweeps (`clang-format`, mandatory braces); signals restructuring; RINEX 4.00 CNAV; `convbin` / `str2str` ports |
| **v0.6.x** | Unified `mrtk` CLI; NTRIP v2; `mrtk cssr2rtcm3` (CSSR→RTCM3); IGS-products float / RTS / integer PPP-AR (the `correction` axis); SPP accuracy; formatter CI gate; GSDC smartphone benchmark; real-time MADOCA-PPP multi-GNSS signal selection |
| **v0.7.x** | Global SSR correction services: Galileo HAS (E6-B C/NAV) float PPP; two-receiver QZSS L6 (mosaic-CLAS / mosaic-G5) with single-SBF MADOCA-PPP; CLAS PPP-RTK accuracy/robustness fixes and an upstream-identical CSSR dump (`mrtk dump --parse`); real-time MADOCA-PPP PPP-AR/IONO (L6D wide-area ionosphere); CLAS PPP-RTK claslib parity closing the storm-day fix-rate gap; TOML configuration redesign with deprecation aliases; CLAS dual-channel transmit-pattern merge in post-processing and real-time; kinematic-RTK slip-detection regression fix; `rtcm_t` memory-footprint refactor (lazy `lclblock_t`: ~1.2 GB → tens of MB per real-time solver); RTCM3 MSM BDS-3 B2b observation support (decoder + encoder); build-independent MADOCA regression tests with absolute checks; QZSS L6 service routing by frame header with QZSS L6 handover regression tests; MADOCALIB 2.2 sync with configurable BDS-2 / BDS-3 classification for the April 2026 BeiDou PRN reassignment; real-time CLAS robustness to L6 frame losses, phase-bias discontinuities and degraded L6 channels, in the two-channel merge and in `mrtk cssr2rtcm3`; BeiDou PPP-B2b float PPP (post and real time); SouthPAN PVS float PPP (post and real time); CLAS VRS-RTK aligned with claslib 0.9.0 (QZS L1C + L5 VRS) and PPP-RTK continuity across short correction gaps; kinematic RTK aligned with RTKLIB 2.4.3 / demo5, UrbanNav and GICI benchmarks, and Joseph-form Kalman covariance updates; observation slot layout per solver with one signal-plan resolver for every engine, a sanitizer / fuzzing / compiler-warning defect survey, and prebuilt Linux binaries |

**Latest — v0.7.20:** **Signal plan per engine, mechanical defect survey and prebuilt binaries.** The observation slot layout and the ephemeris selection are per solver instead of process-global, and every positioning engine (SPP, PPP / PPP-AR, CLAS PPP-RTK / OSR, RTK, VRS-RTK) reads observations through the signal-plan resolver, byte-identical on the deterministic build ([#598](https://github.com/h-shiono/MRTKLIB/issues/598), [#600](https://github.com/h-shiono/MRTKLIB/issues/600), [#469](https://github.com/h-shiono/MRTKLIB/issues/469)). A mechanical defect survey ([#671](https://github.com/h-shiono/MRTKLIB/issues/671)) added ASan + UBSan on every test including the real-time replays, 23 fuzz harnesses for the wire decoders, stricter compiler warnings, a comparison of the engine function copies and an audit of the test gates; it fixed out-of-bounds accesses and endless loops on damaged input in most decoders and ported missing filter fixes to VRS-RTK. Positioning fixes: RTK uses Galileo with `ionosphere = "dual-freq"` ([#676](https://github.com/h-shiono/MRTKLIB/issues/676)), dynamic RTK keeps its motion states with a zero velocity (GICI 5.2 score 0 → 73.3 %, [#645](https://github.com/h-shiono/MRTKLIB/issues/645)), CLAS no longer outputs a Single solution at the Earth's centre ([#717](https://github.com/h-shiono/MRTKLIB/issues/717)). Memory: `mrtk run` about 48 MiB less resident, the CLAS correction bank 106 → 34 MiB per channel, the L6D ionosphere struct 124.7 MiB → 9 KiB plus 0.49 MiB per region ([#698](https://github.com/h-shiono/MRTKLIB/issues/698), [#329](https://github.com/h-shiono/MRTKLIB/issues/329), [#331](https://github.com/h-shiono/MRTKLIB/issues/331)). Quectel LG290P input (`format = "qgc"`, [#571](https://github.com/h-shiono/MRTKLIB/issues/571)). Every GitHub Release now carries `mrtk` for Linux x86_64 and aarch64 ([#708](https://github.com/h-shiono/MRTKLIB/issues/708)) and an experimental WebAssembly build that runs `mrtk post` in a browser ([#709](https://github.com/h-shiono/MRTKLIB/issues/709)). Five contributions by @hal1278, one by @thetengda and one by @badaboom. New dataset `lg290p-v1`. `nav_t`, `prcopt_t`, `raw_t`, `rtk_t` and `pppiono_t` change layout, and declarations without an implementation are removed (ABI / API change). The regression suite is 391 / 391. See the [release notes](docs/releases/release-notes-v0.7.20.md).

**v0.7.19:** **RTK, kinematic benchmarks and Kalman-filter stability.** Kinematic RTK is aligned with RTKLIB 2.4.3 / demo5 where MRTKLIB had drifted: relative modes seed with the broadcast ionosphere model, so a rover with sparse L2 gets a solution ([#577](https://github.com/h-shiono/MRTKLIB/issues/577)); `glonass_ar = "off"` keeps GLONASS out of the integer search ([#561](https://github.com/h-shiono/MRTKLIB/issues/561)); the first pre-fit pass gets the predicted covariance ([#562](https://github.com/h-shiono/MRTKLIB/issues/562)); hold reads `[ambiguity_resolution.hold] variance` ([#564](https://github.com/h-shiono/MRTKLIB/issues/564)); an unset third-frequency ratio no longer weights L5 phase like a pseudorange ([#556](https://github.com/h-shiono/MRTKLIB/issues/556)); and `[rejection] code_innovation` separates the pseudorange threshold from the phase one ([#563](https://github.com/h-shiono/MRTKLIB/issues/563)). The [kinematic benchmark](docs/reference/benchmark.md) adds UrbanNav Tokyo and GICI Shanghai (with a frozen held-out sequence), the PPC official score and fix-reliability metrics ([#559](https://github.com/h-shiono/MRTKLIB/issues/559), [#560](https://github.com/h-shiono/MRTKLIB/issues/560), [#580](https://github.com/h-shiono/MRTKLIB/issues/580), [#582](https://github.com/h-shiono/MRTKLIB/issues/582), [#583](https://github.com/h-shiono/MRTKLIB/issues/583)). The Kalman covariance update is in Joseph form in `filter()` and in the CLAS / VRS-RTK float filter, which keeps the covariance positive definite where the simple form lost it: uncombined PPP-AR, and CLAS at 30 s (2019/239 PPP-RTK: 2–59 → 114 of 119 fixed epochs, now the same on every BLAS backend) ([#602](https://github.com/h-shiono/MRTKLIB/issues/602), [#617](https://github.com/h-shiono/MRTKLIB/issues/617)). PPP applies the satellite PCV again and, in uncombined IGS PPP, a per-frequency satellite PCO: on 200 station-days the PPP-AR medians go from 77.74 to 99.44 % fixed epochs and from 3.49 to 2.32 cm 3D RMS after 2 h; `semicodeless_code_factor` de-weights the GPS P(Y) codes ([#616](https://github.com/h-shiono/MRTKLIB/issues/616)). Galileo HAS uses Galileo again, its code biases had never been applied since v0.7.0 ([#473](https://github.com/h-shiono/MRTKLIB/issues/473)), and HAS has its first real-time replay test. CLAS: DATAGNSS DGS L6 input for the MA-10P ([#570](https://github.com/h-shiono/MRTKLIB/issues/570), [hardware guide](docs/hardware/clas-ma10p.md)), one observation-slot layout for `mrtk run` and `mrtk post` ([#535](https://github.com/h-shiono/MRTKLIB/issues/535)), and two-channel VRS-RTK post-processing on both VRS files ([#622](https://github.com/h-shiono/MRTKLIB/issues/622)). Six contributions by @thetengda and two by @hal1278. New datasets `has-v2` and `ma10p_dgs-v1`. `prcopt_t` gains two fields (ABI change). The regression suite is 301 / 301. See the [release notes](docs/releases/release-notes-v0.7.19.md).

**v0.7.18:** **CLAS remnants and claslib 0.9.x alignment.** VRS-RTK selects the frequency pair per system as claslib 0.9.0 does, so `qzs_frequency` takes effect and `l1+l2+l5` uses the third frequency ([#346](https://github.com/h-shiono/MRTKLIB/issues/346), [#534](https://github.com/h-shiono/MRTKLIB/issues/534)), and `mrtk ssr2obs` builds QZS L1C + L5 VRS observations: on 2025/022 fix 99.86 %, 2D 95 % 4.52 cm (claslib 0.9.1: 99.83 %, 4.97 cm) ([#349](https://github.com/h-shiono/MRTKLIB/issues/349)). PPP-RTK keeps its states across a correction gap of up to 5 s: on a 4.9-day real-time replay fix 93.91 → 96.10 %, misfixes over 0.3 m 2511 → 1605 ([#389](https://github.com/h-shiono/MRTKLIB/issues/389)). CLAS applies satellite health and the SNR mask as claslib does, and rejects CSSR masks that would overrun its arrays. `mrtk post` accepts several L6D files per CLAS channel ([#373](https://github.com/h-shiono/MRTKLIB/issues/373)). In `mrtk run`, empty rover epochs are skipped and an RTCM3 rover keeps the CLAS corrections ([#382](https://github.com/h-shiono/MRTKLIB/issues/382), [#365](https://github.com/h-shiono/MRTKLIB/issues/365)). Decoder fixes: u-blox and RTCM3 MSM half-cycle flags in RTK ([#160](https://github.com/h-shiono/MRTKLIB/issues/160), [#531](https://github.com/h-shiono/MRTKLIB/issues/531)), the slip of a blank RINEX phase, RINEX 3.05 GLONASS records, SBF QZSS J08–J10, QZS-1R / QZS-6 health. IGS PPP-AR reads Bias-SINEX with `-ts` alone, and IGS PPP runs without GPS. Three contributed fixes by @hal1278. New dataset `rtksvr_empty-v1`. No ABI change. The regression suite is 271 / 271. See the [release notes](docs/releases/release-notes-v0.7.18.md).

**Next:** IGS / CNES / Galileo HAS remaining items: IGS-RTS integer PPP-AR with CNES phase biases ([#151](https://github.com/h-shiono/MRTKLIB/issues/151)), the HAS absolute-accuracy offset ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)) (v0.7.21); MADOCA remaining items (v0.7.22); CLAS PPP-RTK ambiguity-resolution quality ([#394](https://github.com/h-shiono/MRTKLIB/issues/394), [#306](https://github.com/h-shiono/MRTKLIB/issues/306)) (v0.7.23); `cssr2rtcm3` items (v0.7.24); CLAS CMA authentication and the MALIB v1.3.0 sync (v0.8.x).

> [!NOTE]
> demo5 algorithm improvements are adapted from **[demo5 RTKLIB](https://github.com/rtklibexplorer/RTKLIB)**
> by Tim Everett (rtklibexplorer).  Benchmark results use the
> [PPC-Dataset](https://github.com/taroz/PPC-Dataset) (Taro Suzuki, Chiba Institute of Technology)
> for kinematic positioning and the
> [Google Smartphone Decimeter Challenge 2023](https://www.kaggle.com/competitions/smartphone-decimeter-2023)
> dataset for smartphone SPP.

### Known Limitations

| Mode | L6E (SSR) | L6D (CLAS) | Notes |
|------|-----------|------------|-------|
| **Post-processing** (`mrtk post`) | Multiple `.l6` files | Dual-channel | Full PPP/PPP-AR/PPP-AR+iono/PPP-RTK |
| **Real-time** (`mrtk run`) | Single stream (`inpstr3`) | Dual-channel (`inpstr2` + `inpstr3`) | PPP/PPP-AR/PPP-AR+iono, PPP-RTK with 1ch or 2ch CLAS L6D |

* **Real-time CLAS L6D**: Dual-channel support uses stream 3 for L6 ch1 and stream 2 (base slot, unused in PPP-RTK) for L6 ch2.
* **Real-time L6E**: The rtksvr provides a single correction input (`inpstr3`). Multiple QZSS L6E channels (e.g., QZS-3 and QZS-4) are supported when the receiver multiplexes them into one SBF stream.
* **Galileo HAS**: float PPP on GPS and Galileo. On the regression dataset the solution sits ~0.6 m horizontally from the reference coordinate; the cause is under investigation ([#215](https://github.com/h-shiono/MRTKLIB/issues/215)).
* **BeiDou PPP-B2b**: float PPP on BeiDou only. The broadcast has GPS orbit and clock corrections but no GPS code biases.
* **SouthPAN PVS**: float PPP on GPS L1 C/A + L5 and Galileo E1 + E5a; forward solutions only in `mrtk post`. The decoder handles the current MT32 messages on L5. SouthPAN plans to move PVS to a new signal, L5b (1207.14 MHz), with a new message format on new GEOs, which will need a new decoder. DAS log input is not validated ([#462](https://github.com/h-shiono/MRTKLIB/issues/462)).
* **Real-time input for HAS, PPP-B2b and PVS**: Septentrio SBF only (see the [capability matrix](docs/reference/correction-services.md#inputs)).

## Live Dashboard

Real-time CLAS PPP-RTK positioning performance can be monitored on a public Grafana dashboard:

> **[CLAS Live Dashboard](https://live.hatognss.dev/)**

The dashboard shows fix rate, ENU accuracy, satellite visibility, and correction age
streamed from an active `mrtk run` session.

---

## Related Projects

Ready-to-use packages for trying MRTKLIB without building it from source:

| Project | Description |
|---------|-------------|
| **[mrtklib-docker-ui](https://github.com/h-shiono/mrtklib-docker-ui)** | Web UI for MRTKLIB in a Docker container — post-processing (`mrtk post`) and real-time positioning (`mrtk run`) from the browser, with TOML import / export and result visualization. No compilation required: `docker compose up`. |
| **[mrtklib-quickstart](https://github.com/h-shiono/mrtklib-quickstart)** ([docs](https://h-shiono.github.io/mrtklib-quickstart/), 日本語 / English) | One-script quickstart for real-time MADOCA-PPP with a Septentrio mosaic-G5 receiver — configures the receiver, launches the Docker web UI, and includes teaching material for Windows / macOS / Linux. |

## Getting Started (How to Build)

Prebuilt `mrtk` binaries for Linux x86_64 and aarch64 (glibc 2.28 or later, including 64-bit Raspberry Pi OS) and an experimental WebAssembly build for the browser are attached to every [GitHub Release](https://github.com/h-shiono/MRTKLIB/releases) since v0.7.20; see the [installation guide](docs/getting-started/install.md). To build from source:

### Prerequisites
* CMake (>= 3.15)
* C11 compatible compiler (GCC, Clang)
* LAPACK/BLAS (optional; e.g. `liblapack-dev` on Ubuntu, the Accelerate framework on macOS). It must be an **LP64** (32-bit integer) build; see the [installation guide](docs/getting-started/install.md#lapack-and-blas-lp64-interface).

### Build Instructions
MRTKLIB uses standard CMake workflow. Out-of-source builds are strictly recommended.

```bash
# Clone the repository
git clone https://github.com/h-shiono/MRTKLIB.git
cd MRTKLIB

# Configure the project
cmake -B build -DCMAKE_BUILD_TYPE=Release

# Build the library and apps
cmake --build build -j
```

The unified `mrtk` binary will be located in the `build/` directory.

To use MRTKLIB as a static library in another CMake project (`add_subdirectory`, `FetchContent`, or an installed package with `find_package(mrtklib)` from `cmake --preset library`; target `mrtklib::mrtklib`), see [Using MRTKLIB as a Library](docs/guide/library.md).

### Running Applications
Configuration files (TOML) are stored in the `conf/` directory. The repository includes a one-hour CLAS sample (2019-08-27, a station in Japan), which the commands below use:

```bash
# Unpack the CLAS sample data
tar xzf tests/data/claslib/claslib_testdata.tar.gz -C tests/data/claslib

# Post-processing: CLAS PPP-RTK over one hour (NMEA output)
./build/mrtk post -k conf/claslib/rnx2rtkp.toml \
    -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -o clas.nmea \
    tests/data/claslib/0627239Q.obs tests/data/claslib/sept_2019239.nav tests/data/claslib/2019239Q.l6

# Real time: the same hour replayed at 10x speed through mrtk run
# (output: tests/data/claslib/out/rtkrcv_clas_test.nmea; type "shutdown" to stop).
# Run it from a terminal: the console needs a TTY. "no navigation data: rtkrcv.nav"
# on the first start is normal (the file is written at shutdown).
mkdir -p tests/data/claslib/out
./build/mrtk run -s -o conf/claslib/rtkrcv.toml
```

For the other services and for live receivers, see the quick starts under [`docs/guide/`](docs/guide/).

## For Developers

### Development Workflow

MRTKLIB is developed with AI assistance.
Algorithm porting, tests, code migration and documentation are written with
**[Claude Code](https://claude.com/claude-code)** (Anthropic); commits made with it
carry a `Co-Authored-By: Claude` trailer. Porting strategy was also discussed with
**Gemini Pro** (Google).

The project author sets the architecture and implementation strategy, reviews every
change, runs the regression suite and merges it.

### Running Tests
MRTKLIB has unit tests (utest) and regression tests; the regression tests compare against upstream outputs and independent reference coordinates (see the [test methodology](docs/reference/test-accuracy-methodology.md)).

```bash
cd build
ctest --output-on-failure
```

### Generating Documentation
The public API is documented with Doxygen comments. To generate the API reference and call graphs:

```bash
cmake --build build --target doc
```
Documentation will be generated in `build/doc/html/index.html`.

## How to Cite

If you use MRTKLIB in your research or product, please cite it via its archived
release on [Zenodo](https://zenodo.org/). You can cite **all versions** by using
the concept DOI `10.5281/zenodo.20373746`; Zenodo also mints a version-specific
DOI for each individual release.

[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.20373746.svg)](https://doi.org/10.5281/zenodo.20373746)

```bibtex
@software{mrtklib,
  author    = {Shiono, Hayato},
  title     = {{MRTKLIB: Modernized RTKLIB for Next-Generation GNSS}},
  publisher = {Zenodo},
  doi       = {10.5281/zenodo.20373746},
  url       = {https://doi.org/10.5281/zenodo.20373746}
}
```

## License & Attributions
MRTKLIB is distributed under the BSD 2-Clause License.

This project stands on the shoulders of giants:

| Contributor | Role |
|-------------|------|
| **Tomoji Takasu** | RTKLIB — the foundational GNSS positioning library |
| **Taro Suzuki** | RTKLIB — u-blox receiver decoder |
| **Tim Everett (rtklibexplorer)** | demo5 RTKLIB — kinematic RTK algorithm improvements (PAR, detslp_dop/code, varerr) |
| **Geospatial Information Authority of Japan** | GSILIB v1.0.3 — CLAS grid correction algorithms |
| **Mitsubishi Electric Corp.** | CLASLIB — CLAS PPP-RTK / VRS-RTK engine |
| **Japan Aerospace Exploration Agency** | MALIB — MADOCA-PPP structural base |
| **TOSHIBA ELECTRONIC TECHNOLOGIES** | MALIB + MADOCALIB — MADOCA-PPP engine and L6E/L6D decoder |
| **Cabinet Office, Japan** | MADOCALIB — PPP/PPP-AR positioning algorithms |
| **Lighthouse Technology & Consulting** | MADOCALIB — system integration and L6E/L6D decoder |

For detailed licensing information, please refer to [LICENSE](LICENSE).

The Global Mapping Function of `mrtk sim` ([apps/sim/sim_gmf.c](apps/sim/sim_gmf.c)) is a derived work of the subroutine `GMF` of the IERS Conventions software collection (J. Boehm, B. E. Stetzler). It is not IERS Conventions software and is not endorsed by the IERS Conventions Center. Its licence, reproduced in the source file, applies to that file: include its source code when you distribute it, and acknowledge the software in published work that uses its results.

## Benchmark Datasets

**Kinematic (geodetic).** The **PPC-Dataset** (Precise Positioning Challenge
2024), kindly released as open data by:

> **Taro Suzuki**, Chiba Institute of Technology
> <https://github.com/taroz/PPC-Dataset>

**Smartphone (SPP).** The **Google Smartphone Decimeter Challenge 2023**
(GSDC-2023), released on Kaggle by Google for the ION GNSS+ conference and used
here under the Kaggle competition rules:

> <https://www.kaggle.com/competitions/smartphone-decimeter-2023>

**Kinematic RTK, additional.** The Tokyo drives of **UrbanNav** (MIT licence),
released by the Intelligent Positioning and Navigation Laboratory, The Hong Kong
Polytechnic University, and the Shanghai drives of the **GICI open dataset**
(GPL-3.0 repository):

> <https://github.com/IPNL-POLYU/UrbanNavDataset>
>
> <https://github.com/chichengcn/gici-open-dataset>

See [docs/reference/benchmark.md](docs/reference/benchmark.md) (kinematic) and
[docs/reference/benchmark-gsdc.md](docs/reference/benchmark-gsdc.md) (smartphone)
for usage instructions.
