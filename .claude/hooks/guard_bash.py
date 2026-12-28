#!/usr/bin/env python3
"""PreToolUse hook for the Bash tool: stop nine mistakes before they run.

Reads the hook JSON on stdin and, when the command would

1. run ctest without the host lock (scripts/tools/run_exclusive.sh),
2. skip git hooks or signing (--no-verify, commit -n, --no-gpg-sign),
3. push to main,
4. merge a pull request, with `gh pr merge` or through `gh api` (the
   maintainer merges),
5. rewrite or delete history (reset --hard, a forced push, branch -D,
   filter-branch, filter-repo, update-ref -d) or delete untracked files
   (clean with --force),
6. throw away uncommitted work or a worktree (checkout or restore of paths,
   checkout / switch with --force, stash drop / clear, worktree remove),
7. change on GitHub what an edit does not take back: create or edit a
   release or add a file to it, close or delete an issue, close a pull
   request, edit, archive or delete a project item; or delete a release,
   delete or replace one of its files, or
8. set the label `gate-change`, the maintainer's sign-off on changed test
   gates, or
9. publish, with a commit, a push or a gh command, text that matches the
   local list of terms that stay out of public text
   (`.claude/private-terms.local`, one regular expression a line; a clone
   without that file has no item 9),

answers with a "deny" decision and the reason, which the model sees. A
command that carries the marker ``MRTK_GUARD_ASK=1`` gets "ask" instead: the
user sees the reason and decides. The marker does not help for item 5, for
the deletions and the replacement of item 7, or for item 8. For item 5 the
permission rules of .claude/settings.json refuse those commands outright in
their plain spelling, and this hook keeps that for the spellings a prefix
rule cannot match (`git -C <dir> ...`, `sh -c '...'`, `... | xargs git ...`).

How far it reads. The hook has the text of the command and nothing else.

- Commands. It takes every command the shell would run from that text: the
  parts between `;`, `&&`, `|` and newlines, the body of a loop or a
  conditional, command and process substitution (inside double quotes too),
  the script of `sh -c` and the command of `xargs`. A newline inside quotes
  and a line continued with a backslash stay in their command. The body of a
  here-document is data and not commands, except for what the shell runs
  from it: a `$(...)` behind an unquoted delimiter.
- The program. In each command it is the word behind env assignments, shell
  reserved words (`do`, `then`, `!`, `{`) and the wrapper words listed
  below (env, sudo, timeout, ...), with or without a path.
- A first word it does not know may be a launcher (`stdbuf`, `ssh host`,
  `find -exec`) or the value of a wrapper option the tables do not list. The
  hook cannot tell, so every later word that names git, gh or a shell is
  read as a command of its own: a doubt stops the command. The price is
  that `echo git reset --hard` is stopped as well. ctest has no such
  fallback, because its name is an ordinary argument (`grep ctest`): behind
  a launcher that is not in the list, a ctest passes.
- Options. A long option counts by any prefix (`--har`), a value attached
  or as the next word is not read as flags, and the `--no-` form of an
  option that makes a command harmless takes that reading back.

Item 9 reads more than the command. For a commit: the message, the tracked
files against HEAD and the files a `git add` of the same line brings in. For
a push: the branch names and the commits the remote does not have yet. For
gh: the words of the command and the files it takes a body from. It looks at
added lines only, and it leaves alone a gh command that only reads (`gh pr
view`, a GET) or that names another repository. A file name may hold a
variable assigned on the same line (`S=/tmp/x; gh pr comment 1 -F $S/b.md`).
What it cannot read stops the command, with the reason: a file named through
a loop variable, a body from a pipe, text from `$(...)` other than a
here-document of the line, more commits or files than it reads in its time
(6 of the hook's 10 seconds). The index and the files are read before the
command runs: what an earlier part of the same line changes (`sed -i ... &&
git commit -a`) is seen at the push, not at the commit.

Outside its reach is what the text does not show: `eval`, `env -S`, a
variable or an alias that expands to a command, a script or a program that
runs git itself, and a `gh api` request whose body or query is in a file
or a here-document (`--input`, `-F query=@file`). And `git checkout <commit>
<path>` without `--` reads like a branch name. The hook guards against a
mistake; it is not a sandbox.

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
import shutil
import subprocess
import sys
import tempfile
import time

ASK_MARKER = "MRTK_GUARD_ASK=1"
SIGNOFF_LABEL = "gate-change"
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
    # precommand modifiers of zsh
    "builtin",
    "nocorrect",
    "noglob",
    "-",
}
# Reserved words of the shell that stand in front of a command
# (`for b in ...; do git branch -D $b; done`, `if ...; then ...`).
SHELL_KEYWORDS = {"!", "{", "if", "then", "elif", "else", "while", "until", "do", "coproc"}
# Programs with a rule here, and the ones whose arguments are a command again.
GUARDED = {"git", "gh", "ctest", "cd", "xargs", "sh", "bash", "zsh", "dash"}
# Of those, the ones looked for behind a first word the hook does not know.
# Not ctest: the name is an ordinary argument too (`grep ctest`, `pgrep ctest`).
FALLBACK = {"git", "gh", "sh", "bash", "zsh", "dash"}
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
REASON_REWRITE = (
    "`git {what}` rewrites or deletes what cannot be brought back, and a branch or "
    "worktree that looks finished may hold another session's work (CLAUDE.md section 3). "
    "Another spelling of it is refused too: say what you wanted to reach and leave the "
    "command to the user."
)
REASON_DISCARD = (
    "`git {what}` throws away uncommitted work, which cannot be undone (CLAUDE.md "
    "section 3). Look at what would be lost first (`git status --short`, `git diff`, "
    "`git stash list`) and get the user's confirmation."
)
REASON_GH_PUBLIC = (
    "`gh {what}` is seen at once and an edit does not take it back: a published release "
    "is archived and announced, closing notifies everyone subscribed, and a project item "
    "moved to Done closes its issue (CLAUDE.md sections 3 and 8). Show the user what will "
    "be created or changed and get the confirmation for this command."
)
REASON_GH_ASSET = (
    "`gh {what}` deletes a release, or deletes or replaces one of its files. A published "
    "asset is never replaced (CLAUDE.md section 3): others pin it by name and checksum, "
    "and a changed dataset is a new `<name>-v<N+1>`. Say what you wanted to reach and "
    "leave the command to the user."
)
REASON_GH_SIGNOFF = (
    f"The label `{SIGNOFF_LABEL}` is the maintainer's sign-off that the changed test gates "
    "of a pull request were read (docs/dev/test-gates.md). The session that changed the "
    "gates does not set it: state the old and the new values in the pull request and "
    "leave the label to the maintainer. Another label is added with `gh pr edit "
    "--add-label <name>`, where the hook can read the name."
)
# Item 9. The list is a local file: `.claude/*` is ignored, and so is this name.
TERMS_FILE = os.path.join(".claude", "private-terms.local")
# The hook has 10 seconds (.claude/settings.json); past them it is killed and
# the command runs unchecked, so the scan gives up earlier and says so.
SCAN_SECONDS = 6
SCAN_FILE_BYTES = 1_000_000
SCAN_MAX_FILES = 200
SCAN_MAX_COMMITS = 200
SCAN_BYTES = 20_000_000
REASON_TERMS = (
    "This would publish text that matches the local list of terms that stay out of public "
    "text (" + TERMS_FILE + "): {hits}. Reword it and leave the term out."
)
REASON_TERMS_SCAN = (
    "The check against the local list of terms that stay out of public text ("
    + TERMS_FILE
    + ") could not be done: {why}. Nothing says this command is free of them."
)
# Options of gh subcommands other than `api` that name a file with the text.
GH_FILE_OPTS = {"-F", "--body-file", "--notes-file"}
# gh commands that send no text of ours: whole groups, and the verbs that read.
GH_READ_GROUPS = {"auth", "browse", "search", "status", "config", "completion", "help", "event"}
GH_READ_VERBS = {"view", "list", "checks", "status", "diff", "download", "watch", "checkout"}
# Stands in a word for the output of `$(...)` inside double quotes: one
# character that no command line holds, so that item 9 can tell that part of
# the word is not in the text. For every other rule it is a letter like any.
SUBSTITUTED = "\ue000"
ASSIGNMENT = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)=(.*)$", re.S)
VARIABLE = re.compile(r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}|\$([A-Za-z_][A-Za-z0-9_]*)")
ESCAPE_HINT = (
    f" If this is a false positive, or the user has agreed to this command, prefix it "
    f"with `{ASK_MARKER}`: the user is then asked instead."
)
# `gh api` endpoints that merge: a pull request, or one branch into another.
# A repository endpoint of the REST API starts with repos/<owner>/<repo>/ or
# repositories/<id>/, with or without a host. A path segment that only has the
# same name further in (contents/docs/releases/<file>) is a file, not the
# endpoint. A word with a variable in front of the segment is taken for one:
# the hook cannot see what it expands to.
GH_REPO = (
    r"^(?:(?:https?://[^/]+(?:/api/v3)?)?/?(?:repos/[^/]+/[^/]+|repositories/[^/]+)"
    r"|[^?]*\$[^?]*)/"
)
# The repository an endpoint names, when it is written out.
GH_REPO_NAMED = re.compile(r"^(?:https?://[^/]+(?:/api/v3)?)?/?repos/([^/]+/[^/]+)(?:/|$)")
GH_MERGE_ENDPOINT = re.compile(GH_REPO + r"(?:pulls/[^/]+/merge|merges)$")
GH_MERGE_MUTATIONS = ("mergePullRequest", "enablePullRequestAutoMerge", "mergeBranch")
# Options of `gh api` that take their value as the next word.
GH_API_FIELD_OPTS = {"-f", "-F", "--field", "--raw-field"}
GH_API_VALUE_OPTS = GH_API_FIELD_OPTS | {
    "-X",
    "--method",
    "-H",
    "--header",
    "--input",
    "-q",
    "--jq",
    "-t",
    "--template",
    "-p",
    "--preview",
    "--hostname",
    "--cache",
}
# gh subcommands that change what an edit does not take back, and the ones
# that delete a release or one of its files.
GH_PUBLIC = (
    ("release", "create"),
    ("release", "edit"),
    ("release", "upload"),
    ("issue", "close"),
    ("issue", "delete"),
    ("pr", "close"),
    ("project", "item-edit"),
    ("project", "item-archive"),
    ("project", "item-delete"),
)
GH_ASSET = (("release", "delete"), ("release", "delete-asset"))
# The same through `gh api`. releases, releases/<id>, releases/assets/<id> and
# releases/<id>/assets; generate-notes only returns text.
GH_RELEASE_ENDPOINT = re.compile(GH_REPO + r"releases(?:/[^/]+|/assets/[^/]+|/[^/]+/assets)?$")
GH_ISSUE_ENDPOINT = re.compile(GH_REPO + r"(?:issues|pulls)/[^/]+$")
# Labels are also given when an issue is created (POST issues).
GH_LABELABLE_ENDPOINT = re.compile(GH_REPO + r"(?:issues|pulls)(?:/[^/]+)?$")
GH_LABELS_ENDPOINT = re.compile(GH_REPO + r"issues/[^/]+/labels$")
# A JSON body given on the command line (`--input - <<< '{...}'`).
GH_JSON_CLOSED = re.compile(r"""["']?state["']?\s*:\s*["']?closed""", re.I)
GH_JSON_SIGNOFF = re.compile(r"""["']?labels["']?\s*:\s*\[[^\]]*""" + SIGNOFF_LABEL, re.I)
GH_PUBLIC_MUTATIONS = (
    "closeIssue",
    "closePullRequest",
    "deleteIssue",
    "updateProjectV2ItemFieldValue",
    "clearProjectV2ItemFieldValue",
    "archiveProjectV2Item",
    "deleteProjectV2Item",
)
# An option that takes its value as the next word hides the command behind it
# when the value is read as the program name, or as flag letters. The tables
# below list those options for every place where this hook skips options.
#
# Options of xargs (BSD and GNU). The GNU long options with an optional value
# (--eof, --replace, --max-lines) only take it attached, with `=`.
XARGS_VALUE_FLAGS = {
    "-I",
    "-J",
    "-L",
    "-n",
    "-P",
    "-R",
    "-S",
    "-s",
    "-E",
    "-d",
    "-a",
    "--arg-file",
    "--delimiter",
    "--max-args",
    "--max-procs",
    "--max-chars",
    "--process-slot-var",
}
# Options of the wrapper words. `-s` is a signal for timeout and a flag for
# caffeinate and sudo, so the table is per word.
PREFIX_VALUE_FLAGS = {
    "env": {"-u", "--unset", "-C", "--chdir"},
    "sudo": {"-u", "--user", "-g", "--group", "-C", "-D", "-h", "-p", "-R", "-T", "-U"},
    "timeout": {"-s", "--signal", "-k", "--kill-after"},
    "gtimeout": {"-s", "--signal", "-k", "--kill-after"},
    "nice": {"-n", "--adjustment"},
    "caffeinate": {"-t", "-w"},
    "exec": {"-a"},
    "time": {"-o", "--output", "-f", "--format"},
}
# Global options of git, in front of the subcommand.
GIT_GLOBAL_VALUE_OPTS = {
    "-C",
    "-c",
    "--git-dir",
    "--work-tree",
    "--namespace",
    "--super-prefix",
    "--config-env",
    "--attr-source",
}
# Options with a value of the git subcommands that discards_work() looks at:
# (short letters, long options). The letters after such a short option in a
# cluster are its value (`restore -sRELEASE`, `clean -enode_modules`), and so
# is the word after it, or after the long option written without `=`
# (`clean --exclude -n`). Neither is a flag.
GIT_VALUE_OPTS = {
    "restore": ("s", {"--source"}),
    "clean": ("e", {"--exclude"}),
    "push": ("o", {"--push-option", "--repo", "--receive-pack", "--exec"}),
    "branch": ("u", {"--set-upstream-to"}),
    "checkout": ("bB", {"--orphan", "--conflict"}),
    "switch": ("cC", {"--orphan", "--conflict"}),
    "update-ref": ("m", set()),
}


def heredoc_operators(line, stack):
    """The here-document operators of one line: [(strip tabs, delimiter, quoted)], continued.

    `<<` starts a here-document only where the shell reads an operator: not
    inside quotes (`python3 -c 'print(1 << n)'`), not in arithmetic
    (`$((1 << n))`), not in a comment, and not as part of a here-string
    (`<<<`). `stack` holds the contexts open at the start of the line and is
    updated: a quote or a `$(` can stay open over a line end. `continued` is
    true when the line ends with a backslash that joins the next line to it.
    """
    ops = []
    word_start = True
    continued = False
    i = 0
    n = len(line)
    while i < n:
        ch = line[i]
        nxt = line[i + 1 : i + 2]
        top = stack[-1] if stack else ""
        if top == "'":
            if ch == "'":
                stack.pop()
            i += 1
            continue
        if ch == "\\":
            continued = i + 1 == n and top != "$'"
            word_start = False
            i += 2
            continue
        if top == "$'":
            if ch == "'":
                stack.pop()
            i += 1
            continue
        if top == '"':
            if ch == '"':
                stack.pop()
            elif ch == "$" and nxt == "(":
                arithmetic = line[i + 2 : i + 3] == "("
                stack.append("((" if arithmetic else "$(")
                word_start = True
                i += 3 if arithmetic else 2
                continue
            elif ch == "`":
                stack.append("`")
                word_start = True
            i += 1
            continue
        if top in ("((", "(a"):
            if ch == "(":
                stack.append("(a")
            elif ch == ")" and top == "(a":
                stack.pop()
            elif ch == ")" and nxt == ")":
                stack.pop()
                i += 1
            i += 1
            continue
        # Command context: the top level, `$(...)`, `(...)` or backticks.
        if ch == "#" and word_start:
            break
        if ch == "`":
            if top == "`":
                stack.pop()
            else:
                stack.append("`")
            word_start = True
        elif ch == "'":
            stack.append("'")
            word_start = False
        elif ch == '"':
            stack.append('"')
            word_start = False
        elif ch == "$" and nxt == "'":
            stack.append("$'")
            word_start = False
            i += 1
        elif ch in "$<>" and nxt == "(":
            arithmetic = ch == "$" and line[i + 2 : i + 3] == "("
            stack.append("((" if arithmetic else "$(")
            word_start = True
            i += 2 if arithmetic else 1
        elif ch == "(":
            # `((` where a command starts is arithmetic. Read as two subshells
            # it could turn a shift (`(( x << 2 ))`) into a here-document.
            arithmetic = nxt == "(" and word_start
            stack.append("((" if arithmetic else "(")
            word_start = True
            i += 1 if arithmetic else 0
        elif ch == ")":
            if top in ("$(", "("):
                stack.pop()
            word_start = True
        elif ch == "<" and nxt == "<":
            if line[i + 2 : i + 3] == "<":
                i += 3
                word_start = True
                continue
            j = i + 2
            strip_tabs = line[j : j + 1] == "-"
            j += strip_tabs
            while line[j : j + 1] in (" ", "\t"):
                j += 1
            delimiter = []
            quoted = False
            while j < n and line[j] not in " \t;&|<>()":
                c = line[j]
                if c in "'\"":
                    end = line.find(c, j + 1)
                    end = n if end < 0 else end
                    delimiter.append(line[j + 1 : end])
                    quoted = True
                    j = end + 1
                elif c == "\\":
                    delimiter.append(line[j + 1 : j + 2])
                    quoted = True
                    j += 2
                else:
                    delimiter.append(c)
                    j += 1
            if delimiter or quoted:
                ops.append((strip_tabs, "".join(delimiter), quoted))
            word_start = True
            i = j
            continue
        else:
            word_start = ch in " \t;&|"
        i += 1
    return ops, continued


def split_heredocs(text):
    """Take the here-document bodies out of a script: (script without them, bodies, places).

    A body is data, not commands. It starts on the line after the one that
    ends the command with the operator, so not while a quote is open and not
    after a backslash at the line end. `bodies` is a list of
    (delimiter, quoted, text) in the order of the operators, and `places`
    gives for each the number of script lines in front of it.
    """
    out = []
    bodies = []
    places = []
    pending = []
    stack = []
    current = None
    for line in text.split("\n"):
        if current is not None:
            strip_tabs, delimiter, quoted, lines = current
            if (line.lstrip("\t") if strip_tabs else line) == delimiter:
                bodies.append((delimiter, quoted, "\n".join(lines)))
                places.append(len(out))
                current = (*pending.pop(0), []) if pending else None
            else:
                lines.append(line)
            continue
        out.append(line)
        ops, continued = heredoc_operators(line, stack)
        pending += ops
        in_quote = bool(stack) and stack[-1] in ("'", '"', "$'")
        if pending and not in_quote and not continued:
            current = (*pending.pop(0), [])
    if current is not None:
        bodies.append((current[1], current[2], "\n".join(current[3])))
        places.append(len(out))
    return "\n".join(out), bodies, places


def heredoc_commands(body):
    """The commands the shell runs from the body of an unquoted here-document.

    Such a body is data that the shell expands like a double-quoted word:
    what stands in a `$(...)` or between backticks in it runs.
    """
    out = []
    i = 0
    while i < len(body):
        if body[i] == "\\":
            i += 2
        elif body.startswith("$((", i):
            end = closing_paren(body, i + 2)
            out += heredoc_commands(body[i + 3 : end])
            i = end + 1
        elif body.startswith("$(", i):
            end = closing_paren(body, i + 2)
            out.append(body[i + 2 : end])
            i = end + 1
        elif body[i] == "`":
            end = body.find("`", i + 1)
            end = len(body) if end < 0 else end
            out.append(body[i + 1 : end])
            i = end + 1
        else:
            i += 1
    return out


def strip_heredocs(text):
    """Remove here-document bodies, which are data and not commands.

    What the body of a here-document with an unquoted delimiter runs comes
    back where the body stood, each command substitution as a subshell: the
    commands on the lines behind it come after it, as they do in the shell.
    """
    script, bodies, places = split_heredocs(text)
    lines = script.split("\n")
    for (_, quoted, body), place in reversed(list(zip(bodies, places))):
        if not quoted:
            ran = ["( " + strip_heredocs(inner) + "\n)" for inner in heredoc_commands(body)]
            lines[place:place] = ran
    return "\n".join(lines)


def heredoc_bodies(text):
    """The here-document bodies of a command line: the data `strip_heredocs` removes."""
    out = []
    terminator = None
    strip_tabs = False
    for line in text.split("\n"):
        if terminator is not None:
            body = line.lstrip("\t") if strip_tabs else line
            if body == terminator:
                terminator = None
            else:
                out.append(line)
            continue
        m = re.search(r"<<(-?)\s*(['\"]?)([A-Za-z_][A-Za-z0-9_]*)\2", line)
        if m:
            strip_tabs = m.group(1) == "-"
            terminator = m.group(3)
    return "\n".join(out)


def without_redirections(words):
    """The words of a command without its redirections (`2>&1`, `> file`, `<< EOF`).

    The words come apart at the operator (`2`, `>&`, `1`), so the operator
    goes with the word after it and with a file descriptor number before it.
    """
    out = []
    skip = False
    for w in words:
        if skip:
            skip = False
        elif re.fullmatch(r"[<>&|-]*[<>][<>&|-]*", w):
            if out and out[-1].isdigit() and len(out[-1]) < 3:
                out.pop()
            skip = True
        else:
            out.append(w)
    return out


def closing_paren(text, start):
    """Index of the `)` that closes the `(` in front of `start`, or len(text)."""
    depth = 1
    i = start
    while i < len(text):
        ch = text[i]
        if ch == "\\":
            i += 1
        elif ch in "'\"":
            end = text.find(ch, i + 1)
            if end < 0:
                return len(text)
            i = end
        elif ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return len(text)


def logical_lines(text):
    """Split a script at the newlines that end a command.

    Returns (line, substitutions) pairs. A newline inside quotes belongs to
    the quoted word (a commit message, the script of `sh -c`), and a
    backslash in front of a newline joins the two lines. Command and process
    substitution outside quotes becomes a subshell in the line. Inside double
    quotes the shell runs `$(...)` and backticks too: their text is returned
    in `substitutions`, to be read as commands of their own. Inside single
    quotes nothing runs.
    """
    lines = []
    cur = []
    subs = []
    quote = None
    word_start = True
    i = 0
    while i < len(text):
        ch = text[i]
        nxt = text[i + 1 : i + 2]
        if quote == "'":
            cur.append(ch)
            if ch == "'":
                quote = None
            i += 1
        elif ch == "\\" and nxt:
            if nxt != "\n":
                cur.append(ch + nxt)
                word_start = False
            i += 2
        elif quote == '"':
            if ch == "$" and nxt == "(":
                end = closing_paren(text, i + 2)
                subs.append(text[i + 2 : end])
                cur.append(SUBSTITUTED)
                i = end + 1
            elif ch == "`":
                end = text.find("`", i + 1)
                end = len(text) if end < 0 else end
                subs.append(text[i + 1 : end])
                cur.append(SUBSTITUTED)
                i = end + 1
            else:
                cur.append(ch)
                if ch == '"':
                    quote = None
                i += 1
        elif ch == "\n":
            lines.append(("".join(cur), subs))
            cur, subs, word_start = [], [], True
            i += 1
        elif ch == "#" and word_start:
            end = text.find("\n", i)
            i = len(text) if end < 0 else end
        elif ch in "$<>" and nxt == "(":
            cur.append(" ( ")
            word_start = True
            i += 2
        elif ch == "$" and nxt == "'":
            # $'...': a backslash escapes the quote, which shlex does not know.
            end = i + 2
            while end < len(text) and text[end] != "'":
                end += 2 if text[end] == "\\" else 1
            body = text[i + 2 : end].replace("\\n", "\n").replace("'", " ")
            cur.append("'" + body + "'")
            word_start = False
            i = end + 1
        elif ch == "`":
            cur.append(" ; ")
            word_start = True
            i += 1
        else:
            if ch in "'\"":
                quote = ch
            cur.append(ch)
            word_start = ch in " \t;&|()"
            i += 1
    lines.append(("".join(cur), subs))
    return lines


def simple_commands(text):
    """Split a shell command line into simple commands (lists of words)."""
    commands = []
    for line, substitutions in logical_lines(strip_heredocs(text)):
        lexer = shlex.shlex(line, posix=True, punctuation_chars=True)
        lexer.whitespace_split = True
        # logical_lines() has removed the comments; `#` inside a word is text.
        lexer.commenters = ""
        try:
            tokens = list(lexer)
        except ValueError:
            # Unbalanced quote: fall back to a plain split, a command per line.
            tokens = [tok for part in line.split("\n") for tok in (*part.split(), ";")]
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
        for body in substitutions:
            # It runs in its own process: scope it like a subshell. The no-op
            # in front keeps it apart from the last command of the line, which
            # a `(` directly behind it would mark as holding a substitution.
            commands.extend([[":"], ["("], *simple_commands(body), [")"]])
    return commands


def abbrev(word, *names):
    """True when `word` is one of the long options `names`, or a prefix of one.

    git and the GNU tools take a long option by any unambiguous prefix
    (`git reset --har`, `xargs --max-a 1`). A prefix that is ambiguous is an
    error there, so reading it as the option named here stops nothing that
    would have run. `=value` is not part of the name.
    """
    stem = word.split("=", 1)[0]
    return len(stem) > 2 and stem.startswith("--") and any(n.startswith(stem) for n in names)


def takes_next_word(word, value_opts):
    """True when the option `word` has its value in the next word."""
    if word in value_opts:
        return True
    return "=" not in word and abbrev(word, *(o for o in value_opts if o.startswith("--")))


def strip_prefix(words):
    """Drop env assignments and wrapper words in front of the program name."""
    i = 0
    wrapper = None
    while i < len(words):
        w = words[i]
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", w) or w in SHELL_KEYWORDS:
            i += 1
        elif os.path.basename(w) in PREFIX_WORDS:
            wrapper = os.path.basename(w)
            i += 1
        elif wrapper and w.startswith("-"):
            # An option of the wrapper word, with its value when that is the
            # next word (`env -u VAR`, `timeout -s KILL`).
            i += 2 if takes_next_word(w, PREFIX_VALUE_FLAGS.get(wrapper, ())) else 1
        elif wrapper and re.match(r"^\d+(\.\d+)?[smhd]?$", w):
            # The duration of `timeout 600`.
            i += 1
        else:
            break
    return words[i:]


def candidates(words):
    """The command lines to check in one simple command.

    Normally one: the words from the program name on. When that name is not
    one the hook knows, it may be a launcher that runs the rest (`stdbuf`,
    `ssh host`, `find -exec`), or the value of a wrapper option the tables
    above do not list (`exec -a name git ...`). The hook cannot tell, so
    every later word that names git, gh or a shell starts a candidate too:
    a doubt stops the command.
    """
    w = strip_prefix(words)
    if not w:
        return []
    if os.path.basename(w[0]) in GUARDED:
        return [w]
    return [w] + [w[j:] for j in range(1, len(w)) if os.path.basename(w[j]) in FALLBACK]


def expand_nested(commands):
    """Add the commands inside `sh -c '...'` and `xargs prog` to the list."""
    result = []
    for words in commands:
        result.append(words)
        for w in candidates(words):
            result.extend(nested_commands(w))
    return result


def nested_commands(w):
    """The commands that the shell or xargs command line `w` runs."""
    result = []
    if w:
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
            # Skip the options of xargs itself; the options of the program
            # it runs stay (`xargs git branch -D`). That program may be a
            # shell or a wrapper again (`xargs sh -c '...'`).
            idx = 1
            while idx < len(w) and w[idx].startswith("-"):
                idx += 2 if takes_next_word(w[idx], XARGS_VALUE_FLAGS) else 1
            if idx < len(w):
                result.extend(expand_nested([w[idx:]]))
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
        if words[i] in GIT_GLOBAL_VALUE_OPTS and i + 1 < len(words):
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
        if takes_next_word(a, ("-o", "--push-option", "--repo", "--receive-pack", "--exec")):
            skip = True
            continue
        if a.startswith("-"):
            if abbrev(a, "--all", "--mirror"):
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


def option_sets(args, value_letters="", value_longs=()):
    """Split the arguments of a git subcommand at `--`.

    Returns the long options (without `=value`), the letters of the short
    option clusters and the positional words in front of `--`, and the words
    after it (None when there is no `--`). A short option in `value_letters`
    takes a value: the rest of its cluster, or the next word when it ends the
    cluster. A long option in `value_longs` written without `=` takes the next
    word. A value is neither flag letters nor a positional word.
    """
    longs, shorts, positional = set(), set(), []
    skip_value = False
    for i, a in enumerate(args):
        if skip_value:
            skip_value = False
            continue
        if a == "--":
            return longs, shorts, positional, args[i + 1 :]
        if a.startswith("--"):
            longs.add(a.split("=", 1)[0])
            skip_value = "=" not in a and abbrev(a, *value_longs)
        elif a.startswith("-") and len(a) > 1:
            for pos, letter in enumerate(a[1:], start=1):
                shorts.add(letter)
                if letter in value_letters:
                    skip_value = pos == len(a) - 1
                    break
        else:
            positional.append(a)
    return longs, shorts, positional, None


def discards_work(sub, args):
    """Return (what, escapable) when `git <sub> <args>` destroys work, or None.

    Not escapable: history and untracked files, which the permission rules
    refuse outright. Escapable: uncommitted work, which the user may confirm.
    `git checkout <commit> <path>` without `--` is not recognised: it reads
    like a branch name.
    """
    longs, shorts, positional, paths = option_sets(args, *GIT_VALUE_OPTS.get(sub, ("", ())))

    def has(*names):
        # The options that destroy are matched by prefix (`--har`, `--forc`);
        # the ones that make a command harmless (`--dry-run`, `--staged`)
        # only in full, so that a doubt stops the command.
        return any(abbrev(opt, *names) for opt in longs)

    force = has("--force") or "f" in shorts
    if sub == "reset" and has("--hard"):
        return "reset --hard", False
    if sub == "push":
        if force or has("--force-with-lease", "--mirror"):
            return "push --force", False
        # The repository and the refspecs may follow `--`. No remote name
        # starts with `+`, so every word is looked at.
        if any(ref.startswith("+") for ref in positional + (paths or [])):
            return "push +<refspec>", False
    if sub == "branch" and ("D" in shorts or (force and (has("--delete") or "d" in shorts))):
        return "branch -D", False
    if sub in ("filter-branch", "filter-repo"):
        return sub, False
    if sub == "update-ref" and ("d" in shorts or has("--delete")):
        return "update-ref -d", False
    # The `--no-` form takes a harmless reading back, wherever it stands
    # (`restore --staged --no-staged`): git lets the last one win, the hook
    # does not weigh the order.
    dry_run = ("n" in shorts or "--dry-run" in longs) and not has("--no-dry-run")
    if sub == "clean" and force and not dry_run:
        return "clean --force", False
    if sub == "checkout" and (force or paths or "." in positional):
        return ("checkout --force" if force else "checkout -- <path>"), True
    if sub == "switch" and (force or has("--discard-changes")):
        return "switch --discard-changes", True
    if sub == "restore":
        staged = ("--staged" in longs or "S" in shorts) and not has("--no-staged")
        worktree = has("--worktree") or "W" in shorts
        if worktree or not staged:
            return "restore", True
    if sub == "stash" and positional[:1] in (["drop"], ["clear"]):
        return "stash " + positional[0], True
    if sub == "worktree" and positional[:1] == ["remove"]:
        return "worktree remove", True
    return None


def check_git(words, cwd):
    """Findings of a git command line: a list of (reason, escapable)."""
    sub, args, global_opts, cwd = git_subcommand(words, cwd)
    findings = [(reason, True) for reason in git_rule_reasons(sub, args, global_opts, cwd)]
    hit = discards_work(sub, args)
    if hit:
        what, escapable = hit
        template = REASON_DISCARD if escapable else REASON_REWRITE
        findings.append((template.format(what=what), escapable))
    return findings


def git_rule_reasons(sub, args, global_opts, cwd):
    """Reasons to stop a git command that skips hooks or pushes to main: both when both hold."""
    reasons = []
    if skips_hooks(sub, args, global_opts):
        reasons.append(REASON_NO_VERIFY)
    if sub == "push" and pushes_to_main(args, cwd):
        reasons.append(REASON_PUSH_MAIN)
    return reasons


def skips_hooks(sub, args, global_opts):
    """True when a git command line skips the hooks or the signature."""
    joined = " ".join(global_opts + args)
    if re.search(r"commit\.gpgsign=(false|0|no|off)", joined, re.I):
        return True
    if sub in ("commit", "push", "merge", "rebase", "cherry-pick", "revert", "am", "pull"):
        if any(abbrev(a, "--no-verify", "--no-gpg-sign") for a in args):
            return True
    if sub == "commit":
        skip_value = False
        for a in args:
            if skip_value:
                # The value of the option before it (a message, a file name).
                skip_value = False
                continue
            if a == "--":
                break
            if takes_next_word(a, COMMIT_LONG_VALUE_OPTS):
                skip_value = True
            elif a.startswith("-") and not a.startswith("--"):
                # Walk the cluster: -n is --no-verify. The letters after an
                # option that takes a value are that value (-uno, -m"n"); when
                # the option ends the cluster, its value is the next word.
                for pos, letter in enumerate(a[1:], start=1):
                    if letter == "n":
                        return True
                    if letter in COMMIT_VALUE_FLAGS:
                        skip_value = letter in COMMIT_NEXT_WORD_FLAGS and pos == len(a) - 1
                        break
    return False


def gh_runs(words, *names):
    """True when the gh command line `words` may run the subcommand `names`.

    Options may stand in front of and between the names (`gh pr -R o/r
    merge`). The word after an option may be its value or the next name; the
    hook has no table of gh options, so it reads it whichever way matches.
    """
    want = list(names)
    after_option = False
    for w in words[1:]:
        if not want:
            break
        if w.startswith("-"):
            after_option = "=" not in w
        elif w == want[0]:
            want.pop(0)
            after_option = False
        elif after_option:
            after_option = False
        else:
            return False
    return not want


def gh_api_request(words):
    """Method, path candidates and fields of a `gh api` command line.

    The hook does not know which word is the endpoint, so every word that is
    not an option and not the value of one is a candidate, without its query
    string. Leaving the values out matters: a comment whose body is read from
    `docs/releases/notes.md` is not a request to a `releases` endpoint.
    """
    args = words[1:]
    method = ""
    has_body = False
    fields = []
    paths = []
    value_of = ""
    for a in args:
        if value_of:
            if value_of in ("-X", "--method"):
                method = a
            elif value_of in GH_API_FIELD_OPTS:
                fields.append(a)
            value_of = ""
        elif a in GH_API_VALUE_OPTS:
            value_of = a
            has_body = has_body or a in GH_API_FIELD_OPTS or a == "--input"
        elif a.startswith("--method="):
            method = a.split("=", 1)[1]
        elif a.startswith(("--field=", "--raw-field=")):
            has_body = True
            fields.append(a.split("=", 1)[1])
        elif a.startswith("--input="):
            has_body = True
        elif a.startswith("-X"):
            method = a[2:]
        elif a.startswith(("-f", "-F")):
            has_body = True
            fields.append(a[2:])
        elif not a.startswith("-"):
            paths.append(a.split("?")[0].rstrip("/"))
    # Without a method gh sends GET, or POST when there are fields.
    method = method.upper() or ("POST" if has_body else "GET")
    return method, paths, fields


def gh_merges(words):
    """True when a gh command line merges a pull request or a branch."""
    if gh_runs(words, "pr", "merge"):
        return True
    if not gh_runs(words, "api"):
        return False
    if any(name in a for a in words[1:] for name in GH_MERGE_MUTATIONS):
        return True
    # A GET of pulls/<n>/merge only asks whether the pull request is merged.
    method, paths, _ = gh_api_request(words)
    return method != "GET" and any(GH_MERGE_ENDPOINT.search(p) for p in paths)


def option_values(args, *flags):
    """Values given to the options `flags`, attached or as the next word, split at commas."""
    values = []
    for i, a in enumerate(args):
        for flag in flags:
            if a == flag:
                values.append(args[i + 1] if i + 1 < len(args) else "")
            elif a.startswith(flag + "="):
                values.append(a[len(flag) + 1 :])
            elif len(flag) == 2 and a.startswith(flag) and not a.startswith("--"):
                values.append(a[2:])
    return [v.strip().lower() for value in values for v in value.split(",")]


def gh_sets_signoff(words):
    """True when a gh command line adds the sign-off label to an issue or a pull request."""
    args = words[1:]
    for kind in ("pr", "issue"):
        if gh_runs(words, kind, "edit") and SIGNOFF_LABEL in option_values(args, "--add-label"):
            return True
        if gh_runs(words, kind, "create") and SIGNOFF_LABEL in option_values(args, "--label", "-l"):
            return True
    if not gh_runs(words, "api"):
        return False
    if any("addLabelsToLabelable" in a for a in args):
        # A label is added by its node id there: the hook cannot see which one.
        return True
    method, paths, fields = gh_api_request(words)
    if method in ("GET", "DELETE"):
        return False
    named = [a for a in args if SIGNOFF_LABEL in a.lower()]
    if named and any(GH_LABELS_ENDPOINT.search(p) for p in paths):
        return True
    in_labels = any(f.startswith("labels") and SIGNOFF_LABEL in f.lower() for f in fields)
    in_labels = in_labels or bool(GH_JSON_SIGNOFF.search(" ".join(args)))
    return in_labels and any(GH_LABELABLE_ENDPOINT.search(p) for p in paths)


def check_gh(words):
    """Findings of a gh command line: a list of (reason, escapable).

    Every rule is looked at: one request can do two things (a GraphQL document
    with two mutations), and the one the user may confirm must not hide the
    one that is refused.
    """
    findings = []
    if gh_merges(words):
        findings.append((REASON_MERGE, True))
    if gh_sets_signoff(words):
        findings.append((REASON_GH_SIGNOFF, False))
    args = words[1:]
    for names in GH_ASSET:
        if gh_runs(words, *names):
            findings.append((REASON_GH_ASSET.format(what=" ".join(names)), False))
    clobber = any(a == "--clobber" or a.startswith("--clobber=") for a in args)
    if gh_runs(words, "release", "upload") and clobber and "--clobber=false" not in args:
        findings.append((REASON_GH_ASSET.format(what="release upload --clobber"), False))
    for names in GH_PUBLIC:
        if gh_runs(words, *names):
            findings.append((REASON_GH_PUBLIC.format(what=" ".join(names)), True))
    if not gh_runs(words, "api"):
        return findings
    text = " ".join(args)
    for name in GH_PUBLIC_MUTATIONS:
        if name in text:
            findings.append((REASON_GH_PUBLIC.format(what=f"api graphql ({name})"), True))
    if ("updateIssue" in text or "updatePullRequest" in text) and "CLOSED" in text:
        findings.append((REASON_GH_PUBLIC.format(what="api graphql (state: CLOSED)"), True))
    method, paths, fields = gh_api_request(words)
    if method == "GET":
        return findings
    release = [p for p in paths if GH_RELEASE_ENDPOINT.search(p)]
    if any(not p.endswith(("releases/generate-notes", "releases/latest")) for p in release):
        if method == "DELETE":
            findings.append((REASON_GH_ASSET.format(what="api -X DELETE (release)"), False))
        else:
            findings.append((REASON_GH_PUBLIC.format(what=f"api -X {method} (release)"), True))
    closes = any(f.replace('"', "").replace("'", "").lower() == "state=closed" for f in fields)
    closes = closes or bool(GH_JSON_CLOSED.search(text))
    if closes and any(GH_ISSUE_ENDPOINT.search(p) for p in paths):
        findings.append((REASON_GH_PUBLIC.format(what="api (state=closed)"), True))
    return findings


class ScanError(Exception):
    """The check against the local list of terms could not be done."""


class TermScan:
    """Item 9: look for the terms of the local list in what a command publishes.

    A commit, a push and a gh command carry text to a public place. The text
    is in the command, in a file the command names, in the changes about to
    be committed or in the commits about to be pushed; the hook collects it
    and searches it for the regular expressions of `TERMS_FILE`. Without that
    file there is nothing to do. A list that cannot be read, or a scan that
    fails, stops the command: silence there would read as "nothing found".
    """

    def __init__(self, command, fixed=None):
        """Start a scan for one command line; `fixed` is a list that replaces the file."""
        self.command = command
        self.fixed = fixed
        self.lists = {}
        self.added = []
        self.variables = {}
        # True while the command looked at is followed by `$(...)` outside quotes.
        self.follows = False
        self.deadline = time.monotonic() + SCAN_SECONDS

    def note(self, words):
        """Remember the variables a simple command assigns (`S=/tmp/x`, `export S=...`)."""
        for w in words:
            found = ASSIGNMENT.match(w)
            if found:
                self.variables[found.group(1)] = self.expand(found.group(2))
            elif w not in ("export", "local", "declare", "typeset", "readonly"):
                break

    def expand(self, text):
        """`text` with the variables assigned earlier on the line filled in; others stay."""

        def value(found):
            return self.variables.get(found.group(1) or found.group(2), found.group(0))

        return VARIABLE.sub(value, text)

    def unseen(self, words, texts):
        """Add what stands for a command substitution in `words`, or say it cannot be read.

        `git commit -m "$(cat <<'EOF' ... EOF)"` takes its message from a
        here-document of the line, which the hook can read. Any other
        substitution (`--body "$(cat notes.md)"`) is text it does not have.
        """
        if not self.follows and not any(SUBSTITUTED in w for w in words):
            return texts
        bodies = heredoc_bodies(self.command)
        if not bodies:
            raise ScanError("part of the command comes from a command substitution")
        return texts + [("a here-document of the command line", bodies)]

    def must_exist(self, cwd):
        """Refuse to guess when the directory of the command is not known."""
        if cwd and not os.path.isdir(cwd):
            # `cd "$dir" && git push`: the hook cannot tell which checkout.
            raise ScanError(f"the directory {cwd} is not there to look at")

    def tick(self):
        """Stop the scan when its time is up."""
        if time.monotonic() > self.deadline:
            raise ScanError("the scan took too long")

    def git_out(self, cwd, *args, may_fail=False):
        """Standard output of `git <args>` run in cwd; None for a failure that `may_fail` allows."""
        self.tick()
        left = self.deadline - time.monotonic()
        try:
            done = subprocess.run(
                ["git", *args], cwd=cwd or None, capture_output=True, timeout=left, check=False
            )
        except subprocess.TimeoutExpired as exc:
            raise ScanError("the scan took too long") from exc
        except OSError as exc:
            raise ScanError(f"git {args[0]} did not run") from exc
        if done.returncode != 0:
            if may_fail:
                return None
            raise ScanError(f"git {args[0]} failed")
        if len(done.stdout) > SCAN_BYTES:
            raise ScanError(f"git {args[0]} gives more than {SCAN_BYTES // 1_000_000} MB to read")
        return done.stdout.decode("utf-8", "replace")

    def repo_dirs(self, cwd):
        """The checkout cwd is in and the main checkout of its repository, or None."""
        if cwd and not os.path.isdir(cwd):
            return None
        out = self.git_out(cwd, "rev-parse", "--show-toplevel", "--git-common-dir", may_fail=True)
        if out is None:
            return None
        top, common = out.split("\n")[:2]
        common = os.path.abspath(os.path.join(cwd or ".", common))
        return top, os.path.dirname(common)

    def terms(self, cwd):
        """The compiled list for the repository of cwd: [(line number, pattern)]."""
        if self.fixed is not None:
            return self.fixed
        # A command outside any repository (`cd /tmp && gh issue comment ...`)
        # is checked with the list of the project the session runs in. Inside
        # another repository its own list counts, and it may have none.
        dirs = self.repo_dirs(cwd) or self.repo_dirs(os.environ.get("CLAUDE_PROJECT_DIR") or "")
        if not dirs:
            return []
        # A worktree has no local files: the list lives in the main checkout.
        path = next(
            (p for p in (os.path.join(d, TERMS_FILE) for d in dirs) if os.path.isfile(p)), ""
        )
        if path not in self.lists:
            self.lists[path] = load_terms(path) if path else []
        return self.lists[path]

    def read(self, cwd, name):
        """Text of a file the command names, or None when it is not there (yet)."""
        if name in ("", "-"):
            return None
        name = self.expand(name)
        if "$" in name or "`" in name:
            # A loop variable, a command substitution: which file is not known.
            raise ScanError(f"the file name {name} holds a variable the hook cannot resolve")
        self.tick()
        try:
            with open(os.path.join(cwd or ".", os.path.expanduser(name)), "rb") as fh:
                return fh.read(SCAN_FILE_BYTES).decode("utf-8", "replace")
        except OSError:
            return None

    def named_files(self, cwd, names):
        """Texts of the files a command reads its message or body from.

        A file that is not there is written by the same command line
        (`cat > f <<EOF ...; gh pr create -F f`), and `-` is its standard
        input: then the here-documents of the line are the text to look at.
        Without one the text is not in the command (`... | gh pr comment -F -`)
        and the hook says so; the rest of the line (`cd /home/me/...`) is not
        what goes out, and is not searched in its place.
        """
        texts = []
        for name in names:
            text = self.read(cwd, name)
            if text is not None:
                texts.append((f"file {name}", text))
            elif heredoc_bodies(self.command):
                texts.append(("a here-document of the command line", heredoc_bodies(self.command)))
            else:
                source = "standard input" if name in ("", "-") else f"the file {name}"
                raise ScanError(f"{source} is not there to read")
        return texts

    def commit_texts(self, args, cwd):
        """What `git commit <args>` would record: message, changes, new files."""
        self.must_exist(cwd)
        texts = [("the commit command", " ".join(args))]
        texts += self.named_files(cwd, commit_message_files(args))
        # The index is not final when the hook runs (`git add f && git commit`),
        # so the changes are the tracked files against HEAD, staged or not.
        opts = ("-U0", "--no-color", "--no-ext-diff", "--no-textconv")
        diff = self.git_out(cwd, "diff", "HEAD", *opts, may_fail=True)
        if diff is None:  # no commit yet
            diff = self.git_out(cwd, "diff", "--cached", *opts)
        texts.append(("the uncommitted changes", added_lines(diff)))
        # Files that `git add` of the same command line brings in for the first time.
        for where, add_args in self.added:
            longs, shorts, positional, paths = option_sets(add_args)
            specs = positional + (paths or [])
            if "u" in shorts or "--update" in longs:
                continue
            if not specs and "A" not in shorts and not any(abbrev(o, "--all") for o in longs):
                continue
            listed = self.git_out(where, "ls-files", "-o", "--exclude-standard", "-z", "--", *specs)
            names = [n for n in listed.split("\0") if n]
            if len(names) > SCAN_MAX_FILES:
                raise ScanError(f"{len(names)} untracked files would be added")
            for name in names:
                texts.append((f"new file {name}", name + "\n" + (self.read(where, name) or "")))
        return self.unseen(args, texts)

    def push_texts(self, args, cwd):
        """What `git push <args>` would publish: ref names and the new commits."""
        longs, shorts, positional, paths = option_sets(args, *GIT_VALUE_OPTS["push"])
        if "n" in shorts or any(abbrev(o, "--dry-run") for o in longs):
            return []
        self.must_exist(cwd)
        words = positional + (paths or [])
        # Without a refspec the current branch goes out, under its own name.
        names = words if len(words) > 1 else [current_branch(cwd)]
        texts = [("the push command", " ".join(names))]
        if "d" in shorts or any(abbrev(o, "--delete") for o in longs):
            return texts
        revs = []
        for ref in words[1:]:
            source = ref.lstrip("+").split(":")[0]
            if source and source != "tag":
                name = source + "^{commit}"
                if self.git_out(cwd, "rev-parse", "--quiet", "--verify", name, may_fail=True):
                    revs.append(source)
        if any(abbrev(o, "--all", "--branches", "--mirror") for o in longs):
            revs.append("--branches")
        if any(abbrev(o, "--tags", "--mirror", "--follow-tags") for o in longs):
            revs.append("--tags")
        revs = revs or ["HEAD"]
        # New is what the remote does not have: not reachable from its branches
        # as this checkout last saw them. Commits merged in from there are old.
        # A URL in place of a remote name counts against every remote.
        remotes = self.git_out(cwd, "remote").split()
        seen = f"--remotes={words[0]}" if words and words[0] in remotes else "--remotes"
        count = int(self.git_out(cwd, "rev-list", "--count", *revs, "--not", seen) or 0)
        if count > SCAN_MAX_COMMITS:
            raise ScanError(f"{count} commits would be pushed, too many to read")
        log = self.git_out(
            cwd,
            "log",
            "--format=%x00%h%n%B%x01",
            "-p",
            "-U0",
            "--cc",
            "--no-color",
            "--no-ext-diff",
            "--no-textconv",
            *revs,
            "--not",
            seen,
        )
        for chunk in log.split("\0")[1:]:
            head, _, patch = chunk.partition("\x01")
            commit, _, message = head.partition("\n")
            texts.append((f"commit {commit}", message + "\n" + added_lines(patch)))
        return texts

    def gh_texts(self, words, cwd):
        """What a gh command sends: its words, and the files it reads a body from."""
        self.must_exist(cwd)
        args = words[1:]
        here = origin_slug(self, cwd)
        named = [repo_slug(v) for v in option_values(args, "--repo", "-R")]
        files = []
        inline = []
        if gh_runs(words, "api"):
            _, paths, fields = gh_api_request(words)
            named += [m.group(1).lower() for m in map(GH_REPO_NAMED.match, paths) if m]
            for field in fields:
                key, _, value = field.partition("=")
                if value.startswith("@"):
                    # The value is read from that file; its name is not sent.
                    files.append(value[1:])
                    inline.append(key)
                else:
                    inline.append(field)
            inline += paths
            files += [a for a in raw_option_values(args, "--input")]
        else:
            value_of = ""
            for a in args:
                if value_of:
                    (files if value_of in GH_FILE_OPTS else inline).append(a)
                    value_of = ""
                elif a in GH_FILE_OPTS or a in ("-R", "--repo"):
                    value_of = a
                elif a.startswith(("--body-file=", "--notes-file=")):
                    files.append(a.split("=", 1)[1])
                elif a.startswith("-F") and len(a) > 2:
                    files.append(a[2:])
                else:
                    inline.append(a)
        # Another repository has its own rules. When every repository the
        # command names is written out (no placeholder, no variable) and none
        # is this one, the text does not go here.
        written = [n for n in named if not re.search(r"[{$:]", n)]
        if here and named and len(written) == len(named) and here not in written:
            return []
        texts = [("the gh command", " ".join(inline))] + self.named_files(cwd, files)
        return self.unseen(words, texts)

    def findings(self, cwd, collect):
        """Findings for the texts `collect()` returns: a list of (reason, escapable)."""
        try:
            terms = self.terms(cwd)
            if not terms:
                return []
            hits = []
            for label, text in collect():
                for line, pattern in terms:
                    self.tick()
                    found = pattern.search(text)
                    if found:
                        hits.append(f"{label}: '{found.group(0)}' (line {line} of the list)")
        except ScanError as exc:
            return [(REASON_TERMS_SCAN.format(why=exc), True)]
        if not hits:
            return []
        shown = "; ".join(hits[:5]) + (f"; and {len(hits) - 5} more" if len(hits) > 5 else "")
        return [(REASON_TERMS.format(hits=shown), True)]

    def git(self, words, cwd):
        """Findings of a git command line."""
        words = [self.expand(w) for w in without_redirections(words)]
        sub, args, _, where = git_subcommand(words, cwd)
        if sub == "add":
            self.added.append((where, args))
        if sub == "commit":
            return self.findings(where, lambda: self.commit_texts(args, where))
        if sub == "push":
            return self.findings(where, lambda: self.push_texts(args, where))
        return []

    def gh(self, words, cwd):
        """Findings of a gh command line."""
        words = [self.expand(w) for w in without_redirections(words)]
        if not gh_sends_text(words):
            return []
        return self.findings(cwd, lambda: self.gh_texts(words, cwd))


def raw_option_values(args, flag):
    """Values of the option `flag` as written: attached with `=` or the next word."""
    values = []
    for i, a in enumerate(args):
        if a == flag and i + 1 < len(args):
            values.append(args[i + 1])
        elif a.startswith(flag + "="):
            values.append(a[len(flag) + 1 :])
    return values


def gh_sends_text(words):
    """False for a gh command line that only reads (`gh pr view`, a GET through `gh api`).

    The hook has no table of what every gh command sends, so the ones that
    read are listed and every other one is searched.
    """
    if gh_runs(words, "api"):
        return gh_api_request(words)[0] != "GET"
    names = []
    value_of = False
    for w in words[1:]:
        if value_of:
            value_of = False
        elif w in ("-R", "--repo"):
            value_of = True
        elif not w.startswith("-"):
            names.append(w)
    return not (
        names[:1] and names[0] in GH_READ_GROUPS or names[1:2] and names[1] in GH_READ_VERBS
    )


def load_terms(path):
    """Read the list: one regular expression a line, case ignored, `#` starts a comment line."""
    try:
        with open(path, encoding="utf-8") as fh:
            lines = fh.read().split("\n")
    except (OSError, UnicodeError) as exc:
        raise ScanError(f"{path} cannot be read") from exc
    terms = []
    for number, line in enumerate(lines, start=1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        try:
            pattern = re.compile(line, re.IGNORECASE)
        except re.error as exc:
            raise ScanError(f"line {number} of {path} is not a regular expression") from exc
        if pattern.search(""):
            raise ScanError(f"line {number} of {path} matches the empty text")
        terms.append((number, pattern))
    return terms


def added_lines(diff):
    """The lines a diff adds, file names included; ` +` is a merge's combined diff."""
    return "\n".join(ln for ln in diff.split("\n") if ln[:1] == "+" or ln[:2] == " +")


def commit_message_files(args):
    """Files `git commit` reads its message from (-F, --file, in a cluster too)."""
    files = []
    skip = False
    for i, a in enumerate(args):
        nxt = args[i + 1] if i + 1 < len(args) else ""
        if skip:
            skip = False
        elif a == "--":
            break
        elif abbrev(a, "--file"):
            files.append(a.split("=", 1)[1] if "=" in a else nxt)
            skip = "=" not in a
        elif takes_next_word(a, COMMIT_LONG_VALUE_OPTS):
            skip = True
        elif a.startswith("-") and not a.startswith("--"):
            for pos, letter in enumerate(a[1:], start=1):
                if letter in COMMIT_VALUE_FLAGS:
                    last = pos == len(a) - 1
                    if letter == "F":
                        files.append(nxt if last else a[pos + 1 :])
                    skip = last and letter in COMMIT_NEXT_WORD_FLAGS
                    break
    return files


def repo_slug(text):
    """`owner/repo` in lower case from a repository name, a host path or a URL."""
    parts = [p for p in re.split(r"[/:]", text.strip().lower()) if p]
    if len(parts) < 2:
        return text.strip().lower()
    return parts[-2] + "/" + (parts[-1][:-4] if parts[-1].endswith(".git") else parts[-1])


def origin_slug(scan, cwd):
    """`owner/repo` of the remote origin, or '' when it cannot be told."""
    url = scan.git_out(cwd, "remote", "get-url", "origin", may_fail=True)
    return repo_slug(url) if url else ""


def check_command(command, cwd="", terms=None):
    """Return (decision, reason) for a Bash command, or None to let it pass.

    `terms` replaces the local list of terms (item 9): the self-test gives its own.
    """
    findings = []
    scan = TermScan(command, terms)
    saved = []
    commands = list(expand_nested(simple_commands(command)))
    for index, words in enumerate(commands):
        scan.follows = commands[index + 1 : index + 2] == [["("]]
        if words == ["("]:
            saved.append(cwd)
            continue
        if words == [")"]:
            if saved:
                cwd = saved.pop()
            continue
        scan.note(words)
        for w in candidates(words):
            prog = os.path.basename(w[0])
            if prog == "cd" and len(w) > 1:
                # Later commands of the line run there (`cd other && git push`).
                cwd = os.path.join(cwd or ".", os.path.expanduser(scan.expand(w[1])))
            elif prog == "ctest" and not any(a.split("=", 1)[0] in CTEST_READ_ONLY for a in w[1:]):
                findings.append((REASON_CTEST, True))
            elif prog == "git":
                findings.extend(check_git(w, cwd))
                findings.extend(scan.git(w, cwd))
            elif prog == "gh":
                findings.extend(check_gh(w))
                findings.extend(scan.gh(w, cwd))
    if not findings:
        return None
    reason = " ".join(dict.fromkeys(r for r, _ in findings))
    if not all(escapable for _, escapable in findings):
        return "deny", reason
    if ASK_MARKER in command:
        return "ask", reason
    return "deny", reason + ESCAPE_HINT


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
    ("gh api -X PUT repos/h-shiono/MRTKLIB/pulls/1/merge", "deny"),
    ("gh api --method PUT /repos/o/r/pulls/12/merge -f merge_method=squash", "deny"),
    ("gh api -XPUT repos/o/r/pulls/$PR/merge", "deny"),
    ("gh api repos/o/r/merges -f base=develop -f head=feat/x", "deny"),
    (
        "gh api graphql -f query='mutation { mergePullRequest(input: {}) { clientMutationId } }'",
        "deny",
    ),
    # history and untracked files: refused with or without the marker
    ("git reset --hard", "deny"),
    ("git -C ../MRTKLIB-sim reset --hard HEAD~1", "deny"),
    ("cd ../MRTKLIB-sim && git reset --hard origin/develop", "deny"),
    ("bash -c 'git reset --hard'", "deny"),
    ("MRTK_GUARD_ASK=1 git -C ../MRTKLIB-sim reset --hard", "deny"),
    ("git push --force origin feat/x", "deny"),
    ("git -C ../x push -f origin feat/x", "deny"),
    ("git push --force-with-lease=feat/x origin feat/x", "deny"),
    ("git push origin +feat/x", "deny"),
    ("git branch -D feat/x", "deny"),
    ("git -C ../x branch -D feat/x", "deny"),
    ("git branch --delete --force feat/x", "deny"),
    ("git branch -d -f feat/x", "deny"),
    ("git branch --merged | xargs git branch -D", "deny"),
    ("git branch --merged | xargs -n 1 git branch -D", "deny"),
    ("git filter-branch --tree-filter 'rm -f x' HEAD", "deny"),
    ("git filter-repo --path data --invert-paths", "deny"),
    ("git update-ref -d refs/heads/feat/x", "deny"),
    ("git clean -fd", "deny"),
    ("git clean -xfd", "deny"),
    ("git -C ../x clean -fdx", "deny"),
    ("git clean --force -d tests/data", "deny"),
    ("sh -c 'git clean -fd'", "deny"),
    ("MRTK_GUARD_ASK=1 git clean -fd", "deny"),
    # an option value must not be read as the program, a flag or a refspec
    ("git push origin -- +feat/x", "deny"),
    ("git push -o ci.skip origin +feat/x", "deny"),
    ("git branch --merged | xargs --max-args 1 git branch -D", "deny"),
    ("git branch --merged | xargs --max-args=1 git branch -D", "deny"),
    ("git branch --merged | xargs -I{} sh -c 'git branch -D {}'", "deny"),
    ("git clean -fd -enode_modules", "deny"),
    ("git clean -f -e .env", "deny"),
    ("git --namespace x reset --hard", "deny"),
    ("env -u GIT_DIR git reset --hard", "deny"),
    ("sudo -u build git clean -fd", "deny"),
    ("timeout -s KILL 600 ctest --test-dir build -j16", "deny"),
    ("env -u PYTHONPATH ctest -j8", "deny"),
    ("git restore -sRELEASE .", "deny"),
    ("git restore -s RELEASE src/pos/mrtk_ppp.c", "deny"),
    ("git --namespace x stash drop", "deny"),
    ("git clean -fd --exclude -n", "deny"),
    # a long option by an unambiguous prefix, as git and GNU tools take it
    ("git reset --har", "deny"),
    ("git -C ../other reset --har HEAD~1", "deny"),
    ("git push --forc origin feat/x", "deny"),
    ("git push --force-with-leas origin feat/x", "deny"),
    ("git push --mirr", "deny"),
    ("git push --al", "deny"),
    ("git clean --forc -d", "deny"),
    ("git clean -fd --excl -n", "deny"),
    ("git branch --delete --forc feat/x", "deny"),
    ("git branch --del -f feat/x", "deny"),
    ("git update-ref --del refs/heads/feat/x", "deny"),
    ("git commit --no-verif -m x", "deny"),
    ("git commit --no-gpg-sig -m x", "deny"),
    ("git checkout --forc develop", "deny"),
    ("git switch --discard-chang develop", "deny"),
    ("git restore --source=HEAD~1 --worktr src/pos/mrtk_ppp.c", "deny"),
    ("git branch --merged | xargs --max-a 1 git branch -D", "deny"),
    ("timeout --sig KILL 600 ctest --test-dir build -j16", "deny"),
    # the program by its path
    ("/usr/bin/git reset --hard", "deny"),
    ("/opt/homebrew/bin/ctest -j4", "deny"),
    ("git branch --merged | /usr/bin/xargs git branch -D", "deny"),
    ("/bin/bash -lc 'git reset --hard'", "deny"),
    ("/opt/homebrew/bin/gh pr merge 831", "deny"),
    ("/usr/bin/env git reset --hard", "deny"),
    ("/usr/bin/env ctest -j4", "deny"),
    # the body of a loop or a conditional, and a line continued with `\`
    ("for b in a b; do git branch -D $b; done", "deny"),
    ("if true; then git reset --hard; fi", "deny"),
    ('while read b; do git branch -D "$b"; done < list.txt', "deny"),
    ("if git diff --quiet; then :; else git checkout -- .; fi", "deny"),
    ("! git reset --hard", "deny"),
    ("{ git reset --hard; }", "deny"),
    ("f() { git reset --hard; }; f", "deny"),
    ("for t in a b; do ctest -R $t; done", "deny"),
    ("if [ -d build ]; then ctest --test-dir build; fi", "deny"),
    ("if pgrep -x ctest; then echo BUSY; else ctest -j16; fi", "deny"),
    ("for w in a b; do git worktree remove ../MRTKLIB-$w; done", "deny"),
    ("git push \\\n  --force origin feat/x", "deny"),
    ("git push --for\\\nce origin feat/x", "deny"),
    ("git commit \\\n  --no-verify -m x", "deny"),
    # what the shell runs inside double quotes and in process substitution
    ('echo "$(git reset --hard)"', "deny"),
    ('out="$(ctest --test-dir build -R t_matrix 2>&1)"', "deny"),
    ('echo "status: `git stash drop`"', "deny"),
    ("cat <(git stash drop)", "deny"),
    ("tee >(git clean -fd) < list.txt", "deny"),
    ("echo $'it\\'s'; git reset --hard", "deny"),
    ("bash -c $'cd build\\nctest -j4'", "deny"),
    ('gh pr comment 1 --body "Fixed: `git clean -fd` is refused"', "deny"),
    ("echo 'unbalanced\ngit status\nctest -j4", "deny"),
    # a newline inside quotes does not end the command
    ('bash -c "cd build\ngit reset --hard"', "deny"),
    ("bash -c 'cd build\nctest -j4'", "deny"),
    ("git commit -m 'a\nb' --no-verify", "deny"),
    ("git status # don't\ngit reset --hard", "deny"),
    # `<<` that starts no here-document (a here-string, inside quotes, in
    # arithmetic, in a comment) hides nothing; after a here-document, with
    # any delimiter, the commands count again
    ('cat <<< "x"\ngit reset --hard', "deny"),
    ("grep -c a <<< word\nctest -j16", "deny"),
    ('echo "a << b"\ngit reset --hard', "deny"),
    ("python3 -c 'print(1 << n)'\ngit push --force", "deny"),
    ("echo $((1 << n))\ngit reset --hard", "deny"),
    ("echo $(( (1<<2) ))\ngit reset --hard", "deny"),
    ("(( x << 2 ))\ngit reset --hard", "deny"),
    ("# see x << y\ngit reset --hard", "deny"),
    ("# don't\ncat <<EOF\nx\nEOF\ngit reset --hard", "deny"),
    ("echo 'a\n<<EOF\nb'\ngit reset --hard", "deny"),
    ("echo $'it\\'s << x'\ngit reset --hard", "deny"),
    ('echo "$(echo "a << b")"\ngit reset --hard', "deny"),
    ("cat <<E-1\nx\nE-1\ngit reset --hard", "deny"),
    ("cat <<\\EOF\nx\nEOF\ngit reset --hard", "deny"),
    ('cat <<"E F"\nx\nE F\ngit reset --hard', "deny"),
    ("cat <<-EOF\n\tx\n\tEOF\ngit reset --hard", "deny"),
    ("cat <<A <<B\na\nA\nb\nB\ngit reset --hard", "deny"),
    ("x=\"$(cat <<'EOF'\nbody\nEOF\n)\"\ngit reset --hard", "deny"),
    ("cat <<EOF; git reset --hard\nx\nEOF", "deny"),
    ("cat <<EOF \\\n; git reset --hard\nx\nEOF", "deny"),
    # a first word the hook does not know: git, gh and shells behind it count
    ("exec -a session git reset --hard", "deny"),
    ("/usr/bin/time -o /tmp/timing git reset --hard", "deny"),
    ("exec -a session ctest -j4", "deny"),
    ("stdbuf -oL git reset --hard", "deny"),
    ("stdbuf -oL bash -c 'git reset --hard'", "deny"),
    ("find . -name git -exec git clean -fd \\;", "deny"),
    ("noglob git reset --hard", "deny"),
    ("builtin command git reset --hard", "deny"),
    ("env -P /usr/bin git reset --hard", "deny"),
    ("ssh host git reset --hard", "deny"),
    ("setsid gh pr merge 831", "deny"),
    ("git branch --merged | xargs --some-option 1 git branch -D", "deny"),
    # the --no- form takes the harmless reading back
    ("git restore --staged --no-staged .", "deny"),
    ("git restore -S --no-stag .", "deny"),
    ("git clean -fd -n --no-dry-run", "deny"),
    ("git clean -fd --dry-run --no-dry", "deny"),
    # options between gh, pr and merge
    ("gh pr -R o/r merge 831", "deny"),
    ("gh -R o/r pr merge 831", "deny"),
    ("gh pr --repo o/r merge 831 --squash", "deny"),
    ("gh api repos/o/r/pulls/3/merge -X PUT", "deny"),
    # uncommitted work: stopped, and the marker asks the user
    ("git checkout -- src/pos/mrtk_ppp.c", "deny"),
    ("git checkout .", "deny"),
    ("git checkout HEAD~1 -- CHANGELOG.md", "deny"),
    ("git -C ../x checkout -- .", "deny"),
    ("git checkout -f develop", "deny"),
    ("git switch --discard-changes develop", "deny"),
    ("git switch -f develop", "deny"),
    ("git restore src/pos/mrtk_ppp.c", "deny"),
    ("git restore .", "deny"),
    ("git restore --staged --worktree src/pos/mrtk_ppp.c", "deny"),
    ("git stash drop", "deny"),
    ("git stash drop stash@{1}", "deny"),
    ("git stash clear", "deny"),
    ("git -C ../x stash drop", "deny"),
    ("git worktree remove ../MRTKLIB-x", "deny"),
    ("git worktree remove --force ../MRTKLIB-x", "deny"),
    ("MRTK_GUARD_ASK=1 git worktree remove ../MRTKLIB-x", "ask"),
    ("MRTK_GUARD_ASK=1 git checkout -- src/pos/mrtk_ppp.c", "ask"),
    # one refused command in the line decides, whatever else is in it
    ("MRTK_GUARD_ASK=1 git stash drop && git reset --hard", "deny"),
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
    ("gh api repos/h-shiono/MRTKLIB/pulls/1/merge", None),
    ("gh api repos/h-shiono/MRTKLIB/pulls/1 --jq .mergeable", None),
    ("gh api repos/h-shiono/MRTKLIB/rulesets", None),
    ("git reset HEAD~1", None),
    ("git reset --soft HEAD~1", None),
    ("git reset -- src/pos/mrtk_ppp.c", None),
    ("git push origin --delete feat/x", None),
    ("git branch -d feat/x", None),
    ("git branch -m old new", None),
    ("git branch --show-current", None),
    ("git clean -n", None),
    ("git clean -fdn", None),
    ("git clean --dry-run -fd", None),
    ("git checkout develop", None),
    ("git checkout -b feat/x origin/develop", None),
    ("git checkout -B develop upstream/develop", None),
    ("git switch develop", None),
    ("git switch -c feat/x", None),
    ("git restore --staged src/pos/mrtk_ppp.c", None),
    ("git restore -S .", None),
    ("git stash push -u -m 'wip: drop'", None),
    ("git stash list --format='%H %gs'", None),
    ("git stash apply stash@{0}", None),
    ("git stash show -p", None),
    ("git worktree add ../MRTKLIB-x -b feat/x origin/develop", None),
    ("git worktree list", None),
    ("git worktree prune", None),
    ("git update-ref refs/heads/feat/x 55e60b54", None),
    ("git log --oneline -- .", None),
    ("git diff --stat -- .", None),
    ("git commit -m 'fix: refuse git reset --hard and git clean -fd'", None),
    ("echo 'git stash drop'", None),
    ("git restore -s HEAD~1 --staged src/pos/mrtk_ppp.c", None),
    ("git restore -sHEAD~1 -S src/pos/mrtk_ppp.c", None),
    ("git clean -n -e build", None),
    ("git clean -n --exclude build", None),
    ("git restore --source HEAD~1 --staged src/pos/mrtk_ppp.c", None),
    ("git push --push-option ci.skip origin feat/x", None),
    ("git checkout --orphan gh-pages", None),
    ("git commit --mess 'fix: no verify flag' --no-edit", None),
    ("git push --follow-tags origin feat/x", None),
    ("git push --force-if-includes origin feat/x", None),
    ("git switch --detach v0.7.20", None),
    ("git reset --soft HEAD~1", None),
    ("git commit --no-edit --amend", None),
    ("git clean --dry-run -fd", None),
    ("git restore --staged --source HEAD~1 src/pos/mrtk_ppp.c", None),
    ("/usr/bin/git status --short", None),
    ("/usr/bin/env scripts/tools/run_exclusive.sh ctest -j16", None),
    ("git checkout -bfeat/fix origin/develop", None),
    ("git switch -cfeat/fix", None),
    ("git push -ofoo origin feat/x", None),
    ("git push origin -- feat/x", None),
    ("git branch -uorigin/Develop", None),
    ("git update-ref -mdone refs/heads/feat/x 55e60b54", None),
    ("git tag -l | xargs --max-args 1 git log -1 --format=%s", None),
    ("caffeinate -i -s scripts/tools/run_exclusive.sh ctest --test-dir build -j16", None),
    ("env -u FOO scripts/tools/run_exclusive.sh ctest -j16", None),
    ("timeout -k 5 600 scripts/tools/run_exclusive.sh ctest -j16", None),
    ("scripts/tools/run_exclusive.sh \\\n  ctest --test-dir build -j16", None),
    ("for t in a b; do scripts/tools/run_exclusive.sh ctest -R $t; done", None),
    ('for t in a b; do ctest -R "^$t\\$" --show-only=json-v1; done', None),
    ("ctest --test-dir build --show-only=json-v1", None),
    ("if git diff --quiet; then echo clean; fi", None),
    ("for b in a b; do git branch -d $b; done", None),
    (
        "git commit -m 'fix: hook\n\nso that git reset --hard is refused\nand git push -f too'",
        None,
    ),
    ('git commit -m "fix: hook\n\ngit reset --hard is refused"', None),
    ("gh pr comment 1 --body 'Fixed.\ngit clean -fd is refused now.'", None),
    ("claude -p 'do this:\n1. Bash: ctest -j4\n2. Bash: git push --no-verify'", None),
    ("echo '$(git reset --hard)'", None),
    ('gh pr comment 1 --body "Fixed: \\`git clean -fd\\` is refused"', None),
    (
        "git commit -m \"$(cat <<'EOF'\nfix: x\n\ngit reset --hard is refused\nEOF\n)\"",
        None,
    ),
    # the body of a here-document is data, whatever the delimiter looks like
    ("cat <<EOF\ngit reset --hard\nEOF", None),
    ("cat <<'EOF'\ngit reset --hard\nEOF\necho ok", None),
    ("cat <<E-1\ngit reset --hard\nE-1", None),
    ("cat <<\\EOF\ngit reset --hard\nEOF", None),
    ('cat <<"E F"\ngit reset --hard\nE F', None),
    ("cat <<-EOF\n\tgit reset --hard\n\tEOF", None),
    ("cat <<A <<B\ngit reset --hard\nA\ngit reset --hard\nB", None),
    ("cat <<EOF | grep x\ngit reset --hard\nEOF", None),
    ("python3 - <<PY\nx = 1 << 2\ngit reset --hard\nPY", None),
    ("cat <<EOF\ngit reset --hard", None),
    # ... but the shell expands the body behind an unquoted delimiter: what a
    # command substitution in it runs is a command of the line
    ("cat <<EOF\n$(git reset --hard)\nEOF", "deny"),
    ("cat <<EOF\n`git reset --hard`\nEOF", "deny"),
    ("cat <<-EOF\n\t$(git push --force origin x)\n\tEOF", "deny"),
    ("cat <<EOF\n$((1 << 2)) and $(ctest --test-dir build)\nEOF", "deny"),
    ("cat <<EOF\nsum $(( $(git stash drop) + 1 ))\nEOF", "deny"),
    ("cat <<EOF\n$(cat <<X\n$(git reset --hard)\nX\n)\nEOF", "deny"),
    ("cat <<EOF > f; git status\n$(gh pr merge 1)\nEOF", "deny"),
    ("cat <<'EOF'\n$(git reset --hard)\nEOF", None),
    ("cat <<\\EOF\n$(git reset --hard)\nEOF", None),
    ("cat <<EOF\ncost \\$(git reset --hard)\nEOF", None),
    ("cat <<EOF\n$(cat <<X\ngit reset --hard\nX\n)\nEOF", None),
    ("cat <<EOF\nrev $(git rev-parse --short HEAD)\nEOF", None),
    ("cat <<EOF\n$(cd /tmp && ls)\nEOF\ngit status", None),
    ('gh pr comment 1 -F - <<EOF\nHead is $(git rev-parse HEAD), a "quote and (paren\nEOF', None),
    ("echo $'it\\'s fine'; git status", None),
    ("echo 'use `git reset --hard` with care'", None),
    ('echo "status: [$(git -C "$W" status --short)]"', None),
    ("git log --format='%h %s' # see git reset --hard", None),
    ("git log origin/develop#x", None),
    ("timeout 30 grep -n ctest CLAUDE.md", None),
    ("caffeinate -i grep -c ctest build.log", None),
    ("time git log --oneline -- ctest", None),
    ("sudo -u git ls", None),
    ("which git gh ctest", None),
    ("ssh host git status", None),
    ("gh pr list --search merge", None),
    ("gh pr view 831 --json mergeable", None),
    ("gh search prs merge --repo o/r", None),
    ("gh api -X PUT repos/o/r/pulls/3/merge -X GET", None),
    # incomplete command lines: no rule applies, and none may raise (an
    # exception lets every command pass)
    ("git", None),
    ("git -C", None),
    ("git -C ../x", None),
    ("git stash", None),
    ("git worktree", None),
    ("git checkout", None),
    ("gh", None),
    ("gh api", None),
    ("gh api -X", None),
    ("xargs", None),
    ("xargs -n", None),
    ("if", None),
    ("then", None),
    ("exec -a", None),
    ('echo "$(', None),
    ('echo "`', None),
    ("echo 'a", None),
    ("git push \\", None),
    ("gh pr", None),
    ("gh -R", None),
    ("git ls-files -z '*.c' | xargs -0 -r clang-format --dry-run --Werror", None),
    # gh: what an edit does not take back is a question, with the marker.
    ("gh release create v0.7.21 --notes-file notes.md", "deny"),
    ("MRTK_GUARD_ASK=1 gh release create v0.7.21 --notes-file notes.md", "ask"),
    ("gh release edit v0.7.21 --draft=false", "deny"),
    ("MRTK_GUARD_ASK=1 gh release edit v0.7.21 --draft=false", "ask"),
    ("gh release upload v0.7.21 mrtklib-linux.tar.gz", "deny"),
    ("MRTK_GUARD_ASK=1 gh release upload v0.7.21 mrtklib-linux.tar.gz", "ask"),
    ("gh -R o/r release create v1 --generate-notes", "deny"),
    ("MRTK_GUARD_ASK=1 gh -R o/r release create v1 --generate-notes", "ask"),
    ("gh issue close 12 --comment 'shipped in v0.7.21'", "deny"),
    ("MRTK_GUARD_ASK=1 gh issue close 12 --comment 'shipped in v0.7.21'", "ask"),
    ("gh issue delete 12 --yes", "deny"),
    ("MRTK_GUARD_ASK=1 gh issue delete 12 --yes", "ask"),
    ("gh pr close 840", "deny"),
    ("MRTK_GUARD_ASK=1 gh pr close 840", "ask"),
    ("gh pr -R o/r close 840 --delete-branch", "deny"),
    ("MRTK_GUARD_ASK=1 gh pr -R o/r close 840 --delete-branch", "ask"),
    ("gh project item-edit --id I --project-id P --field-id F --single-select-option-id D", "deny"),
    (
        "MRTK_GUARD_ASK=1 gh project item-edit --id I --project-id P --field-id F "
        "--single-select-option-id D",
        "ask",
    ),
    ("gh project item-archive 3 --owner o --id I", "deny"),
    ("MRTK_GUARD_ASK=1 gh project item-archive 3 --owner o --id I", "ask"),
    ("gh project item-delete 3 --owner o --id I", "deny"),
    ("MRTK_GUARD_ASK=1 gh project item-delete 3 --owner o --id I", "ask"),
    ("gh api -X PATCH repos/o/r/issues/12 -f state=closed", "deny"),
    ("MRTK_GUARD_ASK=1 gh api -X PATCH repos/o/r/issues/12 -f state=closed", "ask"),
    ("gh api repos/o/r/issues/12 -f state=closed -f state_reason=completed", "deny"),
    (
        "MRTK_GUARD_ASK=1 gh api repos/o/r/issues/12 -f state=closed -f state_reason=completed",
        "ask",
    ),
    ("gh api --method PATCH repos/o/r/pulls/12 -F state=closed", "deny"),
    ("MRTK_GUARD_ASK=1 gh api --method PATCH repos/o/r/pulls/12 -F state=closed", "ask"),
    ("gh api -XPATCH /repos/o/r/issues/12 --field=state=closed", "deny"),
    ("MRTK_GUARD_ASK=1 gh api -XPATCH /repos/o/r/issues/12 --field=state=closed", "ask"),
    ("gh api repos/o/r/releases -f tag_name=v1 -f name=v1", "deny"),
    ("MRTK_GUARD_ASK=1 gh api repos/o/r/releases -f tag_name=v1 -f name=v1", "ask"),
    ("gh api -X PATCH repos/o/r/releases/123 -F draft=false", "deny"),
    ("MRTK_GUARD_ASK=1 gh api -X PATCH repos/o/r/releases/123 -F draft=false", "ask"),
    ("gh api -X POST repos/o/r/releases/123/assets?name=a.tgz --input a.tgz", "deny"),
    (
        "MRTK_GUARD_ASK=1 gh api -X POST repos/o/r/releases/123/assets?name=a.tgz --input a.tgz",
        "ask",
    ),
    (
        'gh api graphql -f query=\'mutation { closeIssue(input: {issueId: "I_1"}) { '
        "clientMutationId } }'",
        "deny",
    ),
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { closeIssue(input: "
        '{issueId: "I_1"}) { clientMutationId } }\'',
        "ask",
    ),
    (
        "gh api graphql -f query='mutation { updateProjectV2ItemFieldValue(input: {}) { "
        "clientMutationId } }'",
        "deny",
    ),
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { "
        "updateProjectV2ItemFieldValue(input: {}) { clientMutationId } }'",
        "ask",
    ),
    (
        'gh api graphql -f query=\'mutation { updateIssue(input: {id: "I_1", state: '
        "CLOSED}) { clientMutationId } }'",
        "deny",
    ),
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { updateIssue(input: {id: "
        '"I_1", state: CLOSED}) { clientMutationId } }\'',
        "ask",
    ),
    (
        "gh api graphql -f query='mutation { addLabelsToLabelable(input: {labelIds: "
        '["L_1"]}) { clientMutationId } }\'',
        "deny",
    ),
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { "
        'addLabelsToLabelable(input: {labelIds: ["L_1"]}) { clientMutationId } }\'',
        "deny",
    ),
    ("echo 840 | xargs gh pr close", "deny"),
    ("for n in 1 2; do gh issue close $n; done", "deny"),
    # gh: a release or one of its files deleted or replaced, and the sign-off
    # label: refused, with the marker too.
    ("gh release upload v0.7.21 mrtklib-linux.tar.gz --clobber", "deny"),
    ("gh release upload -R h-shiono/mrtklib-data sim-v1 --clobber sim-v1.tar.gz", "deny"),
    ("gh release delete v0.7.21 --yes", "deny"),
    ("gh release delete-asset v0.7.21 mrtklib-linux.tar.gz", "deny"),
    ("gh -R h-shiono/mrtklib-data release delete-asset sim-v1 sim-v1.tar.gz -y", "deny"),
    ("gh api -X DELETE repos/o/r/releases/123", "deny"),
    ("gh api --method=DELETE repos/o/r/releases/assets/55", "deny"),
    ("gh pr edit 840 --add-label gate-change", "deny"),
    ("gh pr edit 840 --add-label=enhancement,gate-change", "deny"),
    ("gh pr edit 840 --add-label 'module:build, Gate-Change'", "deny"),
    (
        "gh pr create --base develop --title x --body-file b.md --label enhancement "
        "--label gate-change",
        "deny",
    ),
    ("gh pr create -t x -F b.md -l gate-change", "deny"),
    ("gh pr create -t x -F b.md -lgate-change", "deny"),
    ("gh issue edit 840 --add-label gate-change", "deny"),
    ("gh api repos/o/r/issues/840/labels -f 'labels[]=gate-change'", "deny"),
    (
        "gh api -X PUT repos/o/r/issues/840/labels -f labels[]=enhancement -f labels[]=gate-change",
        "deny",
    ),
    ("gh api -X PATCH repos/o/r/issues/840 -f 'labels[]=gate-change'", "deny"),
    ("sh -c 'gh pr edit 840 --add-label gate-change'", "deny"),
    ("MRTK_GUARD_ASK=1 gh release upload v0.7.21 mrtklib-linux.tar.gz --clobber", "deny"),
    ("MRTK_GUARD_ASK=1 gh release delete-asset v0.7.21 mrtklib-linux.tar.gz", "deny"),
    ("MRTK_GUARD_ASK=1 gh api --method=DELETE repos/o/r/releases/assets/55", "deny"),
    ("MRTK_GUARD_ASK=1 gh pr edit 840 --add-label 'module:build, Gate-Change'", "deny"),
    ("MRTK_GUARD_ASK=1 gh pr create -t x -F b.md -lgate-change", "deny"),
    (
        "MRTK_GUARD_ASK=1 gh api -X PUT repos/o/r/issues/840/labels -f "
        "labels[]=enhancement -f labels[]=gate-change",
        "deny",
    ),
    ("gh release upload v0.7.21 a.tar.gz --clobber=true", "deny"),
    ("MRTK_GUARD_ASK=1 gh release upload v0.7.21 a.tar.gz --clobber=true", "deny"),
    ("MRTK_GUARD_ASK=1 gh release upload v0.7.21 a.tar.gz --clobber=false", "ask"),
    ('gh api -X PATCH repos/o/r/issues/12 --input - <<< \'{"state": "closed"}\'', "deny"),
    (
        'MRTK_GUARD_ASK=1 gh api -X PATCH repos/o/r/issues/12 --input - <<< \'{"state":"closed"}\'',
        "ask",
    ),
    ('gh api -X PATCH repos/o/r/issues/840 --input - <<< \'{"labels": ["gate-change"]}\'', "deny"),
    ("gh api repos/o/r/releases --input release.json", "deny"),
    ("gh api https://api.github.com/repos/o/r/releases/123 --method delete", "deny"),
    (
        "MRTK_GUARD_ASK=1 gh api https://api.github.com/repos/o/r/releases/123 --method delete",
        "deny",
    ),
    ("gh api -X PATCH repos/o/r/milestones/5 -f state=closed", None),
    ("gh api -X GET repos/o/r/issues -f state=closed", None),
    ("gh api 'repos/o/r/issues?state=closed&per_page=100'", None),
    ("gh issue list --state closed --limit 5", None),
    ("gh pr list --state closed --search 'gate-change'", None),
    # gh api: the value of an option is not the endpoint.
    ("gh api repos/o/r/issues/1/comments -F body=@docs/releases/release-notes-v0.7.21.md", None),
    ("gh api -X DELETE repos/o/r/issues/comments/5 -H 'X-Note: docs/releases/x'", None),
    ("gh api repos/o/r/pulls/3/comments -f body='see repos/o/r/pulls/3/merge'", None),
    ("gh api repos/o/r/contents/docs/releases --jq '.[].name'", None),
    ("gh api repos/o/r/issues/12/comments -f body='state=closed' -f x=repos/o/r/releases", None),
    ("gh api --input docs/releases/body.json repos/o/r/issues/12/comments", None),
    ("gh api -X PUT repos/o/r/pulls/3/merge -H 'Accept: application/vnd.github+json'", "deny"),
    ("gh api -H 'Accept: x' --method PATCH repos/o/r/releases/123 -F draft=false", "deny"),
    # gh: reading, commenting, other labels, text that only names a rule.
    ("gh release view v0.7.20 --json assets", None),
    ("gh release list --limit 5", None),
    ("gh release download sim-v1 -R h-shiono/mrtklib-data -D /tmp/x", None),
    ("gh issue view 12 --comments", None),
    ("gh issue comment 12 --body 'close this at the release'", None),
    ("gh issue create --title 'close stale console ports' --body-file b.md --label bug", None),
    ("gh issue list --search 'close in:title'", None),
    ("gh issue reopen 12", None),
    ("gh pr view 840 --json closed,state", None),
    ("gh pr edit 840 --add-label enhancement --milestone v0.7.21", None),
    ("gh pr edit 840 --remove-label gate-change", None),
    ("gh pr edit 840 --body-file b.md", None),
    (
        "gh pr create --title 'ci: the gate-change label' --body 'sets gate-change' "
        "--label enhancement",
        None,
    ),
    ("gh pr comment 840 --body 'the maintainer sets gate-change'", None),
    ("gh label create gate-change --color d93f0b --description x", None),
    ("gh project item-list 3 --owner o --format json", None),
    ("gh project item-add 3 --owner o --url https://github.com/o/r/issues/1", None),
    ("gh api repos/o/r/releases", None),
    ("gh api repos/o/r/releases/latest --jq .tag_name", None),
    ("gh api repos/o/r/releases/tags/v0.7.20", None),
    ("gh api repos/o/r/releases/generate-notes -f tag_name=v1", None),
    ("gh api -X PATCH repos/o/r/issues/12 -f body='state=closed is refused'", None),
    ("gh api -X PATCH repos/o/r/issues/12 -f state=open", None),
    ("gh api -X PATCH repos/o/r/pulls/12 -F body=@b.md", None),
    ("gh api repos/o/r/issues/840/labels", None),
    ("gh api -X DELETE repos/o/r/issues/840/labels/gate-change", None),
    ("gh api repos/o/r/issues/840/labels -f 'labels[]=enhancement'", None),
    ("gh api repos/o/r/issues/12/comments -f body='gate-change is set by the maintainer'", None),
    ("gh api repos/o/r/pulls/840/comments/1/replies -F body=@reply.md", None),
    (
        'gh api graphql -f query=\'query { repository(owner: "o", name: "r") { '
        "issue(number: 1) { closed } } }'",
        None,
    ),
    (
        'gh api graphql -f query=\'mutation { resolveReviewThread(input: {threadId: "T"}) '
        "{ clientMutationId } }'",
        None,
    ),
    ("gh release", None),
    ("gh api -X DELETE", None),
    # one command, two rules: the refused one decides, also with the marker
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { enablePullRequestAutoMerge("
        'input: {pullRequestId: "P"}) { clientMutationId } addLabelsToLabelable(input: '
        '{labelableId: "P", labelIds: ["L"]}) { clientMutationId } }\'',
        "deny",
    ),
    (
        "MRTK_GUARD_ASK=1 gh api graphql -f query='mutation { closeIssue(input: "
        '{issueId: "I"}) { clientMutationId } addLabelsToLabelable(input: '
        '{labelableId: "I", labelIds: ["L"]}) { clientMutationId } }\'',
        "deny",
    ),
    ("MRTK_GUARD_ASK=1 gh api -X PUT repos/o/r/pulls/12/merge -f 'labels[]=gate-change'", "ask"),
    ("MRTK_GUARD_ASK=1 gh pr close 12 && gh release delete v0.7.20 --yes", "deny"),
    ("MRTK_GUARD_ASK=1 git push --no-verify origin main", "ask"),
    # the sign-off label at creation through the REST API
    ("gh api repos/o/r/issues -f title=T -f 'labels[]=gate-change'", "deny"),
    ("MRTK_GUARD_ASK=1 gh api repos/o/r/issues -f title=T -f 'labels[]=gate-change'", "deny"),
    ("gh api repos/{owner}/{repo}/issues -f title=T -f 'labels[]=Gate-Change'", "deny"),
    ('gh api repos/o/r/issues --input - <<< \'{"title": "T", "labels": ["gate-change"]}\'', "deny"),
    ("gh api repos/o/r/issues -f title=T -f 'labels[]=enhancement'", None),
    ("gh api repos/o/r/issues -f title='gate-change is missing' -f body=B", None),
    # a file of the repository under a directory named like an endpoint
    ("gh api -X DELETE repos/o/r/contents/docs/releases/notes.md -f message=m -f sha=abc", None),
    ("gh api -X PUT repos/o/r/contents/docs/releases/notes.md -f message=m -f content=abc", None),
    (
        "gh api -X PUT repos/o/r/contents/docs/issues/12 -f message=m -f content=c -f state=closed",
        None,
    ),
    ("gh api -X PUT repos/o/r/contents/docs/pulls/12/merge -f message=m -f content=c", None),
    ("gh api -X DELETE repos/o/r/git/refs/heads/releases/v1", None),
    # the endpoint itself, however the repository is written
    ("gh api -X DELETE repos/o/r/releases/12", "deny"),
    ("gh api -X DELETE /repos/o/r/releases/assets/12", "deny"),
    ("gh api -X DELETE repositories/123/releases/12", "deny"),
    ("gh api -X DELETE https://api.github.com/repos/o/r/releases/12", "deny"),
    ("gh api -X DELETE https://ghe.example/api/v3/repos/o/r/releases/12", "deny"),
    ('gh api -X DELETE "$API/releases/12"', "deny"),
    ('gh api -X PUT "repos/$REPO/pulls/12/merge"', "deny"),
    ("gh api -X PATCH repositories/123/issues/12 -f state=closed", "deny"),
    (
        "gh api -X POST https://uploads.github.com/repos/o/r/releases/12/assets?name=a.tgz"
        " --input a.tgz",
        "deny",
    ),
]


def selftest_terms():
    """Check item 9 in repositories built for the purpose; return (rows, failed).

    The list holds made-up terms, and the real one is never read: the rows
    give the same result on every machine.
    """
    env = dict(
        os.environ,
        GIT_AUTHOR_NAME="t",
        GIT_AUTHOR_EMAIL="t@example.invalid",
        GIT_COMMITTER_NAME="t",
        GIT_COMMITTER_EMAIL="t@example.invalid",
        GIT_CONFIG_GLOBAL=os.devnull,
        GIT_CONFIG_NOSYSTEM="1",
    )
    results = []

    def git(where, *args):
        subprocess.run(["git", "-C", where, *args], env=env, check=True, capture_output=True)

    def write(where, name, text):
        path = os.path.join(where, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(text)

    def commit(where, name, text, message):
        write(where, name, text)
        git(where, "add", name)
        git(where, "commit", "-q", "-m", message)

    def expect(want, command, where, has=""):
        got = check_command(command, where)
        decision = got[0] if got else None
        ok = decision == want and (not has or has in got[1])
        results.append(ok)
        shown = command.replace(tmp, "<tmp>")
        print(
            f"{'ok  ' if ok else 'FAIL'} {str(decision):5} (want {str(want):5})  [terms] {shown!r}"
        )

    with tempfile.TemporaryDirectory() as tmp:
        tmp = os.path.realpath(tmp)
        main, tree, other = (os.path.join(tmp, d) for d in ("main", "tree", "other"))
        listed = os.path.join(".claude", "private-terms.local")
        for repo in (main, other):
            os.makedirs(repo)
            git(repo, "init", "-q")
            git(repo, "symbolic-ref", "HEAD", "refs/heads/develop")
            write(repo, ".git/info/exclude", ".claude/\n")
            commit(repo, "a.txt", "plain\n", "base")
        write(main, listed, "# made-up terms\n\\bzebrafinch\\b\nQ-[0-9]{2}\\b\n")
        commit(main, "old.txt", "the zebrafinch was here before\nkept\n", "published earlier")
        git(tmp, "init", "-q", "--bare", "remote.git")
        git(main, "remote", "add", "origin", os.path.join(tmp, "remote.git"))
        git(main, "push", "-q", "origin", "develop")
        git(main, "remote", "set-url", "origin", "https://github.com/o/r.git")
        os.environ["CLAUDE_PROJECT_DIR"] = main

        # the commit message
        expect(None, "git commit -m 'fix the parser'", main)
        expect(
            "deny",
            "git commit -m 'port from zebrafinch'",
            main,
            "'zebrafinch' (line 2 of the list)",
        )
        expect("ask", "MRTK_GUARD_ASK=1 git commit -m 'port from zebrafinch'", main)
        expect("deny", "git commit -m 'Port from ZebraFinch'", main)
        expect("deny", "git commit -am'as decided in Q-12'", main, "'Q-12' (line 3 of the list)")
        expect(None, "git commit -m 'zebrafinches, Q-1 and Q-x'", main)
        write(main, "msg.txt", "subject\n\nabout zebrafinch\n")
        write(main, "clean.txt", "subject\n\nabout the parser\n")
        expect("deny", "git commit -F msg.txt", main, "file msg.txt")
        expect("deny", "git commit -aF msg.txt", main)
        expect("deny", "git commit --file=msg.txt", main)
        expect("deny", "git commit -q --file msg.txt", main)
        expect(None, "git commit -F clean.txt", main)
        expect(
            "deny", "cat > later.txt <<'EOF'\nabout zebrafinch\nEOF\ngit commit -F later.txt", main
        )
        expect("deny", "git commit -F - <<'EOF'\nabout zebrafinch\nEOF", main, "a here-document")
        expect(None, f"cd {tmp}/main && git commit -q -F - <<'EOF' 2>&1 | tail -1\nclean\nEOF", tmp)
        expect(
            "deny", "echo 'about the parser' | git commit -F -", main, "standard input is not there"
        )
        expect(
            "deny",
            "python3 gen.py > made.txt && git commit -F made.txt",
            main,
            "made.txt is not there",
        )
        expect(
            None, "cat > later.txt <<'EOF'\nabout the parser\nEOF\ngit commit -F later.txt", main
        )
        # the changes: tracked files against HEAD, and files `git add` brings in
        write(main, "a.txt", "plain\nzebrafinch\n")
        expect("deny", "git add a.txt && git commit -m ok", main, "the uncommitted changes")
        expect("deny", "git commit -am ok", main)
        write(main, "a.txt", "plain\n")
        write(main, "old.txt", "kept\n")
        expect(None, "git commit -am 'a line with the term goes away'", main)
        write(main, "old.txt", "the zebrafinch was here before\nkept\n")
        write(main, "new.txt", "zebrafinch\n")
        expect(None, "git commit -m ok", main)
        expect(None, "git add a.txt && git commit -m ok", main)
        expect("deny", "git add new.txt && git commit -m ok", main, "new file new.txt")
        expect("deny", "git add -A && git commit -m ok", main)
        expect("deny", "git add . && git commit -m ok", main)
        expect(None, "git add -u && git commit -m ok", main)
        os.remove(os.path.join(main, "new.txt"))
        write(main, "zebrafinch/notes.txt", "plain\n")
        expect(
            "deny", "git add zebrafinch && git commit -m ok", main, "new file zebrafinch/notes.txt"
        )
        os.remove(os.path.join(main, "zebrafinch/notes.txt"))
        # where the command runs
        git(main, "worktree", "add", "-q", tree, "-b", "feat/tree")
        expect("deny", f"git -C {main} commit -m zebrafinch", tmp)
        expect("deny", f"cd {main} && git commit -m zebrafinch", tmp)
        expect("deny", "git commit -m zebrafinch", tree)
        expect(None, "git commit -m zebrafinch", other)
        expect(None, f"cd {other} && git commit -m zebrafinch", main)
        expect("deny", "gh issue comment 1 --body zebrafinch", tmp)
        expect("deny", f'W={main}; cd "$W" && git commit -m zebrafinch', tmp, "the commit command")
        expect(None, f'W={main}; cd "$W" && git commit -m ok', tmp)
        expect("deny", 'cd "$elsewhere" && git commit -m ok', main, "could not be done")
        expect(None, 'cd "$elsewhere" && gh pr view 1', main)
        expect("ask", 'MRTK_GUARD_ASK=1 cd "$elsewhere" && git commit -m ok', main)
        expect(None, 'cd "$elsewhere" && git status', main)
        # a push: the commits the remote does not have
        for branch, name, text, message in (
            ("b-clean", "c.txt", "plain\n", "a clean commit"),
            ("b-message", "c.txt", "plain\n", "ported from zebrafinch"),
            ("b-content", "d.txt", "zebrafinch\n", "a clean message"),
            ("b-name", "zebrafinch.txt", "plain\n", "a clean message"),
            ("zebrafinch-b", "c.txt", "plain\n", "a clean commit"),
        ):
            git(main, "checkout", "-q", "-b", branch, "develop")
            commit(main, name, text, message)
        expect(None, "git push -u origin b-clean", main)
        expect("deny", "git push -u origin b-message", main, "commit ")
        expect("ask", "MRTK_GUARD_ASK=1 git push -u origin b-message", main)
        expect("deny", "git push origin b-content", main)
        expect("deny", "git push origin b-name", main)
        expect("deny", "git push origin zebrafinch-b", main, "the push command")
        expect("deny", "git push origin b-clean:refs/heads/zebrafinch", main)
        expect("deny", "git push origin b-clean b-content", main)
        expect("deny", "git push --all origin", main)
        expect(None, "git push --dry-run origin b-message", main)
        expect(None, "git push origin develop", main)
        expect("deny", "git push", main)  # HEAD is zebrafinch-b
        expect("deny", "git push 2>&1 | tail -1", main)
        git(main, "checkout", "-q", "b-message")
        expect("deny", "git push", main)
        expect("deny", "git push origin HEAD", main)
        git(main, "checkout", "-q", "b-clean")
        expect(None, "git push", main)
        expect(None, "git push 2>&1 | tail -1", main)
        expect(None, "git push -u origin b-clean > push.log 2>&1", main)
        expect(None, f"git push {tmp}/remote.git b-clean", main)
        expect("deny", f"git push {tmp}/remote.git b-message", main)
        expect(None, "git push origin HEAD:refs/heads/b-clean", main)
        # a commit with the term that the remote has already is not new
        git(main, "update-ref", "refs/remotes/origin/b-content", "b-content")
        git(main, "merge", "-q", "--no-ff", "-m", "merge the other branch", "b-content")
        expect(None, "git push origin b-clean", main)
        commit(main, "e.txt", "plain\n", "a clean commit on top")
        expect(None, "git push origin b-clean", main)
        # gh: the words of the command and the files it reads
        write(main, "body.md", "about zebrafinch\n")
        write(main, "zebrafinch/clean.md", "about the parser\n")
        expect("deny", "gh pr create --title T --body 'about zebrafinch'", main, "the gh command")
        expect("deny", "gh pr create --title 'zebrafinch support' --body-file clean.txt", main)
        expect("deny", "gh pr create --title T --body-file body.md", main, "file body.md")
        expect("deny", "gh pr comment 1 -F body.md", main)
        expect("deny", "gh pr comment 1 -Fbody.md", main)
        expect("deny", "gh release create v1 --notes-file=body.md", main)
        expect(None, "gh pr comment 1 -F clean.txt", main)
        expect(None, "gh pr comment 1 -F zebrafinch/clean.md", main)
        expect("deny", "gh pr comment 1 -F - <<'EOF'\nabout zebrafinch\nEOF", main)
        expect("deny", "gh issue comment 1 -R o/r --body zebrafinch", main)
        expect("deny", "gh issue comment 1 --repo github.com/O/R --body zebrafinch", main)
        expect(None, "gh issue comment 1 -R o/private --body zebrafinch", main)
        expect("deny", "gh api repos/o/r/issues/1/comments -f body='about zebrafinch'", main)
        expect("deny", "gh api repos/{owner}/{repo}/issues/1/comments -F body=@body.md", main)
        expect("deny", "gh api repos/o/r/issues/1/comments --input body.md", main)
        expect(None, "gh api repos/o/private/issues/1/comments -f body='about zebrafinch'", main)
        expect(None, "gh api repos/o/r/issues/1/comments -F body=@clean.txt", main)
        expect(None, "gh pr view 1 --json body", main)
        # a file named through a variable of the same line
        expect("deny", f"S={main}; gh pr comment 1 -F $S/body.md", tmp, "file ")
        expect("deny", f"export S={main}\ngit -C $S commit -F ${{S}}/msg.txt", tmp, "file ")
        expect(None, f'cd {main} && S={main} && gh pr comment 1 -F "$S/clean.txt"', tmp)
        expect("deny", f"S={main}; T=$S/zebrafinch; gh pr comment 1 -F $T/clean.md --body $T", tmp)
        expect(None, f"S={main}; T=$S/zebrafinch; gh pr comment 1 -F $T/clean.md", tmp)
        expect("deny", "MSG='about zebrafinch'; gh pr comment 1 --body \"$MSG\"", main)
        loop = "for f in body clean; do gh pr comment 1 -F $f.md; done"
        expect("deny", loop, main, "cannot resolve")
        expect("ask", "MRTK_GUARD_ASK=1 " + loop, main)
        # text that a command substitution brings in
        expect("deny", "gh pr comment 1 -F $(mktemp)", main, "command substitution")
        expect("deny", 'gh pr comment 1 --body "$(cat body.md)"', main, "command substitution")
        expect("deny", 'git commit -m "$(cat msg.txt)"', main, "command substitution")
        expect("ask", 'MRTK_GUARD_ASK=1 git commit -m "$(cat msg.txt)"', main)
        expect(
            "deny",
            "git commit -m \"$(cat <<'EOF'\nabout zebrafinch\nEOF\n)\"",
            main,
            "here-document",
        )
        expect(None, "git commit -m \"$(cat <<'EOF'\nfix the parser\nEOF\n)\"", main)
        expect(None, 'git commit -m ok && echo "$(git log -1 --format=%s)"', main)
        expect(None, 'echo "$(date)"; gh pr comment 1 --body ok', main)
        expect(None, 'gh pr view "$(cat number.txt)"', main)
        # the path of a field's file is not sent, the file is read
        expect(None, "gh api repos/o/r/issues/1/comments -F body=@zebrafinch/clean.md", main)
        expect("deny", "gh api repos/o/r/issues/1/comments -F zebrafinch=@clean.txt", main)
        expect("deny", "gh api repos/o/r/issues/1/comments --input=body.md", main)
        # commands that only read are not searched
        expect(None, "gh pr list --search zebrafinch", main)
        expect(None, "gh search issues zebrafinch", main)
        expect(None, "gh -R o/r issue view 12 --comments | grep zebrafinch", main)
        expect(None, "gh api repos/o/r/contents/zebrafinch.txt", main)
        expect(None, "gh api -X GET search/issues -f q=zebrafinch", main)
        expect(
            "deny",
            "gh api graphql -f query='mutation { addComment(input: {body: \"zebrafinch\"}) }'",
            main,
        )
        expect("deny", "gh label create zebrafinch", main)
        expect("deny", "gh issue edit 1 --title 'zebrafinch support'", main)
        expect("ask", "MRTK_GUARD_ASK=1 gh pr create --title T --body 'about zebrafinch'", main)
        # with another finding: the refused one still decides
        expect("deny", "MRTK_GUARD_ASK=1 git push --force origin b-message", main)
        # the limits of the scan: past them the command is stopped, not waved through
        limits = {
            name: globals()[name] for name in ("SCAN_SECONDS", "SCAN_MAX_COMMITS", "SCAN_BYTES")
        }
        globals()["SCAN_SECONDS"] = -1
        expect("deny", "git commit -m ok", main, "took too long")
        expect("ask", "MRTK_GUARD_ASK=1 gh pr comment 1 --body ok", main)
        expect(None, "gh pr view 1", main)
        globals().update(limits, SCAN_MAX_COMMITS=0)
        expect("deny", "git push origin b-message", main, "too many to read")
        expect(None, "git push origin develop", main)
        globals().update(limits, SCAN_BYTES=10)
        expect("deny", "git push origin b-message", main, "MB to read")
        globals().update(limits)
        for number in range(SCAN_MAX_FILES + 1):
            write(main, f"many/{number}.txt", "plain\n")
        expect("deny", "git add many && git commit -m ok", main, "untracked files would be added")
        expect(None, "git add many/1.txt && git commit -m ok", main)
        shutil.rmtree(os.path.join(main, "many"))
        # a list that cannot be used stops what it would have checked, and nothing else
        write(main, listed, "zebrafinch\n(unclosed\n")
        expect("deny", "git commit -m ok", main, "line 2 of")
        expect("ask", "MRTK_GUARD_ASK=1 git commit -m ok", main)
        expect("deny", "gh pr comment 1 --body ok", tree)
        expect(None, "git status", main)
        expect(None, "git commit -m ok", other)
        write(main, listed, "x*\n")
        expect("deny", "git push origin b-clean", main, "matches the empty text")
        write(main, listed, "# nothing listed\n\n")
        expect(None, "git commit -m zebrafinch", main)
        os.remove(os.path.join(main, listed))
        expect(None, "git commit -m zebrafinch", main)
        expect(None, "git push origin b-message", main)
        expect(None, "gh pr create --title T --body 'about zebrafinch'", main)
    return len(results), results.count(False)


def selftest():
    """Check every SELFTEST row and the rows of item 9; return the process exit status."""
    failed = 0
    for command, expected in SELFTEST:
        got = check_command(command, terms=())
        decision = got[0] if got else None
        ok = decision == expected
        failed += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {str(decision):5} (want {str(expected):5})  {command!r}")
    rows, bad = selftest_terms()
    total = len(SELFTEST) + rows
    failed += bad
    print(f"{total - failed}/{total} passed")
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
