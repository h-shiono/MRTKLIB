#!/usr/bin/env python3
"""Cut a QGC-only fixture for utest_qgc from a Quectel LG290P capture.

The LG290P port mixes NMEA, RTCM3 and QGC binary frames. The fixture keeps
only the QGC frames that carry no receiver position: NAV-TIME (one per
second), QZSS L6 and PPP-B2b. NMEA and RTCM3 are dropped (GGA and the MSM
observations reveal the antenna position). A "$GQGSV" sentence, whose
"QG" is the QGC sync, is inserted before every NAV-TIME so the decoder's
false-sync rejection runs on real interleaving.

Usage: make_qgc_fixture.py CAPTURE OUT [--start S] [--seconds N]
  --start    seconds after the first NAV-TIME of the capture (default 60)
  --seconds  length of the slice (default 30)
"""

import argparse
import struct

NAV_TIME = (0x08, 0x21)
RAW_L6 = (0x0A, 0xB6)
RAW_B2B = (0x0A, 0xB2)
GQGSV = b"$GQGSV,1,1,00,1*65\r\n"


def qgc_frames(data):
    """Yield (group, number, frame bytes) of the checksum-valid QGC frames."""
    i, n = 0, len(data)
    while i + 8 <= n:
        if data[i] == 0x51 and data[i + 1] == 0x47:
            length = data[i + 4] | data[i + 5] << 8
            end = i + 8 + length
            if end <= n:
                c1 = c2 = 0
                for b in data[i + 2 : end - 2]:
                    c1 = (c1 + b) & 0xFF
                    c2 = (c2 + c1) & 0xFF
                if (c1, c2) == (data[end - 2], data[end - 1]):
                    yield data[i + 2], data[i + 3], data[i:end]
                    i = end
                    continue
        i += 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("capture")
    ap.add_argument("out")
    ap.add_argument("--start", type=float, default=60.0)
    ap.add_argument("--seconds", type=float, default=30.0)
    args = ap.parse_args()

    data = open(args.capture, "rb").read()
    out = bytearray()
    t0 = tow = None
    for grp, num, frame in qgc_frames(data):
        if (grp, num) == NAV_TIME:
            tow = struct.unpack_from("<I", frame, 6 + 12)[0]
            if t0 is None:
                t0 = tow
            if tow % 1000:
                continue  # keep one NAV-TIME per second
        if tow is None:
            continue
        dt = (tow - t0) / 1000.0
        if dt < args.start:
            continue
        if dt >= args.start + args.seconds:
            break
        if (grp, num) == NAV_TIME:
            out += GQGSV + frame
        elif (grp, num) in (RAW_L6, RAW_B2B):
            out += frame
    open(args.out, "wb").write(out)
    print(f"{args.out}: {len(out)} bytes")


if __name__ == "__main__":
    main()
