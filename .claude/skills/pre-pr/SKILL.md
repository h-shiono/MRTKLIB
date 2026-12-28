---
name: pre-pr
description: "Self-review of a branch before a pull request is opened: the checks that reviewers have had to ask for afterwards. Use when the work on a branch is finished and before /pr-open."
---

Review the branch against its base (`git diff origin/develop...HEAD`) before a pull request is opened. Every item below is something a reviewer found after the fact at least once. The aim is that the review finds nothing of this kind.

Run each check; do not answer from memory of what was done earlier in the session. Where a check does not apply, say why in the table.

## Checks

0. **Everything is committed.** `git status --short` shows no modified, staged or untracked file that belongs to the work. A pull request carries commits: what is not committed is not in it, and the checks below, the test run and the final `/review` of the range do not see it either. If something is uncommitted, the result is `NOT READY`; list the files. Go on with the other checks on the committed state, and say that they do not cover those files.
1. **Read the whole issue.** `gh issue view <N> --comments` for every issue the branch refers to. Decisions and changed requirements are in the comments more often than in the body. State what the issue asks for and whether the branch does all of it.
2. **The new test tests the library.** Each new test calls the implementation. A test that re-implements the rule in the test file passes whatever the library does. For a bug fix: does the test fail without the fix? Say whether that was run.
3. **Scripts and tests work from another directory.** Run a new script or test from somewhere other than the repository root (ctest runs tests from the build tree, the real-time replays from a temporary directory). Relative paths are the usual failure.
4. **Numbers are distributions.** A claim about accuracy or fix rate gives the spread, not only the mean: percentiles or standard deviation, the maximum, the number of epochs, and the run-to-run variation where the run is not deterministic (real-time replays are not). A before / after comparison uses the same data and the same build settings on both sides.
5. **Sizes are measured in the project's build.** A `sizeof`, an array bound or a struct layout probed with a stand-alone compile uses the header defaults (`NFREQ 3`, `NEXOBS 0`), not the library's (`NFREQ=5`, `NEXOBS=5`, see `CLAUDE.md` section 7.1). Measure inside a project target.
6. **Sibling copies.** A change to a function that exists once per engine was checked in the other engines (pitfalls P-28, `docs/dev/sibling-copies.md`).
7. **Tolerances.** No test tolerance or gate changed; or the old value, the new value and the reason are stated for the user to approve. `scripts/tools/gate_diff.py <build of the base> <build of the branch>` lists the tests whose command changed, from two configured trees (its header shows the commands; nothing is built). CI runs the same comparison and fails on a change until the maintainer sets the label `gate-change`: say in the report that the label will be needed, and leave setting it to the maintainer.
8. **Formatters, pinned versions.** clang-format 21.1.6, taplo 0.10.0, ruff 0.15.2 on the changed files (`scripts/tools/setup_worktree.sh --check` shows what is installed; `uvx <tool>@<version>` runs the exact one). `git diff --check` is clean.
9. **Docs.** New or changed public functions have Doxygen comments. A change under `docs/` builds (`zensical build --clean`). `CLAUDE.md §N` references still point at the right section.
10. **CHANGELOG.** A user-visible change has an entry under `[Unreleased]`, written for someone who did not follow the work.
11. **Scope.** One concern; no unrelated file, no debug output, no generated file, no data file of 1 MB or more in any commit of the branch (`scripts/tools/check_blob_size.py origin/develop`, which CI runs as well: deleting the file in a later commit does not help).
12. **Tests.** The full suite passed through `scripts/tools/run_exclusive.sh` on the final state of the branch (`/test`), or the change is documentation only and the docs gate of `CLAUDE.md` section 9.5 applies. Say which commit was tested.
13. **Claims.** Every statement planned for the pull request ("byte-identical", "no positioning change", "N/N tests") is backed by something run on the final state. List what was not verified; that list goes into the pull request.

Then run `/review origin/develop...HEAD` for the algorithm-safety verdict on the whole branch, unless it already ran on this state. Without the range, `/review` looks at the staged diff, which is empty once the work is committed. The range covers committed work only, which is why check 0 comes first: do not report `READY` on the strength of a review that could not see uncommitted code.

## Report

```
PRE-PR: <READY | NOT READY>
Branch: <name> at <short sha>, base <ref>, <N files, +A -D>

 #  Check                          Result   Evidence
 0  Everything committed           pass     git status clean
 1  Issue read with comments       pass     #649: body + 4 comments; all three items done
 2  Test calls the implementation  fail     utest_x re-implements the slot rule (tests/utest/t_x.c:40)
 ...

To fix before the PR:
- <item>

Not verified (goes into the PR text):
- <item>
```

`NOT READY` when any check fails. Do not fix anything in this step unless the user asks; do not commit or push.
