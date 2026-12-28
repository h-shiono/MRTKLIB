#!/usr/bin/env python3
"""PreToolUse hook for the Bash tool: stop eight mistakes before they run.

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
   gates,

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
import subprocess
import sys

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
                cur.append("x")
                i = end + 1
            elif ch == "`":
                end = text.find("`", i + 1)
                end = len(text) if end < 0 else end
                subs.append(text[i + 1 : end])
                cur.append("x")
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
            # It runs in its own process: scope it like a subshell.
            commands.extend([["("], *simple_commands(body), [")"]])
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
        for w in candidates(words):
            prog = os.path.basename(w[0])
            if prog == "cd" and len(w) > 1:
                # Later commands of the line run there (`cd other && git push`).
                cwd = os.path.join(cwd or ".", os.path.expanduser(w[1]))
            elif prog == "ctest" and not any(a.split("=", 1)[0] in CTEST_READ_ONLY for a in w[1:]):
                findings.append((REASON_CTEST, True))
            elif prog == "git":
                findings.extend(check_git(w, cwd))
            elif prog == "gh":
                findings.extend(check_gh(w))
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
