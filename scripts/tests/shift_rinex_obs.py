#!/usr/bin/env python3
"""Add a constant range to every code and phase observation of one system in a RINEX 3 file.

The same range on code and phase, on every frequency, is what a change of the
receiver inter-system bias does: the geometry-free and Melbourne-Wubbena
combinations and the Doppler are unchanged, so cycle-slip detection sees nothing.
Missing observations (blank or 0.0) stay missing. --selftest checks the shift on
synthetic records.
"""

import argparse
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


def shift_record(line: str, codes: list[str], system: str, offset: float) -> str:
    """Return one satellite record with its code and phase shifted by offset (m)."""
    body = line.rstrip("\r\n").ljust(3 + 16 * len(codes))
    res = body[:3]
    for k, code in enumerate(codes):
        field = body[3 + 16 * k : 3 + 16 * (k + 1)]
        value = field[:14]
        # blank or 0.0 is a missing observation: a shifted 0.0 would become a measurement
        if code[0] in "CL" and value.strip() and float(value) != 0.0:
            if code[0] == "C":
                shift = offset
            elif code[1] in FREQ[system]:
                shift = offset * FREQ[system][code[1]] / CLIGHT
            else:
                raise ValueError(f"no carrier frequency for {system} {code}")
            value = f"{float(value) + shift:14.3f}"
        res += value + field[14:16]
    return res.rstrip() + "\n"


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
    zero = record(("0.000", " 7"), ("0.000", "1"), doppler, snr, ("0.000", ""), ("0.000", ""))
    blank = record(("", ""), ("", ""), doppler, snr)
    cases = [("present", present, shifted), ("zero", zero, zero), ("blank", blank, blank)]
    failed = 0
    for name, line, expected in cases:
        result = shift_record(line, codes, "E", 50.0)
        if result != expected:
            print(f"FAIL {name}:\n  got      {result!r}\n  expected {expected!r}")
            failed += 1
    print(f"selftest: {len(cases) - failed} of {len(cases)} cases passed")
    return 1 if failed else 0


def main() -> int:
    """Write the input file with the code and phase of one system shifted."""
    if sys.argv[1:] == ["--selftest"]:
        return selftest()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="RINEX 3 observation file")
    parser.add_argument("output", type=Path, help="shifted copy")
    parser.add_argument("--sys", required=True, choices=sorted(FREQ), help="system letter")
    parser.add_argument("--offset", type=float, required=True, help="range added (m)")
    args = parser.parse_args()

    types: dict[str, list[str]] = {}
    cur = ""
    header = True
    shifted = 0
    out = []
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
        if line[0] != args.sys:
            out.append(line)
            continue
        try:
            out.append(shift_record(line, types[args.sys], args.sys, args.offset))
        except ValueError as err:
            print(f"FAIL: {err}")
            return 1
        shifted += 1

    if not shifted:
        print(f"FAIL: no {args.sys} observation in {args.input}")
        return 1
    args.output.write_text("".join(out), encoding="ascii")
    print(f"{shifted} {args.sys} records shifted by {args.offset} m")
    return 0


if __name__ == "__main__":
    sys.exit(main())
