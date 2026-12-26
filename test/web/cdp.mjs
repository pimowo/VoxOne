// Minimal Chromium DevTools-protocol driver for the panel tests (no npm packages): one headless
// browser (one profile = one cookie jar), any number of tabs. Each tab collects script
// exceptions, console errors and CSP violations in `problems`. Every protocol call has a 30 s
// deadline. VOXONE_CDP_TRACE=<file> (debugging only) appends calls over 1.5 s and waits over 3 s.
import { spawn } from 'node:child_process';
import { appendFileSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function attach(wsUrl) {
  const ws = new WebSocket(wsUrl);
  await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
  let id = 0;
  const pending = new Map();
  const problems = [];
  const listeners = [];
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message)); else resolve(msg.result);
      return;
    }
    if (msg.method === 'Runtime.exceptionThrown') {
      problems.push(msg.params.exceptionDetails.exception?.description ?? msg.params.exceptionDetails.text);
    } else if (msg.method === 'Runtime.consoleAPICalled' && msg.params.type === 'error') {
      problems.push(msg.params.args.map((a) => a.value ?? a.description).join(' '));
    } else if (msg.method === 'Log.entryAdded' &&
        /Content Security Policy|Refused|Uncaught/.test(msg.params.entry.text)) {
      problems.push(msg.params.entry.text);
    }
    for (const l of listeners) l(msg);
  };
  // Every call has a deadline: a hung page fails the test with the method named, never hangs it.
  const send = (method, params = {}, ms = 30000) => new Promise((resolve, reject) => {
    const n = ++id;
    const t0 = Date.now();
    const done = () => {
      clearTimeout(timer);
      if (process.env.VOXONE_CDP_TRACE && Date.now() - t0 > 1500) {
        const what = method === 'Runtime.evaluate' ? '' : JSON.stringify(params).slice(0, 160);  // never page values
        appendFileSync(process.env.VOXONE_CDP_TRACE, `SLOW ${Date.now() - t0} ms ${method} ${what}\n`);
      }
    };
    const timer = setTimeout(() => { pending.delete(n); done(); reject(new Error(`CDP ${method} timed out after ${ms} ms`)); }, ms);
    pending.set(n, { resolve: (v) => { done(); resolve(v); }, reject: (e) => { done(); reject(e); } });
    ws.send(JSON.stringify({ id: n, method, params }));
  });
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Page.enable');
  await send('Network.enable');
  const evaluate = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })
      .catch((e) => { throw new Error(`${e.message}: ${expression.slice(0, 50)}`); });
    if (r.exceptionDetails) {
      throw new Error(`evaluate: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
    }
    return r.result.value;
  };
  const waitFor = async (expr, what, ms = 15000) => {
    const t0 = Date.now();
    let last;
    while (Date.now() - t0 < ms) {
      try {
        last = await evaluate(expr);
        if (last) {
          if (process.env.VOXONE_CDP_TRACE && Date.now() - t0 > 3000) appendFileSync(process.env.VOXONE_CDP_TRACE, `WAIT ${Date.now() - t0} ms ${what}\n`);
          return last;
        }
      } catch { /* the page is (re)loading */ }
      await sleep(100);
    }
    let dbg = '';
    try { dbg = await evaluate("document.body ? document.body.innerText.slice(0, 1500) : ''"); } catch { /* none */ }
    throw new Error(`timeout waiting for ${what} (last=${JSON.stringify(last)}): ${dbg}`);
  };
  return {
    send, evaluate, waitFor, problems,
    on: (fn) => listeners.push(fn),
    close: () => { try { ws.close(); } catch { /* closed */ } },
  };
}

export async function launch(chromium, { width = 1280, height = 900 } = {}) {
  const profile = mkdtempSync(join(tmpdir(), 'voxone-cdp-'));
  const proc = spawn(chromium, ['--headless=new', '--disable-gpu', '--no-first-run', '--disable-extensions',
    '--disable-background-networking', `--user-data-dir=${profile}`, '--remote-debugging-port=0',
    `--window-size=${width},${height}`, 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
  let err = '';
  const port = await new Promise((resolve, reject) => {
    const t = setTimeout(() => reject(new Error(`no DevTools port: ${err.slice(-500)}`)), 30000);
    proc.stderr.on('data', (d) => {
      err += d;
      const m = /DevTools listening on ws:\/\/[^:]+:(\d+)\//.exec(err);
      if (m) { clearTimeout(t); resolve(Number(m[1])); }
    });
  });
  const tabs = [];
  const first = async () => {
    for (let i = 0; i < 50; ++i) {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      const page = list.find((t) => t.type === 'page');
      if (page) return page;
      await sleep(100);
    }
    throw new Error('no page target');
  };
  const wrap = async (target) => {
    const tab = await attach(target.webSocketDebuggerUrl);
    tab.navigate = async (url) => { await tab.send('Page.navigate', { url }); };
    let vp = { width, height, mobile: false };
    const metrics = (v) => tab.send('Emulation.setDeviceMetricsOverride',
      { width: v.width, height: v.height, deviceScaleFactor: 1, mobile: v.mobile });
    tab.viewport = (w, h, mobile = false) => { vp = { width: w, height: h, mobile }; return metrics(vp); };
    // Full page: the viewport grows to the content for the capture (captureBeyondViewport hangs
    // now and then in headless Chromium), then goes back.
    tab.screenshot = async (file, full = true) => {
      let grown = false;
      if (full) {
        const m = await tab.send('Page.getLayoutMetrics');
        const h = Math.ceil(m.cssContentSize.height);
        if (h > vp.height) { await metrics({ ...vp, height: Math.min(h, 6000) }); grown = true; await sleep(100); }
      }
      try {
        const r = await tab.send('Page.captureScreenshot', { format: 'png' });
        writeFileSync(file, Buffer.from(r.data, 'base64'));
      } finally {
        if (grown) await metrics(vp);
      }
      return file;
    };
    tabs.push(tab);
    return tab;
  };
  const browser = {
    tab: await wrap(await first()),
    async newTab(url = 'about:blank') {
      const r = await fetch(`http://127.0.0.1:${port}/json/new?${encodeURI(url)}`, { method: 'PUT' });
      return wrap(await r.json());
    },
    problems: () => tabs.flatMap((t) => t.problems),
    // The profile is removed after the browser has exited (it writes there until then).
    async close() {
      for (const t of tabs) t.close();
      const gone = proc.exitCode !== null ? Promise.resolve() : new Promise((r) => proc.once('exit', r));
      proc.kill('SIGKILL');
      await gone;
      rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
    },
  };
  return browser;
}

