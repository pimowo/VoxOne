// "Sieć" (M4e): the network in use (GET /api/v2/network: state, SSID, IP, signal, last change),
// a scan of 2.4 GHz networks and the change form (PUT /api/v2/network/wifi). The device keeps the
// previous network until the new one gives an address and returns to it otherwise (rollback).
// The password is never shown or returned: an empty field keeps the saved one. It lives only in
// the form field and the request body (never storage, URL or logs).
import { el, setText, show } from './dom.mjs';
import { errorCode, errorText, NETWORK, rssiText } from './texts.mjs';

const POLL_MS = 2000;
const CHANGE_WAIT_MS = 90000;  // delay + attempt window + rollback window + the panel's reconnect

const CHANGE_ERRORS = {
  wrong_password: 'Błędne hasło.',
  not_found: 'Nie znaleziono sieci (sprawdź nazwę i pasmo 2,4 GHz).',
  timeout: 'Sieć nie odpowiedziała na czas.',
  no_dhcp: 'Router nie przydzielił adresu IP (DHCP).',
  connect_failed: 'Nie udało się połączyć.',
  storage_failed: 'Połączono, ale nie udało się zapisać konfiguracji.',
  lost: 'Połączenie zostało przerwane przed zmianą.',
};

export function changeErrorText(code) {
  return CHANGE_ERRORS[code] ?? CHANGE_ERRORS.connect_failed;
}

// Field problem of the form: { field: 'ssid' | 'password', text } or null.
export function networkProblem(ssid, password, open, savedSsid) {
  if (typeof ssid !== 'string' || ssid.length === 0) return { field: 'ssid', text: 'Podaj nazwę sieci.' };
  if (new TextEncoder().encode(ssid).length > 32) return { field: 'ssid', text: 'Nazwa sieci może mieć najwyżej 32 bajty.' };
  // eslint-disable-next-line no-control-regex
  if (/[\u0000-\u001f\u007f-\u009f]/.test(ssid)) return { field: 'ssid', text: 'Nazwa sieci zawiera niedozwolone znaki.' };
  if (open) return password ? { field: 'password', text: 'Sieć otwarta nie ma hasła.' } : null;
  if (password === '') {
    return ssid === savedSsid ? null : { field: 'password', text: 'Podaj hasło nowej sieci.' };
  }
  if (password.length === 64) {
    return /^[0-9a-fA-F]{64}$/.test(password) ? null : { field: 'password', text: 'Klucz 64-znakowy musi być szesnastkowy.' };
  }
  if (password.length < 8 || password.length > 63) return { field: 'password', text: 'Hasło Wi-Fi ma od 8 do 63 znaków.' };
  if (!/^[\x20-\x7e]+$/.test(password)) return { field: 'password', text: 'Hasło może zawierać tylko znaki ASCII.' };
  return null;
}

export function securityText(n) {
  if (n.security === 'open') return 'otwarta';
  if (n.security === 'personal') return n.wpa3 ? 'WPA3' : 'WPA2';
  if (n.security === 'enterprise') return 'Enterprise (nieobsługiwana)';
  if (n.security === 'wep') return 'WEP (nieobsługiwana)';
  return 'nieznane';
}

