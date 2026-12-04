#!/usr/bin/env python3
"""Check ``mrtk convert -r qgc`` and ``mrtk l6extract -r qgc`` end to end (#571).

A Quectel LG290P port mixes NMEA, RTCM3 and QGC binary frames. This test
builds such a stream from two committed fixtures:

    RTCM3  tests/data/rtklib/rcvraw/GMSD7_20121014.rtcm3 (public RTKLIB test
           file: MSM7 at 1 Hz across the GPS week 1709/1710 rollover,
           1019/1020 ephemerides, 1033)
    QGC    tests/utest/qgc_lg290p.bin (LG290P03 QZSS L6E + PPP-B2b frames)

Before every MSM epoch it inserts "$GQGSV" (whose "QG" is the QGC sync), a
synchronized NAV-TIME carrying that epoch's GPS week / time of week, and the
L6 / B2b frames of the next second of the QGC fixture. The fixture's own
NAV-TIMEs are dropped, so NAV-TIME is the only week source of the stream.

Checks:
  convert    the OBS and NAV records (after END OF HEADER) equal those of
             ``mrtk convert -r rtcm3 -tr`` on the plain RTCM3 file: the QGC
             and NMEA frames are skipped and NAV-TIME gives the week, also
             across the rollover;
  l6extract  the .l6e files equal those extracted from the QGC fixture alone,
             and every .b2b record carries the fixture's message with the
             week / time of week of the NAV-TIME before it.

WORK_DIR is removed and recreated on every run, so it must belong to this test
alone.

Usage:
    check_qgc_tools.py MRTK UTEST_DIR RTCM3_FILE WORK_DIR
"""

import os
import shutil
import struct
import subprocess
import sys

NAV_TIME = (0x08, 0x21)
GQGSV = b"$GQGSV,1,1,00,1*65\r\n"
B2B_RECORD_LEN = 72


def fletcher(data):
    c1 = c2 = 0
    for b in data:
        c1 = (c1 + b) & 0xFF
        c2 = (c2 + c1) & 0xFF
    return bytes((c1, c2))


def qgc_frames(data):
    """Split a QGC-only file into (group, number, frame) tuples."""
    out, i = [], 0
    while i + 8 <= len(data):
        if data[i] != 0x51 or data[i + 1] != 0x47:
            i += 1
            continue
        length = data[i + 4] | data[i + 5] << 8
        end = i + 8 + length
        frame = data[i:end]
        if end <= len(data) and fletcher(frame[2:-2]) == frame[-2:]:
            out.append((data[i + 2], data[i + 3], frame))
            i = end
        else:
            i += 1
    return out


def rtcm3_frames(data):
    """Split an RTCM3 file into (message type, frame); a truncated tail is kept."""
    out, i = [], 0
    while i + 6 <= len(data) and data[i] == 0xD3:
        end = i + (((data[i + 1] & 3) << 8) | data[i + 2]) + 6
        out.append(((data[i + 3] << 4) | (data[i + 4] >> 4), data[i:end]))
        i = end
    return out


def msm_tow_ms(frame):
    """MSM epoch time (DF004 / DF427, ms): 30 bits after type and station id."""
    bits = int.from_bytes(frame[3:10], "big")
    return (bits >> (56 - 24 - 30)) & 0x3FFFFFFF


def navtime(template, week, tow_ms):
    payload = bytearray(template[6:-2])
    payload[1] = 2  # time synchronized
    payload[10:12] = struct.pack("<H", week)
    payload[12:16] = struct.pack("<I", tow_ms)
    body = template[2:6] + payload
    return template[:2] + body + fletcher(body)


def build_stream(rtcm_data, qgc_data):
    """Mixed stream + the (week, tow ms) of the NAV-TIME before each fixture second."""
    frames = qgc_frames(qgc_data)
    template = next(f for g, n, f in frames if (g, n) == NAV_TIME)
    head, seconds, cur = [], [], None
    for g, n, f in frames:
        if (g, n) == NAV_TIME:
            cur = []
            seconds.append(cur)
        else:
            (head if cur is None else cur).append(f)

    # NAV-TIME before the first MSM of each epoch. The epoch time is taken
    # from the BDS MSM (BDT + 14 s = GPST): the GPS MSM epoch field of this
    # file is 14 s behind the epoch the decoder outputs.
    rtcm = rtcm3_frames(rtcm_data)
    # frames before the fixture's first NAV-TIME open the stream, untimed
    out, tags, week, last = bytearray(b"".join(head)), [], 1709, None
    for i, (msgtype, frame) in enumerate(rtcm):
        bds = next((f for t, f in rtcm[i : i + 5] if t == 1127), None)
        if msgtype == 1077 and bds is not None and len(bds) >= 10:
            tow = (msm_tow_ms(bds) + 14000) % 604800000
            if last is not None and tow < last:
                week += 1
            last = tow
            out += GQGSV + navtime(template, week, tow)
            if len(tags) < len(seconds):
                out += b"".join(seconds[len(tags)])
                tags.append((week, tow))
        out += frame
    return bytes(out), seconds, tags


def run(cmd, cwd):
    res = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)}: exit {res.returncode}\n{res.stderr}")


