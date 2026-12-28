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
  from it: a `$(...)` or backquotes behind an unquoted delimiter.
- Here-documents it cannot place. The lines of a body are hidden from every
  rule, so none is taken out on a guess. A here-document without its
  closing line, with a `$` or a backquote in its delimiter, with a closing
  line that only some shells see (a backslash at the end of the line in
  front), between backquotes, or with a `$(` in its body that does not end
  there stops the command, whatever else it holds, and the marker does not
  change that.
- Ends it cannot place. Inside double quotes it has to say where a `$(...)`
  or a pair of backquotes ends, to read what stands behind as commands. An
  end that is not there, and a quote inside a `${...}` that is itself in
  double quotes (shells do not agree on what it quotes), stop the command
  in the same way.
- Time. The harness waits ten seconds for the hook and lets the command pass
  when it has no answer. The hook stops a command it has not finished
  reading after six. The search of item 9 ends a second before that at the
  latest, so that its stop, which the marker can answer, comes first.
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

Item 9 reads more than the command, and it lets a command pass in silence
only when it has read all of what goes out. For a commit: the message (also
one taken from a file, from another commit or from a merge in progress), the
tracked files against HEAD, the index, and the files a `git add` of the same
line brings in. For a push: the names of what is pushed, the messages of
annotated tags and the commits the remote it goes to does not have yet. For
gh: the words of the command and the files it takes text from. It looks at
added lines only, and it leaves alone a gh command that only reads (`gh pr
view`, a GET) or that names another repository. It follows a variable
assigned once on the same line (`S=/tmp/x; gh pr comment 1 -F $S/b.md`), a
`for` loop over written values up to its `done`, and a here-document of the
command. A file that a here-document of the line writes is read from that
here-document, and from the disk as well when the writer may be skipped
(`test -d d && cat > d/f <<'EOF'`).

What it cannot read stops the command, with the reason: text from a pipe or
from `$(...)` other than `$(cat <<'EOF' ...)`, a variable whose value is not
on the line, a loop without values, a file that is missing, too large, or
written by another command of the same line, a directory it does not know
(behind a `cd` that may not run, `pushd` or `popd`), a push whose
destination or refs it cannot resolve (a wildcard, `remote.<name>.push`, a
ref that an earlier command of the line moves), a gh command that publishes
files it does not read (`gh gist create`), more commits or files than it
reads, and a search that does not end in its time (5 seconds). The files
are read before the line runs. A commit and a push on one line pass when no
command in front of the commit can change the files the commit takes.

Outside its reach is what the text does not show: `eval`, `env -S`, a
variable or an alias that expands to a command, a script or a program that
runs git itself, and, for items 4, 7 and 8, a `gh api` request whose body
or query is in a file or a here-document (`--input`, `-F query=@file`; item
9 does read these). And `git checkout <commit>
<path>` without `--` reads like a branch name. The hook guards against a
mistake; it is not a sandbox.

Anything else exits 0 with no output, which leaves the normal permission
flow untouched. An internal error also exits 0: a bug here must not block
every shell command. A bug inside item 9 is kept there: the other rules
still answer, and where a list is in reach, or the bug keeps the hook from
finding out whether one is, the command that publishes is stopped, because
nothing has read it.

