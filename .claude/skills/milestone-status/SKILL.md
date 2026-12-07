---
name: milestone-status
description: "Report where a version stands: what is left in its milestone, which merged work still has an open issue, which pull requests are open, and which merged changes have no CHANGELOG entry. Use when the user asks for the status of a version or what to do next."
argument-hint: "[version, e.g. v0.7.20; default: the milestone in progress]"
---

Report the state of the version `$ARGUMENTS` from what GitHub and the repository say now. Do not answer from the task tracker or from memory alone: both lag behind merges made in other sessions. Read them afterwards, for the order and the reasons that GitHub does not hold.

## Collect

- First `git fetch origin --tags`. Other sessions merge and tag; a status computed from a stale `origin/develop` misses their work and reports no gaps where there are some. Name the `develop` commit the report is about.
- The milestone: `gh api --paginate "repos/{owner}/{repo}/milestones?state=all"` for the number (the default lists open milestones only, and a released version's milestone is closed), then its open and closed issues and pull requests (`gh issue list --milestone <title> --state all --limit 500`, `gh pr list --search "milestone:<title>" --state all --limit 500`). `gh` lists 30 items unless told otherwise, and a version here has more: check that the counts match the milestone's own `open_issues` + `closed_issues`. Without an argument, take the open milestone with the lowest version.
- For each open issue: is there a merged pull request that refers to it (`gh pr list --state merged --search "<N> in:body"`)? Issues stay open until the release, so "open" does not mean "not done". Separate them: done and waiting for the release, partly done, in progress (an open pull request), not started.
- A merged pull request with `Closes #N` says the issue is complete. One with `Refs #N` says only that it is related: read the issue and its comments (`gh issue view <N> --comments`) and compare what it asks for with what was merged before counting it as done. What is not covered makes it "partly done", with the part that is left; such an issue stays open past the release unless the rest is split off.
- Of the done ones, which were referred to with `Refs` only: they will not close with the release pull request and go on its "close by hand" list. A partly done issue never goes on that list.
- Open pull requests: CI state, review state, whether they conflict with `develop`, milestone set or missing.
- CHANGELOG: every pull request merged into `develop` since the last release tag (`git log --merges <last tag>..origin/develop`) against the `[Unreleased]` section. List the ones with no entry that change something a user can see. Refactors that are byte-identical are listed in this project too.
- Merged pull requests since the tag that have no milestone.

## Report

```
STATUS <version> (milestone <N>), develop at <short sha>, <date>

Left to do (<n>):
- #<N> <title> — <not started | in progress: PR #M, CI <state>, review <state>>

Done, waiting for the release (<n>): #a #b #c ...
  of these, close by hand (Refs only, checked complete): #x #y

Partly done (<n>):
- #<N> <title> — merged: PR #M; left: <what the issue asks for that is not merged>

Open pull requests (<n>):
- PR #<N> <title> — CI <state>, review <state>, <mergeable | conflicts>, milestone <set | missing>

CHANGELOG entries missing (<n>):
- PR #<N> <title>

No milestone: PR #<N> ...

Next: <the one or two items that unblock the most, with the reason>
```

Empty sections are written as "none", so that the reader sees they were checked. This skill reads only: it does not edit issues, milestones or files.
