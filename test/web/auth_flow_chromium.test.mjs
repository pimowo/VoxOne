// Chromium headless flow (M2c) driven over the DevTools protocol: first setup with the code from
// the host stand-in for the device display, audio_out change with restartRequired, logout, a bad
// login attempt, login, change back, logout. Checks that the session cookie is invisible to page
// script, nothing lands in localStorage/sessionStorage or the URL, and no script error occurs.
// Needs VOXONE_API_BASE, VOXONE_CHROMIUM (set by scripts/gen2_tests.py) and the setup code: from
// VOXONE_DATA_DIR/display_setup_code (host server), or on the L0 (HIL) one JSON line
// {"code","password"} on stdin, kept only in this process. Screenshots go to VOXONE_TEST_ARTIFACTS.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { randomBytes } from 'node:crypto';
import { test } from 'node:test';

const BASE = process.env.VOXONE_API_BASE;
const CHROMIUM = process.env.VOXONE_CHROMIUM;
const DATA = process.env.VOXONE_DATA_DIR;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
const FROM_STDIN = process.env.VOXONE_SECRETS_STDIN === '1';
if (!BASE || !CHROMIUM || !(DATA || FROM_STDIN)) throw new Error('VOXONE_API_BASE/VOXONE_CHROMIUM/VOXONE_DATA_DIR not set');

async function secrets() {
  if (!FROM_STDIN) {
    return { code: readFileSync(join(DATA, 'display_setup_code'), 'utf8').trim(),
      password: `pw-${randomBytes(12).toString('hex')}` };
  }
  let text = '';
  for await (const chunk of process.stdin) text += chunk;
  return JSON.parse(text);
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function launch() {
  const profile = mkdtempSync(join(tmpdir(), 'voxone-cdp-'));
  const proc = spawn(CHROMIUM, ['--headless=new', '--disable-gpu', '--no-first-run', '--disable-extensions',
    `--user-data-dir=${profile}`, '--remote-debugging-port=0', '--window-size=1280,1600', 'about:blank'],
  { stdio: ['ignore', 'ignore', 'pipe'] });
  let err = '';
  const port = await new Promise((resolve, reject) => {
    const t = setTimeout(() => reject(new Error(`no DevTools port: ${err.slice(-500)}`)), 30000);
    proc.stderr.on('data', (d) => {
      err += d;
      const m = /DevTools listening on ws:\/\/[^:]+:(\d+)\//.exec(err);
      if (m) { clearTimeout(t); resolve(Number(m[1])); }
    });
  });
  let page;
  for (let i = 0; i < 50 && !page; ++i) {
    const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    page = list.find((t) => t.type === 'page');
    if (!page) await sleep(100);
  }
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
  let id = 0;
  const pending = new Map();
  const problems = [];
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message)); else resolve(msg.result);
    } else if (msg.method === 'Runtime.exceptionThrown') {
      problems.push(msg.params.exceptionDetails.text);
    } else if (msg.method === 'Runtime.consoleAPICalled' && msg.params.type === 'error') {
      problems.push(msg.params.args.map((a) => a.value).join(' '));
    } else if (msg.method === 'Log.entryAdded' && /Content Security Policy|Refused/.test(msg.params.entry.text)) {
      problems.push(msg.params.entry.text);
    }
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    pending.set(++id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Page.enable');
  const evaluate = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error(`evaluate: ${r.exceptionDetails.text} in ${expression}`);
    return r.result.value;
  };
  const close = () => {
    try { ws.close(); } catch { /* closed */ }
    proc.kill('SIGKILL');
    rmSync(profile, { recursive: true, force: true });
  };
  return { send, evaluate, problems, close };
}

