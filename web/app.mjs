// VoxOne panel (M4c): login/setup, then the dark panel fed by the WebSocket state channel.
// Session cookie HttpOnly; CSRF token and password only in memory (never localStorage,
// sessionStorage, own cookies or the URL). Device strings reach the page only as text.
import { panelMode, PANEL_TEXT, passwordProblem, validateSession } from './auth.mjs';
import { el, icon, setText, show } from './dom.mjs';
import { createHardware } from './hardware.mjs';
import { createLive } from './live.mjs';
import { createNetwork } from './network.mjs';
import { createPilot } from './pilot.mjs';
import { createRest } from './rest.mjs';
import { createSearch } from './search.mjs';
import { createDisplay, createSettings } from './settings.mjs';
import { createStations } from './stations.mjs';
import { createSystem } from './system.mjs';
import { errorText, LINK } from './texts.mjs';

const $ = (id) => document.getElementById(id);
const rest = createRest();

const NAV = [
  ['pilot', 'Teraz gra', 'radio'],
  ['stations', 'Stacje', 'list'],
  ['audio', 'Audio', 'sliders'],
  ['display', 'Wyświetlacz', 'display'],
  ['hardware', 'Sprzęt', 'chip'],
  ['network', 'Sieć', 'wifi'],
  ['system', 'System', 'info'],
];
// Future sections: listed, not clickable (no mock-ups).
const SOON = ['Biblioteka', 'Home Assistant', 'Aktualizacja'];

let panel = null;  // { live, pilot, stations, search, settings, display, hardware, system, current, tab }
let toastTimer = null;

function toast(text, error = false) {
  const t = $('toast');
  t.textContent = text;
  t.className = `toast${error ? ' error' : ''}`;
  t.hidden = false;
  if (toastTimer) clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { t.hidden = true; }, error ? 7000 : 3500);
}

// --- login / setup ------------------------------------------------------------------------

function field(label, attrs) {
  const input = el('input', attrs);
  return [el('label', { class: 'field' }, el('span', { text: label }), input), input];
}

function form(id, children, submitLabel, onSubmit) {
  const button = el('button', { type: 'submit', class: 'primary', text: submitLabel });
  const f = el('form', { class: 'auth-form', id }, ...children, button);
  f.addEventListener('submit', (ev) => {
    ev.preventDefault();
    button.disabled = true;
    Promise.resolve(onSubmit()).finally(() => { button.disabled = false; });
  });
  return f;
}

function message(text, cls = 'muted') {
  const box = $('admin-message');
  if (!box) return;
  box.className = cls;
  box.textContent = text;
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
    const r = await rest.post('/api/v2/auth/setup', { setupCode: code.value, password: pw.value });
    pw.value = '';
    pw2.value = '';
    if (!r.ok) { await start(errorText(r.status, r.data, r.retryAfterS), 'error-text'); return; }
    code.value = '';
    await start('Konto administratora utworzone.', 'ok-text');
  });
}

function loginForm() {
  const [pwRow, pw] = field('Hasło administratora', {
    id: 'login-password', type: 'password', autocomplete: 'current-password', required: true,
  });
  return form('login-form', [pwRow], 'Zaloguj', async () => {
    const r = await rest.post('/api/v2/auth/login', { password: pw.value });
    pw.value = '';
    if (!r.ok) { message(errorText(r.status, r.data, r.retryAfterS), 'error-text'); return; }
    await start();
  });
}

function showLogin(session, note, noteClass) {
  const box = $('admin');
  const mode = panelMode(session);
  box.dataset.mode = mode;
  const parts = [el('p', { class: 'muted', text: PANEL_TEXT[mode] })];
  if (mode === 'setup') parts.push(setupForm(session));
  if (mode === 'login') parts.push(loginForm());
  parts.push(el('p', { id: 'admin-message', role: 'status', class: note ? noteClass : 'muted', text: note ?? '' }));
  box.replaceChildren(...parts);
  show($('app'), false);
  show($('login'), true);
  document.body.dataset.view = 'login';
  document.getElementById(mode === 'setup' ? 'setup-code' : 'login-password')?.focus();
}

