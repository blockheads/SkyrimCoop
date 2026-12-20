"""Utilities for the co-op harness."""
import os
import shutil
import time
from pathlib import Path
from .common import START


def log(message):
    print(f"[{time.monotonic() - START:6.1f}s] {message}", flush=True)


def atomic_write(path, text):
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(text)
    os.replace(temporary, path)


def machine_reading(proc=Path("/proc")):
    """The machine's memory as a failure is kept: the kernel's memory pressure (the share of the last 10, 60 and 300 s
    that some or all tasks stood waiting for memory), what is still available and the swap in use. Evidence beside a
    game that stopped answering, never part of a verdict. A file this system lacks leaves its fields out."""
    reading = {}
    try:
        pressure = {}
        for line in (proc / "pressure" / "memory").read_text().splitlines():
            kind, *fields = line.split()
            row = dict(field.split("=", 1) for field in fields)
            pressure[kind] = {"avg10": float(row["avg10"]), "avg60": float(row["avg60"]), "avg300": float(row["avg300"]),
                              "total_us": int(row["total"])}
        reading["memory_pressure"] = pressure
    except (OSError, ValueError, KeyError):
        pass
    try:
        rows = dict(line.split(":", 1) for line in (proc / "meminfo").read_text().splitlines() if ":" in line)
        kilobytes = {name: int(rows[name].split()[0]) for name in ("MemTotal", "MemAvailable", "SwapTotal", "SwapFree")}
        reading.update(mem_total_kb=kilobytes["MemTotal"], mem_available_kb=kilobytes["MemAvailable"],
                       swap_total_kb=kilobytes["SwapTotal"], swap_used_kb=kilobytes["SwapTotal"] - kilobytes["SwapFree"])
    except (OSError, ValueError, KeyError, IndexError):
        pass
    return reading


def set_ini(path, values):
    """Set [section] key=value pairs, keeping everything else in the file."""
    lines = path.read_text(errors="replace").splitlines() if path.exists() else []
    # One blank line at most in a row: heals INIs a Windows text-mode write once inflated (each write doubled them).
    lines = [line for i, line in enumerate(lines) if line.strip() or (i and lines[i - 1].strip())]
    for section, entries in values.items():
        header = f"[{section}]".lower()
        start = next((i for i, line in enumerate(lines) if line.strip().lower() == header), None)
        if start is None:
            lines += ["", f"[{section}]"]
            start = len(lines) - 1
        end = next((i for i in range(start + 1, len(lines)) if lines[i].strip().startswith("[")), len(lines))
        for key, value in entries.items():
            found = next((i for i in range(start + 1, end)
                          if lines[i].split("=", 1)[0].strip().lower() == key.lower()), None)
            if found is None:
                lines.insert(end, f"{key}={value}")
                end += 1
            else:
                lines[found] = f"{key}={value}"
    # newline="": Windows text mode would turn each \r\n into \r\r\n, read back as two lines (blank lines double a write)
    path.write_text("\r\n".join(lines) + "\r\n", newline="")


def keep_files(folder, names, kept):
    """Copies folder's files (those of names that exist) into kept once, before a test run changes them: a copy
    already there is the user's own, from before an earlier run that never restored it."""
    if kept.exists():
        return
    staging = kept.with_name(kept.name + ".tmp")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    for name in names:
        if (folder / name).exists():
            shutil.copy2(folder / name, staging / name)
    staging.rename(kept)  # complete or absent


def restore_files(folder, names, kept):
    """Puts back what keep_files kept: a file it found absent is removed again."""
    if not kept.exists():
        return
    for name in names:
        if (kept / name).exists():
            shutil.copy2(kept / name, folder / name)
        else:
            (folder / name).unlink(missing_ok=True)
    shutil.rmtree(kept)
