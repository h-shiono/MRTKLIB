#!/usr/bin/env python3
"""PreToolUse hook for the Bash tool: stop four mistakes before they run.

Reads the hook JSON on stdin and, when the command would

1. run ctest without the host lock (scripts/tools/run_exclusive.sh),
2. skip git hooks or signing (--no-verify, commit -n, --no-gpg-sign),
3. push to main, or
4. merge a pull request (the maintainer merges),

answers with a "deny" decision and the reason, which the model sees. A
command that carries the marker ``MRTK_GUARD_ASK=1`` gets "ask" instead: the
user sees the reason and decides.

Anything else exits 0 with no output, which leaves the normal permission
flow untouched. An internal error also exits 0: a bug here must not block
every shell command.

Run ``guard_bash.py --selftest`` to check the rules against the built-in
table of commands that must be stopped and commands that must pass.
"""

import json
import os
import re
import shlex
import subprocess
import sys

ASK_MARKER = "MRTK_GUARD_ASK=1"
WRAPPER = "scripts/tools/run_exclusive.sh"

# Words that only introduce the real command.
PREFIX_WORDS = {
    "env",
    "time",
    "nohup",
    "command",
    "exec",
    "sudo",
    "nice",
    "caffeinate",
    "timeout",
    "gtimeout",
}
# Short options of `git commit` that take a value, attached or as the next word.
COMMIT_VALUE_FLAGS = set("mFCctuS")
# Of those, the ones whose value may be the next word (-u and -S only take an
# attached value).
COMMIT_NEXT_WORD_FLAGS = set("mFCct")
# Long options of `git commit` whose value is the next word.
COMMIT_LONG_VALUE_OPTS = {
    "--message",
    "--file",
    "--reuse-message",
    "--reedit-message",
    "--fixup",
    "--squash",
    "--author",
    "--date",
    "--template",
    "--cleanup",
    "--trailer",
    "--pathspec-from-file",
}
SHELLS = {"sh", "bash", "zsh", "dash"}
# ctest invocations that list or describe tests without running any.
CTEST_READ_ONLY = {"-N", "--show-only", "--print-labels", "--help", "-h", "--version", "-version"}
OPERATORS = {"&&", "||", ";", "|", "&", "(", ")", "|&", ";;", "\n"}

REASON_CTEST = (
    "ctest must run under the host lock: only one test or benchmark run may be active on "
    "this machine (the real-time replays share console ports and CPU, and the fixtures "
    f"extract and delete files under tests/data/). Run it as `{WRAPPER} ctest ...`; the "
    "wrapper waits for a run already in progress. Listing tests (`ctest -N`) needs no lock."
)
REASON_NO_VERIFY = (
    "Git hooks and signing must not be skipped (CLAUDE.md section 3). Find out why the "
    "hook fails and fix that."
)
REASON_PUSH_MAIN = (
    "Never push to main directly (CLAUDE.md section 3). Push the feature branch and open "
    "a pull request."
)
REASON_MERGE = (
    "Never merge a pull request (CLAUDE.md section 3): the maintainer merges, after CI and "
    "the reviews are in."
)
ESCAPE_HINT = (
    f" If this is a false positive, prefix the command with `{ASK_MARKER}`: the user is "
    "then asked instead."
)


def strip_heredocs(text):
    """Remove here-document bodies, which are data and not commands."""
    out = []
    terminator = None
    strip_tabs = False
    for line in text.split("\n"):
        if terminator is not None:
            body = line.lstrip("\t") if strip_tabs else line
            if body == terminator:
                terminator = None
            continue
        out.append(line)
        m = re.search(r"<<(-?)\s*(['\"]?)([A-Za-z_][A-Za-z0-9_]*)\2", line)
        if m:
            strip_tabs = m.group(1) == "-"
            terminator = m.group(3)
    return "\n".join(out)


