"""A visual review only reads a finished recording and writes its own artifacts."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import coop_review as replay


class Replay(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.review = dict(scenarios=["walk"], videos=dict(host=50.0, guest=50.25), gaps=[], events=[
            dict(event="phase", t=49_000_000),
            dict(event="checkpoint", t=50_125_000, description="before common start"),
            dict(event="key", t=50_500_000, screen="guest", button="s"),
            dict(event="checkpoint", t=51_250_000, description="guest walks"),
        ])

    def test_both_timestamp_orders_and_half_speed(self):
        for first, later in (("host", "guest"), ("guest", "host")):
            self.review["videos"] = {first: 50, later: 50.25}
            self.assertEqual([s.strip() for s in replay.timeline(self.review)], ["0.50s  guest s", "2.00s  guest walks"])
            with patch.object(subprocess, "run") as run:
                run.side_effect = lambda args, **kw: Path(args[-1]).write_bytes(b"comparison")
                replay.render(self.folder, self.review)
            args = run.call_args.args[0]
            for name, delay in [(first, "0.250000"), (later, "0.000000")]:
                self.assertEqual(args[args.index(str(self.folder / f"{name}.mp4")) - 2], delay)
            self.assertEqual((self.folder / "comparison.mp4").read_bytes(), b"comparison")

    def test_gap_or_lost_timestamp_cannot_create_a_comparison(self):
        for problem in [dict(gaps=["guest recording stopped"]), dict(videos={"guest": 1.0, "host": None})]:
            with patch.object(subprocess, "run") as run, self.assertRaises(ValueError):
                replay.render(self.folder, self.review | problem)
            run.assert_not_called()

    def test_interrupted_render_preserves_the_previous_comparison(self):
        movie = self.folder / "comparison.mp4"
        movie.write_bytes(b"previous")
        with (patch.object(subprocess, "run", side_effect=subprocess.CalledProcessError(1, "ffmpeg")),
              self.assertRaises(subprocess.CalledProcessError)):
            replay.render(self.folder, self.review)
        self.assertEqual(movie.read_bytes(), b"previous")

    def test_flags_survive_later_notes_without_rewriting_the_automatic_result(self):
        path = self.folder / "result.json"
        source = json.dumps({"verdict": "PASS"})
        path.write_text(source)
        self.assertIn("unreviewed", replay.report(self.folder, self.review))
        replay.report(self.folder, self.review, flag="guest slid")
        result = replay.report(self.folder, self.review, note="host walked")
        self.assertIn("PASS", result)
        self.assertIn("flagged", result)
        self.assertIn("guest slid", result)
        self.assertIn("host walked", result)
        self.assertEqual(source, path.read_text())
