// HIL client (M4d, VOX-GEN2-16): the station search in the WWW panel, real Chromium over Wi-Fi
// against L0 and the real Radio Browser (through the device, verified TLS). Run by the M4d HIL
// orchestrator (node, not node --test: the password arrives as one JSON line {"password"} on stdin
// and stays in this process; nothing here prints it). Results are public directory data, but this
// client writes no URL anywhere: steps.json holds names' lengths, counts and states only.
// Flow: login, Stacje -> Wyszukaj (keyboard), Enter, loading state, results (text only, host of
// the URL only), desktop screenshot; "Odtwórz" a result that plays (up to 4 tries): GRA on the
// row, header + pilot badge "Z wyszukiwania — niezapisana", nothing saved; STOP, PLAY resumes it;
// "Dodaj" -> "Zapisana" + "Moje stacje" with GRA; phone layout without horizontal scroll
// (results, Moje stacje, pilot) with screenshots; STOP; logout leaves no results in the page.
// Env: VOXONE_API_BASE (http://<L0>), VOXONE_CHROMIUM, VOXONE_TEST_ARTIFACTS, VOXONE_L0_VERSION,
// VOXONE_L0_QUERY (default "jazz").
import assert from 'node:assert/strict';
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';

import { launch, panelHelpers, sleep } from '../web/cdp.mjs';

const BASE = process.env.VOXONE_API_BASE;
const CHROMIUM = process.env.VOXONE_CHROMIUM;
const ARTIFACTS = process.env.VOXONE_TEST_ARTIFACTS;
const VERSION = process.env.VOXONE_L0_VERSION;
const QUERY = process.env.VOXONE_L0_QUERY ?? 'jazz';
if (!BASE || !CHROMIUM || !ARTIFACTS || !VERSION) throw new Error('run by the M4d HIL orchestrator');
const PLAY_MS = 30000;
const status = "document.getElementById('search-status').textContent";

async function password() {
  let text = '';
  for await (const chunk of process.stdin) text += chunk;
  return JSON.parse(text).password;
}

const shot = (t, name) => t.screenshot(join(ARTIFACTS, `l0_search_${name}.png`));

