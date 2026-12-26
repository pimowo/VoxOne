// "Sprzęt": the capability catalog with availability (GET /api/v2/catalog) and the one hardware
// key writable over the network, audio_out (PUT /api/v2/config/hardware, M2c). Moved from the
// previous "Sprzęt" page unchanged in behaviour; restartRequired is always shown.
import { audioChoices, restartText } from './auth.mjs';
import { el, setText } from './dom.mjs';
import { errorText } from './texts.mjs';
import { buildModel, validateCatalog, validateConfig } from './view.mjs';

export function createHardware({ rest }) {
  let catalog = null;
  let config = null;
  let shownKey = '';
  const ui = {};

  async function load() {
    const r = await rest.get('/api/v2/catalog');
    if (!r.ok) {
      setText(ui.msg, errorText(r.status, r.data, r.retryAfterS));
      return;
    }
    const errors = validateCatalog(r.data);
    if (errors.length) {
      setText(ui.msg, errors.join('; '));
      return;
    }
    catalog = r.data;
    render(true);
  }

  async function save(ev) {
    ev.preventDefault();
    ui.save.disabled = true;
    const r = await rest.put('/api/v2/config/hardware', { audio_out: ui.select.value });
    ui.save.disabled = false;
    if (!r.ok) {
      message(errorText(r.status, r.data, r.retryAfterS), 'error-text');
      return;
    }
    if (r.data?.config && validateConfig(r.data.config).length === 0) config = r.data.config;
    render(true);
    message(restartText(r.data), 'ok-text');
  }

  function message(text, cls) {
    ui.msg.className = `form-msg ${cls}`;
    ui.msg.textContent = text;
  }

  function build(section) {
    ui.select = el('select', { id: 'audio-out' });
    ui.save = el('button', { type: 'submit', class: 'primary', text: 'Zapisz' });
    ui.restart = el('p', { class: 'muted', id: 'restart' });
    ui.msg = el('p', { class: 'form-msg', id: 'hardware-message', role: 'status' });
    ui.form = el('form', { class: 'card', id: 'config-form', onsubmit: save },
      el('label', { class: 'field' }, el('span', { text: 'Wyjście audio (audio_out)' }), ui.select),
      el('div', { class: 'row-actions' }, ui.save), ui.restart, ui.msg,
      el('p', { class: 'hint', text: 'Do wyboru tylko pozycje dostępne w tym obrazie. Urządzenie nie restartuje się samo.' }));
    ui.catalog = el('div', { id: 'catalog', class: 'section' });
    section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: 'h-hardware', text: 'Sprzęt' })),
      ui.form, ui.catalog);
  }

  function render(force = false) {
    if (!ui.select || !catalog || !config) return;
    const key = JSON.stringify([config.stored, config.effective, config.restartRequired]);
    if (!force && key === shownKey) return;
    shownKey = key;
    if (document.activeElement !== ui.select) {
      ui.select.replaceChildren(...audioChoices(catalog, config).map((c) =>
        el('option', { value: c.id, selected: c.selected, text: c.name })));
    }
    setText(ui.restart, `Wymagany restart: ${config.restartRequired ? 'tak' : 'nie'}`);
    ui.form.hidden = !config.writable;
    ui.catalog.replaceChildren(...buildModel(catalog, config).map((section) => {
      const list = el('ul', { class: 'items' });
      for (const it of section.items) {
        const li = el('li', { class: it.available ? 'available' : 'unavailable', dataset: { id: it.id } },
          el('span', { class: 'name', text: it.name }), el('span', { class: 'id', text: it.id }),
          el('span', { class: `badge ${it.maturity}`, text: it.maturityLabel }),
          ...it.marks.map((m) => el('span', { class: 'badge mark', text: m })),
          it.reason ? el('span', { class: 'why', text: it.reason }) : null);
        list.append(li);
      }
      return el('section', { class: 'card', dataset: { category: section.id } }, el('h3', { text: section.name }), list);
    }));
  }

  return {
    build,
    load,
    update(state) {
      if (state.config && validateConfig(state.config).length === 0) {
        config = state.config;
        render();
      }
    },
  };
}
