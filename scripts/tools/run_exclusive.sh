#!/usr/bin/env bash
# run_exclusive.sh
# Run a command while holding a host-wide lock, so that only one test or
# benchmark run is active on the machine at a time.
#
# Why: the real-time replay tests use console ports that are host-wide, pace
# against the wall clock (CPU contention drops epochs and moves marginal AR
# decisions), and the test fixtures extract and delete files under tests/data/.
# Two runs at once, from two worktrees or two terminals, fail in ways that look
# like regressions.
#
# Usage:
#   scripts/tools/run_exclusive.sh [options] [--] <command> [args...]
#   scripts/tools/run_exclusive.sh --status
#
# Options:
#   --no-wait        fail at once (exit 75) when the lock is held
#   --timeout <sec>  give up waiting after <sec> seconds (exit 75); default: wait
#   --status         print who holds the lock, exit 0 if free, 1 if held
#
# Examples:
#   scripts/tools/run_exclusive.sh ctest --test-dir build --output-on-failure -j16
#   scripts/tools/run_exclusive.sh python scripts/benchmark/run_benchmark.py ...
#
# The lock is a directory (mkdir is atomic everywhere; macOS has no flock(1)).
# Once it holds the lock, the wrapper replaces itself with the command
# (exec), so the PID recorded in the lock is the command's own: the lock is
# held exactly as long as that process lives, whatever signal ends it, and
# stdin, signals and the exit status are the command's.  Nothing removes the
# lock at exit; the next run sees that the holder is gone and takes it over.
# A command started from inside a locked run (MRTK_EXCLUSIVE_HELD set) runs
# directly, so nesting does not deadlock.
#
# Environment:
#   MRTK_LOCK_DIR    lock directory (default /tmp/mrtklib-exclusive.lock)
set -u

LOCK_DIR="${MRTK_LOCK_DIR:-/tmp/mrtklib-exclusive.lock}"
POLL_SEC=5
REPORT_SEC=60

wait_mode=1
timeout_sec=0
status_only=0

usage() {
    sed -n '2,31p' "$0" | sed 's/^# \{0,1\}//'
}

while [ $# -gt 0 ]; do
    case "$1" in
    --no-wait)
        wait_mode=0
        shift
        ;;
    --timeout)
        [ $# -ge 2 ] || {
            echo "run_exclusive: --timeout needs a value" >&2
            exit 2
        }
        timeout_sec="$2"
        shift 2
        ;;
    --status)
        status_only=1
        shift
        ;;
    -h | --help)
        usage
        exit 0
        ;;
    --)
        shift
        break
        ;;
    -*)
        echo "run_exclusive: unknown option: $1" >&2
        exit 2
        ;;
    *) break ;;
    esac
done

holder_pid() {
    sed -n 's/^pid=//p' "$LOCK_DIR/owner" 2>/dev/null | head -n 1
}

# Start time of a process as ps prints it; with the PID it identifies the
# process even after the PID has been reused.
proc_start() {
    # Fixed time zone and locale: two terminals with different TZ or LANG
    # must read the same string for the same process.
    LC_ALL=C TZ=UTC ps -o lstart= -p "$1" 2>/dev/null | sed 's/^ *//;s/ *$//'
}

