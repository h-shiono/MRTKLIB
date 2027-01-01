---
name: release
description: "Carry out a release in the four stages of CLAUDE.md section 8: release branch and pull request to main, tag, GitHub Release, back-merge. Use when the user asks to prepare or finish a release."
argument-hint: <version, e.g. v0.7.20> [stage]
disable-model-invocation: true
---

Release `$ARGUMENTS`. `CLAUDE.md` section 8 ("Releases") is the procedure; this skill adds the checks around it. Each stage ends in something public (a pull request, a tag, a Release), so each needs the user's approval, and the merges are the maintainer's.

Start with `git fetch origin --tags`, then say which stage the release is in: look at the branches (`release/<version>`), the tags, the GitHub Releases and the milestone (closed ones included), and do not assume it starts at stage 1.

## Before stage 1

Run `/milestone-status <version>`. The release waits while it shows open pull requests meant for this version, merged changes without a CHANGELOG entry, or work left to do that the user has not moved to a later version. The full suite passes on the `develop` commit that will be released (`/test`).

## Stage 1: release branch and pull request to main

From `develop`, branch `release/<version>` and:

- bump `VERSION` in `CMakeLists.txt`;
- turn `[Unreleased]` of `CHANGELOG.md` into the version's section, with its date and a lead paragraph, and leave an empty `[Unreleased]` above it;
- write `docs/releases/release-notes-<version>.md` and add it to the docs navigation;
- update the README "Latest" block and the release table in `CLAUDE.md` section 1 (add the new row: the version and its theme phrase only; drop the oldest);
- state ABI and API changes explicitly (struct layouts, removed declarations, configuration keys): collect them from the changelog entries marked as such.

The pull request to `main` lists `Closes #N`, one per line, for every issue the release ships: a comma-separated list links only the first. Take the list from the milestone, and name separately the issues that only ever had `Refs` and must be closed by hand. An issue that `/milestone-status` reports as partly done is on neither list: it stays open, or the user moves what is left to another issue first.

Checks: the docs build, the pinned formatters, the full suite on the release branch.

`repo-checks` fails on this pull request: it compares with `main`, so it lists every test changed or removed since the last release, each already signed off on its pull request to `develop`. Check that every test in its job summary is one of those, then ask the maintainer to set the label `gate-change`, which the hook refuses to Claude.

## Stage 2: tag

After the maintainer merged the pull request: an annotated tag `<version>` on the merge commit of `main`. Show the commit and the tag message; push the tag after approval.

## Stage 3: GitHub Release

Every version gets one, patch releases included: the archive with its DOI is made when a Release is published, not for a bare tag. The body is the release notes with absolute links (the relative links of the notes break on the Release page). Show the body; create the Release after approval. The hook stops `gh release create` and `gh release edit`: run the approved command with the prefix `MRTK_GUARD_ASK=1`, and the user confirms it once more in the dialog.

## Stage 4: back-merge and closing

Branch `chore/back-merge-<version>` from `main`, pull request to `develop`. After it is merged: close the issues on the "by hand" list with a one-line comment naming the release (`gh issue close` needs the same prefix), close the milestone, and bring the maintainer-local tracker and roadmap up to date, if they are in use.

## Report, after each stage

```
RELEASE <version>: stage <k> of 4 <done | waiting for: ...>
Done: <what exists now, with URL or sha>
Next: <the next action and who does it>
Still open: <issues to close by hand, anything deferred>
```
