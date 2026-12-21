#!/usr/bin/env python3
"""Check that ``mrtk run`` exits on SIGTERM whatever its console is doing.

Starts ``mrtk run -s`` with no input streams and one of three consoles, brings it
into one of the states below and sends SIGTERM. The consoles:

- terminal: the default device ``/dev/tty``, ``mrtk run`` being the session leader
  of the terminal as in ``ssh -t host mrtk run``; there the system waits at exit
  for output the terminal has not read
- device: ``-d <pty>``
- remote: ``-p``

After SIGTERM the test does not read the console. ``mrtk run`` joins the console
thread before it exits, so a console that does not see the stop request keeps it
from exiting. Required each time: the stop command of the server ran, exit status
0 within EXIT_WAIT seconds. The states:

- prompt: the command prompt
- status: a repeating display between two refreshes, 60 s apart
- set: the value prompt of ``set`` without a value
- save: the overwrite confirmation of ``save`` onto an existing file; the file
  must not be overwritten
- start: the overwrite confirmation of ``start`` for an existing output file,
  which holds the start transition the shutdown waits for; the file must not be
  overwritten
- output: a ``!command`` that writes without end, given FILL seconds to fill the
  buffers of the terminal or connection the test does not read
- display: a repeating display that fills them in the same way
- command: a ``!command`` that sleeps without output
- background: the prompt, after a ``!command`` whose shell ended and left a process
- stubborn: a ``!command`` that ignores SIGTERM; it is killed after a grace time

No process of a ``!command`` may be left after the exit.

Usage:
    check_rtkrcv_console_stop.py MRTK
"""

import fcntl
import os
import re
import select
import signal
import socket
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

from check_rtkrcv_console_slots import CONFIG as NO_INPUT
from check_rtkrcv_console_slots import connect, free_port

PROMPT = b"rtkrcv> "
STOP_CONFIG = NO_INPUT + "misc-stopcmd = touch stopped\n"
# outstr1 names the options file itself, so start asks to overwrite an existing file.
FILE_CONFIG = NO_INPUT + "outstr1-type = file\noutstr1-path = console.conf\n"
START_WAIT = 5.0  # seconds for the first prompt
# The console prints its prompt before mrtk run installs its SIGTERM handler.
SETTLE = 0.5  # seconds
WAIT = 3.0  # seconds for the console to reach its state
FILL = 1.5  # seconds to fill the buffers between the console and the test
EXIT_WAIT = 5.0  # seconds for mrtk run to exit after SIGTERM (2 s of them for "stubborn")
CASES = [  # name, options file, command, output that shows the state, wait before SIGTERM
    ("prompt", STOP_CONFIG, None, None, 0.0),
    ("status", STOP_CONFIG, b"status 60\r", rb"pos llh \(deg,m\) base", 0.2),
    ("set", STOP_CONFIG, b"set pos1-posmode\r", rb"\): ", 0.0),  # "pos1-posmode (<values>): "
    ("save", STOP_CONFIG, b"save console.conf\r", rb"\(y/n\): ", 0.0),
    ("start", FILE_CONFIG, b"start\r", rb"\(y/n\): ", 0.0),
    ("output", STOP_CONFIG, b"!echo pid=$$; yes\r", rb"pid=(\d+)\s", FILL),
    ("display", STOP_CONFIG, b"status 0.001\r", rb"rtk server state", FILL),
    ("command", STOP_CONFIG, b"!echo pid=$$; sleep 60\r", rb"pid=(\d+)\s", 0.0),
    (
        "background",
        STOP_CONFIG,
        b"!echo pid=$$; sleep 60 > /dev/null 2>&1 &\r",
        rb"pid=(\d+)\s(?s:.)*rtkrcv> ",
        0.3,  # mrtk run looks every 0.1 s whether the group ended
    ),
    (
        "stubborn",
        STOP_CONFIG,
        b"!trap '' TERM; echo pid=$$; while :; do sleep 1; done\r",
        rb"pid=(\d+)\s",
        0.0,
    ),
]


def read_until(fd, pattern, timeout):
    """Return the match of ``pattern`` in what arrives on ``fd``, None after ``timeout`` seconds."""
    data = b""
    t_end = time.time() + timeout
    while not (match := re.search(pattern, data)):
        left = t_end - time.time()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            return None
        try:
            chunk = os.read(fd, 4096)
        except OSError:
            return None
        if not chunk:
            return None
        data += chunk
    return match


def signal_command(pid, sig):
    """Send ``sig`` to a !command: its process group and its shell. Return False when none is left."""
    left = False
    for send in (os.killpg, os.kill):
        try:
            send(pid, sig)
            left = True
        except (ProcessLookupError, PermissionError):
            pass
    return left


def command_exists(pid):
    """Return True while the !command runs (a killed process may take a moment to go)."""
    t_end = time.time() + 1.0
    while time.time() < t_end:
        if not signal_command(pid, 0):
            return False
        time.sleep(0.05)
    return True


def run_case(mrtk, console, config, command, pattern, wait):
    """Return an error message, or None when mrtk run exits as required."""
    with tempfile.TemporaryDirectory() as work:
        conf = Path(work, "console.conf")
        conf.write_text(config)
        remote = console == "remote"
        args, options = [], {"stdin": subprocess.DEVNULL}
        if remote:
            port = free_port()
            args = ["-p", str(port), "-w", ""]
        else:
            master, slave = os.openpty()
        if console == "device":
            args = ["-d", os.ttyname(slave)]
        elif console == "terminal":
            options = {
                "stdin": slave,
                "start_new_session": True,
                "preexec_fn": lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0),
            }
        # "start" types the command itself: with -s the server would run already.
        if config == STOP_CONFIG:
            args.append("-s")
        proc = subprocess.Popen(
            [mrtk, "run", *args, "-o", conf.name],
            cwd=work,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            **options,
        )
        sock, pid = None, None
        try:
            if remote:
                sock = connect(port, START_WAIT)
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
            fd = sock.fileno() if remote else master
            if not read_until(fd, PROMPT, START_WAIT):
                return "no prompt"
            time.sleep(SETTLE)
            if command:
                if os.write(fd, command) != len(command):
                    return "command not sent"
                match = read_until(fd, pattern, WAIT)
                if not match:
                    return f"no {pattern!r} after {command!r}"
                pid = int(match[1]) if match.groups() else None
            time.sleep(wait)
            if pid and not signal_command(pid, 0):
                return "the !command ended before SIGTERM"
            proc.send_signal(signal.SIGTERM)
            try:
                rc = proc.wait(EXIT_WAIT)
            except subprocess.TimeoutExpired:
                return f"still running {EXIT_WAIT} s after SIGTERM"
            if rc != 0:
                return f"exit status {rc}"
            if config == STOP_CONFIG and not Path(work, "stopped").exists():
                return "the stop command of the server did not run"
            if conf.read_text() != config:
                return "console.conf was overwritten"
            if pid and command_exists(pid):
                return "the !command still runs"
            return None
        finally:
            proc.kill()
            if sock:
                sock.close()
            if not remote:  # before the wait: a killed session leader waits for its output, too
                os.close(slave)
                os.close(master)
            proc.wait()
            if pid:
                signal_command(pid, signal.SIGKILL)


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    failed = []
    mrtk = os.path.abspath(sys.argv[1])
    for console in ("terminal", "device", "remote"):
        for name, *case in CASES:
            label = f"{console} {name}"
            err = run_case(mrtk, console, *case)
            print(f"{label}: {err or 'ok'}", flush=True)
            if err:
                failed.append(label)
    if failed:
        print(f"FAIL: {', '.join(failed)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
