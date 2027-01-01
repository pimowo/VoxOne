// Node test (VOX-GEN2-24, M4e): form rules and texts of the configuration portal (web/portal/)
// and of the panel's "Sieć" section (web/network.mjs), kept in line with the device's
// validateTypedCredentials (firmware/net/wifi_config.cpp), plus static checks of the sources:
// no innerHTML, no storage API, no password in a URL, no external resource.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

import * as portal from '../../web/portal/portal.mjs';
import { changeErrorText, networkProblem, securityText } from '../../web/network.mjs';

const read = (p) => readFileSync(new URL(`../../${p}`, import.meta.url), 'utf8');

test('portal SSID rules: 1..32 UTF-8 bytes, no control characters', () => {
  assert.equal(portal.validateSsid('VoxLab'), null);
  assert.equal(portal.validateSsid('a'.repeat(32)), null);
  assert.equal(portal.validateSsid('ż'.repeat(16)), null);  // 32 bytes
  assert.notEqual(portal.validateSsid('ż'.repeat(17)), null);  // 34 bytes, 17 characters
  assert.notEqual(portal.validateSsid(''), null);
  assert.notEqual(portal.validateSsid('a\u0007b'), null);
  assert.notEqual(portal.validateSsid('a\u0085b'), null);  // C1
  assert.equal(portal.utf8Length('ąę'), 4);
});

test('portal password rules: 8..63 printable ASCII or 64 hex, open = empty', () => {
  assert.equal(portal.validatePassword('12345678', false), null);
  assert.equal(portal.validatePassword('x'.repeat(63), false), null);
  assert.equal(portal.validatePassword('a1'.repeat(32), false), null);
  assert.notEqual(portal.validatePassword('g'.repeat(64), false), null);
  assert.notEqual(portal.validatePassword('short', false), null);
  assert.notEqual(portal.validatePassword('', false), null);
  assert.notEqual(portal.validatePassword('zażółćgęś', false), null);
  assert.equal(portal.validatePassword('', true), null);
  assert.notEqual(portal.validatePassword('something', true), null);
});

test('portal texts', () => {
  assert.match(portal.errorText('wrong_password'), /hasło/i);
  assert.match(portal.errorText('no_dhcp'), /DHCP/);
  assert.equal(portal.errorText('unknown_code'), portal.errorText('connect_failed'));
  assert.match(portal.securityText({ security: 'enterprise' }), /nieobsługiwana/);
  assert.equal(portal.securityText({ security: 'personal', wpa3: true }), 'WPA3');
  assert.equal(portal.securityText({ security: 'open' }), 'otwarta');
  assert.equal(portal.reasonText({ reason: 'saved_failed' }), portal.TEXT.savedFailed);
  assert.equal(portal.reasonText({ reason: 'config_rejected' }), portal.TEXT.rejected);
  assert.equal(portal.reasonText({ reason: 'no_config' }), portal.TEXT.noConfig);
  assert.match(portal.signalText(-50), /bardzo dobry/);
  assert.match(portal.signalText(-90), /bardzo słaby/);
});

test('panel change form: empty password keeps the saved one only for the same network', () => {
  assert.equal(networkProblem('VoxLab', '', false, 'VoxLab'), null);
  assert.deepEqual(networkProblem('Other', '', false, 'VoxLab')?.field, 'password');
  assert.equal(networkProblem('Kawiarnia', '', true, 'VoxLab'), null);
  assert.equal(networkProblem('Kawiarnia', 'x', true, 'VoxLab')?.field, 'password');
  assert.equal(networkProblem('', 'password1', false, 'VoxLab')?.field, 'ssid');
  assert.equal(networkProblem('ż'.repeat(17), 'password1', false, '')?.field, 'ssid');
  assert.equal(networkProblem('VoxLab-2', 'short', false, 'VoxLab')?.field, 'password');
  assert.equal(networkProblem('VoxLab-2', 'good-password', false, 'VoxLab'), null);
  assert.match(changeErrorText('wrong_password'), /hasło/i);
  assert.equal(changeErrorText('nope'), changeErrorText('connect_failed'));
  assert.match(securityText({ security: 'wep' }), /nieobsługiwana/);
});

test('sources: safe DOM, no storage, no external resources, no password in a URL', () => {
  for (const p of ['web/portal/portal.mjs', 'web/network.mjs']) {
    const src = read(p).replace(/^\s*\/\/.*$/gm, '');  // code only: the comments name what is banned
    assert.doesNotMatch(src, /innerHTML|outerHTML|insertAdjacentHTML|document\.write/, p);
    assert.doesNotMatch(src, /localStorage|sessionStorage|indexedDB|document\.cookie/, p);
    assert.doesNotMatch(src, /console\.(log|info|debug|warn|error)/, p);
    assert.doesNotMatch(src, /[?&]password=/, p);
  }
  const html = read('web/portal/index.html');
  assert.doesNotMatch(html, /<(script|link)[^>]+(src|href)="(https?:)?\/\//);
  assert.match(html, /type="password"/);
  assert.match(html, /autocomplete="(new-password|current-password|off)"/);
  assert.match(html, /lang="pl"/);
  assert.match(html, /name="viewport"/);
  assert.doesNotMatch(read('web/portal/portal.css'), /@import|url\((https?:)?\/\//);
});
