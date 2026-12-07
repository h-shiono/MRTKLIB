---
name: post-merge
description: "Clean up after the maintainer has merged a pull request: confirm the merge, update the local develop, list the worktree and branches that can go, and bring the task tracker up to date. Use when the user says a pull request was merged."
argument-hint: <pull request number>
disable-model-invocation: true
---

The maintainer has merged pull request `$ARGUMENTS`. Bring the local state in line. Nothing here merges anything.

1. **Confirm.** `gh pr view <N> --json state,mergeCommit,mergedAt,baseRefName,headRefName,body`. The head branch is the one the later steps are about. If it is not `MERGED`, stop and say so.
2. **Update develop.** `git fetch origin`. If a checkout is on `develop` and clean, fast-forward it (`git merge --ff-only origin/develop`). If the main checkout is on another branch or has changes, leave it and say what it is on: another session may be using it.
3. **What the merge changes locally.** Files that were local copies and are now tracked, entries in `.git/info/exclude` that are no longer needed, other open branches that now conflict (`git merge-tree --write-tree <branch> origin/develop` for each open pull request of this work). A conflict in `CHANGELOG.md` alone is resolved by keeping both entries.
4. **Worktree and branches.** For the merged branch, check that its tip is an ancestor of `origin/develop` and that its worktree has no uncommitted or untracked work (`git status --short`). Then list what can be removed, and ask: the worktree, the local branch, the remote branch. Remove only what the user confirms. A worktree that looks finished may hold another session's work.
5. **Issues.** Do not close the issue and do not move its project item to Done: issues close when the release reaches `main`. If the pull request said `Refs #N`, find out whether the issue is now complete or only partly done (read the issue and its comments). Complete: it will not close by itself at the release, so note it for the release's "close by hand" list. Partly done: it stays open past the release, and what is left goes into the tracker.
6. **Tracker.** In the maintainer-local task tracker, if one is in use, shorten the item's log to one line (pull request, merge commit) and note follow-ups. The tracker is not under version control: before cutting, keep whatever the log holds that is recorded nowhere else (a measurement, a decision, a reason), in the line or where the tracker says history goes.
7. **Follow-ups.** Review comments that were answered with "later" or "separate issue": draft the issues and show them. Do not file them without approval.

## Report

```
MERGED: PR #<N> → develop <merge sha> (<date>)
develop: <checkout> fast-forwarded to <sha> | left on <branch> because <reason>
Now conflicting: <branches, or "none">
Can be removed (waiting for your confirmation):
- worktree <path> (clean, merged)
- branch <name> (local), <name> (remote)
Issue #<M>: stays open until the release <"closes with the release PR" | "complete, Refs only: close by hand at the release" | "partly done: stays open, left: ...">
Follow-ups: <drafts, or "none">
```
