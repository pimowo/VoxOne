// Chromium (headless, DevTools protocol) on the real host API server: the M4c panel end to end.
// 1) Gate server (VOXONE_API_BASE): setup, stations (validation, duplicate, hostile name as text),
//    play from the list, PLAY held back (no "Gra" before the device), NEXT = pending only,
//    confirm, same station without a restart, STOP, volume/MUTE, LINE blocks the level controls,
//    PATCH with field errors and a conflict from another tab, second tab follows the first over
//    the WebSocket, M5c display settings (field errors, hostile text, MENU/other-tab conflict,
//    stale revision) and the input mode (PUT, restart, conflict), a11y names of the new forms,
//    delete (409 while playing), keyboard, no horizontal scroll, desktop + phone screenshots,
//    logout without traces.
// 2) Own server (VOXONE_HOST_SERVER, short idle/absolute age, fixed --port): the stream keeps the
//    session past the idle time without REST, absolute session end -> login,
//    device gone -> offline with the last state marked stale, device back without the session ->
//    login.
// Screenshots go to VOXONE_TEST_ARTIFACTS (panel_*.png).
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';

import { launch, panelHelpers as helpers, sleep } from './cdp.mjs';

const BASE = process.env.VOXONE_API_BASE;
const CHROMIUM = process.env.VOXONE_CHROMIUM;
const DATA = process.env.VOXONE_DATA_DIR;
const SERVER = process.env.VOXONE_HOST_SERVER;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
if (!BASE || !CHROMIUM || !DATA || !SERVER) throw new Error('run through scripts/gen2_tests.py');

const PASSWORD = `pw-${randomBytes(12).toString('hex')}`;
const EVIL = '<img src=x onerror=alert(1)>';
const TOKEN_URL = `http://jazz.example/stream?token=${randomBytes(8).toString('hex')}`;

