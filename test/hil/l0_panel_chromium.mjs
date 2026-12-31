// HIL client (M4c, VOX-GEN2-15): the WWW panel v1 in a real Chromium over Wi-Fi against L0.
// Run by the M4c HIL orchestrator (node --test), never by the host gate. The password arrives as
// one JSON line {"password"} on stdin and stays in this process; nothing here prints it.
//   VOXONE_L0_MODE=flow  login, Moje stacje (hostile name as text, order, edit; the orchestrator
//                        added 3 public stations), play from the list on the real radio, NEXT only
//                        moves the choice (audio session unchanged), confirm the same station
//                        without a new connection, NEXT+confirm, STOP, PLAY held back (no "Gra"
//                        before the device), volume/MUTE, LINE blocks the level controls, settings
//                        conflict from a second tab, second tab follows over the WebSocket, delete
//                        of the playing station refused (409), keyboard, no horizontal scroll on
//                        desktop and phone, screenshots, logout without traces.
//   VOXONE_L0_MODE=display  (M5c) login, Wyświetlacz: brightness 40 % saved from the form (the
//                        orchestrator times the panel's PANEL backlight=40 line against the
//                        click), scroll speed 80 px/s + pause 0,5 s, field error for 3 %; Sprzęt:
//                        input mode Buttons3 saved (restart text). Click times (ms since the epoch)
//                        in <artifacts>/display.json; desktop and phone screenshots.
//   VOXONE_L0_MODE=idle  login, then the panel only listens for VOXONE_L0_IDLE_S seconds (no
//                        REST; WebSocket ping/pong only); result in <artifacts>/keepalive.json:
//                        link states seen, HTTP requests sent by the page, session still alive.
// Env: VOXONE_API_BASE (http://<L0>), VOXONE_CHROMIUM, VOXONE_TEST_ARTIFACTS, VOXONE_L0_VERSION.
import assert from 'node:assert/strict';
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';

import { launch, panelHelpers, sleep } from '../web/cdp.mjs';

const BASE = process.env.VOXONE_API_BASE;
const CHROMIUM = process.env.VOXONE_CHROMIUM;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
const MODE = process.env.VOXONE_L0_MODE;
const VERSION = process.env.VOXONE_L0_VERSION;
const IDLE_S = Number(process.env.VOXONE_L0_IDLE_S ?? 990);
if (!BASE || !CHROMIUM || !ARTIFACTS || !MODE || !VERSION) throw new Error('run by the M4c HIL orchestrator');
const EVIL = '<img src=x onerror=alert(1)>';
const PLAY_MS = 30000;  // real stream start over Wi-Fi

async function password() {
  let text = '';
  for await (const chunk of process.stdin) text += chunk;
  return JSON.parse(text).password;
}

async function login(t, h, pw) {
  await t.navigate(`${BASE}/`);
  await t.waitFor("document.body.dataset.ready === 'true'", 'page ready', 20000);
  await t.waitFor("document.getElementById('admin').dataset.mode === 'login'", 'login mode');
  await h.fill('login-password', pw);
  await h.click('#login-form button[type=submit]');
  await t.waitFor("document.body.dataset.view === 'panel'", 'panel', 20000);
  await h.live(20000);
}

// The package must hold no LAN address: the IP shown in "System" is masked in the picture only.
async function shot(t, name) {
  await t.evaluate(`document.querySelectorAll('#system-info dd').forEach((d) => {
    if (/^\\d+\\.\\d+\\.\\d+\\.\\d+$/.test(d.textContent)) d.textContent = 'L0_IP'; }), true`);
  await t.screenshot(join(ARTIFACTS, `l0_panel_${name}.png`));
}

