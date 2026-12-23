// "Sprzęt" page: fetches API v2 and renders it with DOM APIs only (no innerHTML).
import { buildModel, stateLines, validateCatalog, validateConfig, validateSystem } from './view.mjs';

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

async function getJson(path) {
  const r = await fetch(path, { headers: { Accept: 'application/json' } });
  if (!r.ok) throw new Error(`${path}: HTTP ${r.status}`);
  return r.json();
}

function renderState(config, system) {
  const box = document.getElementById('state');
  const grid = el('div', 'state-grid');
  for (const [k, v] of stateLines(config, system)) {
    const row = el('div');
    row.append(el('span', 'muted', `${k}: `), el('span', null, v));
    grid.append(row);
  }
  box.replaceChildren(el('h2', null, 'Stan'), grid);
  box.hidden = false;
  document.getElementById('system').textContent = `${system.product} · ${system.board} · ${system.chip}`;
}

function renderCatalog(model) {
  const root = document.getElementById('catalog');
  root.replaceChildren(...model.map((section) => {
    const card = el('section', 'card');
    card.dataset.category = section.id;
    const list = el('ul', 'items');
    for (const it of section.items) {
      const li = el('li', it.available ? 'available' : 'unavailable');
      li.dataset.id = it.id;
      li.append(el('span', 'name', it.name), el('span', 'id', it.id),
        el('span', `badge ${it.maturity}`, it.maturityLabel));
      for (const m of it.marks) li.append(el('span', 'badge mark', m));
      if (it.reason) li.append(el('span', 'why', it.reason));
      list.append(li);
    }
    card.append(el('h2', null, section.name), list);
    return card;
  }));
}

function showError(lines) {
  const box = document.getElementById('error');
  box.textContent = lines.join('\n');
  box.hidden = false;
  document.getElementById('system').textContent = 'Błąd danych z urządzenia';
}

async function main() {
  try {
    const [catalog, config, system] = await Promise.all(
      ['/api/v2/catalog', '/api/v2/config', '/api/v2/system'].map(getJson));
    const errors = [...validateCatalog(catalog), ...validateConfig(config), ...validateSystem(system)];
    if (errors.length) { showError(errors); return; }
    renderState(config, system);
    renderCatalog(buildModel(catalog, config));
    document.body.dataset.ready = 'true';
  } catch (e) {
    showError([String(e.message || e)]);
  }
}

main();