async function shot(t, name) {
  if (!ARTIFACTS) return;
  await t.screenshot(join(ARTIFACTS, `panel_${name}.png`));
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

async function addStation(t, h, name, url) {
  await h.click('#station-add');
  await h.fill('station-name', name);
  await h.fill('station-url', url);
  await h.click('#station-save');
}

test('panel: stations, pilot, level, LINE, settings, two tabs, delete, keyboard, layout, logout', { timeout: 240000 }, async () => {
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = helpers(t);
  try {
    await setupAccount(t, h, BASE, DATA);
    assert.equal(await t.evaluate('document.cookie'), '');  // HttpOnly session
    // Fresh device: nothing to resume, no "Gra" anywhere.
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'idle header');
    assert.equal(await t.evaluate("document.getElementById('btn-play').disabled"), true);
    assert.match(await h.text('#pending'), /Moich stacjach/);
    assert.equal(await h.visible('#selection'), false);
    await shot(t, 'desktop_pilot_empty');

    // --- Moje stacje -------------------------------------------------------------------------
    await h.section('stations');
    await h.click('#station-add');
    await h.fill('station-name', ' Spacja');
    await h.fill('station-url', 'ftp://x');
    await h.click('#station-save');
    await t.waitFor("!document.getElementById('station-url-error').hidden", 'url field error');
    assert.equal(await t.evaluate("document.getElementById('station-name').getAttribute('aria-invalid')"), 'true');
    assert.equal((await h.api('/api/v2/stations')).body.count, 0);  // nothing sent
    await h.click('#station-cancel');
    await addStation(t, h, 'Radio Jazz', TOKEN_URL);
    await t.waitFor("document.querySelectorAll('#stations li').length === 1", 'first station');
    await addStation(t, h, 'Nowy Świat', 'https://ns.example/live.m3u8');
    await t.waitFor("document.querySelectorAll('#stations li').length === 2", 'second station');
    await addStation(t, h, 'Duplikat', TOKEN_URL);  // device: 409 duplicate_url, shown at the field
    await t.waitFor("/już jest na liście/.test(document.getElementById('station-url-error').textContent)", 'duplicate');
    await h.click('#station-cancel');
    await addStation(t, h, EVIL, 'http://c.example/x');
    await t.waitFor("document.querySelectorAll('#stations li').length === 3", 'third station');
    const names = await t.evaluate("[...document.querySelectorAll('#stations .st-name')].map((e) => e.textContent)");
    assert.deepEqual(names, ['Radio Jazz', 'Nowy Świat', EVIL]);
    assert.equal(await t.evaluate("document.querySelectorAll('img').length"), 0);  // text, never markup
    // The URL query (token) is not displayed in the list.
    assert.equal(await t.evaluate(`document.getElementById('stations').textContent.includes(${JSON.stringify(TOKEN_URL)})`), false);
    // Reorder with the arrows (PATCH position): the third goes up.
    await h.click('#stations li:nth-child(3) [data-act=up]');
    await t.waitFor("document.querySelector('#stations li:nth-child(2) .st-name').textContent.startsWith('<img')", 'moved up');
    await h.click('#stations li:nth-child(2) [data-act=down]');
    await t.waitFor("document.querySelector('#stations li:nth-child(3) .st-name').textContent.startsWith('<img')", 'moved down');
    // Edit the name.
    await h.click('#stations li:nth-child(2) [data-act=edit]');
    assert.equal(await t.evaluate("document.getElementById('station-url').value"), 'https://ns.example/live.m3u8');
    await h.fill('station-name', 'Nowy Świat HLS');
    await h.click('#station-save');
    await t.waitFor("document.querySelector('#stations li:nth-child(2) .st-name').textContent === 'Nowy Świat HLS'", 'edited');
    // Race seen on L0 (VOX-GEN2-16 pass 2): a list GET answered before an edit must not overwrite
    // the edit when it arrives late. Hold the GET answer, edit meanwhile, then release it.
    {
      let held = null;
      let active = true;
      t.on((m) => {
        if (!active || m.method !== 'Fetch.requestPaused') return;
        if (m.params.request.method === 'GET' && !held) held = m.params.requestId;
        else t.send('Fetch.continueResponse', { requestId: m.params.requestId });
      });
      await t.send('Fetch.enable', { patterns: [{ urlPattern: '*/api/v2/stations', requestStage: 'Response' }] });
      // "Another window" renames station 3: the feed's stations.changes makes the panel GET the list.
      assert.equal((await h.api('/api/v2/stations/3', 'PATCH', { name: 'Inne okno' })).status, 200);
      for (let i = 0; i < 100 && !held; ++i) await sleep(50);
      assert.ok(held, 'list GET held');
      await h.click('#stations li:nth-child(2) [data-act=edit]');
      await h.fill('station-name', 'Nowy Świat 2');
      await h.click('#station-save');
      await t.waitFor("document.querySelector('#stations li:nth-child(2) .st-name').textContent === 'Nowy Świat 2'", 'edit shown');
      await sleep(800);  // the feed reports this edit while the old GET is still held
      await t.send('Fetch.continueResponse', { requestId: held });
      await t.send('Fetch.disable');
      active = false;
      await sleep(1500);
      assert.deepEqual(await t.evaluate("[...document.querySelectorAll('#stations .st-name')].map((e) => e.textContent)"),
        ['Radio Jazz', 'Nowy Świat 2', 'Inne okno'], 'a stale list answer must not win over a newer change');
      assert.equal((await h.api('/api/v2/stations/3', 'PATCH', { name: EVIL })).status, 200);
      await h.click('#stations li:nth-child(2) [data-act=edit]');
      await h.fill('station-name', 'Nowy Świat HLS');
      await h.click('#station-save');
      await t.waitFor(`document.querySelector('#stations li:nth-child(3) .st-name').textContent === ${JSON.stringify(EVIL)} && document.querySelector('#stations li:nth-child(2) .st-name').textContent === 'Nowy Świat HLS'`, 'names back');
    }
    // Play from the list = explicit choice; GRA only once the device says playing.
    await h.click('#stations li:nth-child(1) [data-act=play]');
    await t.waitFor("document.querySelector('#stations li:nth-child(1) .mark.on')?.textContent === 'GRA'", 'GRA mark');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Gra'", 'header Gra');
    assert.equal(await h.text('#hdr-station'), 'Radio Jazz');
    await shot(t, 'desktop_stations');

    // --- Pilot: NEXT only moves the pending choice -------------------------------------------
    await h.section('pilot');
    const s0 = (await h.api('/api/v2/audio')).body;
    await h.click('#btn-next');
    await t.waitFor("!document.getElementById('selection').hidden", 'selection open');
    assert.equal(await h.text('#sel-name'), 'Nowy Świat HLS');
    assert.match(await h.text('#sel-pos'), /2 z 3/);
    const s1 = (await h.api('/api/v2/audio')).body;
    assert.deepEqual([s1.session, s1.radio.stationId], [s0.session, s0.radio.stationId]);  // sound unchanged
    assert.equal(await h.text('#np-station'), 'Radio Jazz');
    await shot(t, 'desktop_pilot_selection');
    // Back to the playing station and confirm: no new connection (UX-LST-004).
    await h.click('#btn-prev');
    await t.waitFor("document.getElementById('sel-name').textContent === 'Radio Jazz'", 'selection back');
    await h.click('#btn-confirm');
    await t.waitFor("document.getElementById('selection').hidden", 'selection closed');
    await t.waitFor("/już gra/.test(document.getElementById('toast').textContent)", 'same station toast');
    assert.equal((await h.api('/api/v2/audio')).body.session, s0.session);
    // NEXT + confirm switches.
    await h.click('#btn-next');
    await t.waitFor("!document.getElementById('selection').hidden", 'selection open again');
    await h.click('#btn-confirm');
    await t.waitFor("document.getElementById('np-station').textContent === 'Nowy Świat HLS' && document.getElementById('hdr-state').textContent === 'Gra'", 'switched');
    // STOP, then PLAY with the answer held back: no "Gra" before the device confirms (WWW-004).
    await h.click('#btn-play');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped');
    assert.equal(await t.evaluate("document.getElementById('btn-play').dataset.action"), 'play');
    let paused = null;
    t.on((m) => { if (m.method === 'Fetch.requestPaused') paused = m.params.requestId; });
    await t.send('Fetch.enable', { patterns: [{ urlPattern: '*/api/v2/playback', requestStage: 'Request' }] });
    await h.click('#btn-play');
    for (let i = 0; i < 50 && !paused; ++i) await sleep(50);
    assert.ok(paused, 'request intercepted');
    await sleep(600);
    assert.match(await h.text('#pending'), /Wznawiam/);
    assert.equal(await h.text('#hdr-state'), 'Zatrzymane');
    assert.equal(await t.evaluate("document.getElementById('btn-play').disabled"), true);
    await t.send('Fetch.continueRequest', { requestId: paused });
    await t.send('Fetch.disable');
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Gra'", 'playing after confirm');
    await t.waitFor("document.getElementById('pending').textContent === ''", 'pending cleared');

    // --- volume and MUTE ---------------------------------------------------------------------
    await h.fill('volume', 40);
    await t.waitFor("document.getElementById('hdr-volume').textContent === '40 %'", 'volume 40 confirmed');
    assert.equal((await h.api('/api/v2/audio')).body.level.volume, 40);
    await h.click('#btn-mute');
    await t.waitFor("document.getElementById('btn-mute').getAttribute('aria-pressed') === 'true'", 'muted');
    assert.equal(await h.text('#hdr-volume'), 'MUTE');
    await h.fill('volume', 45);  // volume in MUTE keeps MUTE (UX-VOL-002)
    await t.waitFor("document.getElementById('volume-value').textContent === '45 %'", 'volume 45');
    await sleep(400);
    assert.equal((await h.api('/api/v2/audio')).body.level.muted, true);
    await h.click('#hdr-mute');
    await t.waitFor("document.getElementById('btn-mute').getAttribute('aria-pressed') === 'false'", 'unmuted');

    // --- Audio settings: field error, PATCH, LINE ---------------------------------------------
    await h.section('audio');
    await t.waitFor("!document.getElementById('settings-form').hidden", 'settings form');
    await h.fill('set-maxVolume', 0);
    await h.click('#settings-save');
    await t.waitFor("!document.getElementById('err-maxVolume').hidden", 'local field error');
    assert.equal((await h.api('/api/v2/settings')).body.settings.maxVolume, 75);
    await h.fill('set-maxVolume', 60);
    await h.check('outputMode', 'line');
    assert.equal(await h.text('#label-maxVolume'), 'Poziom LINE');
    await h.click('#settings-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'saved');
    const st = (await h.api('/api/v2/settings')).body.settings;
    assert.deepEqual([st.maxVolume, st.outputMode], [60, 'line']);
    await shot(t, 'desktop_audio_line');
    await h.section('pilot');
    await t.waitFor("!document.getElementById('level-line').hidden", 'LINE box');
    assert.equal(await h.visible('#volume'), false);
    assert.equal(await h.visible('#btn-mute'), false);
    assert.equal(await h.visible('#hdr-mute'), false);
    assert.match(await h.text('#line-level'), /Poziom LINE: 60 %/);
    assert.equal(await h.visible('#hdr-line'), true);
    const blocked = await h.api('/api/v2/playback', 'POST', { action: 'volume', volume: 10 });
    assert.deepEqual([blocked.status, blocked.body.error.code], [409, 'unsupported_in_output_mode']);
    await shot(t, 'desktop_pilot_line');
    await h.section('audio');
    await h.check('outputMode', 'local');
    await h.fill('set-maxVolume', 75);
    await h.click('#settings-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'saved local');
    await h.section('pilot');
    await t.waitFor("!document.getElementById('level-local').hidden", 'local level back');

    // --- second tab: same cookie, both follow the device over the WebSocket -------------------
    const t2 = await b.newTab(`${BASE}/`);
    const h2 = helpers(t2);
    await t2.waitFor("document.body.dataset.view === 'panel' && document.body.dataset.link === 'live'", 'tab 2 live');
    await h2.fill('volume', 30);
    await t.waitFor("document.getElementById('volume-value').textContent === '30 %' && document.getElementById('volume').value === '30'", 'tab 1 follows volume');
    await h.section('stations');
    await h2.section('stations');
    await addStation(t2, h2, 'Z drugiej karty', 'http://second.example/s');
    await t.waitFor("[...document.querySelectorAll('#stations .st-name')].some((e) => e.textContent === 'Z drugiej karty')", 'tab 1 list follows');
    assert.equal(await t.evaluate("document.querySelectorAll('#stations li').length"), 4);  // no duplicates
    // Settings conflict: tab 1 edits maxVolume (unsaved), tab 2 saves another value.
    await h.section('audio');
    await h2.section('audio');
    await h.fill('set-maxVolume', 70);
    await h2.fill('set-maxVolume', 50);
    await h2.click('#settings-save');
    await t2.waitFor("/Zapisano/.test(document.getElementById('settings-msg').textContent)", 'tab 2 saved');
    await t.waitFor("!document.getElementById('settings-notice').hidden", 'tab 1 notice');
    assert.equal(await t.evaluate("document.getElementById('set-maxVolume').value"), '70');  // not silently replaced
    await h.click('#settings-save');  // first press: conflict named, nothing sent
    await t.waitFor("/nadpisać/.test(document.getElementById('settings-notice').textContent)", 'conflict');
    assert.equal((await h.api('/api/v2/settings')).body.settings.maxVolume, 50);
    await h.click('#settings-reload');
    assert.equal(await t.evaluate("document.getElementById('set-maxVolume').value"), '50');

    // --- M5c: Wyświetlacz (PATCH only the display keys, field errors, WS, MENU/other-tab conflict) --
    await h.section('display');
    await h2.section('display');
    await t.waitFor("!document.getElementById('display-form').hidden", 'display form');
    await t.waitFor("!/Czekam/.test(document.getElementById('display-support').textContent)", 'panel support text');
    assert.match(await h.text('#display-support'), /ST7796S 480×320/);
    assert.equal(await t.evaluate("document.getElementById('display-spectrum').disabled"), true);
    assert.match(await h.text('#display-soon'), /wkrótce/);
    assert.equal(await t.evaluate("document.getElementById('set-brightness').value"), '100');
    assert.equal(await t.evaluate("document.getElementById('set-scrollPauseDs').value"), '1,5');
    const before = (await h.api('/api/v2/settings')).body;
    await h.fill('set-brightness', 3);
    await h.fill('set-scrollPauseDs', EVIL);  // hostile text in the only free-text field: shown as nothing but an error
    await h.click('#display-save');
    await t.waitFor("!document.getElementById('err-brightness').hidden && !document.getElementById('err-scrollPauseDs').hidden", 'display field errors');
    assert.equal(await t.evaluate("document.getElementById('set-brightness').getAttribute('aria-invalid')"), 'true');
    assert.equal(await t.evaluate("document.querySelector('#sec-display img')"), null);
    assert.equal((await h.api('/api/v2/settings')).body.revision, before.revision);  // nothing sent
    await h.fill('set-brightness', 40);
    await h.fill('set-scrollPauseDs', '0,5');
    await h.click('#display-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('display-msg').textContent)", 'display saved');
    assert.equal(await t.evaluate("document.getElementById('set-brightness').hasAttribute('aria-invalid')"), false);
    const ds = (await h.api('/api/v2/settings')).body.settings;
    assert.deepEqual([ds.brightness, ds.scrollPauseDs, ds.scrollSpeed, ds.returnTimeoutS, ds.maxVolume],
      [40, 5, before.settings.scrollSpeed, before.settings.returnTimeoutS, before.settings.maxVolume]);
    await t2.waitFor("document.getElementById('set-brightness').value === '40' && document.getElementById('set-scrollPauseDs').value === '0,5'", 'tab 2 follows display');
    // unsaved edit in tab 1; the same key changed elsewhere (as the local MENU does) -> announced, never replaced
    await h.fill('set-brightness', 60);
    const menu = await h2.api('/api/v2/settings', 'PATCH', { brightness: 25 });
    assert.equal(menu.status, 200);
    await t.waitFor("!document.getElementById('display-notice').hidden", 'display notice');
    assert.equal(await t.evaluate("document.getElementById('set-brightness').value"), '60');
    await h.click('#display-save');  // first press: conflict named, nothing sent
    await t.waitFor("/nadpisać/.test(document.getElementById('display-notice').textContent)", 'display conflict');
    assert.equal((await h.api('/api/v2/settings')).body.settings.brightness, 25);
    await h.click('#display-save');  // explicit overwrite of the one key
    await t.waitFor("/Zapisano/.test(document.getElementById('display-msg').textContent)", 'display overwrite');
    assert.equal((await h.api('/api/v2/settings')).body.settings.brightness, 60);
    // a stale revision (saved in between, no WS update yet) answers 409, shown, nothing changed
    const stale = await h.api('/api/v2/settings', 'PATCH', { brightness: 70, revision: before.revision });
    assert.deepEqual([stale.status, stale.body.error.code], [409, 'conflict']);
    // the audio form did not pick up a display key as a change
    await h.section('audio');
    assert.equal(await t.evaluate("document.getElementById('settings-save').disabled"), true);
    await shot(t, 'desktop_audio');
    await h.section('display');
    await shot(t, 'desktop_display');
    await h.fill('set-brightness', 100);
    await h.fill('set-scrollPauseDs', '1,5');
    await h.click('#display-save');
    await t.waitFor("/Zapisano/.test(document.getElementById('display-msg').textContent)", 'display restored');

    // --- M5c: Sprzęt -> input mode (one key PUT, after a restart, conflict with another tab) -------
    await h.section('hardware');
    await h2.section('hardware');
    await t.waitFor("!document.getElementById('input-form').hidden && document.querySelectorAll('input[name=input]').length === 3", 'input form');
    assert.match(await h.text('#hint-input'), /POWER działa zawsze/);
    assert.equal(await t.evaluate("document.querySelector('input[name=input]:checked').value"), 'ec11');
    assert.equal(await t.evaluate("document.getElementById('input-save').disabled"), true);
    await h.check('input', 'buttons3');
    await h.click('#input-save');
    await t.waitFor("/ponownym uruchomieniu/.test(document.getElementById('input-msg').textContent)", 'input saved');
    let hw = (await h.api('/api/v2/config')).body;
    assert.deepEqual([hw.stored.input, hw.restartRequired], ['buttons3', true]);
    assert.match(await h.text('#input-state'), /Po ponownym uruchomieniu: Buttons3/);
    await t2.waitFor("document.querySelector('input[name=input]:checked')?.value === 'buttons3'", 'tab 2 follows input');
    await h.check('input', 'input_none');  // unsaved in tab 1
    const other = await h2.api('/api/v2/config/hardware', 'PUT', { input: 'ec11' });
    assert.equal(other.status, 200);
    await t.waitFor("!document.getElementById('input-notice').hidden", 'input notice');
    assert.equal(await t.evaluate("document.querySelector('input[name=input]:checked').value"), 'input_none');
    await h.click('#input-save');  // first press: conflict named, nothing sent
    await t.waitFor("/nadpisać/.test(document.getElementById('input-notice').textContent)", 'input conflict');
    assert.equal((await h.api('/api/v2/config')).body.stored.input, 'ec11');
    await h.click('#input-reload');
    assert.equal(await t.evaluate("document.querySelector('input[name=input]:checked').value"), 'ec11');
    const bad = await h.api('/api/v2/config/hardware', 'PUT', { input: EVIL });
    assert.equal(bad.status, 400);
    hw = (await h.api('/api/v2/config')).body;
    assert.equal(hw.stored.input, 'ec11');
    await shot(t, 'desktop_hardware_input');

    // --- a11y of the new forms: every control has a name, errors are alerts, groups are labelled ---
    const unnamed = await t.evaluate(`(() => {
      const name = (e) => (e.getAttribute('aria-label') || (e.getAttribute('aria-labelledby') || '').split(' ')
        .map((id) => document.getElementById(id)?.textContent ?? '').join(' ') || e.closest('label')?.textContent ||
        e.textContent || '').trim();
      const sel = '#display-form input, #display-form button, #display-panels input, #display-soon input, #input-form input, #input-form button';
      return [...document.querySelectorAll(sel)].filter((e) => !name(e)).map((e) => e.id || e.name);
    })()`);
    assert.deepEqual(unnamed, []);
    assert.equal(await t.evaluate("[...document.querySelectorAll('#display-form .field-error, #input-form .field-error')].every((e) => e.getAttribute('role') === 'alert')"), true);
    assert.equal(await t.evaluate("['set-input'].every((id) => document.getElementById(id).getAttribute('role') === 'radiogroup' && !!document.getElementById(document.getElementById(id).getAttribute('aria-labelledby')))"), true);
    await t2.close();

    // --- delete: 409 while playing, row stays; after STOP it goes -----------------------------
    await h.section('stations');
    const playingRow = "#stations li.is-playing";
    await t.waitFor(`!!document.querySelector('${playingRow}')`, 'playing row');
    const playingId = await t.evaluate(`document.querySelector('${playingRow}').dataset.station`);
    await h.click(`${playingRow} [data-act=delete]`);
    await h.click(`[data-station="${playingId}"] [data-act=confirm-delete]`);
    await t.waitFor(`/najpierw ją zatrzymaj/.test(document.querySelector('[data-station="${playingId}"]').textContent)`, '409 shown');
    assert.equal(await t.evaluate("document.querySelectorAll('#stations li').length"), 4);
    await h.section('pilot');
    await h.click('#btn-play');  // STOP
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped again');
    await h.section('stations');
    await h.click(`[data-station="${playingId}"] [data-act=delete]`);
    await h.click(`[data-station="${playingId}"] [data-act=confirm-delete]`);
    await t.waitFor("document.querySelectorAll('#stations li').length === 3", 'deleted');

    // --- keyboard: Tab reaches the navigation, Enter activates, focus is visible --------------
    await t.evaluate("document.querySelector('#nav button[data-section=hardware]').focus(), true");
    await h.key('Tab', 9);
    const focus = await t.evaluate(`(() => { const e = document.activeElement; const cs = getComputedStyle(e);
      return [e.dataset.section, e.matches(':focus-visible'), cs.outlineStyle]; })()`);
    assert.deepEqual(focus, ['system', true, 'solid']);
    await h.key('Enter', 13, '\r');
    await t.waitFor("document.body.dataset.section === 'system'", 'Enter on nav');
    assert.equal(await t.evaluate("document.querySelector('#nav button[data-section=system]').getAttribute('aria-current')"), 'page');
    await t.waitFor("document.getElementById('system-info').textContent.includes('Firmware')", 'system info');
    assert.match(await h.text('#system-info'), /Firmware\d+\.\d+\.\d+/);
    await shot(t, 'desktop_system');
    await h.section('hardware');
    await t.waitFor("document.querySelectorAll('#catalog [data-category]').length > 0", 'catalog');
    await shot(t, 'desktop_hardware');
    for (const sec of ['pilot', 'stations', 'audio', 'display', 'hardware', 'system']) {
      await h.section(sec);
      assert.equal(await h.noHScroll(), true, `desktop ${sec}`);
    }

    // --- phone ---------------------------------------------------------------------------------
    await t.viewport(390, 844, true);
    for (const sec of ['pilot', 'stations', 'audio', 'display', 'hardware', 'system']) {
      await h.section(sec);
      await sleep(150);
      assert.equal(await h.noHScroll(), true, `phone ${sec}`);
      if (['pilot', 'stations', 'audio', 'display', 'hardware'].includes(sec)) await shot(t, `phone_${sec}`);
    }
    const navPos = await t.evaluate("getComputedStyle(document.getElementById('nav')).position");
    assert.equal(navPos, 'fixed');  // bottom navigation
    const tapSizes = await t.evaluate("[...document.querySelectorAll('#nav button')].map((b) => b.getBoundingClientRect().height)");
    assert.ok(tapSizes.every((x) => x >= 44), JSON.stringify(tapSizes));
    await t.viewport(1280, 900, false);

    // --- logout: no traces ----------------------------------------------------------------------
    await h.click('#logout');
    await t.waitFor("document.body.dataset.view === 'login' && document.getElementById('admin').dataset.mode === 'login'", 'login after logout');
    assert.match(await h.text('#admin-message'), /Wylogowano/);
    const leaks = await t.evaluate(`JSON.stringify([location.href, localStorage.length, sessionStorage.length,
      document.documentElement.outerHTML.includes(${JSON.stringify(PASSWORD)}),
      document.documentElement.outerHTML.includes('jazz.example'), document.cookie])`);
    assert.equal(leaks, JSON.stringify([`${BASE}/`, 0, 0, false, false, '']));
    await h.fill('login-password', 'definitely-not-the-password');
    await h.click('#login-form button[type=submit]');
    await t.waitFor("/Nieprawidłowe dane logowania/.test(document.getElementById('admin-message').textContent)", 'bad login');
    await shot(t, 'desktop_login');
    assert.deepEqual(b.problems(), []);
  } finally {
    await b.close();
  }
});

// --- own server: session end, offline, device back ---------------------------------------------

function freePort() {
  return new Promise((resolve) => {
    const s = createServer();
    s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => resolve(port)); });
  });
}

