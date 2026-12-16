#!/usr/bin/env python3
"""Installs the package (scripts/package.sh) with its requirements (build/runtime-vendor: SKSE, Address Library,
USSEP, Alternate Start) into a clean game folder with a new Proton prefix, as docs/install.md describes, and boots it
through SKSE. A player build has no test harness, so this is a boot check read from the plugin's log.
Run it with `scripts/duo.py run -- python3 scripts/package_check.py [ZIP]` (the shared duo display)."""
import os
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

# What a clean game must not have: SKSE, its plugins, ours, the vendor mods, our old launcher.
OURS = ("Debug.log", "Logs", "SKSE", "Scripts", "SkyrimCoop", "SkyrimCoopStart.esp", "SkyrimCoopLauncher.exe",
        "SkyrimSELauncher.bethesda.exe", "unofficial skyrim special edition patch", "alternate start - live another life",
        ".skyrim-mod-sync")
PLUGINS = ["*unofficial skyrim special edition patch.esp", "*alternate start - live another life.esp", "*SkyrimCoopStart.esp"]


def hardlink(source, dest):
    # Replace the directory entry so that the Steam or vendor file behind it stays intact.
    Path(dest).unlink(missing_ok=True)
    os.link(os.path.realpath(source), dest)


def link_tree(source, dest):
    """Hardlinks (the Steam library and build/ share a drive)."""
    if source.is_dir():
        shutil.copytree(source, dest, copy_function=hardlink, symlinks=False, dirs_exist_ok=True)
    else:
        hardlink(source, dest)


def clean_game(steam, game):
    """The Steam install's files, without SKSE, its plugins or anything of ours."""
    if game.exists():
        shutil.rmtree(game)
    (game / "Data").mkdir(parents=True)
    for source in steam.iterdir():
        if source.name != "Data" and not source.name.startswith(OURS) and not source.name.startswith("skse64"):
            link_tree(source, game / source.name)
    for source in (steam / "Data").iterdir():
        if not source.name.startswith(OURS):
            link_tree(source, game / "Data" / source.name)


def install(package, vendor, game, load_order):
    """Install the requirements and player archive in the same order as docs/install.md."""
    for source in vendor.iterdir():
        if source.name == "Data":
            link_tree(source, game / "Data")
        elif source.name.startswith("skse64_") and source.suffix in (".dll", ".exe"):
            hardlink(source, game / source.name)
    with tempfile.TemporaryDirectory(dir=game.parent) as stage, zipfile.ZipFile(package) as archive:
        archive.extractall(stage)
        link_tree(Path(stage), game / "Data")
    load_order.parent.mkdir(parents=True, exist_ok=True)
    load_order.write_text("\n".join(PLUGINS) + "\n")


def main():
    os.environ["COOP_DUO_USER"] = ""  # a player's install: this user's Steam, not the duo's (common.DUO_USER)
    from coop_harness import Session
    from coop_harness.game import Game
    from coop_harness.common import ROOT, STEAM_GAME, RUNTIME, PROTON, RUNTIME_VENDOR
    from coop_harness.errors import TestFailure
    from coop_harness.utilities import log

    ct = Session()

    home = ROOT / "build/clean-install"
    game = home / "game"
    package = Path(sys.argv[1]) if len(sys.argv) > 1 else max(
        (p for p in (ROOT / "build/package").glob("SkyrimCoop-*.zip") if not p.stem.endswith("-full")),
        key=lambda path: path.stat().st_mtime)
    ct.host = Game("", install=game, prefix=home / "prefix", display=":99")
    ct.games = (ct.host, ct.guest)
    if ct.prefix_processes():
        raise TestFailure("the clean-install prefix is already in use")
    if ct.host.prefix.exists():
        shutil.rmtree(ct.host.prefix)
    clean_game(STEAM_GAME, game)
    ct.prepare_prefix(bundled_start=False)
    install(package, RUNTIME_VENDOR, game, ct.load_order_file())

    ct.ensure_virtual_display()
    env = {key: value for key, value in ct.game_env().items()
           if key not in ("SKYRIMCOOP_UI_DIR", "SKYRIMCOOP_LOG_LEVEL", "SKYRIMCOOP_NO_CRASH_REPORTS")}
    plugin_log = game / "Data/SKSE/Plugins/logs/tp_client.log"
    log(f"Booting {package.name} from {game} through skse64_loader.exe")
    command = [str(RUNTIME / "run"), "--", str(PROTON / "proton"), "waitforexitandrun", str(game / "skse64_loader.exe")]
    with (home / "proton.log").open("w") as output:
        loader = subprocess.Popen(command, env=env, cwd=game, stdout=output, stderr=subprocess.STDOUT,
                                  start_new_session=True)
    try:
        ui = ct.wait_for("the plugin's UI is ready", lambda: plugin_log.exists() and next(
            (line for line in plugin_log.read_text(errors="replace").splitlines() if "UI: RmlUi" in line), None), 240, loader)
        log(ui)
        installed = str(game / "Data/SKSE/Plugins/SkyrimCoop/ui")
        if not ui.rstrip().replace("\\", "/").endswith(installed):
            raise TestFailure(f"the UI does not come from the installed files ({installed})")
        time.sleep(30)  # the main menu, and any late failure
        problems = [line for line in plugin_log.read_text(errors="replace").splitlines()
                    if "[error]" in line or "[critical]" in line]
        if loader.poll() is not None or not ct.prefix_processes():
            raise TestFailure("the game exited")
        shot = home / "main-menu.png"
        subprocess.run(["import", "-display", ct.host.display, "-window", "root", str(shot)], check=False)
    finally:
        ct.stop_game()
    print(f"PASS: installed and booted (UI from the package); {len(problems)} error lines; screenshot {shot}")
    for line in problems[:20]:
        print("  ", line)


if __name__ == "__main__":
    main()
