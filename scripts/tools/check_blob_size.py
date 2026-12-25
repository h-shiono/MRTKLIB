#!/usr/bin/env python3
"""Refuse a branch that brings a file of 1 MB or more into the history.

Large test data is not committed: it is published as a release asset of the
data repository and fetched by name and checksum (``tests/data/datasets.cmake``,
``CONTRIBUTING.md``).  A large file that reaches the history stays in every
clone, also after it is deleted, so the check runs before the merge::

    scripts/tools/check_blob_size.py origin/develop HEAD

It reads the commits of the second revision that the first does not have and
reports every file content of 1 MB or more they bring.  A file that one commit
adds and a later one deletes is reported: pull requests are merged with their
commits, so the content would stay in the history.  Content the base already
holds, under the same or another path, is not reported: moving or copying a
file adds nothing.  The files of that size that are already tracked stay as
they are until someone changes them.

The commits must be there: in a shallow clone the check sees only the last
state of the branch.
"""

import argparse
import os
import subprocess
import sys
import tempfile

LIMIT = 1_000_000


def git(repo, *args, data=None, env=None):
    """Run git in `repo` and return its standard output as bytes."""
    return subprocess.run(
        ["git", "-C", repo, *args], input=data, stdout=subprocess.PIPE, check=True, env=env
    ).stdout


def large_blobs(repo, base, head, limit=LIMIT):
    """Return [(path, size, still present)] of the large contents `base..head` brings.

    `still present` is False for a content that the last state of `head` no
    longer holds.
    """

    def blobs_of(rev):
        fields = git(repo, "ls-tree", "-r", "-z", rev).split(b"\0")
        return {line.split(None, 3)[2] for line in fields if line}

    known, final = blobs_of(base), blobs_of(head)
    # Every object the new commits reach and the base commits do not, with the
    # first path it was found under (none for a commit or a top-level tree).
    paths = {}
    for line in git(repo, "rev-list", "--objects", f"{base}..{head}").splitlines():
        sha, _, path = line.partition(b" ")
        if path and sha not in known:
            paths[sha] = path.decode(errors="replace")
    if not paths:
        return []
    info = git(
        repo,
        "cat-file",
        "--batch-check=%(objectname) %(objecttype) %(objectsize)",
        data=b"\n".join(paths) + b"\n",
    )
    found = []
    for line in info.splitlines():
        sha, kind, size = line.split()
        if kind == b"blob" and int(size) >= limit:
            found.append((paths[sha], int(size), sha in final))
    return sorted(found)


def report(found, limit=LIMIT):
    """Text for the contents found, or a one-line all-clear."""
    if not found:
        return f"No new file content of {limit} bytes or more.\n"
    lines = [f"New file contents of {limit} bytes or more:", ""]
    for path, size, present in found:
        gone = "" if present else ", no longer in the last commit but still in the history"
        lines.append(f"- `{path}` ({size / 1e6:.2f} MB{gone})")
    lines += [
        "",
        "Publish the data as a release asset of the data repository and pin it in "
        "`tests/data/datasets.cmake` (CONTRIBUTING.md, Test datasets). Deleting the file in "
        "another commit does not take it out of the history: the branch has to be made again "
        "without it.",
    ]
    return "\n".join(lines) + "\n"


def selftest():
    """Check commits of a scratch repository; return the process exit status."""
    who = {"NAME": "selftest", "EMAIL": "selftest@example.invalid", "DATE": "2000-01-01T00:00:00Z"}
    env = dict(os.environ)
    for role in ("AUTHOR", "COMMITTER"):
        env.update({f"GIT_{role}_{key}": value for key, value in who.items()})

    with tempfile.TemporaryDirectory() as repo:
        git(repo, "init", "-q")
        index = os.path.join(repo, "index.tmp")

        def commit(files, parent=None):
            if os.path.exists(index):
                os.remove(index)
            staged = dict(env, GIT_INDEX_FILE=index)
            for path, content in files.items():
                sha = git(repo, "hash-object", "-w", "--stdin", data=content).decode().strip()
                entry = f"100644,{sha},{path}"
                git(repo, "update-index", "--add", "--cacheinfo", entry, env=staged)
            tree = git(repo, "write-tree", env=staged).decode().strip()
            parents = ["-p", parent] if parent else []
            return git(repo, "commit-tree", tree, *parents, "-m", "x", env=env).decode().strip()

        big, other, small = b"a" * LIMIT, b"b" * (LIMIT + 5), b"c" * (LIMIT - 1)
        start = {"data/old.bin": big, "src/a.c": b"int a;\n"}
        base = commit(start, commit({"src/a.c": b"int a;\n"}))
        cases = [
            ("nothing changed", [start], []),
            ("small files", [{**start, "src/a.c": b"int b;\n", "x": small}], []),
            ("large file added", [{**start, "new file.bin": other}], ["new file.bin"]),
            ("large file changed", [{**start, "data/old.bin": other}], ["data/old.bin"]),
            ("large file moved", [{"data/renamed.bin": big}], []),
            ("large file copied", [{**start, "copy.bin": big}], []),
            ("large file deleted", [{"src/a.c": b"int a;\n"}], []),
            ("exactly the limit", [{**start, "z.bin": b"z" * LIMIT}], ["z.bin"]),
            ("added, then deleted", [{**start, "tmp.bin": other + b"1"}, start], ["tmp.bin"]),
        ]
        failed = 0
        heads = []
        for name, states, want in cases:
            head = base
            for files in states:
                head = commit(files, head)
            heads.append(head)
            got = large_blobs(repo, base, head)
            ok = [path for path, _, _ in got] == want
            if name == "added, then deleted":
                ok = ok and [present for _, _, present in got] == [False]
            failed += not ok
            print(f"{'ok  ' if ok else 'FAIL'} {name}" + ("" if ok else f": {got}"))
        with open(os.devnull, "w") as null:
            stdout, sys.stdout = sys.stdout, null
            try:
                status = [main([base, h, "--repo", repo]) for h in (heads[2], heads[4], heads[8])]
            finally:
                sys.stdout = stdout
        ok = status == [1, 0, 1]
        failed += not ok
        print(f"{'ok  ' if ok else 'FAIL'} exit status")
    total = len(cases) + 1
    print(f"{total - failed}/{total} passed")
    return 1 if failed else 0


def main(argv=None):
    """Command line entry; return the process exit status."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("base", nargs="?", help="revision the branch starts from")
    parser.add_argument("head", nargs="?", default="HEAD", help="revision to check (default HEAD)")
    parser.add_argument("--repo", default=".", help="repository to read (default: this directory)")
    parser.add_argument("--summary", metavar="FILE", help="append the report to FILE as well")
    parser.add_argument("--selftest", action="store_true", help="run the built-in checks")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    if not args.base:
        parser.error("a base revision is required")
    found = large_blobs(args.repo, args.base, args.head)
    text = report(found)
    sys.stdout.write(text)
    if args.summary and found:
        with open(args.summary, "a") as fh:
            fh.write("## File size\n\n" + text)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
