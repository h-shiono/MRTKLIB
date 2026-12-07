---
name: pr-open
description: "Open a pull request to develop for the current branch: draft the title, body, labels and milestone, show the draft, and create the pull request after the user approves. Use when a finished branch is to be proposed."
disable-model-invocation: true
---

Open a pull request for the current branch. A pull request is public the moment it is created, so the user sees the full draft first and approves it; a push also needs the user's go-ahead (`CLAUDE.md` section 3).

## Before drafting

- The branch is not `main` or `develop`, and its work is committed. If `/pre-pr` has not run on this state, say so and offer to run it.
- `git fetch origin develop`, then check that the branch merges cleanly (`git merge-tree --write-tree HEAD origin/develop`). If only `CHANGELOG.md` conflicts, the resolution is to keep both entries; say that the branch needs it.
- Collect what the text will claim: the test result and the commit it ran on, measurements, what was not verified.

## The draft

Show all of it in one block, in English, one line per paragraph (no hard wrap: GitHub renders a wrapped paragraph as broken lines).

- **Title**: Conventional Commits form, as the commit subjects (`fix(clas): ...`).
- **Base**: `develop`.
- **Body**:
  - *Summary*: what changes and why, for a reader who did not follow the work.
  - *What changes*: by file or component.
  - *Numerical impact*: for anything that can move a position, the before / after on the regression set; or the sentence "No positioning change" with what backs it (for example "outputs byte-identical on the deterministic build").
  - *Verification*: what was run and on which commit, and a "Not verified" line listing the rest. Do not write a claim that was not checked in this state.
  - *Issues*: `Closes #N` when the pull request completes the issue, `Refs #N` when it is a part. Either way the issue stays open until the release reaches `main` (`CLAUDE.md` section 8).
  - Breaking changes (API, ABI, configuration keys) under their own heading.
- **Labels**: one for the kind (`bug`, `enhancement`, `refactor`, `documentation`, `regression`, `performance`) and the `module:`, `mode:` and `gnss:` labels that apply. Take them from `gh label list`; do not invent one.
- **Milestone**: the milestone of the version in progress (`gh api repos/{owner}/{repo}/milestones`). If it is not clear which, ask.

## After approval

1. Push the branch (`git push -u origin <branch>`). No force push.
2. `gh pr create --base develop` with a body file, the labels and the milestone.
3. Record the pull request in the maintainer-local task tracker, if one is in use.

Do not merge, and do not enable auto-merge: the maintainer merges after CI and the reviews.

## Report

```
PR #<N> <url>
Base develop, milestone <M>, labels <L>
Commits: <short sha> <subject> (one line each)
Next: wait for CI and the reviews; review comments → /review-reply <url>
```
