// User settings forms: "Audio" (M4c) and "Wyświetlacz" (M5c). Both PATCH /api/v2/settings with
// only the keys of their own form the user changed, in one request (the device applies all or
// nothing), with the revision of the newest document seen (409 conflict instead of a silent
// overwrite). A form starts from the device's settings ("base"); while it has no unsaved change
// it follows the device (WebSocket). With unsaved changes a change from another window or the
// local MENU is announced, and a key changed on both sides needs an explicit choice.
// Current volume and MUTE belong to the Pilot, not here.
import { el, setText, show } from './dom.mjs';
import {
  DISPLAY_KEYS, DISPLAY_LABEL, displayHints, pauseText, readDisplayForm, readSettingsForm, remoteChanges,
  SETTINGS_KEYS, SETTINGS_LABEL, settingsConflicts, settingsError, settingsHints, settingsPatch, validateDisplay,
  validateSettings,
} from './forms.mjs';

// spec: { id (DOM prefix), heading, headingId, keys, labels, read(ui), fill(ui, s), validate,
//         hints(ui, values, doc), fields(ui, setting, changed), extra(ui) }
function createSettingsForm({ rest }, spec) {
  let doc = null;     // last settings document (feed or PATCH answer)
  let base = null;    // doc.settings the form was built from
  let dirty = false;
  let overwrite = false;
  const ui = {};
  const { id, keys, labels } = spec;
  const listing = (ks) => ks.map((k) => labels[k]).join(', ');

  function setting(key, label, control, extra = null) {
    ui[`${key}Hint`] = el('p', { class: 'hint', id: `hint-${key}` });
    ui[`${key}Err`] = el('p', { class: 'field-error', id: `err-${key}`, role: 'alert', hidden: true });
    ui[`${key}Label`] = el('span', { class: 'legend', id: `label-${key}`, text: label });
    return el('div', { class: 'setting', id: `setting-${key}` }, ui[`${key}Label`], control, extra, ui[`${key}Hint`],
      ui[`${key}Err`]);
  }

  const values = () => spec.read(ui);

  function fieldError(k, text) {
    setText(ui[`${k}Err`], text);
    show(ui[`${k}Err`], Boolean(text));
    const input = ui[`${k}Input`];
    if (input) {
      if (text) input.setAttribute('aria-invalid', 'true');
      else input.removeAttribute('aria-invalid');
    }
  }

  function clearErrors() {
    for (const k of keys) fieldError(k, '');
  }

  function changed(ev) {
    spec.sync?.(ui, ev);
    const v = values();
    dirty = base !== null && Object.keys(settingsPatch(base, v, keys)).length > 0;
    overwrite = false;
    hints(v);
  }

  function hints(v) {
    spec.hints(ui, v, doc);
    ui.save.disabled = !dirty;
    ui.reset.disabled = !dirty;
  }

  function rebase(next) {
    base = { ...next.settings };
    dirty = false;
    overwrite = false;
    spec.fill(ui, base);
    clearErrors();
    show(ui.notice, false);
    hints(values());
  }

  async function submit(ev) {
    ev.preventDefault();
    if (!doc || !base) return;
    clearErrors();
    const v = values();
    const local = spec.validate(v, doc);
    if (Object.keys(local).length) {
      for (const [k, t] of Object.entries(local)) fieldError(k, t);
      setMsg('Popraw zaznaczone pola.', true);
      return;
    }
    const conflicts = settingsConflicts(base, doc.settings, v, keys);
    if (conflicts.length && !overwrite) {
      overwrite = true;
      showNotice(`Inne okno albo menu urządzenia zmieniło też: ${listing(conflicts)}. ` +
        'Kliknij „Zapisz” jeszcze raz, aby nadpisać, albo „Wczytaj z urządzenia”.');
      return;
    }
    const patch = settingsPatch(base, v, keys);
    if (Object.keys(patch).length === 0) return;
    // M5b: the revision of the newest document this form was reconciled with; a change saved in
    // between (local menu, another window) answers 409 instead of being overwritten.
    if (Number.isInteger(doc.revision)) patch.revision = doc.revision;
    ui.save.disabled = true;
    setMsg('Zapisywanie…');
    const r = await rest.patch('/api/v2/settings', patch);
    if (!r.ok) {
      const e = settingsError(r.status, r.data, r.retryAfterS, labels);
      if (e.field) fieldError(e.field, e.text);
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
    ui.noticeText = el('p', {});
    ui.notice = el('div', { class: 'notice', id: `${id}-notice`, role: 'status', hidden: true }, ui.noticeText,
      el('div', { class: 'row-actions' },
        el('button', { type: 'button', id: `${id}-reload`, onclick: () => { if (doc) rebase(doc); setMsg(''); },
          text: 'Wczytaj z urządzenia' })));
    ui.save = el('button', { type: 'submit', class: 'primary', id: `${id}-save`, text: 'Zapisz', disabled: true });
    ui.reset = el('button', { type: 'button', id: `${id}-reset`, text: 'Cofnij zmiany', disabled: true,
      onclick: () => { if (doc) rebase(doc); setMsg(''); } });
    ui.msg = el('p', { class: 'form-msg', id: `${id}-msg`, role: 'status' });
    ui.applies = el('p', { class: 'hint', id: `${id}-applies` });
    ui.form = el('form', { class: 'card settings', id: `${id}-form`, novalidate: true, onsubmit: submit,
      'aria-labelledby': spec.headingId },
    ui.notice, ...spec.fields(ui, setting, changed),
    el('div', { class: 'row-actions' }, ui.save, ui.reset), ui.msg, ui.applies);
    ui.waiting = el('p', { class: 'muted', text: 'Czekam na ustawienia z urządzenia…' });
    section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: spec.headingId, text: spec.heading })),
      ui.waiting, ui.form, ...(spec.extra ? spec.extra(ui) : []));
    show(ui.form, false);
  }

  return {
    build,
    update(state) {
      spec.state?.(ui, state);
      const next = state.settings;
      if (!next || !next.settings || !ui.form) return;
      const first = doc === null;
      const prev = doc;
      doc = next;
      show(ui.waiting, false);
      show(ui.form, true);
      if (first || !dirty) {
        if (first || remoteChanges(base, next.settings, keys).length) rebase(next);
        return;
      }
      if (prev && prev.settings) {
        const moved = remoteChanges(prev.settings, next.settings, keys);
        if (moved.length) {
          showNotice(`Inne okno albo menu urządzenia zmieniło: ${listing(moved)}. ` +
            'Twoje niezapisane zmiany zostały; zapis wyśle tylko pola zmienione tutaj.');
        }
      }
    },
    clear() { doc = null; base = null; dirty = false; },
  };
}

