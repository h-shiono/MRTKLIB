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

The shutdown stops the server before it joins the console. With the server
started by ``-s`` and a stop command that creates a file, the console is kept
busy past SIGTERM and the file must appear while ``mrtk run`` still runs:

- command: a ``!command`` that sleeps; ``mrtk run`` must still run when the
  file appears
- output: a ``!command`` that writes 3 MB in lines of 1000 bytes while the test
  does not read, given FILL seconds to fill the terminal buffer (about 640 KB on
  Linux, less on macOS); the test reads again after the file appears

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

from check_rtkrcv_console_slots import CONFIG as NO_INPUT

PROMPT = b"rtkrcv> "
# outstr1 names the options file itself, so start asks to overwrite an existing file.
CONFIG = NO_INPUT + "outstr1-type = file\noutstr1-path = console.conf\n"
START_WAIT = 5.0  # seconds for the first prompt
# The console prints its prompt before mrtk run installs its SIGTERM handler.
SETTLE = 0.5  # seconds
WAIT = 3.0  # seconds for the console to reach its wait
EXIT_WAIT = 5.0  # seconds for mrtk run to exit after SIGTERM
STOP_CONFIG = NO_INPUT + "misc-stopcmd = touch stopped\n"
BUSY_WAIT = 8  # seconds the command case keeps the console busy
FILL = 2.0  # seconds for the output case to fill the terminal buffer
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
            # Keep reading: a console that fills the terminal buffer (e.g. status 1
            # on macOS) blocks in write() and cannot see the stop request.
            rc = drain(master, proc, EXIT_WAIT)
            if rc is None:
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


STOP_CASES = [  # name, command, output that shows the console is busy, wait before SIGTERM
    ("command", f"!echo begin; sleep {BUSY_WAIT}\r".encode(), b"begin", 0.0),
    # The shell expands the line: console input is shorter than 1000 bytes.
    ("output", b"!yes $(printf %01000d 0) | head -n 3000\r", b"0" * 1000, FILL),
]


def drain(fd, proc, timeout):
    """Read ``fd`` until ``proc`` exits; return its exit status or None on timeout."""
    t_end = time.time() + timeout
    while proc.poll() is None and time.time() < t_end:
        if select.select([fd], [], [], 0.1)[0]:
            try:
                os.read(fd, 65536)
            except OSError:
                break
    try:
        return proc.wait(max(t_end - time.time(), 0.1))
    except subprocess.TimeoutExpired:
        return None


def run_stop_case(mrtk, command, marker, fill):
    """Return an error message, or None when the server stops before the console ends."""
    with tempfile.TemporaryDirectory() as work:
        conf = Path(work, "console.conf")
        conf.write_text(STOP_CONFIG)
        stopped = Path(work, "stopped")
        master, slave = os.openpty()
        proc = subprocess.Popen(
            [mrtk, "run", "-s", "-d", os.ttyname(slave), "-o", conf.name],
            cwd=work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            if not read_until(master, PROMPT, START_WAIT):
                return "no prompt"
            time.sleep(SETTLE)
            if os.write(master, command) != len(command) or not read_until(master, marker, WAIT):
                return f"no {marker[:16]!r} after {command[:16]!r}"
            time.sleep(fill)
            proc.send_signal(signal.SIGTERM)
            t_end = time.time() + WAIT
            while not stopped.exists() and time.time() < t_end:
                time.sleep(0.05)
            if not stopped.exists():
                return f"stop command did not run {WAIT} s after SIGTERM"
            if not fill and proc.poll() is not None:
                return "the console was not busy when the server stopped"
            rc = drain(master, proc, BUSY_WAIT + EXIT_WAIT)
            if rc is None:
                return "still running after the console became free"
            return f"exit status {rc}" if rc else None
        finally:
            proc.kill()
            proc.wait()
            os.close(master)
            os.close(slave)


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    failed = []
    mrtk = os.path.abspath(sys.argv[1])
    for name, command, marker in CASES:
        err = run_case(mrtk, command, marker)
        print(f"{name}: {err or 'ok'}")
        if err:
            failed.append(name)
    for name, command, marker, fill in STOP_CASES:
        err = run_stop_case(mrtk, command, marker, fill)
        print(f"{name}: {err or 'ok'}")
        if err:
            failed.append(name)
    if failed:
        print(f"FAIL: {', '.join(failed)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
