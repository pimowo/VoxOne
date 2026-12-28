// Chromium (headless, DevTools protocol) on the real host API server: the M4d station search in
// the panel ("Stacje" -> tabs "Moje stacje" / "Wyszukaj"). Own server (VOXONE_HOST_SERVER) with a
// local fake directory mirror (plain HTTP on 127.0.0.1 - the host stand-in; the device itself
// only talks verified HTTPS, see test/test_search and the L0 HIL).
// Covers: tabs (aria, arrow keys), local query check (nothing sent), Enter starts the search,
// loading / empty / upstream error / cancel / TLS refusal states, results as text (hostile name,
// only the host of a URL with a token), "Odtwórz" = temporary station (header, pilot badge, GRA
// on the row, nothing saved), "Dodaj" -> "Zapisana" + "Moje stacje" with GRA, a new search marks
// it saved, reload keeps nothing, no horizontal scroll on phone + desktop with screenshots,
// logout leaves no results in the page.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { createServer as createHttp } from 'node:http';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';

import { launch, panelHelpers as helpers, sleep } from './cdp.mjs';

const CHROMIUM = process.env.VOXONE_CHROMIUM;
const SERVER = process.env.VOXONE_HOST_SERVER;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
if (!CHROMIUM || !SERVER) throw new Error('run through scripts/gen2_tests.py');

const PASSWORD = `pw-${randomBytes(12).toString('hex')}`;
const TOKEN = `tok${randomBytes(8).toString('hex')}`;
const EVIL = '<img src=x onerror=alert(1)>';

function record(i, extra = {}) {
  return {
    stationuuid: `${String(i).padStart(8, '0')}-0000-4000-8000-000000000000`, name: `Jazz ${i}`,
    url: `http://jazz${i}.example/live.mp3`, url_resolved: `http://jazz${i}.example/live.mp3`, country: 'Poland',
    countrycode: 'PL', codec: 'MP3', bitrate: 128, hls: 0, lastcheckok: 1, tags: 'jazz', ...extra,
  };
}

const FIXTURE = [
  record(1, { name: 'Jazz Radio Kraków — bardzo długa nazwa stacji, która musi się zawinąć na telefonie' }),
  record(2, { name: EVIL, url_resolved: `https://secret.example:8443/live.aac?token=${TOKEN}`, codec: 'AAC', bitrate: 64 }),
  record(3, { url_resolved: 'http://hls.example/live/playlist.m3u8', hls: 1, country: 'Germany', countrycode: 'DE' }),
  ...[4, 5, 6, 7, 8, 9, 10, 11, 12].map((i) => record(i)),
];

// Fake directory: mode ok | empty | status500 | slow.
function startUpstream() {
  const st = { mode: 'ok', delayMs: 0, requests: 0 };
  const srv = createHttp((req, res) => {
    st.requests += 1;
    const send = () => {
      if (st.mode === 'status500') {
        res.writeHead(500, { 'Content-Type': 'application/json' });
        res.end('{}');
        return;
      }
      const body = JSON.stringify(st.mode === 'empty' ? [] : FIXTURE);
      res.writeHead(200, { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(body) });
      res.end(body);
    };
    if (st.mode === 'slow') setTimeout(() => res.destroy(), 6000);
    else setTimeout(send, st.delayMs);
  });
  return new Promise((resolve) => srv.listen(0, '127.0.0.1', () => resolve({ srv, st, port: srv.address().port })));
}

function freePort() {
  return new Promise((resolve) => {
    const s = createServer();
    s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => resolve(port)); });
  });
}

async function startServer(data, port, extra) {
  const p = spawn(SERVER, [data, '--port', String(port), '--iterations', '1000', ...extra], { stdio: ['ignore', 'pipe', 'ignore'] });
  await new Promise((resolve, reject) => {
    const t0 = setTimeout(() => reject(new Error('server did not start')), 10000);
    p.stdout.on('data', (d) => { if (/LISTENING/.test(d)) { clearTimeout(t0); resolve(); } });
  });
  return p;
}

async function shot(t, name) {
  if (!ARTIFACTS) return;
  await t.screenshot(join(ARTIFACTS, `search_${name}.png`));
}

