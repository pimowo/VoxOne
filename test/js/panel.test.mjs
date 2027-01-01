// Unit tests of the panel's pure modules (M4c): WebSocket store (seq/rev, resync), the live
// link (backoff, liveness, session end, offline), forms (settings PATCH, conflicts, station
// validation, field errors), view models (no optimistic state, LINE), texts and the REST client.
// Plus a source scan: no markup sinks or eval anywhere in web/.
// M4d: search field validation, result rows (saved / temporary GRA), result host, search error
// texts, the temporary station in "now playing" and PLAY after STOP of a result (resumable).
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';

import {
  DISPLAY_KEYS, DISPLAY_LABEL, displayHints, displayUrl, inputChoices, inputCurrent, inputStateText, pauseText,
  readDisplayForm, readSettingsForm, validateDisplay, remoteChanges, searchQueryProblem, settingsConflicts, settingsError, settingsHints,
  settingsPatch, stationError, urlHost, validateSettings, validateStation,
} from '../../web/forms.mjs';
import { backoffMs, createLive } from '../../web/live.mjs';
import {
  isPending, levelView, nowPlaying, searchRows, selectionView, sourcesView, stationRows, vuView,
} from '../../web/model.mjs';
import { createRest } from '../../web/rest.mjs';
import { apply, emptyStore, SECTIONS } from '../../web/store.mjs';
import {
  audioErrorText, audioStateText, bitrateText, errorText, NETWORK_ERROR, uptimeText,
} from '../../web/texts.mjs';

const WEB = new URL('../../web/', import.meta.url).pathname;

const hello = { type: 'hello', seq: 1, protocol: 1, api: 'voxone.v2', sections: SECTIONS,
  limits: { maxMessage: 512, pingS: 20, idleS: 60 }, readOnly: true };
const revs = Object.fromEntries(SECTIONS.map((s) => [s, 1]));
const level = { outputMode: 'local', volume: 25, muted: false, maxVolume: 75, output: 19, volumeAdjustable: true,
  muteAvailable: true, encoderMode: 'volume', encoderModeEffective: 'volume', transition: false, applied: 19 };
const audio = { state: 'playing', error: 'none', cause: 'none', httpStatus: 0, retries: 0, maxRetries: 10,
  hls: false, codec: 'MP3', sampleRate: 44100, streamStation: null, title: 'Artysta - Tytuł', activeSource: 'radio',
  stationId: 1, stationName: 'Radio A', lastStationId: 1, requests: { accepted: 3, applied: 3 }, retryInMs: 0 };
const snapshot = (seq = 2) => ({ type: 'snapshot', seq, revs,
  state: { audio, meter: { bitrate: 128000, vu: { left: 128, right: 64 } }, level,
    selection: { open: false, count: 2 }, settings: null, config: null, stations: { count: 2, changes: 2 }, system: null } });

test('store: hello, snapshot, updates in order; duplicates and stale revs ignored', () => {
  let r = apply(emptyStore(), hello);
  assert.equal(r.result, 'hello');
  r = apply(r.store, snapshot());
  assert.equal(r.result, 'snapshot');
  assert.deepEqual(r.changed, SECTIONS);
  assert.equal(r.store.ready, true);
  r = apply(r.store, { type: 'update', seq: 3, section: 'level', rev: 2, data: { ...level, volume: 40 } });
  assert.equal(r.result, 'update');
  assert.equal(r.store.state.level.volume, 40);
  // Same rev again (or older): not applied, the order still advances.
  r = apply(r.store, { type: 'update', seq: 4, section: 'level', rev: 2, data: { ...level, volume: 99 } });
  assert.equal(r.result, 'duplicate');
  assert.equal(r.store.state.level.volume, 40);
  r = apply(r.store, { type: 'pong', seq: 5 });
  assert.equal(r.result, 'pong');
  assert.equal(r.store.seq, 5);
});

test('store: a gap asks for a resync; updates wait for the next snapshot', () => {
  let s = apply(apply(emptyStore(), hello).store, snapshot()).store;
  let r = apply(s, { type: 'update', seq: 4, section: 'level', rev: 2, data: level });  // 3 lost
  assert.equal(r.result, 'gap');
  assert.equal(r.store.resyncing, true);
  r = apply(r.store, { type: 'update', seq: 5, section: 'level', rev: 3, data: { ...level, volume: 1 } });
  assert.equal(r.result, 'skipped');
  assert.equal(r.store.state.level.volume, 25);
  r = apply(r.store, snapshot(6));
  assert.equal(r.result, 'snapshot');
  assert.equal(r.store.resyncing, false);
  s = r.store;
  assert.equal(apply(s, { type: 'update', seq: 8, section: 'audio', rev: 5, data: audio }).result, 'gap');
});

