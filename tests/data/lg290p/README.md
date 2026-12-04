# Quectel LG290P dataset

Release asset `lg290p-v1.tar.gz` of
[h-shiono/mrtklib-data](https://github.com/h-shiono/mrtklib-data) (#386), used by the
`rtkrcv_lg290p_madoca` and `rtkrcv_lg290p_has` tests (#571). Only this README is
committed.

SHA256 `2796c61910237d9d61b65d7ca8eadc1724af771a6bebd3c829055c8f6251c0fb`

| File | Content |
|---|---|
| `LG29338g_10m.qgc` | the byte stream of one LG290P (03) port, kubolab, GPST 2026-12-04 06:20:00 to 06:30:00 (week 2447, TOW 454800 to 455400) |
| `LG29338g_10m.qgc.tag` | synthetic time tag for `mrtk run` file replay (`::T`), one record per NAV-TIME frame (10 Hz) |

Built from the capture by `scripts/tests/make_lg290p_fixture.py`, without
filtering. The stream has no gaps and no checksum errors:

| Protocol | Messages |
|---|---|
| RTCM3 | MSM7 1077, 1087, 1097, 1117, 1127 at 1 Hz (600 epochs); ephemerides 1019, 1020, 1042, 1044, 1046 |
| QGC `0A B6` (QZSS L6) | L6E only: J02 (PRN 204), J03 (PRN 205) and J07 (PRN 209), 600 frames each, no Reed-Solomon failure |
| QGC `0A E6` (Galileo HAS) | 72 decoded messages, received through E21 (48), E23 (8) and E26 (16) |
| QGC `0A B2` (PPP-B2b) | C01 to C03, 424 messages each; not used by a test |
| QGC `08 21` (NAV-TIME) | 10 Hz |
| NMEA | GGA, RMC, GLL, VTG, GSA, GSV at 10 Hz (61 % of the bytes) |

## Reference coordinate

Same CR-G5 antenna (`TPSCR.G5 NONE`) as the handover, has-v2 and g5p3_296u
datasets: the antenna reference point in `tests/data/handover/README.md`
(full-day static PPP-AR, 2026-10-13, 52 days earlier). The tests gate at metre
level and apply no receiver antenna model.

## Expected result

Measured 2026-12-04, replay at x10 with the bundled confs. Last 4 min against the
reference:

| Test | Solutions of 600 epochs | Mean satellites | H95 | V95 |
|---|---|---|---|---|
| `rtkrcv_lg290p_madoca` | 584 | 29.0 | 0.07 m | 0.15 m |
| `rtkrcv_lg290p_has` | 590 | 11.7 | 0.68 m | 0.77 m |

With the correction frames blanked out, both give no solution.
