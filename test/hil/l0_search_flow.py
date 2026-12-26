"""HIL procedure (M4d, VOX-GEN2-16): station search on the real Radio Browser over verified TLS, against L0.

Imported by the M4d HIL orchestrator, which owns the secrets (password, session ids, CSRF tokens)
and the device console; nothing here prints, logs or returns a secret. Result URLs stay in this
process's memory: results name stations by index, name length and codec, never by URL (the
orchestrator checks the console and every package file for them).

Phases (each returns {check_name: {"pass": bool, ...non-secret details}}):
  access(base, auth)                  401 without a session, 400 invalid_query reasons, no search started
  real(base, auth)                    real searches (all countries, PL filter, empty, UTF-8): 200, <= 20,
                                      mapped + sanitised fields, same query = same id, busy/rate limit 429
                                      with Retry-After, superseded token 404; audio + HTTP stay alive
  listen(base, auth, saved)           a result that is not saved plays as a temporary station (RAM only):
                                      status/WS show it, nothing saved, STOP does not return to the station
                                      played before, PLAY resumes the result, a saved station replaces it
  add(base, auth, listened)           "Dodaj" while it plays: new id, the stream is adopted (no restart);
                                      duplicate refused; a new search marks it saved; playing the saved
                                      result uses the stable id; a second result added while not playing
  after_restart(base, auth, expected) the added stations persisted, nothing temporary, nothing plays,
                                      old search ids gone, a search works again
"""

import json
import threading
import time
import urllib.parse

import l0_radio_flow as flow
import l0_ws_flow as wf
from l0_auth_flow import L0, check

PATH = "/api/v2/stations/search"
MIRRORS = ("de1", "fi1", "at1")  # the host dry run sets its own labels
QUERY = "jazz"


def path(text: str, country: str | None = None) -> str:
    args = {"q": text}
    if country:
        args["country"] = country
    return PATH + "?" + urllib.parse.urlencode(args, quote_via=urllib.parse.quote)


def search(a: flow.Admin, text: str, country: str | None = None, timeout: float = 25.0) -> dict:
    """Starts a search and polls it to the end; returns status, id, document and timing."""
    t0 = time.monotonic()
    st, h, doc, dt = a.d.request("GET", path(text, country), cookie=a.sid)
    waits = 0
    while st == 429 and waits < 5 and (h.get("Retry-After") or "").isdigit():  # rate limit / busy: wait as told
        time.sleep(int(h.get("Retry-After")) + 0.1)
        waits += 1
        st, h, doc, dt = a.d.request("GET", path(text, country), cookie=a.sid)
    out = {"first": st, "first_s": round(dt, 3), "retry_after": h.get("Retry-After"), "waits_429": waits}
    sid = ((doc or {}).get("search") or {}).get("id")
    if sid is None and h.get("X-Search-Id"):
        sid = int(h.get("X-Search-Id"))
    polls = 0
    while st == 202 and sid is not None and time.monotonic() - t0 < timeout:
        time.sleep(((doc or {}).get("pollMs") or 400) / 1000.0)
        st, h, doc, _ = a.d.request("GET", f"{PATH}?id={sid}", cookie=a.sid)
        polls += 1
        if st != 202 and sid is None and h.get("X-Search-Id"):
            sid = int(h.get("X-Search-Id"))
    out.update({"status": st, "id": sid, "doc": doc, "polls": polls, "seconds": round(time.monotonic() - t0, 2),
                "code": ((doc or {}).get("error") or {}).get("code"), "reason": ((doc or {}).get("error") or {}).get("reason")})
    return out


def brief(s: dict) -> dict:
    """The non-URL facts of a search for the summary."""
    d = (s.get("doc") or {}).get("search") or {}
    return {"status": s["status"], "first": s["first"], "seconds": s["seconds"], "polls": s["polls"], "code": s.get("code"),
            "reason": s.get("reason"), "count": d.get("count"), "mirror": d.get("mirror"), "attempts": d.get("attempts"),
            "elapsedMs": d.get("elapsedMs")}


