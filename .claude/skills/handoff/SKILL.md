---
name: handoff
description: "Write a handoff document for work that continues in another session or on another host: what is done, what is in flight and where, what to do next and in which order, and the traps met so far. Use when the user asks for a handoff, a continuation prompt, or moves the work to another machine."
argument-hint: "[what the next session should do, or where it will run]"
disable-model-invocation: true
---

Write a document from which a session with none of this conversation can continue the work: `$ARGUMENTS`. The reader has the repository and nothing else. It cannot ask what "the fix from before" means.

Write it in the language the user works in. Save it where the user says; by default next to the maintainer-local task notes, never in a tracked directory. Show the path at the end.

## Check the state first

The document states facts; take them from the repository, not from the conversation's memory of them.

- `git worktree list`, and for each worktree of this work: branch, base, last commit, `git status --short`. Uncommitted work is the first thing a handoff loses.
- Open pull requests of this work: number, state, CI, unanswered review threads.
- What is running or scheduled: a test run under the host lock (`scripts/tools/run_exclusive.sh --status`), a benchmark, a background job.
- Local files the work depends on that are not in git: data sets, captures, configuration, the main checkout's local settings. On another host they are absent until someone copies them.

## Contents

1. **Purpose**, in two or three sentences: what the work is for and what "done" means.
2. **Read first**: the few files the next session must read before acting, with the section to read in each.
3. **State**: a table of work items with where each lives (worktree path, branch, pull request) and its state (merged, open, uncommitted, not started). Give commits by short SHA.
4. **Next steps, in order**, each with the reason for its place in the order and the check that tells it is done. Mark the steps that need the user's approval: every commit, push, post to GitHub, and removal of a worktree or branch.
5. **Decisions already made**, with who made them and when, so that they are not reopened; and the open questions, with a recommendation each.
6. **Rules that apply**: the ones from `CLAUDE.md` section 3 that this work touches, and any the user gave in this conversation.
7. **Traps met so far**: what went wrong or nearly did, and what avoids it. Concrete: the command, the symptom, the cause.
8. **For another host**: what differs there (paths, missing local files, tool versions; `scripts/tools/setup_worktree.sh --check` reports the tools), and what must be copied.

Leave out the story of how the work got here. Keep what the reader will act on.

End the reply with the path of the document and the three things most likely to be missed.
