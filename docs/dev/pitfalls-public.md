# MRTKLIB — Developer Pitfalls

A curated reference of non-obvious behaviors that recur when developing on
MRTKLIB. Each entry describes the trap, the rule, and a remediation pattern.
These are derived from real maintenance experience and are useful both for
new contributors and for AI coding assistants operating on the codebase.

The entries are deliberately abstract — they teach a principle rather than
narrating a specific incident. The maintainer keeps a richer internal log of
project-specific investigations; what appears here is the distilled rule set.

---

## Build & Toolchain

### P-01 — Global `-ansi` flag forces C90 on every new target

`CMakeLists.txt` applies `add_compile_options(-ansi -pedantic)` repository-wide.
Only a small number of explicitly-configured targets override this with
`-std=c11` (currently the `mrtklib` library and the `t_ntrip` test). New
executables, tests, or examples inherit `-ansi` (= C90) unless the override
is added at the new target.

`set_target_properties(... C_STANDARD 11)` and `target_compile_features(... c_std_11)` do **not** override `-ansi` once it has been pushed onto the command line by `add_compile_options()`; an explicit `target_compile_options(<target> PRIVATE -std=c11)` is required.

A C99/C11 source file (mixed declarations, `for (int i = ...)`, designated
initialisers, `// ...` comments, etc.) compiled under `-ansi` will fail on
strict toolchains even if it builds on macOS by accident.

```cmake
# When adding a new target that uses C99+ syntax:
target_compile_options(<target> PRIVATE -std=c11)
```

### P-02 — `BLA_SIZEOF_INTEGER` is a CMake hint, not an ABI guarantee

CMake's `FindBLAS.cmake` uses `BLA_SIZEOF_INTEGER` only to choose between
library-name candidates (e.g. `openblas` vs `openblas64` / `openblas_64`). It
does **not** read symbol metadata from the resolved library. On platforms
where an ILP64 build of BLAS is packaged under the same filename as the
LP64 build (NixOS is one), setting `BLA_SIZEOF_INTEGER=4` will still resolve
to ILP64 silently and crash at the first LAPACK call (a crash in
`utest_t_matrix` is the canonical symptom).

MRTKLIB sets `BLA_SIZEOF_INTEGER=4` (LP64) on CMake ≥ 3.22 and rejects an
explicit `=8` override with `FATAL_ERROR`. Treat this as a *request* in
documentation and code comments, not as enforcement. Wording like
"requests LP64" is accurate; "enforces LP64" is misleading.

If a user reports a crash with `BLA_SIZEOF_INTEGER=4` set, the remediation is
to pass an explicit LP64 provider via `CMAKE_PREFIX_PATH` or `BLAS_LIBRARIES`.

**Reproducible numerics (`-DMRTK_DETERMINISTIC_BLAS=ON`).** The default build
links whatever LAPACK CMake finds (Accelerate on macOS, system LAPACK on
Linux). Threaded BLAS reductions accumulate in a non-deterministic order, so
results vary at the last ULP run to run; on storm-day PPP-RTK that ULP noise
can cross the AR ratio threshold and flip fix/float decisions, making
benchmarks irreproducible. For stable benchmarking/regression, configure with
`-DMRTK_DETERMINISTIC_BLAS=ON` (needs OpenBLAS, e.g. `brew install openblas`,
plus `-DCMAKE_PREFIX_PATH=<openblas-prefix>` if not auto-found). It pins the
provider to OpenBLAS and forces a single thread at load time, so every run is
bit-identical with no `OPENBLAS_NUM_THREADS` env var required. It is slower
than the threaded default and does **not** change the algorithm — only
reduction determinism — so reference tolerances may need re-baselining when
switching providers.

### P-03 — Trace output needs an enabled destination

The CMake build defines `TRACE`. `trace()` and `tracet()` write to a trace
file opened by the program, at the level selected with `tracelevel()`, or to
an independently enabled sink registered with `tracesink()`. Dump functions
remain file-only. Without `TRACE`, all trace functions are no-ops.