test('store: malformed or out-of-protocol messages are rejected', () => {
  assert.equal(apply(emptyStore(), snapshot()).result, 'bad');  // before hello
  assert.equal(apply(emptyStore(), { ...hello, protocol: 2 }).result, 'bad');
  assert.equal(apply(emptyStore(), { ...hello, readOnly: false }).result, 'bad');
  assert.equal(apply(emptyStore(), null).result, 'bad');
  const s = apply(apply(emptyStore(), hello).store, snapshot()).store;
  assert.equal(apply(s, { type: 'update', seq: 3, section: '__proto__', rev: 2, data: {} }).result, 'bad');
  assert.equal(apply(s, { type: 'command', seq: 3 }).result, 'bad');
  assert.equal(apply(s, { type: 'update', seq: '3', section: 'level', rev: 2 }).result, 'bad');
});

// --- live link with a fake socket and fake timers -------------------------------------------

function harness({ probe = async () => 'ok' } = {}) {
  let clock = 0;
  const timers = [];
  const sockets = [];
  class FakeWs {
    constructor(url, proto) {
      this.url = url; this.proto = proto; this.readyState = 0; this.sent = []; this.closedBy = null;
      sockets.push(this);
    }
    send(t) { this.sent.push(JSON.parse(t)); }
    close(code) { this.closedBy = code ?? 1000; this.readyState = 3; }
    open() { this.readyState = 1; this.onopen?.(); }
    msg(m) { this.onmessage?.({ data: JSON.stringify(m) }); }
    drop(code) { this.readyState = 3; this.onclose?.({ code }); }
  }
  const states = [];
  const statuses = [];
  const live = createLive({
    url: 'ws://dev/api/v2/ws', WebSocketImpl: FakeWs, probe,
    onState: (store, changed) => states.push([store, changed]),
    onStatus: (s, d) => statuses.push(d ? `${s}:${d}` : s),
    setTimeout: (fn, ms) => { const t = { fn, at: clock + ms, done: false }; timers.push(t); return t; },
    clearTimeout: (t) => { if (t) t.done = true; },
    now: () => clock, random: () => 0.5, pingMs: 20000, deadMs: 45000,
  });
  const advance = async (ms) => {
    const end = clock + ms;
    for (;;) {
      const due = timers.filter((t) => !t.done && t.at <= end).sort((a, b) => a.at - b.at)[0];
      if (!due) break;
      clock = due.at;
      due.done = true;
      due.fn();
      await new Promise((r) => setImmediate(r));
    }
    clock = end;
    await new Promise((r) => setImmediate(r));
  };
  return { live, sockets, states, statuses, advance, flush: () => new Promise((r) => setImmediate(r)) };
}

test('live: snapshot -> live; app ping every 20 s; gap -> resync', async () => {
  const h = harness();
  const ws = h.sockets[0];
  assert.equal(ws.url, 'ws://dev/api/v2/ws');
  assert.equal(ws.proto, 'voxone.v2');
  ws.open();
  ws.msg(hello);
  ws.msg(snapshot());
  assert.deepEqual(h.statuses, ['live']);
  assert.equal(h.states.length, 1);
  await h.advance(20000);
  assert.deepEqual(ws.sent, [{ type: 'ping' }]);
  ws.msg({ type: 'pong', seq: 3 });
  ws.msg({ type: 'update', seq: 5, section: 'level', rev: 2, data: level });  // 4 lost
  assert.deepEqual(ws.sent.at(-1), { type: 'resync' });
  ws.msg(snapshot(6));
  assert.equal(h.states.length, 2);
  h.live.stop();
});

test('live: 4001 ends the session without reconnecting', async () => {
  const h = harness();
  h.sockets[0].open();
  h.sockets[0].msg(hello);
  h.sockets[0].msg(snapshot());
  h.sockets[0].drop(4001);
  await h.flush();
  assert.deepEqual(h.statuses, ['live', 'session_ended']);
  await h.advance(60000);
  assert.equal(h.sockets.length, 1);
});

test('live: drops reconnect with backoff; a gone session (probe) returns to login', async () => {
  let answer = 'ok';
  const h = harness({ probe: async () => answer });
  h.sockets[0].open();
  h.sockets[0].drop(1006);
  await h.flush();
  assert.deepEqual(h.statuses, ['reconnecting']);
  await h.advance(999);
  assert.equal(h.sockets.length, 1);
  await h.advance(1);  // 1 s (+-20 %, random 0.5 -> exactly 1000)
  assert.equal(h.sockets.length, 2);
  answer = 'offline';
  h.sockets[1].drop(1006);
  await h.flush();
  assert.equal(h.statuses.at(-1), 'offline');
  await h.advance(2000);
  assert.equal(h.sockets.length, 3);
  answer = 'unauthenticated';
  h.sockets[2].drop(1006);
  await h.flush();
  assert.equal(h.statuses.at(-1), 'session_ended:unauthenticated');
  await h.advance(60000);
  assert.equal(h.sockets.length, 3);
  assert.deepEqual([0, 1, 2, 3, 4, 9].map((a) => backoffMs(a, () => 0.5)), [1000, 2000, 4000, 8000, 15000, 15000]);
});

