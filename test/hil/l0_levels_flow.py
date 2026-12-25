"""HIL procedure (M4a): user settings, the level model and the station selection against the real L0.

Imported by the HIL orchestrator, which owns the secrets (session ids, CSRF tokens) in its own
memory; nothing here prints or returns a secret, and stations are named by id only. Every phase
returns {check_name: {"pass": bool, ...non-secret details}}. The sound itself (no click, the
level heard) is the OWNER's listening check; these phases read the real AudioService through
GET /api/v2/audio (`volume` = the level applied by the engine, `level.output` = the mapped target).

Phases:
  selection_play(base, auth, ids)   in PLAY: next/previous/browse/select move only the highlight
                                    (no ticket, same session, same station, PCM keeps advancing),
                                    list edges without wrap, confirm of the playing station
                                    unchanged (no reload), confirm of another switches, cancel
  selection_stop(base, auth, ids)   in STOP: moves start nothing, confirm starts the highlight
  timeout(base, auth, ids)          returnTimeoutS=3 closes the selection (timeout), 0 keeps it
  levels(base, auth)                mapping on the real service, maxVolume as a hard limit, MUTE,
                                    LINE (fixed level, 409 for volume/mute, MUTE ended, local
                                    volume restored), settings errors without partial changes
  startup_last(base, auth, volume)  startupMode=last + volume -> debounced save; MUTE not saved
  after_restart(base, auth, want)   boot level from the saved settings, MUTE off, no autoplay,
                                    play without a station -> no_media
"""

import time

from l0_auth_flow import check, code_of
from l0_radio_flow import Admin, audio, wait_applied


def mapped(volume: int, max_volume: int) -> int:
    """The documented mapping (round half up); the device must agree with it."""
    return (volume * max_volume + 50) // 100


def settings(a: Admin) -> dict:
    return a.d.request("GET", "/api/v2/settings")[2]


def patch(a: Admin, body: dict) -> tuple[int, dict]:
    st, _, doc, _ = a.call("PATCH", "/api/v2/settings", body)
    return st, doc


def wait_level(a: Admin, want: int, timeout: float = 5.0) -> tuple[dict, float]:
    """Waits until the engine reports the given applied level (GET /api/v2/audio `volume`)."""
    t0 = time.monotonic()
    last = None
    while time.monotonic() - t0 < timeout:
        last = audio(a.d)
        if last["volume"] == want and not last["level"]["transition"]:
            return last, time.monotonic() - t0
        time.sleep(0.1)
    return last, -1.0


def unchanged_sound(a: Admin, before: dict, seconds: float = 2.0) -> dict:
    """Samples GET /api/v2/audio: the stream must stay the same one and keep producing PCM."""
    samples = []
    t0 = time.monotonic()
    while time.monotonic() - t0 < seconds:
        samples.append(audio(a.d))
        time.sleep(0.2)
    last = samples[-1]
    return {"same_station": all(s["radio"]["stationId"] == before["radio"]["stationId"] for s in samples),
            "same_session": all(s["session"] == before["session"] for s in samples),
            "no_new_requests": all(s["requests"]["accepted"] == before["requests"]["accepted"] for s in samples),
            "same_level": all(s["volume"] == before["volume"] for s in samples),
            "state": last["state"], "states_ok": all(s["state"] == before["state"] for s in samples),
            "frames_delta": last["pcmFrames"] - before["pcmFrames"]}


def quiet(ev: dict, playing: bool) -> bool:
    return (ev["same_station"] and ev["same_session"] and ev["no_new_requests"] and ev["same_level"] and
            ev["states_ok"] and (ev["frames_delta"] > 0 if playing else True))


