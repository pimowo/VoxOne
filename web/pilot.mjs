// "Teraz gra" (Pilot) section and the header's now-playing/level strip (M4c).
// Displays only device state (WebSocket store); commands go to POST /api/v2/playback and stay
// "pending" until the device applies their ticket. NEXT/PREV only move the selection (UXD-019,
// UXD-038): the sound changes after "Zatwierdź".
import { el, icon, iconButton, setText, show } from './dom.mjs';
import { isPending, levelView, nowPlaying, selectionView, sourcesView, vuView } from './model.mjs';
import { errorText } from './texts.mjs';

const VOLUME_DEBOUNCE_MS = 150;

export function createPilot({ rest, toast }) {
  let state = {};
  const ui = {};
  let ticket = null;        // last command with a ticket, pending until applied
  let pendingLabel = '';
  let busy = false;         // a playback request in flight
  let volTarget = null;     // slider position chosen by the user, until the device confirms it
  let volTicket = null;
  let volTimer = null;
  let dragging = false;
  let muteTicket = null;
  let muteBusy = false;
  let sourceBusy = false;   // PUT /api/v2/sources in flight

  // --- commands ---------------------------------------------------------------------------

  async function command(body, label) {
    if (busy) return;
    busy = true;
    pendingLabel = `${label}…`;
    render();
    const r = await rest.post('/api/v2/playback', body);
    busy = false;
    if (!r.ok) {
      pendingLabel = '';
      toast(errorText(r.status, r.data, r.retryAfterS), true);
    } else if (Number.isInteger(r.data?.ticket)) {
      ticket = r.data.ticket;
      pendingLabel = `${label} — czekam na urządzenie…`;
    } else {
      pendingLabel = '';
      if (r.data?.result === 'unchanged') {
        if (body.action === 'confirm' || body.action === 'play') toast('Ta stacja już gra — bez ponownego łączenia.');
        else if (body.action === 'next') toast('To ostatnia pozycja listy.');
        else if (body.action === 'previous') toast('To pierwsza pozycja listy.');
        else if (body.action === 'stop') toast('Nic nie gra.');
      }
    }
    render();
  }

  // M4f: an explicit source choice (a phone connecting never switches, UX-SRC-006).
  async function selectSource(id) {
    if (sourceBusy) return;
    sourceBusy = true;
    render();
    const r = await rest.put('/api/v2/sources', { source: id });
    sourceBusy = false;
    if (!r.ok) toast(errorText(r.status, r.data, r.retryAfterS), true);
    render();
  }

  function sendVolume() {
    volTimer = null;
    const v = volTarget;
    if (v === null) return;
    rest.post('/api/v2/playback', { action: 'volume', volume: v }).then((r) => {
      if (!r.ok) {
        volTarget = null;
        toast(errorText(r.status, r.data, r.retryAfterS), true);
      } else if (Number.isInteger(r.data?.ticket)) {
        volTicket = r.data.ticket;
      }
      render();
    });
  }

  function onSlider(ev) {
    volTarget = Number(ev.target.value);
    if (volTimer !== null) clearTimeout(volTimer);
    volTimer = setTimeout(sendVolume, VOLUME_DEBOUNCE_MS);
    renderLevel();
  }

  async function toggleMute() {
    const lv = levelView(state);
    if (!lv.known || !lv.muteAvailable || muteBusy) return;
    muteBusy = true;
    renderLevel();
    const r = await rest.post('/api/v2/playback', { action: 'mute', muted: !lv.muted });
    muteBusy = false;
    if (!r.ok) toast(errorText(r.status, r.data, r.retryAfterS), true);
    else if (Number.isInteger(r.data?.ticket)) muteTicket = r.data.ticket;
    renderLevel();
  }

  // --- DOM --------------------------------------------------------------------------------

  function build(section) {
    ui.source = el('p', { class: 'np-source' });
    ui.sources = el('div', { class: 'row-actions sources', id: 'sources', role: 'group', 'aria-label': 'Źródło' });
    ui.station = el('p', { class: 'np-station', id: 'np-station' });
    ui.title = el('p', { class: 'np-title', id: 'np-title' });
    ui.state = el('p', { class: 'np-state', id: 'np-state' });
    ui.error = el('p', { class: 'np-error', id: 'np-error', role: 'alert' });
    ui.meta = el('div', { class: 'np-meta', id: 'np-meta' });
    ui.vuL = el('i');
    ui.vuR = el('i');
    ui.vu = el('div', { class: 'vu', id: 'vu', 'aria-hidden': 'true' },
      el('div', { class: 'vu-bar' }, ui.vuL), el('div', { class: 'vu-bar' }, ui.vuR));
    ui.prev = iconButton('prev', 'Poprzednia pozycja — przesuwa wybór', {
      id: 'btn-prev', class: 'round', onclick: () => command({ action: 'previous' }, 'Przesuwam wybór') });
    ui.play = el('button', { type: 'button', id: 'btn-play', class: 'round big primary',
      onclick: () => {
        const np = nowPlaying(state);
        if (np.bt) return np.live ? command({ action: 'pause' }, 'Pauza w telefonie') : command({ action: 'play' }, 'PLAY w telefonie');
        return np.live ? command({ action: 'stop' }, 'Zatrzymuję') : command({ action: 'play' }, 'Wznawiam');
      } });
    ui.next = iconButton('next', 'Następna pozycja — przesuwa wybór', {
      id: 'btn-next', class: 'round', onclick: () => command({ action: 'next' }, 'Przesuwam wybór') });
    ui.pending = el('p', { class: 'pending', id: 'pending', role: 'status', 'aria-live': 'polite' });

    ui.selName = el('p', { class: 'selection-name', id: 'sel-name' });
    ui.selPos = el('p', { class: 'muted', id: 'sel-pos' });
    ui.selConfirm = el('button', { type: 'button', id: 'btn-confirm', class: 'primary',
      onclick: () => command({ action: 'confirm' }, 'Przełączam') }, icon('check'), el('span', { text: 'Zatwierdź' }));
    ui.selCancel = el('button', { type: 'button', id: 'btn-cancel',
      onclick: () => command({ action: 'cancel' }, 'Anuluję wybór') }, icon('close'), el('span', { text: 'Anuluj' }));
    ui.sel = el('div', { class: 'card selection', id: 'selection', role: 'region', 'aria-label': 'Wybór stacji' },
      el('h3', { text: 'Wybrana pozycja (jeszcze nie gra)' }), ui.selName, ui.selPos,
      el('div', { class: 'row-actions' }, ui.selConfirm, ui.selCancel),
      el('p', { class: 'hint', text: 'Dźwięk zmieni się dopiero po „Zatwierdź”. Ta sama stacja, która już gra, nie łączy się od nowa.' }));

    ui.slider = el('input', { type: 'range', id: 'volume', min: '0', max: '100', step: '1',
      'aria-label': 'Głośność', oninput: onSlider });
    ui.slider.addEventListener('pointerdown', () => { dragging = true; });
    ui.slider.addEventListener('pointerup', () => { dragging = false; renderLevel(); });
    ui.slider.addEventListener('change', () => { dragging = false; renderLevel(); });
    ui.volVal = el('span', { class: 'level-val', id: 'volume-value' });
    ui.mute = el('button', { type: 'button', id: 'btn-mute', onclick: toggleMute }, icon('mute'), el('span', { text: 'MUTE' }));
    ui.mute.setAttribute('aria-label', 'MUTE (wyciszenie)');
    ui.levelLocal = el('div', { class: 'setting', id: 'level-local' },
      el('label', { class: 'legend', for: 'volume', text: 'Głośność' }),
      el('div', { class: 'level-row' }, ui.slider, ui.volVal), el('div', { class: 'row-actions' }, ui.mute),
      ui.levelHint = el('p', { class: 'hint', id: 'level-hint' }));
    ui.lineLevel = el('strong', { id: 'line-level' });
    ui.levelLine = el('div', { class: 'line-box', id: 'level-line' },
      el('strong', { text: 'LINE — stały poziom' }), ui.lineLevel,
      el('p', { class: 'hint', text: 'Regulacja głośności i MUTE są wyłączone. Poziom LINE zmienisz w sekcji „Audio”.' }));

    section.replaceChildren(
      el('div', { class: 'section-head' }, el('h2', { id: 'h-pilot', text: 'Teraz gra' })),
      el('div', { class: 'grid-2' },
        el('div', { class: 'card np' }, ui.sources, ui.source, ui.station, ui.title, ui.state, ui.error, ui.meta, ui.vu,
          el('div', { class: 'transport' }, ui.prev, ui.play, ui.next), ui.pending,
          el('p', { class: 'transport-note', text: 'Poprzednia/Następna tylko przesuwają wybór — dźwięk bez zmian do „Zatwierdź”.' })),
        el('div', { class: 'card' }, el('h3', { text: 'Poziom' }), ui.levelLocal, ui.levelLine)),
      ui.sel);
  }

  function buildHeader(box) {
    ui.hdrVal = el('span', { class: 'val', id: 'hdr-volume' });
    ui.hdrMute = iconButton('mute', 'MUTE', { id: 'hdr-mute', class: 'icon-only', onclick: toggleMute });
    ui.hdrLine = el('span', { class: 'line-tag', id: 'hdr-line', text: 'LINE — stały poziom' });
    box.replaceChildren(ui.hdrLine, ui.hdrVal, ui.hdrMute);
  }

  function renderLevel() {
    const lv = levelView(state);
    if (!ui.slider) return;
    if (volTarget !== null && volTimer === null && !dragging && !isPending(volTicket, state)) {
      volTarget = null;  // the device answered: show its value from now on
    }
    const known = lv.known;
    show(ui.levelLocal, known && !lv.line);
    show(ui.levelLine, known && lv.line);
    if (known && !lv.line) {
      if (volTarget === null && !dragging && lv.volume !== null) ui.slider.value = String(lv.volume);
      ui.slider.disabled = !lv.adjustable;
      const shown = volTarget ?? lv.volume;
      setText(ui.volVal, shown === null ? null : `${shown} %`);
      ui.volVal.classList.toggle('muted', volTarget !== null);
      ui.mute.disabled = !lv.muteAvailable || muteBusy;
      ui.mute.setAttribute('aria-pressed', String(lv.muted));
      ui.mute.classList.toggle('busy', muteBusy || isPending(muteTicket, state));
      setText(ui.levelHint,
        lv.muted ? 'MUTE włączony — zmiana głośności nie zdejmuje MUTE.'
          : lv.maxVolume !== null ? `100 % = maksymalna głośność ${lv.maxVolume} % (sekcja „Audio”).` : '');
    }
    if (known && lv.line) setText(ui.lineLevel, lv.maxVolume !== null ? `Poziom LINE: ${lv.maxVolume} %` : null);
    // header strip
    show(ui.hdrLine, known && lv.line);
    show(ui.hdrVal, known && !lv.line);
    show(ui.hdrMute, known && !lv.line);
    if (known && !lv.line) {
      setText(ui.hdrVal, lv.muted ? 'MUTE' : lv.volume !== null ? `${lv.volume} %` : null);
      ui.hdrMute.setAttribute('aria-pressed', String(lv.muted));
      ui.hdrMute.replaceChildren(icon(lv.muted ? 'mute' : 'volume'));
      ui.hdrMute.disabled = !lv.muteAvailable || muteBusy;
      ui.hdrMute.title = lv.muted ? 'Wyłącz MUTE' : 'Włącz MUTE';
      ui.hdrMute.setAttribute('aria-label', ui.hdrMute.title);
    }
  }

  function render() {
    if (!ui.station) return;
    const np = nowPlaying(state);
    setText(ui.source, np.known ? np.source : null);
    const src = sourcesView(state);
    ui.sources.replaceChildren(...src.available.map((s) => el('button', {
      type: 'button', class: s.active ? 'primary' : '', 'aria-pressed': String(s.active), 'data-source': s.id,
      disabled: sourceBusy || src.switching || !src.writable || s.active,
      onclick: () => selectSource(s.id), text: s.name })));
    show(ui.sources, src.available.length > 1);
    if (np.known && np.station) setText(ui.station, np.station);
    else setText(ui.station, np.known ? np.placeholder ?? 'Nic nie gra' : 'Brak danych z urządzenia');
    setText(ui.title, np.title ?? np.streamName ?? '');
    show(ui.title, Boolean(np.title || np.streamName));
    setText(ui.state, np.known ? np.stateText : null);
    ui.state.classList.toggle('live', Boolean(np.playing));
    setText(ui.error, np.errorText ?? '');
    show(ui.error, Boolean(np.errorText));
    ui.meta.replaceChildren(...[np.temporary ? 'Z wyszukiwania — niezapisana' : null, np.codec, np.bitrate, np.sampleRate,
      np.hls ? 'HLS' : null, np.ha && np.host ? `z ${np.host}` : null].filter(Boolean).map((t) => el('span', { class: 'tag', text: t })));
    show(ui.meta, ui.meta.childElementCount > 0);
    const vu = vuView(state);
    show(ui.vu, vu !== null);
    if (vu) {
      ui.vuL.style.setProperty('--v', vu.left.toFixed(3));
      ui.vuR.style.setProperty('--v', vu.right.toFixed(3));
    }
    // transport
    const live = Boolean(np.live);
    ui.play.replaceChildren(icon(live ? (np.bt ? 'pause' : 'stop') : 'play'));
    const playLabel = np.bt ? (live ? 'PAUZA (telefon)' : 'PLAY (telefon)') : live ? 'STOP'
      : np.ha ? 'PLAY — media przychodzą z Home Assistant' : 'PLAY — wznów ostatnią stację';
    ui.play.setAttribute('aria-label', playLabel);
    ui.play.title = playLabel;
    ui.play.dataset.action = live ? 'stop' : 'play';
    const sel = selectionView(state);
    ui.play.disabled = busy || !np.known || (!live && !np.canResume);
    // VoxOneBT has no list: NEXT/PREV are unsupported_for_source (UX-PLY-008).
    ui.prev.disabled = busy || !np.known || np.bt === true || np.noList === true || (sel.open && sel.first);
    ui.next.disabled = busy || !np.known || np.bt === true || np.noList === true || (sel.open && sel.last);
    if (ticket !== null && !isPending(ticket, state)) {
      ticket = null;
      pendingLabel = '';
    }
    ui.pending.textContent = pendingLabel || (!np.canResume && !live && np.known
      ? (np.bt ? 'Połącz telefon z VoxOneBT (Bluetooth).'
        : np.ha ? 'Home Assistant jest gotowy: media wysyła integracja VoxOneHA.' : 'Wybierz stację w „Moich stacjach”.') : '');
    // selection (pending choice, from the device)
    show(ui.sel, sel.open);
    if (sel.open) {
      setText(ui.selName, sel.name);
      setText(ui.selPos, [sel.position, sel.timeoutS > 0 ? `zamknie się samo po ${sel.timeoutS} s bez ruchu` : 'bez limitu czasu']
        .filter(Boolean).join(' · '));
      ui.selConfirm.disabled = busy;
      ui.selCancel.disabled = busy;
    }
    renderLevel();
  }

  return {
    build,
    buildHeader,
    update(next) { state = next; render(); },
    // Header strip text (station + state), shared with app.mjs.
    header() { return nowPlaying(state); },
  };
}
