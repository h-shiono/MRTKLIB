# Upstream file map

MRTKLIB grew out of several RTKLIB-derived libraries. When a change is ported from one of them, or MRTKLIB is compared with one, this page says which upstream file corresponds to which MRTKLIB file.

The upstream trees are not part of the repository. Clone the one you need under `upstream/<name>/` (the directory is ignored by git):

| Directory | Library |
|---|---|
| `upstream/MALIB/` | JAXA MALIB |
| `upstream/madocalib/` | MADOCALIB |
| `upstream/claslib/` | CLASLIB |
| `upstream/demo5/` | RTKLIB demo5 (rtklibexplorer) |
| `upstream/RTKLIB/` | RTKLIB 2.4.3 |

Check out the tag you mean to compare with. A working copy with local edits gives a diff that mixes upstream changes with your own.

## Which upstream is closest

A file such as `ppp.c` exists in every upstream, each with its own changes. Compare with the one the MRTKLIB file descends from; the others show mostly unrelated differences. Where the table says MALIB for a file that the other libraries also carry (`lambda.c`, `rinex.c`, `rtcm3.c`, …), MALIB is the base MRTKLIB started from, and a fix may still exist only in another library's copy.

| MRTKLIB | Closest upstream | Upstream file |
|---|---|---|
| `src/pos/mrtk_ppp.c` | MADOCALIB | `src/ppp.c` |
| `src/pos/mrtk_ppp_ar.c` | MADOCALIB | `src/ppp_ar.c` |
| `src/pos/mrtk_ppp_iono.c` | MADOCALIB | `src/ppp_iono.c` |
| `src/pos/mrtk_spp.c` | MADOCALIB / MALIB | `src/pntpos.c` |
| `src/pos/mrtk_rtkpos.c` | MALIB / RTKLIB 2.4.3, with demo5 ports | `src/rtkpos.c` |
| `src/pos/mrtk_ppp_rtk.c` | CLASLIB | `src/ppprtk.c` |
| `src/pos/mrtk_vrs.c` | CLASLIB | `src/rtkvrs.c` |
| `src/pos/mrtk_postpos.c` | every upstream has one; compare with the library whose input path is at hand | `src/postpos.c` |
| `src/pos/mrtk_lambda.c`, `mrtk_sol.c`, `mrtk_options.c` | MALIB | `src/lambda.c`, `solution.c`, `options.c` |
| `src/clas/mrtk_clas.c` | CLASLIB | `src/cssr.c` |
| `src/clas/mrtk_clas_osr.c` | CLASLIB | `src/cssr2osr.c` |
| `src/clas/mrtk_clas_grid.c` | CLASLIB | `src/grid.c`, `src/stec.c` |
| `src/clas/mrtk_clas_isb.c` | CLASLIB | `src/isb.c` |
| `src/madoca/mrtk_madoca.c` | MADOCALIB | `src/mdccssr.c` |
| `src/madoca/mrtk_madoca_iono.c` | MADOCALIB | `src/mdciono.c` |
| `src/madoca/mrtk_madoca_local_corr.c` | MALIB | `src/lclcmn.c` |
| `src/madoca/mrtk_madoca_local_comb.c` | MALIB | `src/lclcmbcmn.c` |
| `src/rtcm/mrtk_rtcm3_local_corr.c` | MALIB | `src/rtcm3lcl.c` |
| `src/rtcm/mrtk_rtcm.c`, `mrtk_rtcm2.c`, `mrtk_rtcm3.c`, `mrtk_rtcm3e.c` | MALIB | `src/rtcm.c`, `rtcm2.c`, `rtcm3.c`, `rtcm3e.c` |
| `src/data/mrtk_eph.c`, `mrtk_peph.c` | MALIB | `src/ephemeris.c`, `preceph.c` |
| `src/data/mrtk_rinex.c`, `mrtk_ionex.c`, `mrtk_sbas.c`, `mrtk_rcvraw.c` | MALIB | `src/rinex.c`, `ionex.c`, `sbas.c`, `rcvraw.c` |
| `src/data/mrtk_bias_sinex.c`, `mrtk_fcb.c` | MALIB | `src/biassnx.c`, `readfcb.c` |
| `src/data/rcv/mrtk_rcv_<name>.c` | MALIB (`dgs` and `qgc` have no upstream) | `src/rcv/<name>.c` |
| `src/models/mrtk_tides.c`, `mrtk_geoid.c` | MALIB | `src/tides.c`, `geoid.c` |
| `src/stream/mrtk_stream.c`, `mrtk_rtksvr.c` | MALIB | `src/stream.c`, `rtksvr.c` |
| `src/stream/mrtk_streamsvr.c` | RTKLIB 2.4.3, demo5 or CLASLIB (MALIB has none) | `src/streamsvr.c` |
| `src/data/mrtk_convrnx.c` | RTKLIB 2.4.3, demo5 or CLASLIB (MALIB has none) | `src/convrnx.c` |

