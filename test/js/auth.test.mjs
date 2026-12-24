// Node test (M2c): administrator panel logic (web/auth.mjs) against the real session document of
// the host server (VOXONE_API_BASE) plus edge cases. No request here changes server state.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import {
  audioChoices, errorText, panelMode, passwordProblem, restartText, validateSession,
} from '../../web/auth.mjs';

const BASE = process.env.VOXONE_API_BASE;
if (!BASE) throw new Error('VOXONE_API_BASE not set: run through scripts/gen2_tests.py');

async function get(path) {
  const r = await fetch(BASE + path);
  assert.equal(r.status, 200, path);
  assert.equal(r.headers.get('cache-control'), 'no-store');
  return r.json();
}

const [session, catalog, config] = await Promise.all(
  ['/api/v2/auth/session', '/api/v2/catalog', '/api/v2/config'].map(get));

test('real session document validates and asks for the local setup', () => {
  assert.deepEqual(validateSession(session), []);
  assert.equal(session.account, 'setup_required');
  assert.equal(session.csrfToken, null);
  assert.equal(panelMode(session), 'setup');
  assert.equal(panelMode({ ...session, setup: { available: false, validS: 0 } }), 'setup_expired');
  assert.equal(panelMode({ ...session, account: 'ready' }), 'login');
  assert.equal(panelMode({ ...session, account: 'ready', authenticated: true }), 'admin');
  assert.equal(panelMode({ ...session, account: 'corrupt' }), 'corrupt');
  assert.equal(panelMode({ ...session, account: 'storage_unavailable' }), 'unavailable');
});

test('malformed session documents are rejected', () => {
  assert.notDeepEqual(validateSession(null), []);
  assert.notDeepEqual(validateSession({ ...session, account: 'admin' }), []);
  assert.notDeepEqual(validateSession({ ...session, authenticated: true }), []);  // no token
  assert.notDeepEqual(validateSession({ ...session, csrfToken: 'x' }), []);
  assert.deepEqual(validateSession({ ...session, account: 'ready', authenticated: true, csrfToken: 'a'.repeat(64) }), []);
});

test('password pre-check follows the device policy (characters, not bytes)', () => {
  assert.match(passwordProblem('123456789'), /10/);
  assert.equal(passwordProblem('1234567890'), null);
  assert.equal(passwordProblem('ąąąąąąąąąą'), null);  // 10 characters, 20 bytes
  assert.match(passwordProblem('ą'.repeat(65)), /128/);  // 130 bytes
  assert.match(passwordProblem('abcdefghij\n'), /sterujących/);
  assert.match(passwordProblem(undefined), /Podaj/);
});

test('error texts are uniform and never echo input', () => {
  assert.equal(errorText(401, { error: { code: 'invalid_credentials' } }), 'Nieprawidłowe dane logowania.');
  assert.match(errorText(429, { error: { code: 'rate_limited' } }, 30), /30 s/);
  assert.match(errorText(500, null), /HTTP 500/);
  assert.match(errorText(400, { error: { code: '<img src=x>' } }), /HTTP 400/);
});

test('audio choices: available outputs of the catalog, current selection marked', () => {
  const choices = audioChoices(catalog, config);
  assert.deepEqual(choices.map((c) => c.id).sort(), ['audio_none', 'pcm5102a']);
  assert.deepEqual(choices.filter((c) => c.selected).map((c) => c.id), ['pcm5102a']);
  const stored = structuredClone(config);
  stored.stored.audio_out = 'audio_none';
  assert.deepEqual(audioChoices(catalog, stored).filter((c) => c.selected).map((c) => c.id), ['audio_none']);
  assert.match(restartText({ changed: true, restartRequired: true }), /ponownym uruchomieniu/);
  assert.equal(restartText({ changed: false, restartRequired: false }), 'Bez zmian.');
});
