// View models of the panel (M4c) built only from device state (WebSocket sections, REST lists).
// Pure, no DOM. Nothing optimistic: "Gra" only for state=playing, a command stays "pending"
// until the device reports its ticket as applied.
import { audioErrorText, audioStateText, bitrateText, isLive, sampleRateText } from './texts.mjs';

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const text = (v) => (typeof v === 'string' && v.trim() !== '' ? v : null);

const SOURCE = { radio: 'Radio', bluetooth: 'Bluetooth', home_assistant: 'Home Assistant', none: 'Brak źródła' };

export function nowPlaying(state) {
  const a = isObj(state.audio) ? state.audio : null;
  const m = isObj(state.meter) ? state.meter : null;
  if (!a) return { known: false };
  const live = isLive(a);
  const station = text(a.stationName);
  return {
    known: true,
    source: SOURCE[a.activeSource] ?? SOURCE.none,
    station: live || a.state === 'error' ? station : null,
    lastStation: station,
    title: live ? text(a.title) : null,
    streamName: live ? text(a.streamStation) : null,
    codec: a.state === 'playing' ? text(a.codec) : null,
    bitrate: a.state === 'playing' && m ? bitrateText(m.bitrate) || null : null,
    sampleRate: a.state === 'playing' ? sampleRateText(a.sampleRate) || null : null,
    hls: a.state === 'playing' && a.hls === true,
    state: a.state,
    stateText: audioStateText(a),
    errorText: audioErrorText(a) || null,
    live,
    playing: a.state === 'playing',
    canResume: Number.isInteger(a.lastStationId) || a.resumable === true,
    // M4d: a search result played without saving it (name only, no id).
    temporary: a.temporary === true && (live || a.state === 'error'),
  };
}

export function levelView(state) {
  const l = isObj(state.level) ? state.level : null;
  if (!l) return { known: false };
  const line = l.outputMode === 'line';
  return {
    known: true,
    line,
    volume: Number.isInteger(l.volume) ? l.volume : null,
    muted: l.muted === true,
    maxVolume: Number.isInteger(l.maxVolume) ? l.maxVolume : null,
    adjustable: l.volumeAdjustable === true && !line,
    muteAvailable: l.muteAvailable === true && !line,
    transition: l.transition === true,
  };
}

// VU 0..255 per channel -> 0..1 (real feed only; null without data or when not playing).
export function vuView(state) {
  const m = isObj(state.meter) ? state.meter : null;
  const a = isObj(state.audio) ? state.audio : null;
  if (!m || !isObj(m.vu) || !a || a.state !== 'playing') return null;
  const ch = (v) => (Number.isInteger(v) ? Math.max(0, Math.min(255, v)) / 255 : 0);
  return { left: ch(m.vu.left), right: ch(m.vu.right) };
}

export function selectionView(state) {
  const s = isObj(state.selection) ? state.selection : null;
  if (!s || s.open !== true) return { open: false };
  const pos = Number.isInteger(s.index) && Number.isInteger(s.count) ? `${s.index + 1} z ${s.count}` : '';
  return {
    open: true,
    stationId: Number.isInteger(s.stationId) ? s.stationId : null,
    name: text(s.stationName) ?? '—',
    position: pos,
    first: s.index === 0,
    last: Number.isInteger(s.index) && Number.isInteger(s.count) && s.index >= s.count - 1,
    timeoutS: Number.isInteger(s.timeoutS) ? s.timeoutS : 0,
    leftMs: Number.isInteger(s.leftMs) ? s.leftMs : 0,
  };
}

// Rows of "Moje stacje": the REST list (names, URLs) + device state for the marks.
export function stationRows(list, state) {
  const a = isObj(state.audio) ? state.audio : null;
  const sel = selectionView(state);
  const stations = isObj(list) && Array.isArray(list.stations) ? list.stations : [];
  return stations.map((s, i) => {
    const current = a && a.stationId === s.id;
    return {
      id: s.id,
      name: s.name,
      url: s.url,
      hls: s.hls === true,
      index: i,
      first: i === 0,
      last: i === stations.length - 1,
      playing: Boolean(current && a.state === 'playing'),
      starting: Boolean(current && ['connecting', 'retrying', 'waiting_network'].includes(a.state)),
      failed: Boolean(current && a.state === 'error'),
      selected: sel.open && sel.stationId === s.id,
    };
  });
}

// M4d: rows of the search results + device state. "GRA" only for state=playing of that
// station: a saved result by its id, the temporary one by the played token and its name.
export function searchRows(results, state, played) {
  const a = isObj(state.audio) ? state.audio : null;
  const list = Array.isArray(results) ? results : [];
  return list.map((r) => {
    const saved = Number.isInteger(r.stationId) ? r.stationId : null;
    const current = Boolean(a && (saved !== null ? a.stationId === saved
      : a.temporary === true && played === r.index && a.stationName === r.name));
    const meta = [text(r.country), text(r.codec), Number.isInteger(r.bitrate) && r.bitrate > 0 ? `${r.bitrate} kb/s` : null]
      .filter(Boolean).join(' · ');
    return {
      index: r.index,
      name: typeof r.name === 'string' ? r.name : '',
      url: typeof r.url === 'string' ? r.url : '',
      meta,
      hls: r.hls === true,
      savedId: saved,
      playing: Boolean(current && a.state === 'playing'),
      starting: Boolean(current && ['connecting', 'retrying', 'waiting_network'].includes(a.state)),
      failed: Boolean(current && a.state === 'error'),
    };
  });
}

// Commands with a ticket stay pending until the audio service has applied them
// (audio.requests.applied >= ticket, GEN2_API.md "Kontrakt asynchroniczny").
export function appliedTicket(state) {
  const a = isObj(state.audio) ? state.audio : null;
  return a && isObj(a.requests) && Number.isInteger(a.requests.applied) ? a.requests.applied : 0;
}

export function isPending(ticket, state) {
  return Number.isInteger(ticket) && ticket > appliedTicket(state);
}
