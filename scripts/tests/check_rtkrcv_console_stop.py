#!/usr/bin/env python3
"""Check that ``mrtk run`` with a local console exits on SIGTERM while the console waits.

Starts ``mrtk run -d <pty>`` with no input streams, brings the console into one
of its waits, sends SIGTERM and requires ``mrtk run`` to exit with status 0.
The shutdown joins the console thread, so a console that does not leave its
wait keeps ``mrtk run`` from exiting. The waits:

- prompt: the command prompt
- status: the repeating ``status 1`` display
- set: the value prompt of ``set`` without a value
- save: the overwrite confirmation of ``save`` onto an existing file; the file
  must not be overwritten
- start: the overwrite confirmation of ``start`` for an existing output file,
  which holds the start transition the shutdown waits for; the file must not be
  overwritten

Usage:
    check_rtkrcv_console_stop.py MRTK
"""

import os
import select
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

PROMPT = b"rtkrcv> "
# outstr1 names the options file itself, so start asks to overwrite an existing file.
CONFIG = (
    "inpstr1-type = off\ninpstr2-type = off\ninpstr3-type = off\npos1-posmode = single\n"
    "outstr1-type = file\noutstr1-path = console.conf\n"
)
START_WAIT = 5.0  # seconds for the first prompt
# The console prints its prompt before mrtk run installs its SIGTERM handler.
SETTLE = 0.5  # seconds
WAIT = 3.0  # seconds for the console to reach its wait
EXIT_WAIT = 5.0  # seconds for mrtk run to exit after SIGTERM
CASES = [  # name, command, output that shows the console waits
    ("prompt", None, None),
    ("status", b"status 1\r", b"rtk server state"),
    ("set", b"set pos1-posmode\r", b"): "),  # "pos1-posmode (<values>): "
    ("save", b"save console.conf\r", b"(y/n): "),
    ("start", b"start\r", b"(y/n): "),
]


def read_until(fd, marker, timeout):
    """Return True when ``marker`` arrives on ``fd`` within ``timeout`` seconds."""
    data = b""
    t_end = time.time() + timeout
    while marker not in data:
        left = t_end - time.time()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            return False
        try:
            chunk = os.read(fd, 4096)
        except OSError:
            return False
        if not chunk:
            return False
        data += chunk
    return True


def run_case(mrtk, command, marker):
    """Return an error message, or None when mrtk run exits with status 0."""
    with tempfile.TemporaryDirectory() as work:
        conf = Path(work, "console.conf")
        conf.write_text(CONFIG)
        master, slave = os.openpty()
        proc = subprocess.Popen(
            [mrtk, "run", "-d", os.ttyname(slave), "-o", conf.name],
            cwd=work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            if not read_until(master, PROMPT, START_WAIT):
                return "no prompt"
            time.sleep(SETTLE)
            if command and (
                os.write(master, command) != len(command) or not read_until(master, marker, WAIT)
            ):
                return f"no {marker!r} after {command!r}"
            proc.send_signal(signal.SIGTERM)
            try:
                rc = proc.wait(EXIT_WAIT)
            except subprocess.TimeoutExpired:
                return f"still running {EXIT_WAIT} s after SIGTERM"
            if rc != 0:
                return f"exit status {rc}: {proc.stderr.read()}"
            if conf.read_text() != CONFIG:
                return "console.conf was overwritten"
            return None
        finally:
            proc.kill()
            proc.wait()
            proc.stderr.close()
            os.close(master)
            os.close(slave)


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    failed = []
    for name, command, marker in CASES:
        err = run_case(os.path.abspath(sys.argv[1]), command, marker)
        print(f"{name}: {err or 'ok'}")
        if err:
            failed.append(name)
    if failed:
        print(f"FAIL: {', '.join(failed)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
