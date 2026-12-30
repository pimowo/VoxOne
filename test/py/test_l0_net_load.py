"""Host test (VOX-GEN2-19/20): ws_slow EPIPE rule and the normal / extreme acceptance profiles.

test/hil/l0_net_load.py: the slow WebSocket reader may see EPIPE on its pong after the server
closed it (4003 slow_consumer) without the close frame getting through the full window. That
error counts as expected only when the device console logged such a close while the connection
was open; every other error (another client, another errno, no or a late device close) still fails.
VOX-GEN2-20 §2: in the extreme profile (series of 12 new connections next to 4 WS) a controlled
429/503/504 with Retry-After within the limit is neither an unexpected loss nor a FAIL and the
stalls are reported only; the normal profile keeps every refusal and stall as a FAIL.
"""

import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "hil"))
import l0_net_load as nl  # noqa: E402

T0 = 1798410000.0  # host wall time of event t=0


def stamp(t_rel: float, offset: float = 0.0) -> str:
    wall = T0 + t_rel + offset
    return time.strftime("%Y-%m-%dT%H:%M:%S", time.gmtime(wall)) + f".{int(round((wall % 1) * 1000)):03d}Z"


class FakeRun:
    def __init__(self, events, seconds=100.0):
        import threading
        self.lock = threading.Lock()
        self.events, self.stalls, self.switches, self.seconds = events, [], [], seconds


def slow_pipe(t_open, t_err, client="ws_slow", err="BrokenPipeError", op="send"):
    e = {"client": client, "t": t_err, "kind": "ws_error", "err": err, "total_ms": (t_err - t_open) * 1000}
    if op:
        e.update(op=op, t_open=t_open, needs_device_close=True)
    return e


class SlowCloseTest(unittest.TestCase):
    def closes(self, *lines, offset=0.0):
        return nl.device_slow_closes(list(lines), T0, offset)

    def test_parse_only_4003_slow_consumer(self):
        c = self.closes(f"{stamp(40.5)} WS event=close id=58 code=4003 reason=slow_consumer updates=35 clients=3",
                        f"{stamp(41)} WS event=close id=59 code=1009 reason=too_big updates=1 clients=3",
                        f"{stamp(42)} WS event=close id=60 code=4002 reason=idle_timeout updates=1 clients=3",
                        f"{stamp(43)} HTTPSTAT accepted=1")
        self.assertEqual(c, [{"id": 58, "t": 40.5}])

    def test_bridge_clock_offset(self):
        c = self.closes(f"{stamp(40.0, offset=0.25)} WS event=close id=1 code=4003 reason=slow_consumer", offset=0.25)
        self.assertAlmostEqual(c[0]["t"], 40.0, places=2)

    def test_confirmed_error_is_expected_and_passes(self):
        r = FakeRun([slow_pipe(10.0, 100.0)])
        res = nl.apply_device_slow_closes(r, [{"id": 58, "t": 42.6}])
        self.assertEqual(res[0]["device_close"]["id"], 58)
        s = nl.summarize(r)
        self.assertEqual(s["ws"]["unexpected"], [])
        self.assertEqual(s["clients"]["ws_slow"]["errors"], {})
        self.assertEqual(s["ws"]["slow_send_after_close"], [{"t_open": 10.0, "t": 100.0, "device_close_id": 58}])

    def test_without_device_close_fails(self):
        r = FakeRun([slow_pipe(10.0, 100.0)])
        nl.apply_device_slow_closes(r, [])
        s = nl.summarize(r)
        self.assertEqual(len(s["ws"]["unexpected"]), 1)
        self.assertEqual(s["clients"]["ws_slow"]["errors"], {"BrokenPipeError": 1})

    def test_device_close_outside_the_connection_fails(self):
        r = FakeRun([slow_pipe(50.0, 100.0)])
        nl.apply_device_slow_closes(r, [{"id": 7, "t": 30.0}, {"id": 8, "t": 105.0}])
        self.assertEqual(len(nl.summarize(r)["ws"]["unexpected"]), 1)

    def test_other_errors_and_clients_still_fail(self):
        r = FakeRun([slow_pipe(10.0, 100.0, err="ConnectionResetError", op=None),
                     slow_pipe(10.0, 100.0, client="ws0", op=None),
                     {"client": "ws_slow", "t": 100.0, "kind": "ws_error", "err": "BrokenPipeError", "total_ms": 1.0}])
        nl.apply_device_slow_closes(r, [{"id": 1, "t": 50.0}, {"id": 2, "t": 60.0}, {"id": 3, "t": 70.0}])
        self.assertEqual(len(nl.summarize(r)["ws"]["unexpected"]), 3)

    def test_one_device_close_confirms_one_error(self):
        r = FakeRun([slow_pipe(10.0, 60.0), slow_pipe(61.0, 100.0)])
        res = nl.apply_device_slow_closes(r, [{"id": 5, "t": 59.5}])
        self.assertEqual([x["device_close"] is not None for x in res], [True, False])
        self.assertEqual(len(nl.summarize(r)["ws"]["unexpected"]), 1)

    def test_verdict_uses_the_confirmation(self):
        r = FakeRun([slow_pipe(10.0, 100.0)])
        self.assertFalse(nl.verdict(nl.summarize(r))["ws_no_unexpected_loss"]["pass"])
        nl.apply_device_slow_closes(r, [{"id": 58, "t": 42.6}])
        v = nl.verdict(nl.summarize(r))
        self.assertTrue(v["ws_no_unexpected_loss"]["pass"])
        self.assertTrue(v["no_unexpected_http_errors"]["pass"])


