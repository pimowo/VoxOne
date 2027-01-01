// Polish texts and formatters of the panel (M4c). Pure functions, no DOM (tested under Node).
// Everything shown comes from the device; nothing here invents a state.

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isInt = (v) => Number.isInteger(v);

// Audio service states (firmware/audio/audio_engine.cpp). "Live" = a stream is wanted.
export const LIVE_STATES = new Set(['connecting', 'playing', 'retrying', 'waiting_network']);
export const isLive = (audio) => isObj(audio) && LIVE_STATES.has(audio.state);

const STATE = {
  idle: 'Zatrzymane',
  connecting: 'Łączenie…',
  playing: 'Gra',
  retrying: 'Ponowna próba',
  waiting_network: 'Czekam na sieć',
  error: 'Błąd odtwarzania',
};

const AUDIO_ERROR = {
  bad_url: 'Nieprawidłowy adres strumienia.',
  no_network: 'Brak sieci.',
  connect_failed: 'Nie udało się połączyć ze stacją.',
  http_status: 'Serwer stacji odrzucił połączenie',
  unsupported_content: 'Adres nie prowadzi do strumienia audio.',
  unsupported: 'Nieobsługiwany format strumienia.',
  timeout: 'Stacja nie odpowiada.',
  stream_ended: 'Strumień się zakończył.',
  stalled: 'Strumień się zatrzymał.',
  retries_exhausted: 'Wyczerpano próby połączenia.',
  tls: 'Odrzucono certyfikat serwera HTTPS',
  time_unavailable: 'Brak aktualnego czasu — połączenie HTTPS czeka na synchronizację zegara.',
};

// GEN2-27: why a TLS certificate was refused (audio.tls, firmware/net/tls_policy.cpp).
const TLS_REASON = {
  cert_untrusted: 'niezaufany wystawca',
  cert_name_mismatch: 'nazwa nie pasuje do adresu',
  cert_expired: 'certyfikat wygasł',
  cert_not_yet_valid: 'certyfikat jeszcze nieważny',
  cert_bad_date: 'błędna data certyfikatu',
};

// One line describing what the audio service does (never "Gra" unless the device says playing).
export function audioStateText(audio) {
  if (!isObj(audio)) return '—';
  const base = STATE[audio.state] ?? '—';
  if (audio.state === 'retrying') {
    const left = isInt(audio.retryInMs) && audio.retryInMs > 0 ? ` za ${Math.ceil(audio.retryInMs / 1000)} s` : '';
    const n = isInt(audio.retries) && isInt(audio.maxRetries) ? ` (${audio.retries}/${audio.maxRetries})` : '';
    return `${base}${left}${n}`;
  }
  return base;
}

// The reason of an error/retry in plain language, or '' when there is none.
export function audioErrorText(audio) {
  if (!isObj(audio) || !['retrying', 'error', 'waiting_network'].includes(audio.state)) return '';
  const code = audio.error === 'retries_exhausted' && audio.cause && audio.cause !== 'none' ? audio.cause : audio.error;
  let text = AUDIO_ERROR[code] ?? '';
  if (code === 'http_status' && isInt(audio.httpStatus) && audio.httpStatus > 0) text += ` (HTTP ${audio.httpStatus}).`;
  else if (code === 'http_status') text += '.';
  else if (code === 'tls') text += TLS_REASON[audio.tls] ? ` (${TLS_REASON[audio.tls]}).` : '.';
  if (audio.error === 'retries_exhausted') text = `${AUDIO_ERROR.retries_exhausted} ${text}`.trim();
  return text;
}

export function bitrateText(bps) {
  if (!isInt(bps) || bps <= 0) return '';
  return `${Math.round(bps / 1000)} kb/s`;
}

export function sampleRateText(hz) {
  if (!isInt(hz) || hz <= 0) return '';
  return `${(hz / 1000).toLocaleString('pl-PL', { maximumFractionDigits: 1 })} kHz`;
}