Run ``guard_bash.py --selftest`` to check the rules against the built-in
table of commands that must be stopped and commands that must pass.
"""

import contextlib
import fnmatch
import itertools
import json
import os
import re
import shlex
import shutil
import signal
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
# Reserved words after which the next word is still a command word.
COMMAND_STILL_STARTS = {"then", "do", "else", "elif", "if", "while", "until", "!", "{", "time"}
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
REASON_HEREDOC = (
    "The hook cannot tell where a here-document of this command ends or what runs from it "
    "({what}), so it cannot tell which of the lines behind it are commands. Write it so "
    "that it can: the delimiter a plain word, or in single quotes when nothing in the body "
    "is to be expanded (`<<'EOF'`), the closing line on a line of its own, and a `$(...)` "
    f"in the body complete. `{ASK_MARKER}` does not help: a command that is not read could "
    "hold any of the others."
)
REASON_UNREAD = (
    "The hook cannot tell where a part of this command ends ({what}), so it cannot tell "
    "which of the words behind it are commands. Write that part more plainly, or run the "
    f"commands one by one. `{ASK_MARKER}` does not help: a command that is not read could "
    "hold any of the others."
)
REASON_SLOW = (
    "The hook did not finish reading this command in the time it has, and a command it has "
    "not read to the end could hold any of the others. Run a shorter command, or put the "
    f"long text in a file. `{ASK_MARKER}` does not help."
)
# Item 9. The list is a local file: `.claude/*` is ignored, and so is this name.
TERMS_FILE = os.path.join(".claude", "private-terms.local")
# Seconds a scan has, and how long before the hook's own limit (HOOK_SECONDS)
# it ends at the latest: its stop says what was not read and can be answered
# with the marker, the stop of the whole hook cannot.
SCAN_SECONDS = 5
SCAN_MARGIN = 1
SCAN_FILE_BYTES = 1_000_000
# A backslash and what it escapes, to find the ones that join two lines.
CONTINUED = re.compile(r"\\(\\|\n)")
SCAN_MAX_FILES = 200
SCAN_MAX_COMMITS = 200
SCAN_MAX_RUNS = 64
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
GH_FILE_OPTS = {"-F", "--body-file", "--notes-file", "-T", "--template", "--recover"}
# gh commands that send no text of ours: whole groups, and the verbs that read.
GH_READ_GROUPS = {"auth", "browse", "search", "status", "config", "completion", "help", "event"}
GH_READ_VERBS = {"view", "list", "checks", "status", "diff", "download", "watch", "checkout"}
# gh commands that publish something the hook does not read: (names..., flag).
GH_UNREAD = (
    ("gist", "create", ""),
    ("gist", "edit", ""),
    ("repo", "create", "--push"),
    ("release", "create", "--notes-from-tag"),
)
# Stands in a word for the output of `$(...)` inside double quotes: one
# character that no command line holds, so that item 9 can tell that part of
# the word is not in the text. For every other rule it is a letter like any.
SUBSTITUTED = "\ue000"
# The character behind it numbers the substitution: its text is in
# SUBSTITUTIONS, so that item 9 can tell a here-document read with `cat`
# from text it does not have. Both lists are filled while a command line is
# split and are emptied for the next one.
SUBSTITUTION_BASE = 0xE100
SUBSTITUTIONS = []
# Names of the variables the command line reads where the shell expands them
# (not inside single quotes, not behind a backslash).
LIVE_VARIABLES = set()
LIVE = re.compile(r"\$\{?([A-Za-z_][A-Za-z0-9_]*|[0-9@*#?$!-])")
ASSIGNMENT = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)=(.*)$", re.S)
BINDING = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)\+?=")
NAME = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
VARIABLE = re.compile(r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}|\$([A-Za-z_][A-Za-z0-9_]*)")
# Words in front of an assignment that leave it an assignment.
DECLARERS = {"export", "local", "declare", "typeset", "readonly"}
# Commands that give a variable a value in another way: a name they bind is
# not one the hook can follow.
BINDERS = DECLARERS | {
    "for",
    "select",
    "read",
    "unset",
    "getopts",
    "mapfile",
    "readarray",
    "printf",
}
# Words that open and close a compound command: what stands inside runs
# under a condition or more than once.
OPENERS = {"if", "while", "until", "for", "case", "select", "{"}
CLOSERS = {"fi", "done", "esac", "}"}
# Programs that read the files they are given and write none.
READERS = {
    "cat", "head", "tail", "wc", "grep", "egrep", "fgrep", "rg", "ls", "test", "[", "stat",
    "file", "diff", "cmp", "less", "more", "sha256sum", "sha1sum", "md5sum", "md5", "shasum",
    "cut", "tr", "nl", "od", "xxd", "hexdump", "basename", "dirname", "realpath", "readlink",
    "du", "jq", "echo", "printf", "true", "false", ":", "cd", "pwd", "date", "sleep", "set",
    "export", "unset", "local", "declare", "typeset", "readonly", "shift", "return", "exit",
    "wait", "which", "type", "uniq", "pgrep", "ps", "for", "case", "select", "in",
    "fi", "done", "esac", "}",
}  # fmt: skip
# Words of a gh command line that write a file or move a branch.
GH_FILE_WRITERS = {"download", "checkout", "clone", "sync", "merge"}
# git subcommands that change files of the working tree.
GIT_FILE_CHANGERS = {
    "checkout", "restore", "switch", "stash", "reset", "apply", "am", "merge", "pull",
    "rebase", "cherry-pick", "revert", "mv", "rm", "clean", "worktree", "submodule",
}  # fmt: skip
# git subcommands that leave the refs, the index and the remotes as they are,
# so that a push behind them on the same line sends what the hook has read.
# `add` is here because it only decides what a later commit takes.
GIT_READS = {
    "status", "diff", "log", "show", "rev-parse", "rev-list", "ls-files", "ls-tree",
    "ls-remote", "describe", "merge-base", "merge-tree", "cat-file", "for-each-ref", "grep",
    "blame", "shortlog", "name-rev", "show-ref", "show-branch", "diff-tree", "diff-index",
    "diff-files", "var", "version", "help", "count-objects", "check-ignore", "check-attr",
    "whatchanged", "range-diff", "fetch", "add", "stage", "verify-commit", "verify-tag",
}  # fmt: skip
# Options of `git add` the hook knows the effect of.
ADD_SHORTS = set("AufvN")
ADD_LONGS = (
    "--all", "--update", "--force", "--verbose", "--intent-to-add", "--no-ignore-removal",
    "--ignore-errors", "--renormalize", "--sparse", "--chmod",
)  # fmt: skip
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


# Seconds the hook gives itself; the harness gives it ten (.claude/settings.json).
HOOK_SECONDS = 6
# While limited() runs: the time.monotonic() at which it gives up.
HOOK_DEADLINE = []

# A `<<` that is not part of a here-string.
HEREDOC_MAYBE = re.compile(r"(?<!<)<<(?!<)")


class Unreadable(Exception):
    """A here-document whose end, or what runs from it, the hook cannot tell."""


class Unclosed(Unreadable):
    """A quote, `${`, `$(` or backquote whose end the hook cannot tell."""


class OutOfTime(BaseException):
    """The hook is about to run into its time limit.

    Not an Exception: no `except Exception` on the way may take it for a bug
    of the hook and go on.
    """


def heredoc_delimiter(line, j):
    """The delimiter word at line[j:], as the shell reads it: (text, quoted, end).

    Returns None when the word runs into a backslash at the line end: the
    next line belongs to it. Shells do not agree on a `$` or a backquote in
    a delimiter, so those are not read at all.
    """
    parts = []
    quoted = False
    n = len(line)
    while j < n and line[j] not in " \t;&|<>()":
        c = line[j]
        if c == "'":
            end = line.find("'", j + 1)
            if end < 0:
                raise Unreadable("its delimiter has a quote that does not close on the line")
            parts.append(line[j + 1 : end])
            quoted = True
            j = end + 1
        elif c == '"':
            j += 1
            while j < n and line[j] != '"':
                if line[j] == "\\":
                    if j + 1 == n:
                        return None
                    if line[j + 1] in '$`"\\':
                        j += 1
                elif line[j] in "$`":
                    raise Unreadable("its delimiter holds a `$` or a backquote")
                parts.append(line[j])
                j += 1
            if j >= n:
                raise Unreadable("its delimiter has a quote that does not close on the line")
            quoted = True
            j += 1
        elif c == "\\":
            if j + 1 == n:
                return None
            parts.append(line[j + 1])
            quoted = True
            j += 2
        elif c in "$`":
            raise Unreadable("its delimiter holds a `$` or a backquote")
        else:
            parts.append(c)
            j += 1
    return "".join(parts), quoted, j


def heredoc_operators(line, stack):
    """The here-document operators of one line: (operators, continued, unsure).

    An operator is (strip tabs, delimiter, quoted).

    `<<` starts a here-document only where the shell reads an operator: not
    inside quotes (`python3 -c 'print(1 << n)'`), not in arithmetic
    (`$((1 << n))`), not in a parameter expansion (`${v:-a <<b}`), not in a
    comment, and not as part of a here-string (`<<<`). `stack` holds the
    contexts open at the start of the line and is updated: a quote or a `$(`
    can stay open over a line end. `continued` is true when the line ends
    with a backslash that joins the next line to it. `unsure` is true when
    the line holds what shells read differently (a quote inside a `${...}`
    that stands in double quotes, a `<<` inside `$[...]`): what follows it
    may be in another context than the one the hook assumes.
    """
    ops = []
    word_start = True
    continued = False
    unsure = False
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
        if ch == "$" and nxt == "(" and top in ('"', "${", "$["):
            arithmetic = line[i + 2 : i + 3] == "("
            stack.append("((" if arithmetic else "$(")
            word_start = True
            i += 3 if arithmetic else 2
            continue
        if ch == "$" and nxt in ("{", "[") and top not in ("((", "(a"):
            stack.append("$" + nxt)
            word_start = False
            i += 2
            continue
        if top == '"':
            if ch == '"':
                stack.pop()
            elif ch == "`":
                stack.append("`")
                word_start = True
            i += 1
            continue
        if top in ("${", "$["):
            if ch == ("}" if top == "${" else "]"):
                stack.pop()
            elif ch == "[" and top == "$[":
                stack.append("$[")
            elif ch == "`":
                stack.append("`")
                word_start = True
            elif ch in "'\"" and '"' not in stack:
                # `${v:+--opt "$v"}` outside double quotes: an ordinary quote.
                stack.append(ch)
            elif ch in "'\"" or (top == "$[" and ch == "<" and nxt == "<"):
                unsure = True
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
            word = heredoc_delimiter(line, j)
            if word is None:
                continued = True
                break
            delimiter, quoted, j = word
            if "`" in stack:
                # The shell takes the backslashes out of that text before it
                # reads it as a command: the body it sees is another one.
                raise Unreadable("it stands between backquotes")
            if delimiter:
                ops.append((strip_tabs, delimiter, quoted))
            elif quoted:
                raise Unreadable("its delimiter is empty")
            word_start = True
            i = j
            continue
        else:
            word_start = ch in " \t;&|"
        i += 1
    return ops, continued, unsure


def in_quoted_word(stack):
    """True when a line end at this point is inside a quoted word, not between commands."""
    for context in reversed(stack):
        if context in ("'", '"', "$'"):
            return True
        if context in ("$(", "(", "`"):
            return False
    return False


def odd_backslashes(line):
    """True when the line ends with a backslash that is not itself escaped."""
    return (len(line) - len(line.rstrip("\\"))) % 2 == 1


def split_heredocs(text):
    """Take the here-document bodies out of a script: (script without them, bodies, places).

    A body is data, not commands. It starts on the line after the one that
    ends the command with the operator, so not while a quote is open and not
    after a backslash at the line end. `bodies` is a list of
    (delimiter, quoted, text) in the order of the operators, and `places`
    gives for each the number of script lines in front of it.

    The lines taken out are hidden from every rule, so nothing is taken out
    on a guess: a here-document without its closing line, and one where
    shells do not agree on that line, raise Unreadable.
    """
    if "<<" not in text:
        return text, [], []
    out = []
    bodies = []
    places = []
    pending = []
    stack = []
    held = []
    base = []
    current = None
    source = text.split("\n")
    # A command line continued over many lines is read again with each of
    # them. Past this much reading the hook stops the command: a timeout
    # would let it pass.
    budget = 4 * len(text) + 6000000
    # The last line with a `<<` that may be an operator.
    last = max((n for n, line in enumerate(source) if HEREDOC_MAYBE.search(line)), default=-1)
    for number, line in enumerate(source):
        if current is not None:
            strip_tabs, delimiter, quoted, lines, joined = current
            if (line.lstrip("\t") if strip_tabs else line) == delimiter:
                if joined is not None:
                    raise Unreadable("a backslash joins its closing line to the line in front")
                bodies.append((delimiter, quoted, "\n".join(lines)))
                places.append(len(out))
                current = (*pending.pop(0), [], None) if pending else None
                continue
            lines.append(line)
            if not quoted:
                # In an unquoted body bash and zsh join a line that ends with
                # a backslash to the next one before they look for the
                # closing line; dash and ksh do not. `joined` is the text
                # joined so far, kept only while the closing line can still
                # come out of it: past that it is False, so that a body of
                # many continued lines is not copied once for each of them.
                if joined is False:
                    whole = None
                else:
                    whole = (joined or "") + line
                    if strip_tabs:
                        whole = whole.lstrip("\t")
                if odd_backslashes(line):
                    fits = whole is not None and delimiter.startswith(whole[:-1])
                    joined = whole[:-1] if fits else False
                else:
                    if joined is not None and whole == delimiter:
                        raise Unreadable("a backslash joins two lines to its closing line")
                    joined = None
                current = (strip_tabs, delimiter, quoted, lines, joined)
            continue
        out.append(line)
        if not held:
            base = list(stack)
        held.append(line)
        trial = list(base)
        whole = "".join(part[:-1] for part in held[:-1]) + line
        budget -= len(whole)
        if budget < 0:
            raise Unreadable("a command line in front of it is continued over too many lines")
        ops, continued, unsure = heredoc_operators(whole, trial)
        if continued and number + 1 < len(source):
            continue
        held = []
        stack = trial
        pending += ops
        if unsure and (last > number or HEREDOC_MAYBE.search(whole)):
            raise Unreadable(
                "a quote inside a double-quoted `${...}`, or a `$[...]`, stands before its `<<`"
            )
        if pending and not in_quoted_word(stack):
            current = (*pending.pop(0), [], None)
    if current is not None or pending:
        raise Unreadable("its closing line is missing")
    return "\n".join(out), bodies, places


def closing_backquote(text, start):
    """Index of the backquote that closes the one in front of `start`.

    This and the three functions below say where a part of a command ends, so
    that what stands behind it is read as commands. None of them guesses: an
    end that is not there, or that shells place differently, raises Unclosed.
    """
    i = start
    while i < len(text):
        if text[i] == "\\":
            i += 2
        elif text[i] == "`":
            return i
        else:
            i += 1
    raise Unclosed("a backquote does not close")


def backquoted_command(inner, quoted=False):
    """The command between backquotes: an escaped backslash, backquote or `$` comes out plain.

    Between backquotes that stand in double quotes (`quoted`), an escaped
    `"` does too.
    """
    return re.sub(r'\\([\\`$"])' if quoted else r"\\([\\`$])", r"\1", inner)


def heredoc_commands(body):
    """The commands the shell runs from the body of an unquoted here-document.

    Such a body is data that the shell expands like a double-quoted word:
    what stands in a `$(...)` or between backquotes in it runs, and a
    backslash at a line end joins the two lines. Each command comes back as
    a command substitution of its own. One that does not end in the body
    raises Unreadable.
    """
    out = []
    text = re.sub(r"(?<!\\)((?:\\\\)*)\\\n", r"\1", body)
    i = 0
    while i < len(text):
        if text[i] == "\\":
            i += 2
        elif text.startswith("$(", i):
            try:
                end = closing_paren(text, i + 2)
            except Unclosed as exc:
                raise Unreadable(f"a `$(` in its body does not end there: {exc}") from None
            out.append(text[i : end + 1])
            i = end + 1
        elif text[i] == "`":
            try:
                end = closing_backquote(text, i + 1)
                inner = backquoted_command(text[i + 1 : end])
                whole = closing_paren(inner + "\n)", 0) == len(inner) + 1
            except Unclosed as exc:
                raise Unreadable(f"a backquote in its body does not end there: {exc}") from None
            if not whole:
                raise Unreadable("the command between backquotes in its body does not end there")
            out.append("$( " + inner + "\n)")
            i = end + 1
        else:
            i += 1
    return out


def strip_heredocs(text):
    """Remove here-document bodies, which are data and not commands.

    What the body of a here-document with an unquoted delimiter runs comes
    back where the body stood, as command substitutions: the commands on the
    lines behind it come after it, as they do in the shell. The result
    still holds the operators, without their bodies: it must not be given to
    this function again.
    """
    script, bodies, places = split_heredocs(text)
    lines = script.split("\n")
    for (_, quoted, body), place in reversed(list(zip(bodies, places))):
        if not quoted:
            lines[place:place] = [strip_heredocs(ran) for ran in heredoc_commands(body)]
    return "\n".join(lines)


def closing_quote(text, start):
    """Index of the `"` that closes the one in front of `start`."""
    i = start
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "\\":
            i += 2
        elif ch == '"':
            return i
        elif text.startswith("$(", i):
            i = closing_paren(text, i + 2) + 1
        elif text.startswith("${", i):
            i = closing_brace(text, i + 2, True) + 1
        elif ch == "`":
            i = closing_backquote(text, i + 1) + 1
        else:
            i += 1
    raise Unclosed('a `"` does not close')


def closing_brace(text, start, quoted):
    """Index of the `}` that closes the `${` in front of `start`.

    `quoted` says that the `${` stands in double quotes. A quote inside it
    is then read differently from shell to shell (it quotes, or it is a
    character like any other), so the hook does not say where the `}` is.
    Outside double quotes it is an ordinary quote.
    """
    i = start
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "\\":
            i += 2
        elif ch == "}":
            return i
        elif ch in "'\"" and quoted:
            raise Unclosed("a quote stands inside a `${...}` that is in double quotes")
        elif ch == "'":
            if text[i - 1 : i] == "$" and i > start:
                i += 1
                while i < n and text[i] != "'":
                    i += 2 if text[i] == "\\" else 1
            else:
                end = text.find("'", i + 1)
                i = n if end < 0 else end
            if i >= n:
                raise Unclosed("a `'` does not close")
            i += 1
        elif ch == '"':
            i = closing_quote(text, i + 1) + 1
        elif text.startswith("$(", i):
            i = closing_paren(text, i + 2) + 1
        elif text.startswith("${", i):
            i = closing_brace(text, i + 2, quoted) + 1
        elif ch == "`":
            i = closing_backquote(text, i + 1) + 1
        else:
            i += 1
    raise Unclosed("a `${` does not close")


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
    """Index of the `)` that closes the `(` in front of `start`.

    Read as the shell reads commands: a `)` in quotes, in a comment, between
    backquotes or in `${...}` does not count, and neither does the one that
    ends a pattern of `case`.
    """
    depth = 1
    cases = []
    word_start = True
    command = True
    i = start
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "\\":
            word_start = command = False
            i += 2
        elif ch in " \t":
            word_start = True
            i += 1
        elif ch in "\n;&|":
            word_start = command = True
            i += 1
        elif ch == "#" and word_start:
            end = text.find("\n", i)
            i = n if end < 0 else end
        elif ch == "'":
            if text[i - 1 : i] == "$" and i > start:
                # $'...': a backslash escapes the quote.
                i += 1
                while i < n and text[i] != "'":
                    i += 2 if text[i] == "\\" else 1
            else:
                end = text.find("'", i + 1)
                i = n if end < 0 else end
            if i >= n:
                raise Unclosed("a `'` does not close")
            word_start = command = False
            i += 1
        elif ch == '"':
            word_start = command = False
            i = closing_quote(text, i + 1) + 1
        elif ch == "`":
            word_start = command = False
            i = closing_backquote(text, i + 1) + 1
        elif text.startswith("${", i):
            word_start = command = False
            i = closing_brace(text, i + 2, False) + 1
        elif ch == "(":
            depth += 1
            word_start = command = True
            i += 1
        elif ch == ")":
            if cases and depth == cases[-1]:
                # The end of a pattern of `case`: the commands of the branch follow.
                word_start = command = True
            else:
                depth -= 1
                if depth == 0:
                    return i
                word_start = True
                command = False
            i += 1
        else:
            j = i + 1
            while j < n and text[j] not in " \t\n;&|()'\"`\\" and not text.startswith("${", j):
                j += 1
            word = text[i:j]
            if command and word == "case":
                cases.append(depth)
            elif command and word == "esac" and cases:
                cases.pop()
            command = command and word in COMMAND_STILL_STARTS
            word_start = False
            i = j
    raise Unclosed("a `$(` does not close")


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
    behind = []
    i = 0
    while i < len(text) or behind:
        if i >= len(text):
            text, i = behind.pop()
            continue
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
                cur.append(substitution_mark(text[i + 2 : end]))
                i = end + 1
            elif ch == "`":
                end = closing_backquote(text, i + 1)
                inner = backquoted_command(text[i + 1 : end], True)
                subs.append(inner)
                cur.append(substitution_mark(inner))
                i = end + 1
            else:
                cur.append(ch)
                if ch == '"':
                    quote = None
                elif ch == "$":
                    note_live(text, i)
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
            try:
                end = closing_backquote(text, i + 1)
            except Unclosed:
                # No shell runs this line. What stands behind the backquote
                # is read as commands all the same.
                cur.append(" ; ")
                word_start = True
                i += 1
                continue
            # Read it as `$(...)`: what an escaped backquote nests is then
            # met as a backquote of its own. The rest of the text waits,
            # so a comment in the command ends with it.
            behind.append((text, end + 1))
            text, i = "$(" + backquoted_command(text[i + 1 : end]) + "\n)", 0
        else:
            if ch in "'\"":
                quote = ch
            elif ch == "$":
                note_live(text, i)
            cur.append(ch)
            word_start = ch in " \t;&|()"
            i += 1
    lines.append(("".join(cur), subs))
    return lines


def substitution_mark(text):
    """The two characters that stand for `$(text)` inside double quotes."""
    SUBSTITUTIONS.append(text)
    return SUBSTITUTED + chr(SUBSTITUTION_BASE + min(len(SUBSTITUTIONS) - 1, 0x16FF))


def note_live(text, i):
    """Remember the variable that the `$` at text[i] reads, if it reads one."""
    found = LIVE.match(text, i)
    if found:
        LIVE_VARIABLES.add(found.group(1))


# Operators that still count for the next command when a line ends with them.
LINE_END_OPERATORS = {"&", "&&", "||", "|", "|&"}


class Words(list):
    """The words of a simple command; `before` is the operator in front of it."""

    before = "\n"


def simple_commands(text, stripped=False):
    """Split a shell command line into simple commands (lists of words).

    `stripped` says that the here-document bodies are out of `text` already:
    it is a piece of a script that strip_heredocs() has returned.
    """
    commands = []
    # The operator a line ends with, when the command behind it is on a later line.
    carried = ""
    for line, substitutions in logical_lines(text if stripped else strip_heredocs(text)):
        lexer = shlex.shlex(line, posix=True, punctuation_chars=True)
        lexer.whitespace_split = True
        # logical_lines() has removed the comments; `#` inside a word is text.
        lexer.commenters = ""
        try:
            tokens = list(lexer)
        except ValueError:
            # Unbalanced quote: fall back to a plain split, a command per line.
            tokens = [tok for part in line.split("\n") for tok in (*part.split(), ";")]
        current = Words()
        if carried:
            current.before = carried
        for tok in tokens:
            if tok in OPERATORS or (tok and set(tok) <= set("&|;()")):
                if current:
                    # `cmd $(...)`: logical_lines() has left ` ( ` in the line.
                    current.substituted = tok.startswith("(")
                    commands.append(current)
                current = Words()
                current.before = tok.replace("(", "").replace(")", "") or "("
                # Parentheses open and close a subshell: keep them as markers,
                # so that a `cd` inside does not count for what follows.
                commands.extend([ch] for ch in tok if ch in "()")
            else:
                current.append(tok)
        if tokens:
            # `a &&` or `a &` at a line end: the next command stands behind it.
            carried = "" if current or current.before not in LINE_END_OPERATORS else current.before
        if current:
            commands.append(current)
        for body in substitutions:
            # It runs in its own process: scope it like a subshell. The no-op
            # in front keeps it apart from the last command of the line, which
            # a `(` directly behind it would mark as holding a substitution.
            commands.extend([[":"], ["("], *simple_commands(body, stripped=True), [")"]])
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
    file there is nothing to do.

    The hook runs before the command line does, and reads the shell only in
    part. So the rule of this class is: it lets a command pass in silence
    only when it has read all of what goes out. A list that cannot be read, a
    file the line itself rewrites, a variable or a substitution whose value
    is not on the line, a ref it cannot resolve, a scan that runs out of time:
    each is a `ScanError`, which stops the command. Silence there would read
    as "nothing found".
    """

    def __init__(self, command, fixed=None, bound=None, looped=None):
        """Start a scan for one command line; `fixed` is a list that replaces the file."""
        self.command = command
        self.fixed = fixed
        # How often each variable is given a value on the line, and how many
        # of these times by the header of a `for` loop.
        self.bound = bound or {}
        self.looped = looped or {}
        self.lists = {}
        self.added = []
        self.variables = {}
        self.docs = split_heredocs(command)[1]
        # (directory, words) of the commands of the line in front of the current one,
        # and for each of them (firm, linked, chain): see track().
        self.seen = []
        self.ran = []
        self.firm = self.linked = self.certain = self.apart = False
        # Loops and conditionals open at the current command: for a `for`
        # loop the name of its variable, else None.
        self.frames = []
        # Directories the line may be in instead of the one the hook follows,
        # after a `cd` that may not have run; `loose` is the one in front of
        # such a `cd` while its `&&` chain lasts. `shells` keeps both over a
        # subshell.
        self.adrift = []
        self.loose = None
        self.shells = []
        # git subcommands so far that move a ref or a remote, commits aside.
        self.changed = []
        # For every `git commit` so far: its directory and the commands in
        # front of it, among which a push looks for one that writes a file.
        self.commits = []
        # Loop variables with the values written on the line: name -> values.
        # A name that a loop gives values the hook cannot read is `unknown`.
        self.loops = {}
        self.unknown = set()
        # True while every command of the current `&&` chain so far is a `cd`
        # or an assignment: what stands behind them runs as surely as they do.
        self.sure = True
        # The operator in front of the current command, and the number of its
        # `&&` chain: a variable set behind `&&` holds for the rest of the chain.
        self.before = "\n"
        self.chain = 0
        # True while the command looked at is followed by `$(...)` outside quotes.
        self.follows = False
        # Name of the exception when a step of the scan failed on a bug of its
        # own: what the scan knows about the line is then not to be trusted.
        self.broken = ""
        self.deadline = time.monotonic() + SCAN_SECONDS
        if HOOK_DEADLINE:
            self.deadline = min(self.deadline, HOOK_DEADLINE[0] - SCAN_MARGIN)

    def failed(self, cwd, exc, publishes=True):
        """Findings for a bug in the scan itself.

        The hook lets a command through when it fails as a whole, so that a
        bug cannot block every shell command. A bug in here must not go that
        way: it would take the other rules along, and a command that
        publishes would pass unread. So the failure stays in the scan, and
        where a list is in reach the command that publishes is stopped.
        """
        if isinstance(exc, Unreadable):
            # Not a bug: the command is not read, and check_command() refuses it.
            raise exc
        self.broken = self.broken or type(exc).__name__
        if not publishes:
            return []
        try:
            if not self.terms(cwd):
                return []
        except Exception:  # noqa: BLE001
            # Whether there is a list could not be found out either: the
            # command is stopped, because a list may be there.
            pass
        why = f"the check itself failed ({self.broken})"
        return [(REASON_TERMS_SCAN.format(why=why), True)]

    def note(self, words, plain, after="\n", shell=True, flat=None):
        """`track()`, with a bug in it kept inside the scan."""
        try:
            self.track(words, plain, after, shell, plain if flat is None else flat)
        except Exception as exc:  # noqa: BLE001 - see failed()
            self.failed("", exc, publishes=False)

    def enter(self):
        """A subshell starts: a `cd` in it ends with it."""
        self.shells.append((list(self.adrift), self.loose))

    def leave(self):
        """A subshell ends."""
        if self.shells:
            self.adrift, self.loose = self.shells.pop()

    def moved(self, cwd, words):
        """The directory behind a `cd`; one that may not run leaves the line adrift.

        The hook takes a `cd` that runs to succeed. Whether it runs is
        another matter: behind `&&` it does for the rest of its chain only,
        and behind `||`, in a pipe, in the background, in a loop or in a
        conditional the commands that follow may be in either directory.
        """
        try:
            target = self.expand(words[1]) if len(words) > 1 else "~"
            if self.apart:
                self.adrift.append(cwd)
            elif not self.certain and self.loose is None:
                self.loose = cwd
            return os.path.join(cwd or ".", os.path.expanduser(target))
        except Exception as exc:  # noqa: BLE001 - see failed()
            self.failed("", exc, publishes=False)
            return cwd

    def lost(self, cwd):
        """`pushd`, `popd`: the hook does not follow them."""
        self.adrift.append(cwd)

    def directory(self, text):
        """The directory a `cd` names, with the variables of the line filled in."""
        try:
            return self.expand(text)
        except Exception as exc:  # noqa: BLE001 - see failed()
            self.failed("", exc, publishes=False)
            return text

    def remember(self, cwd, words):
        """Keep a command of the line for the commands behind it."""
        try:
            self.seen.append((cwd, [self.expand(w) for w in words]))
            self.ran.append((self.firm, self.linked, self.chain))
        except Exception as exc:  # noqa: BLE001 - see failed()
            self.failed("", exc, publishes=False)

    def track(self, words, plain, after="\n", shell=True, flat=True):
        """Remember the variables a plain assignment sets (`S=/tmp/x`, `export S=...`).

        A value is followed only when nothing else can give the name another
        one: it is bound once on the whole line (`bound`), by a command that
        is nothing but assignments, outside a subshell, a loop, a conditional
        and a function (`plain`), and not behind `||`, in a pipe or in the
        background (`after` is the operator behind it). Behind `&&` it holds
        for the commands of the same chain, which do not run without it, and
        for the whole line when only `cd` and assignments stand in front of
        it in the chain (`cd dir && S=...`: the hook takes a `cd` to succeed
        everywhere). A prefix assignment (`S=x gh ...`) is not one: the shell
        expands `$S` in that command before it applies.

        A `for` loop over words written on the line (`for n in 12 13`) gives
        its variable these values, from its `do` to its `done`. `shell` is
        False inside a subshell, whose variables end with it.

        The same question is asked of a command that writes a file and of a
        `cd`: does it run before the commands behind it? `certain` says that
        the current command does, when the line gets that far (`flat` is
        `plain` without the subshell: a `cd` holds inside one). `firm` adds
        that it is not in a subshell, and `linked` that it runs at least
        before the later commands of its own `&&` chain.
        """
        self.before = getattr(words, "before", "\n")
        if self.before != "&&":
            self.chain += 1
            self.sure = True
            if self.loose is not None:
                self.adrift.append(self.loose)
                self.loose = None
        sure = self.sure
        if words and words[0] in CLOSERS and self.frames:
            ended = self.frames.pop()
            if ended is not None:
                # Behind `done` the variable keeps a value of the loop, or
                # the one it had: not one the hook follows.
                self.loops.pop(ended, None)
        for i, w in enumerate(words):
            if w in OPENERS:
                self.frames.append(words[i + 1] if w == "for" and i + 1 < len(words) else None)
            elif w not in SHELL_KEYWORDS:
                break
        names = list(words)
        if names and names[0] in DECLARERS:
            names = [w for w in names[1:] if not w.startswith("-")]
        pairs = [ASSIGNMENT.match(w) for w in names]
        assigns = bool(names) and all(pairs)
        self.sure = sure and (assigns or strip_prefix(list(words))[:1] == ["cd"])
        loop = [w for w in words if w not in SHELL_KEYWORDS]
        if loop[:1] == ["for"] and len(loop) > 1:
            # Several loops may use one name: it then has the values of all.
            name = loop[1]
            literal = shell and not self.follows and loop[2:3] == ["in"]
            literal = literal and self.bound.get(name) == self.looped.get(name)
            if not literal or any(re.search("[$`*?\\[{~" + SUBSTITUTED + "]", v) for v in loop[3:]):
                self.unknown.add(name)
            self.loops[name] = loop[3:]
            if name in self.unknown:
                del self.loops[name]
        apart = self.before in ("||", "|", "|&") or after in ("|", "|&", "&")
        self.apart = apart
        self.certain = flat and not apart and (self.before != "&&" or sure)
        self.firm = self.certain and shell
        self.linked = flat and shell and not apart
        if not assigns or not plain or apart:
            return
        for found in pairs:
            if self.bound.get(found.group(1)) == 1 and not self.looped.get(found.group(1)):
                chain = self.chain if self.before == "&&" and not sure else None
                self.variables[found.group(1)] = (self.expand(found.group(2)), chain)

    def variants(self, words):
        """The words of a command, once for every value its loop variables take."""
        raw = [self.expand(w) for w in words]
        read = {f.group(1) or f.group(2) for w in raw for f in VARIABLE.finditer(w)}
        used = sorted(read.intersection(self.loops))
        runs = 1
        for name in used:
            runs *= len(self.loops[name])
        if runs > SCAN_MAX_RUNS:
            raise ScanError(f"a loop runs this command {runs} times, too many to read")
        if not runs:
            # Nothing to search is not the same as nothing found.
            raise ScanError("a loop around this command has no values on the command line")
        out = []
        for combo in itertools.product(*(self.loops[name] for name in used)):
            value = dict(zip(used, combo))

            def fill(found, value=value):
                return value.get(found.group(1) or found.group(2), found.group(0))

            out.append([VARIABLE.sub(fill, w) for w in raw])
        return out

    def writer(self, cwd, seen):
        """The first command of `seen` that may write a file of the checkout of cwd, or ''.

        A redirection to a file outside the checkout (a message written to a
        scratch directory) changes nothing a commit takes.
        """
        top = os.path.realpath((self.repo_dirs(cwd) or [cwd or "."])[0])
        for where, words in seen:
            command = strip_prefix(without_redirections(words))
            if not command:
                continue
            for _, target in redirect_targets(words):
                path = os.path.realpath(os.path.join(where or ".", os.path.expanduser(target)))
                unread = "$" in target or "`" in target or SUBSTITUTED in target
                if unread or os.path.commonpath([top, path]) == top:
                    return os.path.basename(command[0]) + " > " + target
            if os.path.basename(command[0]) == "git":
                sub, args = git_subcommand(command)[:2]
                if sub != "commit" and not git_only_reads(sub, args):
                    return f"git {sub}"
            elif writes_files(command):
                return os.path.basename(command[0])
        return ""

    def expand(self, text):
        """`text` with the variables the line has set filled in; others stay."""

        def value(found):
            known = self.variables.get(found.group(1) or found.group(2))
            if known and known[1] in (None, self.chain):
                return known[0]
            return found.group(0)

        return VARIABLE.sub(value, text)

    def settled(self, words):
        """Refuse words that hold a variable whose value is not on the line."""
        for w in words:
            for found in LIVE.finditer(w):
                if found.group(1) in LIVE_VARIABLES:
                    raise ScanError(
                        f"the value of ${found.group(1)} is not on the command line, "
                        "or is set in a way the hook does not follow"
                    )

    def doc_text(self, delimiter):
        """Text of the here-documents of the line that end with `delimiter`.

        With an unquoted delimiter the shell expands the body. Variables the
        line has set are filled in; anything else it would expand is text the
        hook does not have. It also joins a line that ends with a backslash
        to the next one, so a term can stand across the two. Behind a quoted
        delimiter the lines stay apart, but bash 3.2 joins them inside
        `"$(...)"`: that text is searched both ways.
        """
        found = [(quoted, body) for name, quoted, body in self.docs if name == delimiter]
        if not found:
            raise ScanError("a here-document of the command line could not be read")
        out = []
        for quoted, body in found:
            joined = CONTINUED.sub(lambda m: "" if m.group(1) == "\n" else m.group(0), body)
            if quoted and joined != body:
                out.append(joined)
            if not quoted:
                body = joined
                body = body.replace("\\$", "\ue001").replace("\\`", "\ue002")
                body = self.expand(body)
                if re.search(r"\$[A-Za-z_{(0-9@*#?!$-]|`", body):
                    raise ScanError(
                        "a here-document with an unquoted delimiter takes text from a "
                        "variable or a command (quote the delimiter: <<'EOF')"
                    )
                body = body.replace("\ue001", "$").replace("\ue002", "`")
            out.append(body)
        return "\n".join(out)

    def unseen(self, words, texts):
        """Add what stands for a command substitution in `words`, or say it cannot be read.

        `git commit -m "$(cat <<'EOF' ... EOF)"` takes its message from a
        here-document, which the hook reads: that one, not any other of the
        line. Every other substitution (`--body "$(cat notes.md)"`) is text
        it does not have.
        """
        if self.follows:
            raise ScanError("part of the command comes from a command substitution")
        for w in words:
            for i, ch in enumerate(w[:-1]):
                if ch != SUBSTITUTED:
                    continue
                number = ord(w[i + 1]) - SUBSTITUTION_BASE
                inner = SUBSTITUTIONS[number].strip() if 0 <= number < len(SUBSTITUTIONS) else ""
                ops = heredoc_operators(inner, [])[0]
                if len(ops) != 1 or not re.fullmatch(r"cat\s*<<-?\s*\S+", inner):
                    raise ScanError("part of the command comes from a command substitution")
                texts.append(("a here-document of the command line", self.doc_text(ops[0][1])))
        return texts

    def must_exist(self, cwd):
        """Refuse to guess when the directory of the command is not known."""
        if cwd and not os.path.isdir(cwd):
            # `cd "$dir" && git push`: the hook cannot tell which checkout.
            raise ScanError(f"the directory {cwd} is not there to look at")

    def tick(self):
        """Stop the scan when its time is up."""
        if time.monotonic() > self.deadline:
            raise ScanError("the scan took too long")

    @contextlib.contextmanager
    def time_limit(self):
        """Stop whatever runs inside when the time of the scan is up.

        `tick()` is only reached between steps. One search with a pattern
        that backtracks, or one read from a slow disk, can outlast the scan's
        time. The timer interrupts the step. It is the timer of limited():
        the scan ends before the hook does, and on the way out the timer is
        set to the hook's limit again.
        """
        if not hasattr(signal, "setitimer"):
            yield
            return

        def stop(*_):
            raise ScanError("the scan took too long")

        before = signal.signal(signal.SIGALRM, stop)
        signal.setitimer(signal.ITIMER_REAL, max(self.deadline - time.monotonic(), 0.001))
        try:
            yield
        finally:
            signal.setitimer(signal.ITIMER_REAL, 0)
            signal.signal(signal.SIGALRM, before)
            if HOOK_DEADLINE:
                # The one timer goes back to the limit of the whole hook.
                left = HOOK_DEADLINE[0] - time.monotonic()
                signal.setitimer(signal.ITIMER_REAL, max(left, 0.001))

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

    def config(self, cwd, *args):
        """Value of `git config <args>`, '' when it is not set."""
        return (self.git_out(cwd, "config", *args, may_fail=True) or "").strip()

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
        """Whole text of a file the command names; None when it is not there."""
        if "$" in name or "`" in name or SUBSTITUTED in name:
            # A loop variable, a command substitution: which file is not known.
            raise ScanError(f"the file name {name} holds a variable the hook cannot resolve")
        self.tick()
        path = os.path.join(cwd or ".", os.path.expanduser(name))
        try:
            with open(path, "rb") as fh:
                data = fh.read(SCAN_FILE_BYTES + 1)
        except FileNotFoundError:
            return None
        except OSError as exc:
            raise ScanError(f"the file {name} cannot be read") from exc
        if len(data) > SCAN_FILE_BYTES:
            # The rest would go out unread.
            raise ScanError(f"the file {name} is larger than {SCAN_FILE_BYTES // 1000} kB")
        return data.decode("utf-8", "replace")

    def touched(self, cwd, name):
        """How the commands in front of the current one touch a file it names.

        Returns (delimiter, sure): the delimiter of the here-document that
        writes the file (`cat > f <<'EOF'`), or None when no command touches
        it, and whether that writer runs before the current command for
        sure. When it may be skipped (`test -d d && cat > f <<'EOF'`), the
        file goes out as it is on the disk now. The hook reads the disk
        before the line runs: when another command of the line writes or may
        change the file in any other way, what it would read is the old text.
        """
        path = os.path.abspath(os.path.join(cwd or ".", os.path.expanduser(name)))
        base = os.path.basename(path)

        def same(where, word):
            if os.path.abspath(os.path.join(where or ".", os.path.expanduser(word))) == path:
                return True
            if base in word:
                return True
            return any(c in word for c in "*?[") and fnmatch.fnmatch(base, os.path.basename(word))

        def exact(where, word):
            return os.path.abspath(os.path.join(where or ".", os.path.expanduser(word))) == path

        writer = None
        sure = False
        changed = any(base in body for _, _, body in self.docs)
        for (where, words), (firm, linked, chain) in zip(self.seen, self.ran):
            targets = [(op, t) for op, t in redirect_targets(words) if same(where, t)]
            command = strip_prefix(without_redirections(words))
            if not targets and not any(same(where, w) for w in command[1:]):
                continue
            prog = os.path.basename(command[0]) if command else ""
            docs = own_heredocs(words)
            if targets:
                plain_cat = prog == "cat" and len(command) == 1 and len(docs) == 1
                # The here-document is the text when the writer writes this
                # very file, and the only text when it runs for sure.
                plain_cat = plain_cat and all(exact(where, t) for _, t in targets)
                if plain_cat and [op for op, _ in targets] == [">"] and writer is None:
                    writer = docs[0]
                    sure = firm or (linked and chain == self.chain)
                else:
                    changed = True
            elif prog == "git":
                changed = changed or git_subcommand(command)[0] in GIT_FILE_CHANGERS
            else:
                changed = changed or writes_files(command)
        if changed:
            raise ScanError(
                f"another command of the line writes or may change the file {name}, and the "
                "hook reads it before the line runs: run this command on its own"
            )
        return writer, sure

    def stdin_text(self, raw):
        """The text a command reads from standard input: its here-document or here-string."""
        own = own_heredocs(raw)
        if own:
            return "a here-document of the command line", self.doc_text(own[-1])
        strings = [raw[i + 1] for i, w in enumerate(raw[:-1]) if w == "<<<"]
        if strings:
            return "a here-string of the command line", strings[-1]
        previous = strip_prefix(self.seen[-1][1]) if self.seen else []
        if self.before == "|" and previous[:2] == ["cat", "<<"] and len(previous) == 3:
            return "a here-document of the command line", self.doc_text(previous[2].lstrip("-"))
        raise ScanError("standard input is not there to read")

    def named_files(self, cwd, names, raw):
        """Texts of the files a command reads its message or body from.

        `-` is standard input. A file may be written by a here-document of
        the same line (`cat > f <<'EOF' ...; gh pr create -F f`): then that
        here-document is the text. Else the file is read from the disk, which
        holds what goes out only when no other command of the line touches it.
        """
        texts = []
        for name in names:
            if name in ("", "-"):
                texts.append(self.stdin_text(raw))
                continue
            if "$" in name or "`" in name or SUBSTITUTED in name:
                raise ScanError(f"the file name {name} holds a variable the hook cannot resolve")
            writer, sure = self.touched(cwd, name)
            if writer is not None:
                texts.append((f"the here-document that writes {name}", self.doc_text(writer)))
                if sure:
                    continue
            text = self.read(cwd, name)
            if text is not None:
                texts.append((f"file {name}", text))
            elif writer is None:
                raise ScanError(f"the file {name} is not there to read")
        return texts

    def new_files(self, where, add_args):
        """Files that one `git add` of the command line brings in for the first time."""
        self.settled(add_args)
        if any("$" in a or "`" in a or SUBSTITUTED in a for a in add_args):
            raise ScanError("`git add` names files through a variable the hook cannot resolve")
        longs, shorts, positional, paths = option_sets(add_args)
        unknown = [o for o in longs if not abbrev(o, *ADD_LONGS)]
        unknown += ["-" + letter for letter in shorts if letter not in ADD_SHORTS]
        if unknown:
            # --pathspec-from-file, --patch, ...: which files go in is not on the line.
            raise ScanError(f"`git add {unknown[0]}` adds files the hook cannot list")
        specs = positional + (paths or [])
        everything = "A" in shorts or any(abbrev(o, "--all") for o in longs)
        if "u" in shorts or any(abbrev(o, "--update") for o in longs):
            return []
        if not specs and not everything:
            return []
        listing = ["ls-files", "-o", "-z"]
        if "f" not in shorts and not any(abbrev(o, "--force") for o in longs):
            # Without --force an ignored file stays out.
            listing.append("--exclude-standard")
        names = self.git_out(where, *listing, "--", *(specs or [":/"])).split("\0")
        names = [n for n in names if n]
        if len(names) > SCAN_MAX_FILES:
            raise ScanError(f"{len(names)} untracked files would be added")
        texts = []
        for name in names:
            path = os.path.join(where or ".", name)
            # git records a symbolic link as the path it points to.
            text = os.readlink(path) if os.path.islink(path) else self.read(where, name)
            if text is None:
                raise ScanError(f"the new file {name} cannot be read")
            texts.append((f"new file {name}", name + "\n" + text))
        return texts

    def commit_texts(self, args, cwd, raw):
        """What `git commit <args>` would record: message, changes, new files.

        The index and the working tree are read as they are before the line
        runs: what another command of the line changes in them is not seen
        here. A push of its own reads the commits themselves; a push on the
        same line is stopped when such a command stands in front of the
        commit (`writer()`).
        """
        self.must_exist(cwd)
        self.settled(args)
        texts = [("the commit command", " ".join(args))]
        texts += self.named_files(cwd, commit_option_values(args, "F", ("--file",)), raw)
        reused = commit_option_values(
            args, "Cc", ("--reuse-message", "--reedit-message", "--fixup", "--squash")
        )
        if any(abbrev(a, "--amend") for a in args):
            reused.append("HEAD")
        for ref in reused:
            # The message, or its subject line, comes from that commit.
            ref = ref.split(":", 1)[1] if ref.startswith(("amend:", "reword:")) else ref
            message = self.git_out(cwd, "log", "-1", "--format=%B", ref, may_fail=True)
            if message is None:
                raise ScanError(f"the commit {ref} that gives the message is not there to read")
            texts.append((f"the message of {ref}", message))
        # The index is not final when the hook runs (`git add f && git commit`),
        # so both are read: the tracked files against HEAD, and what is staged
        # already, which the working tree may no longer show.
        opts = ("-U0", "--no-color", "--no-ext-diff", "--no-textconv")
        diff = self.git_out(cwd, "diff", "HEAD", *opts, may_fail=True)  # None: no commit yet
        texts.append(("the uncommitted changes", added_lines(diff or "")))
        texts.append(
            ("the staged changes", added_lines(self.git_out(cwd, "diff", "--cached", *opts)))
        )
        for name in ("MERGE_MSG", "SQUASH_MSG"):
            # The message git has prepared for a merge that is being concluded.
            path = self.git_out(cwd, "rev-parse", "--git-path", name).strip()
            prepared = self.read(cwd, path)
            if prepared is not None:
                texts.append((f"the prepared message {name}", prepared))
        for add_cwd, add_variants, substituted in self.added:
            if substituted:
                raise ScanError("`git add` takes its files from a command substitution")
            if isinstance(add_variants, ScanError):
                raise add_variants
            for variant in add_variants:
                _, add_args, _, where = git_subcommand(without_redirections(variant), add_cwd)
                texts += self.new_files(where, add_args)
        return self.unseen(args, texts)

    def push_remote(self, cwd, first):
        """Name of the remote a push goes to, '' when the hook cannot tell.

        Only for a remote it knows can it say which commits are there already
        (its remote-tracking branches). A URL counts when a remote is
        configured with it; one remote that fetches from one place and pushes
        to another does not.
        """
        remotes = self.git_out(cwd, "remote").split()
        if self.config(cwd, "--get-regexp", r"^url\..*\.pushinsteadof$"):
            return ""
        name = ""
        if first:
            urls = {r: self.config(cwd, "--get-all", f"remote.{r}.url").split() for r in remotes}
            name = next((r for r in remotes if first[0] == r or first[0] in urls[r]), "")
        else:
            branch = current_branch(cwd)
            keys = ["remote.pushDefault"]
            if branch:
                keys = [f"branch.{branch}.pushRemote", *keys, f"branch.{branch}.remote"]
            for key in keys:
                name = name or self.config(cwd, "--get", key)
            name = name or "origin"
        if name not in remotes or self.config(cwd, "--get-all", f"remote.{name}.pushurl"):
            return ""
        return name

    def push_texts(self, args, cwd, _raw=None):
        """What `git push <args>` would publish: ref names, tag texts and the new commits.

        The refs are read as they are before the line runs. A commit that the
        same line makes in front of the push is not among them: its text is
        what `commit_texts` has read, which holds when no command in front of
        the commit may write a file. Any other git command that moves a ref
        leaves the hook with refs that are not the ones the push sends.
        """
        longs, shorts, positional, paths = option_sets(args, *GIT_VALUE_OPTS["push"])
        if "n" in shorts or any(abbrev(o, "--dry-run") for o in longs):
            return []
        self.must_exist(cwd)
        self.settled(args)
        submodules = self.config(cwd, "--get", "push.recurseSubmodules")
        for o in args:
            if "=" in o and abbrev(o, "--recurse-submodules"):
                submodules = o.split("=", 1)[1]
        if any(abbrev(o, "--repo") for o in longs) or submodules in ("on-demand", "only"):
            raise ScanError("where this push goes, or what it takes along, is not on the line")
        words = positional + (paths or [])
        specs = words[1:]
        delete = "d" in shorts or any(abbrev(o, "--delete") for o in longs)
        mirror = any(abbrev(o, "--mirror") for o in longs)
        branches = mirror or any(abbrev(o, "--all", "--branches") for o in longs)
        tags = mirror or any(abbrev(o, "--tags") for o in longs)
        texts = [("the push command", " ".join(args))]
        if delete:
            return texts
        if self.changed:
            raise ScanError(
                f"`git {self.changed[0]}` earlier on the line changes what the push sends: "
                "run the push as a command of its own"
            )
        writers = [w for w in (self.writer(*made) for made in self.commits) if w]
        if writers:
            raise ScanError(
                f"a commit of this line goes out with the push, and `{writers[0]}` in front of "
                "it may change the files it takes: run the push as a command of its own"
            )
        revs = []
        names = []
        i = 0
        while i < len(specs):
            ref = specs[i]
            i += 1
            if ref == "tag" and i < len(specs):
                ref = "refs/tags/" + specs[i]
                i += 1
            source = ref.lstrip("+").split(":")[0]
            if not source:
                continue  # `:branch` deletes
            if "*" in source:
                if not source.startswith("refs/"):
                    raise ScanError(f"the refspec {ref} selects refs the hook cannot list")
                listed = self.git_out(cwd, "for-each-ref", "--format=%(refname)", source).split()
                names += listed
                revs += listed
                continue
            verify = ("rev-parse", "--quiet", "--verify", source + "^{commit}")
            if self.git_out(cwd, *verify, may_fail=True) is None:
                raise ScanError(f"the ref {source} of the push is not there to read")
            revs.append(source)
            # `HEAD` and `@` go out under the name of the branch.
            full = ("rev-parse", "--symbolic-full-name", source)
            names.append(self.git_out(cwd, *full, may_fail=True) or "")
            if (self.git_out(cwd, "cat-file", "-t", source, may_fail=True) or "").strip() == "tag":
                # An annotated tag: its message goes out too (not its header).
                message = self.git_out(cwd, "cat-file", "-p", source).partition("\n\n")[2]
                texts.append((f"the tag {source}", message))
        if branches:
            where = () if mirror else ("refs/heads",)
            names += self.git_out(cwd, "for-each-ref", "--format=%(refname)", *where).split()
            revs.append("--all" if mirror else "--branches")
        if tags or any(abbrev(o, "--follow-tags") for o in longs):
            # Which tags the remote has is not known here: all are read, with
            # the text of the annotated ones.
            form = "--format=%(refname)%0a%(contents)"
            texts.append(("the tags", self.git_out(cwd, "for-each-ref", form, "refs/tags")))
        if tags:
            revs.append("--tags")
        remote = self.push_remote(cwd, words[:1])
        if not specs and not branches and not tags:
            # Without a refspec the current branch goes out, under its own
            # name, unless the configuration says otherwise.
            default = self.config(cwd, "--get", "push.default") or "simple"
            configured = remote and self.config(cwd, "--get-all", f"remote.{remote}.push")
            if configured or default == "matching":
                raise ScanError("the configuration of git decides which refs this push sends")
            revs.append("HEAD")
            names.append(current_branch(cwd))
        texts.append(("the refs that go out", "\n".join(names)))
        if not revs:
            return texts
        if self.commits:
            # A commit of the line that concludes a merge brings these along.
            for head in ("MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD"):
                if self.git_out(cwd, "rev-parse", "--quiet", "--verify", head, may_fail=True):
                    revs.append(head)
        # New is what the remote does not have: not reachable from its branches
        # as this checkout last saw them. Commits merged in from there are old.
        # For a destination that is no known remote, every commit is new.
        seen = ["--not", f"--remotes={remote}"] if remote else []
        count = int(self.git_out(cwd, "rev-list", "--count", *revs, *seen) or 0)
        if count > SCAN_MAX_COMMITS:
            raise ScanError(f"{count} commits would be pushed, too many to read")
        form = ("--format=%x00%h%n%B%x01", "-p", "-U0", "--cc")
        opts = ("--no-color", "--no-ext-diff", "--no-textconv")
        log = self.git_out(cwd, "log", *form, *opts, *revs, *seen)
        for chunk in log.split("\0")[1:]:
            head, _, patch = chunk.partition("\x01")
            commit, _, message = head.partition("\n")
            texts.append((f"commit {commit}", message + "\n" + added_lines(patch)))
        return texts

    def gh_texts(self, words, cwd, raw):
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
            # `gh issue create --template` takes the name of a template, not a file.
            names_only = {"-T", "--template"} if gh_runs(words, "issue") else set()
            file_opts = GH_FILE_OPTS - names_only
            value_of = ""
            for a in args:
                if value_of:
                    (files if value_of in file_opts else inline).append(a)
                    value_of = ""
                elif a in file_opts or a in ("-R", "--repo"):
                    value_of = a
                elif a.startswith("--") and a.split("=", 1)[0] in file_opts:
                    files.append(a.split("=", 1)[1])
                elif a[:2] in file_opts and len(a) > 2:
                    files.append(a[2:])
                else:
                    inline.append(a)
        # Another repository has its own rules. When every repository the
        # command names is written out (no placeholder, no variable) and none
        # is this one, the text does not go here.
        written = [n for n in named if not re.search(r"[{$:]", n)]
        if here and named and len(written) == len(named) and here not in written:
            return []
        for *what, flag in GH_UNREAD:
            if gh_runs(words, *what) and (not flag or flag in args):
                name = " ".join(["gh", *what, flag]).strip()
                raise ScanError(f"`{name}` publishes what the hook does not read")
        self.settled(inline)
        texts = [("the gh command", " ".join(inline))] + self.named_files(cwd, files, raw)
        return self.unseen(words, texts)

    def findings(self, cwd, collect):
        """Findings for the texts `collect()` returns: a list of (reason, escapable)."""
        try:
            with self.time_limit():
                terms = self.terms(cwd)
                if self.adrift:
                    if not terms and not any(self.terms(d) for d in self.adrift):
                        return []
                    raise ScanError(
                        "the directory this command runs in is not known: a `cd` in front of "
                        "it runs under a condition, in a pipe or in the background, or the "
                        "line uses pushd or popd"
                    )
                if not terms:
                    return []
                if self.broken:
                    raise ScanError(f"the check itself failed ({self.broken})")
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

    def each(self, words, cwd, texts_of):
        """Texts of a git command line, for every value of its loop variables."""
        out = []
        for raw in self.variants(words):
            _, args, _, where = git_subcommand(without_redirections(raw), cwd)
            out += texts_of(args, where, raw)
        return out

    def git(self, words, cwd):
        """Findings of a git command line."""
        try:
            return self.git_findings(words, cwd)
        except Exception as exc:  # noqa: BLE001 - see failed()
            return self.failed(cwd, exc, bool({"commit", "push"}.intersection(words)))

    def gh(self, words, cwd):
        """Findings of a gh command line."""
        try:
            return self.gh_findings(words, cwd)
        except Exception as exc:  # noqa: BLE001 - see failed()
            return self.failed(cwd, exc)

    def git_findings(self, words, cwd):
        """Findings of a git command line, a bug of the scan not caught."""
        raw = [self.expand(w) for w in words]
        sub, args, _, where = git_subcommand(without_redirections(raw), cwd)
        found = []
        if sub in ("add", "stage"):
            # Its words are filled in now: behind the `done` of a loop the
            # values of the loop variable are gone.
            try:
                filled = self.variants(words)
            except ScanError as exc:
                filled = exc
            self.added.append((cwd, filled, self.follows))
        elif sub == "commit":
            found = self.findings(where, lambda: self.each(words, cwd, self.commit_texts))
            self.commits.append((where, list(self.seen)))
        elif sub == "push":
            found = self.findings(where, lambda: self.each(words, cwd, self.push_texts))
        if sub and sub != "commit" and not git_only_reads(sub, args):
            self.changed.append(sub)
        return found

    def gh_findings(self, words, cwd):
        """Findings of a gh command line, a bug of the scan not caught."""
        if not gh_sends_text(without_redirections([self.expand(w) for w in words])):
            return []

        def texts():
            out = []
            for raw in self.variants(words):
                out += self.gh_texts(without_redirections(raw), cwd, raw)
            return out

        return self.findings(cwd, texts)