async function setupAccount(t, h, base, dataDir) {
  await t.navigate(`${base}/`);
  await t.waitFor("document.body.dataset.ready === 'true'", 'page ready');
  await t.waitFor("document.getElementById('admin').dataset.mode === 'setup'", 'setup mode');
  await h.fill('setup-code', readFileSync(join(dataDir, 'display_setup_code'), 'utf8').trim());
  await h.fill('setup-password', PASSWORD);
  await h.fill('setup-password2', PASSWORD);
  await h.click('#setup-form button[type=submit]');
  await t.waitFor("document.body.dataset.view === 'panel'", 'panel');
  await h.live();
}

const status = "document.getElementById('search-status').textContent";

// In the page: record every request URL (window.__seen) and hold the answer to the next search
// start (?q=) for 1.5 s after it arrived (window.__startInFlight) - the request itself is sent at
// once, so the device really starts the search. One shot; a reload removes it.
const HOLD_START_ANSWER = `(() => {
  const real = window.fetch;
  let hold = true;
  window.__seen = [];
  window.__startInFlight = false;
  window.fetch = async (...a) => {
    const url = String(a[0]);
    window.__seen.push(url);
    const held = hold && url.includes('/stations/search?q=');
    if (held) { hold = false; window.__startInFlight = true; }
    const r = await real(...a);
    if (held) {
      await new Promise((res) => setTimeout(res, 1500));
      window.__startInFlight = false;
    }
    return r;
  };
  return true;
})()`;

