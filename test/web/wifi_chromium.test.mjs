// Chromium (headless, DevTools protocol) on the real host API server with the simulated Wi-Fi
// (--wifi 1): the configuration portal on the emulated AP address (127.0.0.2) and the panel's
// "Sieć" section on the home network (127.0.0.1). Fixture networks: test/support/host_api_server.cpp.
// Covers: the portal lists networks as text (a hostile SSID is no markup), enterprise disabled,
// local validation sends nothing, reveal toggles the field type, a wrong password comes back to the
// form with the error and a cleared field, nothing in storage / cookies / URLs, a success shows the
// address and "Zakończ" closes the AP; the panel shows the network (no password), a bad change rolls
// back with the error at the password field, a good one switches, no horizontal scroll on a phone.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';

import { launch, panelHelpers as helpers, sleep } from './cdp.mjs';

const CHROMIUM = process.env.VOXONE_CHROMIUM;
const SERVER = process.env.VOXONE_HOST_SERVER;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
if (!CHROMIUM || !SERVER) throw new Error('run through scripts/gen2_tests.py');

const ADMIN = `pw-${randomBytes(12).toString('hex')}`;
const EVIL = '<img src=x onerror=alert(1)>';
const LAB_PW = 'lab-fixture-1';
const LAB2_PW = 'lab-fixture-2';
const WRONG = 'wrong-password-1';

function freePort() {
  return new Promise((resolve) => {
    const s = createServer();
    s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => resolve(port)); });
  });
}

async function startServer(data, port) {
  let log = '';
  const p = spawn(SERVER, [data, '--port', String(port), '--iterations', '1000', '--wifi', '1', '--wifi-delay-ms', '150',
    '--wifi-handover-ms', '4000', '--wifi-finish-ms', '500', '--wifi-change-delay-ms', '300', '--wifi-scan-min-ms', '500',
    '--wifi-attempt-ms', '3000', '--wifi-attempts', '30'], { stdio: ['ignore', 'pipe', 'pipe'] });
  p.stderr.on('data', (d) => { log += d; });
  await new Promise((resolve, reject) => {
    const t0 = setTimeout(() => reject(new Error('server did not start')), 10000);
    p.stdout.on('data', (d) => { if (/LISTENING/.test(d)) { clearTimeout(t0); resolve(); } });
  });
  p.log = () => log;
  return p;
}

async function shot(t, name) {
  if (!ARTIFACTS) return;
  await t.screenshot(join(ARTIFACTS, `wifi_${name}.png`));
}

const NO_TRACES = `(() => ({
  local: localStorage.length, session: sessionStorage.length, cookie: document.cookie,
  urls: performance.getEntriesByType('resource').map((e) => e.name).concat([location.href]),
}))()`;