def valid_text(t, limit: int) -> bool:
    return t is None or (isinstance(t, str) and len(t.encode()) <= limit and t == t.strip() and
                         not any(ord(ch) < 0x20 or 0x7f <= ord(ch) < 0xa0 or ch in "​‎‏‮⁦ " for ch in t))


def results_ok(doc: dict) -> tuple[bool, dict]:
    rs = doc.get("results") or []
    bad = []
    for r in rs:
        ok = (isinstance(r.get("index"), int) and valid_text(r.get("name"), 64) and r.get("name") and
              isinstance(r.get("url"), str) and r["url"].startswith(("http://", "https://")) and len(r["url"]) <= 256 and
              "@" not in urllib.parse.urlsplit(r["url"]).netloc and valid_text(r.get("country"), 64) and
              valid_text(r.get("codec"), 16) and valid_text(r.get("tags"), 128) and isinstance(r.get("bitrate"), int) and
              isinstance(r.get("hls"), bool))
        if not ok:
            bad.append(r.get("index"))
    urls = [r.get("url") for r in rs]
    return (not bad and len(set(urls)) == len(urls) and [r.get("index") for r in rs] == list(range(len(rs))),
            {"n_results": len(rs), "bad_indexes": bad, "duplicates": len(urls) - len(set(urls)),
             "codecs": sorted({r.get("codec") or "-" for r in rs}), "hls": sum(1 for r in rs if r.get("hls"))})


def access(base: str, auth: tuple[str, str]) -> dict:
    a, r = flow.Admin(base, *auth), {}
    d = L0(base)
    st, _, doc, _ = d.request("GET", path(QUERY))
    check(r, "no_session_401", st == 401, status=st)
    st, _, doc, _ = d.request("GET", path(QUERY), cookie="0" * 64)
    check(r, "bad_cookie_401", st == 401, status=st)
    cases = {"empty": PATH + "?q=", "too_long": path("a" * 81), "bad_utf8": PATH + "?q=%FF%FE",
             "bad_country": path(QUERY, "POL"), "repeated": PATH + "?q=a&q=b", "unknown": PATH + "?q=jazz&url=http://x",
             "missing": PATH}
    got = {}
    for name, p in cases.items():
        st, _, doc, _ = d.request("GET", p, cookie=a.sid)
        got[name] = (st, ((doc or {}).get("error") or {}).get("code"), ((doc or {}).get("error") or {}).get("reason"))
    check(r, "invalid_query_400", all(v[0] == 400 and v[1] == "invalid_query" for v in got.values()), cases=got)
    st, _, doc, _ = d.request("POST", path(QUERY), {}, cookie=a.sid, csrf=a.csrf)
    check(r, "post_405", st == 405, status=st)
    return r


def sampler(d: L0, stop: threading.Event, out: list) -> None:
    """GET /api/v2/system latency + GET /api/v2/audio frames while searches run."""
    while not stop.is_set():
        t0 = time.monotonic()
        st, _, _, dt = d.request("GET", "/api/v2/system", timeout=10)
        st2, _, doc, _ = d.request("GET", "/api/v2/audio", timeout=10)
        out.append({"t": t0, "sys": st, "sys_s": dt, "audio": st2, "state": (doc or {}).get("state"),
                    "frames": (doc or {}).get("pcmFrames")})
        time.sleep(0.2)


