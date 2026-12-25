# Changelog

Wszystkie istotne zmiany VoxOne. Format: [Keep a Changelog](https://keepachangelog.com/pl/1.1.0/),
numeracja `x.y.z` według [docs/gen2/VERSIONING.md](docs/gen2/VERSIONING.md). Wersja bieżącego
kodu jest w pliku [VERSION](VERSION); każdy wpis ma tag git o tej samej nazwie.

## [Unreleased]

## [2.0.0] - 2026-12-25

Pierwsza numerowana wersja linii GEN2: **etap rozwojowy, nie wydanie Stable ani kandydat
do wydania**. Kod GEN2 (`firmware/`) powstał od nowa obok zamrożonego GEN1. Funkcje poniżej
są zweryfikowane testami hosta i, gdzie zaznaczono w [docs/TODO.md](docs/TODO.md), testami
HIL na stanowisku L0; brakujące warstwy (UI Core, wejścia, menu, BT, DLNA, HA) są w TODO.

### Added

- Szkielet platformy ESP32-S3 (`voxone-bench`): start, health, deskryptor płyty jako jedyne
  miejsce numerów GPIO, panel ST7796S z wzorem testowym orientacji (domyślnie 180°).
- Partycja danych LittleFS, wersjonowana konfiguracja sprzętu (format v2 z migracją z v1),
  katalog możliwości w zakresie Stable 1.0 i logika dostępności opcji.
- API v2 z routerem JSON, strona WWW „Sprzęt” (odczyt), `GET /api/v2/system` z polami
  `firmware` (wersja) i `build` (commit).
- Lokalne konto administratora: PBKDF2, sesje, CSRF, limiter prób, kod `SETUP` z wyświetlacza,
  własny serwer HTTP na gniazdach (bez Arduino `WebServer`), zapis `audio_out`.
- Usługa radia internetowego na ESP32-audioI2S 4.0.1 z łatkami P0–P10: klasy błędów, backoff,
  czekanie na sieć, watchdog postępu, stacje, kolejka i uwierzytelnione API odtwarzania.
- Wi-Fi stanowiska z konsoli USB do RAM (bez NVS, tylko `voxone-bench`) oraz polecenia
  konsoli `VXAUDIO1` do testów HIL.
- Bramka testów hosta `scripts/gen2_tests.py` z manifestem `test/manifest.json` (Unity w dwóch
  ABI z ASan/UBSan, HTTP, Node, Chromium) i procedury HIL dla L0.
- Norma UX dla Stable 1.0 w `docs/gen2/` (decyzje, kontrakt, UI Core, układy ekranów, panel WWW,
  audyt uzupełnień).
- Jedno źródło wersji: plik `VERSION`, ten plik i zasady `docs/gen2/VERSIONING.md`.

### Changed

- Serwer HTTP: keep-alive, ograniczona liczba gniazd i kolejka z odpowiedzią 503, odzyskiwanie
  bezczynnych połączeń, brak półzamknięcia przy zamykanych odpowiedziach.
- Repozytorium ma jedną gałąź `main`; kod GEN1 nie jest na niej kompilowany.

### Removed

- Drzewo aplikacji GEN1 (`src/`, dawne WWW `data/www`, profile DIN0/S0/M0/L0) z gałęzi `main`;
  pozostaje dostępne pod tagiem `gen1-r11c-hw07`.

### Fixed

- Stos `audioCtl` 12 KiB; factory reset czyści całą partycję danych GEN2 bez panic WDT;
  wczesne ponowne łączenie strumienia po świeżej utracie Wi-Fi (`network_stall`).

### Security

- Historia sprzed pierwszej publikacji (od `c6e67ee`) oczyszczona z rzeczywistych identyfikatorów
  stanowiska (adresy MAC, adresy LAN, numery seryjne USB); dokumentacja używa wartości syntetycznych
  (D062, [docs/HISTORY.md](docs/HISTORY.md#rel02-sanitizacja)).

[Unreleased]: https://github.com/pimowo/VoxOne/compare/2.0.0...main
[2.0.0]: https://github.com/pimowo/VoxOne/releases/tag/2.0.0
