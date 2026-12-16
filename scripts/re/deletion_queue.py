#!/usr/bin/env python3
"""Check Steam 1.7.104 saves for queued DeleteFunctors targeting missing created forms."""
import argparse
import struct
import zlib
from pathlib import Path
from typing import NamedTuple

from lz4.block import LZ4BlockError
from save_diff import Reader, Save

# The string list just before the four queues in these captures (54051).
MARKER = struct.pack("<II", 1, 8) + b"cwscript"


class Delete(NamedTuple):
    queue: int
    offset: int
    stack: int
    form: int
    missing: bool


def pending_deletes(save):
    """Read only the observed VM v6 layout. See docs/re/systems/deletion-queue.md."""
    vm = save.globals.get(1001, b"")
    if not vm.startswith(b"\x06\x00") or vm.count(MARKER) != 1:
        raise ValueError("expected Papyrus v6 with one cwscript list marker")
    reader = Reader(vm, vm.index(MARKER) + len(MARKER))
    result = []
    for queue in range(1, 5):
        count = reader.unpack("I")
        if count > (len(vm) - reader.offset) // 8:
            raise ValueError(f"truncated or unsupported queue {queue}")
        for _ in range(count):
            offset = reader.offset
            kind, stack = reader.unpack("BI")
            if kind != 5:
                raise ValueError(f"unsupported functor {kind} at 1001+{offset:#x}")
            ref = reader.refid()
            if len(save.formids) < ref < 0x400000 or ref >= 0xC00000:
                raise ValueError(f"invalid RefID {ref:06X} at 1001+{offset + 5:#x}")
            form = save.resolve(ref)
            result.append(Delete(queue, offset, stack, form, form >> 24 == 0xFF and form not in save.created))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("saves", nargs="+", type=Path, metavar="FILE.ess")
    status = 0
    for path in parser.parse_args().saves:
        try:
            deletes = pending_deletes(Save(path))
        except (OSError, ValueError, IndexError, struct.error, zlib.error, LZ4BlockError) as error:
            print(f"{path}: inconclusive ({error})")
            status = 2
            continue
        if not deletes:
            print(f"{path}: four empty queues")
        for entry in deletes:
            print(f"{path}: queue {entry.queue} 1001+{entry.offset:#x} DeleteFunctor stack={entry.stack} "
                  f"target={entry.form:08X}" + (" MISSING created change form" if entry.missing else ""))
            if entry.missing:
                status = max(status, 1)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
