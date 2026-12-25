#!/usr/bin/env python3
r"""List the tests whose command differs between two configured build trees.

A check passes or fails on its gates: a tolerance, a lowest fix rate, an epoch
count.  They are arguments of the test command, often through a CMake variable
or a helper function, so a diff of ``CMakeLists.txt`` does not show which test
a changed line belongs to, or the value it ends up with.  The file CMake
generates does: ``<build>/CTestTestfile.cmake`` holds every test with its
arguments expanded.  It is there after the configure step, whether or not the
tree was built, so two revisions are compared in seconds::

    cmake --preset default -B /tmp/gates-head
    git worktree add --detach /tmp/base origin/develop
    (cd /tmp/base && cmake --preset default -B /tmp/gates-base)
    scripts/tools/gate_diff.py /tmp/gates-base /tmp/gates-head

The report names

- the tests of the base that the head no longer has (a removed or renamed
  test takes its gates with it),
- the tests whose command, or whose pass / fail properties, changed, with the
  arguments that differ,
- the tests the head adds, by name.

``--check`` exits with status 1 when the first two lists are not empty.  CI
runs it that way on a pull request, and a maintainer who has read the report
signs it off with a label (``docs/dev/test-gates.md``).  A tree without any
test is an error (status 2), with or without ``--check``.

Not seen: a gate that is a default inside a comparison script, and a threshold
inside a C unit test.  A change there shows in the diff of that file.
"""

import argparse
import difflib
import os
import re
import sys
import tempfile

# Test properties that decide whether a run counts as passed, and LABELS:
# CI selects the tests it runs by label, so a changed label can take a test
# out of the required run.
GATE_PROPERTIES = (
    "DISABLED",
    "ENVIRONMENT",
    "FAIL_REGULAR_EXPRESSION",
    "LABELS",
    "PASS_REGULAR_EXPRESSION",
    "SKIP_REGULAR_EXPRESSION",
    "SKIP_RETURN_CODE",
    "WILL_FAIL",
)


def cmake_calls(text):
    """Yield (command name, arguments) for each call in generated CMake code.

    The generated test file has one call per test, with arguments that are
    bare words, quoted strings or bracket arguments (``[=[ ... ]=]``, used
    when an argument holds quotes or newlines).
    """
    i = 0
    n = len(text)
    while i < n:
        m = re.compile(r"[ \t\r\n]*(?:#[^\n]*\n[ \t\r\n]*)*([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(").match(
            text, i
        )
        if not m:
            break
        name = m.group(1)
        i = m.end()
        args = []
        while i < n:
            ch = text[i]
            if ch in " \t\r\n":
                i += 1
            elif ch == ")":
                i += 1
                break
            elif ch == '"':
                j = i + 1
                buf = []
                while j < n and text[j] != '"':
                    if text[j] == "\\" and j + 1 < n:
                        j += 1
                    buf.append(text[j])
                    j += 1
                args.append("".join(buf))
                i = j + 1
            else:
                b = re.compile(r"\[(=*)\[").match(text, i)
                if b:
                    close = "]" + b.group(1) + "]"
                    j = text.find(close, b.end())
                    j = n if j < 0 else j
                    args.append(text[b.end() : j])
                    i = j + len(close)
                else:
                    j = i
                    while j < n and text[j] not in ' \t\r\n()"':
                        j += 1
                    args.append(text[i:j])
                    i = max(j, i + 1)
        yield name, args


def cache_value(build, key):
    """Value of a CMakeCache.txt entry of the build tree, or an empty string."""
    try:
        with open(os.path.join(build, "CMakeCache.txt")) as fh:
            for line in fh:
                if line.startswith(key + ":"):
                    return line.split("=", 1)[1].strip()
    except OSError:
        pass
    return ""


