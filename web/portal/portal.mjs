// VoxOne configuration portal (VOX-GEN2-24, M4e). Served only on the configuration AP.
// Safe DOM only (textContent, no innerHTML); the password lives in the form field and the
// request body only: never in the URL, storage (localStorage/sessionStorage/cookies) or the log.

const API = '/api/v2/onboarding';
const POLL_MS = 1000;
const ATTEMPT_WAIT_MS = 75000;  // the device's attempt window + a phone that rejoins the AP

export const TEXT = {
  loading: 'Wczytywanie…',
  noConfig: 'Brak zapisanej sieci. Wybierz sieć, z którą VoxOne ma się łączyć.',
  savedFailed: 'VoxOne nie może połączyć się z zapisaną siecią. Możesz wybrać sieć ponownie.',
  rejected: 'Zapisana konfiguracja Wi‑Fi jest uszkodzona. Wybierz sieć ponownie.',
  scanning: 'Szukanie sieci…',
  connecting: 'Łączenie z wybraną siecią…',
  unreachable: 'Brak połączenia z VoxOne. Sprawdź, czy telefon jest nadal połączony z siecią VoxOne‑…',
  rateLimited: 'Za dużo prób. Odczekaj chwilę i spróbuj ponownie.',
  busy: 'VoxOne jest zajęte (łączenie lub skanowanie). Spróbuj za chwilę.',
  csrf: 'Sesja portalu wygasła. Odśwież stronę.',
  finished: 'Konfiguracja zakończona. Połącz telefon ze swoją siecią Wi‑Fi.',
  timeout: 'Nie otrzymano wyniku. Sprawdź wyświetlacz VoxOne i spróbuj ponownie.',
};

const ERRORS = {
  wrong_password: 'Błędne hasło. Sprawdź hasło i spróbuj ponownie.',
  not_found: 'Nie znaleziono sieci. Sprawdź nazwę i czy router nadaje w 2,4 GHz.',
  timeout: 'Sieć nie odpowiedziała na czas. Spróbuj ponownie.',
  no_dhcp: 'Połączono z siecią, ale router nie przydzielił adresu IP (DHCP).',
  connect_failed: 'Nie udało się połączyć z siecią.',
  storage_failed: 'Połączono, ale nie udało się zapisać konfiguracji. Spróbuj ponownie.',
  lost: 'Połączenie zostało przerwane.',
};

export function errorText(code) {
  return ERRORS[code] || ERRORS.connect_failed;
}

// UTF-8 bytes of a string (the SSID limit is 32 bytes, not characters).
export function utf8Length(s) {
  return new TextEncoder().encode(s).length;
}

// null = valid, otherwise a Polish message for the field.
export function validateSsid(ssid) {
  if (typeof ssid !== 'string' || ssid.length === 0) return 'Podaj nazwę sieci.';
  if (utf8Length(ssid) > 32) return 'Nazwa sieci może mieć najwyżej 32 bajty.';
  // eslint-disable-next-line no-control-regex
  if (/[\u0000-\u001f\u007f-\u009f]/.test(ssid)) return 'Nazwa sieci zawiera niedozwolone znaki.';
  return null;
}

export function validatePassword(password, open) {
  if (open) return password.length === 0 ? null : 'Sieć otwarta nie ma hasła.';
  if (password.length === 0) return 'Podaj hasło sieci.';
  if (password.length === 64) return /^[0-9a-fA-F]{64}$/.test(password) ? null : 'Klucz 64-znakowy musi być szesnastkowy.';
  if (password.length < 8 || password.length > 63) return 'Hasło Wi‑Fi ma od 8 do 63 znaków.';
  if (!/^[\x20-\x7e]+$/.test(password)) return 'Hasło może zawierać tylko znaki ASCII (bez polskich liter).';
  return null;
}

export function signalText(rssi) {
  if (rssi >= -55) return 'sygnał bardzo dobry';
  if (rssi >= -67) return 'sygnał dobry';
  if (rssi >= -78) return 'sygnał słaby';
  return 'sygnał bardzo słaby';
}

export function securityText(net) {
  if (net.security === 'open') return 'otwarta';
  if (net.security === 'personal') return net.wpa3 ? 'WPA3' : 'WPA2';
  if (net.security === 'enterprise') return 'Enterprise — nieobsługiwana';
  if (net.security === 'wep') return 'WEP — nieobsługiwana';
  return 'nieznane zabezpieczenie';
}

