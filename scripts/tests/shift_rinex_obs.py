#!/usr/bin/env python3
"""Add a constant range to every code and phase observation of one system in a RINEX 3 file.

The same range on code and phase, on every frequency, is what a change of the
receiver inter-system bias does: the geometry-free and Melbourne-Wubbena
combinations and the Doppler are unchanged, so cycle-slip detection sees nothing.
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


def main() -> int:
    """Write the input file with the code and phase of one system shifted."""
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
        obs = types[args.sys]
        body = line.rstrip("\r\n").ljust(3 + 16 * len(obs))
        res = body[:3]
        for k, code in enumerate(obs):
            field = body[3 + 16 * k : 3 + 16 * (k + 1)]
            value = field[:14]
            if value.strip() and code[0] in "CL":
                v = float(value)
                if code[0] == "C":
                    v += args.offset
                elif code[1] in FREQ[args.sys]:
                    v += args.offset * FREQ[args.sys][code[1]] / CLIGHT
                else:
                    print(f"FAIL: no carrier frequency for {args.sys} {code}")
                    return 1
                value = f"{v:14.3f}"
            res += value + field[14:16]
        out.append(res.rstrip() + "\n")
        shifted += 1

    if not shifted:
        print(f"FAIL: no {args.sys} observation in {args.input}")
        return 1
    args.output.write_text("".join(out), encoding="ascii")
    print(f"{shifted} {args.sys} records shifted by {args.offset} m")
    return 0


if __name__ == "__main__":
    sys.exit(main())