def simple_commands(text):
    """Split a shell command line into simple commands (lists of words)."""
    text = strip_heredocs(text)
    # Command substitution starts a command of its own.
    text = text.replace("$(", " ( ").replace("`", " ; ")
    commands = []
    for line in text.split("\n"):
        lexer = shlex.shlex(line, posix=True, punctuation_chars=True)
        lexer.whitespace_split = True
        lexer.commenters = "#"
        try:
            tokens = list(lexer)
        except ValueError:
            # Unbalanced quote: fall back to a plain split of this line.
            tokens = line.split()
        current = []
        for tok in tokens:
            if tok in OPERATORS or (tok and set(tok) <= set("&|;()")):
                if current:
                    commands.append(current)
                current = []
                # Parentheses open and close a subshell: keep them as markers,
                # so that a `cd` inside does not count for what follows.
                commands.extend([ch] for ch in tok if ch in "()")
            else:
                current.append(tok)
        if current:
            commands.append(current)
    return commands


def strip_prefix(words):
    """Drop env assignments and wrapper words in front of the program name."""
    i = 0
    after_wrapper = False
    while i < len(words):
        w = words[i]
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", w):
            i += 1
        elif w in PREFIX_WORDS:
            after_wrapper = True
            i += 1
        elif after_wrapper and (w.startswith("-") or re.match(r"^\d+(\.\d+)?[smhd]?$", w)):
            # An option of the wrapper word, or its value (`timeout 600`, `nice -n 10`).
            i += 1
        else:
            break
    return words[i:]


def expand_nested(commands):
    """Add the commands inside `sh -c '...'` and `xargs prog` to the list."""
    result = []
    for words in commands:
        result.append(words)
        w = strip_prefix(words)
        if not w:
            continue
        prog = os.path.basename(w[0])
        if prog in SHELLS:
            # The script follows the first option group that contains `c`
            # (-c, -lc, -ec, ...). `-o <name>`, `-O <name>` and the long
            # options with a file take the next word as their value.
            idx = 1
            while idx < len(w):
                opt = w[idx]
                if opt in ("--rcfile", "--init-file"):
                    idx += 2
                    continue
                if opt[:1] not in "-+" or len(opt) < 2:
                    break
                if opt.startswith("--"):
                    idx += 1
                    continue
                if opt[0] == "-" and "c" in opt[1:]:
                    if idx + 1 < len(w):
                        # It runs in its own process: scope it like a subshell.
                        nested = expand_nested(simple_commands(w[idx + 1]))
                        result.extend([["("], *nested, [")"]])
                    break
                idx += 2 if opt[-1] in "oO" else 1
        elif prog == "xargs":
            rest = [x for x in w[1:] if not x.startswith("-")]
            if rest:
                result.append(rest)
    return result


def current_branch(cwd):
    """Name of the checked-out branch in cwd, or '' when it cannot be told."""
    try:
        res = subprocess.run(
            ["git", "-C", cwd or ".", "symbolic-ref", "--quiet", "--short", "HEAD"],
            capture_output=True,
            text=True,
            timeout=5,
            check=False,
        )
        return res.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return ""


def git_subcommand(words, cwd=""):
    """Return (subcommand, args, global_options, directory) of a git command line.

    The directory is where git will run: cwd with every `-C <dir>` applied.
    """
    i = 1
    global_opts = []
    directory = cwd
    while i < len(words) and words[i].startswith("-"):
        global_opts.append(words[i])
        if words[i] in ("-C", "-c", "--git-dir", "--work-tree") and i + 1 < len(words):
            global_opts.append(words[i + 1])
            if words[i] == "-C":
                directory = os.path.join(directory or ".", os.path.expanduser(words[i + 1]))
            i += 1
        i += 1
    if i >= len(words):
        return "", [], global_opts, directory
    return words[i], words[i + 1 :], global_opts, directory


def pushes_to_main(args, cwd):
    """True when `git push <args>` would update the remote main branch."""
    positional = []
    skip = False
    for a in args:
        if skip:
            skip = False
            continue
        if a in ("-o", "--push-option", "--repo", "--receive-pack", "--exec"):
            skip = True
            continue
        if a.startswith("-"):
            if a in ("--all", "--mirror"):
                return True
            continue
        positional.append(a)
    refspecs = positional[1:]
    if not refspecs:
        return current_branch(cwd) == "main"
    for ref in refspecs:
        dst = ref.lstrip("+").split(":")[-1]
        if dst in ("main", "refs/heads/main"):
            return True
        if dst == "HEAD" and current_branch(cwd) == "main":
            return True
    return False


