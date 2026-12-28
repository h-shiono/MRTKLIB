#!/usr/bin/env python3
"""Check that ``status`` of ``mrtk run`` lists every RTCM 3 message type it counted.

Writes an RTCM 3 file with COUNT frames of each of TYPES, message types the
decoder has no case for (it counts them without decoding the body), and starts
``mrtk run`` with that file as input stream 1 and a remote console. Then sends
``status`` until the ``# of rtcm1 messages`` line lists every type with COUNT.
The list is longer than 1024 bytes, more than the line buffer ``status`` used
to build it in.

Usage:
    check_rtkrcv_status_rtcm.py MRTK
"""

import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TYPES = [*range(1138, 1230), *range(1269, 1300)]
COUNT = 1000
PROMPT = b"rtkrcv> "
START_WAIT = 5.0  # seconds for mrtk run to open the console port
READ_WAIT = 30.0  # seconds for mrtk run to read the file
LABEL = "# of rtcm1 messages"
REPLAY_PORTS = range(52003, 52028)  # console ports of the real-time replay tests


def crc24q(data):
    crc = 0
    for byte in data:
        crc ^= byte << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
    return crc & 0xFFFFFF


def frame(msg_type):
    """RTCM 3 frame whose 2-byte body holds only the message type."""
    head = bytes([0xD3, 0x00, 0x02, msg_type >> 4, (msg_type & 0xF) << 4])
    return head + crc24q(head).to_bytes(3, "big")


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


def read_prompt(s):
    """Return what the console sends up to its next prompt; b"" if it closes."""
    data = b""
    while not data.endswith(PROMPT):
        chunk = s.recv(4096)
        if not chunk:
            return b""
        data += chunk
    return data


def rtcm1_line(text):
    for line in text.splitlines():
        if line.startswith(LABEL):
            return line.split(":", 1)[1].strip()
    return None


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    mrtk = sys.argv[1]
    expected = ",".join(f"{t}({COUNT})" for t in TYPES)
    port = free_port()
    with tempfile.TemporaryDirectory() as work:
        rtcm = Path(work, "types.rtcm3")
        rtcm.write_bytes(b"".join(frame(t) for _ in range(COUNT) for t in TYPES))
        Path(work, "status.conf").write_text(
            f"inpstr1-type = file\ninpstr1-path = {rtcm}\ninpstr1-format = rtcm3\n"
            "inpstr2-type = off\ninpstr3-type = off\npos1-posmode = single\n"
        )
        proc = subprocess.Popen(
            [mrtk, "run", "-p", str(port), "-w", "", "-o", "status.conf", "-s"],
            cwd=work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        line = None
        try:
            with connect(port, START_WAIT) as s:
                read_prompt(s)
                t_end = time.time() + READ_WAIT
                while time.time() < t_end:
                    s.sendall(b"status\r")
                    out = read_prompt(s)
                    if not out:
                        break  # console closed: mrtk run died
                    line = rtcm1_line(out.decode("ascii", "replace"))
                    if line == expected:
                        break
                    time.sleep(0.5)
            alive = proc.poll() is None
        finally:
            proc.kill()
            err = proc.communicate()[1]

    if line != expected or not alive:
        print(f"FAIL: mrtk run alive={alive}", file=sys.stderr)
        print(f"expected {LABEL}: {expected}", file=sys.stderr)
        print(f"last     {LABEL}: {line}", file=sys.stderr)
        print(err, file=sys.stderr)
        return 1
    print(f"ok: status lists {len(TYPES)} RTCM 3 types ({len(expected)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
