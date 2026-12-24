// Pure view logic for the "Sprzęt" page: validates API v2 documents and builds a view model.
// No DOM access here (tested under Node). The catalog itself only comes from the API.

const MATURITY = {
  supported: 'Wspierane',
  experimental: 'Eksperymentalne',
  planned: 'Planowane',
};

const isStr = (v) => typeof v === 'string';
const isStrOrNull = (v) => v === null || isStr(v);
const isBool = (v) => typeof v === 'boolean';
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

export function validateCatalog(c) {
  const errors = [];
  if (!isObj(c) || c.api !== 'voxone.v2') return ['katalog: nieznany format'];
  if (!Array.isArray(c.categories) || !c.categories.every((k) => isObj(k) && isStr(k.id) && isStr(k.name))) {
    errors.push('katalog: niepoprawne kategorie');
  }
  if (!Array.isArray(c.items)) return [...errors, 'katalog: brak pozycji'];
  const ids = new Set();
  const cats = new Set(Array.isArray(c.categories) ? c.categories.map((k) => k.id) : []);
  c.items.forEach((it, i) => {
    const where = `katalog: pozycja ${i}`;
    if (!isObj(it) || !isStr(it.id) || !isStr(it.name)) { errors.push(`${where}: id/nazwa`); return; }
    if (ids.has(it.id)) errors.push(`${where}: powtórzone id ${it.id}`);
    ids.add(it.id);
    if (!cats.has(it.category)) errors.push(`${where}: nieznana kategoria`);
    if (!(it.maturity in MATURITY)) errors.push(`${where}: nieznana dojrzałość`);
    if (!isBool(it.available) || !isBool(it.default) || !isBool(it.targetDefault)) errors.push(`${where}: pola logiczne`);
    if (it.available !== (it.unavailable === null)) errors.push(`${where}: niespójna dostępność`);
    if (it.unavailable !== null && !(isObj(it.unavailable) && isStr(it.unavailable.code) && isStr(it.unavailable.text))) {
      errors.push(`${where}: powód niedostępności`);
    }
    if (it.maturity === 'planned' && it.available) errors.push(`${where}: planowane oznaczone jako dostępne`);
  });
  if (!Array.isArray(c.capabilities) || !c.capabilities.every((id) => ids.has(id))) {
    errors.push('katalog: niepoprawne capabilities');
  }
  return errors;
}

function validSelection(s) {
  return isObj(s) && ['display', 'audio_out', 'input', 'power'].every((k) => isStrOrNull(s[k])) &&
    Array.isArray(s.options) && s.options.every(isStr);
}

export function validateConfig(c) {
  if (!isObj(c) || c.api !== 'voxone.v2') return ['konfiguracja: nieznany format'];
  const errors = [];
  if (!isObj(c.load) || !isStr(c.load.status) || !isStrOrNull(c.load.reason)) errors.push('konfiguracja: stan odczytu');
  for (const k of ['stored', 'effective', 'default']) {
    if (!validSelection(c[k])) errors.push(`konfiguracja: ${k}`);
  }
  if (!isBool(c.restartRequired) || !isBool(c.writable)) errors.push('konfiguracja: flagi');
  if (!Array.isArray(c.writableKeys) || !c.writableKeys.every((k) => k === 'audio_out')) {
    errors.push('konfiguracja: writableKeys');
  }
  if (!Array.isArray(c.issues)) errors.push('konfiguracja: issues');
  return errors;
}

export function validateSystem(s) {
  if (!isObj(s) || s.api !== 'voxone.v2' || !isStr(s.board) || !isStr(s.firmware) || !isStr(s.build)) {
    return ['system: nieznany format'];
  }
  return [];
}

function selectedIds(sel) {
  return new Set([sel.display, sel.audio_out, sel.input, sel.power, ...sel.options].filter(isStr));
}

export function buildModel(catalog, config) {
  const selected = selectedIds(config.effective);
  return catalog.categories.map((cat) => ({
    id: cat.id,
    name: cat.name,
    items: catalog.items.filter((it) => it.category === cat.id).map((it) => ({
      id: it.id,
      name: it.name,
      maturity: it.maturity,
      maturityLabel: MATURITY[it.maturity],
      available: it.available,
      reason: it.unavailable ? it.unavailable.text : '',
      marks: [
        selected.has(it.id) ? 'w użyciu' : null,
        it.default ? 'domyślne' : null,
        it.targetDefault && !it.default ? 'docelowo domyślne' : null,
      ].filter(Boolean),
    })),
  }));
}

const LOAD = {
  ok: 'odczytana',
  created: 'utworzona z wartości domyślnych',
  migrated: 'przeniesiona z formatu v1 (ustawienia automatyczne)',
  migrate_failed: 'format v1 — przeniesienie nieudane, użyte ustawienia automatyczne',
  create_failed: 'brak pliku, zapis domyślnych nieudany',
  rejected: 'odrzucona — używane wartości domyślne',
  read_failed: 'błąd odczytu — używane wartości domyślne',
  storage_unavailable: 'magazyn niedostępny — wartości domyślne',
};

export function stateLines(config, system) {
  const load = LOAD[config.load.status] ?? config.load.status;
  return [
    ['Płyta', system.board],
    ['Firmware', `${system.firmware} (${system.build})`],
    ['Konfiguracja', config.load.reason ? `${load} (${config.load.reason})` : load],
    ['Restart wymagany', config.restartRequired ? 'tak' : 'nie'],
    ['Magazyn', system.storage ? system.storage.state : '?'],
    ['Sieć', system.network ? system.network.state : '?'],
  ];
}