def check_git(words, cwd):
    """Reason to stop a git command, or None."""
    sub, args, global_opts, cwd = git_subcommand(words, cwd)
    joined = " ".join(global_opts + args)
    if re.search(r"commit\.gpgsign=(false|0|no|off)", joined, re.I):
        return REASON_NO_VERIFY
    if sub in ("commit", "push", "merge", "rebase", "cherry-pick", "revert", "am", "pull"):
        if "--no-verify" in args or "--no-gpg-sign" in args:
            return REASON_NO_VERIFY
    if sub == "commit":
        skip_value = False
        for a in args:
            if skip_value:
                # The value of the option before it (a message, a file name).
                skip_value = False
                continue
            if a == "--":
                break
            if a in COMMIT_LONG_VALUE_OPTS:
                skip_value = True
            elif a.startswith("-") and not a.startswith("--"):
                # Walk the cluster: -n is --no-verify. The letters after an
                # option that takes a value are that value (-uno, -m"n"); when
                # the option ends the cluster, its value is the next word.
                for pos, letter in enumerate(a[1:], start=1):
                    if letter == "n":
                        return REASON_NO_VERIFY
                    if letter in COMMIT_VALUE_FLAGS:
                        skip_value = letter in COMMIT_NEXT_WORD_FLAGS and pos == len(a) - 1
                        break
    if sub == "push" and pushes_to_main(args, cwd):
        return REASON_PUSH_MAIN
    return None


def check_command(command, cwd=""):
    """Return (decision, reason) for a Bash command, or None to let it pass."""
    findings = []
    saved = []
    for words in expand_nested(simple_commands(command)):
        if words == ["("]:
            saved.append(cwd)
            continue
        if words == [")"]:
            if saved:
                cwd = saved.pop()
            continue
        w = strip_prefix(words)
        if not w:
            continue
        prog = os.path.basename(w[0])
        if prog == "cd" and len(w) > 1:
            # Later commands of the line run there (`cd other && git push`).
            cwd = os.path.join(cwd or ".", os.path.expanduser(w[1]))
            continue
        if prog == "ctest" and not (set(w[1:]) & CTEST_READ_ONLY):
            findings.append(("deny", REASON_CTEST))
        elif prog == "git":
            reason = check_git(w, cwd)
            if reason:
                findings.append(("deny", reason))
        elif prog == "gh" and w[1:3] == ["pr", "merge"]:
            findings.append(("deny", REASON_MERGE))
    if not findings:
        return None
    decisions = {d for d, _ in findings}
    reason = " ".join(dict.fromkeys(r for _, r in findings))
    if "deny" in decisions:
        if ASK_MARKER in command:
            return "ask", reason
        return "deny", reason + ESCAPE_HINT
    return "ask", reason


