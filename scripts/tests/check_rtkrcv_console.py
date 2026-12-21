#!/usr/bin/env python3
"""Exercise the mrtk run telnet console with two independent clients."""

import argparse
import os
import re
import signal
import socket
import struct
import subprocess
import tempfile
import time
from contextlib import ExitStack, contextmanager
from pathlib import Path

from check_rtkrcv_console_slots import CONFIG as NO_INPUT
from check_rtkrcv_console_slots import free_port
from check_rtkrcv_console_stop import command_exists

PROMPT = "rtkrcv> "
TIMEOUT = 10
BUSY = "rtk server busy"
SET_REFUSED = "option not changed: rtk server busy"
LOAD_REFUSED = "options not loaded: rtk server busy"
DISPLAYS = ("status", "satellite", "observ", "navidata -G", "stream", "ssr")
SOLUTION = re.compile(r"^\d{4}/\d\d/\d\d .* H:\s*(-?\d+\.\d+)", re.M)


def wait_for(check, description):
    deadline = time.monotonic() + TIMEOUT
    while not (value := check()):
        assert time.monotonic() < deadline, description
        time.sleep(0.025)
    return value


class Console:
    def __init__(self, sock):
        self.sock = sock
        self.sock.settimeout(TIMEOUT)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.pending = b""
        self.until(PROMPT)

    def read(self, ready):
        while True:
            text = re.sub(rb"\xff[\xfb-\xfe].", b"", self.pending, flags=re.S).decode("latin1")
            text = re.sub(r"\x1b\[[0-9;]*[a-zA-Z]", "", text)
            text = text.replace(" \b", "").replace("\r\n", "\n")
            if ready(text):
                self.pending = b""
                return text
            chunk = self.sock.recv(65536)
            assert chunk, f"console closed: {text!r}"
            self.pending += chunk

    def until(self, suffix):
        return self.read(lambda text: text.endswith(suffix))[: -len(suffix)]

    def send(self, text):
        self.sock.sendall(text.encode("ascii") + b"\r")

    def run(self, command, expected=None):
        self.send(command)
        text = self.until(PROMPT)
        assert text.startswith(command + "\n"), text
        reply = text[len(command) + 1 :].rstrip("\n")
        if expected is not None:
            assert expected in reply, (command, expected, reply)
        return reply

    def interrupt(self):
        self.sock.sendall(b"\x03")
        assert "^C" in self.until(PROMPT)


@contextmanager
def server(binary, directory, config):
    (directory / "console.conf").write_text(config)
    errors = directory / "stderr"
    port = free_port()
    process = None
    with ExitStack() as stack:
        try:
            with errors.open("wb") as log:
                process = subprocess.Popen(
                    [binary, "run", "-p", str(port), "-w", "", "-t", "2", "-o", "console.conf"],
                    cwd=directory,
                    stdin=subprocess.DEVNULL,
                    stderr=log,
                )

            def connect():
                assert process.poll() is None, "mrtk exited before the console listener opened"
                try:
                    return socket.create_connection(("127.0.0.1", port), timeout=0.2)
                except ConnectionRefusedError:
                    return False

            first = stack.enter_context(wait_for(connect, "console listener did not open"))
            second = stack.enter_context(
                socket.create_connection(("127.0.0.1", port), timeout=TIMEOUT)
            )
            yield process, Console(first), Console(second)
        except BaseException as error:
            if errors.exists():
                raise AssertionError(f"{error}\nmrtk stderr:\n{errors.read_text()}") from error
            raise
        finally:
            if process is not None:
                if process.poll() is None:
                    process.kill()
                process.wait(timeout=TIMEOUT)


def check_claimed(console, state):
    """While another console holds a transition, only competing changes are busy."""
    for command in ("start", "stop", "restart"):
        assert console.run(command) == f"{BUSY} ({state})"
    assert console.run("set pos1-elmask") == SET_REFUSED
    assert console.run("set pos1-elmask 5") == SET_REFUSED
    assert console.run("load console.conf") == LOAD_REFUSED
    console.run("set console-soltype deg", "option console-soltype changed.")
    console.run("solution")
    console.send("error")
    console.interrupt()