test('portal and panel network change', { timeout: 240000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'voxone-wifi-'));
  const port = await freePort();
  const srv = await startServer(data, port);
  const portal = `http://127.0.0.2:${port}`;
  const b = await launch(CHROMIUM, { width: 390, height: 844 });
  const t = b.tab;
  const h = helpers(t);
  const st = "document.getElementById('status').textContent";
  try {
    await t.viewport(390, 844, true);
    // The AP comes up after the first scan.
    for (let i = 0; i < 50; ++i) {
      const r = await fetch(`${portal}/api/v2/onboarding`).catch(() => null);
      if (r && r.status === 200) break;
      await sleep(100);
    }
    await t.navigate(`${portal}/`);
    await t.waitFor("!document.getElementById('list-view').hidden && document.querySelectorAll('#networks li').length === 6", 'list');
    assert.match(await t.evaluate(st), /Brak zapisanej sieci/);
    const names = await t.evaluate("[...document.querySelectorAll('#networks .name')].map((e) => e.textContent)");
    assert.ok(names.includes(EVIL));
    assert.equal(await t.evaluate('document.querySelectorAll("img").length'), 0);
    assert.equal(await t.evaluate("[...document.querySelectorAll('#networks button')].find((x) => x.textContent.startsWith('Firma')).disabled"), true);
    assert.equal(await h.noHScroll(), true, 'portal list');
    await shot(t, 'portal_list_phone');

    // Local checks send nothing; reveal.
    await t.evaluate("[...document.querySelectorAll('#networks button')].find((x) => x.querySelector('.name').textContent === 'VoxLab').click()");
    await t.waitFor("!document.getElementById('form-view').hidden", 'form');
    assert.equal(await t.evaluate("document.getElementById('ssid').value"), 'VoxLab');
    const before = await t.evaluate("performance.getEntriesByType('resource').length");
    await h.fill('password', 'short');
    await h.click('#submit');
    await t.waitFor("!document.getElementById('password-error').hidden", 'local error');
    assert.equal(await t.evaluate("performance.getEntriesByType('resource').length"), before);
    assert.equal(await t.evaluate("document.getElementById('password').type"), 'password');
    await h.click('#show');
    assert.equal(await t.evaluate("document.getElementById('password').type"), 'text');
    await h.click('#show');

    // Wrong password: back to the form with the error, the field cleared, nothing saved.
    await h.fill('password', WRONG);
    await h.click('#submit');
    await t.waitFor(`${st}.includes('Błędne hasło')`, 'wrong password', 20000);
    assert.equal(await t.evaluate("document.getElementById('form-view').hidden"), false);
    assert.equal(await t.evaluate("document.getElementById('password').value"), '');
    assert.throws(() => readFileSync(join(data, 'voxone/wifi.cfg')));
    await shot(t, 'portal_wrong_password_phone');

    // Success: address shown, "Zakończ" closes the AP.
    await h.fill('password', LAB_PW);
    await h.click('#submit');
    await t.waitFor("!document.getElementById('done-view').hidden", 'done', 20000);
    assert.equal(await h.text('#address'), 'http://10.0.0.23/');
    const traces = await t.evaluate(NO_TRACES);
    assert.deepEqual([traces.local, traces.session, traces.cookie], [0, 0, '']);
    for (const u of traces.urls) for (const pw of [WRONG, LAB_PW]) assert.ok(!u.includes(pw), u);
    assert.equal(await t.evaluate(`document.body.textContent.includes(${JSON.stringify(LAB_PW)})`), false);
    await shot(t, 'portal_done_phone');
    await h.click('#finish');
    await t.waitFor(`${st}.startsWith('Konfiguracja zakończona')`, 'finished');
    for (let i = 0; i < 50 && !srv.log().includes('SIM wifi ap=down'); ++i) await sleep(100);
    assert.ok(srv.log().includes('SIM wifi ap=down'));

    // Panel on the home network.
    const base = `http://127.0.0.1:${port}`;
    await t.navigate(`${base}/`);
    await t.waitFor("document.body.dataset.ready === 'true'", 'page ready');
    await t.waitFor("document.getElementById('admin').dataset.mode === 'setup'", 'setup mode');
    await h.fill('setup-code', readFileSync(join(data, 'display_setup_code'), 'utf8').trim());
    await h.fill('setup-password', ADMIN);
    await h.fill('setup-password2', ADMIN);
    await h.click('#setup-form button[type=submit]');
    await t.waitFor("document.body.dataset.view === 'panel'", 'panel');
    await h.section('network');
    await t.waitFor("document.getElementById('network-info')?.textContent.includes('VoxLab')", 'network info');
    const infoText = await h.text('#network-info');
    assert.match(infoText, /10\.0\.0\.23/);
    assert.match(infoText, /Zapisana w urządzeniu\s*tak/);
    assert.equal(await h.noHScroll(), true, 'panel network');
    await shot(t, 'panel_network_phone');

    // Bad change: rollback, error at the password field.
    await h.fill('network-ssid', 'VoxLab-2');
    await h.fill('network-password', WRONG);
    await h.click('#network-save');
    await t.waitFor("!document.getElementById('network-password-err').hidden", 'rollback error', 30000);
    assert.match(await h.text('#network-password-err'), /Błędne hasło.*Przywrócono poprzednią sieć/);
    assert.equal(await t.evaluate("document.getElementById('network-password').value"), '');
    assert.match(await h.text('#network-info'), /VoxLab(?!-2)/);
    await shot(t, 'panel_network_rollback_phone');

    // Good change.
    await h.fill('network-ssid', 'VoxLab-2');
    await h.fill('network-password', LAB2_PW);
    await h.click('#network-save');
    await t.waitFor("document.getElementById('network-msg').textContent.startsWith('Połączono z nową siecią')", 'changed', 30000);
    assert.match(await h.text('#network-info'), /VoxLab-2/);
    assert.match(await h.text('#network-info'), /10\.0\.1\.42/);
    const p = await t.evaluate(NO_TRACES);
    assert.equal(p.local + p.session, 0);
    for (const u of p.urls) assert.ok(!u.includes(LAB2_PW), u);
    assert.deepEqual(b.problems(), []);
  } finally {
    await b.close();
    srv.kill('SIGTERM');
    await new Promise((r) => srv.once('exit', r));
    const log = srv.log();
    for (const s of [LAB_PW, LAB2_PW, WRONG, ADMIN, 'VoxLab', 'onerror']) assert.ok(!log.includes(s), `log has ${s}`);
    rmSync(data, { recursive: true, force: true });
  }
});