def selection_play(base: str, auth: tuple[str, str], ids: list[int]) -> dict:
    a, r = Admin(base, *auth), {}
    st, doc, _ = a.playback({"action": "play", "stationId": ids[0]})
    snap, secs = wait_applied(a.d, doc["ticket"], "playing", ids[0]) if st == 202 else (None, -1.0)
    check(r, "start_first", secs >= 0, status=st, seconds_to_playing=round(secs, 2))
    base_ = audio(a.d)
    steps = []
    for action, want, result in (("previous", ids[0], "moved"), ("previous", ids[0], "unchanged"),
                                 ("next", ids[1], "moved"), ("next", ids[2], "moved"),
                                 ("next", ids[2], "unchanged"), ("previous", ids[1], "moved")):
        st, doc, _ = a.playback({"action": action})
        steps.append({"action": action, "status": st, "result": doc.get("result"), "ticket": doc.get("ticket"),
                      "highlight": (doc.get("selection") or {}).get("stationId"), "want": want, "want_result": result})
    # The first `previous` opens the selection on the playing (first) station: at the edge it
    # stays there but the opening is reported as `moved` (UX-PLY-002).
    check(r, "moves_highlight_only_no_wrap", all(x["status"] == 200 and x["ticket"] is None and
                                                 x["highlight"] == x["want"] and x["result"] == x["want_result"]
                                                 for x in steps), steps=steps)
    ev = unchanged_sound(a, base_)
    check(r, "sound_unchanged_until_confirm", quiet(ev, True), **ev)
    st, doc, _ = a.playback({"action": "select", "stationId": ids[0]})
    check(r, "select_playing_station", st == 200 and doc["selection"]["stationId"] == ids[0], status=st)
    before = audio(a.d)
    st, doc, _ = a.playback({"action": "confirm"})
    time.sleep(1.5)
    after = audio(a.d)
    check(r, "confirm_same_station_no_reload", st == 200 and doc["result"] == "unchanged" and doc["ticket"] is None and
          not doc["selection"]["open"] and doc["selection"]["lastClose"] == "confirmed" and
          after["session"] == before["session"] and after["attempts"] == before["attempts"] and
          after["requests"]["accepted"] == before["requests"]["accepted"] and after["state"] == "playing",
          status=st, result=doc.get("result"), session_delta=after["session"] - before["session"],
          attempts_delta=after["attempts"] - before["attempts"])
    st, doc, _ = a.playback({"action": "confirm"})
    check(r, "confirm_closed_409", (st, code_of(doc)) == (409, "no_selection"), status=st, code=code_of(doc))
    a.playback({"action": "next"})
    before = audio(a.d)
    st, doc, _ = a.playback({"action": "confirm"})
    snap, secs = wait_applied(a.d, doc["ticket"], "playing", ids[1]) if st == 202 else (None, -1.0)
    check(r, "confirm_other_switches", st == 202 and secs >= 0 and snap["session"] == before["session"] + 1,
          status=st, seconds_to_playing=round(secs, 2), session_delta=snap and snap["session"] - before["session"])
    base_ = audio(a.d)
    a.playback({"action": "browse"})
    st, doc, _ = a.playback({"action": "next"})
    st2, doc2, _ = a.playback({"action": "cancel"})
    ev = unchanged_sound(a, base_, 1.5)
    check(r, "cancel_changes_nothing", st2 == 200 and doc2["result"] == "cancelled" and
          doc2["selection"]["lastClose"] == "cancelled" and quiet(ev, True), status=st2, **ev)
    st, doc, _ = a.playback({"action": "cancel"})
    check(r, "cancel_again_unchanged", (st, doc.get("result")) == (200, "unchanged"), status=st)
    st, doc, _ = a.playback({"action": "select", "stationId": 999999})
    check(r, "select_unknown_404", (st, code_of(doc)) == (404, "station_not_found"), status=st, code=code_of(doc))
    return r


def selection_stop(base: str, auth: tuple[str, str], ids: list[int]) -> dict:
    a, r = Admin(base, *auth), {}
    st, doc, _ = a.playback({"action": "stop"})
    snap, secs = wait_applied(a.d, doc["ticket"], "idle") if st == 202 else (audio(a.d), 0.0)
    check(r, "stopped", secs >= 0 and snap["state"] == "idle", status=st)
    base_ = audio(a.d)
    a.playback({"action": "next"})
    st, doc, _ = a.playback({"action": "next"})
    ev = unchanged_sound(a, base_, 1.5)
    check(r, "moves_in_stop_start_nothing", st == 200 and doc["ticket"] is None and quiet(ev, False) and
          ev["state"] == "idle", status=st, highlight=doc["selection"]["stationId"], **ev)
    want = doc["selection"]["stationId"]
    st, doc, _ = a.playback({"action": "confirm"})
    snap, secs = wait_applied(a.d, doc["ticket"], "playing", want) if st == 202 else (None, -1.0)
    check(r, "confirm_in_stop_starts", st == 202 and secs >= 0, status=st, station=want,
          seconds_to_playing=round(secs, 2))
    return r


