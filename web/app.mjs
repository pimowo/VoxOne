// "Sprzęt" page: fetches API v2 and renders it with DOM APIs only (no innerHTML).
// M2c: administrator panel (first setup with the code from the device display, login, audio_out
// change, logout). The session cookie is HttpOnly; the CSRF token lives only in this module's
// memory and is re-read from /api/v2/auth/session. Nothing is stored in localStorage or the URL.
import { buildModel, stateLines, validateCatalog, validateConfig, validateSystem } from './view.mjs';
import {
  audioChoices, errorText, panelMode, PANEL_TEXT, passwordProblem, restartText, validateSession,
} from './auth.mjs';

let csrf = null;  // memory only
let docs = { catalog: null, config: null, system: null };

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

async function getJson(path) {
  const r = await fetch(path, { headers: { Accept: 'application/json' }, credentials: 'same-origin' });
  if (!r.ok) throw new Error(`${path}: HTTP ${r.status}`);
  return r.json();
}

async function send(method, path, body) {
  const headers = { Accept: 'application/json' };
  if (body !== undefined) headers['Content-Type'] = 'application/json';
  if (csrf) headers['X-CSRF-Token'] = csrf;
  const r = await fetch(path, {
    method, headers, credentials: 'same-origin', cache: 'no-store',
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  let data = null;
  try { data = await r.json(); } catch { data = null; }
  const retry = Number.parseInt(r.headers?.get?.('Retry-After') ?? '', 10);
  return { ok: r.ok, status: r.status, data, retryAfterS: Number.isInteger(retry) ? retry : null };
}

function renderState(config, system) {
  const box = document.getElementById('state');
  const grid = el('div', 'state-grid');
  for (const [k, v] of stateLines(config, system)) {
    const row = el('div');
    row.append(el('span', 'muted', `${k}: `), el('span', null, v));
    grid.append(row);
  }
  box.replaceChildren(el('h2', null, 'Stan'), grid);
  box.hidden = false;
  document.getElementById('system').textContent = `${system.product} · ${system.board} · ${system.chip}`;
}

function renderCatalog(model) {
  const root = document.getElementById('catalog');
  root.replaceChildren(...model.map((section) => {
    const card = el('section', 'card');
    card.dataset.category = section.id;
    const list = el('ul', 'items');
    for (const it of section.items) {
      const li = el('li', it.available ? 'available' : 'unavailable');
      li.dataset.id = it.id;
      li.append(el('span', 'name', it.name), el('span', 'id', it.id),
        el('span', `badge ${it.maturity}`, it.maturityLabel));
      for (const m of it.marks) li.append(el('span', 'badge mark', m));
      if (it.reason) li.append(el('span', 'why', it.reason));
      list.append(li);
    }
    card.append(el('h2', null, section.name), list);
    return card;
  }));
}

function showError(lines) {
  const box = document.getElementById('error');
  box.textContent = lines.join('\n');
  box.hidden = false;
  document.getElementById('system').textContent = 'Błąd danych z urządzenia';
}

function field(label, attrs) {
  const wrap = el('label', 'field');
  const input = el('input');
  Object.assign(input, attrs);
  wrap.append(el('span', null, label), input);
  return [wrap, input];
}

function form(id, children, submitLabel, onSubmit) {
  const f = el('form', 'auth-form');
  f.id = id;
  const button = el('button', null, submitLabel);
  button.type = 'submit';
  f.append(...children, button);
  f.addEventListener('submit', (ev) => {
    ev.preventDefault();
    button.disabled = true;
    Promise.resolve(onSubmit()).finally(() => { button.disabled = false; });
  });
  return f;
}

function message(text, cls = 'muted') {
  const box = document.getElementById('admin-message');
  box.className = cls;
  box.textContent = text;
}

async function refreshDocs() {
  const [catalog, config, system] = await Promise.all(
    ['/api/v2/catalog', '/api/v2/config', '/api/v2/system'].map(getJson));
  const errors = [...validateCatalog(catalog), ...validateConfig(config), ...validateSystem(system)];
  if (errors.length) { showError(errors); return false; }
  docs = { catalog, config, system };
  renderState(config, system);
  renderCatalog(buildModel(catalog, config));
  return true;
}

function setupForm(session) {
  const [codeRow, code] = field('Kod z wyświetlacza urządzenia', {
    id: 'setup-code', type: 'text', autocomplete: 'one-time-code', spellcheck: false, required: true, maxLength: 16,
  });
  const [pwRow, pw] = field('Nowe hasło administratora', {
    id: 'setup-password', type: 'password', autocomplete: 'new-password', required: true,
  });
  const [pw2Row, pw2] = field('Powtórz hasło', {
    id: 'setup-password2', type: 'password', autocomplete: 'new-password', required: true,
  });
  return form('setup-form', [codeRow, pwRow, pw2Row], 'Utwórz konto', async () => {
    const problem = passwordProblem(pw.value, session.passwordPolicy);
    if (problem) { message(problem, 'error-text'); return; }
    if (pw.value !== pw2.value) { message('Hasła nie są takie same.', 'error-text'); return; }
    const r = await send('POST', '/api/v2/auth/setup', { setupCode: code.value, password: pw.value });
    pw.value = ''; pw2.value = '';
    if (!r.ok) { await renderAdmin(errorText(r.status, r.data, r.retryAfterS), 'error-text'); return; }
    code.value = '';
    await renderAdmin('Konto administratora utworzone.');
  });
}

function loginForm() {
  const [pwRow, pw] = field('Hasło administratora', {
    id: 'login-password', type: 'password', autocomplete: 'current-password', required: true,
  });
  return form('login-form', [pwRow], 'Zaloguj', async () => {
    const r = await send('POST', '/api/v2/auth/login', { password: pw.value });
    pw.value = '';
    if (!r.ok) { message(errorText(r.status, r.data, r.retryAfterS), 'error-text'); return; }
    await renderAdmin('Zalogowano.');
  });
}

function adminForms() {
  const wrap = el('label', 'field');
  const select = el('select');
  select.id = 'audio-out';
  for (const c of audioChoices(docs.catalog, docs.config)) {
    const o = el('option', null, c.name);
    o.value = c.id;
    o.selected = c.selected;
    select.append(o);
  }
  wrap.append(el('span', null, 'Wyjście audio (audio_out)'), select);
  const save = form('config-form', [wrap], 'Zapisz', async () => {
    const r = await send('PUT', '/api/v2/config/hardware', { audio_out: select.value });
    if (!r.ok) {
      const text = errorText(r.status, r.data, r.retryAfterS);
      if (r.status === 401 || r.status === 403) await renderAdmin(text, 'error-text');
      else message(text, 'error-text');
      return;
    }
    await refreshDocs();
    document.getElementById('restart').textContent =
      `Wymagany restart: ${r.data.restartRequired ? 'tak' : 'nie'}`;
    message(restartText(r.data), 'ok-text');
  });
  const restart = el('p', 'muted', `Wymagany restart: ${docs.config.restartRequired ? 'tak' : 'nie'}`);
  restart.id = 'restart';
  const out = form('logout-form', [], 'Wyloguj', async () => {
    await send('POST', '/api/v2/auth/logout');
    csrf = null;
    await renderAdmin('Wylogowano.');
  });
  return [save, restart, out];
}

async function renderAdmin(note = '', noteClass = 'ok-text') {
  const box = document.getElementById('admin');
  let session;
  try {
    session = await getJson('/api/v2/auth/session');
  } catch (e) {
    box.replaceChildren(el('h2', null, 'Administrator'), el('p', 'error-text', String(e.message || e)));
    box.hidden = false;
    return;
  }
  const errors = validateSession(session);
  if (errors.length) { showError(errors); return; }
  csrf = session.authenticated ? session.csrfToken : null;
  const mode = panelMode(session);
  if (mode === 'admin' && !docs.config.writable) {
    box.dataset.mode = 'unavailable';
  } else {
    box.dataset.mode = mode;
  }
  const msg = el('p', 'muted');
  msg.id = 'admin-message';
  msg.setAttribute('role', 'status');
  const parts = [el('h2', null, 'Administrator'), el('p', 'muted', PANEL_TEXT[box.dataset.mode])];
  if (mode === 'setup') parts.push(setupForm(session));
  if (mode === 'login') parts.push(loginForm());
  if (box.dataset.mode === 'admin') parts.push(...adminForms());
  if (note) {
    msg.className = noteClass;
    msg.textContent = note;
  }
  parts.push(msg);
  box.replaceChildren(...parts);
  box.hidden = false;
}

async function main() {
  try {
    if (!(await refreshDocs())) return;
    await renderAdmin();
    document.body.dataset.ready = 'true';
  } catch (e) {
    showError([String(e.message || e)]);
  }
}

main();
