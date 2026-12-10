#!/usr/bin/env python3
"""Check that ``mrtk run -p`` reclaims the slot of a console dropped without ``exit``.

Starts ``mrtk run`` with a remote console and no input streams, then opens
console sessions one after another, waits for the prompt and closes the
connection without sending ``exit``. ``mrtk run`` has 31 remote console slots;
when a dropped session keeps its slot, the connections after the 31st are
accepted and closed at once without a prompt. Every session must get a prompt.

Usage:
    check_rtkrcv_console_slots.py MRTK
"""

import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SESSIONS = 40  # more than the 31 remote console slots
PROMPT = b"rtkrcv> "
START_WAIT = 5.0  # seconds for mrtk run to open the console port
CONFIG = "inpstr1-type = off\ninpstr2-type = off\ninpstr3-type = off\npos1-posmode = single\n"
REPLAY_PORTS = range(52003, 52028)  # console ports of the real-time replay tests


def free_port():
    """A free port outside REPLAY_PORTS, which a replay started next to this test would open."""
    while True:
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        if port not in REPLAY_PORTS:
            return port


def connect(port, timeout):
    t_end = time.time() + timeout
    while True:
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=3.0)
        except OSError:
            if time.time() > t_end:
                raise
            time.sleep(0.1)


def session(port):
    """Return True when the console sends its prompt; close without exit."""
    with connect(port, 1.0) as s:
        data = b""
        while PROMPT not in data:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                return False
            if not chunk:
                return False
            data += chunk
    return True


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    mrtk = sys.argv[1]
    port = free_port()
    with tempfile.TemporaryDirectory() as work:
        Path(work, "console.conf").write_text(CONFIG)
        proc = subprocess.Popen(
            [mrtk, "run", "-p", str(port), "-w", "", "-o", "console.conf"],
            cwd=work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            connect(port, START_WAIT).close()  # this one is dropped too
            refused = []
            for i in range(1, SESSIONS + 1):
                time.sleep(0.15)  # mrtk run polls for connections every 100 ms
                if not session(port):
                    refused.append(i)
            alive = proc.poll() is None
        finally:
            proc.kill()
            err = proc.communicate()[1]

    if refused or not alive:
        print(
            f"FAIL: sessions without a prompt: {refused}, mrtk run alive={alive}", file=sys.stderr
        )
        print(err, file=sys.stderr)
        return 1
    print(f"ok: {SESSIONS} console sessions dropped without exit all got a prompt")
    return 0


if __name__ == "__main__":
    sys.exit(main())
