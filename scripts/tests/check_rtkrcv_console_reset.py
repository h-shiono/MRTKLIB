#!/usr/bin/env python3
"""Check that ``mrtk run -p`` closes a console connection it fails to open.

Starts ``mrtk run`` with a remote console and a low open-file limit, then
resets connections (RST) before ``mrtk run`` accepts them: the telnet option
negotiation it writes first fails (ECONNRESET on Linux). When the failed open
leaves the socket open, each reset costs a descriptor; once the limit is
reached ``mrtk run`` accepts no connection and the following session gets no
prompt. More resets than the limit are sent, then one session must get its
prompt. A reset that loses the race against that write is closed normally and
costs nothing, so the resets exceed the limit by more than half.

Usage:
    check_rtkrcv_console_reset.py MRTK
"""

import resource
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from check_rtkrcv_console_slots import CONFIG, START_WAIT, connect, free_port, session

NOFILE = 32  # open-file limit of mrtk run
RESETS = 80  # NOFILE + 48: up to 48 resets may lose the race


def limit_nofile():
    resource.setrlimit(resource.RLIMIT_NOFILE, (NOFILE, NOFILE))


def reset(port):
    s = connect(port, 1.0)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    s.close()  # RST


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
            preexec_fn=limit_nofile,
        )
        try:
            connect(port, START_WAIT).close()
            sent = 0
            try:
                for _ in range(RESETS):
                    time.sleep(0.15)  # mrtk run polls for connections every 100 ms
                    reset(port)
                    sent += 1
                time.sleep(0.15)
                prompt = session(port)
            except OSError:  # mrtk run no longer accepts: the backlog is full
                prompt = False
            alive = proc.poll() is None
        finally:
            proc.kill()
            err = proc.communicate()[1]

    if not prompt or not alive:
        print(
            f"FAIL: no prompt ({sent}/{RESETS} resets sent), mrtk run alive={alive}",
            file=sys.stderr,
        )
        print(err, file=sys.stderr)
        return 1
    print(f"ok: a console session got its prompt after {RESETS} reset connections")
    return 0


if __name__ == "__main__":
    sys.exit(main())
