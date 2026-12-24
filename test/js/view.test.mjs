// Node test: view logic of the "Sprzęt" page against the real API of the host server
// (VOXONE_API_BASE, set by scripts/gen2_tests.py) plus malformed documents.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { buildModel, stateLines, validateCatalog, validateConfig, validateSystem } from '../../web/view.mjs';

const BASE = process.env.VOXONE_API_BASE;
if (!BASE) throw new Error('VOXONE_API_BASE not set: run through scripts/gen2_tests.py');

async function get(path) {
  const r = await fetch(BASE + path);
  assert.equal(r.status, 200, path);
  return r.json();
}

const [catalog, config, system] = await Promise.all(
  ['/api/v2/catalog', '/api/v2/config', '/api/v2/system'].map(get));

test('real API documents validate', () => {
  assert.deepEqual(validateCatalog(catalog), []);
  assert.deepEqual(validateConfig(config), []);
  assert.deepEqual(validateSystem(system), []);
});

test('model follows API categories and items, nothing added', () => {
  const model = buildModel(catalog, config);
  assert.deepEqual(model.map((s) => s.id), catalog.categories.map((c) => c.id));
  const ids = model.flatMap((s) => s.items.map((i) => i.id));
  assert.deepEqual(ids.sort(), catalog.items.map((i) => i.id).sort());
});

test('planned items are informational with their reason; effective choices are marked', () => {
  const items = buildModel(catalog, config).flatMap((s) => s.items);
  const byId = Object.fromEntries(items.map((i) => [i.id, i]));
  for (const it of items.filter((i) => i.maturity === 'planned')) {
    assert.equal(it.available, false);
    assert.equal(it.maturityLabel, 'Planowane');
    assert.ok(it.reason.length > 0);
    assert.ok(!it.marks.includes('w użyciu'));
  }
  assert.deepEqual(byId.st7796s_480x320.marks, ['w użyciu', 'domyślne']);
  assert.deepEqual(byId.pcm5102a.marks, ['w użyciu', 'domyślne']);
  assert.deepEqual(byId.audio_none.marks, []);
  assert.deepEqual(byId.ec11.marks, ['docelowo domyślne']);
});

test('state lines', () => {
  const lines = Object.fromEntries(stateLines(config, system));
  assert.equal(lines['Płyta'], 'voxone-bench');
  assert.equal(lines['Restart wymagany'], 'nie');
});

test('malformed documents are rejected', () => {
  assert.notDeepEqual(validateCatalog(null), []);
  assert.notDeepEqual(validateCatalog({ api: 'voxone.v1' }), []);
  const dup = structuredClone(catalog);
  dup.items.push(structuredClone(dup.items[0]));
  assert.ok(validateCatalog(dup).some((e) => e.includes('powtórzone')));
  const lying = structuredClone(catalog);
  const planned = lying.items.find((i) => i.maturity === 'planned');
  planned.available = true;
  planned.unavailable = null;
  assert.ok(validateCatalog(lying).some((e) => e.includes('planowane')));
  const badCap = structuredClone(catalog);
  badCap.capabilities.push('not_in_catalog');
  assert.ok(validateCatalog(badCap).some((e) => e.includes('capabilities')));
  assert.notDeepEqual(validateConfig({ ...config, writable: 'yes' }), []);
  assert.notDeepEqual(validateConfig({ ...config, writableKeys: ['display'] }), []);
  assert.notDeepEqual(validateConfig({ ...config, effective: { display: 1 } }), []);
  assert.notDeepEqual(validateSystem({}), []);
});

// app.mjs rendered into a minimal fake DOM with hostile strings from the "device": the strings
// must end up as text, no element may be created from them, and markup setters must not be used.
test('API text is rendered as text, never as markup', async () => {
  const created = [];
  class FakeElement {
    constructor(tag) { this.tag = tag; this.children = []; this.dataset = {}; this.hidden = true; this.text = ''; created.push(tag); }
    set textContent(v) { this.text = String(v); }
    get textContent() { return this.text + this.children.map((c) => c.textContent).join(''); }
    set innerHTML(_) { throw new Error('innerHTML used'); }
    set outerHTML(_) { throw new Error('outerHTML used'); }
    insertAdjacentHTML() { throw new Error('insertAdjacentHTML used'); }
    append(...c) { this.children.push(...c); }
    replaceChildren(...c) { this.children = c; }
    addEventListener() {}
    setAttribute(k, v) { this[k] = String(v); }
  }
  const byId = Object.fromEntries(['system', 'state', 'error', 'catalog', 'admin'].map((id) => [id, new FakeElement('div')]));
  const evil = '<img src=x onerror=alert(1)>';
  const hostile = structuredClone(catalog);
  hostile.items[0].name = evil;
  hostile.categories[0].name = evil;
  const session = await get('/api/v2/auth/session');
  const docs = { '/api/v2/catalog': hostile, '/api/v2/config': config, '/api/v2/system': { ...system, chip: evil },
    '/api/v2/auth/session': session };
  const body = { dataset: {} };
  globalThis.document = {
    body,
    createElement: (tag) => new FakeElement(tag),
    getElementById: (id) => byId[id],
    write: () => { throw new Error('document.write used'); },
  };
  const realFetch = globalThis.fetch;
  globalThis.fetch = async (path) => ({ ok: true, status: 200, json: async () => structuredClone(docs[path]) });
  await import('../../web/app.mjs');
  for (let i = 0; i < 50 && body.dataset.ready !== 'true'; ++i) await new Promise((r) => setTimeout(r, 10));
  assert.equal(body.dataset.ready, 'true', byId.error.textContent);
  assert.ok(byId.catalog.textContent.includes(evil));
  assert.ok(byId.system.textContent.includes(evil));
  assert.ok(!created.includes('img'));
  assert.equal(byId.admin.dataset.mode, 'setup');  // fresh host server: no account yet
  delete globalThis.document;
  globalThis.fetch = realFetch;
});
