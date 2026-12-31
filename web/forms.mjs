// Form logic of the panel (M4c): audio settings PATCH and the station form; M5c: display settings
// and the local input mode. Pure, no DOM.
import { errorCode, errorText } from './texts.mjs';

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

// The keys of PATCH /api/v2/settings edited by the "Audio" form (returnTimeoutS stays as is).
export const SETTINGS_KEYS = ['maxVolume', 'outputMode', 'startupMode', 'startupVolume', 'encoderMode'];

export const SETTINGS_LABEL = {
  maxVolume: 'Maksymalna głośność',
  outputMode: 'Tryb wyjścia',
  startupMode: 'Głośność po starcie',
  startupVolume: 'Głośność stała po starcie',
  encoderMode: 'Tryb enkodera',
};

// Form values read from the inputs (strings) -> typed values; null for a missing value.
export function readSettingsForm(raw) {
  const num = (v) => (typeof v === 'string' && /^\d{1,3}$/.test(v.trim()) ? Number(v.trim()) : null);
  return {
    maxVolume: num(raw.maxVolume),
    outputMode: raw.outputMode ?? null,
    startupMode: raw.startupMode ?? null,
    startupVolume: num(raw.startupVolume),
    encoderMode: raw.encoderMode ?? null,
  };
}

// Local check with the limits from GET /api/v2/settings (the device decides; this only saves a
// round trip). -> { field: message } (empty = fine).
export function validateSettings(values, doc) {
  const errors = {};
  const lim = isObj(doc) && isObj(doc.limits) ? doc.limits : {};
  const range = (k, fallback) => (isObj(lim[k]) ? [lim[k].min, lim[k].max] : fallback);
  const [mvMin, mvMax] = range('maxVolume', [1, 100]);
  if (!Number.isInteger(values.maxVolume) || values.maxVolume < mvMin || values.maxVolume > mvMax) {
    errors.maxVolume = `Podaj liczbę ${mvMin}–${mvMax}.`;
  }
  if (!['local', 'line'].includes(values.outputMode)) errors.outputMode = 'Wybierz tryb wyjścia.';
  if (!['fixed', 'last'].includes(values.startupMode)) errors.startupMode = 'Wybierz tryb.';
  const [svMin, svMax] = range('startupVolume', [0, 100]);
  if (values.startupMode === 'fixed' &&
      (!Number.isInteger(values.startupVolume) || values.startupVolume < svMin || values.startupVolume > svMax)) {
    errors.startupVolume = `Podaj liczbę ${svMin}–${svMax}.`;
  }
  if (!['volume', 'navigation'].includes(values.encoderMode)) errors.encoderMode = 'Wybierz tryb.';
  return errors;
}

// The PATCH body: every key the user changed against `base` (the settings the form was built
// from), all in one request (the device applies all or nothing). In "last" mode the fixed value
// is inactive and is not sent unless changed.
export function settingsPatch(base, values, keys = SETTINGS_KEYS) {
  const patch = {};
  for (const k of keys) {
    if (values[k] === null || values[k] === undefined) continue;
    if (values[k] !== base[k]) patch[k] = values[k];
  }
  return patch;
}

// Keys another window changed since the form was opened that this form would also change.
export function settingsConflicts(base, remote, values, keys = SETTINGS_KEYS) {
  if (!isObj(remote)) return [];
  return keys.filter((k) => remote[k] !== base[k] && values[k] !== null && values[k] !== base[k] &&
    values[k] !== remote[k]);
}

// Keys changed remotely since `base` (shown as a notice; the form is then re-based).
export function remoteChanges(base, remote, keys = SETTINGS_KEYS) {
  if (!isObj(base) || !isObj(remote)) return [];
  return keys.filter((k) => remote[k] !== base[k]);
}

// Explanations shown with the form (effects, from UX_CONTRACT / GEN2_API "Ustawienia").
export function settingsHints(values, doc) {
  const line = values.outputMode === 'line';
  return {
    maxVolumeLabel: line ? 'Poziom LINE' : 'Maksymalna głośność',
    maxVolume: line
      ? 'Stały poziom wyjścia LINE (0–100 % skali urządzenia). Regulacja głośności i MUTE są w LINE wyłączone.'
      : 'Sufit całego wyjścia lokalnego: 100 % na suwaku głośności = ta wartość. Obniżenie działa od razu.',
    outputMode: 'LINE: stały poziom dla zewnętrznego wzmacniacza, bez regulacji i MUTE. Lokalne: regulacja głośności.',
    startupMode: 'Głośność po włączeniu: stała wartość albo ostatnia ustawiona (MUTE zawsze wyłączony).',
    startupVolume: values.startupMode === 'last' ? 'Nieaktywne w trybie „ostatnia”.' : 'Wartość w skali suwaka 0–100.',
    encoderMode: line
      ? 'W LINE enkoder działa zawsze jako nawigacja; wybór zostanie zachowany na powrót do wyjścia lokalnego.'
      : 'Obrót enkodera: głośność albo nawigacja po liście.',
    applies: isObj(doc) && doc.restartRequired === true
      ? 'Zmiana zadziała po ponownym uruchomieniu urządzenia.'
      : 'Zmiany działają od razu, bez restartu.',
  };
}

