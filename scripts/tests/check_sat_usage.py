#!/usr/bin/env python3
"""Compare the per-slot signal usage of mrtk run with mrtk post (#603).

Reads the valid ($SAT vsat = 1) records of two solution status files, a
real-time replay and its post-processing twin (same data, same positioning
settings), and keys each by (system, slot, observation code). The code is the
last $SAT field; it is empty where the engine does not record it, and names
both codes of the combination for iono-free PPP (1C+5Q, one record per
satellite).

Only the epochs both files have are compared, so the replay's start-up and a
lost tail do not count. Three gates:

1. Satellite coverage per system: of the satellite-epochs the twin uses
   (at least one valid record), the share the replay has a $SAT record for is
   at least --min-sys-coverage. A system the replay never positions fails here.
2. The set of keys in use is the same, over the (epoch, satellite) pairs both
   files have (a satellite only one side positions, such as one whose
   broadcast ephemeris the replay has not received yet while the twin reads a
   navigation file, is left to gate 1). A key is in use when it has at least
   --min-share of the valid records of its (system, slot) and at least
   --min-count records; rarer keys are reported but not gated, so a code seen
   for a few epochs on one side does not fail the check.
3. For each key in use, the count of the replay is within --tolerance
   (relative) of the twin. The replay has its first corrections a little later
   than the twin and can lose fix around a QZSS L6 handover (#389), so it has
   a few percent fewer valid records, spread over every signal.

#535 is the case this guards: mrtk run put QZSS on L1 + L5 instead of L1 + L2
and Galileo on E1 alone, with positions inside the gates of the replay tests.
"""

import argparse
import sys
from collections import Counter
from pathlib import Path


def parse(lines) -> dict:
    """Return {(epoch, satellite): Counter((sys, slot, code))} of the $SAT records.

    Every satellite with a $SAT record gets an entry; only the valid records
    (vsat = 1) are counted in it.
    """
    sats: dict = {}
    for line in lines:
        f = line.split(",")
        if f[0] != "$SAT" or len(f) < 10:
            continue
        entry = sats.setdefault((f"{f[1]},{f[2]}", f[3]), Counter())
        if f[9] == "1":
            entry[(f[3][0], int(f[4]), f[17].strip() if len(f) > 17 else "")] += 1
    return sats


def in_use(count: Counter, min_share: float, min_count: int) -> set:
    """Return the keys with enough records of their (system, slot)."""
    per_slot = Counter()
    for (sys_, slot, _), n in count.items():
        per_slot[(sys_, slot)] += n
    return {
        k for k, n in count.items() if n >= min_count and n >= min_share * per_slot[(k[0], k[1])]
    }


def compare(rt: dict, post: dict, args) -> bool:
    """Print the comparison of two parsed status files; return True if it passes."""
    epochs_rt = {k[0] for k in rt}
    epochs_post = {k[0] for k in post}
    epochs = epochs_rt & epochs_post
    ok = True
    ratio = len(epochs) / len(epochs_post) if epochs_post else 0.0
    gate = f"{ratio:.3f}, >= {args.min_common:.2f}"
    print(f"epochs: rt {len(epochs_rt)}, post {len(epochs_post)}, common {len(epochs)} ({gate})")
    if ratio < args.min_common:
        ok = False

    used, covered = Counter(), Counter()
    for k, count in post.items():
        if k[0] in epochs and count:
            used[k[1][0]] += 1
            covered[k[1][0]] += k in rt
    for sys_ in sorted(used):
        cov = covered[sys_] / used[sys_]
        good = cov >= args.min_sys_coverage
        ok = ok and good
        verdict = "ok" if good else "FAIL"
        print(
            f"system {sys_}: satellite-epochs used by post {used[sys_]}, with rt records "
            f"{covered[sys_]} ({cov:.3f}, >= {args.min_sys_coverage:.2f}) {verdict}"
        )

    count_rt, count_post = Counter(), Counter()
    for k in set(rt) & set(post):
        count_rt.update(rt[k])
        count_post.update(post[k])
    use_rt = in_use(count_rt, args.min_share, args.min_count)
    use_post = in_use(count_post, args.min_share, args.min_count)

    print(f"{'sys':>3} {'slot':>4} {'code':>5} {'rt':>7} {'post':>7} {'diff':>7}  gate")
    for key in sorted(set(count_rt) | set(count_post)):
        n_rt, n_post = count_rt[key], count_post[key]
        diff = (n_rt - n_post) / n_post if n_post else float("inf")
        if key in use_rt and key in use_post:
            if not key[2] and args.require_code:
                good, gate = False, "FAIL no code"
            else:
                good = abs(diff) <= args.tolerance
                gate = "ok" if good else "FAIL count"
        elif key in use_rt or key in use_post:
            good, gate = False, f"FAIL in use by {'rt' if key in use_rt else 'post'} only"
        else:
            good, gate = True, "rare"
        ok = ok and good
        code = key[2] or "-"
        print(f"{key[0]:>3} {key[1]:>4} {code:>5} {n_rt:>7} {n_post:>7} {diff:>+7.3f}  {gate}")
    if not use_post:
        print("no key in use in the twin")
        ok = False
    print("PASS" if ok else "FAIL")
    return ok