test('live: a silent connection (device restarted, no close frame) is dropped after 45 s', async () => {
  const h = harness();
  const ws = h.sockets[0];
  ws.open();
  ws.msg(hello);
  ws.msg(snapshot());
  await h.advance(40000);  // pings go out, nothing comes back
  assert.equal(ws.closedBy, null);
  await h.advance(20000);
  assert.ok(ws.closedBy !== null);
  assert.equal(h.statuses.at(-1), 'reconnecting');
  await h.advance(1000);
  assert.equal(h.sockets.length, 2);
  h.live.stop();
});

test('live: a malformed message drops the connection', async () => {
  const h = harness();
  h.sockets[0].open();
  h.sockets[0].msg({ type: 'snapshot', seq: 1, state: {}, revs: {} });  // no hello first
  await h.flush();
  assert.equal(h.sockets[0].closedBy, 1000);
  assert.equal(h.statuses.at(-1), 'reconnecting');
  h.live.stop();
});

// --- view models ----------------------------------------------------------------------------

test('now playing: only confirmed state, nothing invented', () => {
  const np = nowPlaying({ audio, meter: { bitrate: 128000 } });
  assert.equal(np.station, 'Radio A');
  assert.equal(np.stateText, 'Gra');
  assert.deepEqual([np.codec, np.bitrate, np.sampleRate], ['MP3', '128 kb/s', '44,1 kHz']);
  const connecting = nowPlaying({ audio: { ...audio, state: 'connecting' }, meter: { bitrate: 128000 } });
  assert.equal(connecting.playing, false);
  assert.equal(connecting.stateText, 'Łączenie…');
  assert.equal(connecting.bitrate, null);  // no metadata claims before playing
  const idle = nowPlaying({ audio: { ...audio, state: 'idle', title: 'old' } });
  assert.equal(idle.station, null);
  assert.equal(idle.title, null);
  assert.equal(idle.live, false);
  assert.equal(nowPlaying({}).known, false);
  const retry = { ...audio, state: 'retrying', error: 'http_status', httpStatus: 503, retries: 2, retryInMs: 4200 };
  assert.equal(audioStateText(retry), 'Ponowna próba za 5 s (2/10)');
  assert.match(audioErrorText(retry), /HTTP 503/);
  assert.match(audioErrorText({ ...audio, state: 'error', error: 'retries_exhausted', cause: 'timeout' }),
    /Wyczerpano próby.*nie odpowiada/);
  assert.equal(audioErrorText(audio), '');
  // GEN2-27: TLS refusals name the reason; no clock is its own, transient, state.
  assert.equal(audioErrorText({ ...audio, state: 'error', error: 'tls', tls: 'cert_name_mismatch' }),
    'Odrzucono certyfikat serwera HTTPS (nazwa nie pasuje do adresu).');
  assert.equal(audioErrorText({ ...audio, state: 'error', error: 'tls', tls: 'none' }), 'Odrzucono certyfikat serwera HTTPS.');
  assert.match(audioErrorText({ ...audio, state: 'retrying', error: 'time_unavailable', tls: 'time_unavailable' }),
    /synchronizację zegara/);
  assert.equal(vuView({ audio: { ...audio, state: 'idle' }, meter: { vu: { left: 200, right: 0 } } }), null);
  assert.deepEqual(vuView({ audio, meter: { vu: { left: 255, right: 0 } } }), { left: 1, right: 0 });
});

