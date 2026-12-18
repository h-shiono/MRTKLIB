# Test inputs of `mrtk sim`

The three stations of `stations.csv` are fictional points (35.0° N 135.0° E 100 m, 36.5° N 138.25° E 800 m, 34.0° N 132.5° E 50 m), not sites of a real network. The orbit, clock and navigation files come from the dataset `igs_iflc-v1`; CMake writes `final.toml.in` and `none.toml.in` into the build directory with the path of that dataset.

- `final.toml.in`, `none.toml.in`: the two orbit and clock modes, 10 minutes at 1 Hz.
- `spp_precise.toml`, `spp_brdc.toml`: `mrtk post` configurations that model what the simulator composes and nothing else (single point positioning, ionosphere-free code, no troposphere, no antenna model). The positions they give are compared with `stations.csv`.
- `reject/`: configurations that `mrtk sim` must refuse, one cause each.
