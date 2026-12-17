"""Save ownership across one fresh launch in the duo's isolated Proton prefixes."""
from contextlib import ExitStack, contextmanager
import os
from pathlib import Path
import stat
import tempfile

from .actions import native_save, save_watch
from .actions.solo_save import save_entries
from .common import WINDOWS
from .errors import Inconclusive

EMPTY = {"party-save", "native-death"}


def _read_log(path):
    try:
        if path.is_symlink() or not path.is_file():
            return None
        return path.read_bytes()
    except OSError:
        return None


def _writes(log, old_bytes):
    """SKSE also names saves when loading. Require its write callback for this exact slot."""
    data = _read_log(log)
    if data is None or data == old_bytes:
        return
    if old_bytes and data.startswith(old_bytes):
        data = data[len(old_bytes):]
    stem = None
    for line in data.decode(errors="replace").splitlines():
        line = line.rstrip("\r")
        if line.startswith("save name is "):
            stem = line.removeprefix("save name is ")
        elif line == "cleared save path":
            stem = None
        elif line == "creating co-save" and stem and not any(c in stem for c in "/\\:"):
            yield stem
            stem = None


def _header(path, magic):
    with path.open("rb") as stream:
        return stream.read(len(magic)) == magic


def _remove_new_pairs(folder, before, log, old_bytes, events):
    for stem in set(_writes(log, old_bytes)):
        if stem.casefold() in before:
            continue
        pair = [folder / (stem + suffix) for suffix in (".ess", ".skse")]
        # A later close or rename could belong to somebody else. Leave the whole pair alone.
        if any([action for action, name in events if name == p.name] != ["written"] for p in pair):
            continue
        if ("written", stem + ".ess.tmp") not in events:
            continue
        try:
            saved = [p.lstat() for p in pair]
            if not all(stat.S_ISREG(info.st_mode) and info.st_nlink == 1 for info in saved):
                continue
            if any(not _header(p, magic) for p, magic in zip(pair, (b"TESV_SAVEGAME", b"SKSE"))):
                continue
            if all(native_save.unchanged(p, info) for p, info in zip(pair, saved)):
                for p in pair:
                    p.unlink()
        except FileNotFoundError:
            continue


def _put_back(folder, previous):
    """Return the prior saves. Whatever the launch left besides its empty capture directory is kept, never deleted."""
    if folder.exists():
        if save_entries(folder):
            kept = Path(tempfile.mkdtemp(prefix="coop-unclaimed-", dir=folder.parent))
            folder.rename(kept / "Saves")
            print(f"Kept unclaimed launch files under {kept}")
        else:
            for empty in folder.iterdir():
                empty.rmdir()
            folder.rmdir()
    previous.rename(folder)


@contextmanager
def _empty(ctx, folder, previous):
    """Rename on the same filesystem. Preserve any unclaimed files in a separate directory."""
    folder.rename(previous)
    try:
        folder.mkdir()
        yield
    finally:
        if ctx.duo_games_running():
            raise Inconclusive(f"Skyrim still running, prior saves preserved at {previous}")
        _put_back(folder, previous)


@contextmanager
def launch_saves(ctx, name):
    if WINDOWS:
        # The native pair shares the user's Documents. Never move or remove anything there.
        yield
        return
    folders = []
    for game in ctx.games:
        folder = game.my_games / "Saves"
        previous = folder.with_name("Saves.coop-prior")
        if not folder.resolve().is_relative_to(game.prefix.resolve() / "pfx/drive_c") or folder.is_symlink():
            raise Inconclusive(f"Expected a private prefix save directory at {folder}")
        if previous.is_symlink() or (previous.exists() and not previous.is_dir()):
            raise Inconclusive(f"Expected prior saves in a directory at {previous}")
        folders.append((folder, previous))
    if len({folder.resolve() for folder, _ in folders}) != len(folders):
        raise Inconclusive("Both games have the same save folder")
    for folder, previous in folders:
        if previous.exists():  # the harness was killed before it could restore them, and its games are gone
            _put_back(folder, previous)
    with ExitStack() as restore:
        for folder, previous in folders:
            if not folder.is_dir():
                continue
            if name in EMPTY:
                restore.enter_context(_empty(ctx, folder, previous))
            restore.enter_context(_tracked(ctx, folder))
        yield


@contextmanager
def _tracked(ctx, folder):
    before = {p.stem.casefold() for p in folder.iterdir()}
    log = folder.parent / "SKSE/skse64.log"
    old_bytes = _read_log(log)
    directory = folder.stat()
    watches = ExitStack()
    events = watches.enter_context(save_watch.watch(folder))
    try:
        yield
    finally:
        watches.close()
        if not ctx.duo_games_running() and os.path.samestat(directory, folder.lstat()):
            _remove_new_pairs(folder, before, log, old_bytes, events)
