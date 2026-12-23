#!/usr/bin/env bash
# Offline gate for code and harness changes. Logs live under build/check.
# scripts/check.sh           Native tests and tools, Windows suites, plugin, loader and lint.
# scripts/check.sh --no-dll Native tests, tools, harness checks and handler lint.
# --rewrite remains an alias for older worktree commands.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# Linux builds the native tests with clang 18 under ASan and UBSan (scripts/xmake-linux.sh, COOP_SANITIZE=1: any
# report fails its suite); Windows (Git Bash) with the plugin's clang-cl in its own config (COOP_MSVC_TESTS=1).
# A shell used for an individual test build must not put the plugin in the test configuration.
unset COOP_MSVC_TESTS
HOST_OS=$(uname -s)
case "$HOST_OS" in
    MINGW*|MSYS*)
        native() { COOP_MSVC_TESTS=1 scripts/xmake-msvc.sh "$@"; }
        peer() { native build -j8 coop_peer; }
        PLATFORM=Windows NATIVE_CONFIG="build/windows-tests-config" BIN="build/windows/x64/debug" EXE=".exe" ;;
    *)
        native() { COOP_SANITIZE=1 scripts/xmake-linux.sh "$@"; }
        # The build the duo starts (common.py, PEER) is not the sanitized one.
        peer() { { configured build/linux-config || scripts/xmake-linux.sh f; } && scripts/xmake-linux.sh build -j8 coop_peer; }
        PLATFORM=Linux NATIVE_CONFIG="build/linux-sanitize-config" BIN="build/sanitize/linux/x86_64/debug" EXE="" ;;
esac
PY=scripts/py  # python3, or python in Git Bash

DLL=1
for argument in "$@"; do
    case "$argument" in
        --no-dll) DLL=0 ;;
        --rewrite) : ;;
        *) echo "unknown argument: $argument" >&2; exit 2 ;;
    esac
done
case "${COOP_SKYRIM_VERSION:-latest}" in
    latest|1.7.104) export COOP_SKYRIM_VERSION=1.7.104 ;;
    1.6.1170) ;;  # Only an explicit compatibility run selects the separate configuration.
    *) echo "Unknown runtime: $COOP_SKYRIM_VERSION" >&2; exit 2 ;;
esac

# Only Markdown or RE journals differ from origin/dev (committed, staged, unstaged or new): nothing to build or test.
docs_only() {
    local base files
    base="$(git merge-base HEAD origin/dev 2>/dev/null)" || return 1
    files="$( { git diff --name-only "$base"; git ls-files --others --exclude-standard; } | sort -u)"
    [[ -n "$files" ]] && ! grep -qvE '\.md$|^docs/re/journal/' <<< "$files"
}
if [[ "${CHECK_FORCE:-}" != 1 ]] && docs_only; then
    echo "check: only docs (.md, RE journals) changed since origin/dev; skipped (CHECK_FORCE=1 runs it all)"
    "$PY" scripts/check_layout.py --strict || exit $?
    "$PY" scripts/check_re.py
    exit $?
fi

LOGS="$ROOT/build/check"
mkdir -p "$LOGS" || exit 1
if [[ "$HOST_OS" == Linux ]]; then
    exec 9>"$LOGS/gate.lock" || exit 1
    flock -n 9 || { echo "A check is already running in this checkout." >&2; exit 1; }
fi
FAILED=()
START=$SECONDS

# A zero exit without a completed run (including a binary with no linked cases) cannot pass.
completed() {
    local name="$1" log="$2"
    [[ "$name" == "run "* ]] || return 0
    grep -Eq "^Gate $PLATFORM ${name#run } cases=[1-9][0-9]* assertions=[0-9]+ failed=0[[:space:]]*$" "$log" && return 0
    echo "$PLATFORM ${name#run } did not report a completed, nonempty run" >> "$log"
    return 1
}

# One step: its name when it starts, then its result; its output goes to build/check/<name>.log, shown only if it fails.
step() {
    local name="$1"; shift
    local log="$LOGS/${name// /-}.log"
    local begin=$SECONDS
    printf '  %-24s ...\n' "$name"
    if "$@" > "$log" 2>&1 < /dev/null && completed "$name" "$log"; then
        printf '  %-24s ok    %3ds\n' "$name" $((SECONDS - begin))
    else
        printf '  %-24s FAIL  %3ds  (%s)\n' "$name" $((SECONDS - begin)) "${log#"$ROOT"/}"
        # The failed checks or the compiler's errors, else the end of the log.
        if grep -q "CRT invalid parameter" "$log"; then
            grep -A33 "CRT invalid parameter" "$log"
        elif grep -qE "FAILED:|error:|never happened" "$log"; then
            grep -E -A6 "FAILED:|error:|never happened" "$log" | head -n 40
        else
            tail -n 40 "$log"
        fi | sed 's/^/      /'
        FAILED+=("$name")
    fi
    sed -n -E '/^Gate (Linux|Windows) /{ s/^Gate /      /; s/\r$//; p; }' "$log"
}