// A failed PATCH: the field the device named (invalid_value + field), else a form-level text.
export function settingsError(status, body, retryAfterS, labels = SETTINGS_LABEL) {
  const code = errorCode(body);
  const f = isObj(body) && isObj(body.error) ? body.error.field : null;
  const field = typeof f === 'string' && Object.hasOwn(labels, f) ? f : null;
  if (code === 'invalid_value' && field) {
    return { field, text: `${labels[field]}: wartość odrzucona przez urządzenie.` };
  }
  if (status === 409 && code === 'conflict') {
    return { field: null, text: 'Ustawienia zmieniono w międzyczasie (menu urządzenia lub inne okno). Sprawdź i zapisz ponownie.' };
  }
  return { field: null, text: errorText(status, body, retryAfterS) };
}

// --- display settings (M5c) ----------------------------------------------------------------
// The keys of PATCH /api/v2/settings edited by the "Wyświetlacz" form. The same keys are edited
// by the local MENU (Wyświetlacz) - one store, the revision guards against silent overwrites.
export const DISPLAY_KEYS = ['brightness', 'scrollSpeed', 'scrollPauseDs', 'returnTimeoutS'];

export const DISPLAY_LABEL = {
  brightness: 'Jasność podświetlenia',
  scrollSpeed: 'Prędkość przewijania',
  scrollPauseDs: 'Pauza przewijania',
  returnTimeoutS: 'Czas powrotu',
};

const DISPLAY_FALLBACK = {
  brightness: [5, 100], scrollSpeed: [10, 120], scrollPauseDs: [0, 100], returnTimeoutS: [0, 120],
};

// Inputs (strings) -> typed values. The pause is entered in seconds with at most one decimal
// ("1,5" or "1.5") and sent in tenths of a second (scrollPauseDs).
export function readDisplayForm(raw) {
  const num = (v) => (typeof v === 'string' && /^\d{1,3}$/.test(v.trim()) ? Number(v.trim()) : null);
  const ds = (v) => {
    if (typeof v !== 'string') return null;
    const m = /^(\d{1,2})(?:[.,](\d))?$/.exec(v.trim());
    return m ? Number(m[1]) * 10 + Number(m[2] ?? 0) : null;
  };
  return {
    brightness: num(raw.brightness), scrollSpeed: num(raw.scrollSpeed), scrollPauseDs: ds(raw.scrollPause),
    returnTimeoutS: num(raw.returnTimeoutS),
  };
}

// Tenths of a second -> the text of the pause field ("1,5").
export const pauseText = (ds) => (Number.isInteger(ds) ? `${Math.floor(ds / 10)},${ds % 10}` : '');

export function validateDisplay(values, doc) {
  const errors = {};
  const lim = isObj(doc) && isObj(doc.limits) ? doc.limits : {};
  for (const k of DISPLAY_KEYS) {
    const [lo, hi] = isObj(lim[k]) ? [lim[k].min, lim[k].max] : DISPLAY_FALLBACK[k];
    const v = values[k];
    if (Number.isInteger(v) && v >= lo && v <= hi) continue;
    errors[k] = k === 'scrollPauseDs'
      ? `Podaj czas ${pauseText(lo)}–${pauseText(hi)} s (co 0,1 s).`
      : `Podaj liczbę ${lo}–${hi}.`;
  }
  return errors;
}

export function displayHints(values) {
  return {
    brightness: 'Podświetlenie panelu w procentach (5–100 %). Zmiana widoczna od razu; to samo ustawienie co ' +
      'MENU → Wyświetlacz → Jasność.',
    scrollSpeed: 'Prędkość przewijania długich tytułów i nazw (piksele na sekundę).',
    scrollPauseDs: 'Postój tekstu przed i po każdym przebiegu przewijania.',
    returnTimeoutS: values.returnTimeoutS === 0
      ? 'Bez automatycznego powrotu: ekran podrzędny (lista, głośność, MENU) zostaje do zamknięcia.'
      : 'Po tylu sekundach bez akcji ekran wraca do odtwarzacza (0 = bez powrotu).',
    applies: 'Zmiany działają od razu, bez restartu.',
  };
}