def busy_ws(status=503, code="server_busy", retry_after="1", total_ms=2100.0, client="ws1"):
    return {"client": client, "t": 10.0, "kind": "ws_refused", "status": status, "code": code,
            "retry_after": retry_after, "total_ms": total_ms, "expected": False}


def http(status, retry_after=None, total_ms=50.0, client="burst", t=20.0):
    e = {"client": client, "t": t, "status": status, "total_ms": total_ms}
    if retry_after is not None:
        e["retry_after"] = retry_after
    return e


class ProfileTest(unittest.TestCase):
    def run_both(self, events, stalls=0):
        r = FakeRun(events)
        r.stalls = [{"client": "burst", "t": 5.0, "connect_ms": 1004.0}] * stalls
        s = nl.summarize(r)
        return nl.verdict(s, "normal"), nl.verdict(s, "extreme")

    def test_controlled_ws_refusal_passes_only_in_extreme(self):
        n, x = self.run_both([busy_ws(), busy_ws(code="ws_limit", client="ws_churn")])
        self.assertFalse(n["ws_no_unexpected_loss"]["pass"])
        self.assertTrue(x["ws_no_unexpected_loss"]["pass"])
        self.assertEqual(x["ws_no_unexpected_loss"]["controlled_refusals"], 2)

    def test_uncontrolled_refusals_fail_in_both(self):
        for e in (busy_ws(retry_after=None), busy_ws(total_ms=4800.0), busy_ws(status=500, code="internal")):
            n, x = self.run_both([e])
            self.assertFalse(n["ws_no_unexpected_loss"]["pass"], e)
            self.assertFalse(x["ws_no_unexpected_loss"]["pass"], e)

    def test_ws_close_or_error_is_never_controlled(self):
        n, x = self.run_both([{"client": "ws0", "t": 3.0, "kind": "ws_closed", "code": 1006, "expected": False}])
        self.assertFalse(x["ws_no_unexpected_loss"]["pass"])

    def test_busy_http_answers(self):
        n, x = self.run_both([http(429, "1"), http(504, "2"), http(503, "1")])
        self.assertTrue(x["busy_answers_controlled"]["pass"])
        n, x = self.run_both([http(504)])
        self.assertFalse(x["busy_answers_controlled"]["pass"])
        n, x = self.run_both([http(503, "1", total_ms=3500.0)])
        self.assertFalse(n["busy_answers_controlled"]["pass"])
        self.assertFalse(x["busy_answers_controlled"]["pass"])

    def test_stalls_report_but_gate_only_normal(self):
        n, x = self.run_both([], stalls=357)
        self.assertFalse(n["no_stalls"]["pass"])
        self.assertTrue(n["no_stalls"]["gate"])
        self.assertFalse(x["no_stalls"]["pass"])
        self.assertFalse(x["no_stalls"]["gate"])
        self.assertEqual(x["no_stalls"]["stalls"], 357)
        x["search_bounded"]["pass"] = x["audio_continuous"]["pass"] = True  # no search/audio in this fake run
        self.assertTrue(nl.overall(x))
        n["search_bounded"]["pass"] = n["audio_continuous"]["pass"] = True
        self.assertFalse(nl.overall(n))

    def test_unknown_profile(self):
        with self.assertRaises(ValueError):
            nl.verdict(nl.summarize(FakeRun([])), "lenient")


if __name__ == "__main__":
    unittest.main()