test('sources: VoxOneBT state from the device, never the stopped radio', () => {
  assert.equal(sourcesView({}).known, false);
  const bt = { state: 'playing', present: true, compatible: true, pcmUnity: true, firmware: '0.7.0', protocol: 2,
    connected: true, playing: true, sampleRate: 44100, codec: null, bitrate: null, artist: 'Artysta', title: 'Utwór',
    album: null, metaSeq: 3, volumeSession: true, route: { on: true, applied: true, sampleRate: 44100 } };
  const sources = { api: 'voxone.v2', active: 'bluetooth', switching: false, writable: true,
    available: [{ id: 'radio', name: 'Radio internetowe', active: false }, { id: 'bluetooth', name: 'VoxOneBT', active: true }],
    bluetooth: bt };
  const sv = sourcesView({ sources });
  assert.deepEqual(sv.available.map((x) => x.id), ['radio', 'bluetooth']);
  assert.equal(sv.bt.stateText, 'Gra');
  const state = { audio: { ...audio, state: 'idle', activeSource: 'bluetooth', stationName: 'Radio A' }, sources,
    meter: { vu: { left: 255, right: 0 } } };
  const np = nowPlaying(state);
  assert.equal(np.bt, true);
  assert.equal(np.source, 'VoxOneBT');
  assert.equal(np.station, null);  // no album: placeholder, never the radio's station
  assert.equal(np.placeholder, 'Brak metadanych');
  assert.equal(np.title, 'Artysta – Utwór');
  assert.deepEqual([np.codec, np.bitrate, np.sampleRate], [null, null, '44,1 kHz']);
  assert.equal(np.live, true);
  assert.deepEqual(vuView(state), { left: 1, right: 0 });
  const paused = nowPlaying({ ...state, sources: { ...sources, bluetooth: { ...bt, state: 'paused', playing: false } } });
  assert.deepEqual([paused.live, paused.stateText, paused.sampleRate], [false, 'Pauza', null]);
  assert.equal(vuView({ ...state, sources: { ...sources, bluetooth: { ...bt, state: 'paused', playing: false } } }), null);
  const waiting = nowPlaying({ ...state, sources: { ...sources, bluetooth: { ...bt, state: 'ready', connected: false,
    playing: false, artist: null, title: null, sampleRate: null } } });
  assert.deepEqual([waiting.placeholder, waiting.stateText, waiting.canResume], ['Brak telefonu', 'Czekam na telefon', false]);
  const lost = nowPlaying({ ...state, sources: { ...sources, bluetooth: { ...bt, state: 'lost', connected: true } } });
  assert.deepEqual([lost.placeholder, lost.title, lost.live], ['Moduł niedostępny', null, false]);
});

test('sources: Home Assistant is a plain source, its own state, no URL', () => {
  const ha = { state: 'idle', error: null, httpStatus: null, mediaId: 0, title: null, artist: null, album: null,
    finished: 0, errors: 0, tls: 'verified', tlsError: null, urlMaxBytes: 768 };
  const sources = { api: 'voxone.v2', active: 'home_assistant', switching: false, writable: true,
    available: [{ id: 'radio', name: 'Radio internetowe', active: false },
      { id: 'home_assistant', name: 'Home Assistant', active: true }], bluetooth: null, homeAssistant: ha };
  const sv = sourcesView({ sources });
  assert.deepEqual(sv.available.map((x) => x.id), ['radio', 'home_assistant']);
  assert.equal(sv.ha.stateText, 'Czeka na Home Assistant');
  const state = { audio: { ...audio, state: 'idle', activeSource: 'home_assistant', stationName: 'Radio A' }, sources,
    meter: { vu: { left: 255, right: 0 } } };
  const idle = nowPlaying(state);
  assert.deepEqual([idle.ha, idle.source, idle.station, idle.placeholder, idle.live, idle.playing, idle.canResume],
    [true, 'Home Assistant', null, 'Brak mediów', false, false, false]);
  assert.equal(idle.title, null);  // never the radio's
  assert.equal(vuView(state), null);
  const playing = { ...state, audio: { ...state.audio, state: 'playing' },
    sources: { ...sources, homeAssistant: { ...ha, state: 'playing', mediaId: 2, title: 'Dzwonek', artist: 'HA',
      album: 'Ogłoszenia', host: 'ha.local:8123' } } };
  const np = nowPlaying(playing);
  assert.deepEqual([np.title, np.station, np.live, np.stateText, np.host], ['HA – Dzwonek', 'Ogłoszenia', true, 'Gra', 'ha.local:8123']);
  assert.deepEqual(vuView(playing), { left: 1, right: 0 });
  const err = nowPlaying({ ...state, sources: { ...sources, homeAssistant: { ...ha, state: 'error', error: 'http_status',
    httpStatus: 404 } } });
  assert.match(err.errorText, /HTTP 404/);
  const tlsErr = nowPlaying({ ...state, sources: { ...sources, homeAssistant: { ...ha, state: 'error', error: 'tls',
    tlsError: 'cert_expired' } } });
  assert.equal(tlsErr.errorText, 'Odrzucono certyfikat serwera HTTPS (certyfikat wygasł).');
  const fin = nowPlaying({ ...state, sources: { ...sources, homeAssistant: { ...ha, state: 'finished', title: 'Koniec' } } });
  assert.deepEqual([fin.stateText, fin.live, fin.title], ['Zakończono', false, 'Koniec']);
});

test('level: LINE disables volume and MUTE', () => {
  assert.deepEqual([levelView({ level }).adjustable, levelView({ level }).muteAvailable], [true, true]);
  const line = levelView({ level: { ...level, outputMode: 'line', volumeAdjustable: false, muteAvailable: false } });
  assert.equal(line.line, true);
  assert.equal(line.adjustable, false);
  assert.equal(line.muteAvailable, false);
  // Even if a document claimed otherwise, LINE never offers the controls.
  const odd = levelView({ level: { ...level, outputMode: 'line' } });
  assert.deepEqual([odd.adjustable, odd.muteAvailable], [false, false]);
});

