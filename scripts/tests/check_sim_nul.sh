#!/usr/bin/env bash
# check_sim_nul.sh - `mrtk sim` refuses a NUL character in the files that it parses.
#
# usage: check_sim_nul.sh <mrtk> <sim.toml> <work directory>
#
# The parsers work on C strings, so a NUL character would end the text where it
# stands, and nothing after it would be checked: a key that the specification
# does not have, or the rest of a station label. The files with the character
# are made here, so that no file with one is stored. The escape of the
# character in the configuration file has its cases in tests/data/sim/reject.
set -u

mrtk=$1
conf=$2
work=$3
err=$work/stderr.txt

rm -rf "$work"
mkdir -p "$work"

fail() {
    echo "FAIL: $1"
    [ -f "$err" ] && cat "$err"
    exit 1
}
# run mrtk sim on a configuration; it must fail with the given message and write nothing
refused() {
    if "$mrtk" sim "$1" --output "$work/out" 2> "$err"; then
        fail "not refused: $1"
    fi
    grep -qF "$2" "$err" || fail "no message '$2' for $1"
    [ ! -e "$work/out" ] || fail "a refused run wrote to the output directory"
}

# after the last key: without the check the file would end there, unknown key and all
{ cat "$conf"; printf '\0sead = 1\n'; } > "$work/nul.toml"
refused "$work/nul.toml" "the configuration file holds a NUL character"

# in the last field of the last row of the station file, which has no newline:
# fgets() would return the row without what follows the character
stations=$(sed -n 's/^file = "\(.*\)"$/\1/p' "$conf")
[ -f "$stations" ] || fail "no station file in $conf"
{ cat "$stations"; printf 'ST99,-3957199.0,3310205.0,3737715.0,ANT,RCV,a\0b'; } > "$work/stations.csv"
sed "s|^file = \".*\"$|file = \"$work/stations.csv\"|" "$conf" > "$work/stations.toml"
refused "$work/stations.toml" "the station file holds a NUL character"

# the escape after an escaped backslash, and in a string of several lines
{ echo 'scenario = "a\\\u0000b"'; cat "$conf"; } > "$work/three.toml"
refused "$work/three.toml" "the escape of a NUL character"
{ printf 'scenario = """\na\\\n  \\U00000000b"""\n'; cat "$conf"; } > "$work/lines.toml"
refused "$work/lines.toml" "the escape of a NUL character"

# a backslash followed by u0000 is six characters, not the escape: accepted, and copied as it is
{ echo 'scenario = "a\\u0000b \\\\U00000000"'; cat "$conf"; } > "$work/plain.toml"
"$mrtk" sim "$work/plain.toml" --stations ST01 --output "$work/out" 2> "$err" || fail "an escaped backslash before u0000 was refused"
grep -qF '"scenario": "a\\u0000b \\\\U00000000"' "$work/out/manifest.json" || fail "the scenario is not the one of the file"

echo PASS