async function main() {
  const pw = await password();
  const b = await launch(CHROMIUM, { width: 1280, height: 900 });
  const t = b.tab;
  const h = panelHelpers(t);
  const steps = [];
  const info = { query: QUERY };
  const step = (name) => { steps.push([name, Date.now()]); };
  let ok = false;
  try {
    await t.navigate(`${BASE}/`);
    await t.waitFor("document.body.dataset.ready === 'true'", 'page ready', 20000);
    await t.waitFor("document.getElementById('admin').dataset.mode === 'login'", 'login mode');
    await h.fill('login-password', pw);
    await h.click('#login-form button[type=submit]');
    await t.waitFor("document.body.dataset.view === 'panel'", 'panel', 20000);
    await h.live(20000);
    assert.match(await h.text('#foot'), new RegExp(`firmware ${VERSION.replace(/\./g, '\\.')}`));
    const saved0 = (await h.api('/api/v2/stations')).body.count;
    step('login');

    await h.section('stations');
    assert.equal(await h.text('#h-stations'), 'Stacje');
    await t.evaluate("document.getElementById('tab-mine').focus()");
    await h.key('ArrowRight', 39);
    await t.waitFor("document.getElementById('tab-search').getAttribute('aria-selected') === 'true'", 'search tab');
    assert.equal(await h.visible('#panel-search'), true);
    await h.fill('search-q', QUERY);
    await t.evaluate("document.getElementById('search-q').focus()");
    await h.key('Enter', 13, '\r');
    await t.waitFor(`${status}.startsWith('Szukam')`, 'loading', 5000);
    const t0 = Date.now();
    await t.waitFor(`${status}.startsWith('Wyniki') || document.getElementById('search-status').className.includes('error-text')`, 'search end', 30000);
    info.searchMs = Date.now() - t0;
    info.status = await t.evaluate(status);
    const n = await t.evaluate("document.querySelectorAll('#search-results li').length");
    info.results = n;
    assert.ok(n >= 1 && n <= 20, `results ${n}: ${info.status}`);
    assert.equal(await t.evaluate("document.querySelectorAll('#search-results img').length"), 0);
    // Only the host of a URL is shown: no "/" in any .st-url.
    assert.equal(await t.evaluate("[...document.querySelectorAll('#search-results .st-url')].every((e) => !e.textContent.includes('/'))"), true);
    assert.equal(await h.noHScroll(), true, 'desktop results');
    step('search');
    await shot(t, 'desktop_results');

    // Odtwórz: the first rows that are not HLS and not saved, until one plays.
    const rows = JSON.parse(await t.evaluate(`JSON.stringify([...document.querySelectorAll('#search-results li')].map((li, i) => ({
      i: i + 1, hls: /HLS/.test(li.querySelector('.st-marks')?.textContent ?? ''), saved: /ZAPISANA/.test(li.textContent),
      name: li.querySelector('.st-name').textContent })))`));
    let row = null;
    info.tries = [];
    for (const r of rows.filter((x) => !x.hls && !x.saved).slice(0, 4)) {
      await h.click(`#search-results li:nth-child(${r.i}) [data-act=play]`);
      const tt = Date.now();
      try {
        await t.waitFor(`document.querySelector('#search-results li:nth-child(${r.i}) .mark.on')?.textContent === 'GRA'`, 'GRA on result', PLAY_MS);
        info.tries.push({ row: r.i, ms: Date.now() - tt, ok: true });
        row = r;
        break;
      } catch {
        info.tries.push({ row: r.i, ms: Date.now() - tt, ok: false });
      }
    }
    assert.ok(row, 'no result played');
    info.nameBytes = Buffer.byteLength(row.name);
    assert.equal(await h.text('#hdr-station'), row.name);
    assert.equal(await h.text('#hdr-state'), 'Gra');
    const a1 = (await h.api('/api/v2/audio')).body;
    assert.deepEqual([a1.radio.stationId, a1.radio.temporary, a1.radio.stationName], [null, true, row.name]);
    assert.equal((await h.api('/api/v2/stations')).body.count, saved0);
    step('listen');
    await shot(t, 'desktop_result_playing');
    await h.section('pilot');
    await t.waitFor("[...document.querySelectorAll('#np-meta .tag')].some((e) => e.textContent === 'Z wyszukiwania — niezapisana')", 'pilot badge');
    await shot(t, 'desktop_pilot_temporary');
    await h.click('#btn-play');  // STOP
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped', 15000);
    await sleep(3000);
    assert.equal(await h.text('#hdr-state'), 'Zatrzymane');
    await h.click('#btn-play');  // PLAY: the result again
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Gra'", 'resumed', PLAY_MS);
    assert.equal(await h.text('#hdr-station'), row.name);
    const a1b = (await h.api('/api/v2/audio')).body;
    assert.equal(a1b.radio.temporary, true);
    step('stop_play');

    await h.section('stations');
    assert.equal(await h.visible('#panel-search'), true, 'tab kept');
    await h.click(`#search-results li:nth-child(${row.i}) [data-act=add]`);
    await t.waitFor(`document.querySelector('#search-results li:nth-child(${row.i}) [data-act=add]').textContent === 'Zapisana'`, 'saved', 15000);
    await h.click('#tab-mine');
    await t.waitFor(`document.querySelectorAll('#stations li').length === ${saved0 + 1}`, 'in Moje stacje');
    await t.waitFor("document.querySelector('#stations li.is-playing .mark.on')?.textContent === 'GRA'", 'GRA in Moje stacje');
    assert.equal(await t.evaluate("document.querySelector('#stations li.is-playing .st-name').textContent"), row.name);
    const a2 = (await h.api('/api/v2/audio')).body;
    assert.equal(a2.radio.temporary, false);
    assert.equal(a2.session, a1b.session, 'Dodaj must not restart the stream');
    step('add');
    await shot(t, 'desktop_mine_added');

    await t.viewport(390, 844, true);
    await h.click('#tab-search');
    await sleep(250);
    assert.equal(await h.noHScroll(), true, 'phone results');
    await shot(t, 'phone_results');
    await h.click('#tab-mine');
    await sleep(250);
    assert.equal(await h.noHScroll(), true, 'phone mine');
    await shot(t, 'phone_mine');
    await h.section('pilot');
    await sleep(250);
    assert.equal(await h.noHScroll(), true, 'phone pilot');
    await shot(t, 'phone_pilot');
    await t.viewport(1280, 900, false);
    step('phone');

    await h.click('#btn-play');  // STOP
    await t.waitFor("document.getElementById('hdr-state').textContent === 'Zatrzymane'", 'stopped at the end', 15000);
    const hosts = JSON.parse(await t.evaluate("JSON.stringify([...document.querySelectorAll('#search-results .st-url')].map((e) => e.textContent))"));
    await h.click('#logout');
    await t.waitFor("document.body.dataset.view === 'login'", 'logout');
    const html = await t.evaluate('document.documentElement.outerHTML');
    assert.equal(html.includes(pw), false);
    assert.equal(hosts.some((x) => x && html.includes(x)), false, 'result host left in the page');
    assert.deepEqual(await t.evaluate('[localStorage.length, sessionStorage.length, document.cookie]'), [0, 0, '']);
    info.problems = b.problems();
    assert.deepEqual(info.problems, []);
    step('logout');
    ok = true;
  } finally {
    writeFileSync(join(ARTIFACTS, 'search_steps.json'), `${JSON.stringify({ ok, steps, info })}\n`);
    await b.close();
  }
}

main().then(() => { console.log('L0_SEARCH_CHROMIUM pass'); }, (e) => {
  console.log(`L0_SEARCH_CHROMIUM fail: ${String(e && e.message).slice(0, 300)}`);
  process.exitCode = 1;
});
