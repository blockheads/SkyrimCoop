#!/usr/bin/env bash
# The gate every change passes (docs/design/testing.md, tiers 1-2): build and run the native tests (sanitized), build
# the plugin, dead code and lint (docs/design/lint.md). About 2-4 minutes in a worktree (skipped when only .md files
# changed); the pre-push hook (scripts/hooks/pre-push) runs it. Configures xmake first if this checkout never has.
#   scripts/check.sh            # everything
#   scripts/check.sh --rewrite  # partial gameplay suites, also under Proton on Linux
#   scripts/check.sh --no-dll   # the native tests only (no Windows toolchain)
# Skyrim's scenarios are not part of it: run the affected ones before a feature push (coop_test.py scenario).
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
        PLATFORM=Windows NATIVE_CONFIG="build/windows-tests-config" BIN="build/windows/x64/debug" EXE=".exe" ;;
    *)
        native() { COOP_SANITIZE=1 scripts/xmake-linux.sh "$@"; }
        PLATFORM=Linux NATIVE_CONFIG="build/linux-sanitize-config" BIN="build/sanitize/linux/x86_64/debug" EXE="" ;;
esac
PY=scripts/py  # python3, or python in Git Bash

DLL=1
REWRITE=0
for argument in "$@"; do
    case "$argument" in
        --no-dll) DLL=0 ;;
        --rewrite) REWRITE=1 ;;
        *) echo "unknown argument: $argument" >&2; exit 2 ;;
    esac
done

if (( REWRITE && DLL )); then
    case "${COOP_SKYRIM_VERSION:-latest}" in
        latest|1.7.104) export COOP_SKYRIM_VERSION=1.7.104 ;;
        *) echo "The rewrite gate supports Steam 1.7.104 only. Use the separate full gate for legacy builds." >&2; exit 2 ;;
    esac
fi

# Only Markdown or RE journals differ from origin/dev (committed, staged, unstaged or new): nothing to build or test.
docs_only() {
    local base files
    base="$(git merge-base HEAD origin/dev 2>/dev/null)" || return 1
    files="$( { git diff --name-only "$base"; git ls-files --others --exclude-standard; } | sort -u)"
    [[ -n "$files" ]] && ! grep -qvE '\.md$|^docs/re/journal/' <<< "$files"
}
if (( ! REWRITE )) && [[ "${CHECK_FORCE:-}" != 1 ]] && docs_only; then
    echo "check: only docs (.md, RE journals) changed since origin/dev; skipped (CHECK_FORCE=1 runs it all)"
    "$PY" scripts/check_re.py  # the RE notes' check is quick and docs are what it checks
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
    if (( ! REWRITE )) && [[ "$name" == "run GameTests" ]]; then
        return 0  # game_tests checks every shard against the list.
    fi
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
        local summary=""
        if ! (( REWRITE )); then summary=$(grep -E "^All tests passed" "$log" | tail -n 1); fi
        printf '  %-24s ok    %3ds  %s\n' "$name" $((SECONDS - begin)) "$summary"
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
    if (( REWRITE )); then
        sed -n -E '/^Gate (Linux|Windows) /{ s/^Gate /      /; s/\r$//; p; }' "$log"
    fi
}