// A number field with a slider (both kept in step); ui[`${key}Input`] is the number input.
function levelField(ui, key, { min, max, step, unit }, changed) {
  ui[`${key}Range`] = el('input', { type: 'range', id: `set-${key}-range`, min, max, step, oninput: changed,
    'aria-labelledby': `label-${key}` });
  ui[`${key}Input`] = el('input', { type: 'number', id: `set-${key}`, min, max, step, inputMode: 'numeric',
    oninput: changed, 'aria-labelledby': `label-${key}`, 'aria-describedby': `hint-${key} err-${key}` });
  return el('div', { class: 'level-row' }, ui[`${key}Range`],
    el('span', { class: 'level-val' }, ui[`${key}Input`], unit ? el('span', { class: 'unit', text: unit }) : null));
}

function syncLevel(ui, key, ev) {
  const range = ui[`${key}Range`];
  const input = ui[`${key}Input`];
  if (!range || !input) return;
  if (ev?.target === range) input.value = range.value;
  if (ev?.target === input && /^\d{1,3}$/.test(input.value)) range.value = input.value;
}

// --- Audio (M4c) ---------------------------------------------------------------------------

export function createSettings(ctx) {
  const radios = (name, options, changed) => el('div', { class: 'choice', role: 'radiogroup', id: `set-${name}`,
    'aria-labelledby': `label-${name}` },
  options.map(([value, label]) => el('label', {},
    el('input', { type: 'radio', name, value, onchange: changed }), el('span', { text: label }))));
  return createSettingsForm(ctx, {
    id: 'settings',
    heading: 'Audio',
    headingId: 'h-audio',
    keys: SETTINGS_KEYS,
    labels: SETTINGS_LABEL,
    validate: validateSettings,
    read(ui) {
      const pick = (name) => ui.form.querySelector(`input[name="${name}"]:checked`)?.value ?? null;
      return readSettingsForm({
        maxVolume: ui.maxVolumeInput.value, outputMode: pick('outputMode'), startupMode: pick('startupMode'),
        startupVolume: ui.startupVolumeInput.value, encoderMode: pick('encoderMode'),
      });
    },
    fill(ui, s) {
      ui.maxVolumeInput.value = String(s.maxVolume);
      ui.maxVolumeRange.value = String(s.maxVolume);
      ui.startupVolumeInput.value = String(s.startupVolume);
      for (const name of ['outputMode', 'startupMode', 'encoderMode']) {
        for (const r of ui.form.querySelectorAll(`input[name="${name}"]`)) r.checked = r.value === s[name];
      }
    },
    sync(ui, ev) { syncLevel(ui, 'maxVolume', ev); },
    hints(ui, values, doc) {
      const h = settingsHints(values, doc);
      setText(ui.maxVolumeLabel, h.maxVolumeLabel);
      ui.maxVolumeRange.setAttribute('aria-label', h.maxVolumeLabel);
      ui.maxVolumeInput.setAttribute('aria-label', `${h.maxVolumeLabel} (liczba)`);
      for (const k of SETTINGS_KEYS) setText(ui[`${k}Hint`], h[k]);
      ui.startupVolumeInput.disabled = values.startupMode === 'last';
      setText(ui.applies, h.applies);
    },
    fields(ui, setting, changed) {
      ui.maxVolumeRange = el('input', { type: 'range', id: 'set-maxVolume-range', min: '1', max: '100', step: '1',
        oninput: changed });
      ui.maxVolumeInput = el('input', { type: 'number', id: 'set-maxVolume', min: '1', max: '100', step: '1',
        inputMode: 'numeric', oninput: changed });
      ui.startupVolumeInput = el('input', { type: 'number', id: 'set-startupVolume', min: '0', max: '100', step: '1',
        inputMode: 'numeric', oninput: changed, 'aria-labelledby': 'label-startupVolume' });
      return [
        setting('maxVolume', 'Maksymalna głośność', el('div', { class: 'level-row' }, ui.maxVolumeRange,
          el('span', { class: 'level-val' }, ui.maxVolumeInput))),
        setting('outputMode', 'Tryb wyjścia',
          radios('outputMode', [['local', 'Lokalne (regulacja)'], ['line', 'LINE (stały poziom)']], changed)),
        setting('startupMode', 'Głośność po starcie', radios('startupMode', [['fixed', 'Stała'], ['last', 'Ostatnia']], changed)),
        setting('startupVolume', 'Głośność stała po starcie', ui.startupVolumeInput),
        setting('encoderMode', 'Tryb enkodera',
          radios('encoderMode', [['volume', 'Głośność'], ['navigation', 'Nawigacja']], changed)),
      ];
    },
  });
}