def selftest(args) -> int:
    """Run the gates on synthetic status records; return 0 if each case is judged right."""

    def stat(sats, codes, epochs=200):
        lines = []
        for t in range(epochs):
            for sat in sats:
                for slot, code in codes[sat[0]].items():
                    lines.append(f"$SAT,2440,{t}.000,{sat},{slot},0,45,0,0,1,45,1,0,9,0,0,0,{code}")
        return parse(lines)

    sats = ["G01", "G02", "E01", "E02", "J01"]
    codes = {"G": {1: "1C", 2: "2W"}, "E": {1: "1C", 3: "5Q"}, "J": {1: "1C", 2: "2L"}}
    post = stat(sats, codes)
    cases = [
        ("identical", stat(sats, codes), post, True),
        (
            "other code on the same slot",
            stat(sats, {**codes, "J": {1: "1C", 2: "2X"}}),
            post,
            False,
        ),
        ("slot unused", stat(sats, {**codes, "E": {1: "1C"}}), post, False),
        ("system not positioned", stat([s for s in sats if s[0] != "E"], codes), post, False),
        ("no code", stat(sats, {**codes, "G": {1: "", 2: ""}}), post, False),
        ("short replay", stat(sats, codes, epochs=100), post, False),
    ]
    iflc = {"G": {1: "1C+5Q"}, "E": {1: "1C+5Q"}, "J": {1: "1C+2L"}}
    post_iflc = stat(sats, iflc)
    cases += [
        ("iono-free identical", stat(sats, iflc), post_iflc, True),
        ("other iono-free pair", stat(sats, {**iflc, "J": {1: "1C+5Q"}}), post_iflc, False),
    ]
    bad = 0
    for name, rt, twin, expect in cases:
        print(f"--- {name} (expect {'PASS' if expect else 'FAIL'})")
        if compare(rt, twin, args) != expect:
            bad += 1
            print(f"selftest: {name} judged wrong")
    print("selftest PASS" if not bad else f"selftest FAIL ({bad})")
    return 1 if bad else 0


def main() -> int:
    """Run the comparison, or the self-test, and report each key."""
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("rt", type=Path, nargs="?", help="status file of the mrtk run replay")
    parser.add_argument("post", type=Path, nargs="?", help="status file of the mrtk post twin")
    parser.add_argument(
        "--min-share", type=float, default=0.02, help="share of a (system, slot) to be in use"
    )
    parser.add_argument("--min-count", type=int, default=30, help="records to be in use")
    parser.add_argument(
        "--tolerance", type=float, default=0.05, help="relative count difference allowed"
    )
    parser.add_argument(
        "--min-common", type=float, default=0.80, help="common epochs / epochs of the twin"
    )
    parser.add_argument(
        "--min-sys-coverage",
        type=float,
        default=0.90,
        help="share of the twin's used satellite-epochs the replay has, per system",
    )
    parser.add_argument(
        "--require-code", action="store_true", help="fail on a key in use without a code"
    )
    parser.add_argument("--selftest", action="store_true", help="run the gates on synthetic data")
    args = parser.parse_args()

    if args.selftest:
        args.require_code = True
        return selftest(args)
    if not args.rt or not args.post:
        parser.error("rt and post status files are required")
    read = lambda p: parse(p.read_text(encoding="ascii", errors="replace").splitlines())  # noqa: E731
    return 0 if compare(read(args.rt), read(args.post), args) else 1


if __name__ == "__main__":
    sys.exit(main())
