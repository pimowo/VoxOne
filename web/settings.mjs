// "Audio" settings (M4c): PATCH /api/v2/settings with every key the user changed, in one
// request (the device applies all or nothing). The form starts from the device's settings
// ("base"); while it has no unsaved change it follows the device. With unsaved changes a change
// from another window is announced, and a key changed on both sides needs an explicit choice.
// Current volume and MUTE belong to the Pilot, not here.
import { el, setText, show } from './dom.mjs';
import {
  readSettingsForm, remoteChanges, SETTINGS_LABEL, settingsConflicts, settingsError, settingsHints, settingsPatch,
  validateSettings,
} from './forms.mjs';

export function createSettings({ rest, toast }) {
  let doc = null;     // last settings document (feed or PATCH answer)
  let base = null;    // doc.settings the form was built from
  let dirty = false;
  let overwrite = false;
  const ui = {};

  const radios = (name, options) => el('div', { class: 'choice', role: 'radiogroup', id: `set-${name}` },
    options.map(([value, label]) => el('label', {},
      el('input', { type: 'radio', name, value, onchange: changed }), el('span', { text: label }))));

  function setting(key, label, control, extra = null) {
    ui[`${key}Hint`] = el('p', { class: 'hint', id: `hint-${key}` });
    ui[`${key}Err`] = el('p', { class: 'field-error', id: `err-${key}`, role: 'alert', hidden: true });
    ui[`${key}Label`] = el('span', { class: 'legend', id: `label-${key}`, text: label });
    return el('div', { class: 'setting', id: `setting-${key}` }, ui[`${key}Label`], control, extra, ui[`${key}Hint`],
      ui[`${key}Err`]);
  }

  function raw() {
    const pick = (name) => ui.form.querySelector(`input[name="${name}"]:checked`)?.value ?? null;
    return {
      maxVolume: ui.maxVolume.value, outputMode: pick('outputMode'), startupMode: pick('startupMode'),
      startupVolume: ui.startupVolume.value, encoderMode: pick('encoderMode'),
    };
  }

  function fill(s) {
    ui.maxVolume.value = String(s.maxVolume);
    ui.maxRange.value = String(s.maxVolume);
    ui.startupVolume.value = String(s.startupVolume);
    for (const name of ['outputMode', 'startupMode', 'encoderMode']) {
      for (const r of ui.form.querySelectorAll(`input[name="${name}"]`)) r.checked = r.value === s[name];
    }
  }

  function clearErrors() {
    for (const k of Object.keys(SETTINGS_LABEL)) {
      setText(ui[`${k}Err`], '');
      show(ui[`${k}Err`], false);
    }
  }

  function changed(ev) {
    if (ev?.target === ui.maxRange) ui.maxVolume.value = ui.maxRange.value;
    if (ev?.target === ui.maxVolume && /^\d{1,3}$/.test(ui.maxVolume.value)) ui.maxRange.value = ui.maxVolume.value;
    const values = readSettingsForm(raw());
    dirty = base !== null && Object.keys(settingsPatch(base, values)).length > 0;
    overwrite = false;
    hints(values);
  }

  function hints(values) {
    const h = settingsHints(values, doc);
    setText(ui.maxVolumeLabel, h.maxVolumeLabel);
    ui.maxRange.setAttribute('aria-label', h.maxVolumeLabel);
    ui.maxVolume.setAttribute('aria-label', `${h.maxVolumeLabel} (liczba)`);
    for (const k of ['maxVolume', 'outputMode', 'startupMode', 'startupVolume', 'encoderMode']) setText(ui[`${k}Hint`], h[k]);
    ui.startupVolume.disabled = values.startupMode === 'last';
    setText(ui.applies, h.applies);
    ui.save.disabled = !dirty;
    ui.reset.disabled = !dirty;
  }

  function rebase(next) {
    base = { ...next.settings };
    dirty = false;
    overwrite = false;
    fill(base);
    clearErrors();
    show(ui.notice, false);
    hints(readSettingsForm(raw()));
  }

  async function submit(ev) {
    ev.preventDefault();
    if (!doc || !base) return;
    clearErrors();
    const values = readSettingsForm(raw());
    const local = validateSettings(values, doc);
    if (Object.keys(local).length) {
      for (const [k, t] of Object.entries(local)) { setText(ui[`${k}Err`], t); show(ui[`${k}Err`], true); }
      setMsg('Popraw zaznaczone pola.', true);
      return;
    }
    const conflicts = settingsConflicts(base, doc.settings, values);
    if (conflicts.length && !overwrite) {
      overwrite = true;
      showNotice(`Inne okno zmieniło też: ${conflicts.map((k) => SETTINGS_LABEL[k]).join(', ')}. ` +
        'Kliknij „Zapisz” jeszcze raz, aby nadpisać, albo „Wczytaj z urządzenia”.');
      return;
    }
    const patch = settingsPatch(base, values);
    if (Object.keys(patch).length === 0) return;
    // M5b: the revision of the newest document this form was reconciled with; a change saved in
    // between (local menu, another window) answers 409 instead of being overwritten.
    if (Number.isInteger(doc.revision)) patch.revision = doc.revision;
    ui.save.disabled = true;
    setMsg('Zapisywanie…');
    const r = await rest.patch('/api/v2/settings', patch);
    if (!r.ok) {
      const e = settingsError(r.status, r.data, r.retryAfterS);
      if (e.field) { setText(ui[`${e.field}Err`], e.text); show(ui[`${e.field}Err`], true); }
      setMsg(e.field ? 'Nic nie zostało zmienione.' : `${e.text} Nic nie zostało zmienione.`, true);
      ui.save.disabled = false;
      return;
    }
    if (r.data?.settings?.settings) {
      doc = r.data.settings;
      rebase(doc);
    }
    setMsg(r.data?.result === 'unchanged' ? 'Bez zmian.'
      : doc?.restartRequired ? 'Zapisano. Zmiana zadziała po ponownym uruchomieniu urządzenia.'
        : 'Zapisano. Zmiany działają od razu.', false, true);
  }

  function setMsg(text, error = false, ok = false) {
    ui.msg.textContent = text;
    ui.msg.className = `form-msg ${error ? 'error-text' : ok ? 'ok-text' : 'muted'}`;
  }

  function showNotice(text) {
    setText(ui.noticeText, text);
    show(ui.notice, true);
  }

  function build(section) {
    ui.maxRange = el('input', { type: 'range', id: 'set-maxVolume-range', min: '1', max: '100', step: '1', oninput: changed });
    ui.maxVolume = el('input', { type: 'number', id: 'set-maxVolume', min: '1', max: '100', step: '1', inputMode: 'numeric',
      oninput: changed });
    ui.startupVolume = el('input', { type: 'number', id: 'set-startupVolume', min: '0', max: '100', step: '1',
      inputMode: 'numeric', oninput: changed, 'aria-labelledby': 'label-startupVolume' });
    ui.noticeText = el('p', {});
    ui.notice = el('div', { class: 'notice', id: 'settings-notice', role: 'status', hidden: true }, ui.noticeText,
      el('div', { class: 'row-actions' },
        el('button', { type: 'button', id: 'settings-reload', onclick: () => { if (doc) rebase(doc); setMsg(''); },
          text: 'Wczytaj z urządzenia' })));
    ui.save = el('button', { type: 'submit', class: 'primary', id: 'settings-save', text: 'Zapisz', disabled: true });
    ui.reset = el('button', { type: 'button', id: 'settings-reset', text: 'Cofnij zmiany', disabled: true,
      onclick: () => { if (doc) rebase(doc); setMsg(''); } });
    ui.msg = el('p', { class: 'form-msg', id: 'settings-msg', role: 'status' });
    ui.applies = el('p', { class: 'hint', id: 'settings-applies' });
    ui.form = el('form', { class: 'card settings', id: 'settings-form', novalidate: true, onsubmit: submit },
      ui.notice,
      setting('maxVolume', 'Maksymalna głośność', el('div', { class: 'level-row' }, ui.maxRange,
        el('span', { class: 'level-val' }, ui.maxVolume))),
      setting('outputMode', 'Tryb wyjścia', radios('outputMode', [['local', 'Lokalne (regulacja)'], ['line', 'LINE (stały poziom)']])),
      setting('startupMode', 'Głośność po starcie', radios('startupMode', [['fixed', 'Stała'], ['last', 'Ostatnia']])),
      setting('startupVolume', 'Głośność stała po starcie', ui.startupVolume),
      setting('encoderMode', 'Tryb enkodera', radios('encoderMode', [['volume', 'Głośność'], ['navigation', 'Nawigacja']])),
      el('div', { class: 'row-actions' }, ui.save, ui.reset), ui.msg, ui.applies);
    ui.waiting = el('p', { class: 'muted', text: 'Czekam na ustawienia z urządzenia…' });
    section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: 'h-audio', text: 'Audio' })), ui.waiting, ui.form);
    show(ui.form, false);
  }

  return {
    build,
    update(state) {
      const next = state.settings;
      if (!next || !next.settings || !ui.form) return;
      const first = doc === null;
      const prev = doc;
      doc = next;
      show(ui.waiting, false);
      show(ui.form, true);
      if (first || !dirty) {
        if (first || remoteChanges(base, next.settings).length) rebase(next);
        return;
      }
      if (prev && prev.settings) {
        const moved = remoteChanges(prev.settings, next.settings);
        if (moved.length) {
          showNotice(`Inne okno albo urządzenie zmieniło: ${moved.map((k) => SETTINGS_LABEL[k]).join(', ')}. ` +
            'Twoje niezapisane zmiany zostały; zapis wyśle tylko pola zmienione tutaj.');
        }
      }
    },
    clear() { doc = null; base = null; dirty = false; },
  };
}
