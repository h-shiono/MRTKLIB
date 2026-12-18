#!/usr/bin/env bash
# check_sim_overwrite.sh - The rules of `mrtk sim` for an output directory that is not empty.
#
# usage: check_sim_overwrite.sh <mrtk> <sim.toml> <work directory>
#
# A dataset directory holds the files of one run. A directory that holds
# anything is refused, so that files of an earlier run never mix with new ones;
# --overwrite removes the files that the manifest in it lists, and no other.
set -u

mrtk=$1
conf=$2
work=$3
dir=$work/out
err=$work/stderr.txt

rm -rf "$work"
mkdir -p "$work"

fail() {
    echo "FAIL: $1"
    [ -f "$err" ] && cat "$err"
    exit 1
}
# run mrtk sim with the given options; it must fail with the given message
refused() {
    local message=$1
    shift
    if "$mrtk" sim "$conf" --output "$dir" "$@" 2> "$err"; then
        fail "not refused: $*"
    fi
    grep -qF "$message" "$err" || fail "no message '$message' for: $*"
}

"$mrtk" sim "$conf" --stations ST01,ST02 --output "$dir" || fail "first run"
cp "$dir/manifest.json" "$work/manifest.first"

refused "is not empty" --stations ST01
cmp -s "$dir/manifest.json" "$work/manifest.first" || fail "a refused run changed the manifest"
[ -f "$dir/obs/ST02.rnx" ] || fail "a refused run removed a file"

# --overwrite: the files of the old manifest go, a file of the user stays
echo keep > "$dir/notes.txt"
"$mrtk" sim "$conf" --stations ST01 --output "$dir" --overwrite || fail "--overwrite"
[ -f "$dir/notes.txt" ] || fail "--overwrite removed a file that the manifest does not list"
[ -f "$dir/obs/ST01.rnx" ] || fail "--overwrite did not write ST01"
[ ! -e "$dir/obs/ST02.rnx" ] || fail "--overwrite left a file of the old manifest"
grep -q '"stations": \["ST01"\]' "$dir/manifest.json" || fail "the manifest is not the one of the new run"

# a file that the run would write and that the manifest does not list
echo x > "$dir/obs/ST03.rnx"
refused "not listed in the manifest" --stations ST03 --overwrite
[ -f "$dir/obs/ST01.rnx" ] && [ -f "$dir/manifest.json" ] || fail "a refused --overwrite removed files"
rm "$dir/obs/ST03.rnx"

# a manifest that lists a file outside the dataset
cp "$dir/manifest.json" "$work/manifest.good"
sed 's|"stations.csv"|"../stations.csv"|' "$work/manifest.good" > "$dir/manifest.json"
refused "not a manifest that mrtk sim wrote" --stations ST01 --overwrite
[ -f "$dir/obs/ST01.rnx" ] || fail "a refused --overwrite removed files"

# no manifest: nothing says which files belong to a dataset
rm "$dir/manifest.json"
refused "has no manifest.json" --stations ST01 --overwrite
[ -f "$dir/obs/ST01.rnx" ] || fail "a refused --overwrite removed files"

# an empty directory needs no --overwrite, and --overwrite accepts one
rm -rf "$dir"
mkdir -p "$dir"
"$mrtk" sim "$conf" --stations ST01 --output "$dir" --overwrite || fail "--overwrite on an empty directory"

echo PASS