def read_tests(build):
    """Return {test name: (command, gate properties)} of a configured tree.

    The Python interpreter and the CMake program are written ``<python>`` and
    ``<cmake>``, and paths under the build and the source directory
    ``<build>`` and ``<src>``, so that two trees in different places compare
    equal.
    """
    build = os.path.abspath(build)
    marks = [
        (cache_value(build, "_Python3_EXECUTABLE"), "<python>"),
        (cache_value(build, "Python3_EXECUTABLE"), "<python>"),
        (cache_value(build, "CMAKE_COMMAND"), "<cmake>"),
        (build, "<build>"),
        (cache_value(build, "CMAKE_HOME_DIRECTORY"), "<src>"),
    ]
    # The longest path first: the build tree and the interpreter are often
    # inside the source tree.  A path is replaced only where it ends, so that
    # the source root `/w/repo` leaves `/w/repo-other/x` alone.
    forms = {
        (form, mark) for path, mark in marks if path for form in (path, os.path.realpath(path))
    }
    subs = [
        (re.compile(re.escape(form) + r"(?![A-Za-z0-9_.+-])"), mark)
        for form, mark in sorted(forms, key=lambda f: -len(f[0]))
    ]

    def norm(arg):
        for pattern, mark in subs:
            arg = pattern.sub(lambda _m, mark=mark: mark, arg)
        return arg

    tests = {}
    pending = [os.path.join(build, "CTestTestfile.cmake")]
    while pending:
        path = pending.pop()
        with open(path, errors="replace") as fh:
            text = fh.read()
        for name, args in cmake_calls(text):
            if name == "add_test" and args:
                tests[args[0]] = ([norm(a) for a in args[1:]], {})
            elif name == "set_tests_properties" and "PROPERTIES" in args:
                at = args.index("PROPERTIES")
                props = dict(zip(args[at + 1 :: 2], args[at + 2 :: 2]))
                gates = {k: norm(v) for k, v in props.items() if k in GATE_PROPERTIES}
                for test in args[:at]:
                    if test in tests:
                        tests[test][1].update(gates)
            elif name == "subdirs":
                for sub in args:
                    child = os.path.join(sub if os.path.isabs(sub) else os.path.join(build, sub))
                    child = os.path.join(child, "CTestTestfile.cmake")
                    if os.path.exists(child):
                        pending.append(child)
    return tests


def short(arg, width=70):
    """An argument as one line of at most `width` characters."""
    arg = " ".join(arg.split())
    return arg if len(arg) <= width else arg[: width - 1] + "…"


def common(a, b):
    """Length of the common start of two strings."""
    n = 0
    while n < min(len(a), len(b)) and a[n] == b[n]:
        n += 1
    return n


def pair(old, new, width=70, context=20):
    """Two values as one-line texts that show where they differ.

    Cutting each value after `width` characters hides a difference further
    on: two long values would be printed alike.  Long values are cut around
    the span that differs instead.
    """
    old, new = " ".join(old.split()), " ".join(new.split())
    if len(old) <= width and len(new) <= width:
        return old, new
    head = common(old, new)
    tail = common(old[head:][::-1], new[head:][::-1])
    start = max(0, head - context)

    def cut(text):
        end = min(len(text), max(len(text) - tail + context, start + width))
        end = min(end, start + 2 * width)
        return ("…" if start else "") + text[start:end] + ("…" if end < len(text) else "")

    return cut(old), cut(new)


def inside(old, new, context=24, limit=3):
    """Differences inside one long argument, as `before → after` word spans.

    A test written as an inline script is one argument of many lines: its
    first characters say nothing about what changed.
    """
    a, b = old.split(), new.split()
    out = []
    opcodes = difflib.SequenceMatcher(a=a, b=b, autojunk=False).get_opcodes()
    spans = [op for op in opcodes if op[0] != "equal"]
    for _tag, i1, i2, j1, j2 in spans[:limit]:
        lead = " ".join(a[max(0, i1 - 3) : i1])[-context:]
        was, now = pair(" ".join(a[i1:i2]) or "(nothing)", " ".join(b[j1:j2]) or "(nothing)")
        out.append((f"after `{lead}`: " if lead else "") + f"`{was}` → `{now}`")
    if len(spans) > limit:
        out.append(f"and {len(spans) - limit} more in the same argument")
    return out or ["white space only"]


