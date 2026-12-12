#!/usr/bin/env bash
# Run the Windows test binaries from Linux against the plugin's static CRT. No game or Steam process.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
proton=$(PYTHONPATH=scripts python3 -c 'from coop_harness.common import PROTON; print(PROTON)')
wine="$proton/files/bin/wine64"
if [[ ! -x "$wine" ]]; then
    echo "Missing $wine. Set SKYRIM_PROTON_DIR to a Proton installation." >&2
    exit 1
fi
export COOP_MSVC_TESTS=1
if [[ ! -f build/windows-tests-config/.xmake/linux/x86_64/xmake.conf ]]; then
    scripts/xmake-msvc.sh f --sdk="$PWD/build/toolchains/winsysroot" --skyrim_version=1.7.104
fi
suites=(UnitTests GameTests HostAuthorityTests TPTests)
for suite in "${suites[@]}"; do
    scripts/xmake-msvc.sh build -j"${JOBS:-8}" "$suite"
done

export WINEPREFIX="$PWD/build/wine-msvc-tests" WINEARCH=win64 WINEDEBUG=-all
export WINEDLLOVERRIDES="mscoree,mshtml=;winedbg.exe=d" WINEESYNC=0 WINEFSYNC=0
export PATH="$proton/files/bin:$PATH" LD_LIBRARY_PATH="$proton/files/lib64:$proton/files/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
for suite in "${suites[@]}"; do
    echo "$suite"
    "$wine" "build/windows/x64/debug/$suite.exe" -r compact
done
