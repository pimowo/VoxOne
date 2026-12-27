"""HIL procedure (M3b-2, M4a semantics): saved stations and the authenticated playback API against the real L0.

Imported by the HIL orchestrator, which owns the secrets (password, session ids, CSRF tokens) in
its own memory; nothing here prints, logs or returns a secret, and results name stations by id,
never by URL. Each phase returns {check_name: {"pass": bool, ...non-secret details}}.

Phases:
  add_stations(base, auth, stations)      POST each (name, url) -> ids; list with URLs only for the
                                          administrator, 401 without a session, no URL in public JSON
  play_each(base, auth, ids)              play by id: 202 + ticket, outcome from GET /api/v2/audio
                                          (requests.applied >= ticket, state, stationId), then sound
                                          evidence: PCM frames advancing, bitrate, VU, codec
  queue(base, auth, ids)                  next moves the selection only (M4a), confirm switches,
                                          unchanged replays, volume (mapped level), stop, errors
                                          (404/400/409), a burst of play -> one stream
  unauthorized(base, auth, other)         401/403/405 matrix: list and audio requests unchanged
  after_restart(base, password, old, ids) list persisted, old session 401, nothing plays by itself
  after_corrupt(base, password, stations) load=rejected (crc_mismatch), empty list, restored via API
"""

import json
import time

from l0_auth_flow import L0, check, code_of, cookie_of

PUBLIC_PATHS = ("/api/v2/audio", "/api/v2/config", "/api/v2/system", "/api/v2/auth/session", "/api/v2/catalog")


class Admin:
    def __init__(self, base: str, sid: str, csrf: str):
        self.d, self.sid, self.csrf = L0(base), sid, csrf

    def call(self, method, path, body=None, **kw):
        return self.d.request(method, path, body, cookie=self.sid, csrf=self.csrf, **kw)

    def stations(self):
        return self.d.request("GET", "/api/v2/stations", cookie=self.sid)[2]

    def playback(self, body):
        st, h, doc, dt = self.call("POST", "/api/v2/playback", body)
        return st, doc, dt


def login(base: str, password: str) -> tuple[str, str, int]:
    st, headers, doc, _ = L0(base).request("POST", "/api/v2/auth/login", {"password": password}, timeout=30)
    return cookie_of(headers), (doc or {}).get("csrfToken") or "", st


def audio(d: L0) -> dict:
    return d.request("GET", "/api/v2/audio")[2]


def wait_applied(d: L0, ticket: int, want_state: str, station=None, timeout=25.0) -> tuple[dict | None, float]:
    t0 = time.monotonic()
    last = None
    while time.monotonic() - t0 < timeout:
        a = audio(d)
        if not isinstance(a, dict) or "requests" not in a:  # e.g. 503 server_busy under load: poll again
            time.sleep(0.25)
            continue
        last = a
        if a["requests"]["applied"] >= ticket and a["state"] == want_state and (
                station is None or a["radio"]["stationId"] == station):
            return a, time.monotonic() - t0
        time.sleep(0.25)
    return last, -1.0


# Longest tolerated interval between two observed PCM advances right after a start (M3b-3).
# L0, 16 controlled starts on a0a6be4: 313-444 ms normally, 916 ms once (607 ms of byte-identical
# JSON: audioCtl blocked in a library call, the snapshot was not published). The M3b-2 rule
# (strictly increasing every 0.5 s) failed on that normal start jitter. 1500 ms keeps a margin
# over the measured worst case and stays below the engine's fastest reaction (network_stall, 2 s).
START_GAP_LIMIT_MS = 1500


def progress_stats(win: list[dict]) -> dict:
    """Sub-criteria over a raw series (see evaluate_start); win must not be empty."""
    # Longest interval between two observed PCM advances (upper bound, resolution = sampling
    # period); a gap still open at the end of the window counts up to the last sample.
    gap, last_change, stale, stale_ms = 0.0, win[0]["t"], 0, 0.0
    for a, b in zip(win, win[1:]):
        gap = max(gap, b["t"] - last_change)
        if b["frames"] != a["frames"]:
            last_change = b["t"]
        elif b["digest"] == a["digest"]:
            stale += 1
            stale_ms = max(stale_ms, b["t"] - last_change)
    picked = [win[0]]
    for x in win[1:]:
        if x["t"] - picked[-1]["t"] >= 0.5:
            picked.append(x)
    return {"frames_total": win[-1]["frames"] - win[0]["frames"], "max_no_progress_ms": round(gap * 1000),
            "stale_identical_pairs": stale, "stale_max_ms": round(stale_ms * 1000),
            "vu_max": max(max(x["vu"]) for x in win), "bitrate_last": win[-1]["bitrate"],
            "errors": sorted({x["error"] for x in win} - {"none"}),
            "legacy_strict_0_5s": all(b["frames"] > a["frames"] for a, b in zip(picked, picked[1:]))}