test('selection and station rows follow the device (pending choice, GRA only when playing)', () => {
  const selection = { open: true, stationId: 2, stationName: 'Radio B', index: 1, count: 2, timeoutS: 10, leftMs: 9000 };
  const sv = selectionView({ selection });
  assert.deepEqual([sv.open, sv.name, sv.position, sv.first, sv.last], [true, 'Radio B', '2 z 2', false, true]);
  const list = { stations: [{ id: 1, name: 'Radio A', url: 'http://a/', hls: false }, { id: 2, name: 'Radio B', url: 'http://b/', hls: true }] };
  const rows = stationRows(list, { audio, selection });
  assert.deepEqual(rows.map((r) => [r.playing, r.selected, r.first, r.last]), [[true, false, true, false], [false, true, false, true]]);
  const connecting = stationRows(list, { audio: { ...audio, state: 'connecting' } });
  assert.deepEqual(connecting.map((r) => [r.playing, r.starting]), [[false, true], [false, false]]);
  assert.equal(isPending(4, { audio }), true);
  assert.equal(isPending(3, { audio }), false);
  assert.equal(isPending(null, { audio }), false);
});

// --- forms ----------------------------------------------------------------------------------

const settingsDoc = {
  settings: { maxVolume: 75, startupMode: 'fixed', startupVolume: 25, lastVolume: 25, outputMode: 'local',
    encoderMode: 'volume', returnTimeoutS: 10 },
  limits: { maxVolume: { min: 1, max: 100 }, startupVolume: { min: 0, max: 100 }, returnTimeoutS: { min: 0, max: 120 } },
  restartRequired: false,
};

test('settings: one PATCH with exactly the changed keys; validation; field errors', () => {
  const base = settingsDoc.settings;
  const v = readSettingsForm({ maxVolume: '60', outputMode: 'line', startupMode: 'fixed', startupVolume: '25', encoderMode: 'volume' });
  assert.deepEqual(settingsPatch(base, v), { maxVolume: 60, outputMode: 'line' });
  assert.deepEqual(settingsPatch(base, readSettingsForm({ ...base, maxVolume: '75', startupVolume: '25' })), {});
  assert.deepEqual(validateSettings(v, settingsDoc), {});
  const bad = readSettingsForm({ maxVolume: '0', outputMode: 'x', startupMode: 'fixed', startupVolume: '101', encoderMode: 'volume' });
  assert.deepEqual(Object.keys(validateSettings(bad, settingsDoc)).sort(), ['maxVolume', 'outputMode', 'startupVolume']);
  assert.equal(readSettingsForm({ maxVolume: '1e2' }).maxVolume, null);
  // "last": the fixed value is inactive, not validated.
  const last = readSettingsForm({ maxVolume: '75', outputMode: 'local', startupMode: 'last', startupVolume: '', encoderMode: 'volume' });
  assert.deepEqual(validateSettings(last, settingsDoc), {});
  assert.deepEqual(settingsPatch(base, last), { startupMode: 'last' });
  const e = settingsError(400, { error: { code: 'invalid_value', reason: 'out_of_range', field: 'maxVolume' } });
  assert.equal(e.field, 'maxVolume');
  assert.equal(settingsError(400, { error: { code: 'invalid_value', field: '<b>' } }).field, null);
  assert.equal(settingsError(0, null).text, NETWORK_ERROR);
  const c = settingsError(409, { error: { code: 'conflict' } });  // M5b: revision precondition
  assert.equal(c.field, null);
  assert.match(c.text, /zmieniono w międzyczasie/);
  const h = settingsHints(v, settingsDoc);
  assert.equal(h.maxVolumeLabel, 'Poziom LINE');
  assert.match(h.encoderMode, /nawigacja/);
  assert.match(h.applies, /od razu/);
  assert.match(settingsHints(v, { ...settingsDoc, restartRequired: true }).applies, /ponownym uruchomieniu/);
});

test('settings: another window changed a key -> announced; the same key -> conflict', () => {
  const base = settingsDoc.settings;
  const remote = { ...base, maxVolume: 50, encoderMode: 'navigation' };
  assert.deepEqual(remoteChanges(base, remote), ['maxVolume', 'encoderMode']);
  const mine = readSettingsForm({ maxVolume: '60', outputMode: 'local', startupMode: 'fixed', startupVolume: '25', encoderMode: 'volume' });
  assert.deepEqual(settingsConflicts(base, remote, mine), ['maxVolume']);
  // The PATCH never carries keys the user did not touch (encoderMode stays as the other window set it).
  assert.deepEqual(settingsPatch(base, mine), { maxVolume: 60 });
  assert.deepEqual(settingsConflicts(base, remote, readSettingsForm({ ...base, maxVolume: '50', startupVolume: '25' })), []);
});

// --- M5c: display settings and the local input mode ----------------------------------------

