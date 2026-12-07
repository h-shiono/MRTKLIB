---
name: upstream-diff
description: Compare MRTKLIB with an upstream library (malib, claslib, madocalib, demo5, rtklib) and classify the differences. Use for an upstream sync, or to find out whether an upstream fix is already in MRTKLIB.
argument-hint: <malib|claslib|madocalib|demo5|rtklib> [upstream file or MRTKLIB file ...]
---

Compare MRTKLIB with the upstream library named in `$ARGUMENTS` and classify what differs. This reports; it changes nothing.

`docs/dev/upstream-map.md` is the reference: where the upstream trees live, which file corresponds to which, the differences that exist by design, and the labels. Read it first.

1. Find the upstream tree and note which tag or commit it is at. If it is missing, ask where it is. If it has local edits, say so before anything else: the diff then mixes two things.
2. Pick the file pairs: the ones named in the arguments, or every pair of the map for that library. For `demo5` and `rtklib` the map has few rows of its own: pair the files by name as it describes, and ask which files matter if none were named.
3. With more than about ten files, or more than a few hundred differing lines, hand the classification to the `upstream-classifier` agent and relay its table. Otherwise classify here, hunk by hunk, with the labels of the map.
4. For an `ALGORITHM` hunk say which area it touches. Adopting one needs the user's sign-off and a before / after comparison (`CLAUDE.md` section 8, upstream sync policy).
5. When a hunk would reintroduce a pitfall of `docs/dev/pitfalls-public.md`, cite the P-number.

## Report

```
UPSTREAM: <library> <tag or commit>

File                              | Hunks | Labels                 | Notes
----------------------------------|-------|------------------------|------------------------------

For review (most important first):
1. <MRTKLIB file>:<lines> / <upstream file>:<lines> — <label> — <one line>
```

End by asking which items to adopt. Do not apply anything in this step.