def check_displays(console, available):
    for command in DISPLAYS:
        reply = console.run(command)
        assert (reply == BUSY) != available, (command, reply)
    if available:
        assert re.search(r"rtk server state\s*: ", console.run("status"))


def shutdown_during_confirmation(binary, directory):
    directory.mkdir()
    output = directory / "output.pos"
    output.write_bytes(b"keep\n")
    config = "inpstr1-type = off\noutstr1-type = file\noutstr1-path = output.pos\n"
    with server(binary, directory, config) as (process, first, other):
        # Prove this configuration reaches the file when overwrite is allowed.
        first.send("start")
        assert "overwrite output.pos" in first.until("? (y/n): ")
        first.send("y")
        assert "rtk server start" in first.until(PROMPT)
        first.run("stop", "rtk server stop")
        assert output.read_bytes() != b"keep\n"
        output.write_bytes(b"keep\n")

        first.send("start")
        assert "overwrite output.pos" in first.until("? (y/n): ")
        check_displays(other, True)
        check_claimed(other, "starting")
        other.send("shutdown")
        other.until("rtk server shutdown ...\n")
        # Keep the first connection open without answering the prompt.
        assert process.wait(timeout=TIMEOUT) == 0
        assert output.read_bytes() == b"keep\n"


def shell_escape(binary, directory):
    """The output of a !command is shown as it is, also where it looks like a printf format.
    A break ends the command, a disconnect does not."""
    directory.mkdir()
    lines = "100% %s%s%s\n%5000d %n\n" + "x%d" * 1000 + "\n"
    (directory / "lines.txt").write_text(lines)
    with server(binary, directory, NO_INPUT) as (process, first, other):
        assert first.run("!cat lines.txt") == lines.rstrip("\n")
        assert first.run("!cat; echo end") == "end"  # the standard input is empty
        assert first.run("!exit 3").startswith("command exec error (")
        # A break ends a command that prints nothing, with the processes it started.
        first.send("!echo pid=$$; sleep 60; echo not reached")
        pid = int(
            re.search(r"pid=(\d+)", first.read(lambda text: re.search(r"pid=\d+\n", text)))[1]
        )
        first.interrupt()
        assert not command_exists(pid)
        # A client that disconnects does not end it: its next output is dropped, later output
        # fails, so that an endless command ends.
        with socket.create_connection(first.sock.getpeername(), timeout=TIMEOUT) as sock:
            Console(sock).send("!echo > entered; sleep 1; echo end && touch finished")
            wait_for((directory / "entered").exists, "command did not start")
        wait_for((directory / "finished").exists, "command ended with its client")
        with socket.create_connection(first.sock.getpeername(), timeout=TIMEOUT) as sock:
            console = Console(sock)
            console.send("!echo pid=$$; while echo tick; do sleep 0.1; done")
            pid = int(
                re.search(r"pid=(\d+)", console.read(lambda text: re.search(r"pid=\d+\n", text)))[1]
            )
        wait_for(lambda: not command_exists(pid), "endless command outlived its client")
        assert "rtk server state" in other.run("status")
        process.send_signal(signal.SIGUSR2)
        assert process.wait(timeout=TIMEOUT) == 0