def sound_evidence(d: L0, seconds=6.0, max_gap_ms: float = START_GAP_LIMIT_MS) -> dict:
    """Raw 0.1 s series of GET /api/v2/audio after playing: every sub-criterion is returned;
    frames_ok = frames advance and no interval without PCM progress above max_gap_ms."""
    win = sample_series(d, seconds, 0.1)
    if not win:
        return {"samples": 0, "all_playing": False, "frames_ok": False}
    st = progress_stats(win)
    last = win[-1]
    all_playing = all(x["state"] == "playing" for x in win)
    return {"state": last["state"], "codec": last["codec"], "bitrate": last["bitrate"],
            "sampleRate": last["sampleRate"], "channels": last["channels"], "samples": len(win),
            "all_playing": all_playing, **st, "frames_delta": st["frames_total"],
            "frames_ok": st["frames_total"] > 0 and st["max_no_progress_ms"] <= max_gap_ms,
            "vu_nonzero_samples": sum(1 for x in win if max(x["vu"]) > 0)}


def sample_series(d: L0, seconds: float, period: float = 0.1) -> list[dict]:
    """Raw GET /api/v2/audio series (host time t from the call); no URL is part of the JSON."""
    out = []
    t0 = time.monotonic()
    while time.monotonic() - t0 < seconds:
        st, _, doc, _ = d.request("GET", "/api/v2/audio")
        t = round(time.monotonic() - t0, 3)
        if st == 200 and doc:
            out.append({"t": t, "state": doc["state"], "error": doc["error"], "applied": doc["requests"]["applied"],
                        "station": doc["radio"]["stationId"], "frames": doc["pcmFrames"],
                        "vu": [doc["vu"]["left"], doc["vu"]["right"]], "bitrate": doc["bitrate"],
                        "session": doc["session"], "codec": doc["codec"], "sampleRate": doc["sampleRate"],
                        "channels": doc["channels"], "digest": json.dumps(doc, sort_keys=True)})
        time.sleep(period)
    return out


def evaluate_start(samples: list[dict], ticket: int, station: int, window_s: float = 4.0,
                   max_gap_ms: float | None = None) -> dict:
    """Start of a station from a raw series: every sub-criterion separately (pure, host-tested).

    reached: requests.applied >= ticket, state playing, radio.stationId == station.
    After the first such sample, for window_s: all_playing, frames_total (advance over the
    window), max_no_progress_ms (longest interval between two observed PCM advances),
    stale_identical_pairs/stale_max_ms (consecutive samples with byte-identical JSON = no
    snapshot published), vu/bitrate.
    legacy_strict_0_5s: the M3b-2 rule (samples >= 0.5 s apart, every step strictly increasing).
    pass_gap: frames advance and max_no_progress_ms <= max_gap_ms (only when given).
    """
    r: dict = {"ticket": ticket, "station": station}
    first = next((i for i, x in enumerate(samples) if x["applied"] >= ticket and x["state"] == "playing"
                  and x["station"] == station), None)
    r["reached"] = first is not None
    if first is None:
        r["t_playing"] = None
        r["last"] = {k: samples[-1][k] for k in ("t", "state", "error", "applied", "station")} if samples else None
        r["legacy_strict_0_5s"] = False
        if max_gap_ms is not None:
            r["pass_gap"] = False
        return r
    t1 = samples[first]["t"]
    win = [x for x in samples[first:] if x["t"] <= t1 + window_s]
    r["t_playing"] = t1
    r["t_applied"] = next(x["t"] for x in samples if x["applied"] >= ticket)
    r["all_playing"] = all(x["state"] == "playing" and x["station"] == station for x in win)
    r["frames_total"] = win[-1]["frames"] - win[0]["frames"]
    r.update(progress_stats(win))
    r["legacy_strict_0_5s"] = r["all_playing"] and r["legacy_strict_0_5s"]
    if max_gap_ms is not None:
        r["pass_gap"] = r["all_playing"] and r["frames_total"] > 0 and r["max_no_progress_ms"] <= max_gap_ms
    return r