def body(path):
    with open(path) as fp:
        text = fp.read()
    return text[text.index("END OF HEADER") :].splitlines()[1:]


def check_convert(mrtk, rtcm_file, mixed, work):
    errors = []
    ref = os.path.join(work, "ref")
    qgc = os.path.join(work, "qgc")
    os.makedirs(ref)
    os.makedirs(qgc)
    run(
        [mrtk, "convert", "-r", "rtcm3", "-tr", "2012/10/14", "00:00:00"]
        + ["-o", os.path.join(ref, "x.obs"), "-n", os.path.join(ref, "x.nav"), rtcm_file],
        work,
    )
    run(
        [mrtk, "convert", "-r", "qgc", "-o", os.path.join(qgc, "x.obs")]
        + ["-n", os.path.join(qgc, "x.nav"), mixed],
        work,
    )
    for name in ("x.obs", "x.nav"):
        a, b = body(os.path.join(ref, name)), body(os.path.join(qgc, name))
        if not a:
            errors.append(f"convert: reference {name} has no records")
        elif a != b:
            diff = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            errors.append(
                f"convert: {name} differs from -r rtcm3 at record line {diff} "
                f"({len(b)} vs {len(a)} lines)"
            )
    # a copied log: the file time is after the recording and after the end time.
    # The frames before the first NAV-TIME must not be dated by the file time,
    # or the conversion ends there with no observations.
    late = os.path.join(work, "late.qgc")
    late_obs = os.path.join(qgc, "late.obs")
    shutil.copy(mixed, late)
    run(
        [mrtk, "convert", "-r", "qgc", "-te", "2012/10/15", "00:00:00"]
        + ["-o", late_obs, "-n", os.path.join(qgc, "late.nav"), late],
        work,
    )
    if not os.path.exists(late_obs) or body(late_obs) != body(os.path.join(qgc, "x.obs")):
        errors.append("convert: -te before the file time changes the observations")
    epochs = sum(1 for line in body(os.path.join(qgc, "x.obs")) if line.startswith(">"))
    print(f"convert: {epochs} epochs")
    return errors


def check_l6extract(mrtk, qgc_file, mixed, seconds, tags, work):
    errors = []
    alone = os.path.join(work, "alone")
    mix = os.path.join(work, "mix")
    os.makedirs(alone)
    os.makedirs(mix)
    shutil.copy(qgc_file, os.path.join(alone, "in.qgc"))
    shutil.copy(mixed, os.path.join(mix, "in.qgc"))
    for d in (alone, mix):
        run([mrtk, "l6extract", "-o", "x", "in.qgc"], d)

    l6 = sorted(f for f in os.listdir(alone) if f.endswith((".l6e", ".l6d")))
    if not l6:
        errors.append("l6extract: no L6 file from the QGC fixture")
    if l6 != sorted(f for f in os.listdir(mix) if f.endswith((".l6e", ".l6d"))):
        errors.append(f"l6extract: L6 files differ: {sorted(os.listdir(mix))} vs {l6}")
    for f in l6:
        with open(os.path.join(alone, f), "rb") as a, open(os.path.join(mix, f), "rb") as b:
            if a.read() != b.read():
                errors.append(f"l6extract: {f} differs from the fixture alone")

    # the B2b messages of fixture second k, tagged with NAV-TIME k
    expected = []
    for k, (week, tow) in enumerate(tags):
        for f in seconds[k]:
            if f[2:4] == b"\x0a\xb2":
                expected.append((week, tow, f[6 + 24 : 6 + 24 + 61]))
    with open(os.path.join(mix, "in.b2b"), "rb") as fp:
        data = fp.read()
    got = []
    for i in range(0, len(data), B2B_RECORD_LEN):
        rec = data[i : i + B2B_RECORD_LEN]
        tow, week = struct.unpack_from("<IH", rec)
        got.append((week, tow, rec[8:]))
    if not got or len(got) != len(expected):
        errors.append(f"l6extract: {len(got)} .b2b records, expected {len(expected)}")
    for k, (g, e) in enumerate(zip(got, expected)):
        msg = bytearray(e[2])
        msg[-1] &= 0xFC
        if g[:2] != e[:2] or g[2][: len(msg)] != bytes(msg):
            errors.append(f"l6extract: .b2b record {k}: week/tow {g[:2]}, expected {e[:2]}")
            break
    print(f"l6extract: {', '.join(l6)}; {len(got)} .b2b records")
    return errors


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        return 2
    mrtk, utest_dir, rtcm_file, work = sys.argv[1:]
    mrtk = os.path.abspath(mrtk)
    rtcm_file = os.path.abspath(rtcm_file)
    qgc_file = os.path.abspath(os.path.join(utest_dir, "qgc_lg290p.bin"))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    work = os.path.abspath(work)

    with open(rtcm_file, "rb") as a, open(qgc_file, "rb") as b:
        stream, seconds, tags = build_stream(a.read(), b.read())
    mixed = os.path.join(work, "mixed.qgc")
    with open(mixed, "wb") as fp:
        fp.write(stream)

    errors = check_convert(mrtk, rtcm_file, mixed, work)
    errors += check_l6extract(mrtk, qgc_file, mixed, seconds, tags, work)
    for e in errors:
        print(f"FAIL: {e}")
    if errors:
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