const displayDoc = {
  revision: 7,
  settings: { ...settingsDoc.settings, brightness: 100, scrollSpeed: 40, scrollPauseDs: 15 },
  limits: { ...settingsDoc.limits, brightness: { min: 5, max: 100 }, scrollSpeed: { min: 10, max: 120 },
    scrollPauseDs: { min: 0, max: 100 } },
};

test('display: only the changed display keys; pause in seconds; limits from the device', () => {
  const base = displayDoc.settings;
  const same = readDisplayForm({ brightness: '100', scrollSpeed: '40', scrollPause: '1,5', returnTimeoutS: '10' });
  assert.deepEqual(settingsPatch(base, same, DISPLAY_KEYS), {});
  const v = readDisplayForm({ brightness: '35', scrollSpeed: '40', scrollPause: '0.8', returnTimeoutS: '0' });
  assert.deepEqual(settingsPatch(base, v, DISPLAY_KEYS), { brightness: 35, scrollPauseDs: 8, returnTimeoutS: 0 });
  assert.deepEqual(validateDisplay(v, displayDoc), {});
  // the audio form never sends display keys and the display form never sends audio keys
  assert.deepEqual(Object.keys(settingsPatch(base, { ...v, maxVolume: 10 }, DISPLAY_KEYS)).sort(),
    ['brightness', 'returnTimeoutS', 'scrollPauseDs']);
  assert.deepEqual(settingsPatch(base, { ...base, brightness: 5 }), {});
  for (const [raw, key] of [[{ brightness: '4' }, 'brightness'], [{ brightness: '101' }, 'brightness'],
    [{ scrollSpeed: '9' }, 'scrollSpeed'], [{ scrollSpeed: '121' }, 'scrollSpeed'], [{ scrollPause: '10,1' }, 'scrollPauseDs'],
    [{ scrollPause: '1,55' }, 'scrollPauseDs'], [{ scrollPause: '-1' }, 'scrollPauseDs'], [{ scrollPause: '1e1' }, 'scrollPauseDs'],
    [{ returnTimeoutS: '121' }, 'returnTimeoutS'], [{ returnTimeoutS: ' ' }, 'returnTimeoutS'], [{ brightness: '<b>' }, 'brightness']]) {
    const vals = readDisplayForm({ brightness: '100', scrollSpeed: '40', scrollPause: '1,5', returnTimeoutS: '10', ...raw });
    assert.deepEqual(Object.keys(validateDisplay(vals, displayDoc)), [key], JSON.stringify(raw));
  }
  // tighter limits from the device win over the built-in ones
  const tight = { ...displayDoc, limits: { ...displayDoc.limits, brightness: { min: 20, max: 80 } } };
  assert.match(validateDisplay(readDisplayForm({ ...same, brightness: '10', scrollPause: '1,5' }), tight).brightness, /20–80/);
  assert.equal(pauseText(15), '1,5');
  assert.equal(pauseText(100), '10,0');
  assert.equal(pauseText(null), '');
  assert.match(validateDisplay({ ...v, scrollPauseDs: 200 }, displayDoc).scrollPauseDs, /0,0–10,0 s/);
  // a field named by the device lands on that field; a foreign field name does not
  const e = settingsError(400, { error: { code: 'invalid_value', field: 'brightness' } }, 0, DISPLAY_LABEL);
  assert.deepEqual([e.field, /Jasność/.test(e.text)], ['brightness', true]);
  assert.equal(settingsError(400, { error: { code: 'invalid_value', field: 'maxVolume' } }, 0, DISPLAY_LABEL).field, null);
  assert.equal(settingsError(400, { error: { code: 'invalid_value', field: '__proto__' } }, 0, DISPLAY_LABEL).field, null);
  assert.match(settingsError(409, { error: { code: 'conflict' } }, 0, DISPLAY_LABEL).text, /zmieniono w międzyczasie/);
  assert.match(displayHints({ returnTimeoutS: 0 }).returnTimeoutS, /Bez automatycznego powrotu/);
  assert.match(displayHints({ returnTimeoutS: 10 }).brightness, /MENU/);
});

test('display: a change from the MENU or another window -> announced; the same key -> conflict', () => {
  const base = displayDoc.settings;
  const remote = { ...base, brightness: 50, maxVolume: 20 };  // the menu changed brightness, audio changed too
  assert.deepEqual(remoteChanges(base, remote, DISPLAY_KEYS), ['brightness']);
  const mine = readDisplayForm({ brightness: '70', scrollSpeed: '60', scrollPause: '1,5', returnTimeoutS: '10' });
  assert.deepEqual(settingsConflicts(base, remote, mine, DISPLAY_KEYS), ['brightness']);
  const other = readDisplayForm({ brightness: '100', scrollSpeed: '60', scrollPause: '1,5', returnTimeoutS: '10' });
  assert.deepEqual(settingsConflicts(base, remote, other, DISPLAY_KEYS), []);
  assert.deepEqual(settingsPatch(base, other, DISPLAY_KEYS), { scrollSpeed: 60 });
});

