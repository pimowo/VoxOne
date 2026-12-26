// The panel's WebSocket link (GET /api/v2/ws with the session cookie), M4c.
// Dependencies are injected (WebSocket class, timers, a session probe) so Node tests can drive it.
//
// - Messages go through store.apply(); a gap sends {"type":"resync"}; a malformed message drops
//   the connection (and reconnects).
// - Liveness: an app-level ping every pingMs; no message for deadMs -> the connection is treated
//   as dead (a restarted device sends no close frame, GEN2_API.md) and reopened. The browser
//   itself answers the server's pings; those pongs keep the session alive (M4c).
// - After a close: 4001 -> the session ended; anything else -> probe the session over REST:
//   gone -> 'session_ended', device unreachable -> 'offline' and keep retrying with backoff,
//   fine -> reconnect with backoff.
import { apply, emptyStore } from './store.mjs';

export const BACKOFF_MS = [1000, 2000, 4000, 8000, 15000];

export function backoffMs(attempt, random = Math.random) {
  const base = BACKOFF_MS[Math.min(attempt, BACKOFF_MS.length - 1)];
  return Math.round(base * (0.8 + 0.4 * random()));
}

export function createLive({
  url, WebSocketImpl, probe, onState, onStatus,
  setTimeout: st = setTimeout, clearTimeout: ct = clearTimeout, now = Date.now, random = Math.random,
  pingMs = 20000, deadMs = 45000,
}) {
  let ws = null;
  let store = emptyStore();
  let status = 'connecting';
  let attempt = 0;
  let stopped = false;
  let retryTimer = null;
  let pingTimer = null;
  let lastRx = 0;

  const setStatus = (s, detail) => {
    if (s === status && detail === undefined) return;
    status = s;
    onStatus(s, detail);
  };

  const send = (obj) => {
    try { if (ws && ws.readyState === 1) ws.send(JSON.stringify(obj)); } catch { /* closing */ }
  };

  const clearTimers = () => {
    if (retryTimer !== null) ct(retryTimer);
    if (pingTimer !== null) ct(pingTimer);
    retryTimer = null;
    pingTimer = null;
  };

  const heartbeat = () => {
    pingTimer = st(() => {
      pingTimer = null;
      if (!ws || stopped) return;
      if (now() - lastRx >= deadMs) {  // silent peer: drop it, onclose decides what next
        const dead = ws;
        detach(dead);
        try { dead.close(); } catch { /* already closed */ }
        closed(1006);
        return;
      }
      send({ type: 'ping' });
      heartbeat();
    }, pingMs);
  };

  const detach = (sock) => {
    sock.onopen = null;
    sock.onmessage = null;
    sock.onclose = null;
    sock.onerror = null;
    if (ws === sock) ws = null;
  };

  const open = () => {
    if (stopped) return;
    let sock;
    try {
      sock = new WebSocketImpl(url, 'voxone.v2');
    } catch {
      closed(1006);
      return;
    }
    ws = sock;
    store = emptyStore();
    sock.onopen = () => { lastRx = now(); heartbeat(); };
    sock.onmessage = (ev) => {
      lastRx = now();
      let msg = null;
      try { msg = JSON.parse(typeof ev.data === 'string' ? ev.data : ''); } catch { msg = null; }
      const r = apply(store, msg);
      store = r.store;
      if (r.result === 'bad') {
        detach(sock);
        try { sock.close(1000); } catch { /* closed */ }
        closed(1002);
        return;
      }
      if (r.result === 'gap') send({ type: 'resync' });
      if (r.result === 'snapshot') {
        attempt = 0;
        setStatus('live');
      }
      if (r.changed.length) onState(store, r.changed);
    };
    sock.onclose = (ev) => {
      detach(sock);
      closed(ev && Number.isInteger(ev.code) ? ev.code : 1006);
    };
    sock.onerror = () => { /* onclose follows */ };
  };

  const closed = async (code) => {
    clearTimers();
    if (stopped) return;
    if (code === 4001) {
      stopped = true;
      setStatus('session_ended');
      return;
    }
    let p = 'ok';
    try { p = await probe(); } catch { p = 'offline'; }
    if (stopped) return;
    if (p === 'unauthenticated' || p === 'setup_required') {
      stopped = true;
      setStatus('session_ended', p);
      return;
    }
    setStatus(p === 'offline' ? 'offline' : 'reconnecting');
    retryTimer = st(() => { retryTimer = null; open(); }, backoffMs(attempt, random));
    attempt += 1;
  };

  open();
  return {
    get store() { return store; },
    get status() { return status; },
    resync: () => send({ type: 'resync' }),
    stop() {
      stopped = true;
      clearTimers();
      if (ws) {
        const s = ws;
        detach(s);
        try { s.close(1000); } catch { /* closed */ }
      }
    },
  };
}
