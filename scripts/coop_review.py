#!/usr/bin/env python3
"""Inspect a saved duo review. No games, launches, or history writes."""
import argparse
import json
import math
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

SCREENS = ("host", "guest")
FPS = 30  # Both x11grab recordings use this constant rate.


def alignment(review):
    """Round each offset to the nearest frame. A time seek discards even a 4 ms lead."""
    if review["gaps"]:
        raise ValueError(" | ".join(review["gaps"]))
    times = [review["videos"].get(who) for who in SCREENS]
    if not all(type(t) in (int, float) and math.isfinite(t) and t > 0 for t in times):
        raise ValueError("both video start times are required")
    start = max(times)
    return start, {screen: round((start - review["videos"][screen]) * FPS) for screen in SCREENS}


def render(folder, review):
    folder = folder.resolve()
    _, frames = alignment(review)
    args = ["ffmpeg", "-hide_banner", "-nostdin", "-loglevel", "error"]
    filters = []
    for i, screen in enumerate(SCREENS):
        args += ["-i", str(folder / f"{screen}.mp4")]
        filters.append(f"[{i}:v]trim=start_frame={frames[screen]},setpts=PTS-STARTPTS,"
                       "scale=960:540,pad=960:594:0:54:color=0x151c25,"
                       f"drawtext=text={screen.upper()}:fontsize=22:fontcolor=white:x=20:y=16[{screen}]")
    filters.append("[host][guest]hstack=shortest=1,drawtext=text=0.5x:fontsize=21:fontcolor=white:x=w-70:y=16,"
                   f"setpts=2*(PTS-STARTPTS),fps={FPS}")
    # Keep the raw recordings and any previous comparison even when encoding fails.
    with TemporaryDirectory(dir=folder) as temp:
        movie = Path(temp) / "comparison.mp4"
        subprocess.run(args + ["-filter_complex_threads", "3", "-filter_complex", ";".join(filters), "-an", "-c:v", "libx264", "-preset", "veryfast",
                               "-threads", "5", "-crf", "18", "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(movie)], check=True)
        movie.replace(folder / movie.name)


def timeline(review):
    start, _ = alignment(review)
    for event in review["events"]:
        seconds = (event["t"] / 1e6 - start) * 2
        if seconds < 0:
            continue
        if event.get("action") == "tap":
            label = f"{event['screen']} tap scan {event['button']:#04x}"
        elif event["event"] in ("key", "mouse"):
            label = " ".join(str(event[k]) for k in ("screen", "action", "button") if k in event)
        elif event["event"] == "checkpoint":
            label = "[wait] " + event["description"]
        else:
            continue
        yield f"{seconds:8.2f}s  {label}"


def report(folder, review, note=None, flag=None):
    result = folder / "result.json"
    meta = json.loads(result.read_text()) if result.exists() else {}
    revision = meta.get("commit", "") or "unknown"
    verdict = meta.get("verdict", "unavailable")
    notes = folder / "visual.txt"
    if note or flag:
        with notes.open("a", encoding="utf-8") as out:
            print("FLAG" if flag else "NOTE", " ".join((flag or note).split()), file=out)
    entries = notes.read_text(encoding="utf-8").splitlines() if notes.exists() else []
    status = "flagged" if any(line.startswith("FLAG ") for line in entries) else "notes" if entries else "unreviewed"
    title = f"{folder.name}   {revision[:9]}   {', '.join(review['scenarios'])}"
    return "\n".join([title, f"automatic {verdict}   visual {status}", *entries])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="run containing review.json")
    parser.add_argument("--movie", action="store_true", help="render comparison.mp4 at half speed")
    parser.add_argument("--timeline", action="store_true", help="list checkpoints at comparison.mp4 times")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--note", help="append a visual observation")
    group.add_argument("--flag", help="append an issue to review")
    args = parser.parse_args()
    try:
        review = json.loads((args.folder / "review.json").read_text())
        summary = report(args.folder, review, args.note, args.flag)
        print(summary)
        if args.movie:
            render(args.folder, review)
            print(args.folder / "comparison.mp4")
        index = args.folder / "comparison.txt"
        if args.movie or (index.exists() and (args.note or args.flag)):
            lines = [summary, "", "Input requests and start of waits in comparison.mp4 (seconds, half speed)",
                     *timeline(review)]
            index.write_text("\n".join(lines) + "\n", encoding="utf-8")
        if args.timeline:
            print("\n".join(timeline(review)))
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
