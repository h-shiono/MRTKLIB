# Contributing to MRTKLIB

Thanks for your interest in MRTKLIB. This document explains how to report
issues, propose changes, and get a pull request merged.

If you are just looking for how to *use* MRTKLIB, start with [README.md](README.md)
and the [documentation site](https://h-shiono.github.io/MRTKLIB/).

---

## What contributions fit this project

MRTKLIB is a GNSS positioning library focused on QZSS augmentation services
(MADOCA-PPP, CLAS PPP-RTK, VRS-RTK) and the surrounding real-time and
post-processing workflows. We welcome contributions that:

- Fix bugs in positioning engines, decoders, streams, or build tooling
- Improve the TOML configuration UX or CLI ergonomics
- Add or strengthen test coverage, especially regression datasets
- Improve documentation (Doxygen, MkDocs, examples, error messages)
- Back-port well-understood algorithm improvements from upstream RTKLIB
  forks (e.g. demo5, MALIB, MADOCALIB, CLASLIB)

Contributions that materially change the mathematics of positioning
algorithms are welcome but require regression evidence — see
[Positioning-regression guard](#positioning-regression-guard) below.

The observation simulator `mrtk sim` gets no further builtin error models: a new error is given to it as an external input ([Simulation Input §1.5](docs/reference/sim-input.md#15-components-and-builtin-models)).

---

## Reporting issues

Open a new issue at
<https://github.com/h-shiono/MRTKLIB/issues/new/choose>. Five templates are
available; pick the one that matches your situation:

| Template | Use when |
|----------|----------|
| **Bug report** | Build failure, crash, or incorrect behavior unrelated to positioning accuracy |
| **Positioning accuracy / Fix-rate issue** | Solution is wrong or degraded (Fix rate, accuracy, convergence time) |
| **Feature request** | New feature, enhancement, or refactor proposal |
| **Documentation issue** | Errors, omissions, or confusing wording in the docs |
| **Question / usage help** | How to use MRTKLIB or interpret results |

### What makes a good positioning-issue report

Positioning problems are hard to diagnose without concrete data. The
template will ask for:

- **Mode**: SPP / RTK / PPP / PPP-AR / PPP-RTK / VRS-RTK
- **Correction source**: CLAS (L6D), MADOCA (L6E), MADOCA-PPP, or none
- **Constellations enabled**: e.g. GPS + Galileo + QZSS
- **Dataset**: observation/correction files, duration, date, location, and
  whether the data can be shared
- **Observed vs. expected**: Fix rate, horizontal/vertical accuracy,
  time-to-first-fix, longest continuous Fix
- **Baseline for regression**: if this is a regression, which commit or
  version produced the expected result
- **Exact command line** you ran

Screenshots of ENU plots or scatter plots help a lot. Attach logs as files
rather than pasting huge outputs inline.

### Security vulnerabilities

Please do **not** open public issues for security vulnerabilities. See
[SECURITY.md](SECURITY.md) for the private disclosure channel.

---

## Before you open a pull request

### 1. Discuss first for non-trivial changes

If you plan to change positioning mathematics, rename public APIs, or
restructure directories, please open an issue first and get rough alignment
before writing code. For small bug fixes and documentation improvements,
feel free to go straight to a PR.

### 2. Fork and branch

Fork the repository on GitHub. On your first fork-based contribution, add
this repository as an `upstream` remote so you can stay in sync with the
canonical `develop` branch (rather than the copy on your fork):

```bash
git remote add upstream https://github.com/h-shiono/MRTKLIB.git
```

Then create a topic branch off the upstream `develop`:

```bash
git fetch upstream
git checkout -B develop upstream/develop
git checkout -b feat/short-descriptive-name
```

Branch naming conventions used in this repo:

| Prefix | Use for |
|--------|---------|
| `feat/` | New features or enhancements |
| `fix/` | Bug fixes |
| `refactor/` | Internal code changes with no behavior change |
| `docs/` | Documentation-only changes |
| `ci/` | CI / build / tooling changes |
| `test/` | Test-only additions or fixes |

### 3. Build and test locally

The native build requires zlib (`zlib1g-dev` on Debian/Ubuntu, `zlib-devel` on Fedora/RHEL; on macOS the SDK provides it). The WebAssembly build uses Emscripten's zlib port and does not need the host library.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && ctest --output-on-failure -j16   # measured on 8 cores; adjust for your host
```

All tests must pass before you open a PR. If your change makes a test
fail intentionally, update the test in the same commit and explain why in
the commit message. When you add a check or change a tolerance, size it by
[`docs/dev/test-gates.md`](docs/dev/test-gates.md).

Only one test run should be active on a machine at a time: the real-time
replay tests share console ports and are sensitive to CPU load, and the
fixtures extract and delete data under `tests/data/`. If you work in more
than one checkout or terminal, start the run through the lock wrapper, which
waits for a run already in progress:

```bash
scripts/tools/run_exclusive.sh ctest --test-dir build --output-on-failure -j16
```

The real-time replay tests (label `realtime`) run concurrently, each with its own console port (52003–52027, host-wide) and working directory, and pace against the wall clock. On an oversubscribed host they drop epochs and fail without a defect: measured on an 8-core Mac, `-j16` passes and `-j24` makes `rtkrcv_rt` drop epochs. Size `-j` for another host by measurement, not by rule. Load from outside the run counts as well: eight busy cores next to a single replay move a marginal ambiguity decision (`rtkrcv_rt_clas_sf1gap` fixes again about 150 s later after 16:40:49; its gate is not affected). The same applies to a benchmark run (`scripts/benchmark/run_benchmark.py`): start it through the wrapper, not next to a test run.

A new `git worktree` has no Python environment for the test scripts.
`scripts/tools/setup_worktree.sh` creates it, configures `build/` with it and
checks the pinned formatter versions.

#### Tests of the simulator

The tests of `mrtk sim` are in `tests/cmake/sim_tests.cmake` and have the label `sim`: `ctest -L sim` runs them alone, `ctest -LE sim` everything else. `-DMRTK_BUILD_SIM=OFF` leaves the simulator and its tests out of the build. No other test may need the simulator (CI job `test-no-sim`).

#### Sanitizer and coverage builds

CI also builds with AddressSanitizer + UndefinedBehaviorSanitizer and runs
every test there (`.github/workflows/sanitizers.yaml`), as six parallel
shards of one job: the label groups `-L vrs -LE realtime`, `-LE "vrs|realtime"`
and `-L realtime`, each cut in two by a test-name regex (`-R` / `-E`, the
`SPLIT_*` variables of the workflow). Any sanitizer report fails its shard. A test and the checks that read its
output must carry the same `vrs` / `realtime` labels, or the check runs in a
shard without its input. To reproduce a report locally:

```bash
cmake --preset asan -DCMAKE_DISABLE_FIND_PACKAGE_LAPACK=TRUE
cmake --build build-asan -j
cd build-asan && ctest --output-on-failure -j8 -LE realtime
```

In the real-time shard (`-L realtime`) only the sanitizer reports count: the
replays pace against the wall clock, so their epoch and fix gates are not
valid on a loaded runner under the sanitizers.
Run them with `ASAN_OPTIONS=handle_segv=2:log_path=<dir>/asan` (and
`UBSAN_OPTIONS=log_path=<dir>/ubsan`): `mrtk run` installs its own SIGSEGV
handler, which would otherwise replace the sanitizer's, and its exit status
does not reach CTest, so the report files are the result.

The `coverage` preset (`build-coverage/`) is the gcov build that the
coverage job measures on `develop`. Both presets multiply every test
`TIMEOUT` (`MRTK_TEST_TIMEOUT_SCALE`), since instrumented runs are slower.
The coverage job leaves the real-time replays out.

#### Test datasets

Large regression datasets are not part of this repository. They are release
assets of [h-shiono/mrtklib-data](https://github.com/h-shiono/mrtklib-data),
pinned by SHA256 in `tests/data/datasets.cmake`, and the ctest fixtures fetch
them on first use (network needed once). They are cached in
`~/.cache/mrtklib-data` (or `$XDG_CACHE_HOME/mrtklib-data`; override with
`-DMRTK_TEST_DATA_CACHE=<dir>`), shared by all build directories.

```bash
cmake --build build --target fetch-test-data   # optional: fetch everything now
```

Offline: download the `<name-vN>.tar.gz` assets listed in
`tests/data/datasets.cmake` elsewhere and configure with
`-DMRTK_TEST_DATA_DIR=<dir>`.

Adding or changing a dataset:

- Do not commit files of 1 MB or more under `tests/`. Small fixtures (unit
  tests) stay in the repository. CI refuses a pull request whose commits bring
  a file of that size anywhere into the repository, also when a later commit
  of the same pull request deletes it (`repo-checks`,
  `scripts/tools/check_blob_size.py`).
- Build the asset with `scripts/tests/make_dataset_asset.py <name-vN> <outdir>
  <files...>`; it is reproducible and prints the `datasets.cmake` line.
- Attach the files to your PR or link them; the maintainer publishes the
  release. Releases are immutable: a changed dataset is a new `<name-vN+1>`,
  never a replaced asset.
- Document the provenance (source capture, time window, processing) next to
  the consuming tests.

#### Editor setup (optional, VS Code)

The repo ships a shared VS Code workspace config so the project formatters
work out of the box:

- `.vscode/extensions.json` recommends the extensions this project uses
  (`clangd`, `ruff`, `even-better-toml`). VS Code prompts to install them
  on first open.
- `.vscode/settings.json` wires those extensions to the project standards
  (clangd for C, `compile_commands.json` from `build/`, format-on-save).

The committed settings deliberately contain **no machine-specific paths**.
clangd is auto-detected from your `PATH`. If your `clangd` is not on `PATH`
(for example macOS Homebrew installs `llvm` keg-only), set `clangd.path` in
your personal **User** settings — not in the workspace file — so it stays
out of version control:

```jsonc
// User settings.json — add this key to your existing settings object
{
  "clangd.path": "/opt/homebrew/opt/llvm/bin/clangd"
}
```

User settings take effect because the workspace file leaves `clangd.path`
unset (precedence: Workspace > User > Default).

### 4. Follow the coding standards

Project-wide rules are in [CLAUDE.md §5](CLAUDE.md) (coding standards) and §3 (hard rules). The headline items:

- **No drive-by math changes.** Do not alter GNSS algorithms, matrix
  operations, or physical constants as part of unrelated work. Isolate
  algorithm changes to their own commits with regression evidence.
- **Doxygen on public functions**:

  ```c
  /**
   * @brief Short description of the function.
   * @param[in]  param_name Description of input parameter.
   * @param[out] param_name Description of output parameter.
   * @return Return value description.
   */
  ```

- **Formatters are the source of truth for style.** Run them on your
  changes before committing. The project pins exact tool versions so the
  output is reproducible across machines and CI:

  | Language | Tool | Version | Config | Fix command |
  |----------|------|---------|--------|-------------|
  | C / C++ | `clang-format` | 21.1.6 | `.clang-format` (Google / 4-space / 120-col) | `clang-format -i <files>` |
  | TOML | `taplo` | 0.10.0 | `taplo.toml` | `taplo fmt` |
  | Python | `ruff format` | 0.15.2 | `ruff.toml` | `ruff format` |

  Vendored / upstream-derived code is excluded from `clang-format` via
  `.clang-format-ignore` (`src/core/tomlc99`, `util/`) — do not reformat it.
  `ruff check` (lint) is **not** part of the formatting gate and is tracked
  separately.

  CI enforces all three checks via the `Formatter Check` workflow
  (`.github/workflows/format.yaml`, build-free): a PR that is not
  formatter-clean fails. The workflow uses the pinned versions above and the
  same `.clang-format-ignore` exclude, so a local `clang-format`/`taplo fmt
  --check`/`ruff format --check` matches CI exactly.
- **`extern "C"`** compatibility on headers that are still consumed by
  legacy C files.
- **`const`-correctness** on pointer parameters that are not written to.
- Modern C++ idioms (`std::vector`, smart pointers) are welcome in new
  code, but keep the public C API stable.

### 5. Commit messages

Use conventional-style prefixes matching the branch taxonomy:

```
feat(rtkrcv): add dual-stream L6D routing by PRN
fix(clas): guard trop bank against stale entries past age threshold
refactor(toml): extract signal-list parsing into helper
docs(readme): document the cssr2rtcm3 release status
ci(github): pin label-sync action to a commit SHA
test(ppp-rtk): add regression for Galileo E1C/E5Q signal fallback
```

Keep the subject line under ~72 characters. Use the body to explain *why*
the change is needed, especially for algorithm changes or subtle bug fixes.

---

## Working with Claude Code

Nothing in this section applies if you do not use [Claude Code](https://claude.com/claude-code): `.claude/` is then a directory of text files, and `ctest` works as before.

The repository carries a shared Claude Code configuration under `.claude/`: `settings.json` (permission rules and one hook), `hooks/guard_bash.py`, agents and skills. `CLAUDE.md` section 10 describes them. Everything else under `.claude/` is ignored by git.

- **Before you pull, move your own files out of the way.** Until v0.7.20 the whole of `.claude/` was ignored, so you may keep a `settings.json`, agents or commands of your own there. Git treats ignored files as expendable: when a pull brings a tracked file to the same path, yours is overwritten without a warning. Copy them elsewhere first, then put personal rules into `.claude/settings.local.json`, which stays ignored, or into your user-level `~/.claude/`.
- **What the shared hook does in a session.** It refuses a `ctest` that does not go through `scripts/tools/run_exclusive.sh` (listing with `ctest -N` passes), `--no-verify` and `--no-gpg-sign`, a push to `main`, and a pull-request merge (`gh pr merge`, or the merge endpoints through `gh api`), and says why. Prefixing a command with `MRTK_GUARD_ASK=1` turns the refusal into a question to you. It also refuses the git commands that destroy work. Those that throw away uncommitted work (`git checkout -- <path>`, `git restore`, `git stash drop`, `git worktree remove`, `--force` on `checkout` or `switch`) become a question to you with the same prefix. Those that rewrite history or delete untracked files (`reset --hard`, a forced push, `branch -D`, `filter-branch`, `update-ref -d`, `clean --force`) are refused, also where the permission rules of `settings.json` cannot match them (`git -C <dir> ...`, the body of a loop, `sh -c '...'`): run them yourself. On GitHub it stops what an edit does not take back. Creating or editing a release or adding a file to it, closing an issue or a pull request, deleting an issue, and editing, archiving or deleting a project item (`gh release create`, `gh issue close`, `gh project item-edit`, or the same through `gh api`) become a question to you with the prefix. Deleting a release, deleting or replacing one of its files (`gh release delete`, `delete-asset`, `upload --clobber`) and setting the label `gate-change` are refused: run them yourself. If you keep a list of terms that must not appear in public text in `.claude/private-terms.local` (one regular expression a line, case ignored, `#` for a comment; the file is ignored by git, and a worktree uses the one of the main checkout), the hook searches for them in what a commit, a push or a `gh` command would publish: the message, the added lines, new files, the names that are pushed, the body and the files it is read from. A match becomes a question to you with the prefix, and so does what it cannot read: a list with an error, text from a pipe or from `$(...)`, a variable whose value is not on the line, a file that another command of the same line writes. Without the file nothing happens. The hook reads the text of the command, so it does not see what a script, an alias or `eval` runs, nor a `gh api` request whose body is in a file, and it can stop a command that only names one of these (`echo git reset --hard`); its header says how far it reads. A change to the hook comes with rows in its self-test (`python3 .claude/hooks/guard_bash.py --selftest`), which the `format` job of CI runs. `settings.json` also keeps Claude from reading a `.env` file at the repository root. The hook needs `python3` on `PATH`.
- **Containers and cloud sessions.** A fresh Linux machine has neither the Python environment of the test scripts nor the pinned formatters. `scripts/tools/setup_worktree.sh --install` sets up both, with or without `uv`; run it from the repository root. For Claude Code on the web, put that line into the environment's setup script. The formatters land in `~/.local/bin`, which must be on `PATH`.

## Pull request process

### 1. Open the PR against `develop`

`main` is the released branch; all feature work integrates via `develop`
first. PRs against `main` are reserved for release promotions. The base
branch for contributor PRs is **always `develop`** unless a maintainer
directs otherwise.

### 2. Fill in the PR template

The [pull request template](.github/PULL_REQUEST_TEMPLATE.md) asks for a
summary, linked issues, the type of change, and a slot for `ctest` output.
Please fill it in — incomplete PR bodies slow down review.

### 3. Positioning-regression guard

If your change touches the positioning pipeline (any file under
`src/pos/`, `src/clas/`, `src/madoca/`, `src/rtcm/`, `src/stream/`, or
signal/observation handling) you must either:

- Check the **"Not applicable"** box in the PR template and justify why, or
- Run the relevant reference dataset and state the observed Fix rate and
  accuracy in the PR body, comparing against `develop` before your change.

The PPC benchmark command is documented in the project's backlog notes;
the 62-test CTest suite exercises PPP / PPP-AR / PPP-RTK / VRS-RTK / SPP /
RTK / CLAS / MADOCA paths on canonical inputs. A green CTest run is
necessary but not always sufficient — be explicit about what you verified.

A pull request that changes an existing test (its command, a tolerance, a lowest fix rate, an expected output) states the old value, the new value and the measured one. The `repo-checks` job lists such changes in its summary and fails until a maintainer sets the label `gate-change`; do not set the label yourself. How gates are sized is in [`docs/dev/test-gates.md`](docs/dev/test-gates.md).

### 4. Respond to review

Reviews are primarily GitHub-based. Address review comments by adding
**new commits** to the PR rather than force-pushing over the history;
maintainers squash on merge so the branch's granular history is not
preserved regardless. Force-push only when a maintainer asks you to rebase.

Every pull request also gets an automated review from Greptile, an AI reviewer, and maintainers may ask other AI reviewers as well. Treat their findings as you would a maintainer's:

- **Reply to every thread.** Say what you changed, with the commit, or why the finding does not apply, and leave the thread open: maintainers resolve threads. A fix pushed without a reply leaves the maintainer to work out which findings are still open.
- **A finding is a suggestion, not an order.** When it would add code the change does not need, such as handling for input no real file contains, decline it in the thread with your reason instead of coding around it. The [coding standards](#4-follow-the-coding-standards) still apply.
- **Maintainer review starts once every automated thread has a reply.**

### 5. Merge path

Merge to `develop` happens once the PR has:

- A green CI run (build + docs workflows; label-sync only runs on `main`)
- Passing `ctest`
- At least one maintainer approval
- Positioning-regression evidence if applicable

Promotion from `develop` to `main` is a separate PR created by a
maintainer when a release is cut. See the
[intake-workflow memory](.github/workflows/) for the two-stage model in
detail.

---

## Labels

Labels are managed declaratively in [`.github/labels.yml`](.github/labels.yml)
and synced to GitHub by a workflow on push to `main`. Do **not** create or
edit labels through the GitHub UI — the sync action is additive, so edits
you make by hand get clobbered on the next run.

The label scheme uses six orthogonal axes. Issues and PRs typically carry
one label from each relevant axis.

| Axis | Values | Prefix? |
|------|--------|---------|
| Type | `bug`, `enhancement`, `documentation`, `question`, `refactor`, `regression`, `performance` | no (retained GitHub defaults + gap-fillers) |
| Module | `module:ppp`, `module:rtk`, `module:rtkrcv`, `module:rnx2rtkp`, `module:clas`, `module:madoca`, `module:toml-config`, `module:build` | `module:` |
| Mode | `mode:realtime`, `mode:post-processing` | `mode:` |
| GNSS | `gnss:gps`, `gnss:galileo`, `gnss:qzss`, `gnss:glonass`, `gnss:beidou` | `gnss:` |
| Priority | `priority:high`, `priority:medium`, `priority:low` | `priority:` |
| Status | `status:needs-triage`, `status:confirmed`, `status:blocked`, `status:waiting-for-info` | `status:` |

One label is outside the axes: `gate-change` is a sign-off that a maintainer sets on a pull request and that CI reads ([Positioning-regression guard](#3-positioning-regression-guard)).

To propose a new label, open a PR that edits `labels.yml` and explain the
rationale in the PR body.

---

## Licensing of contributions

MRTKLIB is distributed under the [BSD 2-Clause License](LICENSE). By
submitting a pull request, you agree that your contribution may be
distributed under the same license (the "inbound = outbound" convention).
No separate Contributor License Agreement is required.

If your change adds code derived from another project, please make sure
that project's license is compatible with BSD 2-Clause, preserve the
original copyright notice, and note the provenance in the commit message.

---

## Code of Conduct

Please be civil and constructive in all project spaces. See
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for the full expectations and the
reporting process.

---

## Getting help

- General usage questions: open an issue with the "Question / usage help" template.
- Bug reports and feature requests: use the other templates above.
- Security issues: follow [SECURITY.md](SECURITY.md).
- Documentation: <https://h-shiono.github.io/MRTKLIB/>