def writes_files(command):
    """True when a command other than git may write a file, its redirections aside."""
    prog = os.path.basename(command[0])
    if prog in ("sed", "awk", "sort"):
        return any(a.startswith(("-i", "--in-place", "-o", "--output")) for a in command[1:])
    if prog == "gh":
        return bool(GH_FILE_WRITERS.intersection(command))
    return prog not in READERS


def redirect_targets(words):
    """(operator, file) of the output redirections among the words of a command."""
    out = []
    for i, w in enumerate(words[:-1]):
        if re.fullmatch(r"[<>&|]+", w) and ">" in w:
            target = words[i + 1]
            if not ("&" in w and (target.isdigit() or target == "-")):
                out.append((w, target))
    return out


def own_heredocs(words):
    """Delimiters of the here-documents among the words of a command."""
    return [words[i + 1].lstrip("-") for i, w in enumerate(words[:-1]) if w == "<<"]


def git_only_reads(sub, args):
    """True for a git command line that leaves refs, index and remotes as they are."""
    if sub in GIT_READS:
        return True
    longs, shorts, positional, _ = option_sets(args)
    if sub == "branch":
        writes = shorts & set("dDmMcCfu") or any(
            abbrev(
                o,
                "--delete",
                "--move",
                "--copy",
                "--force",
                "--set-upstream-to",
                "--unset-upstream",
                "--edit-description",
            )
            for o in longs
        )
        lists = shorts & set("alrv") or longs
        return not writes and (not positional or bool(lists))
    if sub == "tag":
        lists = shorts & set("ln") or any(
            abbrev(o, "--list", "--contains", "--points-at", "--merged") for o in longs
        )
        return not args or (bool(lists) and not shorts & set("dafsmF"))
    if sub == "remote":
        return not positional or positional[0] in ("show", "get-url")
    if sub == "config":
        # `git config <name>` reads, `git config <name> <value>` writes.
        return (
            bool(shorts & set("l"))
            or any(abbrev(o, "--get", "--get-all", "--get-regexp", "--list") for o in longs)
            or positional[:1] in (["get"], ["list"])
            or (len(positional) == 1 and not longs and not shorts)
        )
    if sub in ("stash", "worktree"):
        return positional[:1] in (["list"], ["show"])
    return False


