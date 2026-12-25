"""Host test (M3b-3): start-of-station evaluation used by the L0 HIL (test/hil/l0_radio_flow.py).

Every sub-criterion is reported separately (reached, all_playing, frames, longest span without
PCM progress, stale snapshot spans, the M3b-2 strict 0.5 s rule), so a failed HIL step always
says which part failed.
"""

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "hil"))
import l0_radio_flow as flow  # noqa: E402


def series(points, ticket=5, station=6):
    """points: (t, frames, state, applied, vu) -> samples as sample_series() returns them."""
    out = []
    for t, frames, state, applied, vu in points:
        doc = {"state": state, "frames": frames, "applied": applied, "vu": vu}
        out.append({"t": t, "state": state, "error": "none", "applied": applied,
                    "station": station if applied >= ticket else 5, "frames": frames, "vu": [vu, vu],
                    "bitrate": 128000, "session": 1, "digest": json.dumps(doc, sort_keys=True)})
    return out


class EvaluateStartTest(unittest.TestCase):
    def steady(self):
        pts = [(0.0, 100, "playing", 4, 90), (0.1, 200, "connecting", 5, 0)]
        pts += [(0.1 * i, 1152 * i, "playing", 5, 100 + i) for i in range(2, 60)]
        return series(pts)

    def test_steady_start_passes_every_criterion(self):
        r = flow.evaluate_start(self.steady(), 5, 6, max_gap_ms=1000)
        self.assertTrue(r["reached"])
        self.assertAlmostEqual(r["t_playing"], 0.2)
        self.assertAlmostEqual(r["t_applied"], 0.1)
        self.assertTrue(r["all_playing"])
        self.assertGreater(r["frames_total"], 0)
        self.assertLessEqual(r["max_no_progress_ms"], 150)  # one sampling period
        self.assertEqual(r["stale_identical_pairs"], 0)
        self.assertTrue(r["legacy_strict_0_5s"])
        self.assertTrue(r["pass_gap"])

    def test_frozen_snapshot_after_start_is_named(self):
        # Playing at 0.2 s, then the published state does not change for 0.6 s (audioCtl blocked):
        # the M3b-2 rule fails, the gap and the identical JSON say why.
        pts = [(0.0, 100, "playing", 4, 90), (0.1, 200, "connecting", 5, 0), (0.2, 1152, "playing", 5, 120)]
        pts += [(0.2 + 0.1 * i, 1152, "playing", 5, 120) for i in range(1, 7)]
        pts += [(0.8 + 0.1 * i, 1152 + 1152 * i, "playing", 5, 120 + i) for i in range(1, 40)]
        r = flow.evaluate_start(series(pts), 5, 6, max_gap_ms=1000)
        self.assertTrue(r["reached"] and r["all_playing"])
        self.assertEqual(r["max_no_progress_ms"], 700)
        self.assertEqual(r["stale_identical_pairs"], 6)
        self.assertEqual(r["stale_max_ms"], 600)
        self.assertFalse(r["legacy_strict_0_5s"])
        self.assertTrue(r["pass_gap"])
        self.assertFalse(flow.evaluate_start(series(pts), 5, 6, max_gap_ms=500)["pass_gap"])

    def test_decoder_pause_with_fresh_snapshots_is_not_stale(self):
        pts = [(0.1 * i, 1152 * min(i, 5), "playing", 5, 50 + i) for i in range(0, 12)]  # VU moves, frames stop
        pts += [(1.2 + 0.1 * i, 5760 + 1152 * i, "playing", 5, 70) for i in range(1, 30)]
        r = flow.evaluate_start(series(pts), 5, 6)
        self.assertEqual(r["stale_identical_pairs"], 0)
        self.assertEqual(r["max_no_progress_ms"], 800)
        self.assertNotIn("pass_gap", r)

    def test_not_reached_and_wrong_station(self):
        pts = [(0.1 * i, 1152 * i, "playing", 4, 90) for i in range(30)]
        r = flow.evaluate_start(series(pts), 5, 6, max_gap_ms=1000)
        self.assertFalse(r["reached"])
        self.assertFalse(r["pass_gap"])
        self.assertEqual(r["last"]["applied"], 4)
        r = flow.evaluate_start(self.steady(), 5, 7)
        self.assertFalse(r["reached"])

    def test_state_change_in_window_fails_all_playing(self):
        pts = [(0.1 * i, 1152 * i, "playing", 5, 90) for i in range(10)]
        pts += [(1.0 + 0.1 * i, 11520, "retrying", 5, 0) for i in range(1, 20)]
        r = flow.evaluate_start(series(pts), 5, 6, max_gap_ms=5000)
        self.assertFalse(r["all_playing"])
        self.assertFalse(r["legacy_strict_0_5s"])
        self.assertFalse(r["pass_gap"])

    def test_start_gap_limit_against_the_l0_measurements(self):
        # Shape of the L0 case (a0a6be4, repetition 5): playing, then ~0.6 s of identical JSON,
        # longest interval ~0.9 s -> passes the 1500 ms limit; a 1.6 s pause does not.
        self.assertEqual(flow.START_GAP_LIMIT_MS, 1500)
        for pause, ok in ((0.6, True), (1.4, True), (1.6, False)):
            steps = round(pause / 0.1)
            pts = [(0.0, 1152, "playing", 5, 100)]
            pts += [(0.1 * i, 1152, "playing", 5, 100) for i in range(1, steps + 1)]
            pts += [(0.1 * (steps + i), 1152 * (i + 1), "playing", 5, 100 + i) for i in range(1, 40)]
            r = flow.evaluate_start(series(pts), 5, 6, max_gap_ms=flow.START_GAP_LIMIT_MS)
            self.assertEqual(r["pass_gap"], ok, (pause, r["max_no_progress_ms"]))
            self.assertFalse(r["legacy_strict_0_5s"])
            self.assertGreater(r["stale_identical_pairs"], 0)

    def test_progress_stats_names_each_part(self):
        win = series([(0.1 * i, 1152 * i, "playing", 5, 0) for i in range(10)])
        st = flow.progress_stats(win)
        self.assertEqual(st["frames_total"], 1152 * 9)
        self.assertEqual(st["vu_max"], 0)  # VU is reported, never used as a progress signal
        self.assertTrue(st["legacy_strict_0_5s"])
        self.assertEqual(st["errors"], [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
