---
name: docgen
description: Write Doxygen comments for the undocumented public functions of one file. Use when the user asks for docstrings on a header or source file.
argument-hint: <file>
---

Add Doxygen comments to the public functions of `$ARGUMENTS` that have none.

- Public means declared in a header under `include/mrtklib/`. Leave `static` functions alone unless the user asks.
- Read the implementation before describing a parameter. What cannot be confirmed from the code is written as `TODO: describe`, not guessed: a wrong docstring is worse than a missing one.
- Say what the caller needs and cannot see in the signature: units, array sizes (for example an output that must be `NFREQPCV` wide), index base, who allocates and who frees, the meaning of the return value, and whether a failed call leaves the outputs untouched.
- Change comments only. No signature, no code, no reformatting of lines the comment does not touch.
- The result must pass clang-format 21.1.6 unchanged.

Style (`CLAUDE.md` section 5):

```c
/**
 * @brief Short description.
 * @param[in]  name  Description.
 * @param[out] name  Description.
 * @return Return value description.
 */
```

Apply the comments with the edit tool, then list the functions documented and every `TODO: describe` left, with the reason it could not be filled in.
