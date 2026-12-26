// REST client of the panel. The session cookie is HttpOnly (never visible here); the CSRF token
// lives only in this object's memory (from GET /api/v2/auth/session or the login answer).
// Nothing goes to localStorage, sessionStorage, cookies set by script or the URL.
// A network failure is reported as status 0 (texts.mjs: NETWORK_ERROR).

export function createRest(fetchImpl = (...a) => fetch(...a)) {
  let csrf = null;
  let onUnauthenticated = null;

  async function call(method, path, body) {
    const headers = { Accept: 'application/json' };
    if (body !== undefined) headers['Content-Type'] = 'application/json';
    if (csrf && method !== 'GET') headers['X-CSRF-Token'] = csrf;
    let r;
    try {
      r = await fetchImpl(path, {
        method, headers, credentials: 'same-origin', cache: 'no-store',
        body: body === undefined ? undefined : JSON.stringify(body),
      });
    } catch {
      return { ok: false, status: 0, data: null, retryAfterS: null };
    }
    let data = null;
    try { data = await r.json(); } catch { data = null; }
    const retry = Number.parseInt(r.headers?.get?.('Retry-After') ?? '', 10);
    const res = { ok: r.ok, status: r.status, data, retryAfterS: Number.isInteger(retry) ? retry : null };
    const code = data?.error?.code;
    if (onUnauthenticated && path !== '/api/v2/auth/login' &&
        (r.status === 401 || code === 'csrf_invalid' || code === 'setup_required')) {
      onUnauthenticated(res);
    }
    return res;
  }

  return {
    get: (path) => call('GET', path),
    post: (path, body) => call('POST', path, body),
    patch: (path, body) => call('PATCH', path, body),
    put: (path, body) => call('PUT', path, body),
    del: (path) => call('DELETE', path),
    setCsrf(token) { csrf = typeof token === 'string' ? token : null; },
    hasCsrf: () => csrf !== null,
    onUnauthenticated(fn) { onUnauthenticated = fn; },
  };
}