test('input: choices from the catalog, current choice, restart text', () => {
  const catalog = { items: [
    { id: 'ec11', category: 'input', available: true }, { id: 'buttons3', category: 'input', available: true },
    { id: 'input_none', category: 'input', available: true }, { id: 'pcm5102a', category: 'audio_out', available: true },
    { id: 'evil<img>', category: 'input', available: true },
  ] };
  assert.deepEqual(inputChoices(catalog).map((c) => [c.id, c.label]),
    [['ec11', 'EC11'], ['buttons3', 'Buttons3'], ['input_none', 'Brak']]);
  assert.match(inputChoices(catalog)[2].text, /tylko przycisk POWER/);
  const noBtn = { items: catalog.items.map((it) => (it.id === 'buttons3' ? { ...it, available: false } : it)) };
  assert.deepEqual(inputChoices(noBtn).map((c) => c.id), ['ec11', 'input_none']);
  assert.deepEqual(inputChoices(null), []);
  const cfg = { stored: { input: null }, effective: { input: 'ec11' }, restartRequired: false };
  assert.equal(inputCurrent(cfg), 'ec11');  // auto = what runs
  assert.equal(inputStateText(cfg), 'Teraz działa: EC11.');
  const next = { stored: { input: 'input_none' }, effective: { input: 'ec11' }, restartRequired: true };
  assert.equal(inputCurrent(next), 'input_none');
  assert.equal(inputStateText(next), 'Teraz działa: EC11. Po ponownym uruchomieniu: Brak.');
});

test('stations: local validation mirrors the device; device errors land on the field', () => {
  assert.deepEqual(validateStation('Radio', 'https://x.example/live'), {});
  assert.ok(validateStation('', 'http://x').name);
  assert.ok(validateStation(' Radio', 'http://x').name);
  assert.ok(validateStation('a'.repeat(65), 'http://x').name);
  assert.ok(validateStation('ą'.repeat(33), 'http://x').name);  // 66 bytes
  assert.ok(validateStation('R\u0007', 'http://x').name);
  assert.ok(validateStation('Radio', 'ftp://x').url);
  assert.ok(validateStation('Radio', 'http://x/ą').url);
  assert.match(validateStation('Radio', 'http://user:pw@x/').url, /loginu/);
  assert.deepEqual(validateStation('Radio', 'http://x/?a=b@c'), {});  // "@" in the query is fine
  assert.equal(stationError(409, { error: { code: 'duplicate_url' } }).field, 'url');
  assert.equal(stationError(400, { error: { code: 'invalid_name' } }).field, 'name');
  assert.equal(stationError(409, { error: { code: 'stations_full' } }).field, null);
  assert.equal(displayUrl('http://a.example/s?token=abc'), 'http://a.example/s?…');
  assert.equal(displayUrl('http://a.example/s'), 'http://a.example/s');
});

test('texts: every M4a/M4c error code the panel can meet has Polish text', () => {
  for (const code of ['no_media', 'no_selection', 'unsupported_for_source', 'unsupported_in_output_mode', 'invalid_value',
    'unauthenticated', 'csrf_invalid', 'origin_mismatch', 'station_in_use', 'busy', 'audio_unavailable', 'no_stations']) {
    assert.doesNotMatch(errorText(409, { error: { code } }), /HTTP/, code);
  }
  assert.match(errorText(429, { error: { code: 'busy' } }, 1), /1 s/);
  assert.match(errorText(500, { error: { code: '<img src=x>' } }), /HTTP 500/);
  assert.equal(errorText(0, null), NETWORK_ERROR);
  assert.equal(bitrateText(0), '');
  assert.equal(uptimeText(3725), '1 h 2 min');
});

