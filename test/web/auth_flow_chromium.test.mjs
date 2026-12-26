// Chromium headless flow (M2c, panel M4c) driven over the DevTools protocol: first setup with the
// code from the host stand-in for the device display, "Sprzęt" audio_out change with
// restartRequired, logout, a bad login attempt, login, change back, logout. Checks that the
// session cookie is invisible to page script, nothing lands in localStorage/sessionStorage or the
// URL, and no script error or CSP violation occurs.
// Needs VOXONE_API_BASE, VOXONE_CHROMIUM (set by scripts/gen2_tests.py) and the setup code: from
// VOXONE_DATA_DIR/display_setup_code (host server), or on the L0 (HIL) one JSON line
// {"code","password"} on stdin, kept only in this process. Screenshots go to VOXONE_TEST_ARTIFACTS.
import assert from 'node:assert/strict';
import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';

import { launch } from './cdp.mjs';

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

test('setup, change, logout, bad attempt, login, change back, logout', { timeout: 120000 }, async () => {
  const b = await launch(CHROMIUM, { width: 1280, height: 1000 });
  const t = b.tab;
  const shots = [];
  const shot = async (name) => {
    if (!ARTIFACTS) return;
    shots.push(await t.screenshot(join(ARTIFACTS, `auth_${name}.png`), false));
  };
  const mode = (m) => t.waitFor(`document.getElementById('admin')?.dataset.mode === '${m}'`, `mode ${m}`);
  const panel = () => t.waitFor("document.body.dataset.view === 'panel' && document.body.dataset.link === 'live'", 'panel');
  const fill = (id, value) => t.evaluate(`(() => { const e = document.getElementById(${JSON.stringify(id)});
    e.value = ${JSON.stringify(value)}; e.dispatchEvent(new Event('input', { bubbles: true })); return true; })()`);
  const click = (sel) => t.evaluate(`(() => { document.querySelector(${JSON.stringify(sel)}).click(); return true; })()`);
  const hardware = async () => {
    await click('#nav button[data-section=hardware]');
    await t.waitFor("!!document.getElementById('audio-out')?.options.length", 'hardware form');
  };
  const { code, password } = await secrets();
  try {
    await t.navigate(`${BASE}/`);
    await t.waitFor("document.body.dataset.ready === 'true'", 'page ready');
    await mode('setup');
    assert.match(await t.evaluate("document.getElementById('admin').textContent"), /fizycznego dostępu/);
    assert.deepEqual(await t.evaluate(`['setup-password','setup-password2'].map((i) => {
      const e = document.getElementById(i); return [e.type, e.autocomplete]; })`),
    [['password', 'new-password'], ['password', 'new-password']]);
    assert.equal(await t.evaluate("document.getElementById('app').hidden"), true);
    await shot('setup');

    await fill('setup-code', code);
    await fill('setup-password', 'short');
    await fill('setup-password2', 'short');
    await click('#setup-form button[type=submit]');
    await t.waitFor("/co najmniej 10/.test(document.getElementById('admin-message').textContent)", 'local policy');
    await fill('setup-password', password);
    await fill('setup-password2', password);
    await click('#setup-form button[type=submit]');
    await panel();
    assert.equal(await t.evaluate('document.cookie'), '');  // HttpOnly
    assert.match(await t.evaluate("document.getElementById('foot').textContent"), /firmware \d+\.\d+\.\d+/);
    await shot('panel');

    await hardware();
    await t.evaluate("(() => { document.getElementById('audio-out').value = 'audio_none'; return true; })()");
    await click('#config-form button[type=submit]');
    await t.waitFor("/ponownym uruchomieniu/.test(document.getElementById('hardware-message').textContent)", 'saved');
    assert.match(await t.evaluate("document.getElementById('restart').textContent"), /tak/);
    const cfg = await t.evaluate("fetch('/api/v2/config').then((r) => r.json())");
    assert.equal(cfg.stored.audio_out, 'audio_none');
    assert.equal(cfg.restartRequired, true);
    await shot('saved');

    await click('#logout');
    await mode('login');
    assert.equal(await t.evaluate("document.getElementById('sec-hardware').childElementCount"), 0);  // panel torn down
    assert.deepEqual(await t.evaluate(`(() => { const e = document.getElementById('login-password');
      return [e.type, e.autocomplete]; })()`), ['password', 'current-password']);
    await fill('login-password', 'definitely-not-the-password');
    await click('#login-form button[type=submit]');
    await t.waitFor("/Nieprawidłowe dane logowania/.test(document.getElementById('admin-message').textContent)", 'bad login');
    assert.equal(await t.evaluate("document.getElementById('admin').dataset.mode"), 'login');
    assert.equal(await t.evaluate("document.getElementById('login-password').value"), '');  // never kept
    await shot('bad_login');

    await fill('login-password', password);
    await click('#login-form button[type=submit]');
    await panel();
    await hardware();
    await t.evaluate("(() => { document.getElementById('audio-out').value = 'pcm5102a'; return true; })()");
    await click('#config-form button[type=submit]');
    await t.waitFor("/Zapisano/.test(document.getElementById('hardware-message').textContent)", 'saved back');
    const back = await t.evaluate("fetch('/api/v2/config').then((r) => r.json())");
    assert.equal(back.stored.audio_out, 'pcm5102a');
    assert.equal(back.restartRequired, false);
    await click('#logout');
    await mode('login');

    const leaks = await t.evaluate(`JSON.stringify([location.href, localStorage.length, sessionStorage.length,
      document.documentElement.outerHTML.includes(${JSON.stringify(password)})])`);
    assert.equal(leaks, JSON.stringify([`${BASE}/`, 0, 0, false]));
    const anon = await t.evaluate("fetch('/api/v2/auth/session').then((r) => r.json())");
    assert.equal(anon.authenticated, false);
    assert.deepEqual(b.problems(), []);
  } finally {
    await b.close();
  }
  for (const f of shots) assert.ok(readFileSync(f).length > 5000, f);
});
