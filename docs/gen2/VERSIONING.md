# VoxOne — wersjonowanie, gałąź i checkpointy

Decyzja OWNER (VOX-REL-01, 2026-12-25). Obowiązuje od wersji `2.0.0`.

## Numer wersji

- Format wyłącznie `x.y.z` (MAJOR.MINOR.PATCH, liczby dziesiętne bez zer wiodących). Bez
  przyrostków: nie ma `-dev`, `-rc`, `-beta`, `v` na początku ani numeru kompilacji w wersji.
- **MAJOR** — nowa generacja produktu albo zmiana niezgodna wstecz (format konfiguracji bez
  migracji, API v2 bez zgodności, zmiana wymagań sprzętu). GEN2 = linia `2`.
- **MINOR** — nowe funkcje zgodne wstecz, dopiero po wydaniu Stable danej linii.
- **PATCH** — poprawki oraz kolejne wydania rozwojowe przed Stable. Do Stable linia GEN2 rośnie
  jako `2.0.z`.
- **Stable** nie jest częścią numeru. Wydanie staje się Stable dopiero po przejściu bramek z
  [docs/HIL_LAB.md](../HIL_LAB.md) i [docs/VOXONE_SPEC.md](../VOXONE_SPEC.md) oraz akceptacji
  OWNER; odnotowuje się to we wpisie CHANGELOG tej wersji.
- **Nazwa zakresu** (UXD-061): dokumenty normatywne GEN2 mówią „zakres Stable” albo „VoxOne
  GEN2 Stable”, bez numeru. Nazw „Stable 1.0” i „Stable 2.0.0” się nie używa. Tag `2.0.0`
  jest rozwojowym kamieniem milowym, nie wydaniem Stable, i nie jest przesuwany. Numer
  wydania Stable będzie znany dopiero przy wydaniu: kolejne `2.0.N` po przejściu bramek.
  Dawne zapisy w CHANGELOG, HISTORY, dokumentach GEN1 i komentarzach kodu zostają bez zmian.

## Jedno źródło wersji

- Plik [VERSION](../../VERSION) w katalogu głównym: jedna linia `x.y.z`.
- `scripts/build_id.py` czyta go przy każdym buildzie PlatformIO i przekazuje jako
  `VOXONE_VERSION`; brak lub zły format pliku przerywa build. Ten sam skrypt podaje osobno
  `VOXONE_BUILD_ID` = 12 znaków commita (`-dirty`, gdy drzewo ma zmiany; `unknown` bez git).
- `firmware/app/version.h` nie zawiera literału wersji (`kFirmwareVersion = VOXONE_VERSION`).
  Serwer hosta testów (`scripts/gen2_tests.py`) dostaje tę samą wartość.
- Wersja jest widoczna: w logu startu na konsoli USB (`BOOT VoxOne fw=<wersja> build=<commit>
  board=<płyta>` oraz linia `READY`/`DEGRADED fw=… build=…`), w `GET /api/v2/system` (pola
  `firmware` i `build`) i na stronie WWW „Sprzęt” (wiersz `Firmware`: `<wersja> (<commit>)`). Wzór testowy TFT pokazuje tylko `build`.
- [CHANGELOG.md](../../CHANGELOG.md) (Keep a Changelog) ma wpis `## [x.y.z] - RRRR-MM-DD` dla
  wersji z `VERSION`; sprawdza to `test/py/test_version.py` w bramce hosta.
- Tag git = wersja, bez prefiksu (`2.0.0`), tag z adnotacją na commicie, w którym `VERSION`
  ma tę wartość. Tagów wydań się nie przesuwa ani nie usuwa; poprawka to następna wersja.

## Gałąź

- Jedyna gałąź projektu: `main`. Nie tworzy się gałęzi `gen2`, tematycznych ani wydaniowych.
  Lokalne commity i push wyłącznie z `main`, zawsze fast-forward — bez force push, bez merge
  commitów z innych gałęzi i bez przepisywania opublikowanej historii.
- Commit, tag i push nadal wymagają wyraźnego polecenia (AGENTS.md).
- GEN1 jest zamrożony pod tagiem `gen1-r11c-hw07`; nie jest rozwijany na `main`.

## Checkpoint

Techniczny checkpoint (commit w trakcie pracy) nie zmienia `VERSION`. Ważny checkpoint (zamknięty
etap TODO, wynik HIL, wydanie dla OWNER) przechodzi, po poleceniu, w tej kolejności:

1. `python3 -I scripts/gen2_tests.py` kończy się `fail=0`; `pio run -e voxone-bench` przechodzi.
2. Wpis w `CHANGELOG.md`: sekcja `[Unreleased]` przechodzi do `## [x.y.z] - data`.
3. Podbicie `VERSION` do `x.y.z` (zwykle PATCH przed Stable).
4. Commit na `main`, tag z adnotacją `x.y.z`.
5. `git push origin main` i `git push origin refs/tags/x.y.z` (bez `--force`, bez `--tags`),
   potem kontrola `git ls-remote --heads --tags origin`, że SHA zgadzają się z lokalnymi.

Przed pushem: żadnych sekretów, plików z `/data/voxone/secrets`, backupów urządzeń, pakietów HIL
ani dużych artefaktów buildu w commitach. CI/CD, GitHub Actions, ochrona gałęzi i widoczność
repozytorium wymagają osobnej decyzji OWNER.