test('setup, change, logout, bad attempt, login, change back, logout', { timeout: 120000 }, async () => {
  const b = await launch();
  const shots = [];
  const shot = async (name) => {
    if (!ARTIFACTS) return;
    const r = await b.send('Page.captureScreenshot', { format: 'png' });
    const file = join(ARTIFACTS, `auth_${name}.png`);
    writeFileSync(file, Buffer.from(r.data, 'base64'));
    shots.push(file);
  };
  const waitFor = async (expr, what, ms = 15000) => {
    const t0 = Date.now();
    while (Date.now() - t0 < ms) {
      if (await b.evaluate(expr).catch(() => false)) return;  // also while the page is loading
      await sleep(100);
    }
    throw new Error(`timeout waiting for ${what}: ${await b.evaluate("document.getElementById('admin')?.textContent")}`);
  };
  const mode = (m) => waitFor(`document.getElementById('admin')?.dataset.mode === '${m}'`, `mode ${m}`);
  const fill = (id, value) => b.evaluate(`(() => { const e = document.getElementById(${JSON.stringify(id)});
    e.value = ${JSON.stringify(value)}; e.dispatchEvent(new Event('input', { bubbles: true })); return true; })()`);
  const submit = (id) => b.evaluate(`(() => { document.querySelector('#${id} button[type=submit]').click(); return true; })()`);
  const message = () => b.evaluate("document.getElementById('admin-message').textContent");
  const { code, password } = await secrets();
  try {
    await b.send('Page.navigate', { url: `${BASE}/` });
    await waitFor("document.body.dataset.ready === 'true'", 'page ready');
    await mode('setup');
    assert.match(await b.evaluate("document.getElementById('admin').textContent"), /fizycznego dostępu/);
    assert.deepEqual(await b.evaluate(`['setup-password','setup-password2'].map((i) => {
      const e = document.getElementById(i); return [e.type, e.autocomplete]; })`),
    [['password', 'new-password'], ['password', 'new-password']]);
    await shot('setup');

    await fill('setup-code', code);
    await fill('setup-password', 'short');
    await fill('setup-password2', 'short');
    await submit('setup-form');
    await waitFor("/co najmniej 10/.test(document.getElementById('admin-message').textContent)", 'local policy');
    await fill('setup-password', password);
    await fill('setup-password2', password);
    await submit('setup-form');
    await mode('admin');
    assert.equal(await b.evaluate('document.cookie'), '');  // HttpOnly
    await shot('admin');

    await b.evaluate("(() => { document.getElementById('audio-out').value = 'audio_none'; return true; })()");
    await submit('config-form');
    await waitFor("/ponownym uruchomieniu/.test(document.getElementById('admin-message').textContent)", 'saved');
    assert.match(await b.evaluate("document.getElementById('restart').textContent"), /tak/);
    const cfg = await b.evaluate("fetch('/api/v2/config').then((r) => r.json())");
    assert.equal(cfg.stored.audio_out, 'audio_none');
    assert.equal(cfg.restartRequired, true);
    await shot('saved');

    await submit('logout-form');
    await mode('login');
    assert.deepEqual(await b.evaluate(`(() => { const e = document.getElementById('login-password');
      return [e.type, e.autocomplete]; })()`), ['password', 'current-password']);
    await fill('login-password', 'definitely-not-the-password');
    await submit('login-form');
    await waitFor("/Nieprawidłowe dane logowania/.test(document.getElementById('admin-message').textContent)", 'bad login');
    assert.equal(await b.evaluate("document.getElementById('admin').dataset.mode"), 'login');
    await shot('bad_login');

    await fill('login-password', password);
    await submit('login-form');
    await mode('admin');
    await b.evaluate("(() => { document.getElementById('audio-out').value = 'pcm5102a'; return true; })()");
    await submit('config-form');
    await waitFor("/Zapisano/.test(document.getElementById('admin-message').textContent)", 'saved back');
    const back = await b.evaluate("fetch('/api/v2/config').then((r) => r.json())");
    assert.equal(back.stored.audio_out, 'pcm5102a');
    assert.equal(back.restartRequired, false);
    await submit('logout-form');
    await mode('login');

    const leaks = await b.evaluate(`JSON.stringify([location.href, localStorage.length, sessionStorage.length,
      document.documentElement.outerHTML.includes(${JSON.stringify(password)})])`);
    assert.equal(leaks, JSON.stringify([`${BASE}/`, 0, 0, false]));
    const anon = await b.evaluate("fetch('/api/v2/auth/session').then((r) => r.json())");
    assert.equal(anon.authenticated, false);
    assert.deepEqual(b.problems, []);
  } finally {
    b.close();
  }
  for (const f of shots) assert.ok(readFileSync(f).length > 5000, f);
});