export function createNetwork({ rest, toast }) {
  const ui = {};
  let info = null;      // GET /api/v2/network
  let open = false;
  let changing = false;
  let scanTimer = null;

  function fieldError(field, text) {
    for (const f of ['ssid', 'password']) {
      const e = ui[`${f}Err`];
      setText(e, f === field ? text : '');
      show(e, f === field && Boolean(text));
    }
  }

  function msg(text, cls = 'muted') {
    ui.msg.className = `form-msg ${cls}`;
    ui.msg.textContent = text;
  }

  function renderInfo() {
    if (!ui.dl || !info) return;
    const rows = [
      ['Stan', NETWORK[info.state] ?? info.state],
      ['Sieć (SSID)', info.ssid],
      ['Adres IP', info.ip],
      ['Sygnał', rssiText(info.rssi)],
      ['Zapisana w urządzeniu', info.saved ? 'tak' : (info.bench ? 'nie (dane stanowiska w RAM)' : 'nie')],
    ];
    const c = info.change ?? {};
    if (c.kind === 'panel' && c.state === 'failed') {
      rows.push(['Ostatnia zmiana', `nieudana: ${changeErrorText(c.error)}${c.rolledBack ? ' Przywrócono poprzednią sieć.' : ''}`]);
    } else if (c.kind !== 'none' && c.state === 'succeeded') {
      rows.push(['Ostatnia zmiana', c.saved ? 'udana, zapisana' : changeErrorText('storage_failed')]);
    }
    ui.dl.replaceChildren(...rows.filter(([, v]) => typeof v === 'string' && v !== '')
      .flatMap(([k, v]) => [el('dt', { text: k }), el('dd', { text: v })]));
    renderScan(info.scan);
  }

  function renderScan(scan) {
    if (!ui.list) return;
    const nets = scan?.networks ?? [];
    ui.list.replaceChildren(...nets.map((n) => el('li', {},
      el('button', {
        type: 'button', class: 'net-item', disabled: !n.supported,
        onclick: () => pick(n.ssid, n.security === 'open'),
      }, el('span', { class: 'net-name', text: n.ssid }),
      el('small', { text: `${securityText(n)} · ${rssiText(n.rssi) ?? ''}` })))));
    show(ui.empty, nets.length === 0 && !scan?.running && (scan?.seq ?? 0) > 0);
  }

  function pick(ssid, isOpen) {
    ui.ssid.value = ssid;
    setOpen(isOpen);
    ui.password.value = '';
    fieldError(null, '');
    (isOpen ? ui.openOk : ui.password).focus();
  }

  function setOpen(v) {
    open = v;
    ui.openBox.checked = v;
    show(ui.openWarn, v);
    ui.password.disabled = v;
    if (v) ui.password.value = '';
  }

  async function load() {
    const r = await rest.get('/api/v2/network');
    if (r.ok && r.data) {
      info = r.data;
      renderInfo();
    }
    return r;
  }

  async function scan() {
    ui.scan.disabled = true;
    const r = await rest.post('/api/v2/network/scan');
    setTimeout(() => { ui.scan.disabled = false; }, 4000);
    if (r.status !== 202) {
      msg(errorCode(r.data) === 'rate_limited' ? 'Odczekaj chwilę przed kolejnym skanowaniem.' : errorText(r.status, r.data, r.retryAfterS), 'error-text');
      return;
    }
    msg('Szukanie sieci…');
    const seq = info?.scan?.seq ?? 0;
    const until = Date.now() + 15000;
    clearTimeout(scanTimer);
    const wait = async () => {
      const s = await rest.get('/api/v2/network/scan');
      if (s.ok && s.data?.scan && s.data.scan.seq !== seq && !s.data.scan.running) {
        if (info) info.scan = s.data.scan;
        renderScan(s.data.scan);
        msg('');
      } else if (Date.now() < until) {
        scanTimer = setTimeout(wait, 1000);
      } else {
        msg('Skanowanie nie zakończyło się. Spróbuj ponownie.', 'error-text');
      }
    };
    scanTimer = setTimeout(wait, 1000);
  }

  async function follow(seq) {
    const until = Date.now() + CHANGE_WAIT_MS;
    while (Date.now() < until) {
      await new Promise((res) => setTimeout(res, POLL_MS));
      const r = await rest.get('/api/v2/network');
      if (!r.ok || !r.data) continue;  // the device is switching: no answer for a while
      info = r.data;
      const c = info.change ?? {};
      if (c.seq !== seq) continue;
      if (c.state === 'succeeded') return 'succeeded';
      if (c.state === 'failed' && info.state === 'online') return 'failed';
    }
    return 'unreachable';
  }

  async function submit(ev) {
    ev.preventDefault();
    if (changing) return;
    const ssid = ui.ssid.value;
    const password = open ? '' : ui.password.value;
    const p = networkProblem(ssid, password, open, info?.ssid ?? '');
    if (p) {
      fieldError(p.field, p.text);
      return;
    }
    fieldError(null, '');
    const body = { ssid };
    if (open) body.open = true;
    else if (password !== '') body.password = password;
    ui.save.disabled = true;
    const r = await rest.put('/api/v2/network/wifi', body);
    ui.password.value = '';  // the device has it; the page keeps no copy
    if (r.status === 200) {
      ui.save.disabled = false;
      msg('Bez zmian: to ta sama sieć i hasło.', 'muted');
      return;
    }
    if (r.status !== 202) {
      ui.save.disabled = false;
      const field = r.data?.error?.field;
      if (field === 'ssid' || field === 'password') fieldError(field, errorText(r.status, r.data, r.retryAfterS));
      else msg(errorText(r.status, r.data, r.retryAfterS), 'error-text');
      return;
    }
    changing = true;
    msg('Przełączanie sieci… Panel straci połączenie z urządzeniem na kilkanaście sekund.', 'muted');
    const result = await follow(r.data.seq);
    changing = false;
    ui.save.disabled = false;
    renderInfo();
    if (result === 'succeeded') {
      msg('Połączono z nową siecią i zapisano ją w urządzeniu.', 'ok-text');
      toast('Zmieniono sieć Wi-Fi.');
    } else if (result === 'failed') {
      const code = info.change.error;
      const text = `${changeErrorText(code)} Przywrócono poprzednią sieć.`;
      if (code === 'wrong_password') fieldError('password', text);
      else if (code === 'not_found') fieldError('ssid', text);
      msg(text, 'error-text');
    } else {
      msg('Urządzenie nie odpowiada pod tym adresem. Jeśli połączyło się z nową siecią, ma nowy adres IP: '
        + 'sprawdź go na wyświetlaczu urządzenia.', 'error-text');
    }
  }

  function build(section) {
    ui.dl = el('dl', { class: 'kv', id: 'network-info' });
    ui.scan = el('button', { type: 'button', id: 'network-scan', text: 'Szukaj sieci', onclick: scan });
    ui.list = el('ul', { class: 'net-list', id: 'network-list' });
    ui.empty = el('p', { class: 'hint', text: 'Nie znaleziono sieci.', hidden: true });
    ui.ssid = el('input', { id: 'network-ssid', type: 'text', maxLength: 64, autocomplete: 'off', spellcheck: false,
      autocapitalize: 'off', 'aria-describedby': 'network-ssid-err' });
    ui.password = el('input', { id: 'network-password', type: 'password', maxLength: 64, autocomplete: 'off',
      spellcheck: false, autocapitalize: 'off', placeholder: 'puste = bez zmian (ta sama sieć)',
      'aria-describedby': 'network-password-err' });
    ui.ssidErr = el('p', { class: 'field-error', id: 'network-ssid-err', hidden: true });
    ui.passwordErr = el('p', { class: 'field-error', id: 'network-password-err', hidden: true });
    ui.reveal = el('input', { type: 'checkbox', id: 'network-reveal',
      onchange: () => { ui.password.type = ui.reveal.checked ? 'text' : 'password'; } });
    ui.openBox = el('input', { type: 'checkbox', id: 'network-open', onchange: () => setOpen(ui.openBox.checked) });
    ui.openOk = el('input', { type: 'checkbox', id: 'network-open-ok' });
    ui.openWarn = el('div', { class: 'warn-box', hidden: true },
      el('p', { text: 'Sieć otwarta: ruch między urządzeniem a routerem nie jest szyfrowany.' }));
    ui.save = el('button', { type: 'submit', class: 'primary', id: 'network-save', text: 'Zmień sieć' });
    ui.msg = el('p', { class: 'form-msg muted', id: 'network-msg', role: 'status' });
    ui.form = el('form', { id: 'network-form', novalidate: true },
      el('label', { class: 'field' }, el('span', { text: 'Nazwa sieci (SSID)' }), ui.ssid), ui.ssidErr,
      el('label', { class: 'field' }, el('span', { text: 'Hasło' }), ui.password), ui.passwordErr,
      el('label', { class: 'check' }, ui.reveal, el('span', { text: 'Pokaż hasło' })),
      el('label', { class: 'check' }, ui.openBox, el('span', { text: 'Sieć otwarta (bez hasła)' })), ui.openWarn,
      el('div', { class: 'row-actions' }, ui.save), ui.msg);
    ui.form.addEventListener('submit', (ev) => {
      if (open && !ui.openOk.checked) {
        ev.preventDefault();
        fieldError('password', 'Potwierdź połączenie z siecią otwartą.');
        return;
      }
      submit(ev);
    });
    ui.openWarn.append(el('label', { class: 'check' }, ui.openOk, el('span', { text: 'Rozumiem, połącz bez hasła' })));
    section.replaceChildren(
      el('div', { class: 'section-head' }, el('h2', { id: 'h-network', text: 'Sieć' })),
      el('div', { class: 'card' }, el('h3', { text: 'Bieżące połączenie' }), ui.dl),
      el('div', { class: 'card' }, el('h3', { text: 'Dostępne sieci (2,4 GHz)' }), ui.list, ui.empty,
        el('div', { class: 'row-actions' }, ui.scan)),
      el('div', { class: 'card' }, el('h3', { text: 'Zmień sieć Wi-Fi' }),
        el('p', { class: 'hint', text: 'Urządzenie zachowa obecną sieć, dopóki nowa nie przydzieli adresu IP; '
          + 'jeśli połączenie się nie uda, wróci do poprzedniej. Hasło nigdy nie jest wyświetlane.' }), ui.form));
  }

  return {
    build,
    load,
    update() {},
    clear() {
      clearTimeout(scanTimer);
      if (ui.password) ui.password.value = '';
      info = null;
    },
  };
}
