# Fuzzing the wire decoders

The decoders read receiver streams, correction streams and files that the library does not control. `tests/fuzz/` holds one fuzz harness per decoder. Each harness is built in two ways:

- **Replay** (every build): the harness links `fuzz_driver.c` and runs the files of `tests/fuzz/corpus/<target>/` once. These are the `fuzz_replay_<target>` tests. The sanitizer job runs them too, so an input that once crashed a decoder is checked on every pull request.
- **libFuzzer** (the `fuzz` preset): the harness links libFuzzer with AddressSanitizer and UndefinedBehaviorSanitizer and searches for new crashing inputs. This is run by hand, not in CI.

`utest_decode_negative` (#297) is the hand-written counterpart: it damages real frames in the ways a stream does (cut off, bit error, wrong length, garbage) and checks that each decoder rejects them and finds the next frame.

## Targets

| Target | Decoder | Entry point |
|---|---|---|
| `rtcm3`, `rtcm2` | RTCM 3, RTCM 2 | `input_rtcm3()`, `input_rtcm2()` + `decode_rtcm2()` |
| `ubx`, `sbf`, `oem4`, `oem3`, `javad`, `binex`, `nvs`, `stq`, `ss2`, `cres`, `rt17`, `dgs`, `qgc` | receiver raw formats | `input_raw()` |
| `clas` | CLAS L6 Compact SSR | `clas_input_cssr()` + `clas_decode_msg()`; for a network chosen by the first input byte also the bank read, `clas_bank_get_close()` + `clas_update_global()` + `clas_check_grid_status()` |
| `l6e`, `l6d` | MADOCA-PPP L6E, L6D ionosphere | `input_qzssl6e()`, `input_qzssl6d()` |
| `has` | Galileo HAS | `has_input_page()`, `has_input_msg()` |
| `b2b` | BeiDou PPP-B2b | `b2b_input_msg()` |
| `sbas` | SBAS L1, SouthPAN PVS (L5) | `sbsupdatecorr()`, `sbsupdatepvs()` |
| `rinex` | RINEX observation, navigation, clock | `open_rnxctr()` / `input_rnxctr()`, `readrnx()`, `readrnxc()` |
| `toml` | TOML configuration | `loadopts_toml()` |

## How a harness feeds a decoder

- **Checksums are rewritten.** A mutated frame fails its checksum, so the decoder would drop it at the frame level and the message decoders would never see it. `fuzz_frame.h` finds every complete frame in the input, the way the decoder's own synchronisation does, and rewrites its checksum before the input is fed. The decoders are not changed for this. RTCM 2 is the exception: its word parity is not rewritten, so the harness also gives the input to `decode_rtcm2()` directly.
- **The time is fixed** (2026-01-01). Several decoders take the week from the current time when they have none. With a fixed time an input behaves the same on every day.
- **Every input starts from a new decoder object**, so a crash normally reproduces from its input file alone. The MADOCA decoders and the RTCM 3 local-correction header keep static state that the public API does not fully reset (`init_mcssr()` leaves the mask tables); a finding of these targets that does not reproduce from its file depended on an earlier input of the same process.

## Running the fuzzer

A clang with the libFuzzer runtime is needed. Apple clang does not ship it; on macOS use Homebrew LLVM (`brew install llvm`).

```bash
CC=$(brew --prefix llvm)/bin/clang cmake --preset fuzz     # Linux: CC=clang
cmake --build build-fuzz -j
tests/fuzz/run.sh rtcm3 600 4      # target, seconds, parallel jobs
```

`run.sh` keeps its working corpus in `build-fuzz/corpus/<target>/` and writes crashing inputs to `build-fuzz/findings/<target>/`. A crash does not stop the run. To see one:

```bash
build-fuzz/fuzz_rtcm3 build-fuzz/findings/rtcm3/crash-<hash>
```

Do not run the fuzzer next to `ctest`: the real-time replay tests fail when the host is busy.

The `fuzz` preset turns off one UBSan check, `float-cast-overflow`. A damaged time or range field becomes a `double` that does not fit an `int`, in every decoder; the result is a wrong time or range, which the fuzzer does not judge, and where it is later used as an index the bounds check still reports it. GCC's `-fsanitize=undefined` (the CI sanitizer job) does not have this check. The converted value differs by platform (arm64 saturates, x86-64 gives `INT_MIN`), so an input can take another path in CI than on the machine that fuzzed it.

## What the fuzzer does not see

- A read past the end of a frame that stays inside the decoder's buffer (`raw_t.buff` is 16 KB, `rtcm_t.buff` 1200 bytes): the sanitizer reports only accesses outside the allocation. Such a read returns bytes of an earlier frame; it is found by reading the code, not by fuzzing.
- A wrong value that does not crash. The harnesses do not check what a decoder outputs.
- A size that no seed has, when reaching it takes no new branch. The CLAS seeds cut from the test data have masks of at most 20 satellites, and the fuzzer never reported the shift by 32 or more that a mask of more than 32 satellites caused, a defect already known (#545). A seed built for that size showed the defect on its first run. `tests/fuzz/gen_clas_seeds.py` writes the `synth_*` seeds of the CLAS corpus: masks of 33, 40 and 64 satellites, network masks at and above the 32 satellites the per-network arrays hold, a mask with every signal of the code tables, and a full epoch of 64 satellites. When a decoder has an array sized by a count on the wire, check that a seed carries the largest count.
- The CLAS paths outside the harness: the L6 demultiplexer (`clas_route_l6frame()`, covered by `utest_t_clas_route`), the frame-time gap check (`clas_set_l6tag()`), the file readers of `mrtk post` (`clas_input_cssrf()`, `mrtk_clas_l6seq.c`) and the separate parser of `mrtk dump --parse` (`apps/dumpcssr/cssr_parse.c`).

## When the fuzzer finds a crash

1. Fix the decoder. A wire-supplied count, length or index is checked against the array it indexes and against the bits left in the message.
2. Copy one input per fixed defect to `tests/fuzz/corpus/<target>/crash_<what>`. Keep it small (`build-fuzz/fuzz_<target> -minimize_crash=1 -runs=10000 <file>` shrinks it).
3. Check that the replay test passes: `ctest --test-dir build -R fuzz_replay_<target>`.

If the fix changes the output for valid data, it gets its own issue (#671).

## Seeds

The seeds are single frames, or the first records, of the test data: one frame per message type from the RTKLIB sample streams (`tests/data/rtklib/rcvraw`), the receiver captures of the regression datasets (SBF, UBX, DGS, QGC), the L6 files of the CLAS and MADOCA tests, and HAS pages, PPP-B2b messages and PVS messages cut from the SBF captures. BINEX frames come from the CLAS test captures. SkyTraq, NVS and RT17 have no sample data: their seeds are one zero-filled frame per message id. The `synth_*` seeds of `clas` are generated (see above), and its `*_net<N>` seeds are the 30-frame seeds with the first byte set to read the bank of network N. `tests/fuzz/corpus/README.md` lists the source of every seed directory. A seed directory stays well under 1 MB.

## Adding a decoder

Add a harness that defines `LLVMFuzzerTestOneInput()` (see `fuzz_b2b.c` for a short one), register it with `mrtk_add_fuzzer()` in `CMakeLists.txt`, add a few seeds to `tests/fuzz/corpus/<target>/`, and add a row to the table above. A new receiver format handled by `input_raw()` only needs its checksum in `fuzz_frame.h`, a `case` in `fuzz_raw.c` and the `mrtk_add_fuzzer()` line.