holder_alive() {
    local pid recorded
    pid="$(holder_pid)"
    [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null || return 1
    recorded="$(sed -n 's/^lstart=//p' "$LOCK_DIR/owner" 2>/dev/null | head -n 1)"
    [ -z "$recorded" ] || [ "$recorded" = "$(proc_start "$pid")" ]
}

describe_holder() {
    # The lock can change hands while this runs: no file is not an error.
    sed 's/^/    /' "$LOCK_DIR/owner" 2>/dev/null || echo "    (the lock is changing hands)"
}

if [ "$status_only" -eq 1 ]; then
    if [ -d "$LOCK_DIR" ] && holder_alive; then
        echo "run_exclusive: held ($LOCK_DIR)"
        describe_holder
        exit 1
    fi
    echo "run_exclusive: free ($LOCK_DIR)"
    exit 0
fi

if [ $# -eq 0 ]; then
    usage >&2
    exit 2
fi

if [ -n "${MRTK_EXCLUSIVE_HELD:-}" ]; then
    exec "$@"
fi

# Take over a lock whose holder is gone (this is also how the lock of a run
# that has finished is released).  Only one waiter at a time may do it: two
# waiters that both saw the dead holder would otherwise race, and the slower
# one would remove the lock the faster one had just taken.  The second
# directory serialises them, and the holder is checked again inside it.
REAP_DIR="$LOCK_DIR.reap"
reap_stale() {
    holder_alive && return 1
    if ! mkdir "$REAP_DIR" 2>/dev/null; then
        # Another waiter is at it.  A reap directory older than a minute was
        # left by a waiter that was killed in the few milliseconds it holds it.
        if [ -n "$(find "$REAP_DIR" -maxdepth 0 -mmin +1 2>/dev/null)" ]; then
            rmdir "$REAP_DIR" 2>/dev/null
        fi
        return 1
    fi
    local reaped=1
    # A lock directory without an owner file is a holder between mkdir and its
    # first write: give it a moment before calling it stale.
    if [ -d "$LOCK_DIR" ] && [ ! -f "$LOCK_DIR/owner" ]; then
        sleep 1
    fi
    if [ -d "$LOCK_DIR" ] && ! holder_alive; then
        local grave="$LOCK_DIR.stale.$$"
        if mv "$LOCK_DIR" "$grave" 2>/dev/null; then
            rm -rf "$grave"
            reaped=0
        fi
    fi
    rmdir "$REAP_DIR" 2>/dev/null
    return "$reaped"
}

waited=0
last_report=-$REPORT_SEC
while ! mkdir "$LOCK_DIR" 2>/dev/null; do
    if reap_stale; then
        continue
    fi
    if [ "$wait_mode" -eq 0 ]; then
        echo "run_exclusive: lock is held, not waiting (--no-wait):" >&2
        describe_holder >&2
        exit 75
    fi
    if [ "$timeout_sec" -gt 0 ] && [ "$waited" -ge "$timeout_sec" ]; then
        echo "run_exclusive: gave up after ${waited}s, lock still held:" >&2
        describe_holder >&2
        exit 75
    fi
    if [ $((waited - last_report)) -ge "$REPORT_SEC" ]; then
        echo "run_exclusive: waiting for the lock (${waited}s so far), held by:" >&2
        describe_holder >&2
        last_report=$waited
    fi
    nap=$POLL_SEC
    if [ "$timeout_sec" -gt 0 ] && [ $((timeout_sec - waited)) -lt "$nap" ]; then
        nap=$((timeout_sec - waited))
    fi
    sleep "$nap"
    waited=$((waited + nap))
done

# Until the command starts, this shell is the holder and must give the lock
# back if it stops early (--no-wait, --timeout, a signal).  After the exec
# below there is no shell left to run this.
release() {
    if [ "$(holder_pid)" = "$$" ]; then
        rm -rf "$LOCK_DIR"
    fi
}
trap release EXIT

{
    echo "pid=$$"
    echo "lstart=$(proc_start $$)"
    echo "started=$(date '+%Y-%m-%d %H:%M:%S')"
    echo "cwd=$PWD"
    echo "command=$*"
} >"$LOCK_DIR/owner"

# A ctest started without this wrapper holds no lock.  Wait for it too: it
# uses the same ports and the same fixtures.
foreign_waited=0
while pgrep -x ctest >/dev/null 2>&1; do
    if [ "$wait_mode" -eq 0 ]; then
        echo "run_exclusive: a ctest outside the lock is running, not waiting (--no-wait):" >&2
        pgrep -lx ctest >&2
        exit 75
    fi
    if [ "$timeout_sec" -gt 0 ] && [ $((waited + foreign_waited)) -ge "$timeout_sec" ]; then
        echo "run_exclusive: gave up, a ctest outside the lock is still running:" >&2
        pgrep -lx ctest >&2
        exit 75
    fi
    if [ $((foreign_waited % REPORT_SEC)) -eq 0 ]; then
        echo "run_exclusive: waiting for a ctest started outside the lock (${foreign_waited}s):" >&2
        pgrep -lx ctest >&2
    fi
    sleep "$POLL_SEC"
    foreign_waited=$((foreign_waited + POLL_SEC))
done

# A long-running `mrtk run` can be legitimate (a live receiver), so it only
# gets a warning: it shares the CPU, and the console ports if it uses them.
# The pattern is anchored to the program name, so that a shell whose command
# line merely mentions "mrtk run" does not match.
MRTK_RUN_PATTERN='^[^ ]*mrtk run( |$)'
if pgrep -f "$MRTK_RUN_PATTERN" >/dev/null 2>&1; then
    echo "run_exclusive: warning: 'mrtk run' is active on this host;" \
        "real-time replay results can be affected:" >&2
    pgrep -lf "$MRTK_RUN_PATTERN" | cut -c1-160 | sed 's/^/    /' >&2
fi

export MRTK_EXCLUSIVE_HELD=1
# exec: the command takes over this PID, which is the one in the lock, so a
# child process cannot outlive a killed wrapper and run without a lock.
# stdin, signal dispositions and the exit status are the caller's and the
# command's own (a background job would get /dev/null as stdin and ignore
# SIGINT / SIGQUIT).
trap - EXIT
exec "$@"