export function reasonText(state) {
  if (state.reason === 'saved_failed') return TEXT.savedFailed;
  if (state.reason === 'config_rejected') return TEXT.rejected;
  return TEXT.noConfig;
}

// ---- page ----

function init() {
  const $ = (id) => document.getElementById(id);
  const ui = {
    status: $('status'), list: $('list-view'), networks: $('networks'), empty: $('empty'), rescan: $('rescan'),
    hiddenNet: $('hidden-net'), form: $('form-view'), connect: $('connect'), ssid: $('ssid'), password: $('password'),
    show: $('show'), pwBlock: $('password-block'), openBlock: $('open-block'), openOk: $('open-ok'),
    ssidError: $('ssid-error'), pwError: $('password-error'), submit: $('submit'), back: $('back'),
    progress: $('progress-view'), done: $('done-view'), address: $('address'), finish: $('finish'),
  };
  let csrf = '';
  let open = false;
  let lastScanSeq = -1;
  let scanWait = null;

  function view(name) {
    for (const v of ['list', 'form', 'progress', 'done']) ui[v].hidden = v !== name;
  }
  function status(text, kind = '') {
    ui.status.textContent = text;
    ui.status.className = 'status' + (kind ? ' ' + kind : '');
  }
  function clearPassword() {
    ui.password.value = '';
    ui.password.type = 'password';
    ui.show.checked = false;
  }

  async function call(method, path, body) {
    const opts = { method, headers: {}, cache: 'no-store', credentials: 'same-origin' };
    if (method !== 'GET') opts.headers['x-csrf-token'] = csrf;
    if (body !== undefined) {
      opts.headers['content-type'] = 'application/json';
      opts.body = JSON.stringify(body);
    }
    const res = await fetch(path, opts);
    let data = null;
    try { data = await res.json(); } catch { data = null; }
    return { status: res.status, data };
  }

  async function state() {
    const r = await call('GET', API);
    if (r.status !== 200 || !r.data) throw new Error('state');
    csrf = r.data.csrf || csrf;
    return r.data;
  }

  function renderNetworks(scan) {
    ui.networks.replaceChildren();
    const nets = (scan && scan.networks) || [];
    ui.empty.hidden = nets.length > 0 || scan.running;
    for (const n of nets) {
      const li = document.createElement('li');
      const b = document.createElement('button');
      b.type = 'button';
      const name = document.createElement('span');
      name.className = 'name';
      name.textContent = n.ssid;
      const meta = document.createElement('span');
      meta.className = 'meta';
      meta.textContent = `${securityText(n)} · ${signalText(n.rssi)}`;
      b.append(name, meta);
      b.disabled = !n.supported;
      b.addEventListener('click', () => choose(n.ssid, n.security === 'open', false));
      li.append(b);
      ui.networks.append(li);
    }
  }

  function choose(ssid, isOpen, hidden) {
    open = isOpen;
    ui.ssid.value = ssid;
    ui.ssid.readOnly = !hidden;
    ui.pwBlock.hidden = isOpen;
    ui.openBlock.hidden = !isOpen;
    ui.openOk.checked = false;
    ui.ssidError.hidden = true;
    ui.pwError.hidden = true;
    clearPassword();
    view('form');
    (hidden ? ui.ssid : ui.password).focus();
  }

  async function refresh(showList) {
    const s = await state();
    if (s.state !== 'provisioning_ap' && s.change.state !== 'succeeded') {
      status(TEXT.finished, 'ok');
      view('done');
      return s;
    }
    if (showList) {
      status(reasonText(s), s.reason === 'no_config' ? '' : 'error');
      renderNetworks(s.scan);
      view('list');
      if (s.scan.running) status(TEXT.scanning);
    }
    lastScanSeq = s.scan.seq;
    return s;
  }

  async function rescan() {
    ui.rescan.disabled = true;
    try {
      const r = await call('POST', API + '/scan');
      if (r.status === 429) status(TEXT.rateLimited, 'error');
      else if (r.status === 409) status(TEXT.busy, 'error');
      else if (r.status === 403) status(TEXT.csrf, 'error');
      else if (r.status === 202) {
        status(TEXT.scanning);
        const seq = lastScanSeq;
        const until = Date.now() + 15000;
        clearTimeout(scanWait);
        const wait = async () => {
          const s = await state().catch(() => null);
          if (s && s.scan.seq !== seq && !s.scan.running) {
            lastScanSeq = s.scan.seq;
            renderNetworks(s.scan);
            status(reasonText(s), s.reason === 'no_config' ? '' : 'error');
          } else if (Date.now() < until) {
            scanWait = setTimeout(wait, POLL_MS);
          }
        };
        scanWait = setTimeout(wait, POLL_MS);
      }
    } catch {
      status(TEXT.unreachable, 'error');
    } finally {
      setTimeout(() => { ui.rescan.disabled = false; }, 4000);
    }
  }

  async function poll(seq) {
    const until = Date.now() + ATTEMPT_WAIT_MS;
    for (;;) {
      await new Promise((r) => setTimeout(r, POLL_MS));
      let s = null;
      try { s = await state(); } catch { s = null; }
      if (s && s.change.seq === seq) {
        if (s.change.state === 'succeeded') return s;
        if (s.change.state === 'failed') return s;
      }
      if (Date.now() > until) return null;
    }
  }

  async function submit(ev) {
    ev.preventDefault();
    const ssid = ui.ssid.value;
    const password = open ? '' : ui.password.value;
    const se = validateSsid(ssid);
    const pe = open ? (ui.openOk.checked ? null : 'Potwierdź połączenie z siecią otwartą.') : validatePassword(password, false);
    ui.ssidError.textContent = se || '';
    ui.ssidError.hidden = !se;
    ui.pwError.textContent = pe || '';
    ui.pwError.hidden = !pe;
    if (se || pe) return;
    ui.submit.disabled = true;
    let r;
    try {
      r = await call('POST', API + '/connect', { ssid, password });
    } catch {
      ui.submit.disabled = false;
      status(TEXT.unreachable, 'error');
      return;
    }
    ui.submit.disabled = false;
    if (r.status !== 202) {
      const code = r.data && r.data.error ? r.data.error.code : '';
      const field = r.data && r.data.error ? r.data.error.field : '';
      const msg = r.status === 429 ? TEXT.rateLimited : r.status === 409 ? TEXT.busy : r.status === 403 ? TEXT.csrf
        : (r.data && r.data.error && r.data.error.message) || errorText(code);
      if (field === 'ssid') { ui.ssidError.textContent = msg; ui.ssidError.hidden = false; }
      else if (field === 'password') { ui.pwError.textContent = msg; ui.pwError.hidden = false; }
      status(msg, 'error');
      return;
    }
    clearPassword();  // the device has it now; the page keeps no copy
    status(TEXT.connecting);
    view('progress');
    const s = await poll(r.data.seq);
    if (s === null) {
      status(TEXT.timeout, 'error');
      await refresh(true).catch(() => view('list'));
      return;
    }
    if (s.change.state === 'succeeded') {
      status(s.change.saved ? 'Połączono i zapisano sieć.' : errorText('storage_failed'), s.change.saved ? 'ok' : 'error');
      ui.address.textContent = s.change.ip ? `http://${s.change.ip}/` : '(adres na wyświetlaczu VoxOne)';
      view('done');
      return;
    }
    status(errorText(s.change.error), 'error');
    renderNetworks(s.scan);
    if (s.change.error === 'wrong_password') {  // same network: type the password again
      ui.pwError.textContent = errorText(s.change.error);
      ui.pwError.hidden = false;
      view('form');
      ui.password.focus();
      return;
    }
    view('list');
  }

  ui.show.addEventListener('change', () => { ui.password.type = ui.show.checked ? 'text' : 'password'; });
  ui.connect.addEventListener('submit', submit);
  ui.back.addEventListener('click', () => { clearPassword(); view('list'); });
  ui.rescan.addEventListener('click', rescan);
  ui.hiddenNet.addEventListener('click', () => choose('', false, true));
  ui.finish.addEventListener('click', async () => {
    ui.finish.disabled = true;
    try { await call('POST', API + '/finish'); } catch { /* the AP may already be closing */ }
    status(TEXT.finished, 'ok');
  });
  window.addEventListener('pagehide', clearPassword);

  status(TEXT.loading);
  refresh(true).catch(() => status(TEXT.unreachable, 'error'));
}

if (typeof document !== 'undefined') init();