test('search: query check mirrors the device; result rows; host only; error texts', () => {
  assert.equal(searchQueryProblem('  '), 'Wpisz nazwę stacji.');
  assert.equal(searchQueryProblem('a\u0001'), 'Bez znaków sterujących.');
  assert.equal(searchQueryProblem('ż'.repeat(40)), null);   // 80 bytes
  assert.match(searchQueryProblem('ż'.repeat(41)), /80 bajtów/);
  assert.equal(searchQueryProblem('  Radio   Złote  '), null);
  assert.equal(urlHost('https://Ice.Example:8443/live?token=secret'), 'ice.example:8443');
  assert.equal(urlHost('javascript:alert(1)'), '');
  const results = [
    { index: 0, name: 'A', url: 'http://a.example/', country: 'Poland', codec: 'MP3', bitrate: 128, hls: false, stationId: null },
    { index: 1, name: 'B', url: 'http://b.example/', country: null, codec: null, bitrate: 0, hls: true, stationId: 7 },
  ];
  const temp = { audio: { ...audio, stationId: null, stationName: 'A', temporary: true } };
  let rows = searchRows(results, temp, 0);
  assert.equal(rows[0].meta, 'Poland · MP3 · 128 kb/s');
  assert.equal(rows[1].meta, '');
  assert.deepEqual(rows.map((r) => [r.playing, r.savedId, r.hls]), [[true, null, false], [false, 7, true]]);
  rows = searchRows(results, temp, null);  // another page played it: no GRA from a guess
  assert.equal(rows[0].playing, false);
  rows = searchRows(results, { audio: { ...audio, stationId: 7, stationName: 'B', temporary: false } }, 0);
  assert.deepEqual(rows.map((r) => r.playing), [false, true]);
  rows = searchRows(results, { audio: { ...audio, state: 'connecting', stationId: 7 } }, null);
  assert.deepEqual(rows.map((r) => [r.playing, r.starting]), [[false, false], [false, true]]);
  for (const code of ['invalid_query', 'search_busy', 'search_rate_limited', 'search_not_found', 'search_running',
    'result_not_found', 'upstream_tls', 'time_unavailable', 'insufficient_memory', 'upstream_too_large',
    'upstream_bad_response', 'upstream_timeout', 'upstream_unavailable']) {
    assert.doesNotMatch(errorText(502, { error: { code } }), /HTTP/, code);
  }
  assert.match(errorText(429, { error: { code: 'search_busy' } }, 2), /2 s/);
  assert.match(errorText(502, { error: { code: 'upstream_tls' } }), /certyfikat/);
});

test('now playing: a temporary result and PLAY after its STOP', () => {
  const np = nowPlaying({ audio: { ...audio, stationId: null, stationName: 'Wynik', temporary: true, lastStationId: null } });
  assert.equal(np.station, 'Wynik');
  assert.equal(np.temporary, true);
  const stopped = nowPlaying({ audio: { ...audio, state: 'idle', stationId: null, stationName: null, temporary: false,
    lastStationId: null, resumable: true } });
  assert.equal(stopped.canResume, true);
  assert.equal(stopped.temporary, false);
  const cold = nowPlaying({ audio: { ...audio, state: 'idle', stationId: null, lastStationId: null, resumable: false } });
  assert.equal(cold.canResume, false);
});

test('rest: CSRF only in memory and only on writes; network failure = status 0; 401 reported', async () => {
  const calls = [];
  let unauth = 0;
  const rest = createRest(async (path, init) => {
    calls.push([path, init]);
    if (path === '/down') throw new TypeError('Failed to fetch');
    const status = path === '/gone' ? 401 : 200;
    return { ok: status === 200, status, headers: { get: () => null }, json: async () => ({ path }) };
  });
  rest.onUnauthenticated(() => { unauth += 1; });
  rest.setCsrf('a'.repeat(64));
  await rest.get('/x');
  await rest.post('/y', { a: 1 });
  assert.equal(calls[0][1].headers['X-CSRF-Token'], undefined);
  assert.equal(calls[1][1].headers['X-CSRF-Token'], 'a'.repeat(64));
  assert.equal(calls[1][1].credentials, 'same-origin');
  assert.equal(calls[1][1].body, '{"a":1}');
  assert.deepEqual(await rest.get('/down'), { ok: false, status: 0, data: null, retryAfterS: null });
  await rest.get('/gone');
  assert.equal(unauth, 1);
  rest.setCsrf(null);
  await rest.post('/z', {});
  assert.equal(calls.at(-1)[1].headers['X-CSRF-Token'], undefined);
});

test('web sources: no markup sinks, no eval, no storage, no external URLs', () => {
  const files = readdirSync(WEB).filter((f) => /\.(mjs|html|css)$/.test(f));
  assert.ok(files.includes('app.mjs') && files.includes('index.html'));
  for (const f of files) {
    // Code only: comments (which name what is NOT used) are left out.
    const src = readFileSync(join(WEB, f), 'utf8').replace(/\/\*[\s\S]*?\*\//g, '')
      .replace(/(^|\s)\/\/ .*$/gm, '').replace(/<!--[\s\S]*?-->/g, '');
    for (const bad of [/\.innerHTML\b/, /\.outerHTML\b/, /insertAdjacentHTML/, /document\.write/, /\beval\s*\(/,
      /new Function\b/, /localStorage/, /sessionStorage/, /document\.cookie/, /setAttribute\(\s*['"]style/,
      /\bon[a-z]+\s*=\s*["']/i, /<script(?![^>]*type="module" src="\/app\.mjs")/,
      // nothing loaded from outside the device (no CDN, fonts, trackers)
      /(src|href)=["'](https?:)?\/\//, /url\(\s*["']?(https?:)?\/\//, /fetch\(\s*["'`]https?:/, /from\s+["']https?:/,
      /@import/, /new WebSocket\(\s*["'`]wss?:/]) {
      assert.doesNotMatch(src, bad, `${f}: ${bad}`);
    }
  }
});
