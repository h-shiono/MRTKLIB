#!/usr/bin/env python3
"""Check the warning of ``mrtk run`` for a ``signals`` code that SBF never has (#653).

Starts ``mrtk run -s`` with an empty rover or base file and one signals list per
case. The start command of the server runs after the check, so once the file it
creates exists, everything the check prints is on standard error. The warning
must name the listed code, the stream and the SBF codes of the band, and must not
appear for a code SBF has, for another input format, for a system that is not
used, or for a stream whose observations are not used.

Usage:
    check_rtkrcv_sbf_signals.py MRTK
"""

import re
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from check_rtkrcv_console_slots import free_port

START_WAIT = 10.0  # seconds
EXIT_WAIT = 10.0  # seconds
WARNING = re.compile(
    r"signals lists (\w+), which the SBF input of the (\w+) stream never has.*\n"
    r"\s*SBF codes of this band: (.*)"
)
CLAS = ["GPS", "Galileo", "QZSS"]
CASES = [  # name, signals, systems, mode, stream formats, expected (code, stream, SBF codes)
    (
        "J2X",
        ["G1C", "G2W", "J1C", "J2X"],
        CLAS,
        "ppp-rtk",
        {"rover": "sbf"},
        [("J2X", "rover", "J2L")],
    ),
    ("J2L", ["G1C", "G2W", "J1C", "J2L"], CLAS, "ppp-rtk", {"rover": "sbf"}, []),
    (
        "two codes",
        ["G1C", "G5X", "E1X", "E5Q"],
        CLAS,
        "ppp-rtk",
        {"rover": "sbf"},
        [("G5X", "rover", "G5Q"), ("E1X", "rover", "E1C")],
    ),
    (
        "no SBF code",
        ["C2I", "C8X"],
        ["BeiDou"],
        "single",
        {"rover": "sbf"},
        [("C8X", "rover", "none")],
    ),
    ("rtcm3", ["G1C", "G2W", "J1C", "J2X"], CLAS, "ppp-rtk", {"rover": "rtcm3"}, []),
    ("system not used", ["G1C", "G2W", "J1C", "J2X"], ["GPS"], "ppp-rtk", {"rover": "sbf"}, []),
    (
        "base of RTK",
        ["G1C", "G2W", "J1C", "J2X"],
        CLAS,
        "kinematic",
        {"rover": "rtcm3", "base": "sbf"},
        [("J2X", "base", "J2L")],
    ),
    (
        "base of VRS-RTK",
        ["G1C", "G2W", "J1C", "J2X"],
        CLAS,
        "vrs-rtk",
        {"rover": "rtcm3", "base": "sbf"},
        [("J2X", "base", "J2L")],
    ),
    (
        "GLONASS CDMA code in the G1 band",
        ["R4A", "R2C"],
        ["GLONASS"],
        "single",
        {"rover": "sbf"},
        [("R4A", "rover", "R1C R1P")],
    ),
    (
        "L6 streams of PPP-RTK",
        ["G1C", "G2W", "J1C", "J2X"],
        CLAS,
        "ppp-rtk",
        {"rover": "rtcm3", "base": "sbf", "correction": "sbf"},
        [],
    ),
]


def config(signals, systems, mode, formats):
    """Return the options file of one case."""
    text = f"[positioning]\nmode = {mode!r}\nsystems = {systems}\nsignals = {signals}\n"
    if mode == "ppp-rtk":  # the default, brdc, is refused with this mode
        text += "satellite_ephemeris = 'brdc+ssrapc'\n"
    text += "bds2_sats = []\n[server]\nstart_cmd = 'touch started'\n"
    for stream in ("rover", "base", "correction"):
        text += f"[streams.input.{stream}]\n"
        if stream in formats:
            text += f"type = 'file'\npath = 'empty.dat'\nformat = {formats[stream]!r}\n"
        else:
            # the format of an unused stream stays in many configurations
            text += "type = 'off'\nformat = 'sbf'\n"
    return text


def run_case(mrtk, *case):
    """Return (warnings, standard error); raise when mrtk run does not start or exit."""
    with tempfile.TemporaryDirectory() as work:
        Path(work, "run.toml").write_text(config(*case))
        Path(work, "empty.dat").touch()
        started = Path(work, "started")
        proc = subprocess.Popen(
            [mrtk, "run", "-s", "-p", str(free_port()), "-w", "", "-o", "run.toml"],
            cwd=work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            t_end = time.time() + START_WAIT
            while not started.exists() and proc.poll() is None and time.time() < t_end:
                time.sleep(0.05)
            if not started.exists():
                proc.kill()
                raise RuntimeError(f"server not started:\n{proc.communicate()[1]}")
            proc.send_signal(signal.SIGTERM)
            err = proc.communicate(timeout=EXIT_WAIT)[1]
        finally:
            proc.kill()
            proc.wait()
    return WARNING.findall(err), err


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    mrtk = str(Path(sys.argv[1]).resolve())
    failed = 0
    for name, *case, expected in CASES:
        found, err = run_case(mrtk, *case)
        # A reworded message must not pass as "no warning".
        ok = found == expected and err.count("[positioning] signals lists") == len(expected)
        print(f"{name}: {'ok' if ok else f'FAIL: expected {expected}, got {found}'}")
        if not ok:
            print(err, file=sys.stderr)
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
