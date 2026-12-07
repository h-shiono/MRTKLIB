#!/usr/bin/env bash
# setup_worktree.sh
# Prepare a fresh checkout or `git worktree` for building and testing, and
# check that the pinned tools are there.  Run it from the root of the tree to
# set up; it changes nothing outside that tree unless --install is given.
#
# Why: a new worktree has no scripts/.venv and no build directory.  CMake then
# picks whatever python3 it finds, usually one without numpy, and every test
# that runs a Python check fails at once.  The formatters on PATH are often
# not the pinned versions, so a local format run disagrees with CI.
#
# Usage:
#   scripts/tools/setup_worktree.sh [--check] [--install] [--no-configure]
#
#   (default)       create scripts/.venv, configure build/ with that Python,
#                   copy the local files listed in .worktreeinclude from the
#                   main checkout, then run the checks
#   --check         only run the checks; create and change nothing
#   --install       also install the pinned formatters into ~/.local/bin
#                   (clang-format and ruff through uv, or through a venv of
#                   their own when there is no uv; taplo from its release,
#                   checksum verified, on Linux x86_64).  Without uv the
#                   Python environment is a plain venv as well.
#   --no-configure  skip the CMake configure step
#   --print-pins    print the pinned formatter versions and exit
#
# Exit status: 0 when every check passes, 1 otherwise.
set -u

CLANG_FORMAT_VERSION="21.1.6"
RUFF_VERSION="0.15.2"
TAPLO_VERSION="0.10.0"
# SHA-256 of the taplo release assets (immutable once published).
TAPLO_SHA256_LINUX_X86_64="8fe196b894ccf9072f98d4e1013a180306e17d244830b03986ee5e8eabeb6156"
MIN_FREE_GB=10

check_only=0
install=0
configure=1
for arg in "$@"; do
    case "$arg" in
    --check) check_only=1 ;;
    --install) install=1 ;;
    --no-configure) configure=0 ;;
    --print-pins)
        # One line per tool, for CI to compare with the other places that pin.
        echo "clang-format $CLANG_FORMAT_VERSION"
        echo "ruff $RUFF_VERSION"
        echo "taplo $TAPLO_VERSION $TAPLO_SHA256_LINUX_X86_64"
        exit 0
        ;;
    -h | --help)
        sed -n '2,27p' "$0" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
    *)
        echo "setup_worktree: unknown option: $arg" >&2
        exit 2
        ;;
    esac
done

root="$(git rev-parse --show-toplevel 2>/dev/null)" || {
    echo "setup_worktree: not inside a git work tree" >&2
    exit 2
}
cd "$root" || exit 2

# Tools installed by --install (and by uv) live in ~/.local/bin, which a fresh
# container does not have on PATH.
case ":$PATH:" in
*":$HOME/.local/bin:"*) local_bin_on_path=1 ;;
*)
    local_bin_on_path=0
    PATH="$HOME/.local/bin:$PATH"
    ;;
esac

failures=0
ok() { printf '  ok    %s\n' "$1"; }
bad() {
    printf '  FAIL  %s\n' "$1"
    failures=$((failures + 1))
}
note() { printf '  note  %s\n' "$1"; }

venv_python="$root/scripts/.venv/bin/python"

# ── set up ───────────────────────────────────────────────────────────────────
if [ "$check_only" -eq 0 ]; then
    echo "Setting up $root"

    # Local, gitignored files that a new worktree does not get from git.
    main_root="$(dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
    if [ "$main_root" != "$root" ] && [ -f "$root/.worktreeinclude" ]; then
        while IFS= read -r entry; do
            case "$entry" in '' | '#'*) continue ;; esac
            if [ -e "$main_root/$entry" ] && [ ! -e "$root/$entry" ] &&
                git -C "$main_root" check-ignore -q "$entry"; then
                mkdir -p "$(dirname "$root/$entry")"
                cp -R "$main_root/$entry" "$root/$entry" && note "copied $entry from the main checkout"
            fi
        done <"$root/.worktreeinclude"
    fi

    # Also when the environment is there but incomplete: an install that
    # failed half-way (no network, say) leaves a Python without the packages,
    # and the next run must finish the job, not skip it.
    if ! { [ -x "$venv_python" ] && "$venv_python" -c 'import numpy' 2>/dev/null; }; then
        if command -v uv >/dev/null 2>&1; then
            (cd "$root/scripts" && uv sync --quiet) || bad "uv sync in scripts/ failed"
        else
            # No uv (a bare container, for one): a plain venv with the
            # dependencies that scripts/pyproject.toml lists.
            deps="$(python3 -c 'import sys, tomllib
