# Test gates: how to size a threshold

A check passes or fails on its gates: a tolerance, a lowest fix rate, a count. This page says which quantity to gate and how to choose its value when a check is added or changed. How the comparison scripts compute their figures is in [Test Accuracy Methodology](../reference/test-accuracy-methodology.md).

The gate value and the measured value of every check, as they were when these rules were written, are in [a comment of #671](https://github.com/h-shiono/MRTKLIB/issues/671#issuecomment-7451737481). That listing is not kept up to date. For one check, `ctest --test-dir build -R <name> -V` prints both.

## Gate the values, not the number of lines

A line count says that the program ran and wrote something. It does not say what it wrote. `mrtk bias` differs from its reference by up to 5.6 ns behind a gate on the number of bias lines (#718), and a real-time replay that never fixed an ambiguity passed against a reference with 79 % of its epochs fixed (#656).

- Compare the output values with a reference or with a truth position, within a tolerance.
- Gate the amount of output separately, as a lower bound, and count epochs: an NMEA file has about ten lines per epoch, so a line count compared with an epoch count passes on a tenth of the run.

A replay that only shows that a new input format reaches the engine can gate its epoch count alone (`rtkrcv_lg290p_*`). Its comment says that this is all it tests.

## Gate the epochs that are missing

The figures of a check cover the epochs that are there. The RMS of a reference comparison is taken over the epochs both files have, and the percentiles of an absolute check over the epochs of the output. An output cut to its first 10 % passes both.

- `compare_pos.py` and `compare_nmea.py` fail when more than 1 % of the reference epochs are missing from the output. Keep that default. `--max-missing N` is for a case with a measured reason, written next to it.
- Both take the fix rate over the reference epochs, so an epoch without a solution counts as not fixed.
- `compare_pos_abs.py` and `compare_nmea_abs.py` have no reference timeline. Give them `--min-epochs`, at 95 % of the measured count (90 % for a real-time replay), unless another check of the same output file already gates the epochs.

## Accuracy: percentiles against a truth position

For accuracy, gate the 68th and the 95th percentile of the error against an independent truth position (IGS SINEX, GSI F5). One `--tolerance` applies to both, so it is sized on the 95th percentile.

The 3D RMS against another solution is the gate for parity with an upstream reference: same input, and one figure for "does the port give the same solution". Do not add it between a real-time replay and its post-processing twin. A replay that falls back to Single for 30 s moves that RMS from 2.7 cm to 16 cm, while its percentiles against the truth and its fix rate hardly move. `rtkrcv_rt_check` is the one check that still compares a replay with its twin this way.

Percentiles leave three things open. Close the ones that matter for the test:

- **Up to 5 % of the epochs can be anywhere.** Bound every epoch as well (`compare_nmea_abs.py --max-error`, `check_clas_l6gap.py --max-herr-any`, `check_handover.py --max-herr`). This bound is sized for the gross error it guards against and sits above the largest error of a valid epoch, Single included: 30 m in the CLAS replays, where Single epochs reach about 5 m and the defect was a solution at the Earth's centre (#717).
- **The solution status.** A float solution can pass a tolerance sized for a fixed one. A test of ambiguity resolution has `--min-fix-rate`.
- **The height**, when the check is horizontal: `compare_pos_abs.py --use-2d`, and `compare_nmea_abs.py` unless `--use-3d` is given.

A percentile that is below the precision of the truth position passes whatever the tolerance is, so a tolerance smaller than that precision gates nothing.

## Margin

A gate is the measured value plus the spread that is known and not a defect: run to run, and between matrix backends. Each part is measured, or named in the comment of the test.

**Measured value.** Measure on the final code of the change. If the code changes after the measurement, measure again.

**Run to run.** A threaded BLAS sums in an order that changes from run to run ([pitfalls](pitfalls-public.md) P-02), so two post-processing runs of one build can differ at a marginal ambiguity decision. A real-time replay paces against the wall clock, and its output depends on the load of the host: a few centimetres, and Fix or Float at some epochs. Size a replay's gates on several replays, and gate behaviour (epoch count, fix rate, recovery time, percentiles), not agreement epoch by epoch. Several identical replays do not show that the next one will be identical.

**Matrix backend.** CI builds with the internal LU solver (`-DCMAKE_DISABLE_FIND_PACKAGE_LAPACK=TRUE`); a developer machine links Accelerate, OpenBLAS or the system LAPACK. The results differ in the last bits, which flips fix decisions at marginal epochs. One flipped epoch of the MADOCA PPP-AR test moves the solution by 17 to 24 cm at that epoch. Measure the gated value with the internal LU solver and with at least one LAPACK, and size the gate on the worst. A gate has the same value in every build (#302).

A reference that is MRTKLIB's own output measures 0 on the machine that made it. Its tolerance is the backend spread alone, so measure on a second backend before choosing it.

Margins in use, so that a new gate matches its neighbours:

| Gate | Value |
|---|---|
| 3D RMS against the upstream reference, MADOCA PPP-AR | about 1.3 times the worst value across the backends, rounded up |
| 95th percentile against the truth, MADOCA PPP and PPP-AR | about 2 times the worst value across the backends, rounded up to the centimetre |
| 95th percentile against the truth, CLAS PPP-RTK and VRS-RTK | measured + about 4 cm of cross-platform headroom |
| Non-fixed epochs after a handover in post-processing, measured 0 | 10 epochs |
| Epoch count | 95 % of the measured count, 90 % for a real-time replay |

**Upper limit.** A gate more than 10 times the worst value measured across the backends (or a lower bound below a tenth of it), and a count gate more than 10 above a measured 0, needs its reason in the comment or is tightened. A reason is, for example, a gate that guards against a defect of known size: 1 m for the largest error of the L6 frame-loss replays, where the defect gave 6 to 27 m. A reference-comparison tolerance of 1 cm or less is exempt; that is the floor for the differences between platforms and backends.

## Recording and changing a gate

- The comment above the `add_test()` gives the measured value, the backends, the number of runs for a replay, and how the gate follows from them. The next change is compared with that comment.
- Check that the gate can fail. Run the check on the output from before the fix, or on a damaged copy of the output: the first 10 % of the epochs, every Fix turned into Float, the height moved. A check script that has gate logic of its own gets a `--selftest`, registered as a test (`check_handover.py`, `compare_nmea.py`).
- A gate that was sized for a defect is tightened in the pull request that fixes the defect (#544).
- A pull request that changes a gate states the old value, the new value and the measured value. The MADOCA parity tolerances (`_PPPAR_TOL`, `_PPPAR_ION_TOL`, `_PPPAR_FIX_DROP` in `CMakeLists.txt`) change only with the maintainer's agreement.
- CI lists the changes by itself: the `repo-checks` job compares every test command, its pass / fail properties and its labels with the base branch (`scripts/tools/gate_diff.py`, which also runs locally on two configured trees) and fails when an existing test changed or was removed, until a maintainer who has read the list sets the label `gate-change` on the pull request. The label covers the pull request, not one state of it: the list in the job summary is the one of the last push. Two kinds of gate are outside the list: a default inside a comparison script, and a threshold inside a C unit test. Nor does it see a reference file or a comparison script that changes while the command that names it stays the same.

To size the gates of a new handover case, `check_handover.py --report` prints the metrics without gating.
