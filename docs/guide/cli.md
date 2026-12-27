# CLI Reference

MRTKLIB provides a single unified binary `mrtk` with subcommands (BusyBox/Git pattern).

```
mrtk [COMMAND] [OPTIONS]
```

Every subcommand accepts both the original short flags (`-k`, `-o`, `-ts`, …) and
GNU-style long aliases (`--config`, `--output`, `--start`, …). Run
`mrtk <subcommand> --help` to see the full set, including any
subcommand-specific flags. Two subcommands intentionally do *not* bind `-h` to
help, because `-h` was already reserved for an existing flag — see the notes on
[`mrtk post`](#mrtk-post) and [`mrtk convert`](#mrtk-convert).

## Core Commands

### mrtk post

Run post-processing positioning (formerly `rnx2rtkp`).

```bash
mrtk post [options] obsfile navfile [navfile...] [l6file...]
```

| Option | Description |
|--------|-------------|
| `-k`, `--config FILE` | Configuration file (TOML) |
| `-o`, `--output FILE` | Output position file |
| `-ts`, `--start Y/M/D H:M:S` | Start time |
| `-te`, `--end Y/M/D H:M:S` | End time |
| `-ti`, `--interval SEC` | Processing interval (seconds) |
| `-p MODE` | Positioning mode (0:single, 1:dgps, …, 9:ppp-rtk) |
| `-f`, `--freq N` | Number of frequencies (1, 2, or 3) |
| `-x`, `--trace LEVEL` | Debug trace level (0-5) |
| `-?`, `--help` | Show help (`-h` is the fix-and-hold AR flag here, **not** help) |

L6E/L6D correction files are passed as additional positional inputs after the navigation file(s).
They are recognised by extension:

| Extension | Content | Used as |
|-----------|---------|---------|
| `*.200.l6`, `*.201.l6` | MADOCA-PPP L6D wide-area ionosphere (PRN 200/201) | ionospheric corrections (any mode) |
| `.l6` | CLAS L6D or MADOCA-PPP L6E | CLAS in CLAS / PPP-RTK modes, otherwise MADOCA-PPP L6E |
| `.l6d` | QZSS L6D | ionosphere if named `*.200.l6d` / `*.201.l6d` or if its first frame is a MADOCA-PPP ionosphere frame; otherwise CLAS (CLAS / PPP-RTK modes only, ignored with a warning in other modes) |
| `.l6e` | QZSS L6E | MADOCA-PPP L6E; in CLAS / PPP-RTK modes reserved for CLAS CMA authentication and ignored with a warning (not supported yet) |

The extensions are case-insensitive (`.L6`, `.L6D`, `.L6E`). L6 files are never
read as RINEX.

**CLAS channels.** One or two CLAS files are read one per channel, in
command-line order (channel 1 only with `l6_merge = 1`). Several files per
channel, such as the per-PRN files of `mrtk l6extract` across a QZSS
satellite handover, are combined by `mrtk post` itself whenever there are more
than two CLAS files, two files of the same transmit pattern, or two or more
files with `l6_merge = 0`:

- With `l6_merge = 1`, each transmit pattern takes one channel, in order of
  first appearance (as in `mrtk run`); with `l6_merge = 0`, all files go to
  channel 0.
- Within a channel the files are read in time order, taken from the CSSR ST1
  mask epochs (one block per 30 s CSSR cycle), so the file order on the
  command line does not matter. Where files overlap in time, the current file
  is kept and another one is taken only where the current one has a gap, so
  the decoder never steps back in time. Without overlap the result is the
  same as concatenating the files. ST1 carries the time of week only: the
  files of one run must span less than 3.5 days.
- A file without CLAS frames or without an ST1 mask, or of a third transmit
  pattern, is not used (with a warning).

When two patterns start in the same 30 s cycle, the pattern of the file given
first takes channel 0. Keyword paths (`%Y`, ...) are always read one file per
channel.
Design notes: [CLAS L6 channels from several files](../design/clas-l6-multi-file.md).

**Examples:**

```bash
# MADOCA PPP
mrtk post --config conf/madocalib/rnx2rtkp.toml obs.obs nav.nav l6e.l6

# MADOCA PPP-AR
mrtk post --config conf/madocalib/rnx2rtkp_pppar.toml obs.obs nav.nav l6e.l6

# CLAS PPP-RTK (single channel)
mrtk post --config conf/claslib/rnx2rtkp.toml obs.obs nav.nav clas.l6

# CLAS PPP-RTK (dual channel)
mrtk post --config conf/claslib/rnx2rtkp.toml obs.obs nav.nav \
  clas_ch1.l6 clas_ch2.l6

# CLAS PPP-RTK with claslib-style .l6d input
mrtk post --config conf/claslib/rnx2rtkp.toml obs.bnx 2023044J.l6d

# CLAS PPP-RTK from the per-PRN files of mrtk l6extract (handover across files)
mrtk l6extract -o l6 rover.ubx
mrtk post --config conf/claslib/rnx2rtkp.toml obs.obs nav.nav l6.19*.l6d
```

---

### mrtk run

Run real-time positioning pipeline (formerly `rtkrcv`).

```bash
mrtk run [options]
```

| Option | Description |
|--------|-------------|
| `-s` | Start processing immediately |
| `-o`, `--config FILE` | Processing options / configuration file (TOML) |
| `-p`, `--port PORT` | Telnet console port |
| `-m PORT` | Monitor stream port |
| `-d`, `--device DEV` | Terminal device for the interactive console |
| `-t LEVEL`, `--trace LEVEL` | Debug trace level |
| `-h`, `--help` | Show help |

**Examples:**

```bash
# CLAS PPP-RTK (single channel, auto-start)
mrtk run -s --config conf/claslib/rtkrcv.toml

# CLAS PPP-RTK (dual channel)
mrtk run -s --config conf/claslib/rtkrcv_2ch.toml

# MADOCA PPP with console
mrtk run -s --config conf/malib/rtkrcv.toml --port 2105
```

#### Console commands

- `start`, `stop`, and `restart` are serialized across consoles; a competing command replies `rtk server busy (starting)` or `(stopping)`.
- The status/table displays (`status`, `satellite`, `observ`, `navidata`, `stream`, `ssr`) reply `rtk server busy` only while the server itself is being started or stopped; they stay available during an overwrite confirmation and `misc-startcmd`/`misc-stopcmd`.
- `load` and `set` on non-`console-*` options take effect at the next `start` or `restart` and are refused during a transition; `set console-*`, `option`, and `save` are always available.
- `solution` and `error` read per-console cursors independently (including during transitions); `solution` skips non-finite values and keeps the run's geoid after `stop`.
- `shutdown` and termination signals (`SIGINT`, `SIGTERM`, `SIGUSR2`) wait for an active transition to finish, then stop the server and exit. A console that is busy does not delay the exit: output its terminal or client does not read is dropped, and a repeating display ends.
- `!command` runs in the shell with an empty standard input. Break (ctrl-C) ends it, and so does the exit of `mrtk run`: the command and the processes it started get `SIGTERM`, and `SIGKILL` if they are still running after 2 s. The exit also ends what a finished `!command` left in the background (`!command &`). A command that must outlive `mrtk run` has to leave its process group (e.g. `setsid`). When a remote client disconnects, its command runs on: its next output is dropped, and output after that fails.

---

## Data & Streaming

### mrtk relay

Relay and split data streams (formerly `str2str`).

```bash
mrtk relay [options]
```

| Option | Description |
|--------|-------------|
| `-in`, `--input STREAM[#FORMAT]` | Input stream path and format |
| `-out`, `--output STREAM[#FORMAT]` | Output stream path(s) and format |
| `-msg TYPE` | RTCM message types to relay |
| `-t`, `--trace LEVEL` | Debug trace level |
| `-h`, `--help` | Show help |

**Example:**

```bash
mrtk relay --input ntrip://user:pass@caster:2101/mount \
           --output tcpsvr://:2102
```

---

### mrtk convert

Convert receiver raw data to RINEX (formerly `convbin`).

```bash
mrtk convert [options] rawfile
```

| Option | Description |
|--------|-------------|
| `-o`, `--output FILE` | Output observation file |
| `-n`, `--nav FILE` | Output navigation file |
| `-r FORMAT` | Receiver raw format (`rtcm2`, `rtcm3`, `nov`, `oem3`, `ubx`, `ss2`, `hemis`, `stq`, `javad`, `nvs`, `binex`, `rt17`, `sbf`, `qgc`, `rinex`) |
| `-v VER` | RINEX version (2.11, 3.03, 3.04, 4.00) |
| `-ts`, `--start Y/M/D H:M:S` | Start time |
| `-te`, `--end Y/M/D H:M:S` | End time |
| `-ti`, `--interval SEC` | Observation interval |
| `-f`, `--freq N` | Number of frequencies |
| `-trace LEVEL`, `--trace LEVEL` | Trace level, written to `convbin.trace` in the working directory |
| `--help` | Show help (`-h` is the HNAV-output flag here, **not** help) |

**Example:**

```bash
mrtk convert -r ubx -v 3.04 --output obs.obs --nav nav.nav raw.ubx
```

**Frequency ordering and `-f` / `--freq N`.** Observation types are written in
the library's obsdef band order — the same order the positioning engines use —
so the *N*-th band selected by `-f N` (`--freq N`) matches what `mrtk post` /
`mrtk run` would use. Per constellation that order is:

| System | band 1 | band 2 | band 3 | band 4 | band 5 |
|--------|--------|--------|--------|--------|--------|
| GPS | L1 | L2 | L5 | – | – |
| GLONASS | G1 | G2 | – | – | – |
| Galileo | E1 | **E5a** | **E5b** | E6 | E5a+b |
| QZSS | L1 | **L5** | **L2** | L6 | – |
| BeiDou | B1I | B3 | B2b | B1C | B2a |
| SBAS | L1 | L5 | – | – | – |
| NavIC | L5 | S | – | – | – |

So `mrtk convert -f 2` keeps the first two bands of each system (e.g. Galileo
E1 + E5a). All bands above are emitted at the default (`-f 5`).

!!! note "Known limitations: GLONASS G3 and BeiDou B2a+b"
    Two rare signals have no slot in the obsdef frequency tables and are not
    emitted to RINEX: **GLONASS G3** (CDMA, GLONASS-K2 only) and **BeiDou
    B2a+b** (AltBOC, beyond the converter's 5-band `--freq` mask). Adding slots
    for them would perturb GLONASS / BeiDou positioning, so the tables are left
    as-is (see [#71](https://github.com/h-shiono/MRTKLIB/issues/71)).

---

## Format Translation

### mrtk ssr2obs

Convert SSR corrections to pseudo-observations.

```bash
mrtk ssr2obs [options] obsfile navfile [navfile...] [l6file...]
```

| Option | Description |
|--------|-------------|
| `-k`, `--config FILE` | Configuration file |
| `-o`, `--output FILE` | Output observation file |
| `-ts`, `--start Y/M/D H:M:S` | Start time |
| `-te`, `--end Y/M/D H:M:S` | End time |
| `-ti`, `--interval SEC` | Interval |
| `-x`, `--trace LEVEL` | Trace level, written to `ssr2obs.trace` in the working directory |
| `-h`, `--help` | Show help |

---

### mrtk ssr2osr

Convert SSR corrections to Observation Space Representation (OSR).

```bash
mrtk ssr2osr [options] obsfile navfile [navfile...] [l6file...]
```

| Option | Description |
|--------|-------------|
| `-k`, `--config FILE` | Configuration file |
| `-o`, `--output FILE` | Output OSR file (default: stdout) |
| `-ts`, `--start Y/M/D H:M:S` | Start time |
| `-te`, `--end Y/M/D H:M:S` | End time |
| `-ti`, `--interval SEC` | Interval |
| `-x`, `--trace LEVEL` | Trace level |
| `-h`, `--help` | Show help |

---

### mrtk cssr2rtcm3

Convert CLAS CSSR corrections to RTCM3 MSM messages in real time, enabling CLAS-incompatible receivers to use CLAS as a VRS source. The MSM message type is configurable via TOML (default: MSM7; MSM4 / MSM5 also supported).

```bash
mrtk cssr2rtcm3 [options] [-nav file ...]
```

| Option | Description |
|--------|-------------|
| `-k`, `--config FILE` | Configuration file (TOML or legacy `.conf`) |
| `-in`, `--input sbf://URI` | SBF input stream (required); the converter takes the L6D frames, navigation data and PVT position from it |
| `-out`, `--output URI` | Output RTCM3 stream (e.g. `tcpsvr://:2101`) |
| `-p LAT,LON,HGT` | Fixed user position (deg, m); default: the first PVT position, latched |
| `-nav`, `--nav FILE…` | Navigation file(s) (RINEX NAV), optional bootstrap before the SBF navigation data arrives |
| `-d`, `--trace LEVEL` | Trace level (0-5), written to `cssr2rtcm3.trace` in the working directory |
| `-t`, `--interval SEC` | Output interval in seconds (default: 1) |
| `-h`, `--help` | Show help |

The input is a Septentrio SBF stream with QZSRawL6D (4270), PVT and navigation blocks, written as `sbf://` followed by the stream URI (e.g. `sbf://serial://ttyACM0:115200`). Raw L6 byte streams (`-in` without `sbf://`, `-2ch`, `-pos`) were removed in v0.7.15: they carry no frame time, so a frame lost inside a CLAS subframe cannot be detected.

**Stream URI formats:**

- Serial: `serial://ttyACM0:115200`
- TCP server: `tcpsvr://:port`
- TCP client: `tcpcli://host:port`
- NTRIP client: `ntripcli://user:pass@host:port/mount`
- File: `file://path`

---

## Utilities

### mrtk bias

Estimate receiver fractional cycle biases (formerly `recvbias`).

```bash
mrtk bias [options] obsfile navfile [l6file...]
```

| Option | Description |
|--------|-------------|
| `-nav`, `--nav FILE` | RINEX NAV file (required) |
| `-out`, `--output FILE` | Output bias file (default: stdout) |
| `-td Y/M/D` | Date (GPST, required) |
| `-ts TSPAN` | Time span in **days** (not a start time) |
| `-bds2prn`, `--bds2-sats LIST` | BDS-2 satellites in PRN 1–18, e.g. `C09,C10` (after 2026-04-21) or `C01-C18` (before 2026-04-10); `""` = none. Default none, with a warning. See [BeiDou PRN Reassignment](beidou-prn-reassignment.md) |
| `-t`, `--trace LEVEL` | Trace level |
| `-h`, `--help` | Show help |

> Note: in `mrtk bias` the short flag `-ts` is the time-span value
> (`tspan` in days), not a start-time. There is intentionally no
> `--start` long alias here.

---

### mrtk dump

Dump stream data to human-readable format (formerly `dumpcssr`).

```bash
mrtk dump [options] l6file [navfile...]
```

| Option | Description |
|--------|-------------|
| `-k`, `--config FILE` | Configuration file |
| `-o`, `--output FILE` | Output dump file (default: stdout) |
| `-ts`, `--start Y/M/D H:M:S` | Start time |
| `-te`, `--end Y/M/D H:M:S` | End time |
| `-ch N` | L6 channel (0 or 1) |
| `-x`, `--trace LEVEL` | Trace level, written to `dumpcssr.trace` in the working directory |
| `--has-bnc` | Input is a Galileo HAS `.has` file; write BNC broadcast-correction text |
| `--mountpoint NAME` | Source indicator of `--has-bnc` output (default: `HASIS`) |
| `-h`, `--help` | Show help |

With `--has-bnc`, `mrtk dump` decodes the HAS pages of a `.has` file (from
`mrtk l6extract`) and writes each message once as ORBIT, CLOCK, CODE_BIAS and
PHASE_BIAS blocks in the format of the BNC broadcast-correction files, for the
EUSPA HAS reference user algorithm. `-ts` / `-te` select messages by their
reference time. The update-interval field holds the HAS validity interval
index. The layout and its provisional choices are in
[the HAS design note](../design/gal-has.md), section 12.

```bash
mrtk dump --has-bnc -o G5P3296u.ssr G5P3296u_has.has
```

---

### mrtk l6extract

Extract QZSS L6 frames from SBF, UBX, DGS or Quectel QGC binary logs into
per-PRN `.l6d` / `.l6e` files, Galileo HAS pages from SBF into a `.has` file,
and BeiDou PPP-B2b messages from SBF or QGC into a `.b2b` file.

```bash
mrtk l6extract [options] [FILE]
```

| Option | Description |
|--------|-------------|
| `-in`, `--input FILE` | Input SBF, UBX, DGS or QGC binary file (required) |
| `-r FORMAT` | Receiver format: `sbf`, `ubx`, `dgs`, `qgc` (auto-detected from the extension `.sbf` / `.ubx` / `.dgs` / `.qgc` by default) |
| `-o`, `--output PREFIX` | Output file prefix (default: `l6`) |
| `-l6d` | Extract L6D frames only (CLAS, MADOCA iono) |
| `-l6e` | Extract L6E frames only (MADOCA, QZNMA) |
| `-no-has` | Disable Galileo HAS extraction |
| `-h`, `--help` | Show help |

Output files:

| File | Content |
|------|---------|
| `{prefix}.{PRN}.l6d` | 250-byte L6D frames of header PRN 193–202 |
| `{prefix}.{PRN}.l6e` | 250-byte L6E frames of header PRN 203–212 |
| `{input-basename}.has` | Galileo HAS pages (SBF block 4024), 64-byte records |
| `{input-basename}.b2b` | PPP-B2b messages (SBF block 4242, or QGC-RAW-PPPB2B timed by NAV-TIME), 72-byte records |

The signal (L6D/L6E) and PRN come from the L6 frame header (IS-QZSS-L6),
not from the SBF block ID, `Source` field or SVID, the UBX svId or the DGS
SVN. For
example, a QZS-3 capture gives `l6.199.l6d` (CLAS) and `l6.209.l6e`
(MADOCA-PPP and QZNMA). Both are `mrtk post` inputs: a `.l6d` file is routed
by its content (CLAS, or MADOCA iono for PRN 200/201), and a `.l6e` file is
MADOCA-PPP input (in CLAS mode it is reserved for CLAS CMA and ignored with a
warning). A receiver channel that hands over from one QZS to another ends up
in two files; `mrtk post` takes all of them and rebuilds the channels (see
[CLAS channels](#mrtk-post)).

DGS is the L6 output of the DATAGNSS QZS-6C module, also built into the
MA-10P receiver: one Allystar binary message (`F1 D9 02 10`) per L6 frame,
mixed with NMEA and RTCM3 in the same serial stream. Log the L6 port as it is
and pass the file with `-r dgs` (or name it `*.dgs`). Frames the receiver
flags as Reed-Solomon failed, or with an unconfirmed week or time of week,
are dropped and counted as skipped. The observations of the MA-10P come from
its other port as RTCM3 (`mrtk convert -r rtcm3`).

```bash
mrtk l6extract -r dgs -o ma10p ma10p_l6.bin   # ma10p.195.l6d, ma10p.199.l6d, ...
```

A Quectel LG290P log (`-r qgc`) mixes NMEA, RTCM3 and QGC binary frames; only
the QGC frames are read. The receiver flags each L6 frame with its
Reed-Solomon result, and failed frames are skipped. It outputs Galileo HAS as
an already decoded message, which the page records of `.has` cannot hold, so
HAS is not extracted from QGC (use `mrtk run` with `format = "qgc"`). See
[MADOCA-PPP with Quectel LG290P](../hardware/lg290p.md) for the receiver setup.

!!! note "Changed in v0.7.12"
    Earlier versions wrote `{prefix}_J{PRN}_{l6d|l6e}.l6`, named by the
    satellite PRN and classified by receiver container.

---

### mrtk sim

Simulate the GNSS observations of a network of stations, with the truth they are composed from. The interface is specified in [Simulation Input](../reference/sim-input.md) (configuration file and inputs) and [Simulation Truth](../reference/sim-truth.md) (conventions and outputs). Both are at version 0.5, and the command is built in stages: it does not implement all of them yet. A build configured with `-DMRTK_BUILD_SIM=OFF` does not have this command.

```bash
mrtk sim [options] <sim.toml>
```

| Option | Description |
|--------|-------------|
| `--stations <a>[,<b>...]` | Generate only these stations |
| `--span <start> <end>` | Generate only the epochs with `start <= epoch < end` (GPST, `YYYY-MM-DDThh:mm:ss[.sss]`, inside the period) |
| `--output <dir>` | Write to this directory instead of `output.dir` (relative to the working directory) |
| `--overwrite` | Replace the dataset in the output directory: remove the files that its `manifest.json` lists, then write |
| `-h`, `--help` | Show help |

Everything else is in the configuration file. Relative paths in it are resolved from the directory of the file. A key that the specification does not define is an error, not a warning, so that a typo never changes a dataset silently; a value that the specification defines and this version does not implement is an error as well.

What this version does:

- GPS, signals `L1C` and `L2W`, code and carrier phase.
- Orbit and clock modes `final-product` (SP3 and clock product, interpolated as `mrtk post` does) and `none` (the broadcast ephemeris itself). Where a product misses epochs, no satellite is observed between the records on the two sides of the gap, nor before the first record of a product, and the command warns.
- Receiver clock, satellite and receiver code and phase biases, ionosphere, troposphere, multipath, noise, cycle slips and outages, each switched on by its table in `[components]`, and an integer ambiguity per arc. Each has a `builtin` model with parameters and an `external` source: a CSV time series with its interpolation (`hold`, `linear`, `cubic`), for multipath and noise a TOML file with the parameters of each station, or for slips and outages a CSV schedule. The run stops with an error where an external series has no value for an observation. A slip sets the loss-of-lock indicator of the RINEX file or leaves it out, as the schedule or the model says; the first phases after an outage or a receiver reset always have it. The command warns of the slips of a schedule that find no tracked signal.
- Mapping functions `GMF` (default) and `NMF` for the troposphere, with the ellipsoidal height of the station. The GMF is derived from software of the IERS Conventions Center: acknowledge it in published work ([licences](../index.md#license)).
- Output: one RINEX 3.05 file per station (`obs/<station>.rnx`), the truth tables `stations.csv`, `sat_orbit_clock.csv`, `iode_changes.csv`, `sat_bias.csv`, `rcv_clock.csv`, `rcv_bias.csv`, `tropo.csv`, `iono.csv`, `arcs.csv`, `slips.csv` and `outages.csv`, and `manifest.json`. The manifest is written first with `"status": "incomplete"` and replaced with `"status": "complete"` when every file is written: a directory whose manifest is not complete is the rest of a run that stopped, and is not to be used. The complete manifest holds the SHA-256 of every input and output file, and a hash of the configuration that does not depend on where the files lie.

A dataset is a function of its configuration: the header date is the start of the period and not the time of the run, and every random value depends on the seed and on the station, satellite, signal, arc and epoch it belongs to. Two runs of one configuration write the same bytes on the same host.

```bash
mrtk sim network/sim.toml                                   # writes network/<output.dir>
mrtk sim network/sim.toml --stations ST01,ST02 --output part1
mrtk sim network/sim.toml --span 2026-01-15T00:00:00 2026-01-15T00:05:00 --output part2
```

A part generated with `--stations` or `--span` holds the observation records and the table rows that a run of the whole configuration holds for it, with its own manifest; an arc keeps its number, its integer and its bounds. The output directory must be empty or absent, so the parts of one configuration go to different directories, and one run at a time writes to a directory. `--overwrite` removes the files that the manifest of the directory lists and no other, and refuses a directory that is not empty and has no manifest. It also replaces what a run that stopped left, since the incomplete manifest lists the files of that run.

With every component off, positioning such a file with a configuration that models nothing but the range and the satellite clock (single point positioning, `ionosphere = "dual-freq"`, `troposphere = "off"`, no antenna file, `satellite_ephemeris = "precise"` for `final-product` and `"brdc"` for `none`) returns the station coordinates to about 1 mm, the rounding of the observation file. The receiver clock does not change that: the epoch of an observation is the receiver clock reading, as in a real receiver.

---

## Global Options

| Option | Description |
|--------|-------------|
| `--help`, `-h` | Show help message (top-level dispatcher) |
| `--version`, `-v` | Show version |

> Inside a subcommand, the help-flag policy is per-subcommand. `-h` is the
> help flag in nine of the eleven subcommands; the exceptions are
> [`mrtk post`](#mrtk-post) (where `-h` means fix-and-hold AR) and
> [`mrtk convert`](#mrtk-convert) (where `-h` is the HNAV output file).
> In those two subcommands, use `--help` (or `-?` in `mrtk post`).