def bindings(commands):
    """How often each variable name is given a value on the line, in any way."""
    count = {}
    looped = {}
    for words in commands:
        names = [f.group(1) for f in map(BINDING.match, words) if f]
        for i, w in enumerate(words):
            # A loop binds the word behind `for`, not the words it runs over.
            if w in ("for", "select"):
                names += words[i + 1 : i + 2]
                if w == "for" and i + 1 < len(words):
                    looped[words[i + 1]] = looped.get(words[i + 1], 0) + 1
            elif w in BINDERS:
                names += [a for a in words[i + 1 :] if NAME.match(a)]
        for name in names:
            count[name] = count.get(name, 0) + 1
    return count, looped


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


def commit_option_values(args, letters, longs):
    """Values `git commit` is given for the short options `letters` and the long ones `longs`.

    A short option may stand in a cluster (`-aF msg.txt`), with its value
    attached or in the next word; a long one may be abbreviated.
    """
    values = []
    skip = False
    for i, a in enumerate(args):
        nxt = args[i + 1] if i + 1 < len(args) else ""
        if skip:
            skip = False
        elif a == "--":
            break
        elif abbrev(a, *longs):
            values.append(a.split("=", 1)[1] if "=" in a else nxt)
            skip = "=" not in a
        elif takes_next_word(a, COMMIT_LONG_VALUE_OPTS):
            skip = True
        elif a.startswith("-") and not a.startswith("--"):
            for pos, letter in enumerate(a[1:], start=1):
                if letter in COMMIT_VALUE_FLAGS:
                    last = pos == len(a) - 1
                    if letter in letters:
                        values.append(nxt if last else a[pos + 1 :])
                    skip = last and letter in COMMIT_NEXT_WORD_FLAGS
                    break
    return values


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
    try:
        return read_command(command, cwd, terms)
    except Unclosed as exc:
        return "deny", REASON_UNREAD.format(what=exc)
    except Unreadable as exc:
        return "deny", REASON_HEREDOC.format(what=exc)


