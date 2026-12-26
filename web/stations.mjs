// "Moje stacje" (M4c; M4d: a tab of the "Stacje" section): the saved list from GET /api/v2/stations (administrator only: URLs),
// add / edit / delete / move up-down (PATCH position) / play. Marks come from device state
// (GRA only for state=playing, WYBÓR = the device's pending selection). Nothing disappears
// before the device confirms (409 station_in_use keeps the row).
import { el, icon, iconButton, setText, show } from './dom.mjs';
import { displayUrl, stationError, validateStation } from './forms.mjs';
import { stationRows } from './model.mjs';
import { errorText } from './texts.mjs';

export function createStations({ rest, toast }) {
  let state = {};
  let list = null;          // last GET/POST/PATCH/DELETE answer (with URLs)
  let changes = null;       // stations.changes seen in the feed
  let loading = null;
  let stale = false;        // a change or a local write happened while a GET was on the way
  let editing = null;       // null = closed, 0 = new station, id = edit
  let confirmDelete = null; // id waiting for "Potwierdź"
  let rowMsg = new Map();   // id -> error text shown in the row
  const ui = {};

  // One GET at a time. A newer change (feed) or a local write while it is on the way makes its
  // answer stale: it is dropped and the list is fetched again, so an older answer never wins
  // over a newer state (L0, VOX-GEN2-16: a GET answered before an edit arrived after it).
  async function load() {
    if (loading) {
      stale = true;
      return loading;
    }
    stale = false;
    loading = rest.get('/api/v2/stations').then((r) => {
      loading = null;
      if (stale) return load();
      if (r.ok) list = r.data;
      else if (r.status !== 401) setText(ui.msg, errorText(r.status, r.data, r.retryAfterS));
      render();
      return undefined;
    });
    return loading;
  }

  function adopt(r) {
    if (r.ok && r.data && Array.isArray(r.data.list?.stations)) list = r.data.list;
    else if (r.ok && Array.isArray(r.data?.stations)) list = r.data;
    else return;
    if (loading) stale = true;  // a GET sent before this write must not overwrite it
  }

  // --- form ---------------------------------------------------------------------------------

  function openForm(id) {
    editing = id;
    const st = id ? list?.stations?.find((s) => s.id === id) : null;
    ui.name.value = st ? st.name : '';
    ui.url.value = st ? st.url : '';
    fieldError('name', '');
    fieldError('url', '');
    setText(ui.formMsg, '');
    setText(ui.formTitle, id ? 'Edytuj stację' : 'Nowa stacja');
    ui.save.lastChild.textContent = id ? 'Zapisz' : 'Dodaj';
    render();
    ui.name.focus();
  }

  function closeForm() {
    editing = null;
    ui.name.value = '';
    ui.url.value = '';  // the URL may hold a token: not kept in the DOM
    render();
    ui.add.focus();
  }

  function fieldError(field, text) {
    const input = field === 'name' ? ui.name : ui.url;
    const box = field === 'name' ? ui.nameErr : ui.urlErr;
    input.setAttribute('aria-invalid', text ? 'true' : 'false');
    box.textContent = text;
    show(box, Boolean(text));
  }

  async function submit(ev) {
    ev.preventDefault();
    const name = ui.name.value;
    const url = ui.url.value.trim();
    const local = validateStation(name, url, list?.limits ?? undefined);
    fieldError('name', local.name ?? '');
    fieldError('url', local.url ?? '');
    if (local.name || local.url) return;
    ui.save.disabled = true;
    setText(ui.formMsg, editing ? 'Zapisywanie…' : 'Dodawanie…');
    const id = editing;
    let body;
    if (id) {
      const st = list?.stations?.find((s) => s.id === id);
      body = {};
      if (!st || name !== st.name) body.name = name;
      if (!st || url !== st.url) body.url = url;
      if (Object.keys(body).length === 0) {
        ui.save.disabled = false;
        closeForm();
        return;
      }
    }
    const r = id ? await rest.patch(`/api/v2/stations/${id}`, body) : await rest.post('/api/v2/stations', { name, url });
    ui.save.disabled = false;
    if (!r.ok) {
      const e = stationError(r.status, r.data, r.retryAfterS);
      if (e.field) fieldError(e.field, e.text);
      setText(ui.formMsg, e.field ? '' : e.text);
      ui.formMsg.className = 'form-msg error-text';
      return;
    }
    adopt(r);
    toast(id ? (r.data?.appliesOnNextPlay ? 'Zapisano. Nowy adres zadziała od następnego odtworzenia.' : 'Zapisano.')
      : `Dodano „${name}”.`);
    closeForm();
  }

  // --- row actions --------------------------------------------------------------------------

  async function play(id) {
    rowMsg.delete(id);
    const r = await rest.post('/api/v2/playback', { action: 'play', stationId: id });
    if (!r.ok) rowMsg.set(id, errorText(r.status, r.data, r.retryAfterS));
    else if (r.data?.result === 'unchanged') toast('Ta stacja już gra — bez ponownego łączenia.');
    else toast(`Uruchamiam: ${r.data?.station?.name ?? ''}`);
    render();
  }

  async function move(id, position) {
    const r = await rest.patch(`/api/v2/stations/${id}`, { position });
    if (!r.ok) rowMsg.set(id, errorText(r.status, r.data, r.retryAfterS));
    else adopt(r);
    render();  // keeps the focus on the same arrow of the same station
  }

  async function remove(id) {
    confirmDelete = null;
    const r = await rest.del(`/api/v2/stations/${id}`);
    if (!r.ok) rowMsg.set(id, errorText(r.status, r.data, r.retryAfterS));
    else {
      adopt(r);
      toast('Usunięto stację.');
    }
    render();
  }

  // --- DOM ----------------------------------------------------------------------------------

  function build(section) {
    ui.count = el('span', { class: 'muted', id: 'stations-count' });
    ui.add = el('button', { type: 'button', id: 'station-add', class: 'primary', onclick: () => openForm(0) },
      icon('plus'), el('span', { text: 'Dodaj stację' }));
    ui.name = el('input', { type: 'text', id: 'station-name', autocomplete: 'off', spellcheck: false, maxLength: 64,
      'aria-describedby': 'station-name-error' });
    ui.url = el('input', { type: 'url', id: 'station-url', autocomplete: 'off', spellcheck: false, maxLength: 256,
      inputMode: 'url', placeholder: 'https://…', 'aria-describedby': 'station-url-error' });
    ui.nameErr = el('p', { class: 'field-error', id: 'station-name-error', hidden: true });
    ui.urlErr = el('p', { class: 'field-error', id: 'station-url-error', hidden: true });
    ui.save = el('button', { type: 'submit', class: 'primary', id: 'station-save' }, icon('check'), el('span', { text: 'Dodaj' }));
    ui.formTitle = el('h3', { text: 'Nowa stacja' });
    ui.formMsg = el('p', { class: 'form-msg', id: 'station-form-msg', role: 'status' });
    ui.form = el('form', { class: 'card', id: 'station-form', novalidate: true, onsubmit: submit },
      ui.formTitle,
      el('div', { class: 'station-form' },
        el('label', { class: 'field' }, el('span', { text: 'Nazwa' }), ui.name, ui.nameErr),
        el('label', { class: 'field' }, el('span', { text: 'Adres strumienia (URL)' }), ui.url, ui.urlErr),
        el('div', { class: 'row-actions' }, ui.save,
          el('button', { type: 'button', id: 'station-cancel', onclick: closeForm, text: 'Anuluj' }))),
      ui.formMsg,
      el('p', { class: 'hint', text: 'Adres widzi tylko zalogowany administrator. Logowanie w adresie (użytkownik:hasło@) jest odrzucane.' }));
    ui.list = el('ul', { class: 'stations', id: 'stations', 'aria-label': 'Moje stacje' });
    ui.empty = el('p', { class: 'muted', id: 'stations-empty', text: 'Lista jest pusta. Dodaj pierwszą stację przyciskiem „Dodaj stację”.' });
    ui.msg = el('p', { class: 'form-msg error-text', role: 'alert' });
    section.replaceChildren(
      el('div', { class: 'section-head' }, el('h3', { id: 'h-mine', text: 'Moje stacje' }), ui.count, ui.add),
      ui.form,
      el('div', { class: 'card' }, ui.list, ui.empty, ui.msg,
        el('p', { class: 'hint', text: '„Odtwórz” to jawny wybór stacji: przełącza od razu. Kolejność zmienisz strzałkami.' })));
  }

  function row(r) {
    const marks = el('span', { class: 'st-marks' },
      r.playing ? el('span', { class: 'mark on', text: 'GRA' }) : null,
      r.starting ? el('span', { class: 'mark sel', text: 'ŁĄCZENIE' }) : null,
      r.failed ? el('span', { class: 'mark err', text: 'BŁĄD' }) : null,
      r.selected ? el('span', { class: 'mark sel', text: 'WYBÓR' }) : null,
      r.hls ? el('span', { class: 'mark', text: 'HLS' }) : null);
    const main = el('div', { class: 'st-main' },
      el('span', { class: 'st-name', text: r.name }),
      el('span', { class: 'st-url', text: displayUrl(r.url), title: displayUrl(r.url) }), marks,
      rowMsg.has(r.id) ? el('span', { class: 'field-error', role: 'alert', text: rowMsg.get(r.id) }) : null);
    let actions;
    if (confirmDelete === r.id) {
      actions = el('div', { class: 'st-confirm' },
        el('span', { class: 'muted', text: 'Usunąć?' }),
        el('button', { type: 'button', class: 'danger', 'data-act': 'confirm-delete', onclick: () => remove(r.id), text: 'Usuń' }),
        el('button', { type: 'button', 'data-act': 'keep', onclick: () => { confirmDelete = null; render(); }, text: 'Zostaw' }));
    } else {
      actions = el('div', { class: 'st-actions' },
        iconButton('play', `Odtwórz ${r.name}`, { class: 'icon-only', 'data-act': 'play', onclick: () => play(r.id) }),
        iconButton('up', `Przesuń wyżej: ${r.name}`, { class: 'icon-only', 'data-act': 'up', disabled: r.first,
          onclick: () => move(r.id, r.index - 1) }),
        iconButton('down', `Przesuń niżej: ${r.name}`, { class: 'icon-only', 'data-act': 'down', disabled: r.last,
          onclick: () => move(r.id, r.index + 1) }),
        iconButton('edit', `Edytuj ${r.name}`, { class: 'icon-only', 'data-act': 'edit', onclick: () => openForm(r.id) }),
        iconButton('trash', `Usuń ${r.name}`, { class: 'icon-only danger', 'data-act': 'delete',
          onclick: () => { confirmDelete = r.id; rowMsg.delete(r.id); render(); } }));
    }
    return el('li', { dataset: { station: String(r.id) },
      class: [r.playing ? 'is-playing' : '', r.selected ? 'is-selected' : ''].join(' ').trim() || null }, main, actions);
  }

  function render() {
    if (!ui.list) return;
    const rows = stationRows(list, state);
    const focusedAct = document.activeElement?.dataset?.act;
    const focusedId = document.activeElement?.closest?.('[data-station]')?.dataset.station;
    ui.list.replaceChildren(...rows.map(row));
    if (focusedAct && focusedId) {
      ui.list.querySelector(`[data-station="${focusedId}"] [data-act="${focusedAct}"]`)?.focus();
    }
    show(ui.empty, list !== null && rows.length === 0);
    show(ui.form, editing !== null);
    show(ui.add, editing === null);
    const max = list?.limits?.maxStations;
    setText(ui.count, list ? `${rows.length}${Number.isInteger(max) ? ` / ${max}` : ''}` : '');
    ui.add.disabled = Boolean(list && Number.isInteger(max) && rows.length >= max);
  }

  return {
    build,
    load,
    update(next) {
      state = next;
      const ch = next.stations?.changes;
      if (Number.isInteger(ch) && ch !== changes) {  // another window (or this one) changed the list
        const first = changes === null;
        changes = ch;
        if (!first || list === null) load();
      }
      render();
    },
    clear() {  // logout: no URLs left in the DOM
      list = null;
      changes = null;
      editing = null;
      rowMsg = new Map();
      if (ui.list) ui.list.replaceChildren();
      if (ui.url) ui.url.value = '';
    },
  };
}
