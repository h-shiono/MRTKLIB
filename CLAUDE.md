# MRTKLIB — AI Development Guide

## 0. Session Start Protocol

Before doing anything else:

```bash
git status                              # current working tree and branch
```

If a maintainer-local instruction file (`CLAUDE.local.md`, gitignored) is loaded, follow its session-start steps as well: it says which local task state to read, and how much of it. A fresh clone has none and proceeds without.

Then state: "I have reviewed [what was actually read]. Current focus: [active task, or 'no maintainer-local task state, will rely on git status and the user prompt']."

---

## 1. Project Overview

**MRTKLIB** is a modernized, unified GNSS positioning library that integrates JAXA's MALIB, CLASLIB, and MADOCALIB into a single cohesive C/C++ package on a CMake/vcpkg foundation.

### Current Phase: Algorithm Refinement & Real-Time Expansion

All three upstream libraries (MALIB, MADOCALIB, CLASLIB) are fully integrated. Post-processing and real-time engines are operational for PPP, PPP-AR, PPP-RTK, and VRS-RTK modes. Current work focuses on algorithm refinement and real-time feature expansion.

### Recent Releases

The last three releases. Everything earlier is in [`docs/releases/changelog.md`](docs/releases/changelog.md) and the per-version release notes next to it.

| Version | Theme |
|---------|-------|
| v0.7.19 | RTK + kinematic benchmarks + Kalman stability — RTK vs RTKLIB 2.4.3/demo5: relative-mode SPP seed broadcast iono (#577, PPC rtk.toml 37.6→47.1 %), `glonass_ar=off` honoured (#561), first pre-fit pass predicted P (#562), hold `variance` read (#564), eratio[2]=0 phase fallback 1.0 (#556), `[rejection] code_innovation` (#563), `signals` over `pppsig` in post (#555); benchmark UrbanNav Tokyo + GICI Shanghai (5.1 held out), PPC official score + fix reliability + JSON run records (#559 #560 #580 #582 #583); Joseph form in `filter()` (#602) and CLAS/VRS `filter2_()` (#617, 2019/239 30 s 2–59→114/119 on every BLAS), failed update keeps x/P (#612); PPP sat PCV restored (#601), per-freq sat PCO in uncombined IGS (#613, 200 sta-days AR fix 77.74→99.44 %), `semicodeless_code_factor` (#616), PAR flag (#609), satposs var index (#614); HAS GAL cbias applied (#473) + restart free (#459) + first RT replay `rtkrcv_has` (dataset `has-v2`); CLAS DGS L6 input MA-10P (#570, dataset `ma10p_dgs-v1`), one obsdef slot layout run+post `mrtk_apply_obsdef()` (#535/#584/#585), VRS 2ch rcv3 + RINEX facility (#622); MSM sigindex −1 (#548), `8I` (#550); `prcopt_t` ABI change; suite 301/301 |
| v0.7.20 | Refactoring + mechanical defect survey — signal plan per solver (`mrtk_sigplan_t` in `prcopt_t`/`nav_t`, #600) and `nav_t.eph_sel` (#469); every engine reads obs via `mrtk_sigplan_resolve()` (#604 SPP, #605 PPP, #606 CLAS + engine-owned claslib layout, #607 RTK/VRS; resolver still identity, lookup by signal = #608); legacy decoders slot by band (#649), GLO L2C/A first (#665); #671 survey: ASan/UBSan incl. RT replays (#298), 23 fuzz harnesses (#297, CLAS >32-sat masks #545), `-Wshadow`, sibling copies → VRS/CLAS/RTK fixes (#675–#679 #682 #697 #623), test gates (#544 #717, `docs/dev/test-gates.md`); RTK GAL dual-freq (#676), `udpos()` zero velocity (#645/#651, GICI 5.2 0→73.3 %); memory: `rtksvrnew()` (#698), CLAS bank 106→34 MiB/ch (#329), `pppiono_t` regions lazy (#331); LG290P `qgc` (#571, dataset `lg290p-v1`); prebuilt Linux x86_64/aarch64 (#708) + experimental WASM (#709) as Release assets; Zensical docs (#667); `run_exclusive.sh` + Claude Code harness; ABI: `nav_t` `prcopt_t` `raw_t` `rtk_t` `pppiono_t`; suite 391/391 |
| v0.7.21 | IGS-product PPP + SouthPAN PVS vs Ginan + library use — IGS: receiver antenna `type = "*"` in `conf/igs` (#619, 3034 Up RMS 7.70→0.33 cm), GLONASS float tested (#141, dataset `igs_iflc-v1`), ISB in `udclk_ppp()` precise branch (#521, departs from every upstream), GF slip test two-interval rate gate >30 s (#802, `ssat_t.gft/gfr`; 120 s 9.85→2.38 cm, 300 s 151.71→2.97 cm), code/phase ratio 200 in `conf/igs` PPP-AR (#621), OSB of another code of the signal (#711), `$CLK` all 7 clocks (#520, format change), `peph2pos_ex()` gap status (#818); PVS vs Ginan v4.1.4 (#764): orbit/clock 1.2 mm, rates from `tD`, phase bias kept through correction gaps (`ssat_t.iflc2`, all PPP services), `.ems` L5 input, 95th-percentile gates, ALIC offset = 2025-04 data (#462); library: `mrtklib::mrtklib` via add_subdirectory/FetchContent/`find_package` (#808), `MRTK_BUILD_*` options, `mrtk_build_config.h` layout `#error`, trace sink (#759); `mrtk sim` stages 0–2 (spec v0.4/v0.5, `MRTK_BUILD_SIM`); `mrtk run` console one lifecycle `rcvcmd` (#789), exit while busy + free (#792/#715), `rtksvr_t.obsdata` (#739); `correction` × `satellite_ephemeris` refused (#172/#837); `mrtk post` exit 255 (#646), `-sys` replaces (#522); HAS Mask ID × IOD Set (#805), `--has-bnc` writer (#763 part); RINEX nav BDS D1/D2 (#488), GLO `dtaun` (#502), `GLUT` sign (#836 part); internal mat/LAMBDA 1.75–4.5× (#817); CI repo-checks (blob + gate-change), `build-and-test`, frame-size gate; ABI: `nav_t` `ssat_t` `rtksvr_t` `has_t` `mrtk_ctx_t`; suite 695/695 |

### Test Status

`ctest --test-dir build -N` lists the current tests. Large datasets are fetched on first use from `h-shiono/mrtklib-data` release assets (#386; network needed once, cache `~/.cache/mrtklib-data`). The RT replay tests (label `realtime`) run concurrently, each with its own console port and working directory, and pace against the wall clock: they can still false-fail when the host is oversubscribed (`-j24` on 8 cores drops `rtkrcv_rt` epochs), and even 8 busy cores next to a single replay move a marginal AR decision (`rtkrcv_rt_clas_sf1gap` re-fixes ~150 s later after 16:40:49; its gate is unaffected). Measured on an 8-core Mac: `-j16` passes, `-j24` does not; size `-j` for other hosts by measurement, not by rule. Never run two ctest instances on the same host at once: the RT console ports (52003–52027) are host-wide, and within one tree the claslib/madocalib fixtures extract and then delete each other's files under `tests/data/` — the same applies to the PPC benchmark. `scripts/tools/run_exclusive.sh` holds a host-wide lock for this: run ctest and the benchmarks through it (§6).

---

## 2. AI Role — Current Phase

Focus areas, in priority order:

1. **Algorithm improvements.** Port and validate demo5 / upstream algorithm refinements. All numerical changes require before/after accuracy comparison.
2. **Real-time feature expansion.** New rtkrcv modes, stream handling, multi-constellation support.
3. **Regression guarding.** No change is complete without running the full test suite.
4. **Code quality.** Docstrings, const-correctness, modernization — but only after tests pass.
5. **Upstream sync.** When MALIB / CLASLIB / MADOCALIB updates are detected, assess impact and cherry-pick selectively.

---

## 3. NEVER DO

Hard rules. No exceptions, no matter how reasonable an action seems in context.

- **NEVER alter GNSS algorithms, matrix operations, or physical constants** during structural / refactoring work unless explicitly instructed.
- **NEVER create `rtcm_t` on the stack or in static arrays** — it is ~7.5 MB (its ~307 MB `lclblock_t` is now lazily heap-allocated). Always heap-allocate with `calloc`. See §7.1 for the size table of other large structs.
- **NEVER mark a task complete without running the full test suite** (§6) and confirming all tests pass. The one exception is a change that touches documentation and repository metadata only (Markdown, `.gitignore`; no code, no CMake, no scripts, no test data): there the gate is the formatters, the docs build and CI (§9.5).
- **NEVER assume upstream library behavior** — read the actual source when integrating.
- **NEVER silently swallow a test tolerance change** — flag it to the user with the numerical delta.
- **NEVER commit test data of 1 MB or more** — large datasets are release assets of `h-shiono/mrtklib-data`, pinned in `tests/data/datasets.cmake` (#386). **Never replace a published asset**; a changed dataset is a new `<name>-v<N+1>`.
- **NEVER push to `main` directly** — all changes go through a feature branch.
- **NEVER commit or push without an explicit user request.** "Looks good, ship it" or equivalent is required, and it covers that one commit or push: an answer to a design question, or an earlier approval, is not approval for the next one.
- **NEVER merge a pull request.** Merging is the maintainer's action, after CI and the reviews are in.
- **NEVER post to GitHub without showing the draft first** — issues, pull requests, comments, review replies, releases. Posted text is public and stays in notifications even when edited.
- **NEVER skip pre-commit hooks** (`--no-verify`, `--no-gpg-sign`) or bypass signing. Hook failures must be root-caused, not bypassed.
- **NEVER run destructive git operations without explicit confirmation:** `git push --force`, `git reset --hard`, `git branch -D`, `git worktree remove`, `git filter-branch`, `git clean -fdx`, history rewrites. A worktree or branch that looks finished may hold another session's uncommitted work. When in doubt, ask before acting.

---

## 4. Directory Architecture

```
mrtklib/
├── apps/                  # Executable entry points (CLI, GUI)
├── include/mrtklib/       # Public headers
├── src/                   # Core implementation (mrtk_*.c / .cpp)
│   ├── core/              #   Matrix, time, coordinates, TOML loader, trace (tomlc99 is vendored)
│   ├── pos/               #   Positioning engines (spp, ppp, ppp_ar, ppp_iono, ppp_rtk, rtkpos, vrs, postpos)
│   ├── clas/              #   CLAS (QZSS L6D) CSSR decoder, correction bank, OSR
│   ├── madoca/            #   MADOCA-PPP L6E/L6D decoders
│   ├── has/               #   Galileo HAS (E6-B) decoder
│   ├── b2b/               #   BeiDou PPP-B2b decoder
│   ├── models/            #   Atmospheric, antenna, tide models
│   ├── data/              #   Ephemeris, observation, navigation data handlers
│   ├── rtcm/              #   RTCM3 encoder/decoder
│   └── stream/            #   Real-time data streams
├── tests/                 # CTest-based regression & unit tests
├── conf/                  # Configuration files (TOML)
├── docs/                  # User-facing docs (Zensical site, configured by mkdocs.yml); docs/dev/ for developer references
├── vcpkg/                 # Dependency management
├── tasks/                 # Maintainer-local task tracker & lessons (gitignored)
└── .claude/               # Claude Code harness: agents, skills, hooks, shared settings (committed); settings.local.json is local
```

`tasks/` is gitignored, and so is everything under `.claude/` except the shared harness (`agents/`, `skills/`, `hooks/`, `settings.json`). A fresh clone has the harness and no local state. Anything that needs to be visible to external contributors lives under `docs/`, `include/`, `src/`, `tests/`, `conf/`, or in the project README.

---

## 5. Coding Standards

### Language

- **C:** C11 for new code. The library target compiles with `-std=c11`; the global `-ansi` flag is overridden per-target (see [`docs/dev/pitfalls-public.md`](docs/dev/pitfalls-public.md) P-01).
- **C++:** C++17 for new C++ files (currently a small fraction of the codebase). Use `<filesystem>`, structured bindings, `if constexpr` where they help readability.
- **Headers consumed by C:** maintain `extern "C"` blocks.

### Docstrings (mandatory for public API)

```c
/**
 * @brief Short description.
 * @param[in]  param_name  Description.
 * @param[out] param_name  Description.
 * @return Return value description.
 */
```

### Formatting

Pinned tool versions (must match CI and `CONTRIBUTING.md`): clang-format **21.1.6**, taplo **0.10.0**, ruff **0.15.2**.

- **C / C++:** `.clang-format` (Google base) is authoritative. Run before committing. Vendored / upstream-derived code (`src/core/tomlc99`, `util/`) is excluded via `.clang-format-ignore` — do not reformat it.
- **TOML:** `taplo` is the formatter, configured by `taplo.toml` at the repo root. Run `taplo fmt` (or use the VS Code "Even Better TOML" extension) on any edit under `conf/`, root-level config files, or new TOML samples before committing.
- **Python:** `ruff format` is the formatter, configured by `ruff.toml`. Run `ruff format` on any edit under `scripts/` before committing. `ruff check` (lint) is a separate concern, **not** part of the formatting gate.

### Style — what NOT to add

These hurt the codebase. Don't do them even if they seem helpful:

- **Don't write comments that restate the code.** Comments are for the *why* when it's non-obvious — a hidden constraint, a subtle invariant, a workaround for a specific bug. If a comment would only say what the code already says, omit it.
- **Don't add backwards-compatibility shims** (renamed-and-kept-old-name, deprecated aliases) unless the user explicitly asks. The codebase has no external API stability guarantee outside `include/mrtklib/`.
- **Don't add error handling for cases that can't happen.** Trust internal code and framework guarantees. Validate at system boundaries (user input, file parsing, network), not between trusted internal modules.
- **Don't introduce abstractions for hypothetical future requirements.** Three similar lines is preferable to a premature template / factory / strategy pattern. Only abstract when the third or fourth concrete case appears.
- **Don't modernize legacy C in the same commit as an algorithm change.** Two separate commits, each independently reviewable.

---

## 6. Build & Test Commands

| Action        | Command                                                |
|---------------|--------------------------------------------------------|
| Configure     | `cmake --preset default`                               |
| Build         | `cmake --build build`                                  |
| Test (all)    | `scripts/tools/run_exclusive.sh ctest --test-dir build --output-on-failure -j16` |
| Test (filter) | `scripts/tools/run_exclusive.sh ctest --test-dir build -R <pattern> --output-on-failure` |
| Coverage      | `scripts/tools/run_exclusive.sh ctest --test-dir build -T Coverage` |
| List tests    | `ctest --test-dir build -N`                            |
| New worktree  | `scripts/tools/setup_worktree.sh` (venv, configure, tool versions) |

`run_exclusive.sh` lets one test or benchmark run be active per host and waits for the one in progress (the reasons are in §1, Test Status). In a Claude Code session a hook refuses a ctest that does not go through it; CI and contributors outside Claude Code can still call `ctest` directly. To keep the data the fixtures extract and the files the tests write, for example to compare outputs afterwards, leave the cleanup tests out: `-E '_cleanup$'` on a full run, `-FC .` on a run filtered with `-R` (there ctest adds the cleanup tests by itself, and `-FC` stops that; in a full run they are selected like any other test). The next plain run removes the data.

A fresh `git worktree` has no Python environment and no build directory: run `scripts/tools/setup_worktree.sh` first, or CMake picks a Python without numpy and the Python-checked tests all fail.

For long ctest runs (the full suite takes ~8 min at `-j16` on 8 cores, the RT replays set the floor), prefer launching a `test-summarizer` subagent so the main context is not blocked. See §9.3.

### Unified `mrtk` binary

Since v0.6.0 the historical separate binaries (`rtkrcv`, `rnx2rtkp`, `convbin`, `str2str`, …) are consolidated into a single `mrtk` executable with subcommands. Use the unified form in new code, scripts, documentation, and configuration:

| Subcommand   | Replaces / role                                          |
|--------------|----------------------------------------------------------|
| `mrtk run`   | `rtkrcv` — real-time positioning pipeline                |
| `mrtk post`  | `rnx2rtkp` — post-processing positioning                 |
| `mrtk relay` | `str2str` — relay and split data streams                 |
| `mrtk convert` | `convbin` — raw → RINEX conversion                    |
| `mrtk cssr2rtcm3` | Real-time CLAS CSSR → RTCM3 MSM converter (VRS)     |
| `mrtk l6extract` | Extract L6 frames from SBF/UBX to per-PRN files       |
| `mrtk ssr2obs` / `ssr2osr` / `bias` / `dump` | utilities                |

Run `./build/mrtk --help` for the current full list and per-subcommand help via `./build/mrtk <sub> --help`. The legacy binaries are no longer built.

---

## 7. Key Technical Notes (Accumulated)

### 7.1 Large struct sizes — always heap-allocate

| Type | Approximate size |
|------|-----------------|
| `rtksvr_t` | ~51 MB |
| `rtcm_t` | ~7.5 MB |
| `lclblock_t` | ~307 MB (lazily heap-allocated inside `rtcm_t` only when RTCM3 local-correction messages 2001–2016 are processed) |
| `clas_bank_ctrl_t` | ~34 MB (one per L6 channel, heap-allocated by `clas_ctx_init()`) |
| `has_t` | ~1.6 MB |
| `clas_corr_t` | ~1.0 MB |
| `osb_t` | ~550 KB |

Sizes measured with the default preset (all constellations, MAXSAT=221). The CMake build compiles everything with `NFREQ=5` and `NEXOBS=5`; the defaults in `mrtk_foundation.h` (`NFREQ 3`, `NEXOBS 0`) apply only to a file compiled without the project's definitions. A `sizeof` or an array bound measured that way is wrong for the library: build the probe with the project's compile definitions.

Never stack-allocate or place these in static arrays. Use `calloc()` and pass by pointer. For multiple instances, use an array of pointers (not an array of structs). The library and the application are compiled with `-Wframe-larger-than=1048576`, and the warning gate of CI fails on it: that catches one `rtcm_t`, `has_t` or `clas_corr_t` as a local variable, but not an `osb_t`, not a static array, and nothing in the unit tests.

### 7.2 LAPACK vs embedded LU solver

MRTKLIB links system LAPACK when found; upstream MADOCALIB (and the MADOCA test references) use the embedded LU solver. Expect up to ~1.6 cm (pppar) / ~3.8 cm (pppar_ion) differences in PPP-AR vs upstream across backends, from fix decisions flipping at marginal epochs. The parity tolerances are sized for that and are the same in every build; the `*_abs_check` tests gate accuracy (#302). **Never change these tolerances without explicit sign-off.**

### 7.3 `pppiono_t` design

MRTKLIB uses a heap-allocated pointer: `nav->pppiono = calloc(...)`. Upstream embeds the struct as `nav.pppiono`. All MRTKLIB access uses `->`, not `.`.

Its 256 L6D regions are pointers as well (`re[rid]`, NULL until that region is decoded, ~0.49 MiB each; #331). Store a region with `pppiono_set_region()` and release the struct with `pppiono_free()`: a plain `free()` leaks the regions.

### 7.4 Multi-channel support

- **CLAS L6D:** Both post-processing and real-time support dual-channel (`CLAS_CH_NUM=2`). In rtkrcv, stream 1 (base slot) = ch2, stream 2 = ch1.
- **MADOCA L6E:** Post-processing supports multi-L6E via `SSR_CH_NUM=2`. Real-time is single-stream.

### 7.5 Known pitfalls

The repeatable pitfall patterns are catalogued in [`docs/dev/pitfalls-public.md`](docs/dev/pitfalls-public.md). Topics covered:

- Build & toolchain (global `-ansi` flag, `BLA_SIZEOF_INTEGER` hint vs. guarantee, `trace()` output destinations)
- Memory & allocation (`MAXSAT` vs `MAXOBS`, `glorbit()` non-convergence, satellite number 0 as an index, `antmodel()` output width)
- GNSS algorithm pitfalls (frequency slot hardcoding, `nav->eph[]` direct indexing, GAL F/NAV slot, MSM signal-ID tables, MSM encoder semantics, CLAS `nf=2`, per-channel CLAS state, sibling copies across engines, Joseph-form covariance update)
- Platform & runtime (macOS `cu.*` serial, diagnosing stuck daemons, which decoder owns `nav->ssr_ch[0]`)
- CSSR / IS-QZSS-L6 subtype reference

Read that file when touching any of these areas, and consult it before commit when running `/review`. The maintainer keeps a longer internal investigation log; the public catalog distils the reusable rules.

### 7.6 BLAS/LAPACK LP64 ABI

MRTKLIB requires an **LP64** BLAS/LAPACK provider (32-bit integer interface). On CMake ≥ 3.22, `CMakeLists.txt` sets `BLA_SIZEOF_INTEGER=4` as a request to `FindBLAS.cmake` and rejects an explicit `=8` override with `FATAL_ERROR`.

This is a *hint*, not enforcement: `FindBLAS.cmake` uses `BLA_SIZEOF_INTEGER` to pick between library-name candidates (e.g. `openblas` vs `openblas64`), but does not verify the resolved library's ABI. On platforms where the ILP64 build is shipped under the LP64 filename (NixOS being one), an ILP64 library can still be linked silently. Crashes in `utest_t_matrix` or any LAPACK call are the canonical symptom; the remediation is to pass an explicit LP64 provider via `CMAKE_PREFIX_PATH` or `BLAS_LIBRARIES`.

Documentation and code comments should use *requests* / *hint* wording rather than *enforces* / *forces*.

### 7.7 Antenna PCV array width: `NFREQPCV`, not `NFREQ`

`antmodel()` and `antmodel_s()` write `NFREQPCV` (12) elements into `dant`, whatever `NFREQ` is (5 in the CMake build, 3 by header default). Size the output buffer `NFREQPCV`; a `dant[NFREQ]` buffer overflows by `NFREQPCV − NFREQ` doubles (7 in the CMake build). Details and the reason the loop bound stays: [`docs/dev/pitfalls-public.md`](docs/dev/pitfalls-public.md) P-15.

---

## 8. Git Conventions

### Branch naming

```
feat/<short-description>      # New feature
fix/<short-description>       # Bug fix
test/<short-description>      # Test additions/changes
refactor/<short-description>  # Non-functional cleanup
docs/<short-description>      # Documentation only
sync/<library>-<date>         # Upstream sync
```

### Commit messages (Conventional Commits)

```
feat(ppp): add triple-frequency ambiguity resolution
fix(clas): correct channel assignment in dual-stream mode
test(madoca): add PPP-AR accuracy regression for <data>
refactor(rtcm): replace raw array with std::vector in msg buffer
docs(api): add doxygen for mrtk_ppppos()
```

### Pull requests and issues

- Pull requests target `develop`. An issue stays open until the release that ships it reaches `main`: GitHub acts on `Closes #N` only on the default branch, so in a PR to `develop` it records intent and `Refs #N` marks a partial fix. Do not close the issue by hand before the release; the release PR closes it.
- Do not move a project-board item to Done by hand. The board closes the issue at once.
- Text on GitHub (PR and issue bodies, comments, release notes) is one line per paragraph. A hard wrap at 80 columns shows up as broken lines there.
- When a PR conflicts with `develop` in `CHANGELOG.md` only, keep both entries.

### Upstream sync policy

When MALIB / CLASLIB / MADOCALIB upstream updates are available:

1. Create branch `sync/<library>-<date>`.
2. Identify the changes file by file: [`docs/dev/upstream-map.md`](docs/dev/upstream-map.md) says which upstream file corresponds to which MRTKLIB file and which differences exist by design (`/upstream-diff`).
3. Classify each hunk: algorithm (needs sign-off) / bugfix (can cherry-pick) / formatting (ignore).
4. Cherry-pick only after explicit user approval for algorithm changes.
5. Run the full test suite. Document numerical deltas.

### Releases

1. Branch `release/vX.Y.Z` from `develop`. Bump `CMakeLists.txt` VERSION, add the CHANGELOG section and `docs/releases/release-notes-vX.Y.Z.md` (and its mkdocs nav entry), update the README Latest block and the §1 table above (add the new row and drop the oldest: the table holds three). Open a PR to `main` whose body has one `Closes #N` per line for every issue the release ships.
2. After the merge, put an annotated tag `vX.Y.Z` on the merge commit.
3. Create a **GitHub Release for every version, patch releases included** (since v0.7.17). Zenodo archives a version, with its own DOI, only when a GitHub Release is published; a bare tag does not count. The body is the release notes with absolute links (docs site / GitHub URLs; the `../` links of the notes break on the Release page). Earlier tag-only versions (v0.7.1–v0.7.16) are not back-filled.
4. Back-merge `chore/back-merge-vX.Y.Z` → `develop`, then close the release's issues and milestone.

---

## 9. Workflow Rules

### 9.1 Bug fix vs. design change

- **Bug fix** (behaviour clearly wrong, test failing): fix autonomously. Report what was found and what changed.
- **Design change** (new architecture, new algorithm, new API surface): write a plan and check in before implementing.
- When in doubt: it is a design change. Ask.

### 9.2 Planning artefacts

Three different planning surfaces, each with its own role:

| Surface | Role | Lifetime |
|---------|------|----------|
| **Plan mode** (`ExitPlanMode`) | Pre-implementation alignment with the user on the *approach* | This message |
| **Session task list** (when the session has one) | In-session progress tracking across multi-step work | This session |
| **Task tracker** (maintainer-local, under `tasks/`) | Cross-session task continuity, hand-off between sessions | Until the task ships |

For any task with 3+ steps or architectural impact:

1. If the approach is non-obvious, present it through Plan mode and wait for approval.
2. Track sub-steps in the session task list.
3. The maintainer-local task tracker is the canonical record of "what is still open" between sessions; keep it to that, and move what has shipped out of it.

### 9.3 Subagent strategy

The `Agent` tool has real costs: the subagent has no context from the current conversation (cold-start briefing required), its findings are lossy-compressed into a single return message, spawn latency is fixed, and it cannot ask the user a clarifying question mid-task. Use it selectively, not by default.

**Use a subagent when:**

- The work is long-running (full ctest, large build, multi-file research) and would block the main response
- The task is open-ended exploration that would consume significant context (e.g. "find every place X is referenced and classify each")
- Multiple independent investigations can run in parallel — issue them in a **single message with multiple `Agent` tool uses** so they execute concurrently
- The task matches a pre-configured specialised agent (algorithm safety review, test summarizer, upstream classifier)

**Do NOT use a subagent when:**

- The target file path or symbol is already known — use `Read` / `Grep` / `Glob` directly
- The briefing cost (writing a self-contained prompt) exceeds the context the subagent would save
- The task needs intermediate clarification back to the user
- A direct edit / single-file change is what's actually required

**Typical specialised shapes** (the project's agents are in `.claude/agents/`):

- Algorithm safety review for diffs under `src/pos/`, `src/clas/`, `src/madoca/`, `src/models/`
- Test suite runner for long ctest invocations (the run takes minutes; main context stays free)
- Upstream diff classifier for sync branches touching many files

One focused task per subagent — do not mix concerns. When you delegate, do not duplicate the same search yourself.

### 9.4 Self-improvement loop

After any user correction:

1. Update the maintainer-local lessons log (under `tasks/`) immediately.
2. Check whether the same pattern appears in the current working files.
3. If the pattern is high-impact and generalisable, propose promotion to [`docs/dev/pitfalls-public.md`](docs/dev/pitfalls-public.md) per the local visibility policy. If it would belong in everyone's session, propose adding it to §7 of this file.

### 9.5 Definition of Done

A task is done when:

- [ ] All tests pass (the full suite, run as in §6)
- [ ] No test tolerances were silently changed
- [ ] Doxygen docstrings exist for new / modified public functions
- [ ] Maintainer task tracker reflects completion
- [ ] Commit message follows Conventional Commits
- [ ] No unrelated changes are bundled into the commit

For a change that touches documentation only, the first item is replaced by: the formatters pass on what changed, the docs site builds (`zensical build --clean`, as CI runs it), and every `CLAUDE.md §N` reference under `docs/` and in `CONTRIBUTING.md` still points at the right section.

---

## 10. Tooling

### Slash commands and skills

`.claude/` holds the project's Claude Code harness, and it is committed so that every checkout, worktree and cloud session gets the same one:

- `.claude/skills/` — slash commands. A skill says what to do and why, and fixes the output format.
- `.claude/agents/` — subagents with one job each (§9.3): `algorithm-safety`, `test-summarizer`, `upstream-classifier`. They read and report; none of them edits.
- `.claude/hooks/` — checks that run before a tool call. `guard_bash.py` refuses a ctest outside `scripts/tools/run_exclusive.sh`, `--no-verify`, a push to `main`, a pull-request merge, the destructive git operations of §3 and the `gh` commands an edit does not take back (a release created, edited or given a file, an issue or pull request closed, a project item edited), and says why. Where a checkout has a local list of terms that stay out of public text (`.claude/private-terms.local`, ignored by git), it also stops a commit, a push or a `gh` command whose text matches one, or whose text it cannot read in full. Prefixing a command with `MRTK_GUARD_ASK=1` turns the refusal into a question to the user, for a false positive, for uncommitted work the user agrees to discard, or for a `gh` command the user has agreed to. These stay refused: the operations that rewrite history or delete untracked files, deleting a release, deleting or replacing one of its files, and setting the label `gate-change`.
- `.claude/settings.json` — the hook wiring and the permission rules everyone shares. Personal rules go to `.claude/settings.local.json`, which is not committed.

These files follow the same rule as the rest of the repository: nothing in them refers to maintainer-local notes. A rule they cite is a P-number of [`docs/dev/pitfalls-public.md`](docs/dev/pitfalls-public.md) or a section of this file.

| Skill | What it does |
|-------|--------------|
| `/test` | Build and run the full suite under the host lock, report failures |
| `/review` | Review the staged diff: the `algorithm-safety` agent, then the checks that are not about math |
| `/upstream-diff <library>` | Compare with an upstream library and classify the differences ([`docs/dev/upstream-map.md`](docs/dev/upstream-map.md)) |
| `/docgen <file>` | Doxygen comments for undocumented public functions |
| `/pre-pr` | Self-review of a finished branch: the checks reviewers have had to ask for afterwards |
| `/pr-open` | Draft a pull request to `develop` (title, body, labels, milestone), show it, create it after approval |
| `/review-reply <url>` | Read every review thread, judge and fix the findings, draft the replies; commit, push and post after approval |
| `/post-merge <N>` | After the maintainer merged: update `develop`, list what can be removed, bring the tracker up to date |
| `/milestone-status [version]` | Where a version stands: left to do, done and waiting for the release, open pull requests, CHANGELOG entries missing |
| `/handoff` | A document from which another session or host can continue the work |
| `/release <version>` | The four stages of §8 with the checks around them |
| `/byte-compare [base]` | Outputs byte-identical to a base revision on the deterministic build: the evidence for "no positioning change" |

`/pr-open`, `/review-reply`, `/post-merge`, `/handoff` and `/release` act on GitHub, on branches or on local notes, so they run only when the user types them, and each shows its draft before it posts, pushes or removes anything.

### Tool discipline

- Prefer dedicated tools over `Bash` when one fits: `Read` for files, `Edit` / `Write` for modifications, `Grep` / `Glob` for search.
- Issue independent tool calls in parallel — sequence them only when the next call depends on the previous result.
- Brief status updates at key moments (start of work, on finding, on direction change, on blocker). Keep the main response short; the diff and the test result speak for themselves.
- Reply in the language the user writes in. What lands on GitHub (commit messages, PRs, issues, comments, release notes) is English.