def no_url_in_public(d: L0, needles: list[str]) -> list[str]:
    leaks = []
    for path in PUBLIC_PATHS:
        st, _, doc, _ = d.request("GET", path)
        raw = json.dumps(doc)
        leaks += [f"{path}:{i}" for i, n in enumerate(needles) if n and n in raw]
    return leaks


def add_stations(base: str, auth: tuple[str, str], stations: list[tuple[str, str]], private_needles: list[str]) -> tuple[dict, list[int]]:
    a, r = Admin(base, *auth), {}
    ids = []
    for i, (name, url) in enumerate(stations):
        st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": name, "url": url})
        ok = st == 201 and doc["result"] == "created"
        ids.append(doc["id"] if ok else None)
        check(r, f"add_{i}", ok, status=st, id=doc and doc.get("id"))
    lst = a.stations()
    check(r, "list_admin_has_urls", [s["url"] for s in lst["stations"]] == [u for _, u in stations] and
          [s["id"] for s in lst["stations"]] == ids, count=lst["count"], load=lst["load"])
    st, _, _, _ = L0(base).request("GET", "/api/v2/stations")
    check(r, "list_without_session_401", st == 401, status=st)
    st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": "Dup", "url": stations[0][1]})
    check(r, "duplicate_url_409", (st, code_of(doc)) == (409, "duplicate_url"), status=st, code=code_of(doc))
    st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": "Cred", "url": "http://u:p@example.com/x"})
    check(r, "credentials_in_url_400", (st, code_of(doc)) == (400, "url_credentials"), status=st, code=code_of(doc))
    st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": "Ftp", "url": "ftp://example.com/x"})
    check(r, "non_http_url_400", (st, code_of(doc)) == (400, "invalid_url"), status=st, code=code_of(doc))
    st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": " x", "url": "http://example.com/n"})
    check(r, "bad_name_400", (st, code_of(doc)) == (400, "invalid_name"), status=st, code=code_of(doc))
    check(r, "list_unchanged_by_errors", a.stations() == lst)
    leaks = no_url_in_public(a.d, private_needles)
    check(r, "no_url_in_public_json", not leaks, leaks=len(leaks))
    return r, ids


def play_each(base: str, auth: tuple[str, str], ids: list[int], labels: list[str]) -> dict:
    a, r = Admin(base, *auth), {}
    for sid_, label in zip(ids, labels):
        st, doc, dt = a.playback({"action": "play", "stationId": sid_})
        accepted = st == 202 and doc["result"] == "accepted" and isinstance(doc["ticket"], int)
        snap, secs = wait_applied(a.d, doc["ticket"], "playing", sid_) if accepted else (None, -1.0)
        ev = sound_evidence(a.d) if secs >= 0 else {}
        ok = accepted and secs >= 0 and ev.get("all_playing") and ev.get("frames_ok") and \
            ev.get("bitrate", 0) > 0 and ev.get("vu_max", 0) > 0
        check(r, f"play_{label}", ok, status=st, http_answer_s=round(dt, 3), seconds_to_playing=round(secs, 2),
              last_state=snap and snap["state"], error=snap and snap["error"], **ev)
    return r