def describe(old, new):
    """Readable list of the differences between two argument lists."""
    out = []
    matcher = difflib.SequenceMatcher(a=old, b=new, autojunk=False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == "equal":
            continue
        # Name the option the values belong to (`--tolerance 0.02 -> 0.05`).
        lead = ""
        if (
            i1 > 0
            and old[i1 - 1].startswith("-")
            and not (old[i1:i2] or new[j1:j2])[0].startswith("-")
        ):
            lead = old[i1 - 1] + " "
        before = " ".join(short(a) for a in old[i1:i2])
        after = " ".join(short(a) for a in new[j1:j2])
        scripts = any(len(a.split()) > 3 for a in old[i1:i2] + new[j1:j2])
        if tag == "replace" and i2 - i1 == j2 - j1 and scripts:
            for a, b in zip(old[i1:i2], new[j1:j2]):
                out += inside(a, b) if a != b else []
        elif tag == "replace":
            was, now = pair(" ".join(old[i1:i2]), " ".join(new[j1:j2]))
            out.append(f"`{lead}{was}` → `{lead}{now}`")
        elif tag == "delete":
            out.append(f"removed `{lead}{before}`")
        else:
            out.append(f"added `{lead}{after}`")
    return out


def compare(base, head):
    """Return (removed names, [(name, [differences])], added names)."""
    removed = sorted(set(base) - set(head))
    added = sorted(set(head) - set(base))
    changed = []
    for name in sorted(set(base) & set(head)):
        (old_cmd, old_props), (new_cmd, new_props) = base[name], head[name]
        diffs = describe(old_cmd, new_cmd)
        for key in sorted(set(old_props) | set(new_props)):
            if old_props.get(key) != new_props.get(key):
                was, now = pair(old_props.get(key, "(not set)"), new_props.get(key, "(not set)"))
                diffs.append(f"{key}: `{was}` → `{now}`")
        if diffs:
            changed.append((name, diffs))
    return removed, changed, added


def report(base, head, removed, changed, added):
    """The comparison as Markdown."""
    lines = [
        "## Test gates",
        "",
        f"{len(base)} tests at the base, {len(head)} at the head: "
        f"{len(changed)} changed, {len(removed)} removed, {len(added)} added.",
    ]
    if changed:
        lines += ["", "### Changed", "", "| Test | Difference |", "|---|---|"]
        for name, diffs in changed:
            cell = "<br>".join(d.replace("|", "\\|") for d in diffs)
            lines.append(f"| `{name}` | {cell} |")
    if removed:
        lines += ["", "### Removed", ""] + [f"- `{name}`" for name in removed]
    if added:
        lines += ["", "### Added", ""] + [f"- `{name}`" for name in added]
    return "\n".join(lines) + "\n"


def write_tree(root, source, python, tests):
    """Write a minimal configured tree for the self-test."""
    os.makedirs(root)
    with open(os.path.join(root, "CMakeCache.txt"), "w") as fh:
        fh.write(f"CMAKE_HOME_DIRECTORY:INTERNAL={source}\n")
        fh.write(f"_Python3_EXECUTABLE:INTERNAL={python}\n")
    with open(os.path.join(root, "CTestTestfile.cmake"), "w") as fh:
        fh.write("# CMake generated Testfile\n")
        fh.write(tests.replace("@B@", root).replace("@S@", source).replace("@P@", python))


def selftest():
    """Compare two small generated trees; return the process exit status."""
    base = (
        'add_test(run "@B@/mrtk" "post" "-k" "@S@/conf/a.toml" "-o" "@B@/out.pos")\n'
        'set_tests_properties(run PROPERTIES  LABELS "regression" TIMEOUT "60")\n'
        'add_test(slow "@B@/mrtk" "run")\n'
        'set_tests_properties(slow PROPERTIES  LABELS "regression" TIMEOUT "60")\n'
        'add_test(check "@P@" "@S@/scripts/compare.py" "@B@/out.pos"'
        ' "--tolerance" "0.020" "--fix-q" "1" "--min-fix-rate" "95")\n'
        'set_tests_properties(check PROPERTIES  DEPENDS "run"'
        ' _BACKTRACE_TRIPLES "@S@/C.txt;10;add_test")\n'
        'add_test(inline "bash" "-c" [=[grep -c "Q=1" "$0" || exit 1\n'
        '"@P@" "@S@/scripts/count.py" "$0"\n'
        'test "$(wc -l < "$0")" -ge 100]=] "@B@/out.pos")\n'
        'add_test(expect "@B@/t_x")\n'
        'set_tests_properties(expect PROPERTIES  PASS_REGULAR_EXPRESSION "all 12 passed")\n'
        'add_test(gone "@B@/t_gone" "--max-gap" "5")\n'
        'add_test(same "@B@/t_same" "a b" "c")\n'
        'add_test(long "@B@/t_long" "--list" "'
        + ",".join(f"G{n:02d}" for n in range(1, 33))
        + ',E11"'
        ' "--ref" "@S@/tests/data/a/very/long/directory/name/for/the/reference'
        '/solution/of/run_021.pos")\n'
        "set_tests_properties(long PROPERTIES  PASS_REGULAR_EXPRESSION"
        ' "generated: 12 stations, 2880 epochs, 96 satellites, 0 skipped;'
        ' wrote obs, nav, sp3 and clk; 31 arcs")\n'
        'add_test(near "@B@/t_near" "@N@/data")\n'
    )
    head = (
        base.replace('"0.020"', '"0.050"')
        .replace("-ge 100", "-ge 10")
        .replace("all 12 passed", "passed")
        .replace('add_test(gone "@B@/t_gone" "--max-gap" "5")\n', "")
        .replace('"--min-fix-rate" "95"', "")
        .replace('TIMEOUT "60"', 'TIMEOUT "600"')
        .replace(",E11", ",E12")
        .replace("run_021.pos", "run_022.pos")
        .replace("; 31 arcs", "; 29 arcs")
        .replace('(slow PROPERTIES  LABELS "regression"', '(slow PROPERTIES  LABELS "realtime"')
        + 'add_test(new "@B@/t_new" "--tolerance" "9")\n'
    )
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        # Tree a: the interpreter is inside the source tree.  Tree b: another
        # place, changed tests.  Tree c: the tests of a, from a source tree
        # whose path starts with that of a, with the interpreter of a.
        py = os.path.join(tmp, "a", "venv", "bin", "python3")
        base, head = (t.replace("@N@", os.path.join(tmp, "a-other")) for t in (base, head))
        trees = [
            os.path.join(tmp, "a", "build"),
            os.path.join(tmp, "x", "b"),
            os.path.join(tmp, "c"),
        ]
        write_tree(trees[0], os.path.join(tmp, "a"), py, base)
        write_tree(trees[1], os.path.join(tmp, "src2"), os.path.join(tmp, "py", "python3"), head)
        write_tree(trees[2], os.path.join(tmp, "a-copy"), py, base)
        write_tree(os.path.join(tmp, "none"), os.path.join(tmp, "a"), py, "")
        old, new, same = (read_tests(t) for t in trees)
        with open(os.devnull, "w") as null:
            stdout, stderr = sys.stdout, sys.stderr
            sys.stdout = sys.stderr = null
            try:
                status = [
                    main([trees[0], trees[1], "--check"]),
                    main([trees[0], trees[1]]),
                    main([trees[0], trees[2], "--check"]),
                    main([trees[0], os.path.join(tmp, "none")]),
                ]
            finally:
                sys.stdout, sys.stderr = stdout, stderr
    removed, changed, added = compare(old, new)
    text = report(old, new, removed, changed, added)
    got = dict(changed)
    checks = [
        ("nine tests read", len(old) == 9),
        (
            "paths normalised",
            old["run"][0][0] == "<build>/mrtk" and old["check"][0][0] == "<python>",
        ),
        ("bracket argument read", "wc -l" in old["inline"][0][2]),
        (
            "interpreter inside an argument",
            '"<python>" "<src>/scripts/count.py"' in old["inline"][0][2],
        ),
        ("a moved tree compares equal", compare(old, same) == ([], [], [])),
        ("sibling path left alone", old["near"][0][1].endswith("/a-other/data")),
        ("difference inside an argument", any("`100` → `10`" in d for d in got.get("inline", []))),
        ("exit status", status == [1, 0, 0, 2]),
        ("removed test", removed == ["gone"]),
        ("added test", added == ["new"]),
        ("changed tests", sorted(got) == ["check", "expect", "inline", "long", "slow"]),
        ("option named", "`--tolerance 0.020` → `--tolerance 0.050`" in got.get("check", [])),
        ("dropped option", "removed `--min-fix-rate 95`" in got.get("check", [])),
        ("property", any(d.startswith("PASS_REGULAR_EXPRESSION") for d in got.get("expect", []))),
        ("timeout is not a gate", "run" not in got),
        ("end of a long argument", any("E11`" in d and "E12`" in d for d in got.get("long", []))),
        (
            "end of a long path",
            any("run_021.pos`" in d and "run_022.pos`" in d for d in got.get("long", [])),
        ),
        (
            "end of a long property",
            any("31 arcs`" in d and "29 arcs`" in d for d in got.get("long", [])),
        ),
        ("label", got.get("slow") == ["LABELS: `regression` → `realtime`"]),
        ("table row", "| `check` |" in text),
    ]
    for name, ok in checks:
        print(f"{'ok  ' if ok else 'FAIL'} {name}")
        if not ok:
            failed.append(name)
    print(f"{len(checks) - len(failed)}/{len(checks)} passed")
    return 1 if failed else 0


def main(argv=None):
    """Command line entry; return the process exit status."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("base", nargs="?", help="configured build tree of the base revision")
    parser.add_argument("head", nargs="?", help="configured build tree of the revision to check")
    parser.add_argument("--summary", metavar="FILE", help="append the report to FILE as well")
    parser.add_argument(
        "--check", action="store_true", help="exit 1 when a test changed or was removed"
    )
    parser.add_argument("--selftest", action="store_true", help="run the built-in checks")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    if not (args.base and args.head):
        parser.error("two build trees are required")
    base, head = read_tests(args.base), read_tests(args.head)
    if not (base and head):
        # An empty list is a tree this script cannot read, not "no change".
        print(f"no test found in {args.head if base else args.base}", file=sys.stderr)
        return 2
    removed, changed, added = compare(base, head)
    text = report(base, head, removed, changed, added)
    sys.stdout.write(text)
    if args.summary:
        with open(args.summary, "a") as fh:
            fh.write(text)
    return 1 if args.check and (removed or changed) else 0


if __name__ == "__main__":
    sys.exit(main())