export function uptimeText(s) {
  if (!isInt(s) || s < 0) return '';
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  if (d > 0) return `${d} d ${h} h ${m} min`;
  if (h > 0) return `${h} h ${m} min`;
  return `${m} min ${s % 60} s`;
}

export function bytesText(n) {
  if (!isInt(n) || n <= 0) return '';
  if (n >= 1024 * 1024) return `${(n / (1024 * 1024)).toLocaleString('pl-PL', { maximumFractionDigits: 1 })} MB`;
  return `${(n / 1024).toLocaleString('pl-PL', { maximumFractionDigits: 1 })} KB`;
}

export function rssiText(dbm) {
  if (!isInt(dbm)) return '';
  const q = dbm >= -60 ? 'dobry' : dbm >= -70 ? 'średni' : 'słaby';
  return `${dbm} dBm (${q})`;
}

export const NETWORK = {
  online: 'połączono', connecting: 'łączenie', retrying: 'ponawianie połączenia', unconfigured: 'nieskonfigurowana',
  provisioning_ap: 'tryb konfiguracji (AP)', off: 'wyłączona', host: 'host testowy', failed: 'błąd',
};

// Connection to the device (the WebSocket), shown in the header.
export const LINK = {
  connecting: { text: 'Łączenie…', cls: 'wait' },
  live: { text: 'Na żywo', cls: 'ok' },
  reconnecting: { text: 'Ponowne łączenie…', cls: 'wait' },
  offline: { text: 'Brak połączenia', cls: 'bad' },
};

