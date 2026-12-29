# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Check the offline comparison without compiling Aster."""
import contextlib
import csv
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import budget


TRACE = "xf-run 2 0\nxf-glyph 3 14 1024 0 11 15\n"
STATS = "frames=1 reserved=1048576 heap_peak=15728640 closed_live=1048 instance_bytes=1048 closed_blocks=1 external_target=3686400"


class Budget(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root/"results.csv").write_text("scene,viewport\napp-home,1280x720\n")
        (self.root/"app-home-xfont.argb").write_bytes(b"abcd")
        (self.root/"app-home-xfont.log").write_text(TRACE)

    def run_pair(self, candidate=TRACE+STATS, control=STATS, pixels=b"abce", jpeg=None):
        out = io.StringIO()
        responses = [(b"abce", candidate), (pixels, control)]
        with patch("budget.frame", side_effect=responses) as frame, contextlib.redirect_stdout(out):
            budget.test("candidate", self.root, self.root, jpeg, True, "native", 1048576)
        self.assertEqual(frame.call_count, 2)
        for call in frame.call_args_list:
            self.assertTrue(call.kwargs["offline"])
            self.assertEqual(call.kwargs["reserved"], 1048576)
            self.assertEqual(call.kwargs["budget"], "16")
            value = call.kwargs["env"].get("ASTER_IMAGE_INITIAL_MAX_DIM")
            self.assertEqual(value, None if jpeg is None else str(jpeg))
        return next(csv.DictReader(io.StringIO(out.getvalue())))

    def test_same_budget_is_separate_from_original_quality(self):
        with patch.dict(os.environ, {"ASTER_IMAGE_INITIAL_MAX_DIM": "123"}):
            row = self.run_pair()
            self.assertEqual(self.run_pair(jpeg=25), row)
            self.assertEqual(os.environ["ASTER_IMAGE_INITIAL_MAX_DIM"], "123")
        self.assertEqual(row["different_bytes"], "1")
        self.assertEqual(row["control_different_bytes"], "0")
        self.assertEqual(row["remaining"], "0")
        self.assertEqual(row["distinct_masks"], "1")

    def test_both_hosts_must_honor_reserve_and_release_memory(self):
        for bad in ("reserved=0", "frames=12", "heap_peak=15728641", "closed_blocks=2", "closed_live=1088"):
            with self.subTest(stat=bad):
                with self.assertRaises(RuntimeError):
                    self.run_pair(control=STATS+" "+bad)
                with self.assertRaises(RuntimeError):
                    self.run_pair(candidate=TRACE+STATS+" "+bad)

    def test_reject_unmatched_pixels_or_glyphs(self):
        with self.assertRaisesRegex(RuntimeError, "differs"):
            self.run_pair(pixels=b"abcd")
        with self.assertRaisesRegex(RuntimeError, "control emitted"):
            self.run_pair(control=TRACE+STATS)
        for report in ("", TRACE+"xf-missing U+1234\n", TRACE.replace("14", "0"),
                       TRACE.replace("14", "42"), TRACE.replace("2 0", "2 1")):
            with self.subTest(report=report), self.assertRaises(RuntimeError):
                self.run_pair(candidate=report+STATS)


if __name__ == "__main__":
    unittest.main()
