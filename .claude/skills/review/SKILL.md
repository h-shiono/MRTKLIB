---
name: review
description: "Review the staged diff before a commit, or a given range. Runs the algorithm-safety agent, then the checks that are not about math (docstrings, debug output, build flags, commit message, unrelated files). Use when the user asks for a review of what is about to be committed."
argument-hint: "[git range or path; default: the staged diff]"
---

Decide first which diff is under review, and say it in the report:

- the range or path in `$ARGUMENTS`, when one is given (for a whole branch: `origin/develop...HEAD`);
- otherwise the staged diff (`git diff --cached`);
- when nothing is staged, the working-tree diff (`git diff`), and say that nothing was staged.

If that diff is empty, stop: there is nothing to review, and an empty diff must not be reported as safe. Every step below is about this one diff.

## 1. Algorithm safety

If the diff touches code (anything under `src/`, `include/`, `apps/`, or a tolerance in `CMakeLists.txt` or `tests/`), run the `algorithm-safety` agent on that same diff and carry its verdict and findings into the report unchanged. Give the agent the exact command that produces the diff (`git diff --cached`, `git diff`, or `git diff <range>`); its default is the staged diff, which is the wrong one in the other two cases. Do not repeat its checks here. A diff of documentation only skips this step: say that it was skipped and why.

## 2. Checks that are not about math

Each one exists because it has cost a review round before.

- **Docstrings.** A new or changed public function (declared under `include/mrtklib/`) has a Doxygen comment that matches what the function now does (`CLAUDE.md` section 5).
- **Leftover debug output.** `fprintf(stderr, ...)` or `printf` added for debugging. `trace()` is compiled out unless `-DTRACE` is set (pitfalls P-03), so debugging in this codebase is done with `fprintf`, and it gets left behind.
- **New targets.** A new executable or test target that uses C99 or later syntax without `-std=c11` on the target: the global `-ansi` flag makes it C90 (pitfalls P-01).
- **Tests that test.** A new test calls the implementation. A test that re-implements the rule in the test file passes whatever the library does.
- **Test data.** No file of 1 MB or more is added; large data is a release asset of `h-shiono/mrtklib-data` (`CLAUDE.md` section 3).
- **Formatters.** The pinned versions pass on the changed files: clang-format 21.1.6, taplo 0.10.0, ruff 0.15.2. A formatter from PATH with another version does not count (`scripts/tools/setup_worktree.sh --check` shows what is installed).
- **One concern per commit.** No unrelated file, no modernisation of legacy C mixed into an algorithm change, no generated or scratch file.
- **CHANGELOG.** A user-visible change has an entry under `[Unreleased]`.
- **Commit message**, if one is drafted: Conventional Commits, a blank line after the subject (`CLAUDE.md` section 8).
- **Destructive commands** in a script or hook that the diff adds: `push --force`, `reset --hard`, branch or worktree deletion, history rewrite.

Quote the rule in a few words when flagging; do not cite it by a list position, which shifts when the rule list changes.

## Report

```
REVIEW: <SAFE TO COMMIT | REVIEW NEEDED | DO NOT COMMIT>
Diff: <staged | working tree (nothing staged) | range>, <N files, +A -D>, algorithm-safety: <verdict | skipped (docs only)>

Blocking:
- <file>:<line> <what> (<rule in a few words>)

To look at:
- <file>:<line> <what> (<rule in a few words>)

Not checked: <anything that could not be checked, or "nothing">
```

`DO NOT COMMIT` when the agent says `UNSAFE` or a hard rule of `CLAUDE.md` section 3 is broken; `REVIEW NEEDED` for anything else found. Empty sections are left out. Do not fix anything unless the user asks.