// --- local input (M5c; PUT /api/v2/config/hardware {input}, applied after a restart) ---------

export const INPUT_CHOICES = [
  ['ec11', 'EC11', 'Enkoder obrotowy z przyciskiem (KEY) oraz przycisk POWER.'],
  ['buttons3', 'Buttons3', 'Trzy przyciski zamiast enkodera (A = obrót w lewo, B = obrót w prawo, KEY = klik) oraz przycisk POWER.'],
  ['input_none', 'Brak', 'Enkoder i KEY wyłączone; działa tylko przycisk POWER. Sterowanie z WWW.'],
];

// The input id the form starts from: the stored choice, else what runs now (auto = default).
export function inputCurrent(config) {
  if (!isObj(config)) return null;
  return config.stored?.input ?? config.effective?.input ?? null;
}

// Choices offered: the known ids available in the catalog of this image, in a fixed order.
export function inputChoices(catalog) {
  const ok = new Set(isObj(catalog) && Array.isArray(catalog.items)
    ? catalog.items.filter((it) => it.category === 'input' && it.available).map((it) => it.id) : []);
  return INPUT_CHOICES.filter(([id]) => ok.has(id)).map(([id, label, text]) => ({ id, label, text }));
}

// What happens after a restart, compared with what runs now.
export function inputStateText(config) {
  if (!isObj(config)) return '';
  const name = (id) => INPUT_CHOICES.find((c) => c[0] === id)?.[1] ?? '—';
  const now = name(config.effective?.input);
  const next = name(inputCurrent(config));
  return config.restartRequired && now !== next
    ? `Teraz działa: ${now}. Po ponownym uruchomieniu: ${next}.`
    : `Teraz działa: ${now}.`;
}

// --- stations -----------------------------------------------------------------------------

const utf8 = (s) => new TextEncoder().encode(s).length;

export function validateStation(name, url, limits = { nameMaxBytes: 64, urlMaxBytes: 256 }) {
  const errors = {};
  if (typeof name !== 'string' || name.length === 0 || name !== name.trim() || utf8(name) > limits.nameMaxBytes ||
      /[\u0000-\u001f\u007f-\u009f]/.test(name)) {
    errors.name = `Nazwa: 1–${limits.nameMaxBytes} bajtów, bez znaków sterujących i spacji na brzegach.`;
  }
  if (typeof url !== 'string' || !/^https?:\/\/[^\s]+$/i.test(url) || url.length > limits.urlMaxBytes ||
      /[^\x21-\x7e]/.test(url)) {
    errors.url = `Adres: http:// lub https://, najwyżej ${limits.urlMaxBytes} znaków ASCII.`;
  } else if (/^https?:\/\/[^/?#]*@/i.test(url)) {
    errors.url = 'Adres nie może zawierać loginu ani hasła (użytkownik:hasło@).';
  }
  return errors;
}

const STATION_FIELD = {
  invalid_name: 'name', invalid_url: 'url', url_credentials: 'url', duplicate_url: 'url',
};

export function stationError(status, body, retryAfterS) {
  const code = errorCode(body);
  return { field: STATION_FIELD[code] ?? null, text: errorText(status, body, retryAfterS) };
}

// A URL shown to the administrator: scheme, host and path; the query (it may carry a token) is
// replaced by "?…". The full address is only in the edit form.
// M4d: the search field, checked like the device does (search/search_query.h).
export const SEARCH_QUERY_MAX_BYTES = 80;
export function searchQueryProblem(q) {
  const t = typeof q === 'string' ? q.replace(/\s+/g, ' ').trim() : '';
  if (!t) return 'Wpisz nazwę stacji.';
  // eslint-disable-next-line no-control-regex
  if (/[\u0000-\u0008\u000a-\u001f\u007f-\u009f]/.test(q)) return 'Bez znaków sterujących.';
  if (new TextEncoder().encode(t).length > SEARCH_QUERY_MAX_BYTES) return 'Najwyżej 80 bajtów (krótsza nazwa).';
  return null;
}

// Host (and port) of a result URL for display only - never a link.
export function urlHost(url) {
  if (typeof url !== 'string') return '';
  const m = /^https?:\/\/([^/?#]+)/i.exec(url);
  return m ? m[1].toLowerCase() : '';
}

export function displayUrl(url) {
  if (typeof url !== 'string') return '';
  const q = url.search(/[?#]/);
  return q >= 0 ? `${url.slice(0, q)}?…` : url;
}
