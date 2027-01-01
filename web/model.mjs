// View models of the panel (M4c) built only from device state (WebSocket sections, REST lists).
// Pure, no DOM. Nothing optimistic: "Gra" only for state=playing, a command stays "pending"
// until the device reports its ticket as applied.
import { audioErrorText, audioStateText, bitrateText, isLive, sampleRateText } from './texts.mjs';

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const text = (v) => (typeof v === 'string' && v.trim() !== '' ? v : null);

const SOURCE = { radio: 'Radio', bluetooth: 'VoxOneBT', home_assistant: 'Home Assistant', none: 'Brak źródła' };

// M4f: VoxOneBT module states (GET /api/v2/sources, WS section "sources").
const BT_STATE = {
  absent: 'Moduł VoxOneBT nie wykryty', probing: 'Wykrywanie modułu…', boot: 'Uruchamianie modułu…',
  incompatible: 'Moduł niezgodny (wymagany VoxOneBT 0.7.0 lub nowszy)', ready: 'Czekam na telefon',
  connected: 'Połączono', playing: 'Gra', paused: 'Pauza', lost: 'Moduł VoxOneBT nie odpowiada',
};

// GEN2-26: Home Assistant source states (GET /api/v2/sources, WS section "sources").
const HA_STATE = {
  idle: 'Czeka na Home Assistant', connecting: 'Łączenie…', playing: 'Gra', finished: 'Zakończono',
  error: 'Błąd odtwarzania mediów z Home Assistant',
};

// Sources from the device: the active one, the offered ones (UX-SRC-005 order) and the module.
export function sourcesView(state) {
  const s = isObj(state.sources) ? state.sources : null;
  if (!s) return { known: false, active: 'radio', available: [], switching: false, writable: false, bt: null, ha: null };
  const h = isObj(s.homeAssistant) ? s.homeAssistant : null;
  const available = Array.isArray(s.available)
    ? s.available.filter((x) => isObj(x) && typeof x.id === 'string')
      .map((x) => ({ id: x.id, name: typeof x.name === 'string' ? x.name : x.id, active: x.active === true }))
    : [];
  const b = isObj(s.bluetooth) ? s.bluetooth : null;
  return {
    known: true,
    active: typeof s.active === 'string' ? s.active : 'radio',
    available,
    switching: s.switching === true,
    writable: s.writable === true,
    bt: b && {
      state: typeof b.state === 'string' ? b.state : 'absent',
      stateText: BT_STATE[b.state] ?? 'Stan nieznany',
      connected: b.connected === true,
      playing: b.playing === true && b.state === 'playing',
      sampleRate: Number.isInteger(b.sampleRate) ? b.sampleRate : null,
      artist: text(b.artist),
      title: text(b.title),
      album: text(b.album),
      firmware: text(b.firmware),
    },
    ha: h && {
      state: typeof h.state === 'string' ? h.state : 'idle',
      stateText: HA_STATE[h.state] ?? 'Stan nieznany',
      error: text(h.error),
      httpStatus: Number.isInteger(h.httpStatus) ? h.httpStatus : null,
      tlsError: text(h.tlsError),
      title: text(h.title),
      artist: text(h.artist),
      album: text(h.album),
      host: text(h.host),  // admin feed only (WebSocket); never the URL
      mediaId: Number.isInteger(h.mediaId) ? h.mediaId : 0,
    },
  };
}

// GEN2-26: Home Assistant as the active source: its media state and metadata, never the radio's.
function haNowPlaying(src, a) {
  const h = src.ha;
  const live = Boolean(h && (h.state === 'playing' || h.state === 'connecting'));
  const title = h ? [h.artist, h.title].filter(Boolean).join(' – ') || null : null;
  const errorText = h && h.state === 'error'
    ? audioErrorText({ state: 'error', error: h.error, httpStatus: h.httpStatus, tls: h.tlsError }) || null : null;
  return {
    known: true,
    ha: true,
    noList: true,
    source: SOURCE.home_assistant,
    station: h ? h.album : null,
    placeholder: h && h.state === 'idle' ? 'Brak mediów' : 'Home Assistant',
    lastStation: null,
    title: live || (h && h.state === 'finished') ? title : null,
    streamName: null,
    codec: h && h.state === 'playing' && a ? text(a.codec) : null,
    bitrate: null,
    sampleRate: h && h.state === 'playing' && a ? sampleRateText(a.sampleRate) || null : null,
    hls: false,
    host: h ? h.host : null,
    state: h ? h.state : 'idle',
    stateText: h ? h.stateText : HA_STATE.idle,
    errorText,
    live,
    playing: Boolean(h && h.state === 'playing'),
    canResume: false,  // PLAY without new media: no_media (the media comes from Home Assistant)
    temporary: false,
  };
}

// VoxOneBT as the active source: the phone's state and metadata, never the stopped radio's.
function btNowPlaying(src) {
  const b = src.bt;
  const usable = b && !['absent', 'probing', 'boot', 'incompatible', 'lost'].includes(b.state);
  const connected = Boolean(usable && b.connected);
  const title = connected ? [b.artist, b.title].filter(Boolean).join(' – ') || null : null;
  return {
    known: true,
    bt: true,
    source: SOURCE.bluetooth,
    station: connected ? b.album : null,
    placeholder: connected ? 'Brak metadanych' : usable ? 'Brak telefonu' : 'Moduł niedostępny',
    lastStation: null,
    title,
    streamName: null,
    codec: null,
    bitrate: null,
    sampleRate: connected && b.playing ? sampleRateText(b.sampleRate) || null : null,
    hls: false,
    state: b ? b.state : 'absent',
    stateText: b ? b.stateText : BT_STATE.absent,
    errorText: null,
    live: Boolean(connected && b.playing),
    playing: Boolean(connected && b.playing),
    connected,
    canResume: connected,
    temporary: false,
  };
}

export function nowPlaying(state) {
  const a = isObj(state.audio) ? state.audio : null;
  const m = isObj(state.meter) ? state.meter : null;
  if (!a) return { known: false };
  const src = sourcesView(state);
  if (a.activeSource === 'bluetooth' || (src.known && src.active === 'bluetooth')) return btNowPlaying(src);
  if (a.activeSource === 'home_assistant' || (src.known && src.active === 'home_assistant')) return haNowPlaying(src, a);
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
  const bt = a && a.activeSource === 'bluetooth' && sourcesView(state).bt?.playing === true;
  if (!m || !isObj(m.vu) || !a || (a.state !== 'playing' && !bt)) return null;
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