def real(base: str, auth: tuple[str, str], playing_id: int) -> tuple[dict, dict]:
    a, r = flow.Admin(base, *auth), {}
    snap, secs = play_saved(a, playing_id)
    check(r, "saved_station_playing_before", secs >= 0, seconds=round(secs, 1))
    stop, samples = threading.Event(), []
    th = threading.Thread(target=sampler, args=(L0(base), stop, samples), daemon=True)
    th.start()
    s1 = search(a, QUERY)
    doc1 = s1["doc"] or {}
    ok, det = results_ok(doc1) if s1["status"] == 200 else (False, {})
    check(r, "real_search_ok", s1["status"] == 200 and s1["first"] == 202 and 1 <= (doc1.get("search") or {}).get("count", 0) <= 20
          and doc1["search"]["mirror"] in MIRRORS and doc1["search"]["error"] is None and doc1["limits"] ==
          {"maxResults": 20, "queryMaxBytes": 80} and ok, **brief(s1), **det)
    check(r, "results_not_saved_yet", all(x.get("stationId") is None for x in doc1.get("results") or []))
    time.sleep(1.1)
    s2 = search(a, "radio", "pl")
    doc2 = s2["doc"] or {}
    codes = sorted({x.get("countryCode") for x in doc2.get("results") or []}, key=str)
    check(r, "country_filter_pl", s2["status"] == 200 and (doc2.get("search") or {}).get("count", 0) >= 1 and codes == ["PL"] and
          doc2["search"]["country"] == "PL" and results_ok(doc2)[0], **brief(s2), country_codes=codes)
    time.sleep(1.1)
    s3 = search(a, "zzqxjvw qqkpzv voxone")
    check(r, "empty_result_200", s3["status"] == 200 and (s3["doc"] or {}).get("search", {}).get("count") == 0 and
          (s3["doc"] or {}).get("results") == [], **brief(s3))
    time.sleep(1.1)
    s4 = search(a, "Trójka  Polskie\tRadio")
    check(r, "utf8_query_normalised", s4["status"] == 200 and (s4["doc"] or {}).get("search", {}).get("query") ==
          "Trójka Polskie Radio", **brief(s4))
    time.sleep(1.1)
    # The same query twice in a row: one search (same id) or, once it ended, the 1 s rate limit.
    st_a, _, da, _ = a.d.request("GET", path("rock"), cookie=a.sid)
    st_b, hb_, db, _ = a.d.request("GET", path("rock"), cookie=a.sid)
    ida, idb = ((da or {}).get("search") or {}).get("id"), ((db or {}).get("search") or {}).get("id")
    code_b = ((db or {}).get("error") or {}).get("code")
    check(r, "same_query_same_search", st_a == 202 and ((st_b in (200, 202) and ida == idb) or
                                                         (st_b == 429 and code_b == "search_rate_limited")),
          first=st_a, second=st_b, second_code=code_b, same_id=ida == idb)
    # Another query while one runs: 429 search_busy (or the rate limit) with Retry-After.
    st_c, hc, dc, _ = a.d.request("GET", path("blues"), cookie=a.sid)
    code_c = ((dc or {}).get("error") or {}).get("code")
    check(r, "other_query_429", st_c == 429 and code_c in ("search_busy", "search_rate_limited") and
          (hc.get("Retry-After") or "").isdigit(), status=st_c, code=code_c, retry_after=hc.get("Retry-After"))
    end = time.monotonic() + 20
    while time.monotonic() < end:
        st, _, d, _ = a.d.request("GET", f"{PATH}?id={ida}", cookie=a.sid)
        if st != 202:
            break
        time.sleep(0.4)
    check(r, "rock_search_finished", st == 200, status=st, count=((d or {}).get("search") or {}).get("count"))
    old = s1["id"]
    st, _, d, _ = a.d.request("GET", f"{PATH}?id={old}", cookie=a.sid)
    st2, d2, _ = a.playback({"action": "play", "searchId": old, "result": 0})
    check(r, "superseded_token_404", st == 404 and ((d or {}).get("error") or {}).get("code") == "search_not_found" and
          st2 == 404 and ((d2 or {}).get("error") or {}).get("code") == "search_not_found", poll=st, play=st2)
    stop.set()
    th.join(timeout=15)
    lat = sorted(x["sys_s"] for x in samples if x["sys"] == 200)
    frames = [x["frames"] for x in samples if x["audio"] == 200]
    check(r, "http_and_audio_alive_during_searches",
          len(lat) == len(samples) and len(samples) >= 10 and lat[-1] < 2.0 and
          all(x["state"] == "playing" for x in samples) and frames == sorted(frames) and frames[-1] > frames[0],
          samples=len(samples), system_p50_s=round(lat[len(lat) // 2], 3) if lat else None,
          system_max_s=round(lat[-1], 3) if lat else None, states=sorted({x["state"] for x in samples}, key=str))
    return r, {"searches": [brief(x) for x in (s1, s2, s3, s4)], "samples": len(samples)}


def play_saved(a: flow.Admin, sid: int, timeout: float = 25.0) -> tuple[dict | None, float]:
    """play by id; an already playing station answers 200 unchanged (no ticket)."""
    st, doc, _ = a.playback({"action": "play", "stationId": sid})
    if st == 200 and (doc or {}).get("ticket") is None:
        au = flow.audio(a.d)
        return au, (0.0 if au["state"] == "playing" and au["radio"]["stationId"] == sid else -1.0)
    return flow.wait_applied(a.d, doc["ticket"], "playing", sid, timeout)


def candidates(doc: dict) -> list[dict]:
    rs = [x for x in doc.get("results") or [] if x.get("stationId") is None and not x.get("hls") and
          (x.get("codec") or "").upper() in ("MP3", "AAC", "AAC+") and 32 <= (x.get("bitrate") or 128) <= 192]
    return rs


def play_result(a: flow.Admin, sid: int, idx: int, timeout: float = 25.0) -> tuple[int, dict | None, float, dict]:
    st, doc, _ = a.playback({"action": "play", "searchId": sid, "result": idx})
    if st != 202:
        return st, None, -1.0, doc or {}
    snap, secs = flow.wait_applied(a.d, doc["ticket"], "playing", None, timeout)
    return st, snap, secs, doc


def listen(base: str, auth: tuple[str, str], saved: list[int], console_mark=None) -> tuple[dict, dict]:
    a, r = flow.Admin(base, *auth), {}
    before = a.stations()
    snap, secs = play_saved(a, saved[0])
    check(r, "saved_station_playing_first", secs >= 0)
    s = search(a, QUERY)
    doc = s["doc"] or {}
    cands = candidates(doc)
    ws, mirror = wf.opened(base, a.sid)
    frames_raw: list[str] = []
    tried, chosen, snapshot = [], None, None
    for c in cands[:6]:
        st, snap, secs, pdoc = play_result(a, s["id"], c["index"])
        tried.append({"index": c["index"], "codec": c.get("codec"), "bitrate": c.get("bitrate"), "status": st,
                      "playing_s": round(secs, 1), "state": snap and snap["state"], "error": snap and snap["error"]})
        if secs >= 0:
            chosen, snapshot = c, snap
            check(r, "play_result_202", st == 202 and pdoc.get("station") is None and
                  pdoc.get("temporary") == {"name": c["name"]}, status=st)
            break
    check(r, "a_result_plays", chosen is not None, tried=tried, candidates=len(cands))
    if chosen is None:
        ws.abort()
        return r, {"tried": tried, "search": s["id"], "query": QUERY, "chosen": None}
    au = flow.audio(a.d)
    check(r, "status_temporary", au["radio"] == {"stationId": None, "stationName": chosen["name"], "temporary": True} and
          au["lastStationId"] is None and au["resumable"] is True and au["activeSource"] == "radio",
          radio_keys=sorted(au["radio"]), last=au["lastStationId"], resumable=au["resumable"])
    ev = flow.sound_evidence(a.d, 6.0)
    check(r, "temporary_sound_evidence", ev["all_playing"] and ev["frames_ok"],
          **{k: ev.get(k) for k in ("codec", "bitrate", "sampleRate", "frames_delta", "max_no_progress_ms",
                                    "vu_nonzero_samples")})
    after = a.stations()
    check(r, "nothing_saved", after["count"] == before["count"] and all(x["url"] != chosen["url"] for x in after["stations"]) and
          after["activeStationId"] is None, count=after["count"])
    host = urllib.parse.urlsplit(chosen["url"]).netloc
    leaks = flow.no_url_in_public(a.d, [chosen["url"], host])
    # The WebSocket mirror: temporary + name, never the URL.
    t_end = time.monotonic() + 3
    while time.monotonic() < t_end:
        try:
            m = ws.recv(0.5)
            frames_raw.append(json.dumps(m))
            mirror.apply(m)
        except TimeoutError:
            continue
    wa = mirror.state.get("audio") or {}
    ws.close()
    check(r, "ws_shows_temporary_without_url", wa.get("temporary") is True and wa.get("stationName") == chosen["name"] and
          wa.get("stationId") is None and not any(chosen["url"] in f or host in f for f in frames_raw),
          frames=len(frames_raw))
    check(r, "public_json_without_result_url", leaks == [], leaks=leaks)
    # STOP: silence, the station played before does not come back.
    st, d, _ = a.playback({"action": "stop"})
    snap, secs = flow.wait_applied(a.d, d["ticket"], "idle")
    time.sleep(6)
    au = flow.audio(a.d)
    check(r, "stop_does_not_return", st == 202 and secs >= 0 and au["state"] == "idle" and au["radio"]["stationId"] is None and
          au["resumable"] is True and au["lastStationId"] is None, state=au["state"])
    # PLAY without a station resumes the result (not the saved station played before it).
    st, d, _ = a.playback({"action": "play"})
    snap, secs = flow.wait_applied(a.d, d["ticket"], "playing", None, 25)
    check(r, "play_resumes_result", st == 202 and secs >= 0 and snap["radio"]["temporary"] is True and
          snap["radio"]["stationName"] == chosen["name"], status=st, seconds=round(secs, 1),
          station=d.get("station"), temporary=d.get("temporary"))
    # Another result replaces the temporary station (if a second one plays).
    other = None
    for c in cands:
        if c["index"] == chosen["index"] or c["index"] in [x["index"] for x in tried]:
            continue
        st, snap, secs, _ = play_result(a, s["id"], c["index"])
        if secs >= 0:
            other = c
            break
    if other is not None:
        au = flow.audio(a.d)
        check(r, "other_result_replaces", au["radio"]["stationName"] == other["name"] and au["radio"]["temporary"] is True)
    # A saved station replaces the temporary one; STOP + PLAY then resumes the saved station.
    snap, secs = play_saved(a, saved[1])
    st2, d2, _ = a.playback({"action": "stop"})
    flow.wait_applied(a.d, d2["ticket"], "idle")
    st3, d3, _ = a.playback({"action": "play"})
    snap3, secs3 = flow.wait_applied(a.d, d3["ticket"], "playing", saved[1])
    check(r, "saved_replaces_temporary", secs >= 0 and secs3 >= 0 and snap3["radio"]["temporary"] is False and
          snap3["lastStationId"] == saved[1])
    final = a.stations()
    check(r, "list_unchanged_after_listening", [(x["id"], x["url"]) for x in final["stations"]] ==
          [(x["id"], x["url"]) for x in before["stations"]])
    return r, {"search": s["id"], "chosen": chosen, "other": other, "tried": tried, "query": QUERY}


def add(base: str, auth: tuple[str, str], listened: dict) -> tuple[dict, dict]:
    a, r = flow.Admin(base, *auth), {}
    before = a.stations()
    if not listened.get("chosen"):
        check(r, "result_found_again", False, reason="nothing was listened to")
        return r, {}
    s = search(a, listened["query"])
    doc = s["doc"] or {}
    target = next((x for x in doc.get("results") or [] if x["url"] == listened["chosen"]["url"]), None)
    check(r, "result_found_again", target is not None and target["stationId"] is None)
    if target is None:
        return r, {}
    st, snap, secs, _ = play_result(a, s["id"], target["index"])
    session = snap and snap["session"]
    check(r, "temporary_playing_before_add", secs >= 0 and snap["radio"]["temporary"] is True)
    st, _, d, _ = a.call("POST", "/api/v2/stations", {"searchId": s["id"], "result": target["index"]})
    new_id = (d or {}).get("id")
    check(r, "add_result_201_adopted", st == 201 and d.get("result") == "created" and d.get("temporaryAdopted") is True and
          isinstance(new_id, int), status=st)
    time.sleep(1.5)
    au = flow.audio(a.d)
    check(r, "adopted_without_restart", au["radio"]["stationId"] == new_id and au["radio"]["temporary"] is False and
          au["session"] == session and au["state"] == "playing" and au["lastStationId"] == new_id,
          session_same=au["session"] == session, state=au["state"])
    lst = a.stations()
    row = next((x for x in lst["stations"] if x["id"] == new_id), None)
    check(r, "saved_with_result_data", row is not None and row["url"] == target["url"] and row["name"] == target["name"] and
          lst["count"] == before["count"] + 1 and lst["activeStationId"] == new_id)
    st, _, d, _ = a.call("POST", "/api/v2/stations", {"searchId": s["id"], "result": target["index"]})
    st2, _, d2, _ = a.call("POST", "/api/v2/stations", {"name": "Duplikat", "url": target["url"]})
    check(r, "duplicate_refused", st == 409 and (d or {}).get("error", {}).get("code") == "duplicate_url" and st2 == 409 and
          a.stations()["count"] == before["count"] + 1, by_result=st, by_url=st2)
    time.sleep(1.1)
    s2 = search(a, listened["query"])
    t2 = next((x for x in (s2["doc"] or {}).get("results") or [] if x["url"] == target["url"]), None)
    check(r, "new_search_marks_saved", t2 is not None and t2["stationId"] == new_id)
    st, d, _ = a.playback({"action": "play", "searchId": s2["id"], "result": t2["index"]}) if t2 else (0, {}, 0)
    au = flow.audio(a.d)
    check(r, "saved_result_plays_stable_id", st in (200, 202) and (d.get("station") or {}).get("id") == new_id and
          d.get("temporary") is None and au["radio"]["stationId"] == new_id and a.stations()["count"] == before["count"] + 1,
          status=st, result=d.get("result"))
    # A second result added while it does not play: not adopted, the playing station untouched.
    second = next((x for x in (s2["doc"] or {}).get("results") or [] if x["stationId"] is None), None)
    st, _, d, _ = a.call("POST", "/api/v2/stations", {"searchId": s2["id"], "result": second["index"]}) if second else (0, {}, {}, 0)
    id2 = (d or {}).get("id")
    au = flow.audio(a.d)
    check(r, "second_add_not_adopted", st == 201 and d.get("temporaryAdopted") is False and au["radio"]["stationId"] == new_id,
          status=st)
    st, d, _ = a.playback({"action": "stop"})
    flow.wait_applied(a.d, d["ticket"], "idle")
    final = a.stations()
    expected = [{"id": x["id"], "name": x["name"], "url": x["url"]} for x in final["stations"]]
    return r, {"added": [new_id, id2], "expected": expected, "count": final["count"]}


def after_restart(base: str, auth: tuple[str, str], expected: list[dict], old_search: int) -> dict:
    a, r = flow.Admin(base, *auth), {}
    lst = a.stations()
    got = [{"id": x["id"], "name": x["name"], "url": x["url"]} for x in lst["stations"]]
    check(r, "stations_persisted", got == expected and lst["load"]["status"] == "ok", count=lst["count"],
          load=lst["load"])
    au = flow.audio(a.d)
    check(r, "nothing_temporary_after_restart", au["state"] == "idle" and au["radio"]["temporary"] is False and
          au["radio"]["stationId"] is None and au["lastStationId"] is None and au["resumable"] is False,
          state=au["state"], resumable=au["resumable"])
    st, d, _ = a.playback({"action": "play"})
    check(r, "play_without_station_no_media", st == 409 and (d or {}).get("error", {}).get("code") == "no_media", status=st)
    st, _, d, _ = a.d.request("GET", f"{PATH}?id={old_search}", cookie=a.sid)
    st2, d2, _ = a.playback({"action": "play", "searchId": old_search, "result": 0})
    check(r, "old_search_gone", st == 404 and st2 == 404, poll=st, play=st2)
    s = search(a, QUERY, timeout=30)
    saved = [x for x in (s["doc"] or {}).get("results") or [] if x.get("stationId") is not None]
    check(r, "search_after_restart", s["status"] == 200 and (s["doc"] or {})["search"]["count"] >= 1 and
          all(x["stationId"] in [e["id"] for e in expected] for x in saved), **brief(s), saved_marked=len(saved))
    return r