A sink may show levels 1 and 2 to end users or a monitoring UI, so keep raw
stream paths, shell commands and client request text, which can carry
credentials or tokens, at level 3 or above; at level 2, write fixed text or
fields that are safe to show. This is log hygiene for whoever writes a trace
call, not a guarantee that a check enforces.

For CLI debugging, use `mrtk run --trace 2` (writes
`rtkrcv_YYYYMMDDhhmm.trace`) or `mrtk relay --trace 2` (writes
`str2str.trace` by default); see the [CLI guide](../guide/cli.md).

Prefer `trace()` over `fprintf(stderr, ...)` for debug output. Always remove
temporary stderr prints before committing — leftover stderr prints are noisy
in CI logs and may be flagged by review.

---

## Memory & Allocation

### P-10 — Large structs must be heap-allocated

Several core types are too large for the stack or for static arrays:

| Type | Approximate size |
|------|-----------------|
| `rtksvr_t` | ~51 MB |
| `rtcm_t` | ~7.5 MB |
| `lclblock_t` | ~307 MB (lazily heap-allocated inside `rtcm_t`; see P-13) |
| `clas_bank_ctrl_t` | ~34 MB (one per L6 channel, heap-allocated by `clas_ctx_init()`) |
| `clas_corr_t` | ~1.0 MB |
| `osb_t` | ~550 KB |

Stack-allocating `rtcm_t var;` blows the default thread stack on Linux/macOS;
embedding it in `static rtcm_t arr[N];` balloons the binary's BSS into the
gigabyte range and can prevent the executable from loading.

Always allocate via `calloc()` (or `new` in C++) and pass by pointer. When
managing multiple instances, use an array of pointers, not an array of structs.

The compiler checks part of this. The library and the application are built
with `-Wframe-larger-than=1048576`, and the warning gate of CI turns the
warning into an error: a function whose stack frame is over 1 MiB does not
pass. One `rtcm_t`, `has_t` or `clas_corr_t` as a local variable is over the
limit. An `osb_t` is under it, a static array is not a frame, and the unit
tests are not built with the option, so the rule above still stands where the
compiler is silent.

### P-11 — `MAXSAT` and `MAXOBS` are different limits

`MAXSAT` (~100+ when all constellations are enabled) and `MAXOBS` (96) are
distinct constants. Iterating over satellites with `MAXSAT` while writing
into a `MAXOBS`-sized buffer is a heap-overflow pattern that may surface only
after hours of operation, once enough constellations have accumulated
broadcast ephemeris to push the satellite count past 96.

When the destination buffer is `obsd_t[MAXOBS]`, bound the write index
against the buffer length, not the satellite count:

```c
for (sat = 1; sat <= MAXSAT && n < MAXOBS; sat++) {
    /* ... append to obs[n] ... */
}
```

### P-12 — `glorbit()` has no convergence timeout

GLONASS satellite position from broadcast ephemeris is computed via a
Runge-Kutta integrator (`glorbit()`). The integrator does not check for
non-convergent input — given a corrupted GLONASS ephemeris with extreme
values, it can spin indefinitely (process state `R`, ~30% CPU, no output,
no crash).

When iterating satellites for `satpos()` / `ephpos()` calls, gate the loop
against the constellation allow-list you actually use. For example,
CLAS-based code paths process only GPS / GAL / QZS; passing a stale or
corrupted GLONASS satellite through `ephpos()` is unnecessary and risky.

### P-13 — `rtcm_t.lclblk` is a lazily-allocated pointer; upstream embeds it by value

MRTKLIB stores the RTCM3 local-correction block as a pointer member
(`lclblock_t* lclblk`) inside `rtcm_t`, allocated on first use: the block is
~307 MB while the rest of `rtcm_t` is ~7.5 MB, and most workloads never
process the local-correction messages (2001–2016) that populate it. Upstream
MALIB (`rtklib.h`) still embeds `lclblock_t lclblk;` by value, so upstream
code in `rtcm3lcl.c`, `lclcmn.c`, and `lclcmbcmn.c` accesses members as
`rtcm->lclblk.`.

When cherry-picking hunks from those files during an upstream sync, adapt
them mechanically:

- `rtcm->lclblk.` → `rtcm->lclblk->`
- On write/decode paths, call `rtcm_lclblk(rtcm)` first — it allocates the
  block on first use and returns NULL on allocation failure.