// --- Wyświetlacz (M5c) ---------------------------------------------------------------------

const PANEL_NAME = {
  st7796s_480x320: 'ST7796S 480×320 (kolorowy TFT)',
};

// Which panels the settings act on (from the configuration document: effective display).
export function displaySupportText(config) {
  const id = config?.effective?.display ?? null;
  if (id && PANEL_NAME[id]) {
    return `Ten wyświetlacz: ${PANEL_NAME[id]} — obsługuje jasność podświetlenia, prędkość i pauzę przewijania ` +
      'oraz czas powrotu.';
  }
  if (id === null) return 'Brak wyświetlacza w tej konfiguracji: ustawienia zapisują się, ale nie mają widocznego efektu.';
  return 'Ten wyświetlacz nie jest jeszcze obsługiwany przez to oprogramowanie; ustawienia zapiszą się na później.';
}

export function createDisplay(ctx) {
  return createSettingsForm(ctx, {
    id: 'display',
    heading: 'Wyświetlacz',
    headingId: 'h-display',
    keys: DISPLAY_KEYS,
    labels: DISPLAY_LABEL,
    validate: validateDisplay,
    read(ui) {
      return readDisplayForm({
        brightness: ui.brightnessInput.value, scrollSpeed: ui.scrollSpeedInput.value,
        scrollPause: ui.scrollPauseDsInput.value, returnTimeoutS: ui.returnTimeoutSInput.value,
      });
    },
    fill(ui, s) {
      for (const k of ['brightness', 'scrollSpeed']) {
        ui[`${k}Input`].value = String(s[k]);
        ui[`${k}Range`].value = String(s[k]);
      }
      ui.scrollPauseDsInput.value = pauseText(s.scrollPauseDs);
      ui.returnTimeoutSInput.value = String(s.returnTimeoutS);
    },
    sync(ui, ev) {
      syncLevel(ui, 'brightness', ev);
      syncLevel(ui, 'scrollSpeed', ev);
    },
    hints(ui, values) {
      const h = displayHints(values);
      for (const k of DISPLAY_KEYS) setText(ui[`${k}Hint`], h[k]);
      setText(ui.applies, h.applies);
    },
    fields(ui, setting, changed) {
      ui.scrollPauseDsInput = el('input', { type: 'text', id: 'set-scrollPauseDs', inputMode: 'decimal',
        autocomplete: 'off', spellcheck: 'false', maxLength: 4, oninput: changed, 'aria-labelledby': 'label-scrollPauseDs',
        'aria-describedby': 'hint-scrollPauseDs err-scrollPauseDs' });
      ui.returnTimeoutSInput = el('input', { type: 'number', id: 'set-returnTimeoutS', min: '0', max: '120', step: '1',
        inputMode: 'numeric', oninput: changed, 'aria-labelledby': 'label-returnTimeoutS',
        'aria-describedby': 'hint-returnTimeoutS err-returnTimeoutS' });
      return [
        setting('brightness', 'Jasność podświetlenia',
          levelField(ui, 'brightness', { min: '5', max: '100', step: '5', unit: '%' }, changed)),
        setting('scrollSpeed', 'Prędkość przewijania',
          levelField(ui, 'scrollSpeed', { min: '10', max: '120', step: '10', unit: 'px/s' }, changed)),
        setting('scrollPauseDs', 'Pauza przewijania', el('span', { class: 'level-val' }, ui.scrollPauseDsInput,
          el('span', { class: 'unit', text: 's' }))),
        setting('returnTimeoutS', 'Czas powrotu', el('span', { class: 'level-val' }, ui.returnTimeoutSInput,
          el('span', { class: 'unit', text: 's' }))),
      ];
    },
    extra(ui) {
      ui.support = el('p', { class: 'hint', id: 'display-support' });
      setText(ui.support, 'Czekam na konfigurację urządzenia…');
      return [
        el('section', { class: 'card', id: 'display-panels', 'aria-labelledby': 'h-display-panels' },
          el('h3', { id: 'h-display-panels', text: 'Obsługiwane panele' }), ui.support,
          el('p', { class: 'hint', text: 'Panele OLED (SSD1322, SSD1306, SSD1309, SH1106, CH1116G) są planowane; ' +
            'po ich dodaniu te same ustawienia zadziałają w zakresie, jaki panel pozwala.' })),
        el('section', { class: 'card soon-card', id: 'display-soon', 'aria-labelledby': 'h-display-soon' },
          el('h3', { id: 'h-display-soon' }, 'Wizualizacja ', el('em', { class: 'soon-badge', text: 'wkrótce' })),
          el('label', { class: 'choice-disabled' },
            el('input', { type: 'checkbox', id: 'display-spectrum', disabled: true, 'aria-describedby': 'display-spectrum-hint' }),
            el('span', { text: 'Analizator widma (Spectrum)' })),
          el('p', { class: 'hint', id: 'display-spectrum-hint',
            text: 'Jeszcze niedostępne w tym oprogramowaniu. Ekran odtwarzacza pokazuje wskaźnik VU.' })),
      ];
    },
    state(ui, state) {
      if (ui.support && state.config && typeof state.config === 'object') {
        setText(ui.support, displaySupportText(state.config));
      }
    },
  });
}