// --- panel --------------------------------------------------------------------------------

// Section "Stacje" (M4d): tabs "Moje stacje" and "Wyszukaj" (WAI-ARIA tabs, arrow keys).
const TABS = [['mine', 'Moje stacje'], ['search', 'Wyszukaj']];

function buildStationsSection(section, p) {
  const tabs = TABS.map(([id, label]) => el('button', {
    type: 'button', role: 'tab', id: `tab-${id}`, 'aria-controls': `panel-${id}`, text: label,
    'aria-selected': id === 'mine' ? 'true' : 'false', tabIndex: id === 'mine' ? 0 : -1,
    onclick: () => selectTab(id, false),
  }));
  const list = el('div', { role: 'tablist', class: 'tabs', 'aria-label': 'Stacje' }, ...tabs);
  list.addEventListener('keydown', (ev) => {
    const i = TABS.findIndex(([id]) => id === panel?.tab);
    let n = null;
    if (ev.key === 'ArrowRight') n = (i + 1) % TABS.length;
    else if (ev.key === 'ArrowLeft') n = (i + TABS.length - 1) % TABS.length;
    else if (ev.key === 'Home') n = 0;
    else if (ev.key === 'End') n = TABS.length - 1;
    if (n === null) return;
    ev.preventDefault();
    selectTab(TABS[n][0], true);
  });
  const mine = el('div', { role: 'tabpanel', id: 'panel-mine', 'aria-labelledby': 'tab-mine' });
  const search = el('div', { role: 'tabpanel', id: 'panel-search', 'aria-labelledby': 'tab-search', hidden: true });
  section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: 'h-stations', text: 'Stacje' })), list, mine, search);
  p.stations.build(mine);
  p.search.build(search);
}

function selectTab(id, focus) {
  if (!panel) return;
  panel.tab = id;
  for (const [tid] of TABS) {
    const b = $(`tab-${tid}`);
    const on = tid === id;
    b.setAttribute('aria-selected', on ? 'true' : 'false');
    b.tabIndex = on ? 0 : -1;
    show($(`panel-${tid}`), on);
  }
  document.body.dataset.tab = id;
  if (focus) $(`tab-${id}`).focus();
  if (id === 'mine') panel.stations.load();
}

function buildNav(current) {
  const nav = $('nav');
  const items = NAV.map(([id, label, ic]) => el('button', {
    type: 'button', 'data-section': id, 'aria-current': id === current ? 'page' : null,
    onclick: () => go(id),
  }, icon(ic), el('span', { text: label })));
  nav.replaceChildren(...items, el('p', { class: 'soon-title', text: 'Wkrótce' }),
    ...SOON.map((s) => el('p', { class: 'soon', 'aria-disabled': 'true' }, el('span', { text: s }), el('em', { text: 'wkrótce' }))));
}

function go(id) {
  if (!panel) return;
  panel.current = id;
  for (const [sid] of NAV) show($(`sec-${sid}`), sid === id);
  for (const b of $('nav').querySelectorAll('button[data-section]')) {
    if (b.dataset.section === id) b.setAttribute('aria-current', 'page');
    else b.removeAttribute('aria-current');
  }
  document.body.dataset.section = id;
  if (id === 'system') panel.system.load();
  if (id === 'network') panel.network.load();
  if (id === 'stations') selectTab(panel.tab, false);
}

function header(status) {
  const link = LINK[status] ?? LINK.connecting;
  const pill = $('link');
  pill.textContent = link.text;
  pill.className = `pill ${link.cls}`;
  document.body.dataset.link = status;
  const stale = status === 'offline' || status === 'reconnecting';
  $('app').classList.toggle('is-stale', stale && panel?.seen === true);
  show($('stale'), stale && panel?.seen === true);
}