test('L0 panel flow in Chromium over Wi-Fi', { skip: MODE !== 'flow', timeout: 600000 }, async () => {
  const pw = await password();
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = panelHelpers(t);
  const steps = [];
  const step = (name) => { steps.push([name, Date.now()]); };
  try {
    await login(t, h, pw);
    step('login');
    assert.equal(await t.evaluate('document.cookie'), '');
    assert.match(await h.text('#foot'), new RegExp(`firmware ${VERSION.replace(/\./g, '\\.')}`));
    await t.waitFor("document.getElementById('hdr-state').textContent !== '—'", 'header state');
    await shot(t, 'desktop_pilot_start');
    const urls = (await h.api('/api/v2/stations')).body.stations.map((s) => new URL(s.url).host);

    // --- Moje stacje ---------------------------------------------------------------------------
    await h.section('stations');
    await t.waitFor("document.querySelectorAll('#stations li').length === 3", 'three stations');
    const names = await t.evaluate("[...document.querySelectorAll('#stations .st-name')].map((e) => e.textContent)");
    await h.click('#station-add');
    await h.fill('station-name', EVIL);
    await h.fill('station-url', 'http://xss.invalid/stream');
    await h.click('#station-save');
    await t.waitFor("document.querySelectorAll('#stations li').length === 4", 'hostile station added');
    assert.equal(await t.evaluate("document.querySelector('#stations li:nth-child(4) .st-name').textContent"), EVIL);
    assert.equal(await t.evaluate("document.querySelectorAll('img').length"), 0);
    await h.click('#stations li:nth-child(4) [data-act=up]');
    await t.waitFor("document.querySelector('#stations li:nth-child(3) .st-name').textContent === " + JSON.stringify(EVIL), 'moved up');
    await h.click('#stations li:nth-child(3) [data-act=delete]');
    await h.click('#stations li:nth-child(3) [data-act=confirm-delete]');
    await t.waitFor("document.querySelectorAll('#stations li').length === 3", 'hostile station deleted');
    await h.click('#stations li:nth-child(1) [data-act=edit]');
    await h.fill('station-name', `${names[0]} (edycja)`);
    await h.click('#station-save');
    await t.waitFor(`document.querySelector('#stations li:nth-child(1) .st-name').textContent === ${JSON.stringify(`${names[0]} (edycja)`)}`, 'edited');
    await h.click('#stations li:nth-child(1) [data-act=edit]');
    await h.fill('station-name', names[0]);
    await h.click('#station-save');
    await t.waitFor(`document.querySelector('#stations li:nth-child(1) .st-name').textContent === ${JSON.stringify(names[0])}`, 'name back');
    step('stations');
    // Play from the list: GRA only when the device plays.
    await h.click('#stations li:nth-child(1) [data-act=play]');
    await t.waitFor("document.querySelector('#stations li:nth-child(1) .mark.on')?.textContent === 'GRA'", 'GRA mark', PLAY_MS);
    assert.equal(await h.text('#hdr-state'), 'Gra');
    step('play_from_list');
    await shot(t, 'desktop_stations_playing');

    // --- pilot ---------------------------------------------------------------------------------
    await h.section('pilot');
    await t.waitFor("document.getElementById('np-meta').textContent.length > 0", 'codec shown');
    const s0 = (await h.api('/api/v2/audio')).body;
    await h.click('#btn-next');
    await t.waitFor("!document.getElementById('selection').hidden", 'selection');
    assert.equal(await h.text('#sel-name'), names[1]);
    await sleep(1500);
    const s1 = (await h.api('/api/v2/audio')).body;
    assert.deepEqual([s1.session, s1.radio.stationId, s1.state], [s0.session, s0.radio.stationId, 'playing']);
    assert.equal(await h.text('#np-station'), names[0]);
    await shot(t, 'desktop_pilot_selection');
    await h.click('#btn-prev');
    await t.waitFor(`document.getElementById('sel-name').textContent === ${JSON.stringify(names[0])}`, 'back');
    await h.click('#btn-confirm');
    await t.waitFor("document.getElementById('selection').hidden", 'closed');
    await t.waitFor("/już gra/.test(document.getElementById('toast').textContent)", 'same station');
    assert.equal((await h.api('/api/v2/audio')).body.session, s0.session);
    step('next_pending_same_station');
    await h.click('#btn-next');
    await t.waitFor("!document.getElementById('selection').hidden", 'selection again');
    await h.click('#btn-confirm');
    await t.waitFor(`document.getElementById('np-station').textContent === ${JSON.stringify(names[1])} && document.getElementById('hdr-state').textContent === 'Gra'`, 'switched', PLAY_MS);
    step('confirm_switch');
    await h.click('#btn-play');  // STOP
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped');
    let paused = null;
    t.on((m) => { if (m.method === 'Fetch.requestPaused') paused = m.params.requestId; });
    await t.send('Fetch.enable', { patterns: [{ urlPattern: '*/api/v2/playback', requestStage: 'Request' }] });
    await h.click('#btn-play');
    for (let i = 0; i < 50 && !paused; ++i) await sleep(50);
    assert.ok(paused, 'request intercepted');
    await sleep(1500);
    assert.match(await h.text('#pending'), /Wznawiam/);
    assert.equal(await h.text('#hdr-state'), 'Zatrzymane');
    await t.send('Fetch.continueRequest', { requestId: paused });
    await t.send('Fetch.disable');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Gra'", 'resumed', PLAY_MS);
    step('play_held_back');

    // --- level ---------------------------------------------------------------------------------
    await h.fill('volume', 20);
    await t.waitFor("document.getElementById('hdr-volume').textContent === '20 %'", 'volume 20');
    assert.equal((await h.api('/api/v2/audio')).body.level.volume, 20);
    await h.click('#btn-mute');
    await t.waitFor("document.getElementById('btn-mute').getAttribute('aria-pressed') === 'true'", 'muted');
    assert.equal((await h.api('/api/v2/audio')).body.level.muted, true);
    await h.click('#btn-mute');
    await t.waitFor("document.getElementById('btn-mute').getAttribute('aria-pressed') === 'false'", 'unmuted');
    step('volume_mute');

    // --- LINE (low level) and back ---------------------------------------------------------------
    const orig = (await h.api('/api/v2/settings')).body.settings;
    await h.section('audio');
    await t.waitFor("!document.getElementById('settings-form').hidden", 'settings form');
    await h.check('outputMode', 'line');
    await h.fill('set-maxVolume', 30);
    await h.click('#settings-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'LINE saved');
    await h.section('pilot');
    await t.waitFor("!document.getElementById('level-line').hidden", 'LINE box');
    assert.equal(await h.visible('#volume'), false);
    assert.equal(await h.visible('#btn-mute'), false);
    assert.equal(await h.visible('#hdr-line'), true);
    const blocked = await h.api('/api/v2/playback', 'POST', { action: 'volume', volume: 10 });
    assert.deepEqual([blocked.status, blocked.body.error.code], [409, 'unsupported_in_output_mode']);
    await shot(t, 'desktop_pilot_line');
    await h.section('audio');
    await h.check('outputMode', orig.outputMode);
    await h.fill('set-maxVolume', orig.maxVolume);
    await h.click('#settings-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'restored');
    const back = (await h.api('/api/v2/settings')).body.settings;
    assert.deepEqual([back.outputMode, back.maxVolume], [orig.outputMode, orig.maxVolume]);
    step('line');

    // --- second tab --------------------------------------------------------------------------------
    const t2 = await b.newTab(`${BASE}/`);
    const h2 = panelHelpers(t2);
    await t2.waitFor("document.body.dataset.view === 'panel' && document.body.dataset.link === 'live'", 'tab 2 live', 20000);
    await h.section('pilot');
    await h2.fill('volume', 25);
    await t.waitFor("document.getElementById('volume-value').textContent === '25 %'", 'tab 1 follows');
    await h.section('audio');
    await h2.section('audio');
    await h.fill('set-maxVolume', orig.maxVolume - 5);
    await h2.fill('set-maxVolume', orig.maxVolume - 10);
    await h2.click('#settings-save');
    await t2.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'tab 2 saved');
    await t.waitFor("!document.getElementById('settings-notice').hidden", 'tab 1 notice');
    assert.equal(await t.evaluate("document.getElementById('set-maxVolume').value"), String(orig.maxVolume - 5));
    await h.click('#settings-reload');
    await h.fill('set-maxVolume', orig.maxVolume);
    await h.click('#settings-save');
    await t.waitFor(`/Zapisano/.test(document.getElementById('settings-msg').textContent)`, 'tab 1 saved');
    await t2.waitFor(`document.getElementById('set-maxVolume').value === '${orig.maxVolume}'`, 'tab 2 follows settings');
    await t2.close();
    step('second_tab');

    // --- delete the playing station: refused -------------------------------------------------------
    await h.section('stations');
    await t.waitFor("!!document.querySelector('#stations li.is-playing')", 'playing row');
    await h.click('#stations li.is-playing [data-act=delete]');
    await h.click('#stations li.is-playing [data-act=confirm-delete]');
    await t.waitFor("/najpierw ją zatrzymaj/.test(document.querySelector('#stations li.is-playing').textContent)", '409');
    assert.equal(await t.evaluate("document.querySelectorAll('#stations li').length"), 3);
    await h.section('pilot');
    await h.click('#btn-play');  // STOP
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped');
    step('delete_refused_stop');

    // --- keyboard, layout ----------------------------------------------------------------------------
    await t.evaluate("document.querySelector('#nav button[data-section=hardware]').focus(), true");
    await h.key('Tab', 9);
    assert.deepEqual(await t.evaluate(`(() => { const e = document.activeElement;
      return [e.dataset.section, e.matches(':focus-visible'), getComputedStyle(e).outlineStyle]; })()`), ['system', true, 'solid']);
    await h.key('Enter', 13, '\r');
    await t.waitFor("document.body.dataset.section === 'system'", 'Enter');
    if (process.env.VOXONE_L0_EXPECT_IP !== '0') {  // '0' only for a dry run on the host server (no IP)
      await t.waitFor("document.getElementById('system-info').textContent.includes('Adres IP')", 'IP shown');
    }
    await shot(t, 'desktop_system');
    for (const sec of ['pilot', 'stations', 'audio', 'hardware', 'system']) {
      await h.section(sec);
      assert.equal(await h.noHScroll(), true, `desktop ${sec}`);
    }
    await shot(t, 'desktop_system_after');
    await t.viewport(390, 844, true);
    for (const sec of ['pilot', 'stations', 'audio', 'hardware', 'system']) {
      await h.section(sec);
      await sleep(200);
      assert.equal(await h.noHScroll(), true, `phone ${sec}`);
      await shot(t, `phone_${sec}`);
    }
    await t.viewport(1280, 900, false);
    step('layout');

    await h.click('#logout');
    await t.waitFor("document.body.dataset.view === 'login' && document.getElementById('admin').dataset.mode === 'login'", 'logged out');
    const html = await t.evaluate('document.documentElement.outerHTML');
    assert.equal(html.includes(pw), false);
    for (const u of urls) assert.equal(html.includes(u), false, 'station host left in the page');
    assert.deepEqual(await t.evaluate('[location.href, localStorage.length, sessionStorage.length, document.cookie]'),
      [`${BASE}/`, 0, 0, '']);
    assert.deepEqual(b.problems(), []);
    step('logout');
  } finally {
    writeFileSync(join(ARTIFACTS, 'panel_steps.json'), `${JSON.stringify(steps)}\n`);
    await b.close();
  }
});

test('L0 panel: display settings and input mode (M5c)', { skip: MODE !== 'display', timeout: 300000 }, async () => {
  const pw = await password();
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = panelHelpers(t);
  const out = { marks: {} };
  const saved = async (msg, label) => {
    await t.waitFor(`/Zapisano/.test(document.getElementById(${JSON.stringify(msg)}).textContent)`, label, 20000);
  };
  try {
    await login(t, h, pw);
    await h.section('display');
    await t.waitFor("!document.getElementById('display-form').hidden", 'display form', 20000);
    await t.waitFor("/ST7796S/.test(document.getElementById('display-support').textContent)", 'panel support');
    out.start = await t.evaluate("JSON.stringify(['set-brightness','set-scrollSpeed','set-scrollPauseDs','set-returnTimeoutS'].map((id) => document.getElementById(id).value))");
    await h.fill('set-brightness', 3);
    await h.click('#display-save');
    await t.waitFor("!document.getElementById('err-brightness').hidden", 'field error');
    await h.fill('set-brightness', 40);
    out.marks.brightnessClick = Date.now();
    await h.click('#display-save');
    await saved('display-msg', 'brightness saved');
    out.marks.brightnessSaved = Date.now();
    await sleep(1500);
    await h.fill('set-scrollSpeed', 80);
    await h.fill('set-scrollPauseDs', '0,5');
    out.marks.scrollClick = Date.now();
    await h.click('#display-save');
    await saved('display-msg', 'scroll saved');
    out.marks.scrollSaved = Date.now();
    await t.screenshot(join(ARTIFACTS, 'l0_panel_desktop_display.png'));
    await h.section('hardware');
    await t.waitFor("!document.getElementById('input-form').hidden && document.querySelectorAll('input[name=input]').length === 3", 'input form', 20000);
    out.inputBefore = await t.evaluate("document.querySelector('input[name=input]:checked')?.value ?? null");
    await h.check('input', 'buttons3');
    await h.click('#input-save');
    await t.waitFor("/ponownym uruchomieniu/.test(document.getElementById('input-msg').textContent)", 'input saved', 20000);
    out.inputState = await h.text('#input-state');
    await t.screenshot(join(ARTIFACTS, 'l0_panel_desktop_hardware_input.png'));
    await t.viewport(390, 844, true);
    await h.section('display');
    await sleep(300);
    out.phoneNoHScroll = await h.noHScroll();
    await t.screenshot(join(ARTIFACTS, 'l0_panel_phone_display.png'));
    out.problems = b.problems();
    out.pass = out.inputBefore === 'ec11' && /Buttons3/.test(out.inputState ?? '') && out.phoneNoHScroll === true &&
      out.problems.length === 0;
  } finally {
    writeFileSync(join(ARTIFACTS, 'display.json'), `${JSON.stringify(out)}\n`);
    await b.close();
  }
  assert.equal(out.pass, true, JSON.stringify(out));
});

test('L0 panel keeps the session alive by listening only', { skip: MODE !== 'idle', timeout: (IDLE_S + 180) * 1000 }, async () => {
  const pw = await password();
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = panelHelpers(t);
  const out = { idleS: IDLE_S };
  try {
    await login(t, h, pw);
    await t.waitFor("document.getElementById('hdr-state').textContent !== '—'", 'state');
    const requests = [];
    t.on((m) => {
      if (m.method === 'Network.requestWillBeSent' && m.params.type !== 'WebSocket') requests.push(new URL(m.params.request.url).pathname);
    });
    const t0 = Date.now();
    const links = new Set();
    let lastSnapshot = null;
    while (Date.now() - t0 < IDLE_S * 1000) {
      await sleep(15000);
      const s = await t.evaluate("JSON.stringify([document.body.dataset.view, document.body.dataset.link, document.getElementById('hdr-state').textContent])");
      lastSnapshot = JSON.parse(s);
      links.add(`${lastSnapshot[0]}/${lastSnapshot[1]}`);
    }
    out.listenedS = Math.round((Date.now() - t0) / 1000);
    out.linksSeen = [...links];
    out.pageRequests = requests.slice(0, 20);
    out.pageRequestCount = requests.length;
    out.last = lastSnapshot;
    const s = (await h.api('/api/v2/auth/session')).body;  // first REST of this session after the window
    out.sessionAfter = { authenticated: s.authenticated, idleLeftS: s.idleLeftS, ageLeftS: s.ageLeftS };
    out.problems = b.problems();
    await shot(t, 'desktop_after_idle');
    out.pass = out.linksSeen.length === 1 && out.linksSeen[0] === 'panel/live' && out.pageRequestCount === 0 &&
      s.authenticated === true && out.problems.length === 0;
  } finally {
    writeFileSync(join(ARTIFACTS, 'keepalive.json'), `${JSON.stringify(out)}\n`);
    await b.close();
  }
  assert.equal(out.pass, true, JSON.stringify(out));
});