`rtkcmn.c` has no single counterpart. Its contents are spread over `src/core/` (matrix, time, coordinates, trace), `src/data/mrtk_nav.c` and `mrtk_obs.c`, `src/models/` (antenna, atmosphere, astronomy, station) and `src/pos/mrtk_opt.c` (the option defaults).

Functions have also moved between files. The MADOCA ionosphere functions that use the corrections (`miono_delay`, `miono_sel_area`, `miono_get_corr`, `miono_std_stecura`) are in upstream `mdciono.c` and in MRTKLIB `mrtk_ppp_iono.c`. A per-file diff shows such a function as added on one side and missing on the other: look for it in the neighbouring file before calling it a difference.

The MADOCA decoder state is another difference by design: upstream keeps it in global arrays (`_mcssr[]`, `_miono[]`, selected by the PRN in the L6 header), MRTKLIB in the control struct of the stream (`rtcm_t.mcssr`, `mdcl6d_t.st[]`; #359). In the decoders, `_mcssr[j].x` upstream is `mc->x` here and `_miono[j].x` is `mi->x`. One L6E stream with several PRNs is decoded per PRN in MADOCALIB 2.2 and locked to one PRN here.

RTKLIB 2.4.3 and demo5 have few rows of their own, because MALIB already descends from RTKLIB. To compare with one of them, pair the files by name (`src/<name>.c` with `mrtk_<name>.c`), starting from the files of interest: demo5 matters most for `mrtk_rtkpos.c` and `mrtk_spp.c`.

These have no upstream file: `src/has/`, `src/b2b/`, `src/data/mrtk_l6.c`, `src/clas/mrtk_clas_l6seq.c`, `src/core/mrtk_toml.c`, `mrtk_context.c`, `mrtk_cli.c`.

## What differs by design

A raw `diff` between an upstream file and its MRTKLIB counterpart is large even where the algorithm is the same. Expect these, and do not report them as findings:

- Formatting: MRTKLIB is formatted by clang-format; upstream is not.
- Names of files and headers (`rtklib.h` is split into `include/mrtklib/mrtk_*.h`).
- Globals turned into context structures passed by pointer (`clas_ctx_t`, the per-solver signal plan), and embedded structs turned into heap pointers (see [Pitfalls](pitfalls-public.md) P-13 and the notes on `pppiono_t`).
- The frequency-slot lookups take a signal plan (Pitfalls P-20).
- Configuration is TOML, read by `src/core/mrtk_toml.c`.

The positioning engines also carry copies of the same functions that have drifted apart. [Sibling copies](sibling-copies.md) lists those differences and their reasons; read it together with this page when the diff touches `ddres`, `zdres`, `udion`, `resamb_LAMBDA`, `filter2_`, `detslp_*` or `varerr`.

## How to classify a difference

| Label | Meaning |
|---|---|
| `ALGORITHM` | Math, filter equations, physical constants, thresholds. Needs sign-off before it is adopted |
| `BUGFIX` | Clearly fixes wrong behaviour. Check the upstream history or release notes |
| `FORMATTING` | Whitespace, brace style, comments only |
| `STRUCTURAL` | Moved or renamed code, context structs, header split; no behaviour change |
| `MRTKLIB-ONLY` | Present in MRTKLIB only: an addition or a refactor |
| `UPSTREAM-ONLY` | Present upstream only: a candidate to port |
| `UNCERTAIN` | Cannot be decided from the diff alone |
