#!/usr/bin/env bash
# check_sim_overwrite.sh - The rules of `mrtk sim` for an output directory that is not empty.
#
# usage: check_sim_overwrite.sh <mrtk> <sim.toml> <work directory>
#
# A dataset directory holds the files of one run. A directory that holds
# anything is refused, so that files of an earlier run never mix with new ones;
# --overwrite removes the files that the manifest in it lists, and no other.
# A run that stops leaves a manifest with the status incomplete, which lists
# the files of the run, so --overwrite can replace what it left.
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
grep -q '"status": "complete"' "$dir/manifest.json" || fail "the manifest of a finished run is not complete"
grep -q '{"file": "obs/ST02.rnx", "sha256": "[0-9a-f]\{64\}"}' "$dir/manifest.json" || fail "the complete manifest has no hash of an output"

# the manifest names the build that wrote it, as `mrtk --version` does
git=$("$mrtk" --version 2>&1 | sed -n 's/.* git \([^ )]*\)).*/\1/p' | head -1)
[ -n "$git" ] || fail "no git description in mrtk --version"
grep -qF "\"git\": \"$git\"" "$dir/manifest.json" || fail "the manifest does not hold the git description $git"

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

# the same for a link to nothing, which no program can open for reading: it is
# an entry of the directory, and writing to it would create the file it names
ln -s "$work/elsewhere.rnx" "$dir/obs/ST03.rnx"
refused "not listed in the manifest" --stations ST03 --overwrite
[ -f "$dir/obs/ST01.rnx" ] && [ -f "$dir/manifest.json" ] || fail "a refused --overwrite removed files"
[ ! -e "$work/elsewhere.rnx" ] || fail "a refused --overwrite wrote through a link"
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

# A run that stops before its end: a limit on the size of a file ends it while
# it writes a table or an observation file (the manifest is smaller than the
# limit, which is 32 or 64 KiB depending on the shell).
part=$work/stopped
if (ulimit -c 0; ulimit -f 64; "$mrtk" sim "$conf" --output "$part" 2> "$err"); then
    fail "a run with a limit on the file size finished"
fi
grep -q '"status": "incomplete"' "$part/manifest.json" || fail "a run that stopped left no incomplete manifest"
grep -q '"obs/ST03.rnx"' "$part/manifest.json" || fail "the incomplete manifest does not list the files of the run"
grep -q '"outputs": \[\]' "$part/manifest.json" || fail "the incomplete manifest holds hashes of outputs"
[ ! -e "$part/obs/ST03.rnx" ] || fail "the run was not stopped before its last file"
if "$mrtk" sim "$conf" --output "$part" 2> "$err"; then
    fail "an incomplete dataset was written over without --overwrite"
fi
"$mrtk" sim "$conf" --output "$part" --overwrite || fail "--overwrite on an incomplete dataset"
"$mrtk" sim "$conf" --output "$work/whole" || fail "reference run"
diff -r "$work/whole" "$part" || fail "the dataset written over an incomplete one differs from a new one"

# a file left by a run that stopped while it wrote a manifest is not a file of the user
rm -rf "$part"
mkdir -p "$part"
echo x > "$part/manifest.json.tmp"
"$mrtk" sim "$conf" --stations ST01 --output "$part" || fail "a directory with only manifest.json.tmp was refused"
[ ! -e "$part/manifest.json.tmp" ] || fail "manifest.json.tmp was left"

# nor is a link of that name: the link goes, and the file it names is not written
rm -rf "$part"
mkdir -p "$part"
echo keep > "$work/linked.txt"
ln -s "$work/linked.txt" "$part/manifest.json.tmp"
"$mrtk" sim "$conf" --stations ST01 --output "$part" || fail "a directory with a link named manifest.json.tmp was refused"
[ "$(cat "$work/linked.txt")" = keep ] || fail "the manifest was written through the link manifest.json.tmp"
[ -f "$part/manifest.json" ] && [ ! -L "$part/manifest.json" ] || fail "the manifest is not a file of its own"
grep -q '"status": "complete"' "$part/manifest.json" || fail "the run with the link did not finish"

echo PASS