- On read paths, guard with a NULL check: an unallocated block simply means
  no local-correction message has been decoded yet.

An unadapted hunk fails to compile (member access on a pointer), but a hunk
rewritten only `.` → `->` compiles cleanly and dereferences NULL at runtime
on read paths.

### P-14 — Satellite number 0 is "unknown", and `sat - 1` indexes every per-satellite array

`satno()` returns 0 for a system or PRN the build does not know. Every
per-satellite array (`ssat[]`, `ssr_ch[][]`, `nav->pcvs[]`, …) is indexed
`sat - 1`, so an unchecked 0 writes one element before the array. The write
lands in whatever precedes it, usually without a crash, and the damage shows
up somewhere unrelated.

Decoders are where it enters: a message can name a satellite of a
constellation the build has disabled, or a PRN outside the configured range.
Check the satellite number before its first use as an index. When the
message is a bit stream, skip the satellite only after reading its fields,
so the cursor stays aligned for the satellites that follow:

```c
/* fields of this satellite already read from the buffer */
if (sat == 0) {
    continue; /* unsupported satellite */
}
ssr[sat - 1].deph[0] = ...;
```

The same holds for an index taken from a lookup that returns 0 or -1 for "not
found" (signal tables, frequency slots: see P-20): test it before it becomes
an array subscript.

### P-15 — `antmodel()` writes `NFREQPCV` elements, not `NFREQ`

`antmodel()` and `antmodel_s()` loop over `NFREQPCV` (12, the number of
frequencies stored in `pcv_t`) and write that many elements into the output
`dant`. The signature carries no size, and the docstring only says "range
offsets for each frequency". A caller that declares `double dant[NFREQ]`
overflows the buffer by `NFREQPCV - NFREQ` doubles: 7 in the CMake build
(`NFREQ=5`), 9 with the header default (`NFREQ 3`). The corruption is silent
and appears only when a non-zero PCV value lands in one of the upper
elements.

Size the output buffer `NFREQPCV`. Do not shrink the loop bound to `NFREQ`
without auditing every caller that reads `pcv_t`-sized output first.

---

## GNSS Algorithm Pitfalls

### P-20 — Never hardcode frequency slot indices

The slot layout (signal plan, `mrtk_sigplan_t`) can be reordered. For example,
`apply_pppsig()` reshuffles it for MADOCA-style signal selection. Code such as:

```c
if (f == 1 && sys == SYS_GAL) continue;   /* WRONG */
```

makes a hidden assumption that slot 1 corresponds to L2. After reordering,
slot 1 may be L5 (E5a) for GAL or QZS — the skip will exclude the wrong band.

Look up the physical band dynamically:

```c
int band = code2freq_num(obs->code[f]);     /* returns 1, 2, 5, … (system-agnostic) */
if (band == 2) continue;                    /* skip L2 band, whatever slot it occupies */
```

The signature is `int code2freq_num(uint8_t code)` — a single code argument; no constellation needed.

Under the default obsdef order for QZS, slot 0 is L1, **slot 1 is L5** (not L2),
and slot 2 is L2. Do not rely on any specific slot mapping without a runtime
lookup.

