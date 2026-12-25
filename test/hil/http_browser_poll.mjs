// G2-HTTP HIL (VOX-GEN2-12): a real browser as an HTTP client. Chromium headless loads the page
// of the device (or host server), then the page itself polls a read endpoint with fetch() at the
// given rate for the given time (same origin, browser connection pool and keep-alive as in use).
// Usage: node http_browser_poll.mjs <base-url> <path> <rate_hz> <seconds>
// Env: VOXONE_CHROMIUM (binary). Prints one line "BROWSER_POLL {json}" with counts, statuses,
// latency and the longest gap between two successful responses; no cookies or bodies.
import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const [BASE, PATH, RATE, SECONDS] = process.argv.slice(2);
const CHROMIUM = process.env.VOXONE_CHROMIUM || 'chromium';
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const profile = mkdtempSync(join(tmpdir(), 'voxone-poll-'));
const proc = spawn(CHROMIUM, ['--headless=new', '--disable-gpu', '--no-first-run', '--disable-extensions',
  `--user-data-dir=${profile}`, '--remote-debugging-port=0', 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
let out = { error: 'not_started' };
try {
  let err = '';
  const port = await new Promise((resolve, reject) => {
    const t = setTimeout(() => reject(new Error('no DevTools port')), 30000);
    proc.stderr.on('data', (d) => {
      err += d;
      const m = /DevTools listening on ws:\/\/[^:]+:(\d+)\//.exec(err);
      if (m) { clearTimeout(t); resolve(Number(m[1])); }
    });
  });
  let page;
  for (let i = 0; i < 50 && !page; ++i) {
    page = (await (await fetch(`http://127.0.0.1:${port}/json/list`)).json()).find((t) => t.type === 'page');
    if (!page) await sleep(100);
  }
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
  let id = 0;
  const pending = new Map();
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message)); else resolve(msg.result);
    }
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    pending.set(++id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
  await send('Page.enable');
  const t0 = Date.now();
  await send('Page.navigate', { url: `${BASE}/` });
  let ready = false;
  for (let i = 0; i < 200 && !ready; ++i) {
    await sleep(100);
    const r = await send('Runtime.evaluate', { expression: 'document.readyState', returnByValue: true });
    ready = r.result.value === 'complete';
  }
  const pageLoadMs = Date.now() - t0;
  const expr = `(async () => {
    const period = 1000 / ${Number(RATE)}, end = performance.now() + ${Number(SECONDS)} * 1000;
    const r = { ok: 0, failed: 0, statuses: {}, errors: {}, lat: [], okTimes: [] };
    let next = performance.now();
    while (performance.now() < end) {
      const t = performance.now();
      try {
        const res = await fetch(${JSON.stringify(PATH)}, { cache: 'no-store', credentials: 'same-origin',
          signal: AbortSignal.timeout(5000) });
        await res.arrayBuffer();
        r.statuses[res.status] = (r.statuses[res.status] || 0) + 1;
        r.ok += 1; r.lat.push(performance.now() - t); r.okTimes.push(performance.now());
      } catch (e) {
        r.failed += 1; r.errors[e.name] = (r.errors[e.name] || 0) + 1;
      }
      next += period;
      const d = next - performance.now();
      if (d > 0) await new Promise((x) => setTimeout(x, d)); else next = performance.now();
    }
    const lat = r.lat.sort((a, b) => a - b);
    const q = (p) => lat.length ? Math.round(lat[Math.min(lat.length - 1, Math.round(p * (lat.length - 1)))]) : null;
    let gap = 0;
    for (let i = 1; i < r.okTimes.length; ++i) gap = Math.max(gap, r.okTimes[i] - r.okTimes[i - 1]);
    return { ok: r.ok, failed: r.failed, statuses: r.statuses, errors: r.errors,
      latency_ms: { p50: q(0.5), p95: q(0.95), max: lat.length ? Math.round(lat[lat.length - 1]) : null },
      max_gap_between_ok_s: Math.round(gap) / 1000 };
  })()`;
  const res = await send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true,
    timeout: (Number(SECONDS) + 60) * 1000 });
  out = { page_ready: ready, page_load_ms: pageLoadMs, ...res.result.value };
  ws.close();
} catch (e) {
  out = { error: String(e.message || e).slice(0, 200) };
} finally {
  proc.kill();
  await sleep(300);
  rmSync(profile, { recursive: true, force: true });
}
console.log(`BROWSER_POLL ${JSON.stringify(out)}`);
