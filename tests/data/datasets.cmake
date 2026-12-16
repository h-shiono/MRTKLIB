# tests/data/datasets.cmake : test datasets hosted as release assets (#386)
#
# One line per dataset version: release tag / asset <name-vN>(.tar.gz) of
# h-shiono/mrtklib-data and its SHA256. A published asset is never replaced;
# a changed dataset is a new <name-vN+1> line. Build assets with
# scripts/tests/make_dataset_asset.py (reproducible, prints the line below).
#
# Provenance of each dataset is documented next to its consumers.

# Galileo HAS: G5P3162a_15m.sbf (mosaic-G5, 2026-06-10, 15 min); see the HAS
# section of CMakeLists.txt and docs/design/gal-has.md §11.
mrtk_dataset(has-v1 SHA256 15d2723e6c9d0cea4ca26ec9af2d3a4776b62dda1efadd1b52b4a1cdbd2d5022)

# Galileo HAS v2: has-v1 (G5P3162a_15m.sbf, byte-identical) plus one hour of the
# kubolab mosaic-G5 capture of 2026-10-23 for the post and real-time tests
# (G5P3296u_has.sbf + .tag); see tests/data/has/README.md (#473).
mrtk_dataset(has-v2 SHA256 da75f5e8ab2cafe3c150d498b8dfa5a901fe32bebe5bfbc96e9cc3a0f2bf581b)

# QZSS L6 handover: five 15-min windows (NEO-D9C UBX + mosaic-G5 SBF, mosaic-CLAS
# SBF), DOY 2026-286; see tests/data/handover/README.md (#372).
mrtk_dataset(handover-v1 SHA256 2690ac610a3696731dcfa629d2f98a9dfd54fef9126ae9b6de5c3349a3792fe9)

# MADOCA-PPP IS-QZSS-MDC-005: MADOCALIB 2.2 sample, MIZU 2026/03/28 Session A
# (OBS cut, BRDC NAV, L6E PRN 207, MIZU antenna from igs20_2290.atx); see
# tests/data/madocalib_mdc005/generate_reference_mdc005.sh (#401).
mrtk_dataset(madocalib_mdc005-v1 SHA256 c2179bda50c86608403a44bc4289befa2bbbcfae2558dcea0c72c179a58ec00c)

# CLAS L6 frame gaps: G5P3296u_20m.sbf (live mosaic-G5, 2026-10-23, 20 min, SBF
# blocks dropped by the receiver); see tests/data/clas_l6gap/README.md (#363).
mrtk_dataset(clas_l6gap-v1 SHA256 365fe0466a64badb3f52ccebe85ace855615d08e8908848ba1999323cad7bc1e)

# mosaic-G5 open-service SSR hour, kubolab 2026-10-23 19:59:30-21:00 GPST:
# BeiDou PPP-B2b (GEO BDSRawB2b + BDSCNav1) and SouthPAN PVS (GEORawL5 PRN 122),
# plus a cut RINEX 4 broadcast navigation file; see tests/data/g5p3_296u/README.md
# (#417, #418).
mrtk_dataset(g5p3_296u-v1 SHA256 923b2fe8e276664b8ad809947eaca2afc5577a9eca39cb7274b50781b5d44106)

# SouthPAN PVS in the service area: ALBY 2025-233 h (SIS, Kamakura log) and
# ALIC 2025-110 f (DAS log) from cssrlib-data, with cut DLR broadcast
# navigation; see tests/data/southpan/README.md (#418).
mrtk_dataset(southpan-v1 SHA256 cf55f6ce2ffb900606078cd2366d0ccf4a843fb7707c8709314befb3e73ddefe)

# Empty rover epochs: FUET284f_200s.sbf (simpleRTK4 Pro / mosaic-G5 P3,
# 2026-10-11, 200 s around a ~50 s signal blockage); see
# tests/data/rtksvr_empty/README.md (#382).
mrtk_dataset(rtksvr_empty-v1 SHA256 3ccc8f3ca8b4711356f41ce9ba6ba43ea5823fbb022452480e88b8b49ce01f0a)

# DATAGNSS MA-10P (D10P RTCM3 + QZS-6C DGS L6): CLAS L6D, vendor station 203,
# 2026-11-25 (30 min + the 5 min test cut), and a 5 min MADOCA-PPP L6E capture,
# both recorded by DATAGNSS; see tests/data/ma10p_dgs/README.md (#570).
mrtk_dataset(ma10p_dgs-v1 SHA256 72c325c2359c745359a207e2b88acf70a226c59dcafedc83813cce0d29232442)

# Quectel LG290P (QGC + RTCM3 + NMEA on one port): 10 min of a kubolab capture,
# 2026-12-04, MADOCA-PPP L6E + Galileo HAS; see tests/data/lg290p/README.md (#571).
mrtk_dataset(lg290p-v1 SHA256 2796c61910237d9d61b65d7ca8eadc1724af771a6bebd3c829055c8f6251c0fb)

# IGS-products iono-free PPP: ECJ02 F9P, 2026-05-01 00-01 h, CODE MGEX final
# products, igs20_2417 antenna blocks including the GLONASS satellites; see
# tests/data/igs_iflc/README.md (#135, #141).
mrtk_dataset(igs_iflc-v1 SHA256 7dc70f850c117cf69dd4a11102cd036610e74ae872685805c7a4e902430fd71c)