# xmake writes xmake.conf last, after the packages install; its folder is under the host's name.
configured() {
    compgen -G "$1/.xmake/*/*/xmake.conf" > /dev/null
}

finish() {
    if (( ${#FAILED[@]} )); then
        echo "check: FAILED (${FAILED[*]}) in $((SECONDS - START))s"
        exit 1
    fi
    echo "check: passed in $((SECONDS - START))s"
    exit 0
}

echo "check: offline suites, $COOP_SKYRIM_VERSION"
MSVC_CONFIG="build/msvc-config"
[[ ${COOP_SKYRIM_VERSION:-latest} == 1.6.1170 ]] && MSVC_CONFIG+="-1.6.1170"
if ! configured "$NATIVE_CONFIG"; then
    step "configure tests" native f
fi
if (( DLL )) && ! configured "$MSVC_CONFIG"; then
    step "configure Windows" scripts/xmake-msvc.sh f -m dev -y
fi
# An unconfigured build would wait minutes on its packages and then fail.
(( ${#FAILED[@]} )) && finish

for target in UnitTests HostAuthorityTests TPTests GameTests; do
    step "build $target" native build -j8 "$target"
    [[ " ${FAILED[*]-} " == *" build $target "* ]] && continue
    step "run $target" "$BIN/$target$EXE" -r coop -n "$PLATFORM $target" --use-colour no
    if [[ $target == GameTests ]]; then
        step "game requirements" "$PY" scripts/check_game_requirements.py "$BIN/$target$EXE"
    fi
done

if (( ! ${#FAILED[@]} )); then
    step "check sections" "$PY" scripts/check_sections.py "$LOGS"/run-{UnitTests,HostAuthorityTests,TPTests,GameTests}.log
fi
step "rewrite coverage" "$PY" scripts/rewrite_coverage.py --gate
step "build coop_peer" peer
step "build SaveTransferBench" native build -j8 SaveTransferBench
step "build UiWorkbench" native build -j8 UiWorkbench
if [[ " ${FAILED[*]-} " != *" build UiWorkbench "* ]]; then
    step "check UI fixtures" "$BIN/UiWorkbench$EXE" --check
fi

# The script tests' own duo home: never the machine's lock or run history.
export COOP_DUO_HOME="$LOGS/duo-home"
rm -rf "$COOP_DUO_HOME" && mkdir "$COOP_DUO_HOME"
# Some tests in test_skyrim_runtime explicitly switch to the other runtime.
script_tests() {
    local path
    local suites=()
    for path in scripts/test_*.py; do
        if [[ $path == scripts/test_skyrim_runtime.py && $COOP_SKYRIM_VERSION != 1.6.1170 ]]; then
            continue
        fi
        suites+=("$(basename "$path" .py)")
    done
    PYTHONPATH=scripts "$PY" -m unittest -q "${suites[@]}"
}
step "check scripts" script_tests
step "check harness" "$PY" -m unittest discover -s scripts/coop_harness -t scripts -p 'test*.py' -q
step "check Python" ruff check scripts
step "check scenario origins" "$PY" scripts/check_scenarios.py
step "check affected tags" "$PY" scripts/coop_test.py affected --check
step "check layout" "$PY" scripts/check_layout.py --strict
step "check copy ratchets" "$PY" scripts/check_copy_flag.py
step "check dialogue place" "$PY" scripts/check_dialogue_place.py
step "check RE notes" "$PY" scripts/check_re.py

if (( DLL )); then
    if [[ $HOST_OS == Linux && $COOP_SKYRIM_VERSION == 1.7.104 ]]; then
        step "Windows tests" scripts/check_windows_tests.sh
    fi
    step "build plugin" scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
    step "build loader" scripts/xmake-msvc.sh build -j8 SkyrimCoopLoader
    if [[ " ${FAILED[*]-} " != *" build plugin "* ]]; then
        step "check dead code" "$PY" scripts/dead_code.py
        step "plugin lint" "$PY" scripts/lint.py --rewrite-plugin
    fi
fi
if [[ $PLATFORM == Windows ]]; then
    step "handler lint" env COOP_MSVC_TESTS=1 "$PY" scripts/lint.py --rewrite
else
    step "handler lint" env COOP_SANITIZE=1 "$PY" scripts/lint.py --rewrite
fi
finish
