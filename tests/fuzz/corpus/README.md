# Fuzz corpus

One directory per fuzz target (`docs/dev/fuzzing.md`). Files named `crash_*` are inputs that crashed or hung a decoder before it was fixed; the others are seeds. The `fuzz_replay_<target>` tests run every file.

## Sources of the seeds

Each seed is a single frame, a few frames or the first records of a file.

| Directory | Source |
|---|---|
| `rtcm2`, `rtcm3` (`glo_*`, `gmsd_*`), `ubx` (`lea_*`), `oem4`, `oem3`, `javad`, `ss2`, `cres` | RTKLIB sample streams, `tests/data/rtklib/rcvraw` |
| `rinex` (`obs2`, `nav2`, `gnav2`, `clk`) | RTKLIB sample files, `tests/data/rtklib/rinex`, `tests/data/rtklib/sp3` |
| `rinex` (`obs3`, `nav3`), `binex`, `clas` | CLAS test data, `tests/data/claslib/claslib_testdata.tar.gz` |
| `rinex` (`obs3malib`), `sbf` (`malib_*`, `l6e_*`), `l6e` (`2024_235_209_*`) | MALIB test data, `tests/data/malib/MALIB_OSS_data.tar.gz` |
| `rinex` (`nav4dlr`) | `tests/data/rinex4` (BRD400DLR, DLR/GSOC, https://doi.org/10.57677/BRD400DLR) |
| `rtcm3` (`mdc_*`), `l6e` (`2025_157_204_*`), `l6d` | MADOCALIB test data, `tests/data/madocalib` |
| `l6e` (`2026_087_207_*`) | dataset `madocalib_mdc005-v1` |
| `sbf` (`g5_*`, `has_*`, `mcla_*`), `ubx` (`d9c_*`, `l6_*`), `dgs`, `qgc`, `rtcm3` (`ma10p_*`), `has`, `b2b`, `sbas` | the maintainer's receiver captures: datasets `g5p3_296u-v1`, `has-v2`, `handover-v1`, `ma10p_dgs-v1`, `lg290p-v1`, and `tests/utest/l6route_*` |
| `stq`, `nvs`, `rt17` | generated: one zero-filled frame per message id |
| `toml` | `conf/` |

`sbas` holds SouthPAN PRN 122 L5 messages received off the air: SouthPAN data of the Commonwealth of Australia (Geoscience Australia) and Toitū Te Whenua Land Information New Zealand, CC BY 4.0.