def lifecycle(binary, directory):
    directory.mkdir()
    config = (
        NO_INPUT
        + """\
outstr1-type = file
outstr1-path = output-%Y.pos
logstr1-type = file
logstr1-path = log-%Y.bin
misc-startcmd = sh hold-start
misc-stopcmd = sh hold-stop
"""
    )
    for phase in ("start", "stop"):
        (directory / f"hold-{phase}").write_text(
            f"touch entered-{phase}\n"
            "remaining=400\n"
            f'while [ "$remaining" -gt 0 ]; do [ -f release-{phase} ] && exit 0; '
            "remaining=$((remaining - 1)); sleep .05; done\n"
            "exit 1\n"
        )
    for name in ("output-%Y.pos", "log-%Y.bin"):
        (directory / name).write_text("keep\n")
    with server(binary, directory, config) as (process, first, other):
        assert first.run("stop") == "rtk server stop"
        first.run("set pos1-elmask 17", "restart to enable it")

        # Start/stop commands and confirmations hold the claim, not the displays.
        def transition(state):
            check_displays(other, True)
            check_claimed(other, state)
            other.run("option pos1-elmask", "=17")

        first.send("start")
        assert "overwrite output-%Y.pos" in first.until("? (y/n): ")
        transition("starting")
        first.send("y")
        assert "overwrite log-%Y.bin" in first.until("? (y/n): ")
        first.send("n")
        first.until(PROMPT)
        assert other.run("option pos1-elmask").startswith("*")
        assert all(
            (directory / name).read_text() == "keep\n" for name in ("output-%Y.pos", "log-%Y.bin")
        )

        # A second console may already be inside an interactive set.
        other.send("set pos1-elmask")
        other.until(": ")
        first.send("restart")
        first.until("? (y/n): ")
        first.send("y")
        first.until("? (y/n): ")
        first.send("y")
        wait_for((directory / "entered-start").exists, "start command did not run")
        other.send("5")
        assert SET_REFUSED in other.until(PROMPT)
        transition("starting")
        other.run("save staged.toml", "options saved")
        (directory / "release-start").touch()
        assert "rtk server restart" in first.until(PROMPT)
        assert re.search(r"rtk server state\s*: run", other.run("status"))
        assert not other.run("option pos1-elmask").startswith("*")
        assert "server already started" in other.run("start")

        first.send("stop")
        wait_for((directory / "entered-stop").exists, "stop command did not run")
        transition("stopping")
        (directory / "release-stop").touch()
        assert "rtk server stop" in first.until(PROMPT)
        assert re.search(r"rtk server state\s*: stop", other.run("status"))

        first.run("set pos1-elmask 5", "restart to enable it")
        first.run("set outstr1-type off", "restart to enable it")
        first.run("load staged.toml", "options loaded")
        first.run("option pos1-elmask", "=17")
        first.run("option outstr1-type", "=file")
        first.run("set outstr1-type off")
        first.run("set logstr1-type off")
        first.run("set inpstr1-format qgc")
        first.run("log console.log", "log on")
        first.run("option inpstr1-format", "=qgc")
        first.run("log off", "log off")
        assert "inpstr1-format" in (directory / "console.log").read_text()

        # Shutdown must acknowledge before an in-flight start can finish.
        (directory / "entered-start").unlink()
        (directory / "release-start").unlink()
        first.send("start")
        wait_for((directory / "entered-start").exists, "second start command did not run")
        with socket.create_connection(other.sock.getpeername(), timeout=TIMEOUT) as sock:
            shutdown = Console(sock)
            shutdown.send("shutdown")
            shutdown.until("rtk server shutdown ...\n")
            wait_for(
                lambda: other.run("restart") == "rtk server shutting down",
                "shutdown request not recorded",
            )
            assert process.poll() is None
            (directory / "release-start").touch()
            assert process.wait(timeout=TIMEOUT) == 0
        assert (directory / "rtkrcv.nav").is_file()
        trace = "".join(p.read_text() for p in directory.glob("*.trace"))
        assert trace.count("rtk server start error (server already started)\n") == 1