def timeout(base: str, auth: tuple[str, str], ids: list[int]) -> dict:
    a, r = Admin(base, *auth), {}
    st, doc = patch(a, {"returnTimeoutS": 3})
    check(r, "set_timeout_3", st == 200 and doc["settings"]["settings"]["returnTimeoutS"] == 3, status=st)
    base_ = audio(a.d)
    st, doc, _ = a.playback({"action": "next"})
    left = doc["selection"]["leftMs"]
    time.sleep(4.0)
    sel = audio(a.d)["selection"]
    ev = unchanged_sound(a, base_, 0.6)
    check(r, "timeout_closes_without_effect", st == 200 and 0 < left <= 3000 and not sel["open"] and
          sel["lastClose"] == "timeout" and quiet(ev, True), left_ms=left, last_close=sel["lastClose"], **ev)
    st, doc = patch(a, {"returnTimeoutS": 0})
    a.playback({"action": "next"})
    time.sleep(5.0)
    sel = audio(a.d)["selection"]
    check(r, "timeout_0_keeps_open", st == 200 and sel["open"] and sel["timeoutS"] == 0,
          open=sel["open"], left_ms=sel["leftMs"])
    a.playback({"action": "cancel"})
    st, doc = patch(a, {"returnTimeoutS": 10})
    check(r, "timeout_restored_10", st == 200, status=st)
    return r


def levels(base: str, auth: tuple[str, str]) -> dict:
    a, r = Admin(base, *auth), {}
    s0 = settings(a)
    check(r, "settings_public_get", s0["format"] == {"magic": "VXUS", "version": 1} and
          s0["restartRequired"] is False, load=s0["load"], settings=s0["settings"])
    mx = s0["settings"]["maxVolume"]
    rows = []
    for v in (50, 100, 0, 37):
        st, doc, _ = a.playback({"action": "volume", "volume": v})
        snap, secs = wait_level(a, mapped(v, mx))
        rows.append({"volume": v, "status": st, "output": doc.get("level", {}).get("output"),
                     "want": mapped(v, mx), "applied": snap["volume"], "seconds": round(secs, 2)})
    check(r, "mapping_on_real_service", all(x["status"] in (200, 202) and x["output"] == x["want"] and
                                            x["seconds"] >= 0 for x in rows), max_volume=mx, rows=rows)
    st, doc = patch(a, {"maxVolume": 40})
    snap, secs = wait_level(a, mapped(37, 40))
    check(r, "lower_limit_lowers_output", st == 200 and doc["result"] == "changed" and secs >= 0,
          status=st, applied=snap["volume"], want=mapped(37, 40))
    st, doc, _ = a.playback({"action": "volume", "volume": 100})
    snap, secs = wait_level(a, 40)
    check(r, "volume_100_is_limit", st == 202 and secs >= 0 and snap["volume"] == 40, applied=snap["volume"])
    st, doc, _ = a.playback({"action": "volume", "volume": 60})
    wait_level(a, mapped(60, 40))
    st, doc, _ = a.playback({"action": "mute", "muted": True})
    snap, secs = wait_level(a, 0)
    check(r, "mute_silences_keeps_volume", st == 202 and secs >= 0 and snap["level"]["muted"] and
          snap["level"]["volume"] == 60, applied=snap["volume"], level=snap["level"])
    st, doc, _ = a.playback({"action": "volume", "volume": 30})
    time.sleep(0.8)
    snap = audio(a.d)
    check(r, "volume_while_muted_stays_silent", st == 202 and snap["volume"] == 0 and snap["level"]["volume"] == 30 and
          snap["level"]["muted"], status=st, applied=snap["volume"], level=snap["level"])
    st, doc, _ = a.playback({"action": "mute", "muted": False})
    snap, secs = wait_level(a, mapped(30, 40))
    check(r, "unmute_restores", st == 202 and secs >= 0, applied=snap["volume"])
    a.playback({"action": "mute", "muted": True})
    wait_level(a, 0)
    # LINE: fixed at maxVolume through a short muted transition; never above the limit.
    t0 = time.monotonic()
    st, doc = patch(a, {"outputMode": "line"})
    series = []
    while time.monotonic() - t0 < 2.0:
        x = audio(a.d)
        series.append({"t": round(time.monotonic() - t0, 2), "applied": x["volume"], "transition": x["level"]["transition"]})
        time.sleep(0.05)
    snap = audio(a.d)
    check(r, "line_fixed_level", st == 200 and snap["volume"] == 40 and snap["level"]["output"] == 40 and
          snap["level"]["outputMode"] == "line" and not snap["level"]["muted"] and
          not snap["level"]["volumeAdjustable"] and not snap["level"]["muteAvailable"] and
          snap["level"]["encoderModeEffective"] == "navigation" and doc["settings"]["effective"]["maxVolumeLabel"] == "Poziom LINE",
          applied=snap["volume"], level=snap["level"])
    # Seeing the 300 ms muted transition through HTTP polling depends on timing (the PATCH answers
    # after the flash write), so it is recorded, not required; the host test proves the pass via 0.
    check(r, "line_transition_never_above_limit", bool(series) and all(x["applied"] <= 40 for x in series),
          samples=len(series), transition_observed=any(x["transition"] for x in series),
          zero_observed=any(x["applied"] == 0 for x in series), series=series[:12],
          max_applied=max((x["applied"] for x in series), default=None))
    before = audio(a.d)
    codes = []
    for body in ({"action": "volume", "volume": 10}, {"action": "mute", "muted": True}, {"action": "mute", "muted": False}):
        st, doc, _ = a.playback(body)
        codes.append((st, code_of(doc)))
    after = audio(a.d)
    check(r, "line_volume_mute_409", all(c == (409, "unsupported_in_output_mode") for c in codes) and
          after["requests"]["accepted"] == before["requests"]["accepted"] and after["volume"] == 40 and
          after["level"]["volume"] == 30, codes=codes, applied=after["volume"], kept_local=after["level"]["volume"])
    st, doc = patch(a, {"outputMode": "local"})
    snap, secs = wait_level(a, mapped(30, 40))
    check(r, "local_restores_volume_without_mute", st == 200 and secs >= 0 and not snap["level"]["muted"] and
          snap["level"]["volume"] == 30, applied=snap["volume"], level=snap["level"])
    s1 = settings(a)
    bad = []
    for body, field in (({"maxVolume": 0}, "maxVolume"), ({"maxVolume": 101}, "maxVolume"),
                        ({"returnTimeoutS": 121}, "returnTimeoutS"), ({"startupVolume": 101}, "startupVolume"),
                        ({"maxVolume": 50, "startupVolume": 200}, "startupVolume"),
                        ({"outputMode": "LINE"}, "outputMode")):
        st, doc = patch(a, body)
        bad.append({"body": list(body), "status": st, "code": code_of(doc),
                    "field": (doc.get("error") or {}).get("field"), "want": field})
    for body in ({"lastVolume": 10}, {"volume": 10}, {}):
        st, doc = patch(a, body)
        bad.append({"body": list(body), "status": st, "code": code_of(doc), "field": None, "want": None})
    s2 = settings(a)
    check(r, "settings_errors_no_partial_change", all(x["status"] == 400 and x["field"] == x["want"] for x in bad) and
          s2["settings"] == s1["settings"], rows=bad)
    st, doc = patch(a, {"maxVolume": 40})
    check(r, "same_value_unchanged", st == 200 and doc["result"] == "unchanged" and doc["ticket"] is None, status=st)
    return r


