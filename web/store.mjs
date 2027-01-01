// Client-side mirror of the device state from the WebSocket feed (voxone.v2, protocol 1).
// Pure: apply(store, message) returns the next store and what happened; no DOM, no sockets.
//
// Rules (GEN2_API.md "WebSocket"): every server message has `seq` = previous + 1 (per
// connection, from 1); a gap means this client lost something -> ask for a resync and ignore
// updates until the new snapshot. Each section has `rev`, shared by all clients and only
// growing: an update whose rev is not newer than the one held is a duplicate and is ignored.

export const SECTIONS = ['audio', 'meter', 'level', 'selection', 'settings', 'config', 'stations', 'system', 'sources'];

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isSeq = (v) => Number.isInteger(v) && v > 0;

export function emptyStore() {
  return { seq: 0, ready: false, resyncing: false, protocol: null, limits: null, revs: {}, state: {} };
}

// -> { store, result, changed }. result: 'hello' | 'snapshot' | 'update' | 'pong' | 'duplicate'
//    | 'gap' (send resync) | 'skipped' (waiting for the snapshot) | 'bad' (drop the connection).
export function apply(store, msg) {
  const same = (result) => ({ store, result, changed: [] });
  if (!isObj(msg) || typeof msg.type !== 'string' || !isSeq(msg.seq)) return same('bad');
  if (msg.type === 'hello') {
    if (msg.seq !== 1 || msg.protocol !== 1 || msg.readOnly !== true) return same('bad');
    return { store: { ...emptyStore(), seq: 1, protocol: 1, limits: isObj(msg.limits) ? msg.limits : null },
      result: 'hello', changed: [] };
  }
  if (store.protocol !== 1) return same('bad');  // nothing before hello
  const expected = store.seq + 1;
  if (msg.type === 'snapshot') {
    if (!isObj(msg.state) || !isObj(msg.revs)) return same('bad');
    // After a gap the next snapshot (seq beyond the gap) restarts the strict order.
    if (msg.seq !== expected && !(store.resyncing && msg.seq > store.seq)) return gap(store, msg.seq);
    const state = {};
    const revs = {};
    for (const s of SECTIONS) {
      state[s] = msg.state[s] ?? null;
      revs[s] = Number.isInteger(msg.revs[s]) ? msg.revs[s] : 0;
    }
    return { store: { ...store, seq: msg.seq, ready: true, resyncing: false, revs, state },
      result: 'snapshot', changed: [...SECTIONS] };
  }
  if (store.resyncing) return { store: { ...store, seq: Math.max(store.seq, msg.seq) }, result: 'skipped', changed: [] };
  if (msg.seq !== expected) return gap(store, msg.seq);
  if (msg.type === 'pong') return { store: { ...store, seq: msg.seq }, result: 'pong', changed: [] };
  if (msg.type !== 'update' || !SECTIONS.includes(msg.section) || !Number.isInteger(msg.rev)) return same('bad');
  if (!store.ready) return gap(store, msg.seq);
  if (msg.rev <= (store.revs[msg.section] ?? 0)) {
    return { store: { ...store, seq: msg.seq }, result: 'duplicate', changed: [] };
  }
  return {
    store: { ...store, seq: msg.seq, revs: { ...store.revs, [msg.section]: msg.rev },
      state: { ...store.state, [msg.section]: msg.data ?? null } },
    result: 'update', changed: [msg.section],
  };
}

function gap(store, seq) {
  return { store: { ...store, seq: Math.max(store.seq, seq), resyncing: true }, result: 'gap', changed: [] };
}
