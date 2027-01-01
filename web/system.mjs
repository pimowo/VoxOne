// "System" (M4c, read only): what the device already reports — firmware, build, board, uptime,
// memory, network (WebSocket `system` section; IP and chip from GET /api/v2/system). A field
// without data is not shown. No OTA, restart or factory reset here (WWW-081/082 later); Wi-Fi is
// the "Sieć" section (M4e).
import { el } from './dom.mjs';
import { bytesText, NETWORK, rssiText, uptimeText } from './texts.mjs';

export function createSystem({ rest }) {
  let info = null;  // GET /api/v2/system
  let state = {};
  const ui = {};

  async function load() {
    const r = await rest.get('/api/v2/system');
    if (r.ok) info = r.data;
    render();
  }

  function build(section) {
    ui.dl = el('dl', { class: 'kv', id: 'system-info' });
    section.replaceChildren(el('div', { class: 'section-head' }, el('h2', { id: 'h-system', text: 'System' })),
      el('div', { class: 'card' }, ui.dl),
      el('p', { class: 'hint', text: 'Aktualizacja i restart z panelu pojawią się w kolejnych wersjach. Wi-Fi: sekcja Sieć.' }));
  }

  function rows() {
    const s = state.system ?? {};
    const net = s.network ?? info?.network ?? {};
    const heap = s.heap ?? info?.heap ?? {};
    const out = [
      ['Firmware', s.firmware ?? info?.firmware],
      ['Build', s.build ?? info?.build],
      ['Płyta', s.board ?? info?.board],
      ['Układ', info?.chip && info.chip !== 'host' ? info.chip : null],
      ['Czas pracy', uptimeText(s.uptimeS ?? info?.uptimeS)],
      ['Wolna pamięć', heap.free > 0 ? `${bytesText(heap.free)} (minimum ${bytesText(heap.min)})` : null],
      ['PSRAM', bytesText(info?.psramBytes)],
      ['Sieć', NETWORK[net.state] ?? net.state],
      ['Adres IP', info?.network?.ip],
      ['Sygnał Wi-Fi', rssiText(net.rssi)],
    ];
    return out.filter(([, v]) => typeof v === 'string' && v !== '');
  }

  function render() {
    if (!ui.dl) return;
    ui.dl.replaceChildren(...rows().flatMap(([k, v]) => [el('dt', { text: k }), el('dd', { text: v })]));
  }

  return {
    build,
    load,
    update(next) { state = next; render(); },
    footer() {
      const s = state.system ?? info ?? {};
      return s.firmware ? `VoxOne · firmware ${s.firmware} (${s.build ?? '?'}) · ${s.board ?? ''}`.trim() : 'VoxOne';
    },
  };
}