// Panel helpers on one tab (host tests and the L0 HIL client): clicks refuse disabled controls,
// inputs fire input+change like a user, `api` calls the device with the tab's own cookie + CSRF.
export function panelHelpers(t) {
  const js = (v) => JSON.stringify(v);
  const h = {
    click: (sel) => t.evaluate(`(() => { const e = document.querySelector(${js(sel)}); if (!e) throw new Error('no ' + ${js(sel)});
      if (e.disabled) throw new Error('disabled ' + ${js(sel)}); e.click(); return true; })()`),
    fill: (id, v) => t.evaluate(`(() => { const e = document.getElementById(${js(id)}); e.value = ${js(String(v))};
      e.dispatchEvent(new Event('input', { bubbles: true })); e.dispatchEvent(new Event('change', { bubbles: true })); return true; })()`),
    check: (name, value) => t.evaluate(`(() => { const e = document.querySelector('input[name=${name}][value=${value}]');
      e.checked = true; e.dispatchEvent(new Event('change', { bubbles: true })); return true; })()`),
    text: (sel) => t.evaluate(`document.querySelector(${js(sel)})?.textContent ?? null`),
    visible: (sel) => t.evaluate(`(() => { const e = document.querySelector(${js(sel)}); return !!e && !e.closest('[hidden]') && e.getClientRects().length > 0; })()`),
    api: (path, method = 'GET', body) => t.evaluate(`(async () => {
      const s = await (await fetch('/api/v2/auth/session')).json();
      const init = { method: ${js(method)}, headers: { 'Content-Type': 'application/json' } };
      if (${js(method)} !== 'GET') init.headers['X-CSRF-Token'] = s.csrfToken;
      if (${js(body ?? null)} !== null) init.body = JSON.stringify(${js(body ?? null)});
      const r = await fetch(${js(path)}, init); return { status: r.status, body: await r.json() }; })()`),
    section: async (id) => { await h.click(`#nav button[data-section=${id}]`); await t.waitFor(`document.body.dataset.section === ${js(id)}`, id); },
    live: (ms) => t.waitFor("document.body.dataset.link === 'live'", 'live link', ms),
    noHScroll: () => t.evaluate('document.documentElement.scrollWidth <= window.innerWidth'),
    key: async (k, code, text) => {
      await t.send('Input.dispatchKeyEvent', { type: 'keyDown', key: k, code: k, windowsVirtualKeyCode: code, ...(text ? { text } : {}) });
      await t.send('Input.dispatchKeyEvent', { type: 'keyUp', key: k, code: k, windowsVirtualKeyCode: code });
    },
  };
  return h;
}