async function startServer(data, port, extra = []) {
  const p = spawn(SERVER, [data, '--port', String(port), ...extra], { stdio: ['ignore', 'pipe', 'ignore'] });
  await new Promise((resolve, reject) => {
    const t0 = setTimeout(() => reject(new Error('server did not start')), 10000);
    p.stdout.on('data', (d) => { if (/LISTENING/.test(d)) { clearTimeout(t0); resolve(); } });
  });
  return p;
}

test('panel: absolute session end, offline with stale state, device back -> login', { timeout: 120000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'voxone-panel-'));
  const port = await freePort();
  const base = `http://127.0.0.1:${port}`;
  // Idle 4 s, absolute 12 s, server ping every 1 s: only the browser's pongs keep the session.
  const args = ['--idle-ms', '4000', '--max-age-ms', '12000', '--ws-ping-ms', '1000'];
  let srv = await startServer(data, port, args);
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = helpers(t);
  try {
    await setupAccount(t, h, base, data);
    const t0 = Date.now();
    // No REST after the start: kept past the 4 s idle by the stream (pongs), never past 12 s.
    await t.waitFor("document.body.dataset.view === 'login'", 'back to login', 20000);
    assert.ok(Date.now() - t0 > 8000, `ended after ${Date.now() - t0} ms`);
    assert.match(await h.text('#admin-message'), /Sesja wygasła/);
    assert.equal(await t.evaluate("document.getElementById('sec-stations').childElementCount"), 0);
    await h.fill('login-password', PASSWORD);
    await h.click('#login-form button[type=submit]');
    await t.waitFor("document.body.dataset.view === 'panel'", 'panel again');
    await h.live();
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'state known');
    // The device disappears: offline/reconnecting, last state kept and marked stale.
    srv.kill('SIGKILL');
    await t.waitFor("['offline', 'reconnecting'].includes(document.body.dataset.link)", 'link lost', 60000);
    await t.waitFor("!document.getElementById('stale').hidden", 'stale notice');
    assert.equal(await h.text('#hdr-state'), 'Zatrzymane');
    assert.equal(await t.evaluate("document.getElementById('app').classList.contains('is-stale')"), true);
    await shot(t, 'desktop_offline');
    // It comes back (restart: sessions are RAM only) -> the panel returns to the login screen.
    srv = await startServer(data, port, args);
    await t.waitFor("document.body.dataset.view === 'login'", 'login after device restart', 30000);
    assert.match(await h.text('#admin-message'), /Sesja/);
    assert.deepEqual(b.problems().filter((p) => !/ERR_CONNECTION_REFUSED|WebSocket connection|Failed to load resource/.test(p)), []);
  } finally {
    await b.close();
    srv.kill('SIGKILL');
    rmSync(data, { recursive: true, force: true });
  }
});
