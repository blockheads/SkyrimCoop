"""Observe a Journal overwrite in the Linux duo prefix without polling between writes."""
import ctypes
import os
import struct
from contextlib import contextmanager

from ..errors import Inconclusive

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