def queue(base: str, auth: tuple[str, str], ids: list[int]) -> dict:
    a, r = Admin(base, *auth), {}
    st, doc, _ = a.playback({"action": "play", "stationId": ids[0]})
    first, _ = wait_applied(a.d, doc["ticket"], "playing", ids[0])
    st, doc, _ = a.playback({"action": "play", "stationId": ids[0]})
    check(r, "same_station_unchanged", (st, doc["result"], doc["ticket"]) == (200, "unchanged", None), status=st)
    st, _, doc, _ = a.call("DELETE", f"/api/v2/stations/{ids[0]}")
    check(r, "delete_active_409", (st, code_of(doc)) == (409, "station_in_use"), status=st, code=code_of(doc))
    before = audio(a.d)
    st, doc, _ = a.playback({"action": "next"})
    time.sleep(1.0)
    after = audio(a.d)
    check(r, "next_moves_selection_only", st == 200 and doc["ticket"] is None and
          doc["selection"]["stationId"] == ids[1] and after["radio"]["stationId"] == ids[0] and
          after["requests"]["accepted"] == before["requests"]["accepted"] and after["session"] == before["session"],
          status=st, selection=doc.get("selection", {}).get("stationId"), playing=after["radio"]["stationId"])
    st, doc, _ = a.playback({"action": "confirm"})
    snap, secs = wait_applied(a.d, doc["ticket"], "playing", ids[1]) if st == 202 else (None, -1.0)
    check(r, "confirm_switches", st == 202 and secs >= 0 and not doc["selection"]["open"], status=st,
          seconds_to_playing=round(secs, 2))
    st, doc, _ = a.playback({"action": "volume", "volume": 40})
    want = doc.get("level", {}).get("output")
    snap, _ = wait_applied(a.d, doc["ticket"], "playing")
    check(r, "volume_40_mapped", st == 202 and want == (40 * doc["level"]["maxVolume"] + 50) // 100 and
          snap["volume"] == want, status=st, output=want, volume=snap and snap["volume"])
    st, doc, _ = a.playback({"action": "volume", "volume": 101})
    check(r, "volume_101_400", (st, code_of(doc)) == (400, "invalid_volume"), status=st, code=code_of(doc))
    st, doc, _ = a.playback({"action": "volume", "volume": 25.5})
    check(r, "volume_fraction_400", st == 400, status=st, code=code_of(doc))
    st, doc, _ = a.playback({"action": "play", "stationId": 999999})
    check(r, "play_unknown_404", (st, code_of(doc)) == (404, "station_not_found"), status=st, code=code_of(doc))
    st, doc, _ = a.playback({"action": "play", "url": "http://example.com/x"})
    check(r, "play_url_refused_400", st == 400, status=st, code=code_of(doc))
    st, doc, _ = a.playback({"action": "raw", "command": "x"})
    check(r, "unknown_action_400", st == 400, status=st, code=code_of(doc))
    before = audio(a.d)
    tickets = [a.playback({"action": "play", "stationId": i})[1] for i in (ids[2], ids[0], ids[2])]
    want = tickets[-1]["station"]["id"]
    snap, secs = wait_applied(a.d, tickets[-1]["ticket"], "playing", want)
    check(r, "burst_play_one_stream", secs >= 0 and snap["session"] - before["session"] <= 3 and
          snap["requests"]["applied"] >= tickets[-1]["ticket"], sessions_opened=snap["session"] - before["session"],
          target=want)
    st, doc, _ = a.playback({"action": "stop"})
    snap, secs = wait_applied(a.d, doc["ticket"], "idle")
    check(r, "stop_idle", st == 202 and secs >= 0 and snap["radio"]["stationId"] is None and not snap["source"],
          status=st, state=snap and snap["state"])
    st, doc, _ = a.playback({"action": "stop"})
    check(r, "stop_again_unchanged", (st, doc["result"]) == (200, "unchanged"), status=st)
    return r


