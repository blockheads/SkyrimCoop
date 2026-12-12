#!/usr/bin/env bash
# Linux only. Exercise the plugin's static CRT without Steam, Skyrim or a game prefix.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if [[ $(uname -s) != Linux ]]; then
    echo "Run scripts/check.sh --rewrite in Git Bash to run the Windows suites natively." >&2
    exit 2
fi
case "${COOP_SKYRIM_VERSION:-latest}" in
    latest|1.7.104) export COOP_SKYRIM_VERSION=1.7.104 ;;
    *) echo "The Windows test gate supports Steam 1.7.104 only." >&2; exit 2 ;;
esac

# Read just the path setting. Importing the harness also looks for game installations and packs.
proton=$(PYTHONPATH=scripts python3 -B -c 'from local_paths import STEAM_LIBRARY, setting
print(setting("SKYRIM_PROTON_DIR", STEAM_LIBRARY / "Proton 10.0"))')
wine="$proton/files/bin/wine64"
if [[ ! -f "$wine" || ! -x "$wine" ]]; then
    echo "Missing $wine. Set SKYRIM_PROTON_DIR to the Proton directory containing files/bin/wine64." >&2
    echo "For native checks alone use scripts/check.sh --rewrite --no-dll." >&2
    exit 1
fi

out="$PWD/build/windows-tests"
logs="$PWD/build/check/windows"
mkdir -p "$logs"
# Share check.sh's lock across configuration, building and running. Reuse its open descriptor when nested.
lock="$PWD/build/check/gate.lock"
if [[ ! /dev/fd/9 -ef "$lock" ]]; then
    exec 9>"$lock"
fi
flock -n 9 || { echo "A check is already running in this checkout." >&2; exit 1; }

export COOP_MSVC_TESTS=1
# Discard stale SDK, runtime and instrumentation options. Keep the object tree for incremental builds.
scripts/xmake-msvc.sh f -c --sdk="$PWD/build/toolchains/winsysroot" -o "$out"
suites=(UnitTests HostAuthorityTests TPTests GameTests)
failed=0
for suite in "${suites[@]}"; do
    echo "Building Windows $suite"
    log="$logs/$suite.log"
    if ! scripts/xmake-msvc.sh build -j"${JOBS:-8}" "$suite" > "$log" 2>&1; then
        cat "$log"
        failed=1
        continue
    fi
    exe="$out/windows/x64/debug/$suite.exe"
    if [[ ! -s "$exe" ]]; then
        echo "Windows $suite built without the expected executable at $exe. See $log." >&2
        failed=1
        continue
    fi
    echo "Running Windows $suite"
    # Close the lock descriptor before Wine starts any long-lived helper processes.
    status=0
    timeout -k 10s 5m env -u WINELOADER -u WINESERVER \
        WINEPREFIX="$PWD/build/wine-msvc-tests" WINEARCH=win64 WINEDEBUG=-all \
        WINEDLLOVERRIDES="mscoree,mshtml=;winedbg.exe=d" WINEESYNC=0 WINEFSYNC=0 \
        PATH="$proton/files/bin:$PATH" \
        LD_LIBRARY_PATH="$proton/files/lib64:$proton/files/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
        "$wine" "$exe" -r coop -n "Windows $suite" --use-colour no \
        9>&- >> "$log" 2>&1 || status=$?
    if (( status )); then
        echo "Windows $suite exited $status ($log)" >&2
        tail -n 60 "$log"
        failed=1
        continue
    fi
    if ! grep -E "^Gate Windows $suite cases=[1-9][0-9]* assertions=[0-9]+ failed=0[[:space:]]*$" "$log"; then
        echo "Windows $suite did not report a completed, nonempty run ($log)" >&2
        tail -n 60 "$log"
        failed=1
    fi
done
exit "$failed"