# (command, expected decision or None). cwd-dependent cases are not listed.
SELFTEST = [
    # must be stopped
    ("ctest --output-on-failure -j16", "deny"),
    ("cd build && ctest --output-on-failure -j16", "deny"),
    ("ctest --test-dir build -R utest_", "deny"),
    ("cmake --build build && ctest --test-dir build -L realtime 2>&1 | tail -20", "deny"),
    ("MRTK_X=1 env FOO=bar ctest -j8", "deny"),
    ("(cd build; ctest)", "deny"),
    ("bash -c 'cd build && ctest -j16'", "deny"),
    ("/opt/homebrew/bin/ctest --test-dir build", "deny"),
    ("out=$(ctest --test-dir build -R t_matrix)", "deny"),
    ("git commit --no-verify -m 'x'", "deny"),
    ("git commit -n -m 'x'", "deny"),
    ("git commit -anm 'x'", "deny"),
    ("git -c commit.gpgsign=false commit -m 'x'", "deny"),
    ("git commit --no-gpg-sign -m x", "deny"),
    ("git push --no-verify origin feat/x", "deny"),
    ("git push origin main", "deny"),
    ("git push origin HEAD:main", "deny"),
    ("git push -u origin +develop:refs/heads/main", "deny"),
    ("git add -A && git commit -m x && git push origin main", "deny"),
    ("timeout 600 ctest --test-dir build -j16", "deny"),
    ("nice -n 10 ctest -j4", "deny"),
    ("git commit -nm 'x'", "deny"),
    ("git commit -m 'message' -n", "deny"),
    ("git commit --message 'message' -n", "deny"),
    ("git commit -F msg.txt --no-verify", "deny"),
    ("bash -lc 'ctest --test-dir build -j16'", "deny"),
    ("sh -ec 'cd build; git commit --no-verify -m x'", "deny"),
    ("zsh -c 'gh pr merge 1'", "deny"),
    ("bash -o pipefail -c 'ctest -j8'", "deny"),
    ("bash -euo pipefail -c 'ctest --test-dir build'", "deny"),
    ("bash --norc -O extglob -c 'git commit -n -m x'", "deny"),
    ("(cd build && ctest -j4)", "deny"),
    # the marker turns a deny into a question to the user
    ("MRTK_GUARD_ASK=1 ctest --test-dir build -R utest_foo", "ask"),
    ("gh pr merge 123 --merge", "deny"),
    ("MRTK_GUARD_ASK=1 gh pr merge 123 --merge", "ask"),
    # must pass
    ("scripts/tools/run_exclusive.sh ctest --test-dir build --output-on-failure -j16", None),
    ("cd build && ../scripts/tools/run_exclusive.sh ctest -j16", None),
    ("ctest --test-dir build -N", None),
    ("ctest -N | tail -1", None),
    ("ctest --help", None),
    ("pgrep -x ctest; pgrep -fl 'mrtk run'", None),
    ("grep -rn ctest CLAUDE.md docs/", None),
    ("echo 'run ctest --output-on-failure later'", None),
    ("git commit -m 'test: run ctest -n in the docs'", None),
    (
        "git commit -F - <<'EOF'\nfix: x\n\nctest 389/389 passed; no git push origin main\nEOF",
        None,
    ),
    ("git commit -am 'docs: note'", None),
    ("git commit -uno -m 'docs: note'", None),
    ("git commit -m '-n is not an option here'", None),
    ("git commit -m -n", None),
    ("git commit --author 'n <n@example.org>' -m 'x'", None),
    ("bash -l script.sh", None),
    ("bash -o pipefail script.sh -c", None),
    ("x=$((1 + 2)); echo $x", None),
    ("timeout 60 ctest --test-dir build -N", None),
    ("git push -u origin docs/claude-md-refresh", None),
    ("git push origin v0.7.20", None),
    ("git push origin feat/main-loop", None),
    ("git log --oneline main..develop", None),
    ("gh pr view 734 --json state", None),
    ("gh pr create --base develop --title x --body-file b.md", None),
    ("cmake --build build -j8", None),
    ("ls build/Testing && cat build/Testing/Temporary/LastTest.log | grep ctest", None),
]


def selftest():
    """Check every SELFTEST row; return the process exit status."""
    failed = 0
    for command, expected in SELFTEST:
        got = check_command(command)
        decision = got[0] if got else None
        ok = decision == expected
        failed += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {str(decision):5} (want {str(expected):5})  {command!r}")
    print(f"{len(SELFTEST) - failed}/{len(SELFTEST)} passed")
    return 1 if failed else 0


def main():
    """Hook entry point: read the event on stdin, print a decision if any."""
    if len(sys.argv) > 1 and sys.argv[1] == "--selftest":
        return selftest()
    try:
        event = json.load(sys.stdin)
        if event.get("tool_name") != "Bash":
            return 0
        command = (event.get("tool_input") or {}).get("command") or ""
        result = check_command(command, event.get("cwd") or "")
    except Exception:  # noqa: BLE001 - never block the shell on a bug in the guard
        return 0
    if result:
        decision, reason = result
        json.dump(
            {
                "hookSpecificOutput": {
                    "hookEventName": "PreToolUse",
                    "permissionDecision": decision,
                    "permissionDecisionReason": reason,
                }
            },
            sys.stdout,
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
