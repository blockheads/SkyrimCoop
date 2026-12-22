"""What changes in a save folder: its events, its entries and one file."""
import ctypes
import os
import stat
import struct
from contextlib import contextmanager

from .errors import Inconclusive

CLOSE_WRITE, MOVED_FROM, MOVED_TO, DELETE, OVERFLOW = 8, 0x40, 0x80, 0x200, 0x4000
EVENT = struct.Struct("iIII")


@contextmanager
def watch(folder):
    """One kernel queue orders both file closes or renames and both removals."""
    libc = ctypes.CDLL(None, use_errno=True)
    fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
    if fd < 0:
        raise Inconclusive(os.strerror(ctypes.get_errno()))
    try:
        if libc.inotify_add_watch(fd, os.fsencode(folder), CLOSE_WRITE | MOVED_FROM | MOVED_TO | DELETE) < 0:
            raise Inconclusive(os.strerror(ctypes.get_errno()))
        events = []
        yield events
        while True:
            try:
                data = os.read(fd, 65536)
            except BlockingIOError:
                break
            offset = 0
            while offset < len(data):
                _, mask, _, size = EVENT.unpack_from(data, offset)
                offset += EVENT.size
                if mask & OVERFLOW:
                    raise Inconclusive("Lost save folder events")
                name = os.fsdecode(data[offset:offset + size].split(b"\0", 1)[0])
                events.append(("written" if mask & (CLOSE_WRITE | MOVED_TO) else "removed", name))
                offset += size
    finally:
        os.close(fd)


def save_entries(folder):
    """An ordinary empty capture directory can outlive a visit. Other entries block a write."""
    entries = set(folder.iterdir())
    private = folder / "SkyrimCoop"
    if private in entries:
        info = private.lstat()
        linked = getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
        if stat.S_ISDIR(info.st_mode) and not linked and not any(private.iterdir()):
            entries.remove(private)
    return entries


def unchanged(path, created):
    """A different file may now occupy the same save slot."""
    try:
        now = path.lstat()
    except FileNotFoundError:
        return False
    return os.path.samestat(now, created) and now.st_mtime_ns == created.st_mtime_ns and now.st_size == created.st_size