// REST errors (GEN2_API.md) -> Polish text. Field errors also name the field (forms.mjs).
const ERRORS = {
  invalid_credentials: 'Nieprawidłowe dane logowania.',
  rate_limited: 'Zbyt wiele nieudanych prób. Spróbuj ponownie później.',
  setup_code_invalid: 'Nieprawidłowy kod z wyświetlacza.',
  setup_unavailable: 'Kod wygasł lub został zablokowany. Uruchom urządzenie ponownie, aby dostać nowy kod.',
  already_configured: 'Konto administratora już istnieje.',
  weak_password: 'Hasło nie spełnia wymagań (co najmniej 10 znaków, najwyżej 128 bajtów, bez znaków sterujących).',
  unauthenticated: 'Sesja wygasła. Zaloguj się ponownie.',
  csrf_invalid: 'Sesja wymaga odświeżenia. Zaloguj się ponownie.',
  origin_mismatch: 'Żądanie odrzucone (inne pochodzenie strony).',
  setup_required: 'Najpierw utwórz konto administratora.',
  invalid_value: 'Niedozwolona wartość.',
  invalid_request: 'Niepoprawne żądanie.',
  invalid_json: 'Niepoprawne żądanie.',
  storage_failed: 'Zapis nie powiódł się; poprzednie ustawienia pozostały bez zmian.',
  storage_unavailable: 'Pamięć danych urządzenia jest niedostępna.',
  no_media: 'Nie ma czego wznowić — wybierz stację z listy.',
  no_selection: 'Wybór już się zamknął (zatwierdzony, anulowany albo minął czas).',
  no_stations: 'Lista stacji jest pusta — dodaj stację w „Moich stacjach”.',
  unsupported_for_source: 'Aktywne źródło tego nie obsługuje (VoxOneBT nie ma listy stacji — najpierw wybierz Radio).',
  bt_not_connected: 'Żaden telefon nie jest połączony z VoxOneBT.',
  source_not_active: 'Home Assistant nie jest aktywnym źródłem — najpierw je wybierz.',
  ha_unavailable: 'Źródło Home Assistant nie działa w tej konfiguracji.',
  bt_unavailable: 'Moduł VoxOneBT nie odpowiada albo jest niezgodny.',
  source_unavailable: 'To źródło nie jest dostępne (moduł nie został wykryty).',
  source_busy: 'Trwa przełączanie źródła. Spróbuj za chwilę.',
  sources_unavailable: 'Wybór źródła nie działa w tej konfiguracji.',
  unsupported_in_output_mode: 'W trybie LINE poziom jest stały — głośność i MUTE są niedostępne.',
  busy: 'Urządzenie jest zajęte. Spróbuj za chwilę.',
  server_busy: 'Urządzenie jest zajęte. Spróbuj za chwilę.',
  audio_unavailable: 'Usługa audio jest niedostępna w tej konfiguracji.',
  station_not_found: 'Tej stacji już nie ma na liście.',
  station_in_use: 'Ta stacja gra lub czeka na odtworzenie — najpierw ją zatrzymaj (STOP).',
  stations_full: 'Lista jest pełna (najwyżej 64 stacje).',
  duplicate_url: 'Stacja z tym adresem już jest na liście.',
  invalid_name: 'Nazwa: 1–64 bajty, bez znaków sterujących i spacji na brzegach.',
  invalid_url: 'Adres: http:// lub https://, najwyżej 256 znaków ASCII.',
  url_credentials: 'Adres nie może zawierać loginu ani hasła (użytkownik:hasło@).',
  invalid_position: 'Niepoprawna pozycja.',
  invalid_volume: 'Głośność: 0–100.',
  invalid_action: 'Nieznane polecenie.',
  payload_too_large: 'Za dużo danych w żądaniu.',
  not_found: 'Nie znaleziono.',
  // M4d: station search (GEN2_API.md "Wyszukiwarka stacji").
  invalid_query: 'Wpisz nazwę stacji: 1–80 bajtów tekstu, bez znaków sterujących.',
  search_busy: 'Trwa poprzednie wyszukiwanie — poczekaj na jego wynik.',
  search_rate_limited: 'Za często — odczekaj chwilę przed kolejnym wyszukiwaniem.',
  search_not_found: 'Wyniki już wygasły (nowe wyszukiwanie, restart lub upływ czasu). Wyszukaj ponownie.',
  search_running: 'Wyszukiwanie jeszcze trwa.',
  result_not_found: 'Tego wyniku już nie ma. Wyszukaj ponownie.',
  upstream_tls: 'Nie udało się bezpiecznie połączyć z katalogiem stacji: certyfikat TLS nie przeszedł weryfikacji. Połączenie odrzucone.',
  time_unavailable: 'Urządzenie nie ma jeszcze aktualnego czasu (SNTP), więc nie może sprawdzić certyfikatu. Wyszukiwanie jest zablokowane — spróbuj za chwilę.',
  insufficient_memory: 'Urządzenie ma teraz za mało pamięci na bezpieczne połączenie. Spróbuj później.',
  upstream_too_large: 'Odpowiedź katalogu stacji jest za duża. Zawęź wyszukiwanie.',
  upstream_bad_response: 'Katalog stacji odpowiedział niepoprawnie. Spróbuj ponownie.',
  upstream_timeout: 'Katalog stacji nie odpowiedział na czas. Spróbuj ponownie.',
  upstream_unavailable: 'Katalog stacji jest nieosiągalny (sprawdź dostęp urządzenia do internetu).',
};

export const NETWORK_ERROR = 'Brak połączenia z urządzeniem. Sprawdź sieć i spróbuj ponownie.';

export function errorCode(body) {
  return isObj(body) && isObj(body.error) && typeof body.error.code === 'string' ? body.error.code : null;
}

export function errorText(status, body, retryAfterS = null) {
  if (status === 0) return NETWORK_ERROR;
  const code = errorCode(body);
  let text = (code && ERRORS[code]) || `Błąd urządzenia (HTTP ${status}).`;
  if (['rate_limited', 'busy', 'search_busy', 'search_rate_limited'].includes(code) && isInt(retryAfterS) &&
      retryAfterS > 0) {
    text += ` Odczekaj ${retryAfterS} s.`;
  }
  return text;
}
