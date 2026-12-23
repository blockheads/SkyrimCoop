"""Record the two game windows on the same wall clock as the native traces."""
import json
import re
import subprocess
import time
from contextlib import contextmanager, ExitStack

from . import controls
from .errors import Inconclusive
from .utilities import log


def start_video(ctx, game, path, *, max_bytes=None):
    width, height = ctx.window(_game=game)
    limit = ["-fs", str(max_bytes)] if max_bytes else []
    return subprocess.Popen(
        ["ffmpeg", "-y", "-hide_banner", "-nostats", "-f", "x11grab", "-framerate", "30",
         "-video_size", f"{width}x{height}", "-i", f"{game.display}+4,30", "-c:v", "libx264",
         "-preset", "ultrafast", "-pix_fmt", "yuv420p", *limit, str(path)],
        stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)


def stop_video(process):
    try:
        _, errors = process.communicate("q", timeout=15)
    except subprocess.TimeoutExpired:
        process.kill()
        _, errors = process.communicate()
    # x11grab stamps its first frame with the wall clock, after process startup.
    started = re.search(r"start: (\d+\.\d+)", errors or "")
    return float(started.group(1)) if started else None


@contextmanager
def review(ctx, names, folder=None):
    """Record continuously across setup, input, waits and cleanup. Keep the original failure."""
    folder = folder or ctx.new_run_dir("review")
    start = controls.mark(ctx)
    previous = ctx.observe
    events, videos, gaps = [], {}, []

    def observe(event, **data):
        nonlocal failure
        if event == "sample":
            return previous(event, **data)
        if event == "finding" and failure is None:
            failure = data["error"]
        events.append(dict(t=data.pop("requested_us", time.time_ns() // 1000), event=event, **data))
        if event not in ("key", "mouse"):
            previous(event, **data)

    def stop(screen, path, process):
        try:
            ended = process.poll() is not None
            videos[screen] = stop_video(process)
            if ended or process.returncode or not videos[screen] or not path.is_file() or not path.stat().st_size:
                gaps.append(f"{screen} video missing or incomplete")
        except OSError as error:
            gaps.append(f"{screen} video: {error}")

    log(f"Review: {folder}")
    ctx.review_dir = folder
    ctx.observe = observe
    failure = None
    try:
        with ExitStack() as cleanup:
            for game in ctx.games:
                screen = "guest" if game.name else "host"
                path = folder / f"{screen}.mp4"
                cleanup.callback(stop, screen, path, start_video(ctx, game, path, max_bytes=1 << 30))
            yield
    except BaseException as error:
        failure = str(error) or type(error).__name__
        raise
    finally:
        ctx.observe = previous
        del ctx.review_dir
        events.sort(key=lambda event: event["t"])
        report = dict(scenarios=names, videos=videos, events=events, failure=failure, gaps=gaps,
                      controls=controls.evidence(ctx, start))
        try:
            (folder / "review.json").write_text(json.dumps(report, indent=2) + "\n")
        except OSError as error:
            gaps.append(f"review.json: {error}")
        if gaps:
            message = "recording: " + " | ".join(gaps)
            if failure is None:
                raise Inconclusive(message)
            log(f"INCONCLUSIVE {message}")