def exclusion(binary, directory):
    """Displays are busy only while the server opens its streams; options staged
    while running take effect at restart."""
    directory.mkdir()
    fifo = directory / "input.fifo"
    os.mkfifo(fifo)
    start_command_ran = directory / "start-command-ran"
    config = """\
inpstr1-type = file
inpstr1-path = input.fifo
inpstr1-format = ubx
pos1-posmode = single
misc-svrcycle = 20
misc-startcmd = touch start-command-ran
"""

    def check_running(cycle, mode):
        status = other.run("status")
        assert re.search(r"rtk server state\s*: run", status), status
        assert re.search(rf"processing cycle \(ms\)\s*: {cycle}$", status, re.M), status
        assert re.search(rf"positioning mode\s*: {mode}$", status, re.M), status

    def held_start(command, reply):
        # Opening the FIFO for reading blocks inside rtksvrstart() until a writer opens it.
        # A restart is also busy while it stops the old run. The start command runs after
        # that, so only a busy reply that follows it belongs to the stream open.
        start_command_ran.unlink(missing_ok=True)
        first.send(command)
        wait_for(start_command_ran.exists, "start command did not run")
        wait_for(lambda: other.run("status") == BUSY, "start did not reach the stream open")
        check_displays(other, False)
        check_claimed(other, "starting")
        # Close the writer only after the reply. On macOS a close that coincides with the
        # reader's first read can lose the end of file, and the read then never returns.
        with fifo.open("wb"):
            assert reply in first.until(PROMPT)
        check_displays(other, True)

    with server(binary, directory, config) as (process, first, other):
        first.run("set misc-svrcycle 10", "restart to enable it")
        held_start("start", "rtk server start")
        check_running(10, "single")
        other.run("load console.conf", "options loaded from console.conf. restart to enable them")
        other.run("set pos1-posmode static", "restart to enable it")
        assert other.run("option pos1-posmode").startswith("*")
        check_running(10, "single")
        held_start("restart", "rtk server restart")
        check_running(20, "static")
        assert not other.run("option pos1-posmode", "=static").startswith("*")
        first.run("stop", "rtk server stop")
        process.send_signal(signal.SIGUSR2)
        assert process.wait(timeout=TIMEOUT) == 0


def solutions(binary, directory, rover):
    directory.mkdir()
    # Constant EGM96 separation (centimetres, big endian).
    grid = directory / "grid.bin"
    grid.write_bytes(struct.pack(">h", 1725) * (1440 * 721))
    config = f"""\
inpstr1-type = file
inpstr1-path = {rover}::T::x10
inpstr1-format = sbf
pos1-posmode = single
out-height = geodetic
out-geoid = egm96
file-geoidfile = grid.bin
"""
    with server(binary, directory, config) as (process, first, other):
        first.run("start", "rtk server start")
        live = wait_for(lambda: SOLUTION.search(first.run("solution")), "no live solution")
        first.send("solution 0.1")
        first.read(SOLUTION.search)
        first.interrupt()
        first.run("stop", "rtk server stop")
        stopped = other.run("solution")
        assert live[0] in stopped, "second console lost the first console's solution"
        final = float(SOLUTION.findall(stopped)[-1])
        status = other.run("status")
        height = float(re.search(r"pos llh single .*: [^,]+,[^,]+,([^\n]+)", status)[1])
        assert abs(height - final - 17.25) <= 0.002, (height, final)
        assert other.run("solution") == ""
        # New runs exclude old events, even for a console that has not read any.
        first.run("set inpstr1-type off")
        first.run("set file-geoidfile missing.bin")
        assert "rtk server start" in first.run("start", "geoid data open error: missing.bin")
        assert first.run("solution") == ""
        process.send_signal(signal.SIGUSR2)
        assert process.wait(timeout=TIMEOUT) == 0
        trace = "".join(p.read_text() for p in directory.glob("*.trace"))
        assert "geoid data open error: missing.bin" in trace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("rover", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="rtkrcv-console-") as tmp:
        root = Path(tmp)
        shutdown_during_confirmation(args.binary.resolve(), root / "confirmation")
        shell_escape(args.binary.resolve(), root / "shell")
        lifecycle(args.binary.resolve(), root / "lifecycle")
        exclusion(args.binary.resolve(), root / "exclusion")
        solutions(args.binary.resolve(), root / "solutions", args.rover.resolve())
    print("Telnet lifecycle, configuration, and solution checks passed")


if __name__ == "__main__":
    main()
