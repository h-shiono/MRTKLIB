#!/usr/bin/env python3
"""Build the Quectel LG290P dataset lg290p-v1 (#571).

Cuts a whole-port capture (NMEA + RTCM3 + QGC binary, byte-exact) at NAV-TIME
frames and writes a synthetic ``.tag`` for ``mrtk run`` file replay. The
receiver sends NAV-TIME at 10 Hz; each tag record releases the bytes up to the
end of one NAV-TIME frame at the time that frame carries.

Usage (from the repository root):
    make_lg290p_fixture.py CAPTURE OUTDIR [--version N]
"""

import argparse
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_dataset_asset  # noqa: E402
import make_handover_fixtures as mh  # noqa: E402
import make_qgc_fixture as qgc  # noqa: E402

WINDOW_TOW_S = (454800, 455400)  # GPST, week 2447 (2026-12-04 06:20:00..06:30:00)
WEEK = 2447
SLICE = "LG29338g_10m.qgc"


def cut(data):
    """Return (slice, tag records) of the window."""
    lo, hi = (t * 1000 for t in WINDOW_TOW_S)
    start, records, pos = None, [], 0
    for grp, num, frame in qgc.qgc_frames(data):
        pos = data.index(frame, pos)
        if (grp, num) == qgc.NAV_TIME:
            week, tow = struct.unpack_from("<HI", frame, 6 + 10)
            if tow >= hi:
                return data[start:pos], records
            if tow >= lo:
                if week != WEEK:
                    raise SystemExit(f"GPS week {week}, expected {WEEK}")
                start = pos if start is None else start
                records.append((tow, pos + len(frame) - start))
        pos += len(frame)
    raise SystemExit("the capture does not cover the window")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("capture")
    ap.add_argument("outdir")
    ap.add_argument("--version", type=int, default=1)
    args = ap.parse_args()

    with open(args.capture, "rb") as fp:
        data, records = cut(fp.read())
    os.makedirs(args.outdir, exist_ok=True)
    path = os.path.join(args.outdir, SLICE)
    with open(path, "wb") as fp:
        fp.write(data)
    mh.write_tag(path + ".tag", records, WEEK)
    print(f"{SLICE}: {len(data)} bytes, {len(records)} NAV-TIME")

    name = f"lg290p-v{args.version}"
    asset = make_dataset_asset.build(name, args.outdir, [path, path + ".tag"])
    with open(asset, "rb") as fp:
        sha = hashlib.sha256(fp.read()).hexdigest()
    print(f"asset {asset} ({os.path.getsize(asset)} bytes)")
    print(f"mrtk_dataset({name} SHA256 {sha})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