# GameTests in shards at once, each on its own test time (docs/design/testing.md, Test time). Each shard has its own
# ports (the Steam flows' loopback enet); it fails if a shard fails or a case did not run.
SHARDS=8
game_tests() {
    local binary="$BIN/GameTests$EXE" dir="$LOGS/GameTests" pids=() failed=0 shard
    rm -rf "$dir" && mkdir -p "$dir"
    # Catch2 reads a comma in a name as "or": escaped, as are brackets and backslashes.
    "$binary" --list-test-names-only | grep . | sed 's/[],[\\]/\\&/g' \
        | awk -v dir="$dir" -v n="$SHARDS" '{ print > (dir "/" (NR % n) ".cases") }'
    if ! compgen -G "$dir/*.cases" > /dev/null; then
        echo "GameTests listed no cases"
        return 1
    fi
    for shard in "$dir"/*.cases; do
        GAMETESTS_PORT=$((21578 + 16 * $(basename "$shard" .cases))) \
            "$binary" --input-file "$shard" > "${shard%.cases}.log" 2>&1 &
        pids+=($!)
    done
    for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
    local listed ran
    listed=$(cat "$dir"/*.cases | wc -l)
    ran=$(cat "$dir"/*.log | grep -oE "in [0-9]+ test cases?|test cases: +[0-9]+" | grep -oE "[0-9]+" | awk '{ s += $1 } END { print s + 0 }')
    if (( failed )); then
        cat "$dir"/*.log
        return 1
    fi
    if (( ran != listed )); then
        echo "ran ${ran:-0} of $listed cases"
        return 1
    fi
    cat "$dir"/*.log | grep -oE "[0-9]+ assertions" | grep -oE "[0-9]+" | awk '{ s += $1 } END { print s + 0 }' \
        | xargs -I{} echo "All tests passed ({} assertions in $ran test cases, $SHARDS shards)"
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

if (( REWRITE )); then
    echo "check: handler rewrite, partial gameplay suites"
else
    echo "check: tiers 1-2"
fi
MSVC_CONFIG="build/msvc-config"
[[ ${COOP_SKYRIM_VERSION:-latest} == 1.6.1170 ]] && MSVC_CONFIG+="-1.6.1170"
if ! configured "$NATIVE_CONFIG"; then
    step "configure tests" native f
elif (( REWRITE )) && [[ $PLATFORM == Windows ]]; then
    step "configure tests" native f -c
fi
if (( DLL )) && ! configured "$MSVC_CONFIG"; then
    step "configure Windows" scripts/xmake-msvc.sh f -m dev -y
fi
# An unconfigured build would wait minutes on its packages and then fail.
(( ${#FAILED[@]} )) && finish

for target in UnitTests HostAuthorityTests TPTests GameTests; do
    step "build $target" native build -j8 "$target"
    [[ " ${FAILED[*]-} " == *" build $target "* ]] && continue
    if [[ $target == GameTests ]] && (( ! REWRITE )); then
        step "run $target" game_tests
    else
        step "run $target" "$BIN/$target$EXE" -r coop -n "$PLATFORM $target" --use-colour no
        if [[ $target == GameTests ]]; then
            step "game requirements" "$PY" scripts/check_game_requirements.py "$BIN/$target$EXE"
        fi
    fi
done
check_layers() {
    step "check layout" "$PY" scripts/check_layout.py --strict
    step "check copy ratchets" "$PY" scripts/check_copy_flag.py
    step "check copy rules" "$PY" -m unittest discover -s scripts -p test_copy_rules.py
    step "check layout rule" "$PY" -m unittest discover -s scripts -p test_check_layout.py
    step "check lint script" "$PY" -m unittest discover -s scripts -p test_lint.py
}
if (( REWRITE )); then
    step "check native pair observations" "$PY" -m unittest discover -s scripts -p test_native_pairs.py
    if (( DLL )); then
        if [[ "$HOST_OS" == Linux ]]; then
            step "Windows tests" scripts/check_windows_tests.sh
        fi
        step "build plugin" scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
        step "build loader" scripts/xmake-msvc.sh build -j8 SkyrimCoopLoader
        step "plugin lint" "$PY" scripts/lint.py --rewrite-plugin
    fi
    check_layers
    if [[ $PLATFORM == Windows ]]; then
        step "handler lint" env COOP_MSVC_TESTS=1 "$PY" scripts/lint.py --rewrite
    else
        step "handler lint" env COOP_SANITIZE=1 "$PY" scripts/lint.py --rewrite
    fi
    finish
fi

step "build coop_peer" native build -j8 coop_peer  # the scenarios' stand-in game: built so it cannot rot
step "build SaveTransferBench" native build -j8 SaveTransferBench
step "check harness lifecycle" "$PY" -m unittest discover -s scripts -p test_coop_harness.py
step "check Skyrim runtimes" "$PY" -m unittest discover -s scripts -p test_skyrim_runtime.py
step "check harness comparisons" "$PY" -m unittest discover -s scripts -p test_world_diff.py
step "check late-save baseline" "$PY" -m unittest discover -s scripts -p test_late_baseline.py
step "check ragdoll comparisons" "$PY" -m unittest discover -s scripts -p test_ragdoll_trace.py
step "check collision metrics" "$PY" -m unittest discover -s scripts -p test_collision_metrics.py
step "check gate configure" "$PY" -m unittest discover -s scripts -p test_check.py
step "check repro MCP" "$PY" -m unittest discover -s scripts -p test_coop_mcp.py
step "check scenario origins" "$PY" scripts/check_scenarios.py
step "check affected tags" "$PY" scripts/coop_test.py affected --check
check_layers
step "check dialogue place" "$PY" scripts/check_dialogue_place.py
step "check dialogue place rule" "$PY" -m unittest discover -s scripts -p test_dialogue_place.py
# ruff is one of the scripts' packages (pyproject.toml); missing, the step fails rather than skipping.
if command -v ruff > /dev/null; then step "check Python" ruff check scripts
else step "check Python" bash -c 'echo "ruff not installed: python3 -m pip install ruff (or uv tool install ruff)"; exit 1'; fi
step "check stack walks" "$PY" -m unittest discover -s scripts -p test_stack_walk.py
step "check IDA hooks" "$PY" -m unittest discover -s scripts -p 'test_ida_hook.py'
step "check RE notes" bash -c "$PY -m unittest discover -s scripts -p test_check_re.py && $PY scripts/check_re.py"
step "build UiWorkbench" native build -j8 UiWorkbench
if [[ " ${FAILED[*]-} " != *" build UiWorkbench "* ]]; then
    step "check UI fixtures" "$BIN/UiWorkbench$EXE" --check
fi
if (( DLL )); then
    step "build plugin" scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
    if [[ " ${FAILED[*]-} " != *" build plugin "* ]]; then
        step "check dead code" "$PY" scripts/dead_code.py
    fi
    # clang-tidy and the AST rules on the changed files (cached clean ones skipped); reads both builds' commands.
    step "lint" "$PY" scripts/lint.py
fi

finish
