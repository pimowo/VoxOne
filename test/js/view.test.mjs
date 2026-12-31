// Node test: view logic of the "Sprzęt" section against the real API of the host server
// (VOXONE_API_BASE, set by scripts/gen2_tests.py) plus malformed documents.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { buildModel, validateCatalog, validateConfig, validateSystem } from '../../web/view.mjs';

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
  assert.deepEqual(byId.ec11.marks, ['w użyciu', 'domyślne']);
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