print("\n".join(tomllib.load(open(sys.argv[1], "rb"))["project"]["dependencies"]))' \
                "$root/scripts/pyproject.toml" 2>/dev/null)"
            if [ -n "$deps" ] && { [ -x "$venv_python" ] || python3 -m venv "$root/scripts/.venv" 2>/dev/null; }; then
                printf '%s\n' "$deps" | xargs "$venv_python" -m pip install --quiet --disable-pip-version-check ||
                    bad "pip install into scripts/.venv failed (run this script again to retry)"
            else
                bad "cannot create scripts/.venv: install uv (https://docs.astral.sh/uv/), or python3 >= 3.12 with the venv module"
            fi
        fi
    fi

    if [ "$configure" -eq 1 ] && [ -x "$venv_python" ]; then
        # Pin the interpreter: without this CMake may pick one without numpy.
        cmake --preset default -DPython3_EXECUTABLE="$venv_python" >/dev/null ||
            bad "cmake --preset default failed"
    fi

    if [ "$install" -eq 1 ]; then
        mkdir -p "$HOME/.local/bin"
        need=""
        clang-format --version 2>/dev/null | grep -q "$CLANG_FORMAT_VERSION" || need="$need clang-format==$CLANG_FORMAT_VERSION"
        ruff --version 2>/dev/null | grep -q "$RUFF_VERSION" || need="$need ruff==$RUFF_VERSION"
        if [ -n "$need" ]; then
            if command -v uv >/dev/null 2>&1; then
                for spec in $need; do
                    uv tool install --quiet --force "$spec" || bad "install of $spec failed"
                done
            else
                # No uv: a venv of its own (a system Python refuses pip
                # installs on current distributions), linked into ~/.local/bin.
                tools="${XDG_DATA_HOME:-$HOME/.local/share}/mrtklib-tools"
                # shellcheck disable=SC2086
                if python3 -m venv "$tools" 2>/dev/null && "$tools/bin/python" -m pip install --quiet --disable-pip-version-check $need; then
                    for t in clang-format ruff; do
                        [ -x "$tools/bin/$t" ] && ln -sf "$tools/bin/$t" "$HOME/.local/bin/$t"
                    done
                else
                    bad "install of$need failed (python3 -m venv + pip)"
                fi
            fi
        fi
        if ! taplo --version 2>/dev/null | grep -q "$TAPLO_VERSION"; then
            if [ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ]; then
                tmp="$(mktemp)"
                url="https://github.com/tamasfe/taplo/releases/download/$TAPLO_VERSION/taplo-linux-x86_64.gz"
                if curl -fsSL --retry 5 --retry-all-errors --retry-delay 3 -o "$tmp" "$url" &&
                    echo "$TAPLO_SHA256_LINUX_X86_64  $tmp" | sha256sum -c - >/dev/null; then
                    gunzip -c "$tmp" >"$HOME/.local/bin/taplo" && chmod +x "$HOME/.local/bin/taplo"
                else
                    bad "taplo download or checksum failed"
                fi
                rm -f "$tmp"
            else
                note "taplo $TAPLO_VERSION: install by hand on this platform (e.g. brew install taplo)"
            fi
        fi
    fi
fi

# ── checks ───────────────────────────────────────────────────────────────────
echo "Checking $root"

if [ -x "$venv_python" ]; then
    if "$venv_python" -c 'import numpy' 2>/dev/null; then
        ok "scripts/.venv has numpy ($("$venv_python" -c 'import numpy; print(numpy.__version__)'))"
    else
        bad "scripts/.venv has no numpy: run 'uv sync' in scripts/"
    fi
else
    bad "scripts/.venv is missing: run this script without --check"
fi

if [ -f build/CMakeCache.txt ]; then
    cached="$(sed -n 's/^Python3_EXECUTABLE:[A-Z]*=//p' build/CMakeCache.txt | head -n 1)"
    [ -n "$cached" ] || cached="$(sed -n 's/^_Python3_EXECUTABLE:[A-Z]*=//p' build/CMakeCache.txt | head -n 1)"
    if [ -n "$cached" ] && "$cached" -c 'import numpy' 2>/dev/null; then
        ok "build/ uses a Python with numpy ($cached)"
    else
        bad "build/ uses a Python without numpy (${cached:-none}): reconfigure with -DPython3_EXECUTABLE=$venv_python"
    fi
else
    note "build/ is not configured yet"
fi

# A formatter passes when the pinned version is on PATH, or when uvx can run
# it (uvx fetches the exact version on demand).
check_tool() {
    local name="$1" want="$2" have
    have="$("$name" --version 2>/dev/null | head -n 1)"
    case "$have" in
    *"$want"*) ok "$name $want" ;;
    *)
        if [ "$name" != taplo ] && command -v uvx >/dev/null 2>&1; then
            ok "$name $want via 'uvx $name@$want' (PATH has: ${have:-none})"
        else
            bad "$name $want not found (PATH has: ${have:-none}); run with --install"
        fi
        ;;
    esac
}
check_tool clang-format "$CLANG_FORMAT_VERSION"
check_tool ruff "$RUFF_VERSION"
check_tool taplo "$TAPLO_VERSION"

free_kb="$(df -Pk "$root" | awk 'NR==2 {print $4}')"
free_gb=$((free_kb / 1024 / 1024))
if [ "$free_gb" -ge "$MIN_FREE_GB" ]; then
    ok "disk: ${free_gb} GB free"
else
    bad "disk: only ${free_gb} GB free (a build plus the test data cache needs about ${MIN_FREE_GB} GB)"
fi

if [ "$local_bin_on_path" -eq 0 ] && [ -d "$HOME/.local/bin" ]; then
    note "$HOME/.local/bin is not on PATH: add it, or the formatters above are not found outside this script"
fi

if [ "$failures" -eq 0 ]; then
    echo "All checks passed."
    exit 0
fi
echo "$failures check(s) failed."
exit 1