test('panel search: tabs, states, results as text, listen without saving, add, layout', { timeout: 240000 }, async () => {
  const up = await startUpstream();
  const data = mkdtempSync(join(tmpdir(), 'voxone-search-'));
  const port = await freePort();
  const base = `http://127.0.0.1:${port}`;
  const srv = await startServer(data, port, ['--search-upstream', String(up.port), '--search-interval-ms', '0',
    '--search-total-ms', '3000', '--search-attempt-ms', '2500']);
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = helpers(t);
  try {
    await setupAccount(t, h, base, data);
    await h.section('stations');
    assert.equal(await h.text('#h-stations'), 'Stacje');
    assert.deepEqual(await t.evaluate("[...document.querySelectorAll('[role=tab]')].map((x) => [x.textContent, x.getAttribute('aria-selected')])"),
      [['Moje stacje', 'true'], ['Wyszukaj', 'false']]);
    assert.equal(await h.visible('#panel-mine'), true);
    assert.equal(await h.visible('#panel-search'), false);
    // Keyboard: focus the selected tab, ArrowRight selects "Wyszukaj".
    await t.evaluate("document.getElementById('tab-mine').focus()");
    await h.key('ArrowRight', 39);
    await t.waitFor("document.getElementById('tab-search').getAttribute('aria-selected') === 'true'", 'search tab');
    assert.equal(await t.evaluate("document.activeElement.id"), 'tab-search');
    assert.equal(await h.visible('#panel-search'), true);
    assert.equal(await h.visible('#panel-mine'), false);
    assert.equal(await t.evaluate("document.querySelector('label.search-q span').textContent"), 'Nazwa stacji');

    // Local check: nothing goes to the device.
    await h.click('#search-go');
    await t.waitFor(`${status} === 'Wpisz nazwę stacji.'`, 'empty query');
    assert.equal(up.st.requests, 0);

    // Enter starts the search; loading state while the directory answers.
    up.st.delayMs = 800;
    await h.fill('search-q', 'jazz');
    await t.evaluate("document.getElementById('search-q').focus()");
    await h.key('Enter', 13, '\r');
    await t.waitFor(`${status}.startsWith('Szukam')`, 'loading');
    assert.equal(await t.evaluate("document.getElementById('search-go').disabled"), true);
    assert.equal(await h.visible('#search-cancel'), true);
    await shot(t, 'desktop_loading');
    await t.waitFor("document.querySelectorAll('#search-results li').length === 12", 'results');
    up.st.delayMs = 0;
    assert.match(await t.evaluate(status), /Wyniki dla „jazz”: 12/);
    // Results are text: the hostile name is not markup, a URL with a token shows only its host.
    const names = await t.evaluate("[...document.querySelectorAll('#search-results .st-name')].map((e) => e.textContent)");
    assert.equal(names[1], EVIL);
    assert.equal(await t.evaluate("document.querySelectorAll('#search-results img').length"), 0);
    assert.equal(await t.evaluate(`document.getElementById('search-results').textContent.includes(${JSON.stringify(TOKEN)})`), false);
    assert.equal(await t.evaluate("document.querySelector('#search-results li:nth-child(2) .st-url').textContent"), 'secret.example:8443');
    assert.equal(await t.evaluate("document.querySelector('#search-results li:nth-child(2) .st-meta').textContent"), 'Poland · AAC · 64 kb/s');
    assert.match(await t.evaluate("document.querySelector('#search-results li:nth-child(3) .st-marks').textContent"), /HLS/);
    assert.equal(await h.noHScroll(), true, 'desktop results');
    await shot(t, 'desktop_results');

    // Odtwórz: a temporary station - header, pilot badge, GRA on the row, nothing saved.
    await h.click('#search-results li:nth-child(1) [data-act=play]');
    await t.waitFor("document.querySelector('#search-results li:nth-child(1) .mark.on')?.textContent === 'GRA'", 'GRA on result');
    assert.match(await h.text('#hdr-station'), /^Jazz Radio Kraków/);
    assert.equal((await h.api('/api/v2/stations')).body.count, 0);
    const audio = (await h.api('/api/v2/audio')).body;
    assert.deepEqual([audio.radio.stationId, audio.radio.temporary, audio.lastStationId], [null, true, null]);
    await h.section('pilot');
    await t.waitFor("[...document.querySelectorAll('#np-meta .tag')].some((e) => e.textContent === 'Z wyszukiwania — niezapisana')", 'pilot badge');
    await shot(t, 'desktop_pilot_temporary');
    // STOP, then PLAY resumes the result (not an older station); the badge follows the state.
    await h.click('#btn-play');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped');
    assert.equal(await t.evaluate("document.getElementById('btn-play').disabled"), false);
    await h.click('#btn-play');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Gra'", 'resumed');
    assert.match(await h.text('#hdr-station'), /^Jazz Radio Kraków/);

    // Dodaj: saved through the device; the row turns "Zapisana", "Moje stacje" shows it playing.
    await h.section('stations');
    assert.equal(await h.visible('#panel-search'), true, 'the tab is kept');
    await h.click('#search-results li:nth-child(1) [data-act=add]');
    await t.waitFor("document.querySelector('#search-results li:nth-child(1) [data-act=add]').textContent === 'Zapisana'", 'saved');
    assert.equal(await t.evaluate("document.querySelector('#search-results li:nth-child(1) [data-act=add]').disabled"), true);
    assert.match(await t.evaluate("document.querySelector('#search-results li:nth-child(1) .st-marks').textContent"), /ZAPISANA/);
    await h.click('#tab-mine');
    await t.waitFor("document.querySelectorAll('#stations li').length === 1", 'in Moje stacje');
    await t.waitFor("document.querySelector('#stations li .mark.on')?.textContent === 'GRA'", 'GRA in Moje stacje');
    assert.equal((await h.api('/api/v2/audio')).body.radio.temporary, false);
    // A new search marks it saved.
    await h.click('#tab-search');
    await h.fill('search-q', 'jazz');
    await h.click('#search-go');
    await t.waitFor(`${status}.startsWith('Wyniki')`, 'second search');
    assert.equal(await t.evaluate("document.querySelector('#search-results li:nth-child(1) [data-act=add]').textContent"), 'Zapisana');

    // States: upstream error, empty, cancel.
    up.st.mode = 'status500';
    await h.fill('search-q', 'rock');
    await h.click('#search-go');
    await t.waitFor(`${status}.includes('odpowiedział niepoprawnie')`, 'bad response');
    up.st.mode = 'empty';
    await h.fill('search-q', 'nic takiego');
    await h.click('#search-go');
    await t.waitFor(`${status} === 'Brak wyników dla „nic takiego”.'`, 'empty');
    assert.equal(await h.visible('#search-results'), false);
    // Cancel while the device's answer to the start is still on the way ("Anuluj" is already
    // shown): the request goes out at once, only its answer reaches the page late. A late 202
    // must not restart the polling or overwrite "Anulowano".
    await t.evaluate(HOLD_START_ANSWER);
    up.st.mode = 'slow';
    await h.fill('search-q', 'wolne');
    await h.click('#search-go');
    await t.waitFor(`${status}.startsWith('Szukam')`, 'slow loading');
    assert.equal(await t.evaluate('window.__startInFlight'), true, 'the start answer is still held');
    await h.click('#search-cancel');
    await t.waitFor(`${status}.startsWith('Anulowano')`, 'cancelled before the first answer');
    assert.equal(await t.evaluate("document.getElementById('search-go').disabled"), false);
    await t.waitFor('window.__startInFlight === false', 'held start answer delivered');
    await sleep(900);  // > pollMs: a poll the late answer started would be visible by now
    assert.equal(await t.evaluate(`${status}.startsWith('Anulowano')`), true, 'late start answer ignored');
    assert.equal(await t.evaluate("window.__seen.some((u) => u.includes('stations/search?id='))"), false, 'no poll after cancel');
    await h.fill('search-q', 'inne');
    await h.click('#search-go');
    await t.waitFor(`/Trwa poprzednie wyszukiwanie|nie odpowiedział/.test(${status})`, 'busy while the device finishes', 10000);
    up.st.mode = 'ok';
    await sleep(3200);  // the device ends the slow search at its deadline
    await h.click('#search-go');
    await t.waitFor(`${status}.startsWith('Wyniki dla „inne”')`, 'works again');
    // Cancel while polling (the start answered 202, the page polls the search id).
    up.st.mode = 'slow';
    await t.evaluate('window.__seen = []');
    await h.fill('search-q', 'wolne');
    await h.click('#search-go');
    await t.waitFor("window.__seen.some((u) => u.includes('stations/search?id='))", 'slow search polled');
    await h.click('#search-cancel');
    await t.waitFor(`${status}.startsWith('Anulowano')`, 'cancelled while polling');
    assert.equal(await t.evaluate("document.getElementById('search-go').disabled"), false);
    up.st.mode = 'ok';
    await sleep(3200);  // the device ends the slow search at its deadline
    await h.click('#search-go');
    await t.waitFor(`${status}.startsWith('Wyniki dla „wolne”')`, 'works after a cancelled poll');

    // Phone: no horizontal scroll, long names wrap.
    await t.viewport(390, 844, true);
    await sleep(200);
    assert.equal(await h.noHScroll(), true, 'phone results');
    await shot(t, 'phone_results');
    await h.click('#tab-mine');
    await sleep(150);
    assert.equal(await h.noHScroll(), true, 'phone mine');
    await shot(t, 'phone_mine');
    await t.viewport(1280, 900, false);

    // Reload: the session stays (cookie), nothing of the search is kept.
    await t.navigate(`${base}/`);
    await t.waitFor("document.body.dataset.view === 'panel'", 'panel after reload');
    await h.section('stations');
    await h.click('#tab-search');
    assert.equal(await t.evaluate("document.querySelectorAll('#search-results li').length"), 0);
    assert.equal(await t.evaluate("document.getElementById('search-q').value"), '');

    // Logout: no results or URLs left.
    await h.fill('search-q', 'jazz');
    await h.click('#search-go');
    await t.waitFor("document.querySelectorAll('#search-results li').length === 12", 'results again');
    await h.click('#logout');
    await t.waitFor("document.body.dataset.view === 'login'", 'logout');
    const html = await t.evaluate("document.documentElement.outerHTML");
    assert.equal(html.includes('jazz2.example') || html.includes('secret.example') || html.includes('Jazz 4'), false);
    assert.deepEqual(b.problems(), []);
  } finally {
    await b.close();
    srv.kill('SIGKILL');
    up.srv.close();
    rmSync(data, { recursive: true, force: true });
  }
});

test('panel search: a refused certificate is a clear error, nothing else happens', { timeout: 60000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'voxone-search-tls-'));
  const port = await freePort();
  const base = `http://127.0.0.1:${port}`;
  const srv = await startServer(data, port, ['--search-upstream', 'tls,tls', '--search-interval-ms', '0']);
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = helpers(t);
  try {
    await setupAccount(t, h, base, data);
    await h.section('stations');
    await h.click('#tab-search');
    await h.fill('search-q', 'jazz');
    await h.click('#search-go');
    await t.waitFor(`${status}.includes('certyfikat TLS nie przeszedł weryfikacji')`, 'TLS error');
    assert.equal(await t.evaluate("document.getElementById('search-status').className.includes('error-text')"), true);
    assert.equal(await t.evaluate("document.querySelectorAll('#search-results li').length"), 0);
    await shot(t, 'desktop_tls_error');
    assert.deepEqual(b.problems(), []);
  } finally {
    await b.close();
    srv.kill('SIGKILL');
    rmSync(data, { recursive: true, force: true });
  }
});
