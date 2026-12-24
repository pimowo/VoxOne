// Administrator panel logic (M2c), free of DOM access so Node tests can run it.
// The session cookie is HttpOnly and never visible here; the CSRF token comes from the session
// document and is kept only in memory by app.mjs.

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isStr = (v) => typeof v === 'string';
const isNum = (v) => Number.isInteger(v) && v >= 0;

export function validateSession(s) {
  if (!isObj(s) || s.api !== 'voxone.v2') return ['sesja: nieznany format'];
  const errors = [];
  if (!['setup_required', 'ready', 'corrupt', 'storage_unavailable'].includes(s.account)) errors.push('sesja: konto');
  if (typeof s.authenticated !== 'boolean') errors.push('sesja: authenticated');
  if (s.authenticated ? !/^[0-9a-f]{64}$/.test(s.csrfToken ?? '') : s.csrfToken !== null) errors.push('sesja: token');
  if (!isObj(s.setup) || typeof s.setup.available !== 'boolean' || !isNum(s.setup.validS)) errors.push('sesja: setup');
  if (!isObj(s.passwordPolicy) || !isNum(s.passwordPolicy.minChars) || !isNum(s.passwordPolicy.maxBytes)) {
    errors.push('sesja: polityka hasła');
  }
  return errors;
}

// Which panel to show: 'setup' | 'setup_expired' | 'login' | 'admin' | 'corrupt' | 'unavailable'.
export function panelMode(s) {
  if (s.account === 'setup_required') return s.setup.available ? 'setup' : 'setup_expired';
  if (s.account === 'ready') return s.authenticated ? 'admin' : 'login';
  if (s.account === 'corrupt') return 'corrupt';
  return 'unavailable';
}

export const PANEL_TEXT = {
  setup: 'Konto administratora nie jest jeszcze utworzone. Utworzenie wymaga fizycznego dostępu do urządzenia: '
    + 'wpisz jednorazowy kod pokazany na jego wyświetlaczu (lub w konsoli USB). Kod jest ważny krótko '
    + 'i działa tylko raz; bez niego konta nie da się utworzyć.',
  setup_expired: 'Konto administratora nie jest utworzone, a jednorazowy kod wygasł lub został zablokowany. '
    + 'Uruchom urządzenie ponownie (fizycznie), aby pokazało nowy kod na wyświetlaczu.',
  login: 'Zaloguj się jako administrator, aby zmienić ustawienia.',
  admin: 'Zalogowano jako administrator.',
  corrupt: 'Plik konta jest uszkodzony. Potrzebny jest fizyczny reset fabryczny na urządzeniu.',
  unavailable: 'Zmiana ustawień przez sieć jest niedostępna (brak pamięci danych lub obraz bez API zapisu).',
};

// Local pre-check with the device policy (the device decides; this only saves a round trip).
export function passwordProblem(pw, policy = { minChars: 10, maxBytes: 128 }) {
  if (!isStr(pw)) return 'Podaj hasło.';
  if ([...pw].length < policy.minChars) return `Hasło musi mieć co najmniej ${policy.minChars} znaków.`;
  if (new TextEncoder().encode(pw).length > policy.maxBytes) return `Hasło może mieć najwyżej ${policy.maxBytes} bajtów UTF-8.`;
  if (/[\u0000-\u001f\u007f]/.test(pw)) return 'Hasło nie może zawierać znaków sterujących.';
  return null;
}

const ERRORS = {
  invalid_credentials: 'Nieprawidłowe dane logowania.',
  rate_limited: 'Zbyt wiele nieudanych prób. Spróbuj ponownie później.',
  setup_code_invalid: 'Nieprawidłowy kod z wyświetlacza.',
  setup_unavailable: 'Kod wygasł lub został zablokowany. Uruchom urządzenie ponownie, aby dostać nowy kod.',
  already_configured: 'Konto administratora już istnieje.',
  weak_password: 'Hasło nie spełnia wymagań (co najmniej 10 znaków, najwyżej 128 bajtów, bez znaków sterujących).',
  unauthenticated: 'Sesja wygasła. Zaloguj się ponownie.',
  csrf_invalid: 'Sesja wymaga odświeżenia. Spróbuj ponownie.',
  origin_mismatch: 'Żądanie odrzucone (inne pochodzenie strony).',
  setup_required: 'Najpierw utwórz konto administratora.',
  invalid_value: 'Ta wartość nie jest dostępna w tym obrazie.',
  storage_failed: 'Zapis nie powiódł się; poprzednie ustawienia pozostały bez zmian.',
  storage_unavailable: 'Pamięć danych urządzenia jest niedostępna.',
};

export function errorText(status, body, retryAfterS = null) {
  const code = isObj(body) && isObj(body.error) ? body.error.code : null;
  let text = (code && ERRORS[code]) || `Błąd urządzenia (HTTP ${status}).`;
  if (code === 'rate_limited' && isNum(retryAfterS)) text += ` Odczekaj ${retryAfterS} s.`;
  return text;
}

// The audio_out choices the device accepts: available audio outputs from the catalog.
export function audioChoices(catalog, config) {
  const current = config.stored.audio_out ?? config.effective.audio_out;
  return catalog.items
    .filter((it) => it.category === 'audio_out' && it.available)
    .map((it) => ({ id: it.id, name: it.name, selected: it.id === current }));
}

export function restartText(result) {
  if (!result.changed) return 'Bez zmian.';
  return result.restartRequired
    ? 'Zapisano. Zmiana zadziała po ponownym uruchomieniu urządzenia (urządzenie nie restartuje się samo).'
    : 'Zapisano.';
}
