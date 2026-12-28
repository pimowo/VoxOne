// "Wyszukaj" (M4d): station search in the Radio Browser directory through the device
// (GET /api/v2/stations/search: start, then poll the search id). The device talks to the
// directory over verified HTTPS; this page never contacts it. Results are shown as text only;
// "Odtwórz" switches the radio to a result without saving it (a temporary station), "Dodaj"
// saves it in "Moje stacje" through the device's station validation. Nothing is kept after
// logout or a reload.
import { el, iconButton, setText, show } from './dom.mjs';
import { searchQueryProblem, urlHost, SEARCH_QUERY_MAX_BYTES } from './forms.mjs';
import { searchRows } from './model.mjs';
import { errorText } from './texts.mjs';

const POLL_FALLBACK_MS = 400;
const CLIENT_LIMIT_MS = 30000;  // the device ends a search within its own deadline (12 s)

export function createSearch({ rest, toast }) {
  let state = {};
  let search = null;      // last finished search answer { search, results }
  let running = null;     // { gen, id, query }; id is null until the device answers the start
  let gen = 0;
  let played = null;      // { searchId, index } of the last "Odtwórz" on a result not saved
  let changes = null;
  let rowMsg = new Map(); // index -> text
  let adding = new Set();
  const ui = {};

  function status(text, cls = 'muted') {
    ui.status.className = `form-msg ${cls}`;
    setText(ui.status, text);
    ui.status.hidden = !text;
  }

  function busy(on) {
    ui.go.disabled = on;
    show(ui.cancel, on);
    ui.form.setAttribute('aria-busy', on ? 'true' : 'false');
  }

  async function poll(g, id, query) {
    const t0 = Date.now();
    for (;;) {
      const r = await rest.get(`/api/v2/stations/search?id=${id}`);
      if (g !== gen) return;  // cancelled or superseded
      if (r.status === 202) {
        if (Date.now() - t0 > CLIENT_LIMIT_MS) {
          finish(g);
          status('Urządzenie nie podało wyniku na czas. Spróbuj ponownie.', 'error-text');
          return;
        }
        const ms = Number.isInteger(r.data?.pollMs) ? r.data.pollMs : POLL_FALLBACK_MS;
        await new Promise((res) => setTimeout(res, ms));
        if (g !== gen) return;
        continue;
      }
      finish(g);
      if (!r.ok) {
        if (r.status !== 401) status(errorText(r.status, r.data, r.retryAfterS), 'error-text');
        return;
      }
      search = r.data;
      rowMsg = new Map();
      const n = Array.isArray(search.results) ? search.results.length : 0;
      status(n === 0 ? `Brak wyników dla „${query}”.` : `Wyniki dla „${query}”: ${n}${n >= (search.limits?.maxResults ?? 20) ? ' (pierwsze 20)' : ''}.`);
      render();
      return;
    }
  }

  function finish(g) {
    if (g === gen) {
      running = null;
      busy(false);
    }
  }

  async function submit(ev) {
    ev.preventDefault();
    const raw = ui.q.value;
    const problem = searchQueryProblem(raw);
    ui.q.setAttribute('aria-invalid', problem ? 'true' : 'false');
    if (problem) {
      status(problem, 'error-text');
      ui.q.focus();
      return;
    }
    const query = raw.replace(/\s+/g, ' ').trim();
    const g = ++gen;
    running = { gen: g, id: null, query };  // "Anuluj" is shown from now on: it must work before the first answer too
    busy(true);
    status('Szukam w katalogu stacji…');
    const country = ui.country.value;
    const r = await rest.get(`/api/v2/stations/search?q=${encodeURIComponent(query)}${country ? `&country=${country}` : ''}`);
    if (g !== gen) return;  // cancelled or superseded while the start was in flight
    if (r.status === 202 && Number.isInteger(r.data?.search?.id)) {
      running = { gen: g, id: r.data.search.id, query };
      await poll(g, r.data.search.id, query);
      return;
    }
    finish(g);
    if (r.ok) {  // finished before the first answer
      search = r.data;
      rowMsg = new Map();
      status(`Wyniki dla „${query}”: ${search.results?.length ?? 0}.`);
      render();
    } else if (r.status !== 401) {
      status(errorText(r.status, r.data, r.retryAfterS), 'error-text');
    }
  }

  function cancel() {
    if (!running) return;
    gen += 1;  // the poll loop stops; the device finishes the request within its deadline
    running = null;
    busy(false);
    status('Anulowano. Urządzenie kończy rozpoczęte zapytanie w tle (najwyżej kilkanaście sekund).');
    ui.q.focus();
  }

  let refreshSeq = 0;  // only the newest refresh is applied (answers can arrive out of order)
  async function refresh() {  // saved marks after a list change (this or another window)
    const id = search?.search?.id;
    if (!Number.isInteger(id) || running) return;
    const seq = ++refreshSeq;
    const r = await rest.get(`/api/v2/stations/search?id=${id}`);
    if (seq !== refreshSeq) return;
    if (r.ok && r.data?.search?.id === id && search?.search?.id === id) {
      search = r.data;
      render();
    }
  }

  async function play(row) {
    const id = search?.search?.id;
    rowMsg.delete(row.index);
    const r = await rest.post('/api/v2/playback', { action: 'play', searchId: id, result: row.index });
    if (!r.ok) {
      rowMsg.set(row.index, errorText(r.status, r.data, r.retryAfterS));
    } else {
      played = r.data?.temporary ? { searchId: id, index: row.index } : null;
      if (r.data?.result === 'unchanged') toast('Ta stacja już gra — bez ponownego łączenia.');
      else if (r.data?.temporary) toast(`Słuchasz bez zapisu: ${r.data.temporary.name}`);
      else toast(`Uruchamiam: ${r.data?.station?.name ?? row.name} (z Moich stacji)`);
    }
    render();
  }

  async function add(row) {
    const id = search?.search?.id;
    rowMsg.delete(row.index);
    adding.add(row.index);
    render();
    const r = await rest.post('/api/v2/stations', { searchId: id, result: row.index });
    adding.delete(row.index);
    if (r.ok && Number.isInteger(r.data?.id)) {
      ++refreshSeq;  // a refresh sent before this add must not clear the new mark
      const res = search?.results?.find((x) => x.index === row.index);
      if (res) res.stationId = r.data.id;
      toast(`Dodano „${row.name}” do Moich stacji.`);
    } else if (r.data?.error?.code === 'duplicate_url') {
      await refresh();
      rowMsg.set(row.index, errorText(r.status, r.data));
    } else {
      rowMsg.set(row.index, errorText(r.status, r.data, r.retryAfterS));
    }
    render();
  }

  // --- DOM ----------------------------------------------------------------------------------

  function build(panel) {
    ui.q = el('input', { type: 'search', id: 'search-q', autocomplete: 'off', spellcheck: false, maxLength: SEARCH_QUERY_MAX_BYTES,
      enterKeyHint: 'search', placeholder: 'np. jazz, Trójka, rock', 'aria-describedby': 'search-status' });
    ui.country = el('select', { id: 'search-country' },
      el('option', { value: '', text: 'Wszystkie kraje' }), el('option', { value: 'PL', text: 'Polska' }));
    ui.go = el('button', { type: 'submit', class: 'primary', id: 'search-go', text: 'Szukaj' });
    ui.cancel = el('button', { type: 'button', id: 'search-cancel', text: 'Anuluj', hidden: true, onclick: cancel });
    ui.form = el('form', { class: 'search-form', id: 'search-form', role: 'search', novalidate: true, onsubmit: submit },
      el('label', { class: 'field search-q' }, el('span', { text: 'Nazwa stacji' }), ui.q),
      el('label', { class: 'field' }, el('span', { text: 'Kraj' }), ui.country),
      el('div', { class: 'row-actions' }, ui.go, ui.cancel));
    ui.status = el('p', { class: 'form-msg muted', id: 'search-status', role: 'status', 'aria-live': 'polite', hidden: true });
    ui.list = el('ul', { class: 'stations results', id: 'search-results', 'aria-label': 'Wyniki wyszukiwania' });
    panel.replaceChildren(
      el('div', { class: 'card' }, ui.form, ui.status, ui.list,
        el('p', { class: 'hint', text: 'Wyniki pochodzą z katalogu Radio Browser; urządzenie łączy się z nim wyłącznie przez HTTPS ze sprawdzonym certyfikatem. „Odtwórz” przełącza radio na wynik bez zapisywania go. „Dodaj” zapisuje stację w „Moich stacjach”.' })));
  }

  function row(r) {
    const marks = el('span', { class: 'st-marks' },
      r.playing ? el('span', { class: 'mark on', text: 'GRA' }) : null,
      r.starting ? el('span', { class: 'mark sel', text: 'ŁĄCZENIE' }) : null,
      r.failed ? el('span', { class: 'mark err', text: 'BŁĄD' }) : null,
      r.savedId !== null ? el('span', { class: 'mark sel', text: 'ZAPISANA' }) : null,
      r.hls ? el('span', { class: 'mark', text: 'HLS' }) : null);
    const host = urlHost(r.url);
    const main = el('div', { class: 'st-main' },
      el('span', { class: 'st-name', text: r.name }),
      r.meta ? el('span', { class: 'st-meta', text: r.meta }) : null,
      host ? el('span', { class: 'st-url', text: host, title: host }) : null, marks,
      rowMsg.has(r.index) ? el('span', { class: 'field-error', role: 'alert', text: rowMsg.get(r.index) }) : null);
    const isAdding = adding.has(r.index);
    const addBtn = r.savedId !== null
      ? el('button', { type: 'button', 'data-act': 'add', disabled: true, text: 'Zapisana', title: 'Ta stacja jest już w Moich stacjach' })
      : el('button', { type: 'button', 'data-act': 'add', disabled: isAdding, 'aria-label': `Dodaj do Moich stacji: ${r.name}`,
        text: isAdding ? 'Dodawanie…' : 'Dodaj', onclick: () => add(r) });
    const actions = el('div', { class: 'st-actions' },
      iconButton('play', `Odtwórz ${r.name}`, { class: 'icon-only', 'data-act': 'play', onclick: () => play(r) }), addBtn);
    return el('li', { dataset: { result: String(r.index) }, class: r.playing ? 'is-playing' : null }, main, actions);
  }

  function render() {
    if (!ui.list) return;
    const p = played && played.searchId === search?.search?.id ? played.index : null;
    const rows = searchRows(search?.results, state, p);
    const focusedAct = document.activeElement?.dataset?.act;
    const focusedIdx = document.activeElement?.closest?.('[data-result]')?.dataset.result;
    ui.list.replaceChildren(...rows.map(row));
    if (focusedAct && focusedIdx !== undefined) {
      ui.list.querySelector(`[data-result="${focusedIdx}"] [data-act="${focusedAct}"]`)?.focus();
    }
    show(ui.list, rows.length > 0);
  }

  return {
    build,
    focus() { ui.q?.focus(); },
    update(next) {
      state = next;
      const ch = next.stations?.changes;
      if (Number.isInteger(ch) && ch !== changes) {
        const first = changes === null;
        changes = ch;
        if (!first) refresh();
      }
      render();
    },
    clear() {  // logout: no results or URLs left in the page
      gen += 1;
      search = null;
      running = null;
      played = null;
      rowMsg = new Map();
      adding = new Set();
      if (ui.list) ui.list.replaceChildren();
      if (ui.q) ui.q.value = '';
    },
  };
}
