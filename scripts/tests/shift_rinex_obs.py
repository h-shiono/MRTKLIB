#!/usr/bin/env python3
"""Add a range to every code and phase observation of some systems in a RINEX 3 file.

--offset adds the same range to code and phase on every frequency, as a change
of the receiver inter-system bias does: the geometry-free and Melbourne-Wubbena
combinations and the Doppler are unchanged, so cycle-slip detection sees nothing.

--iono-rate adds an ionospheric delay that grows steadily from the first epoch:
on code it is added, on phase subtracted, scaled by (f1 / f)^2. The
geometry-free phase then changes at a constant rate, as with a steady
ionospheric gradient (#802). The Doppler is left as it is.

Missing observations (blank or 0.0) stay missing. --selftest checks the shift on
synthetic records.
"""

import argparse
import calendar
import sys
from pathlib import Path

CLIGHT = 299792458.0

# carrier frequency (Hz) by system and RINEX 3 band digit. BeiDou is left out:
# its band 1 is B1I in RINEX 3.02 and B1C from 3.03 on.
FREQ = {
    "G": {"1": 1575.42e6, "2": 1227.60e6, "5": 1176.45e6},
    "E": {"1": 1575.42e6, "5": 1176.45e6, "6": 1278.75e6, "7": 1207.14e6, "8": 1191.795e6},
    "J": {"1": 1575.42e6, "2": 1227.60e6, "5": 1176.45e6, "6": 1278.75e6},
}


def shift_record(line: str, codes: list[str], system: str, offset: float, iono: float = 0.0) -> str:
    """Return one satellite record with its code and phase shifted.

    offset is a range on code and phase (m), iono the ionospheric delay on the first frequency (m).
    """
    body = line.rstrip("\r\n").ljust(3 + 16 * len(codes))
    res = body[:3]
    for k, code in enumerate(codes):
        field = body[3 + 16 * k : 3 + 16 * (k + 1)]
        value = field[:14]
        # blank or 0.0 is a missing observation: a shifted 0.0 would become a measurement
        if code[0] in "CL" and value.strip() and float(value) != 0.0:
            if code[1] not in FREQ[system]:
                raise ValueError(f"no carrier frequency for {system} {code}")
            freq = FREQ[system][code[1]]
            delay = iono * (FREQ[system]["1"] / freq) ** 2
            if code[0] == "C":
                shift = offset + delay
            else:
                shift = (offset - delay) * freq / CLIGHT
            value = f"{float(value) + shift:14.3f}"
        res += value + field[14:16]
    return res.rstrip() + "\n"


def epoch_seconds(line: str) -> float:
    """Return the time of a RINEX 3 epoch line ("> yyyy mm dd hh mm ss.sss ...") in seconds."""
    f = line[1:].split()
    whole = calendar.timegm(tuple(int(x) for x in f[:5]) + (0,))
    return whole + float(f[5])


def selftest() -> int:
    """Check shift_record() on present, zero and blank observations."""
    codes = ["C1C", "L1C", "D1C", "S1C", "C5Q", "L5Q"]

    def record(*fields: tuple[str, str]) -> str:
        return ("E05" + "".join(f"{v:>14}{flag:2}" for v, flag in fields)).rstrip() + "\n"

    doppler, snr = ("-100.500", ""), ("45.000", "")
    present = record(
        ("20000000.000", " 7"),
        ("100000000.000", "17"),
        doppler,
        snr,
        ("20000001.000", ""),
        ("80000000.000", ""),
    )
    shifted = record(
        ("20000050.000", " 7"),
        ("100000262.752", "17"),
        doppler,
        snr,
        ("20000051.000", ""),
        ("80000196.211", ""),
    )
    # ionospheric delay of 1 m on L1: 1.793 m on L5 ((f1/f5)^2 = (154/115)^2); phase in cycles
    iono = record(
        ("20000001.000", " 7"),
        ("99999994.745", "17"),
        doppler,
        snr,
        ("20000002.793", ""),
        ("79999992.963", ""),
    )
    zero = record(("0.000", " 7"), ("0.000", "1"), doppler, snr, ("0.000", ""), ("0.000", ""))
    blank = record(("", ""), ("", ""), doppler, snr)
    cases = [
        ("present", present, shifted, 50.0, 0.0),
        ("iono", present, iono, 0.0, 1.0),
        ("zero", zero, zero, 50.0, 1.0),
        ("blank", blank, blank, 50.0, 1.0),
    ]
    failed = 0
    for name, line, expected, offset, delay in cases:
        result = shift_record(line, codes, "E", offset, delay)
        if result != expected:
            print(f"FAIL {name}:\n  got      {result!r}\n  expected {expected!r}")
            failed += 1
    # elapsed time across midnight and the end of a month and a year
    epochs = [
        ("> 2026 01 21 00 00  0.0000000  0 25", "> 2026 01 22 00 00  0.0000000  0 25", 86400.0),
        ("> 2026 01 31 23 59 30.0000000  0 25", "> 2026 02 01 00 00  0.0000000  0 25", 30.0),
        ("> 2025 12 31 23 58  0.0000000  0 25", "> 2026 01 01 00 00  0.0430000  0 25", 120.043),
    ]
    for start, end, expected in epochs:
        if abs(epoch_seconds(end) - epoch_seconds(start) - expected) > 1e-6:
            print(f"FAIL elapsed time {start!r} -> {end!r}: expected {expected} s")
            failed += 1
    total = len(cases) + len(epochs)
    print(f"selftest: {total - failed} of {total} cases passed")
    return 1 if failed else 0


def main() -> int:
    """Write the input file with the code and phase of one system shifted."""
    if sys.argv[1:] == ["--selftest"]:
        return selftest()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="RINEX 3 observation file")
    parser.add_argument("output", type=Path, help="shifted copy")
    parser.add_argument("--sys", required=True, help=f"system letters, of {''.join(sorted(FREQ))}")
    parser.add_argument("--offset", type=float, default=0.0, help="range added (m)")
    parser.add_argument(
        "--iono-rate",
        type=float,
        default=0.0,
        help="growth of the L1 ionospheric delay (m/s) from the first epoch",
    )
    args = parser.parse_args()
    if not args.sys or any(c not in FREQ for c in args.sys):
        parser.error(f"--sys: letters of {''.join(sorted(FREQ))}")

    types: dict[str, list[str]] = {}
    cur = ""
    header = True
    shifted = 0
    out = []
    t0 = None
    tt = 0.0
    for line in args.input.read_text(encoding="ascii").splitlines(keepends=True):
        if header:
            if "RINEX VERSION / TYPE" in line and not line.lstrip().startswith("3."):
                print(f"FAIL: {args.input} is not RINEX 3")
                return 1
            if "SYS / # / OBS TYPES" in line:
                if line[0] != " ":
                    cur = line[0]
                    types[cur] = []
                types[cur] += line[7:60].split()
            header = "END OF HEADER" not in line
            out.append(line)
            continue
        if line[0] == ">":
            t = epoch_seconds(line)
            t0 = t if t0 is None else t0
            tt = t - t0
        if line[0] not in args.sys:
            out.append(line)
            continue
        try:
            out.append(
                shift_record(line, types[line[0]], line[0], args.offset, args.iono_rate * tt)
            )
        except ValueError as err:
            print(f"FAIL: {err}")
            return 1
        shifted += 1

    if not shifted:
        print(f"FAIL: no {args.sys} observation in {args.input}")
        return 1
    args.output.write_text("".join(out), encoding="ascii")
    print(
        f"{shifted} {args.sys} records shifted by {args.offset} m, ionosphere {args.iono_rate} m/s"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