def startup_last(base: str, auth: tuple[str, str], volume: int) -> dict:
    a, r = Admin(base, *auth), {}
    st, doc = patch(a, {"startupMode": "last"})
    check(r, "startup_last", st == 200 and doc["settings"]["settings"]["startupMode"] == "last", status=st)
    a.playback({"action": "volume", "volume": volume - 5})
    st, doc, _ = a.playback({"action": "volume", "volume": volume})
    t0 = time.monotonic()
    saved = None
    while time.monotonic() - t0 < 6.0:
        saved = settings(a)["settings"]["lastVolume"]
        if saved == volume:
            break
        time.sleep(0.25)
    dt = time.monotonic() - t0
    check(r, "last_volume_debounced", saved == volume and dt >= 1.5, saved=saved, seconds=round(dt, 2))
    st, doc, _ = a.playback({"action": "mute", "muted": True})
    time.sleep(2.8)
    s = settings(a)
    check(r, "mute_not_persisted", st == 202 and s["settings"]["lastVolume"] == volume, saved=s["settings"]["lastVolume"])
    return r


def after_restart(base: str, auth: tuple[str, str], want_volume: int, max_volume: int) -> dict:
    a, r = Admin(base, *auth), {}
    x = audio(a.d)
    s = settings(a)
    check(r, "settings_persisted", s["load"] == {"status": "ok", "reason": None} and
          s["settings"]["startupMode"] == "last" and s["settings"]["lastVolume"] == want_volume and
          s["settings"]["maxVolume"] == max_volume, load=s["load"], settings=s["settings"])
    check(r, "boot_level_from_settings", x["level"]["volume"] == want_volume and not x["level"]["muted"] and
          x["volume"] == mapped(want_volume, max_volume), level=x["level"], applied=x["volume"])
    check(r, "no_autoplay", x["state"] == "idle" and not x["source"] and x["radio"]["stationId"] is None and
          x["lastStationId"] is None and not x["selection"]["open"], state=x["state"])
    st, doc, _ = a.playback({"action": "play"})
    check(r, "play_without_media_409", (st, code_of(doc)) == (409, "no_media"), status=st, code=code_of(doc))
    return r
