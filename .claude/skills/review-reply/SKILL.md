---
name: review-reply
description: "Handle review comments on a pull request: read every open thread, check each finding against the code, fix the valid ones, and draft the replies; commit, push and post after the user approves. Use when the user passes the URL of a review or review comment."
argument-hint: <url of the pull request, review or comment>
disable-model-invocation: true
---

Work through the review of the pull request at `$ARGUMENTS`.

## Read all of it

The URL points at one comment; the review is usually more than that. Read all three places, each with `--paginate` (the API returns 30 items per page, and a long review has more):

- inline threads: `gh api --paginate repos/{owner}/{repo}/pulls/<N>/comments`
- review summaries: `gh api --paginate repos/{owner}/{repo}/pulls/<N>/reviews`
- conversation comments, where review bots put their summary: `gh api --paginate repos/{owner}/{repo}/issues/<N>/comments`

Note which threads have no reply yet and which arrived after the last push, and for each finding where it came from: the reply goes back the same way (see "After approval"). A summary that was edited in place carries a new round of findings under the same URL.

## Judge each finding

For each finding, read the code it points at and decide: valid, not valid, or already fixed. Reproduce it where that is cheap (a command line for the hook, an input for a decoder). A reviewer, human or bot, can be wrong; a finding is not valid because it was made, and it is not wrong because it is inconvenient.

For a valid finding:

- Fix the cause, not the reported instance. Ask what else has the same shape: the same gap in the neighbouring option, the sibling function, the other engine.
- Add the reported case to the tests, so that it cannot return unnoticed.
- Then look at the fix itself as a reviewer would. A fix made under review is where the next round of findings comes from: what does the new code assume, and what input breaks that?

Run the verification the change needs: the full suite through `scripts/tools/run_exclusive.sh` when code or scripts that the tests use have changed, the docs gate for documentation.

## Show before acting

One block for the user to approve:

```
REVIEW of PR #<N>, round <k>: <n> findings (<v> valid, <x> not valid, <a> already fixed)

 #  Finding (file:line)                 Verdict      What was done / why not
 1  ...

Also fixed (same class, not reported):
- ...

Verification: <what ran, on which state>
Commit: <subject>
Replies (one per thread):
 1. <text>
PR description: <lines that no longer match, with the new wording; or "unchanged">
```

A reply says what changed, the commit, and how it was checked; or, for a finding that is not valid, the reason, with the line of code that shows it. One or two sentences, English, no hard wrap.

## After approval

1. Commit (a new commit; never amend or force-push a branch under review) and push.
2. Post each reply where its finding was made:
   - a finding in an inline thread: in that thread, `gh api repos/{owner}/{repo}/pulls/<N>/comments/<id>/replies` (the id of the thread's first comment);
   - a finding that exists only in a review summary or a conversation comment: those cannot be replied to in place, and their ids do not work with the endpoint above. Post one conversation comment (`gh pr comment <N> --body-file <file>`) that links the summary and answers its findings by their numbers or titles.
   A summary whose findings all have inline threads needs no extra comment.
3. Update the pull request description where it no longer matches.
4. Do not resolve threads and do not merge; both are the maintainer's.

End with the list of replies posted (URLs) and what is still open.
