---
name: byte-compare
description: "Check that a change leaves the positioning outputs byte-identical to a base revision, on the deterministic build. Use for a refactoring or structural change that claims 'no positioning change', or to find which outputs a change moves."
argument-hint: "[base ref, default origin/develop]"
---

Compare the outputs of the test suite between this tree and the base `$ARGUMENTS`, byte for byte. This is the evidence behind "no positioning change": a passing test suite is not, because the tests compare with tolerances.

## Why the deterministic build

The default build links the platform BLAS, whose threaded reductions are not reproducible from run to run: two runs of the same code can differ in the last digits, and ambiguity decisions at a margin can flip. Configure both sides with `-DMRTK_DETERMINISTIC_BLAS=ON` (it needs OpenBLAS and pins it to one thread; see `docs/dev/pitfalls-public.md`, "Reproducible numerics"). Without it, a difference proves nothing, and neither does a match on one run.

The real-time replays pace against the wall clock and are not reproducible on any build: leave them out (`-LE realtime`). Say so in the report; a change in the real-time path needs its own evidence.

## How

1. Base tree: `git fetch origin` first when the base is a remote branch, so that it is the current one, and name the base commit in the report. Then a worktree at the base ref (`git worktree add <dir> <ref>`, then `scripts/tools/setup_worktree.sh`). Reuse one that is already at that commit.
2. Configure each tree into its own build directory with the deterministic option, the same build type and the same Python on both sides, and build.
3. Run the post-processing tests on each side, one after the other, through the host lock, without the cleanup tests, so that what the runs wrote is still there afterwards:
   `scripts/tools/run_exclusive.sh ctest --test-dir <build dir> -LE realtime -E '_cleanup$' --output-on-failure -j16`
   Both runs must pass before the outputs mean anything. (`-FC .` alone is not enough here: it stops ctest from adding cleanup tests to a filtered run, but in a full run they are selected like any other test.)
4. Compare every file the test runs wrote into the two build directories, byte for byte: solutions, status files, converted RINEX, traces. Take the files changed since the run started, and leave out the build's own products (objects, binaries, `CMakeFiles/`, `Testing/`). Files that exist on one side only are a finding, not noise.
5. For each file that differs, find the first differing line and what it is: an epoch's position, a fix flag, a header with a path, a version or a date. Paths of the two trees, creation times and elapsed times differ by design; say which lines were ignored and why.
6. A difference that is not of that kind may still be run-to-run noise (a trace line that prints an unset variable, for one). Do not guess: run the base a second time and compare base with base. Only what also changes there is noise; report it as such, with the line, because it is usually a defect of its own. Everything else is a difference between the revisions.

Remove a worktree made for this only after asking.

## Report

```
BYTE-COMPARE: <IDENTICAL | DIFFERENT>
Head <short sha> vs base <ref> <short sha>, deterministic build (<BLAS library>), <N> tests each, realtime excluded

Compared: <n> output files, <i> identical, <d> different, <o> on one side only
Different:
- <file>: first difference at line <L> (<epoch>): <base value> → <head value>; <k> lines differ
Ignored by design: <e.g. tree path and creation time in the headers of <files>>
Run-to-run noise (also differs base vs base): <file: line, or "none">
Not covered: real-time replays (<n> tests); <anything else>
```

`IDENTICAL` only when every compared file matches and none is missing. Do not explain a difference away: report it, and what would settle whether it is intended.