The plan is per solver (#600): `mrtk_apply_obsdef()` builds it into
`prcopt_t.sigplan`, `postpos()` / `rtksvrstart()` copy it into their `nav_t`
and into each decoder's `raw_t.nav` / `rtcm_t.nav`, and the slot lookups
(`code2freq_idx()`, `freq_idx2freq_num()`, `freq_num2freq_idx()`,
`freq_idx2ant_idx()`, `getcodepri()`) take that plan. For the CLAS engines
(`mode = "ppp-rtk"` / `"vrs-rtk"`) it is the claslib layout, which
`mrtk_apply_obsdef()` selects from the mode (#606); the SSR2OSR modes index
CSSR signals and keep the list order. Pass the `nav->sigplan`
of the solver or decoder at hand, not `NULL`: a `NULL` or never-built plan is the
default layout, so a new decoder context or application `nav_t` that does not
get the run's plan places observations in the wrong slots without any error.
Carrier frequencies (`code2freq()`, `sat2freq()`, `freq_num2freq()`) follow the
plan too: a band without a slot has no frequency (0). Decoders place each
observation at `code2freq_idx()` of its code and drop it when the band has no
slot (#649 moved the last legacy ones: RTCM3 1002/1004/1010/1012, RTCM2 18/19,
rt17, crescent, OEM3); do not write a fixed slot and rely on the zero frequency
to drop it downstream.

### P-21 — `nav->eph[]` is time-sorted, not satellite-indexed

`nav->eph[]` is a flat array indexed by insertion order, **not** by satellite
ID. Direct indexing like:

```c
eph_t *eph = &nav->eph[sat - 1];   /* WRONG */
```

returns whatever ephemeris happens to occupy slot `sat-1`, almost never the
correct one for satellite `sat`. The symptom is silent IODE mismatch, which
typically manifests as DD ambiguity loss at every broadcast-ephemeris update
boundary (~30 min for GPS, ~10 min for GAL).

Always go through `seleph()`:

```c
eph_t *eph = seleph(time, sat, iode, nav);
if (!eph) return 0;     /* design for NULL return */
```

Pass `iode = -1` to match any IODE; otherwise the call returns NULL when the
requested IODE is not in the array. With SSR corrections, the requested IODE
may legitimately be missing — the broadcast ephemeris stream and the SSR
stream are not synchronised. Code that calls `seleph()` with a specific IODE
must handle NULL gracefully (skip the satellite, fall back, or buffer a
previous ephemeris generation).

### P-22 — GAL F/NAV ephemeris is in `eph[sat-1+MAXSAT]`, not `eph[sat-1]`

GAL has two ephemeris channels in RTCM3:

| RTCM3 type | Channel | Slot in `nav->eph[]` |
|-----------|---------|---------------------|
| 1046 | I/NAV (E1/E5b) | `eph[sat-1]` |
| 1045 | F/NAV (E5a) | `eph[sat-1+MAXSAT]` |

`encode_type1045()` reads from the F/NAV slot. Copying GAL broadcast
ephemeris into `eph[sat-1]` only is sufficient for the I/NAV-based encoder
(1046) but produces empty 1045 payloads. To publish both, populate both
slots.

### P-23 — MSM signal-ID tables differ per constellation

RTCM 3.3 defines different signal-ID-to-code mappings for each GNSS
(table 3.5-91 for GPS, 3.5-99 for GAL, etc.). Signal ID 8 means `5I` in GPS
but `6C` in GAL. ID 10 means `5X` in GPS but `6B` in GAL.

Reusing a GPS lookup table for GAL produces MSM cells with valid headers but
mis-coded signal identifiers. Receivers either drop the satellite or treat
the signal as a different band, producing meter-level pseudorange errors.

The correct per-constellation tables live in `src/rtcm/mrtk_rtcm3.c`
(`msm_sig_gps[]`, `msm_sig_gal[]`, etc.).

The same tables back the encoder as well: `to_sigid()` in
`src/rtcm/mrtk_rtcm3e.c` performs the reverse lookup against the identical
constellation tables, so a missing entry drops the signal in both
directions — decode and encode — with no error: the decoder emits only a
level-2 trace (`unknown signal id=N`), the encoder's `to_sigid()` returns 0
and skips the cell silently. The tables encode a specific RTCM amendment's ID
assignments and must be revisited as amendments add signals;
[#333](https://github.com/h-shiono/MRTKLIB/issues/333) is one instance,
where BDS-3 B2b (`7D`/`7P`/`7Z`) IDs 25–27 were left empty since the
original MALIB import predates their assignment in RTCM 10403.3 Amendment 2.

### P-24 — MSM encoder treats `code[j] != 0` as "satellite present"

The MSM7 encoder (`encode_msm_head` / `gen_msm_index` in
`src/rtcm/mrtk_rtcm3e.c`) builds the satellite/signal masks from
`obs[i].code[j] != CODE_NONE`, not from the pseudorange value. An entry with
`code[j]` set but `P[j] = 0.0` is encoded as a valid MSM cell, where the
rough-range field overflows to its 255 sentinel. Some receivers attempt to
use this as real data and produce kilometre-scale jumps in solution output.

Drop the slot cleanly:

```c
/* either drop just this signal: */
obs[ko].code[j] = CODE_NONE;
obs[ko].P[j]    = 0.0;
/* or drop the whole satellite: */
obs[ko].sat = 0;
```

Half-populated cells (`code` set, `P` zero) must never reach the encoder.

### P-25 — Forward declarations require tagged structs

If a header originally defines a type via an anonymous struct:

```c
typedef struct { ... } nav_t;       /* anonymous struct */
```

then other headers cannot forward-declare `nav_t`, and pulling the full
definition into every consumer creates an include cycle. Tag the struct:

```c
struct nav_s { ... };
typedef struct nav_s nav_t;
```

Then a downstream header can forward-declare:

```c
struct nav_s;
typedef struct nav_s nav_t;
```

This is the standard pattern when exposing previously-static helpers across
translation-unit boundaries.

### P-26 — CLAS configurations should use `nf=2`

CLAS broadcasts ambiguity bias for L1+L5 only. Setting `nf=3` requests
ambiguity resolution on a third band (E5b for GAL) where the bias
correction is not provided, which silently degrades the fix rate. Use
`nf=3` only after confirming that an E5b bias source is available (for
example, from a third-party SSR provider running alongside CLAS).

### P-27 — CLAS decoder state that follows a message sequence is per channel

Upstream claslib keeps one `rtcm_t` per L6 stream. MRTKLIB gathers the
channels in one `clas_ctx_t`. Any decoder state derived from the order of
received messages belongs to the channel that received them: put it in
`clas_l6buf_t` (`tow0`, `tow_last`, `week_ref`, `tow_ref`, …), not in
`clas_ctx_t`. With `l6_merge`, one channel can stay silent for hours and
resume with stale state. If that state is shared, its first messages corrupt
the other channel's (a week reference moved one week ahead stops every clock
lookup until restart). Set the week through `clas_set_week_ref()`, which
initialises every channel.

### P-28 — A fix in one engine does not reach the copies in the others

`ddres`, `zdres`, `udion`, `resamb_LAMBDA`, `filter2_`, `detslp_ll`,
`detslp_gf` and `varerr` exist once per positioning engine. When you change
one, check the same place in the others. [Sibling copies](sibling-copies.md)
lists the known differences and the reason for each; add a row when a change
applies to one copy only.

### P-29 — The covariance update is in Joseph form, and a failed update leaves the state untouched

`filter()` updates the covariance as `Pp = A*P*A' + K*R*K'` with
`A = I - K*H'`. So does each engine's `filter2_()` (see P-28). The short form
`Pp = (I - K*H')*P` is algebraically equal, but in a filter with many states
(uncombined PPP-AR) rounding makes it lose positive definiteness, and the
solution then differs from one BLAS backend to the next.

- Do not simplify the update to the short form, and do not port an upstream
  hunk that brings the short form back.
- A new filter variant uses the same form.
- When the innovation covariance cannot be inverted, `filter()` returns
  non-zero and leaves `x` and `P` at their prior values. Check the return
  value; do not assume the state advanced.

---

## Platform & Runtime

### P-30 — macOS serial: `cu.*` for outbound, not `tty.*`

On macOS, `/dev/tty.*` device nodes block on the DCD (data carrier detect)
line for outbound connections; the `/dev/cu.*` ("call-up") variants do not.
Opening `/dev/tty.usbmodem*` for output to a GNSS receiver or USB serial
bridge will hang at `open()` waiting for DCD, which most receivers never
assert.

For any programmatic outbound use on macOS, always use the `cu.*` form:

```
/dev/cu.usbmodem<NNN>     # good
/dev/tty.usbmodem<NNN>    # blocks on DCD
```

### P-31 — Diagnose a stuck daemon before killing it

When a long-running daemon stops emitting output, capture state before
restarting. A `kill` discards the most useful evidence.

| Observation | Interpretation |
|-------------|---------------|
| Process absent from `ps` | Truly dead. Check core file, `dmesg`, `journalctl` for SIGABRT / OOM |
| `STAT=Z` (zombie) | Parent has not reaped. Child already exited |
| `STAT=D` | Uninterruptible I/O wait — kernel driver or hardware issue |
| **`STAT=R` with high CPU** | **User-space infinite loop. `gdb -p PID` will name it** |
| `STAT=S` with low CPU | Sleeping on a syscall. Check `wchan` |

Useful one-shot commands:

```bash
ps -o pid,etime,rss,vsz,pcpu,stat,cmd -p $(pgrep -f mrtk)
sudo gdb -batch -ex "thread apply all bt" -p PID
sudo cat /proc/PID/wchan
sudo cat /proc/PID/stack
sudo ls -la /proc/PID/fd/
sudo strace -p PID -e trace=read,write,select,poll -c -t
```

A single `gdb -p` snapshot of a `STAT=R` process usually identifies the
loop. Even non-reproducible hangs can often be root-caused from one good
backtrace.

### P-32 — One decoder owns `nav->ssr_ch[0]` in the real-time server

The PPP engines read orbit, clock and bias corrections from
`nav->ssr_ch[0]`, and `corr_meas()` applies the biases in the convention of
the configured correction source. In `mrtk run` several decoders can produce
SSR at once: a receiver stream can carry MADOCA L6E next to CLAS L6D, and an
RTCM3 SSR stream can run beside Galileo HAS, PPP-B2b or SouthPAN PVS. If two
of them write `ssr_ch[0]`, the corrections of some satellites are silently
replaced by another service's, with a different reference and bias
convention, and the position degrades without any error.

The correction source selected by the configuration owns `ssr_ch[0]`.
`rtksvr_ssr_applicable()` is the gate for the shared path: MADOCA and RTCM3
SSR are copied into `ssr_ch[0]` only when it returns non-zero. Galileo HAS
and PPP-B2b decode into their own storage (`svr->has`, `svr->b2b`), which
exists only when that service is the configured correction, and copy from
it; SouthPAN PVS corrections are written from the SBAS message path under
the same condition. When adding a correction service or a new SSR-carrying
stream format, give the decoder its own storage, copy it in only for its own
correction source, and extend `rtksvr_ssr_applicable()` so the shared path
stays out.

---

## CSSR / IS-QZSS-L6 Reference

### P-40 — CSSR subtype quick reference

| Subtype | Name | Contents |
|---------|------|----------|
| ST1 | Mask | Satellite / signal / cell masks per GNSS |
| ST2 | Orbit | δ radial / along / cross + IODE |
| ST3 | Clock | δ clock C0 |
| ST4 | Code Bias | Per-signal code bias |
| ST5 | Phase Bias | Per-signal phase bias + discontinuity |
| **ST6** | Code + Phase Bias (combined) | Bias only — **no troposphere** |
| ST7 | URA | Per-satellite URA |
| ST8 | STEC | Per-satellite ionosphere polynomial (regional) |
| ST9 | Gridded (legacy) | Per-grid trop + STEC residual, older format |
| ST10 | Service Info | Grid definitions etc. |
| ST11 | Combined Orbit/Clock | Optional network-scoped orbit+clock |
| **ST12** | Atmospheric (STEC + Trop) | `trop_avail` / `stec_avail` flags in header |

Current CLAS deployments carry troposphere corrections in **ST12** (not ST9).
The `trop_avail` field (2 bits) governs whether the hydrostatic and wet
parts are present; `trop_avail == 0` means the message is STEC-only for that
network/epoch. Do not assume every ST12 message updates troposphere.

Reference: IS-QZSS-L6-008 §4.1.2.2.

---

## How to extend this document

Promote a finding from internal notes only when **all** of the following hold:

- The rule generalises to any contributor working on a fresh clone
- The rule is reproducible from the public source code alone
- The wording is self-contained — no backreference to internal incident
  history is needed for a reader to apply the rule
- The phrasing is third-person principle, not a narrated investigation

If a finding requires "we discovered through ... that ..." or names a
specific commit / session / vendor to make sense, it belongs in the
maintainer's local log, not here.

When in doubt, leave it out. Missing one principle here costs an external
contributor a question on the issue tracker; over-sharing internal context
is irreversible.
