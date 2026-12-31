// "Sprzęt": the capability catalog with availability (GET /api/v2/catalog) and the hardware keys
// writable over the network (PUT /api/v2/config/hardware, one key per request, after a restart):
// audio_out (M2c) and, M5c, the local input mode (input: EC11 / Buttons3 / Brak).
// restartRequired is always shown.
import { audioChoices, restartText } from './auth.mjs';
import { el, setText, show } from './dom.mjs';
import { inputChoices, inputCurrent, inputStateText } from './forms.mjs';
import { errorCode, errorText } from './texts.mjs';
import { buildModel, validateCatalog, validateConfig } from './view.mjs';

export function createHardware({ rest }) {
  let catalog = null;
  let config = null;
  let shownKey = '';
  const ui = {};
  // The input form: `inBase` = the choice the form was built from; with an unsaved choice a
  // change from another window is announced, and saving over it needs a second press.
  let inBase = null;
  let inDirty = false;
  let inOverwrite = false;

  const inputPicked = () => ui.inForm?.querySelector('input[name="input"]:checked')?.value ?? null;

  function inMessage(text, cls = 'muted') {
    ui.inMsg.className = `form-msg ${cls}`;
    ui.inMsg.textContent = text;
  }

  function inError(text) {
    setText(ui.inErr, text);
    show(ui.inErr, Boolean(text));
  }

  function inRebase() {
    inBase = inputCurrent(config);
    inDirty = false;
    inOverwrite = false;
    show(ui.inNotice, false);
    inError('');
    const choices = inputChoices(catalog);
    ui.inChoices.replaceChildren(...choices.map((c) => el('label', {},
      el('input', { type: 'radio', name: 'input', value: c.id, checked: c.id === inBase, onchange: inChanged,
        'aria-describedby': `input-desc-${c.id}` }),
      el('span', { class: 'choice-text' }, el('span', { text: c.label }),
        el('small', { id: `input-desc-${c.id}`, text: c.text })))));
    ui.inSave.disabled = true;
  }

  function inChanged() {
    inDirty = inputPicked() !== null && inputPicked() !== inBase;
    inOverwrite = false;
    ui.inSave.disabled = !inDirty;
  }

  function inRender(prev) {
    if (!ui.inForm || !catalog || !config) return;
    ui.inForm.hidden = !config.writable || !config.writableKeys.includes('input') || inputChoices(catalog).length === 0;
    setText(ui.inState, inputStateText(config));
    const now = inputCurrent(config);
    if (!inDirty) {
      if (inBase !== now || ui.inChoices.childElementCount === 0) inRebase();
      return;
    }
    if (prev && inputCurrent(prev) !== now) {
      setText(ui.inNoticeText, 'Inne okno zmieniło tryb wejścia. Twój niezapisany wybór został; ' +
        'zapis wymaga potwierdzenia albo „Wczytaj z urządzenia”.');
      show(ui.inNotice, true);
    }
  }

  async function inSave(ev) {
    ev.preventDefault();
    inError('');
    const picked = inputPicked();
    if (!inputChoices(catalog).some((c) => c.id === picked)) {
      inError('Wybierz tryb wejścia.');
      return;
    }
    const remote = inputCurrent(config);
    if (remote !== inBase && remote !== picked && !inOverwrite) {
      inOverwrite = true;
      setText(ui.inNoticeText, 'Tryb wejścia zmieniono w innym oknie. Kliknij „Zapisz” jeszcze raz, aby nadpisać, ' +
        'albo „Wczytaj z urządzenia”.');
      show(ui.inNotice, true);
      return;
    }
    ui.inSave.disabled = true;
    inMessage('Zapisywanie…');
    const r = await rest.put('/api/v2/config/hardware', { input: picked });
    if (!r.ok) {
      const text = errorText(r.status, r.data, r.retryAfterS);
      if (errorCode(r.data) === 'invalid_value') inError(`Tryb wejścia: ${text}`);
      inMessage(`${errorCode(r.data) === 'invalid_value' ? '' : `${text} `}Nic nie zostało zmienione.`, 'error-text');
      ui.inSave.disabled = false;
      return;
    }
    if (r.data?.config && validateConfig(r.data.config).length === 0) config = r.data.config;
    inDirty = false;
    inRebase();
    render(true);
    inMessage(restartText(r.data), 'ok-text');
  }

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
    ui.inChoices = el('div', { class: 'choice stack', role: 'radiogroup', id: 'set-input', 'aria-labelledby': 'label-input' });
    ui.inErr = el('p', { class: 'field-error', id: 'err-input', role: 'alert', hidden: true });
    ui.inState = el('p', { class: 'muted', id: 'input-state' });
    ui.inMsg = el('p', { class: 'form-msg', id: 'input-msg', role: 'status' });
    ui.inSave = el('button', { type: 'submit', class: 'primary', id: 'input-save', text: 'Zapisz', disabled: true });
    ui.inNoticeText = el('p', {});
    ui.inNotice = el('div', { class: 'notice', id: 'input-notice', role: 'status', hidden: true }, ui.inNoticeText,
      el('div', { class: 'row-actions' }, el('button', { type: 'button', id: 'input-reload', text: 'Wczytaj z urządzenia',
        onclick: () => { inRebase(); inMessage(''); } })));
    ui.inForm = el('form', { class: 'card settings', id: 'input-form', novalidate: true, onsubmit: inSave, hidden: true,
      'aria-labelledby': 'h-input' },
    el('h3', { id: 'h-input', text: 'Wejście lokalne' }), ui.inNotice,
    el('div', { class: 'setting', id: 'setting-input' }, el('span', { class: 'legend', id: 'label-input', text: 'Tryb wejścia' }),
      ui.inChoices, ui.inErr,
      el('p', { class: 'hint', id: 'hint-input', text: 'Przycisk POWER działa zawsze, w każdym trybie. ' +
        '„Brak” wyłącza enkoder i KEY — urządzenie obsługuje się wtedy przyciskiem POWER i przez WWW.' })),
    ui.inState, el('div', { class: 'row-actions' }, ui.inSave), ui.inMsg,
    el('p', { class: 'hint', text: 'Zmiana działa po ponownym uruchomieniu (urządzenie nie restartuje się samo).' }));
    ui.catalog = el('div', { id: 'catalog', class: 'section' });
    section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: 'h-hardware', text: 'Sprzęt' })),
      ui.form, ui.inForm, ui.catalog);
  }

  function render(force = false, prev = null) {
    if (!ui.select || !catalog || !config) return;
    inRender(prev);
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
        const prev = config;
        config = state.config;
        render(false, prev);
      }
    },
  };
}
