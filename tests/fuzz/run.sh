#!/bin/sh
# Run one decoder fuzz target with libFuzzer (docs/dev/fuzzing.md).
#
#   tests/fuzz/run.sh <target> [seconds] [jobs]
#
# Needs the "fuzz" preset built in build-fuzz/. The working corpus is kept in
# build-fuzz/corpus/<target> (the committed seeds in tests/fuzz/corpus/<target>
# are read, not written); crashing inputs go to build-fuzz/findings/<target>/.
# A crash does not stop the run, so one run collects several.
set -eu
target=$1
secs=${2:-300}
jobs=${3:-2}
root=$(cd "$(dirname "$0")/../.." && pwd)
bin=$root/build-fuzz/fuzz_$target
work=$root/build-fuzz/corpus/$target
out=$root/build-fuzz/findings/$target
mkdir -p "$work" "$out"
dict=$root/tests/fuzz/dict/$target.dict
[ -f "$dict" ] && set -- "-dict=$dict" || set --
exec "$bin" "$@" -fork="$jobs" -ignore_crashes=1 -ignore_timeouts=1 -ignore_ooms=1 \
    -max_total_time="$secs" -timeout=10 -rss_limit_mb=4096 \
    -artifact_prefix="$out/" "$work" "$root/tests/fuzz/corpus/$target"