function renderHeader() {
  const np = panel.pilot.header();
  setText($('hdr-source'), np.known ? np.source : null);
  setText($('hdr-station'), np.known ? (np.station ?? 'Nic nie gra') : null);
  const st = $('hdr-state');
  setText(st, np.known ? np.stateText : null);
  st.classList.toggle('live', Boolean(np.playing));
  setText($('foot'), panel.system.footer());
}

function onState(store) {
  if (!panel) return;
  panel.seen = true;
  const s = store.state;
  panel.pilot.update(s);
  panel.stations.update(s);
  panel.search.update(s);
  panel.settings.update(s);
  panel.display.update(s);
  panel.hardware.update(s);
  panel.system.update(s);
  renderHeader();
}

async function probe() {
  const r = await rest.get('/api/v2/auth/session');
  if (r.status === 0) return 'offline';
  if (!r.ok || !r.data) return 'offline';
  if (r.data.account === 'setup_required') return 'setup_required';
  return r.data.authenticated ? 'ok' : 'unauthenticated';
}

function enterPanel(session) {
  rest.setCsrf(session.csrfToken);
  const ctx = { rest, toast };
  const p = {
    pilot: createPilot(ctx), stations: createStations(ctx), search: createSearch(ctx), settings: createSettings(ctx),
    display: createDisplay(ctx),
    hardware: createHardware(ctx), network: createNetwork(ctx), system: createSystem(ctx), current: 'pilot', seen: false, tab: 'mine',
  };
  panel = p;
  p.pilot.build($('sec-pilot'));
  p.pilot.buildHeader($('hdr-level'));
  buildStationsSection($('sec-stations'), p);
  p.settings.build($('sec-audio'));
  p.display.build($('sec-display'));
  p.hardware.build($('sec-hardware'));
  p.network.build($('sec-network'));
  p.system.build($('sec-system'));
  buildNav('pilot');
  show($('login'), false);
  show($('app'), true);
  document.body.dataset.view = 'panel';
  header('connecting');
  p.hardware.load();
  const proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
  p.live = createLive({
    url: `${proto}//${location.host}/api/v2/ws`,
    WebSocketImpl: WebSocket,
    probe,
    onState,
    onStatus: (s) => {
      if (s === 'session_ended') {
        leave('Sesja wygasła lub została zakończona. Zaloguj się ponownie.', 'error-text');
        return;
      }
      header(s);
    },
  });
  go('pilot');
}

// Back to the login screen; nothing of the panel (URLs, state) stays in the DOM.
async function leave(note, cls) {
  const p = panel;
  panel = null;
  if (p) {
    p.live?.stop();
    p.stations.clear();
    p.search.clear();
    p.settings.clear();
    p.display.clear();
    p.network.clear();
    for (const [sid] of NAV) $(`sec-${sid}`).replaceChildren();
    $('hdr-level').replaceChildren();
  }
  rest.setCsrf(null);
  await start(note, cls);
}

async function logout() {
  $('logout').disabled = true;
  await rest.post('/api/v2/auth/logout');
  $('logout').disabled = false;
  await leave('Wylogowano.', 'ok-text');
}

// --- start --------------------------------------------------------------------------------

async function start(note, noteClass = 'muted') {
  const r = await rest.get('/api/v2/auth/session');
  show($('boot'), false);
  if (!r.ok || validateSession(r.data).length) {
    show($('login'), true);
    $('admin').dataset.mode = 'error';
    $('admin').replaceChildren(el('p', { class: 'error-text', id: 'admin-message', role: 'alert',
      text: r.status === 0 ? 'Brak połączenia z urządzeniem.' : 'Nieoczekiwana odpowiedź urządzenia.' }),
    el('button', { type: 'button', text: 'Spróbuj ponownie', onclick: () => start() }));
  } else if (r.data.authenticated && r.data.account === 'ready') {
    enterPanel(r.data);
  } else {
    showLogin(r.data, note, noteClass);
  }
  document.body.dataset.ready = 'true';
}

rest.onUnauthenticated(() => {
  if (panel) leave('Sesja wygasła. Zaloguj się ponownie.', 'error-text');
});
$('logout').addEventListener('click', logout);
start();
