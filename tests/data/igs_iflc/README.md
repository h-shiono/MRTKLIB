# IGS-products iono-free PPP dataset (ECJ02, 2026-05-01)

Release asset `igs_iflc-v1.tar.gz` of [h-shiono/mrtklib-data](https://github.com/h-shiono/mrtklib-data) (#386). The `igs_iflc_ppp*` tests use it (#135, #476, #141). Built by `scripts/tests/make_dataset_asset.py`; only this README is committed.

SHA256 `7dc70f850c117cf69dd4a11102cd036610e74ae872685805c7a4e902430fd71c` (the build is reproducible: same inputs, same hash).

Until #141 these files were committed as `tests/data/igs/igs_iflc_testdata.tar.gz`. Six of the seven data files are byte-identical to that archive, and the asset adds `NOTICE.txt`. `igs20_iflc_trim.atx` adds the GLONASS satellites, so the outputs of `igs_iflc_ppp` and `igs_iflc_ppp_gal`, which do not use GLONASS, do not change.

## Files

| File | Content |
|---|---|
| `ECJ02_26050100_01H.obs` | ECJ02, u-blox F9P, 2026-05-01 00:00-01:00 GPST, 30 s, RINEX 3.04 by CONVBIN from the UBX log; GPS L1C/L2L/L2S, GLONASS L1C/L2C, Galileo E1C/E5bQ, QZSS L1C/L2L, BeiDou B1I/B2I. The header has no antenna; the config sets `TRM55971.00 NONE` |
| `BRDM00DLR_S_20261210000_01D_MN.rnx` | DLR multi-GNSS broadcast navigation, day 121 |
| `COD0MGXFIN_20261210000_01D_05M_ORB.SP3` | CODE MGEX final orbits |
| `COD0MGXFIN_20261210000_01D_30S_CLK.CLK` | CODE MGEX final clocks |
| `COD0MGXFIN_20261210000_01D_01D_OSB.BIA` | CODE MGEX observable-specific biases |
| `COD0MGXFIN_20261210000_01D_12H_ERP.ERP` | CODE MGEX Earth rotation parameters |
| `igs20_iflc_trim.atx` | blocks of `igs20_2417.atx`, unchanged: the header, the satellites in view and `TRM55971.00 NONE` |
| `NOTICE.txt` | sources, licences and attribution |

## Antenna file

`igs20_iflc_trim.atx` holds 46 antenna blocks of `igs20_2417.atx` (IGS, files.igs.org `pub/station/general/pcv_archive/`), each byte-identical to the source:

- GPS, Galileo, BeiDou and QZSS satellites and the receiver antenna: the 37 blocks of the former archive.
- GLONASS (#141): the nine satellites in the observation file, the block valid on 2026-05-01 for each: R747 (R02), R744 (R03), R802 (R09), R852 (R14), R857 (R15), R861 (R16), R851 (R17), R854 (R18), R807 (R19). This is the SVN-to-PRN assignment of the OSB file. The blocks are inserted before the first Galileo block, in IGS system order.

The CODE products name `IGS20_2415`. The nine GLONASS blocks are the same in 2415 and 2417 except for their `SINEX CODE` line.

`TRM55971.00 NONE` is the block of the full IGS file, with its GLONASS frequencies (R01, R02).

## Sources and licences

Full text in `NOTICE.txt` of the asset.

- ECJ02 observations: in the MRTKLIB repository since commit 0f45559f, MRTKLIB licence (BSD 2-Clause).
- CODE MGEX final products: Dach et al. (2024), CODE product series for the IGS MGEX project, Astronomical Institute, University of Bern, https://doi.org/10.48350/197028.
- Broadcast navigation: BRDM00DLR of DLR/GSOC (same input as BRD400DLR, https://doi.org/10.57677/BRD400DLR).
- Antenna file: `igs20_2417.atx` of the IGS.
- IGS data and products are used under the IGS Data and Product Disclaimer and Terms of Use (2020-08-05).

## GLONASS biases

The OSB file has no satellite GLONASS biases. `SATELLITE_CLOCK_REFERENCE_OBSERVABLES` is blank for `R`, and the GLONASS entries are station-satellite pairs of the IGS stations only. ECJ02 is not one of those stations, so no GLONASS OSB applies to it.

## Reference coordinate

The full-day static PPP median from the same raw log: 35.666334193 N, 139.792201653 E, 59.8539 m (ellipsoidal).