def unauthorized(base: str, auth: tuple[str, str], other: tuple[str, str], ids: list[int]) -> dict:
    a, r = Admin(base, *auth), {}
    d = a.d
    lst0, a0 = a.stations(), audio(d)
    sid, csrf = auth
    osid, ocsrf = other
    sid_ = ids[0]
    cases = [("POST", "/api/v2/stations", {"name": "X", "url": "http://x.example/"}),
             ("PATCH", f"/api/v2/stations/{sid_}", {"name": "Y"}),
             ("DELETE", f"/api/v2/stations/{sid_}", None),
             ("POST", "/api/v2/playback", {"action": "play", "stationId": sid_}),
             ("POST", "/api/v2/playback", {"action": "volume", "volume": 99}),
             ("POST", "/api/v2/playback", {"action": "next"})]
    rows = []
    for method, path, body in cases:
        got = [d.request(method, path, body)[0],
               d.request(method, path, body, cookie=sid)[0],
               d.request(method, path, body, cookie=sid, csrf="0" * 64)[0],
               d.request(method, path, body, cookie=sid, csrf=ocsrf)[0],
               d.request(method, path, body, cookie=osid, csrf=csrf)[0],
               d.request(method, path, body, cookie=sid, csrf=csrf, headers={"Origin": "http://evil.example"})[0]]
        rows.append({"method": method, "path": path.replace(str(sid_), "{id}"), "statuses": got})
    check(r, "matrix_401_403", all(x["statuses"] == [401, 403, 403, 403, 403, 403] for x in rows), rows=rows)
    st = d.request("GET", "/api/v2/stations")[0]
    check(r, "get_stations_without_session_401", st == 401, status=st)
    m = [d.request("PUT", "/api/v2/stations", {}, cookie=sid, csrf=csrf)[0],
         d.request("GET", "/api/v2/playback", cookie=sid)[0],
         d.request("PUT", "/api/v2/playback", {"action": "stop"}, cookie=sid, csrf=csrf)[0],
         d.request("POST", f"/api/v2/stations/{sid_}", {"name": "z"}, cookie=sid, csrf=csrf)[0]]
    check(r, "wrong_methods_405", m == [405, 405, 405, 405], statuses=m)
    st, _, doc, _ = d.request("POST", "/api/v2/stations", b'{"name":"a","url":"http://a.example/"}', cookie=sid,
                              csrf=csrf, ctype="text/plain")
    check(r, "wrong_type_415", st == 415, status=st)
    st, _, doc, _ = d.request("POST", "/api/v2/stations", {"name": "a", "url": "http://a.example/" + "x" * 3000},
                              cookie=sid, csrf=csrf)
    check(r, "too_large_413", st == 413, status=st)
    lst1, a1 = a.stations(), audio(d)
    check(r, "list_unchanged", lst1 == lst0)
    check(r, "audio_requests_unchanged", a1["requests"] == a0["requests"] and a1["volume"] == a0["volume"],
          requests=a1["requests"])
    return r


def after_restart(base: str, password: str, old: tuple[str, str], expected: list[dict]) -> tuple[dict, tuple[str, str]]:
    d, r = L0(base), {}
    st = d.request("GET", "/api/v2/stations", cookie=old[0])[0]
    check(r, "old_session_401", st == 401, status=st)
    st = d.request("POST", "/api/v2/playback", {"action": "next"}, cookie=old[0], csrf=old[1])[0]
    check(r, "old_session_playback_401", st == 401, status=st)
    a = audio(d)
    check(r, "no_autoplay", a["state"] == "idle" and not a["source"] and a["radio"]["stationId"] is None and
          a["requests"]["accepted"] == 0, state=a["state"], source=a["source"])
    sid, csrf, st = login(base, password)
    check(r, "login", st == 200 and len(sid) == 64, status=st)
    lst = Admin(base, sid, csrf).stations()
    check(r, "list_persisted", [(s["id"], s["name"], s["url"]) for s in lst["stations"]] ==
          [(s["id"], s["name"], s["url"]) for s in expected] and lst["load"] == {"status": "ok", "reason": None},
          count=lst["count"], load=lst["load"])
    return r, (sid, csrf)


def after_corrupt(base: str, password: str, stations: list[tuple[str, str]]) -> tuple[dict, tuple[str, str], list[int]]:
    d, r = L0(base), {}
    sid, csrf, st = login(base, password)
    check(r, "login", st == 200, status=st)
    a = Admin(base, sid, csrf)
    lst = a.stations()
    check(r, "load_rejected_empty", lst["load"] == {"status": "rejected", "reason": "crc_mismatch"} and
          lst["count"] == 0, load=lst["load"], count=lst["count"])
    st, doc, _ = a.playback({"action": "next"})
    check(r, "next_on_empty_409", (st, code_of(doc)) == (409, "no_stations"), status=st, code=code_of(doc))
    ids = []
    for name, url in stations:
        st, _, doc, _ = a.call("POST", "/api/v2/stations", {"name": name, "url": url})
        ids.append(doc.get("id") if st == 201 else None)
    lst = a.stations()
    check(r, "restored_via_api", [(s["name"], s["url"]) for s in lst["stations"]] == stations and
          lst["load"]["status"] == "ok", count=lst["count"], load=lst["load"], ids=ids)
    return r, (sid, csrf), ids