def read_command(command, cwd, terms):
    """check_command() without the answer for a command that cannot be read."""
    del SUBSTITUTIONS[:]
    LIVE_VARIABLES.clear()
    findings = []
    try:
        commands = list(expand_nested(simple_commands(command)))
    except RecursionError:
        return "deny", REASON_HEREDOC.format(what="it is nested too deep")
    try:
        bound = bindings(commands)
    except Exception as exc:  # noqa: BLE001 - see TermScan.failed()
        bound = ({}, {})
        scan = TermScan(command, terms, *bound)
        scan.failed("", exc, publishes=False)
    else:
        scan = TermScan(command, terms, *bound)
    saved = []
    compound = 0
    # For each command the next one that is not the mark of a subshell.
    following = []
    later = None
    for words in reversed(commands):
        following.append(later)
        if words[0] not in "()":
            later = words
    following.reverse()
    for index, words in enumerate(commands):
        scan.follows = getattr(words, "substituted", False)
        if words == ["("]:
            saved.append(cwd)
            scan.enter()
            continue
        if words == [")"]:
            if saved:
                cwd = saved.pop()
            scan.leave()
            continue
        # Inside a loop, a conditional or a function a command runs under a
        # condition, or not once: an assignment there is not followed.
        if words[0] in CLOSERS:
            compound = max(compound - 1, 0)
        later = following[index]
        flat = not compound and not scan.follows and words[0] not in SHELL_KEYWORDS
        plain = flat and not saved
        scan.note(words, plain, getattr(later, "before", "\n"), not saved, flat)
        launches = False
        for w in words:
            if w in OPENERS:
                compound += 1
            elif w not in SHELL_KEYWORDS:
                break
        for w in candidates(words):
            prog = os.path.basename(w[0])
            launches = launches or bool(nested_commands(w))
            if prog == "cd":
                # Later commands of the line run there (`cd other && git push`).
                cwd = scan.moved(cwd, w)
            elif prog in ("pushd", "popd"):
                scan.lost(cwd)
            elif prog == "ctest" and not any(a.split("=", 1)[0] in CTEST_READ_ONLY for a in w[1:]):
                findings.append((REASON_CTEST, True))
            elif prog == "git":
                findings.extend(check_git(w, cwd))
                findings.extend(scan.git(w, cwd))
            elif prog == "gh":
                findings.extend(check_gh(w))
                findings.extend(scan.gh(w, cwd))
        if not launches:
            # What `sh -c` and xargs run is in the list as commands of its own.
            scan.remember(cwd, words)
    if not findings:
        return None
    reason = " ".join(dict.fromkeys(r for r, _ in findings))
    if not all(escapable for _, escapable in findings):
        return "deny", reason
    if ASK_MARKER in command:
        return "ask", reason
    return "deny", reason + ESCAPE_HINT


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
    # the delimiter is the word as the shell reads it, quotes and escapes removed
    ('cat <<"E\\$OF"\nx\nE$OF\ngit reset --hard', "deny"),
    ('cat <<"E\\"OF"\nx\nE"OF\ngit reset --hard', "deny"),
    ("cat <<'E'\"O\"F\nx\nEOF\ngit reset --hard", "deny"),
    ('cat <<"E\\$OF"\ngit reset --hard\nE$OF', None),
    # ... over a backslash at the line end too
    ("cat <<\\\nEOF\nx\nEOF\ngit reset --hard", "deny"),
    ("cat <<E\\\nOF\nx\nEOF\ngit reset --hard", "deny"),
    ("cat <<\\\nEOF\ngit reset --hard\nEOF", None),
    ("cat <<'EOF'\nx \\\nEOF\ngit reset --hard", "deny"),
    ("cat <<EOF\na \\\nb\nEOF\ngit status", None),
    # `<<` inside a parameter expansion or the old arithmetic starts none
    ("echo ${v:-a <<EOF}\ngit reset --hard", "deny"),
    ("echo ${v:-a <<EOF\n}\ngit reset --hard", "deny"),
    ('echo ${v:-"<<EOF"}\ngit reset --hard\nEOF', "deny"),
    ('echo "${v:-a <<EOF}"\ngit reset --hard\nEOF', "deny"),
    (
        "gh pr create ${m:+--milestone \"$m\"} -F - <<'EOF'\nuse git reset --hard with care\nEOF",
        None,
    ),
    ('echo "${v:-a}" <<EOF\ngit reset --hard\nEOF', None),
    # what the hook cannot place is not taken out on a guess: the command stops,
    # with or without the marker, whatever else it holds
    ("cat <<EOF\ngit reset --hard", "deny"),
    ("cat <<EOF\nx", "deny"),
    ("sh -c 'cat <<EOF\nx'", "deny"),
    ("cat <<$'EOF'\nx\nEOF\ngit reset --hard", "deny"),
    ('cat <<$"EOF"\nx\nEOF\ngit status', "deny"),
    ("cat <<$EOF\nx\n$EOF\ngit status", "deny"),
    ("cat <<`echo EOF`\nx\nEOF\ngit status", "deny"),
    ("cat <<''\nx\n\ngit status", "deny"),
    ("cat <<EOF\nx\nE\\\nOF\ngit reset --hard", "deny"),
    ("cat <<EOF\nEOF\\\n\ngit status", "deny"),
    ('echo "${v:-"<<EOF"}"\ngit reset --hard\nEOF', "deny"),
    ("echo $[1<<2]\ngit reset --hard\n2]", "deny"),
    ("cat <<EOF\n$(echo a\nEOF", "deny"),
    ("cat <<EOF\n`echo a\nEOF", "deny"),
    ("cat <<EOF\n$(cat <<X\n)\nX\ngit reset --hard\n)\nEOF", "deny"),
    ("MRTK_GUARD_ASK=1 cat <<$'EOF'\nx\nEOF", "deny"),
    ("echo `cat <<EOF\n\\$(git reset --hard)\nEOF\n`", "deny"),
    ("echo `cat <<'EOF'\nx\nEOF\n`; git status", "deny"),
    ("echo $(cat <<EOF\n\\$(git reset --hard)\nEOF\n)", None),
    # a command substitution in a body ends where the shell ends it: not at a `)`
    # in a comment, in quotes, in `${...}` or behind a pattern of `case`
    ("cat <<EOF\n$(echo ok # )\ngit reset --hard\n)\nEOF", "deny"),
    ("cat <<EOF\n$(case x in x) git reset --hard;; esac)\nEOF", "deny"),
    ("cat <<EOF\n$(case x in y) echo;; (x) git reset --hard;; esac)\nEOF", "deny"),
    ('cat <<EOF\n$(echo "a)"; git reset --hard)\nEOF', "deny"),
    ("cat <<EOF\n$(echo ${v:-)}; git reset --hard)\nEOF", "deny"),
    ("cat <<EOF\n$\\\n(git reset --hard)\nEOF", "deny"),
    ("cat <<EOF\n$((echo a); (git reset --hard))\nEOF", "deny"),
    ('x="$(echo ok # )\ngit reset --hard\n)"', "deny"),
    ('x="$(case x in x) git reset --hard;; esac)"', "deny"),
    ("cat <<EOF\n$(echo case; echo esac) at $(git rev-parse HEAD)\nEOF", None),
    ("cat <<EOF\n$(echo a # b)\necho c)\nEOF", None),
    ("cat <<EOF\n$((1 << 2))\nEOF\ngit status", None),
    # a here-document inside a command substitution: its body is read once
    ('x="$(cat <<EOF\n$(git reset --hard)\nEOF\n)"', "deny"),
    ('echo "$(cat <<EOF\n`git reset --hard`\nEOF\n)"', "deny"),
    ("x=\"$(cat <<'EOF'\n$(git reset --hard)\nEOF\n)\"", None),
    ("gh pr comment 1 --body \"$(cat <<'EOF'\nuse git reset --hard with care\nEOF\n)\"", None),
    ('x="$(cat <<EOF\nrev $(git rev-parse HEAD)\nEOF\n)"; git status', None),
    # a backslash in front of a backquote nests a command, in a body and outside
    ("cat <<EOF\n`echo \\`git reset --hard\\``\nEOF", "deny"),
    ('echo "`echo \\`git reset --hard\\``"', "deny"),
    ("echo `echo \\`git reset --hard\\``", "deny"),
    ("cat <<EOF\n\\`git reset --hard\\`\nEOF", None),
    ("echo `git rev-parse HEAD`; git status", None),
    ("echo `echo a # c`; git reset --hard", "deny"),
    # where a `$(...)`, a `${...}` or a quote in double quotes ends: an end
    # that is not there, or that shells place differently, stops the command
    ('echo "$(git status "${v:+"x"}")"; git reset --hard', "deny"),
    ('echo "$(git status ${v:+"x"})"; git reset --hard', "deny"),
    ('x="$(git status "${v:-\\"}")"; git reset --hard', "deny"),
    ('git status "$(git status ${v:-(})"; git reset --hard', "deny"),
    ('git status "${w:-$(git status ${v:+"x"})}"; git reset --hard', "deny"),
    ('git status "`git status \\"${v:-\'$(git reset --hard)\'}\\"`"', "deny"),
    ('git status "$(git status "${v:+"x"}")"', "deny"),
    ('echo "$(', "deny"),
    ('echo "`', "deny"),
    ('echo "$(echo "a)"', "deny"),
    ('echo "$(git status ${m:+--short "$m"})"; git status', None),
    ('echo "$(git log -1 --format="%s (%h)" ${n:+-n "$n"})"', None),
    ('echo "$(echo "${v:-x}" \'a)b\' "c)d")"; git status', None),
    ('x="${v:+"a b"}"; git status', None),
    ('echo "$(echo "${v:-x}")"; git reset --hard', "deny"),
    # a body of continued lines is read once, however long it is
    ("cat <<EOF\nxE\\\nOF\nEOF\ngit reset --hard", "deny"),
    ("cat <<EOF\nxE\\\nOF\nEOF\ngit status", None),
    ("cat <<-EOF\n\t\\\n\tEOF\ngit status", "deny"),
    ("cat <<EOF\n" + "a\\\n" * 20000 + "x\nEOF\ngit status", None),
    ("cat <<EOF\n" + "a\\\n" * 20000 + "x\nEOF\ngit reset --hard", "deny"),
    # reading that grows with the square of the input is cut off as unreadable
    ("echo a \\\n" * 8000 + "b <<EOF\nx\nEOF", "deny"),
    ("echo a \\\n" * 300 + "b <<EOF\nx\nEOF", None),
    ("echo a \\\n" * 8000 + "b", None),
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
            "may change the file made.txt",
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
        # to a place that is not a remote of the checkout, every commit is new
        expect("deny", f"git push {tmp}/remote.git b-clean", main, "commit ")
        expect(None, "git push https://github.com/o/r.git b-clean", main)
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
        # a loop over words of the line: the command is read once for every value
        loop = "for f in zebrafinch/clean body; do gh pr comment 1 -F $f.md; done"
        expect("deny", loop, main, "file body.md")
        expect("ask", "MRTK_GUARD_ASK=1 " + loop, main)
        expect(None, "for f in clean; do gh pr comment 1 -F $f.txt; done", main)
        expect(None, "for n in 11 12; do gh issue edit $n --milestone v1; done", main)
        titled = 'for n in 11 12; do gh issue edit $n --title "as decided in Q-$n"; done'
        expect("deny", titled, main, "'Q-11'")
        expect("deny", "for f in *.md; do gh pr comment 1 -F $f; done", main, "cannot resolve")
        listed_by = "for f in $(ls *.md); do gh pr comment 1 -F $f; done"
        expect("deny", listed_by, main, "cannot resolve")
        expect("deny", "(for f in clean; do :; done); gh pr comment 1 -F $f.txt", main)
        twice = "for n in 1 2; do gh issue edit $n --milestone v1; done; "
        expect(None, twice + "for n in 3; do gh issue edit $n --milestone v2; done", main)
        expect(
            "deny", twice + 'for n in 12; do gh issue edit 3 --title "Q-$n"; done', main, "'Q-12'"
        )
        unread_loop = twice + "for n in $(seq 3); do gh issue edit $n --milestone v2; done"
        expect("deny", unread_loop, main, "is not on the command line")
        # the values of a loop end at its `done`, and no values is not "nothing found"
        after = 'gh pr comment 1 --body "about zebrafinch $n"'
        expect("deny", "for n in; do :; done; " + after, main, "is not on the command line")
        expect("deny", "for n in 1 2; do :; done; " + after, main, "is not on the command line")
        expect("deny", "for n in; do " + after + "; done", main, "has no values")
        late = "for f in clean; do :; done; gh pr comment 1 -F $f.txt"
        expect("deny", late, main, "cannot resolve")
        many = " ".join(str(n) for n in range(SCAN_MAX_RUNS + 1))
        expect("deny", f"for n in {many}; do gh issue edit $n --body ok; done", main, "times")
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
        doc = 'gh api repos/o/r/issues/1/comments --input - <<\'EOF\'\n{"body": "about %s"}\nEOF'
        expect("deny", doc % "zebrafinch", main, "here-document")
        expect(None, doc % "the parser", main)
        expect("deny", "cat body.md | gh api repos/o/r/issues/1/comments --input -", main)
        expect("deny", "gh api repos/o/r/issues/1/comments -F body=@- <<< 'about zebrafinch'", main)
        expect(None, "gh api repos/o/r/issues/1/comments -F body=@- <<< 'about the parser'", main)
        expect("deny", "gh api graphql -F query=@body.md -f id=I_1", main, "file body.md")
        expect("deny", "gh api graphql -F query=@missing.graphql", main, "missing.graphql")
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
        # --- the hook lets a command pass only when it has read all that goes out ---
        # a file too large to read whole
        write(main, "big.md", "plain\n" * 200_000 + "zebrafinch\n")
        expect("deny", "gh pr comment 1 -F big.md", main, "is larger than")
        expect("deny", "git commit -F big.md", main, "is larger than")
        expect("deny", "git add big.md && git commit -m ok", main, "is larger than")
        os.remove(os.path.join(main, "big.md"))
        # staged, and no longer in the working tree
        write(main, "a.txt", "plain\nzebrafinch\n")
        git(main, "add", "a.txt")
        write(main, "a.txt", "plain\n")
        expect("deny", "git commit -m ok", main, "the staged changes")
        git(main, "reset", "-q")
        # files that `git add` brings in: ignored ones, a list in a file, a link
        write(main, ".claude/note.txt", "zebrafinch\n")
        forced = "git add -f .claude/note.txt && git commit -m ok"
        expect("deny", forced, main, "new file .claude/note.txt")
        expect("deny", "git stage --force .claude/note.txt; git commit -m ok", main)
        expect(None, "git add .claude/note.txt && git commit -m ok", main)
        os.remove(os.path.join(main, ".claude/note.txt"))
        listed_paths = "git add --pathspec-from-file=paths.txt && git commit -m ok"
        expect("deny", listed_paths, main, "adds files the hook cannot list")
        expect("deny", "git add -p && git commit -m ok", main, "cannot list")
        os.symlink("zebrafinch", os.path.join(main, "link"))
        expect("deny", "git add link && git commit -m ok", main, "new file link")
        os.remove(os.path.join(main, "link"))
        # a message taken from another commit
        expect("deny", "git commit -C b-message", main, "the message of b-message")
        expect("deny", "git commit --fixup=amend:b-message", main, "the message of b-message")
        expect("deny", "git commit --reuse-message nosuchcommit", main, "not there to read")
        expect(None, "git commit -C HEAD", main)
        # a here-document that has nothing to do with the text does not stand for it
        doc = "cat > other.txt <<'EOF'\nabout the parser\nEOF\n"
        unread = 'gh pr comment 1 --body "$(cat body.md)"'
        expect("deny", doc + unread, main, "command substitution")
        expect("deny", doc + "echo x | gh pr comment 1 -F -", main, "standard input is not there")
        expect("deny", doc + "gh pr comment 1 -F missing.md", main, "is not there to read")
        expect("deny", "gh pr comment 1 -F - <<< 'about zebrafinch'", main, "a here-string")
        expect(None, "gh pr comment 1 -F - <<< 'about the parser'", main)
        expect("deny", "cat <<'EOF' | gh pr comment 1 -F -\nabout zebrafinch\nEOF", main)
        expect(None, "cat <<'EOF' | gh pr comment 1 -F -\nabout the parser\nEOF", main)
        # with an unquoted delimiter the shell fills the here-document in
        expanded = "gh pr comment 1 -F - <<EOF\nabout $(cat body.md)\nEOF"
        expect("deny", expanded, main, "unquoted delimiter")
        expect("deny", "gh pr comment 1 -F - <<EOF\nabout $NOTES\nEOF", main, "unquoted delimiter")
        expect(
            "deny", "T=zebrafinch; gh pr comment 1 -F - <<EOF\nabout $T\nEOF", main, "'zebrafinch'"
        )
        expect(None, "N=3; gh pr comment 1 -F - <<EOF\nfixes $N cases, costs \\$5\nEOF", main)
        # a backslash at a line end joins two lines of the body: the shell sends one word
        expect("deny", "gh pr comment 1 -F - <<EOF\nabout zebra\\\nfinch\nEOF", main, "zebrafinch")
        expect("deny", "gh pr comment 1 -F - <<\\\nEOF\nzebra\\\nfinch\nEOF", main, "zebrafinch")
        expect(
            "deny", 'git commit -m "$(cat <<EOF\nzebra\\\n\\\nfinch\nEOF\n)"', main, "zebrafinch"
        )
        expect("deny", "F=finch; gh pr comment 1 -F - <<EOF\nzebra\\\n$F\nEOF", main, "zebrafinch")
        expect("deny", "cat > new.txt <<EOF\nzebra\\\nfinch\nEOF\ngh pr comment 1 -F new.txt", main)
        # behind a quoted delimiter bash 3.2 joins them inside "$(...)": searched both ways
        expect(
            "deny", "git commit -m \"$(cat <<'EOF'\nzebra\\\nfinch\nEOF\n)\"", main, "zebrafinch"
        )
        # an escaped backslash joins nothing
        expect(None, "gh pr comment 1 -F - <<EOF\nzebra\\\\\nfinch\nEOF", main)
        expect(None, "gh pr comment 1 -F - <<EOF\nthe parser \\\nis fixed\nEOF", main)
        # a file that another command of the line writes is not the file on the disk
        post = "gh pr comment 1 -F clean.txt"
        expect("deny", "python3 edit.py clean.txt; " + post, main, "may change the file clean.txt")
        expect("deny", "echo more >> clean.txt; " + post, main, "may change the file")
        expect("deny", "sed -i '' s/a/b/ clean.txt && " + post, main, "may change the file")
        script = "python3 - <<'EOF'\nopen('clean.txt', 'w').write(text)\nEOF\n"
        expect("deny", script + post, main, "may change the file")
        expect(None, "cat clean.txt; wc -l clean.txt; " + post, main)
        rewritten = "cat > clean.txt <<'EOF'\nabout zebrafinch\nEOF\n" + post
        expect("deny", rewritten, main, "the here-document that writes clean.txt")
        expect(None, "cat > clean.txt <<'EOF'\nabout the parser\nEOF\n" + post, main)
        # a writer that may be skipped leaves the file as it is on the disk
        over = "cat > body.md <<'EOF'\nabout the parser\nEOF\n"
        send = "gh pr comment 1 -F body.md"
        expect(None, over + send, main)
        expect("deny", "false && " + over + send, main, "file body.md")
        expect("deny", "true || " + over + send, main, "file body.md")
        expect("deny", "if false; then " + over + "fi\n" + send, main, "file body.md")
        expect("deny", "for n in; do " + over + "done\n" + send, main, "file body.md")
        expect("deny", "f() { " + over + "}\n" + send, main, "file body.md")
        expect("deny", "(" + over + ")\n" + send, main, "file body.md")
        behind = "cat > body.md <<'EOF' &\nabout the parser\nEOF\n"
        expect("deny", behind + send, main, "file body.md")
        chained = "test -d . && cat > body.md <<'EOF' && " + send + "\nabout the parser\nEOF"
        expect(None, chained, main)
        expect(None, "false && cat > clean.txt <<'EOF'\nabout the parser\nEOF\n" + post, main)
        skipped = "false && cat > clean.txt <<'EOF'\nabout zebrafinch\nEOF\n" + post
        expect("deny", skipped, main, "the here-document that writes clean.txt")
        expect(None, "false && cat > new.txt <<'EOF'\nabout the parser\nEOF\n" + post, main)
        # a file of the same name in another directory is another file
        write(main, "sub/body.md", "plain\n")
        elsewhere = "cd sub && " + over + "cd .. && " + send
        expect("deny", elsewhere, main, "may change the file body.md")
        # a `cd` that may not run leaves the directory of what follows unknown
        expect(None, "cd sub && " + send, main)
        expect(None, "test -d sub && cd sub && " + send, main)
        expect(None, "(cd sub && " + send + ")", main)
        expect("deny", "false && cd sub; " + send, main, "is not known")
        expect("deny", "false && cd sub\n" + send, main, "is not known")
        expect("deny", "true || cd sub; " + send, main, "is not known")
        expect("deny", "if false; then cd sub; fi; " + send, main, "is not known")
        expect("deny", "cd sub & " + send, main, "is not known")
        expect("deny", "cd sub | cat; " + send, main, "is not known")
        expect("deny", "pushd sub; " + send, main, "is not known")
        expect("deny", "(false && cd sub; " + send + ")", main, "is not known")
        expect("deny", "(false && cd sub); " + send, main, "file body.md")
        expect("deny", "(cd sub); " + send, main, "file body.md")
        expect("deny", 'echo "$(cd sub && ls)"; ' + send, main, "file body.md")
        expect(None, "false && cd sub; git status; gh pr view 1", main)
        said = "gh pr comment 1 --body 'about zebrafinch'"
        expect(None, f"false && cd {other}; " + said, other)
        os.remove(os.path.join(main, "sub", "body.md"))
        os.rmdir(os.path.join(main, "sub"))
        expect(None, "sh -c 'gh pr comment 1 -F clean.txt'", main)
        expect("deny", "sh -c 'gh pr comment 1 -F body.md'", main, "file body.md")
        # a variable is followed only when one plain assignment gives its value
        named = "gh pr comment 1 -F $S"
        expect("deny", "S=body.md; (S=clean.txt); " + named, main, "cannot resolve")
        expect(
            "deny", "S=clean.txt; for S in body.md; do :; done; " + named, main, "cannot resolve"
        )
        expect("deny", "S=clean.txt; read S < name.txt; " + named, main, "cannot resolve")
        expect("deny", "false && S=clean.txt; " + named, main, "cannot resolve")
        expect("deny", "false &&\nS=clean.txt\n" + named, main, "cannot resolve")
        expect("deny", "S=clean.txt &\n" + named, main, "cannot resolve")
        expect(None, f"cd {main} && S=clean.txt\n" + named, tmp)
        expect("deny", f"cd {main} && S=body.md\n" + named, tmp, "file body.md")
        expect("deny", f"cd {main} && test -f x && S=clean.txt\n" + named, tmp, "cannot resolve")
        expect("deny", "S=clean.txt | cat; " + named, main, "cannot resolve")
        expect("deny", "if true; then S=clean.txt; fi; " + named, main, "cannot resolve")
        expect("deny", "S=clean.txt " + named, main, "cannot resolve")
        expect(None, "S=clean.txt; " + named, main)
        expect("deny", 'gh pr comment 1 --body "$NOTES"', main, "is not on the command line")
        expect("deny", 'git commit -m "fix $ISSUE"', main, "is not on the command line")
        expect(None, "gh pr comment 1 --body 'costs $5, see $NOTES'", main)
        # a push: the destination, the refs and the tags as git will resolve them
        expect("deny", "git push https://example.invalid/x/y.git develop", main, "commit ")
        git(main, "remote", "add", "fork", "https://example.invalid/x/fork.git")
        expect("deny", "git push fork develop", main, "commit ")
        expect("deny", "git push origin 'refs/heads/b-m*:refs/heads/b-m*'", main, "commit ")
        expect("deny", "git push origin 'b-*'", main, "the hook cannot list")
        expect("deny", "git push origin nosuchbranch", main, "is not there to read")
        expect(None, "git push origin :b-old", main)
        expect(None, "git push -d origin b-old", main)
        git(main, "config", "remote.origin.push", "refs/heads/b-message")
        expect("deny", "git push", main, "configuration of git")
        expect("deny", "git push origin", main, "configuration of git")
        expect(None, "git push origin b-clean", main)
        git(main, "config", "--unset", "remote.origin.push")
        git(main, "config", "push.default", "matching")
        expect("deny", "git push", main, "configuration of git")
        git(main, "config", "--unset", "push.default")
        git(main, "config", "branch.b-clean.pushRemote", "fork")
        expect("deny", "git push", main, "commit ")
        git(main, "config", "--unset", "branch.b-clean.pushRemote")
        git(main, "tag", "zebrafinch-1", "b-clean")
        expect("deny", "git push --tags origin", main, "the tags")
        git(main, "tag", "-d", "zebrafinch-1")
        git(main, "tag", "-a", "-m", "about zebrafinch", "v9", "b-clean")
        expect("deny", "git push origin v9", main, "the tag v9")
        expect("deny", "git push origin tag v9", main, "the tag ")
        expect("deny", "git push --tags", main, "the tags")
        expect("deny", "git push --follow-tags origin b-clean", main, "the tags")
        git(main, "tag", "-d", "v9")
        git(main, "tag", "-a", "-m", "first release", "v10", "b-clean")
        expect(None, "git push origin v10", main)
        expect(None, "git push --tags origin", main)
        git(main, "checkout", "-q", "zebrafinch-b")
        expect("deny", "git push origin HEAD", main, "the refs that go out")
        git(main, "checkout", "-q", "b-clean")
        # a commit and a push on one line: the commit is read where it is made
        expect(None, "git add e.txt && git commit -m ok && git push origin b-clean", main)
        both = "git commit -m 'about zebrafinch' && git push origin b-clean"
        expect("deny", both, main, "the commit command")
        edited = "python3 edit.py && git commit -am ok && git push origin b-clean"
        expect("deny", edited, main, "may change the files it takes")
        expect("deny", "echo x > e.txt; git commit -am ok; git push", main, "may change the files")
        expect(None, "python3 edit.py && git commit -am ok", main)
        message = f"cat > {tmp}/m.txt <<'EOF'\nfix the parser\nEOF\n"
        expect(None, message + f"git commit -F {tmp}/m.txt && git push origin b-clean", main)
        inside = "cat > note.txt <<'EOF'\nzebrafinch\nEOF\ngit add note.txt && git commit -m ok"
        expect("deny", inside + " && git push origin b-clean", main, "may change the files")
        expect(None, "git config user.name; git commit -m ok; git push origin b-clean", main)
        expect("deny", "git config user.name t; git push origin b-clean", main, "of its own")
        # what the body of a here-document runs stands in front of the lines behind it
        moved = "cat <<EOF\n$(git checkout b-message)\nEOF\ngit push origin b-clean"
        expect("deny", moved, main, "`git checkout` earlier on the line")
        expect(None, "cat <<EOF\n$(git rev-parse HEAD)\nEOF\ngit push origin b-clean", main)
        expect(None, "git commit -m ok\n(cd zebrafinch && ls)", main)
        expect(None, "git commit -m ok && python3 report.py && git push origin b-clean", main)
        write(main, "new.txt", "zebrafinch\n")
        expect("deny", "for f in new; do git add $f.txt; done; git commit -m ok", main, "new file")
        expect("deny", "git add $(ls new*) && git commit -m ok", main, "command substitution")
        os.remove(os.path.join(main, "new.txt"))
        git(main, "merge", "-q", "--no-commit", "--no-ff", "b-message")
        expect("deny", "git commit --no-edit && git push origin b-clean", main, "commit ")
        git(main, "merge", "--abort")
        git(main, "branch", "zebrafinch-c", "b-message")
        git(main, "merge", "-q", "--no-commit", "--no-ff", "zebrafinch-c")
        expect("deny", "git commit --no-edit", main, "the prepared message MERGE_MSG")
        git(main, "merge", "--abort")
        expect("deny", "git checkout b-message; git push", main, "a command of its own")
        expect(None, "git checkout b-message; git push origin --delete b-old", main)
        expect(None, "git status && git add e.txt && git push origin b-clean", main)
        expect("deny", "git push --mirror origin", main, "commit ")
        submodules = "git push --recurse-submodules=on-demand origin b-clean"
        expect("deny", submodules, main, "what it takes along")
        # gh commands that publish a file the hook does not read
        expect("deny", "gh gist create clean.txt", main, "publishes what the hook does not read")
        expect("deny", "gh pr create --title T --template body.md", main, "file body.md")
        expect(None, "gh issue create --title T --body ok --template 'Bug report'", main)
        expect("deny", "gh release create v1 --notes-from-tag", main, "does not read")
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
        # one search that does not come back ends with the scan's time
        write(main, listed, "(a+)+$\n")
        globals()["SCAN_SECONDS"] = 0.5
        slow = f"gh pr comment 1 --body '{'a' * 28}b'"
        expect("deny", slow, main, "took too long")
        # the time is that of the line, not of each of its commands
        started = time.monotonic()
        expect("deny", f"{slow}; {slow}; for n in 1 2 3; do {slow}; done", main, "took too long")
        results.append(time.monotonic() - started < 3)
        print(f"{'ok  ' if results[-1] else 'FAIL'} one time limit for the whole line  [terms]")
        globals().update(limits)
        # a bug in the scan stays in the scan: the other rules answer, and
        # with a list in reach the command that publishes is stopped
        write(main, listed, "zebrafinch\n")
        failed = "the check itself failed (KeyError)"

        def bug(*_args, **_kwargs):
            raise KeyError("a bug")

        for owner, name in (
            (TermScan, "commit_texts"),
            (TermScan, "track"),
            (TermScan, "expand"),
            (TermScan, "terms"),
            (None, "bindings"),
        ):
            kept = getattr(owner, name) if owner else globals()[name]
            if owner:
                setattr(owner, name, bug)
            else:
                globals()[name] = bug
            try:
                expect("deny", "git commit -m ok", main, failed)
                expect("ask", "MRTK_GUARD_ASK=1 git commit -m ok", main)
                expect("deny", "git stash drop; git commit -m ok", main, "uncommitted")
                expect("deny", "S=x; git stash drop", main, "uncommitted")
                # without a way to tell whether a list is there, a commit is stopped
                expect("deny" if name == "terms" else None, "git commit -m ok", other)
                if name != "commit_texts":
                    expect("deny", "gh pr comment 1 --body ok", main, failed)
                    expect("deny", "git push origin b-clean", main, failed)
                if name != "expand":
                    expect(None, "git status", main)
                    expect(None, "gh pr view 1", main)
            finally:
                if owner:
                    setattr(owner, name, kept)
                else:
                    globals()[name] = kept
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
    # The rows are decided as on a feature branch: a bare `git push` is refused
    # on main only, and the checkout this runs in may be main (CI on a push).
    global current_branch
    branch_of_checkout = current_branch
    current_branch = lambda cwd: "feat/selftest"  # noqa: E731
    for command, expected in SELFTEST:
        got = check_command(command, terms=())
        decision = got[0] if got else None
        ok = decision == expected
        failed += not ok
        shown = repr(command)
        shown = shown if len(shown) < 300 else shown[:300] + f"... ({len(command)} characters)"
        print(f"{'ok  ' if ok else 'FAIL'} {str(decision):5} (want {str(expected):5})  {shown}")
    current_branch = lambda cwd: "main"  # noqa: E731
    on_main = (("git push", "deny"), ("git push \\", "deny"), ("git push origin HEAD", "deny"))
    for command, expected in on_main:
        got = check_command(command, terms=())
        decision = got[0] if got else None
        ok = decision == expected
        failed += not ok
        shown = f"{command!r} on main"
        print(f"{'ok  ' if ok else 'FAIL'} {str(decision):5} (want {str(expected):5})  {shown}")
    current_branch = branch_of_checkout

    def endless():
        # As a reading that does not end, inside a handler for bugs of the hook.
        try:
            while True:
                pass
        except Exception:  # noqa: BLE001
            return None

    def after_scan():
        # The scan borrows the timer; behind it the hook's limit must still hold.
        try:
            with TermScan("true", ()).time_limit():
                pass
        except ScanError:
            pass
        return endless()

    scan_git = TermScan.git
    TermScan.git = lambda self, words, cwd: self.failed(cwd, Unreadable("a made-up part"))
    inside = check_command("git status", terms=())
    TermScan.git = scan_git
    checks = [
        ("the time limit refuses a reading that does not end", limited(0.05, endless), "deny"),
        ("the time limit leaves a reading that ends alone", limited(5, lambda: None), None),
        ("the time limit holds behind a term scan", limited(1.2, after_scan), "deny"),
    ]
    for what, got, expected in checks if hasattr(signal, "setitimer") else []:
        ok = (got[0] if got else None) == expected and (not got or got[1] == REASON_SLOW)
        failed += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {what}")
    ok = inside == ("deny", REASON_HEREDOC.format(what="a made-up part"))
    failed += not ok
    print(f"{'ok  ' if ok else 'FAIL'} a part the term scan cannot place refuses the command")
    rows, bad = selftest_terms()
    total = len(SELFTEST) + len(on_main) + rows
    failed += bad
    print(f"{total - failed}/{total} passed")
    return 1 if failed else 0


