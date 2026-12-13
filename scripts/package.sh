#!/usr/bin/env bash
# One MO2-installable archive of the mod in build/package, its symbols beside it (docs/design/testing.md, Player package).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
# Xmake's source globs also pick up ignored files and leftovers from a branch switch.
untracked="$(git ls-files --others -- Code/{adapters,base,common,encoding,engine,hooks,network,plugin,sync,ui_models}/'*.cpp')"
if [[ -n "$untracked" ]]; then
    printf 'Untracked C++ files in player source folders\n%s\n' "$untracked" >&2
    exit 1
fi
T="$ROOT/build/toolchains"
[[ -d "$T/msvc-bin" ]] || "$ROOT/scripts/toolchain/setup_msvc_toolchain.sh"
export PATH="$T/msvc-bin:$PATH"
VERSION="$(python3 -c 'import sys; sys.path.insert(0, "scripts"); from skyrim_runtime import runtime_version; print(runtime_version().removesuffix(".0"))')"
export XMAKE_CONFIGDIR="$ROOT/build/package-config-$VERSION"
xmake f -P "$ROOT" -p windows -a x64 --toolchain=clang-cl --sdk="$T/winsysroot" -m dev --test_harness=n --profiler=n \
    --skyrim_version="$VERSION" -o "build/package-build/$VERSION" -y >/dev/null
xmake build -P "$ROOT" -j8 SkyrimCoopPlugin
python3 - "$ROOT" "$(git describe --tags --always --dirty)" "$(git rev-parse --short HEAD)" "$VERSION" <<'EOF'
import re, shutil, sys, zipfile
from pathlib import Path

root, version, commit = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
runtime = sys.argv[4]
built = root / f"build/package-build/{runtime}/windows/x64/dev"
dll = built / "SkyrimCoop.dll"
binary = dll.read_bytes()
if b"SkyrimCoopHotReload" in binary:
    sys.exit(f"{dll} has the test harness: the package needs --test_harness=n")
if b"Tracy Profiler" in binary:
    sys.exit(f"{dll} has the profiler: the package needs --profiler=n")
if str(Path.home()).encode() in binary:
    sys.exit(f"{dll} names this machine's home folder: not for a public release")
ui = root / "Code/plugin/Ui/assets"
# Paths relative to Data/ (MO2's mod root); the documents live in the plugin's own folder, not loose in Data.
docs = "SKSE/Plugins/SkyrimCoop"
files = {
    "SKSE/Plugins/SkyrimCoop.dll": dll,
    "SkyrimCoopStart.esp": root / "assets/SkyrimCoopStart.esp",
    f"{docs}/INSTALL.md": root / "docs/install.md",
    f"{docs}/playtest.md": root / "docs/playtest.md",
    f"{docs}/LICENSE": root / "LICENSE",
    f"{docs}/NOTICE": root / "NOTICE",
}
# Third-party licenses: the packages' (Code/external/licenses) and the vendored code's (beside it).
external = root / "Code/external"
for source in (external / "licenses").glob("*.txt"):
    files[f"{docs}/licenses/{source.name}"] = source
for source in external.glob("*/LICENSE*"):
    files[f"{docs}/licenses/{source.parent.name}.txt"] = source
# Each package xmake.lua requires needs its license, but those only the native tests or the profiler use.
NOT_SHIPPED = {"catch2", "glfw", "stb", "tracy"}
lua = re.sub(r"--[^\n]*", "", (root / "xmake.lua").read_text())
required = {name for call in re.findall(r"add_requires\(([^)]*)\)", lua) for name in re.findall(r'"([\w-]+)[ "]', call)}
if missing := sorted(name for name in required - NOT_SHIPPED if not (external / f"licenses/{name}.txt").exists()):
    sys.exit(f"no license in Code/external/licenses for {', '.join(missing)}")
# The UI's fixtures are its tests' inputs (scripts/check-ui.sh), not the game's.
for source in ui.rglob("*"):
    if source.is_file() and "fixtures" not in source.relative_to(ui).parts:
        files[f"SKSE/Plugins/SkyrimCoop/ui/{source.relative_to(ui).as_posix()}"] = source


def write(out, contents):
    # Sorted entries with fixed dates and modes: the same files make the same zip.
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for name in sorted(contents):
            entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            entry.external_attr = 0o644 << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(entry, contents[name].read_bytes())
    print(f"{out} ({out.stat().st_size // 1024} KB, {len(contents)} files)")


# A tag such as archive/audio-watch is a build id, never an output directory.
label = re.sub(r"[^A-Za-z0-9._+-]+", "-", version)
out = root / f"build/package/SkyrimCoop-{label}-skyrim-{runtime}.zip"
out.parent.mkdir(parents=True, exist_ok=True)
write(out, files)
symbols = out.parent / f"{out.stem}-symbols"
symbols.mkdir(exist_ok=True)
for name in ("SkyrimCoop.dll", "SkyrimCoop.pdb"):
    shutil.copy2(built / name, symbols / name)
(symbols / "BUILD").write_text(commit + "\n")
(symbols / "RUNTIME").write_text(runtime + "\n")
print(f"symbols in {symbols}")
EOF
