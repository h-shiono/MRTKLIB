---
name: test
description: Build MRTKLIB and run the full test suite under the host lock, then report pass / fail counts and the failing tests. Use before calling a code change done, or when the user asks for a test run.
---

Build and run the full MRTKLIB test suite, and report the result in the fixed format below.

## What to run

1. Build: `cmake --build build`. If the build fails, stop and report the last 30 lines of the compiler output.
2. Test: `scripts/tools/run_exclusive.sh ctest --test-dir build --output-on-failure -j16`.

The wrapper is not optional. Only one test or benchmark run may be active on a host: the real-time replays use host-wide console ports and pace against the wall clock, and the fixtures extract and delete files under `tests/data/`. Two runs at once fail in ways that look like regressions. The wrapper waits when another run holds the lock and says who holds it; let it wait, do not work around it. `scripts/tools/run_exclusive.sh --status` shows the holder.

`-j16` is the value measured on an 8-core machine (about 8 minutes; the real-time replays set the floor). The measurements behind it are in `CONTRIBUTING.md`, "Build and test locally". On another host, do not raise it without measuring.

The suite takes more than six minutes, and the wrapper may wait for another run before it starts. A shell call with the default two-minute limit is cut off mid-run, which leaves a half-run suite and no result. Check `scripts/tools/run_exclusive.sh --status` first; then start the run in the background and wait for it to finish, or, when the lock is free, with the longest timeout the shell tool allows (600000 ms). When the main conversation should stay free, hand the run to the `test-summarizer` agent.

## What to check

- Counts: passed, failed, not run.
- The total against `ctest --test-dir build -N`. A lower total than the last known run means a test was dropped or disabled: say so.
- For each failure: the test name, the last 20 lines of its output, and whether the failing line is a tolerance or gate (a numerical change upstream of the test) or something else (missing data, timeout, crash).
- Whether the failures share one cause (same fixture, same engine, same data set).
- A real-time replay (label `realtime`) that fails alone, with fewer epochs than expected, is often host load. Say that it may be load, name what else was running, and do not call it a regression or a flake without a rerun on a quiet host.

Do not change a tolerance, skip a test, or propose a fix unless the user asks. One run, one report.

## Report format

```
TEST RUN: <date> <branch> <short sha>
Total: <passed> passed / <failed> failed / <not run> not run (of <N>), <seconds> s

FAILED:
1. <test name>
   Kind: <gate | timeout | data | crash | build>
   Output:
     <last lines>
   Likely cause: <one sentence>

COMMON CAUSE: <one line, or "none">
```

When everything passes, the report is the first two lines and `All tests pass.`