def out_of_time(_signum, _frame):
    """Signal handler: the time of the hook is up."""
    raise OutOfTime


def limited(seconds, work):
    """What `work()` returns, or the refusal when it takes longer than `seconds`.

    The harness waits ten seconds for the hook and lets the command pass
    when no answer has come: a command that takes the hook that long to
    read is refused before that. The scan of item 9 uses the same timer for
    its own, earlier limit and hands it back (TermScan.time_limit()).
    """
    timed = hasattr(signal, "setitimer")
    try:
        if timed:
            HOOK_DEADLINE[:] = [time.monotonic() + seconds]
            signal.signal(signal.SIGALRM, out_of_time)
            signal.setitimer(signal.ITIMER_REAL, seconds)
        try:
            return work()
        finally:
            if timed:
                signal.setitimer(signal.ITIMER_REAL, 0)
                del HOOK_DEADLINE[:]
    except OutOfTime:
        return "deny", REASON_SLOW


def decide():
    """The decision for the event on stdin; None lets the command pass."""
    try:
        event = json.load(sys.stdin)
        if event.get("tool_name") != "Bash":
            return None
        command = (event.get("tool_input") or {}).get("command") or ""
        return check_command(command, event.get("cwd") or "")
    except Exception:  # noqa: BLE001 - never block the shell on a bug in the guard
        return None


def main():
    """Hook entry point: read the event on stdin, print a decision if any."""
    if len(sys.argv) > 1 and sys.argv[1] == "--selftest":
        return selftest()
    result = limited(HOOK_SECONDS, decide)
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
